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
 * "room", "entry", "stairs", "vault", "shrine", "healing" (the floor's
 * healing room, Dec 5, 2026) or "boss".
 *
 * Which rooms a character has entered is kept here by name, a record per
 * character, for the floor they are on: a link lost and found again, a
 * death and DUNGEON RETURN keep it; a new floor starts it afresh.
 *
 * Dec 2026 (AGENTS.md, "Dungeons: layouts, secrets, floor modifiers"): a
 * secret room is shown once its hidden way is found (SEARCH), as a vault
 * or a shrine, like a vault seen through an exit; the tattered map shows
 * it before, its way still hidden. The vault level below a side passage
 * is a floor of its own ("Dungeon <run>-6"), its hoard a vault; what was
 * revealed of the floor above is kept while it is walked.
 *
 * The tattered dungeon map (owner, 2026-12-02; the end of this file): one
 * ordinary enemy of the first floor carries it, found for its killer. Held
 * by anyone in its run, each floor is sent whole ("whole": true, every room
 * with its exits, the stair and the vaults marked) instead of as walked;
 * LOOK MAP or READ MAP draws the floor stood on, in at most 80 columns, or
 * says it in words to a screen reader. It is never saved (an ITEM_MAP whose
 * value[0] is 0, save.c) and crumbles whenever it would leave its run:
 * LEAVE, a collapse, a death there, login (dungeon_strip_keys's paths).
 */
#include <stdio.h>
#include <string.h>

#include "merc.h"
#include "dstring.h"
#include "telnet_proto.h"
#include "dungeon.h"
#include "dungeon_map.h"

#define DMAP_RECORDS   ( 4 * 128 )     /* a party of four in every run slot */
#define DMAP_JSON_MAX  32768            /* thirty rooms fit many times over */

typedef struct dmap_record
{
    char          name[32];
    int           run_id;
    int           floor;                /* 0-based */
    uint32_t      visited;              /* a bit a room index */
    uint32_t      vault_visited;        /* the run's vault level's (Dec 2026) */
    bool          stairs_found;
    bool          whole;                /* holding this run's map, now */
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
   started afresh (the vault level keeps the floor's: Dec 2026). A full
   table gives up a record of a run that is over, else the one used
   longest ago. */
static DMAP_RECORD *dmap_record( const char *name, int run_id, int floor, bool vault_level )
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
        if ( spare == NULL )
            for ( i = 0; i < DMAP_RECORDS; i++ )
                if ( spare == NULL || dmap_records[i].used < spare->used )
                    spare = &dmap_records[i];
        memset( spare, 0, sizeof(*spare) );
        toc_strlcpy( spare->name, name, sizeof(spare->name) );
        spare->run_id = -1;
    }
    if ( spare->run_id != run_id )
    {
        spare->run_id = run_id;
        spare->floor = -1;
        spare->visited = 0;
        spare->vault_visited = 0;
        spare->stairs_found = false;
    }
    if ( !vault_level && spare->floor != floor )
    {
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

/* The rooms the character entered on this floor (the vault level keeps
   its own, so the floor above is whole when they climb back). */
static uint32_t dmap_visited( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec )
{
    return fl->bonus ? rec->vault_visited : rec->visited;
}

/* A secret room whose hidden way has been found (SEARCH). */
static bool dmap_secret_found( const DUNGEON_MAP_FLOOR *fl, int i )
{
    int dir, host = dlayout_secret_host( fl->layout, i, &dir );
    const EXIT_DATA *way;

    if ( host < 0 || fl->rooms[host] == NULL )
        return false;
    way = fl->rooms[host]->exit[dir];
    return way != NULL && !IS_SET(way->exit_info, EX_SECRET);
}

/* A room shown before it is entered: a vault, the boss's chamber, the
   vault level's hoard, or a secret room once found. */
static bool dmap_seen_kind( const DUNGEON_MAP_FLOOR *fl, int i )
{
    if ( dfeat_secret( fl->layout->room[i].feature ) )
        return dmap_secret_found( fl, i );
    return dmap_is_vault( fl, i ) || ( ( fl->last || fl->bonus ) && dmap_is_stairs( fl, i ) );
}

static const char *dmap_kind( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec, int i )
{
    if ( dmap_is_stairs( fl, i ) )
        return fl->bonus ? "vault"
             : fl->last ? "boss" : rec->stairs_found || rec->whole ? "stairs" : "room";
    if ( i == fl->layout->entry )
        return "entry";
    if ( dmap_is_vault( fl, i ) || fl->layout->room[i].feature == DFEAT_CACHE )
        return "vault";
    if ( fl->layout->room[i].feature == DFEAT_SHRINE
    ||   fl->layout->room[i].feature == DFEAT_HIDDEN_SHRINE )
        return "shrine";
    if ( fl->layout->room[i].feature == DFEAT_HEALING )
        return "healing";
    return "room";
}

/* Whether a room the character entered has a way into room i. */
static bool dmap_seen( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec, int i )
{
    int j, d;

    if ( !dmap_seen_kind( fl, i ) )
        return false;
    for ( j = 0; j < fl->layout->count; j++ )
        if ( ( dmap_visited( fl, rec ) & dmap_bit( j ) ) != 0 )
            for ( d = 0; d < 4; d++ )
                if ( fl->layout->room[j].exits[d] == i )
                    return true;
    return false;
}

static bool dmap_shown( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec, int i )
{
    return rec->whole || ( dmap_visited( fl, rec ) & dmap_bit( i ) ) != 0 || dmap_seen( fl, rec, i );
}

/* An exit the map may draw: as Room.Info's, and the stair down only once
   the character has seen it open. */
static const EXIT_DATA *dmap_exit( const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec,
                                   const ROOM_INDEX_DATA *room, int i, int d )
{
    const EXIT_DATA *pexit = room->exit[d];

    /* A compass way to the room itself is a way not yet made (the side
       passage, until first taken): drawn, it was a loop on the map. The
       stair's DOWN stays: a mark on the room, not a line. */
    if ( pexit == NULL || pexit->u1.to_room == NULL
    ||   ( pexit->u1.to_room == room && d < 4 )
    ||   IS_SET(pexit->exit_info, EX_SECRET) )
        return NULL;
    if ( d == DIR_DOWN && dmap_is_stairs( fl, i ) && !rec->stairs_found && !rec->whole )
        return NULL;
    return pexit;
}

static bool dmap_room_json( DString *out, const DUNGEON_MAP_FLOOR *fl,
                            const DMAP_RECORD *rec, int i )
{
    const ROOM_INDEX_DATA *room = fl->rooms[i];
    const DLAYOUT_ROOM *lr = &fl->layout->room[i];
    bool visited = ( dmap_visited( fl, rec ) & dmap_bit( i ) ) != 0, ok, first;
    int d;

    ok = dstring_printf( out, "{\"num\":%d,\"name\":", room->vnum )
      && gmcp_json_quote_onto( out, room->name )
      && dstring_printf( out, ",\"x\":%d,\"y\":%d,\"z\":0,\"environment\":", lr->x, -lr->y )
      && gmcp_json_quote_onto( out, gmcp_sector_text( room->sector_type ) )
      && dstring_append_cstr( out, ",\"kind\":" )
      && gmcp_json_quote_onto( out, dmap_kind( fl, rec, i ) )
      && dstring_append_cstr( out, visited ? ",\"visited\":true" : ",\"visited\":false" );
    if ( ok && ( visited || rec->whole ) )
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
    else if ( ok )
    {
        /* A room seen through a door but not entered (a vault, the boss's
           chamber, a secret room found): its ways back to rooms entered,
           so the line on the map runs both ways (map audit, Dec 3, 2026). */
        ok = dstring_append_cstr( out, ",\"exits\":{" );
        for ( first = true, d = 0; ok && d < 4; d++ )
        {
            const EXIT_DATA *pexit = dmap_exit( fl, rec, room, i, d );
            int to = lr->exits[d];

            if ( pexit == NULL || to < 0 || to >= fl->layout->count
            ||   ( dmap_visited( fl, rec ) & dmap_bit( to ) ) == 0 )
                continue;
            ok = dstring_printf( out, "%s\"%s\":%d", first ? "" : ",", dmap_dir[d],
                                 pexit->u1.to_room->vnum );
            first = false;
        }
        ok = ok && dstring_append_char( out, '}' );
    }
    return ok && dstring_append_char( out, '}' );
}

/* The head both messages share: run, floor, (floors and name), area, here. */
static bool dmap_head( DString *out, const DUNGEON_MAP_FLOOR *fl, const DMAP_RECORD *rec,
                       int here, bool whole )
{
    char area[48];

    dmap_area( fl->run_id, fl->floor + 1, area, sizeof(area) );
    return dstring_printf( out, "{\"run\":%d,\"floor\":%d", fl->run_id, fl->floor + 1 )
        && ( !whole || ( dstring_printf( out, ",\"floors\":%d,\"whole\":%s,\"name\":",
                                         fl->floors, rec->whole ? "true" : "false" )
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
    ok = dmap_head( &out, fl, rec, here, true );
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
    ok = dmap_head( &out, fl, rec, here, false ) && dmap_room_json( &out, fl, rec, fl->index );
    for ( dir = 0; ok && dir < 4; dir++ )
    {
        int j = fl->layout->room[fl->index].exits[dir];

        if ( j < 0 || j >= fl->layout->count || fl->rooms[j] == NULL
        ||   ( dmap_visited( fl, rec ) & dmap_bit( j ) ) != 0 || !dmap_seen_kind( fl, j ) )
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
    d->dungeon_map_whole = false;
}

static bool dmap_client( const DESCRIPTOR_DATA *d )
{
    return d != NULL && d->gmcp_enabled && d->gmcp_dungeon && d->connected == CON_PLAYING;
}

static bool dmap_holds( const CHAR_DATA *ch, int run_id );

bool dungeon_map_place( const DESCRIPTOR_DATA *d, const ROOM_INDEX_DATA *room,
                        char *area, size_t size, int *x, int *y, int *z, bool *whole )
{
    DUNGEON_MAP_FLOOR fl;
    char name[48];

    /* Every GMCP client, not only one that takes the floor maps: without it
       another mapper put each run's rooms (their numbers reused run after
       run) on the last run's squares, floors stacked (map audit, Dec 3). */
    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING
    ||   area == NULL || size == 0 || x == NULL || y == NULL || z == NULL
    ||   whole == NULL || !dungeon_map_floor( room, &fl ) )
        return false;
    *whole = d->character != NULL && dmap_holds( d->character, fl.run_id );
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
    ||   ( rec = dmap_record( ch->name, fl.run_id, fl.floor, fl.bonus ) ) == NULL )
        return;

    if ( fl.bonus )
        rec->vault_visited |= dmap_bit( fl.index );
    else
        rec->visited |= dmap_bit( fl.index );
    rec->whole = dmap_holds( ch, fl.run_id );
    if ( dmap_is_stairs( &fl, fl.index ) && !fl.last && room->exit[DIR_DOWN] != NULL )
        rec->stairs_found = true;

    /* No map of this floor yet, or the tattered map taken up or put away:
       the floor whole (or as walked) again. */
    if ( d->dungeon_map_run == 0 || d->dungeon_map_whole != rec->whole )
    {
        if ( dmap_send_map( d, &fl, rec, room->vnum ) )
        {
            d->dungeon_map_run = fl.run_id;
            d->dungeon_map_floor = fl.floor + 1;
            d->dungeon_map_whole = rec->whole;
        }
    }
    else
        dmap_send_room( d, &fl, rec, room->vnum );
}

/* ============================================ the tattered dungeon map */

bool dungeon_map_item_is( const OBJ_DATA *obj )
{
    return obj != NULL && obj->pIndexData != NULL
        && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_MAP;
}

static bool dmap_holds( const CHAR_DATA *ch, int run_id )
{
    const OBJ_DATA *obj = ch != NULL ? get_eq_char( ch, WEAR_HOLD ) : NULL;

    return dungeon_map_item_is( obj ) && obj->value[1] == run_id;
}

/* One ordinary enemy, chosen on the map's own stream of the run's seed:
   the same seed, the same carrier, whatever else is rolled. */
void dungeon_map_item_place( int run_id, uint32_t seed, ROOM_INDEX_DATA *const *rooms,
                             int count )
{
    OBJ_INDEX_DATA *proto = get_obj_index( OBJ_VNUM_DUNGEON_MAP );
    CHAR_DATA *mob;
    DRNG r;
    int i, n = 0, pick;

    if ( proto == NULL || rooms == NULL )
        return;
    for ( i = 0; i < count; i++ )
        for ( mob = rooms[i] != NULL ? rooms[i]->people : NULL; mob != NULL;
              mob = mob->next_in_room )
            if ( dungeon_map_trash_of( mob, run_id ) )
                n++;
    if ( n == 0 )
        return;
    drng_seed( &r, seed, DRNG_MAP, 0 );
    pick = drng_range( &r, 0, n - 1 );
    for ( i = 0; i < count; i++ )
        for ( mob = rooms[i] != NULL ? rooms[i]->people : NULL; mob != NULL;
              mob = mob->next_in_room )
            if ( dungeon_map_trash_of( mob, run_id ) && pick-- == 0 )
            {
                OBJ_DATA *map = create_object( proto, 0 );

                map->value[0] = 0;          /* never saved (save.c) */
                map->value[1] = run_id;
                obj_to_char( map, mob );
                return;
            }
}

/* The first floor's map is out by a kill about halfway through its
   creatures (dungeon.c's map_at): whoever still carries it hands it to
   that kill (owner, Dec 3, 2026: a floor was cleared, three in four of
   its creatures, and the one carrier was among the quarter left alive).
   Nothing moves once the map is out of the creatures' hands. */
void dungeon_map_item_claim( CHAR_DATA *victim, int run_id, ROOM_INDEX_DATA *const *rooms,
                             int count )
{
    CHAR_DATA *mob;
    OBJ_DATA *obj;
    int i;

    if ( victim == NULL || !IS_NPC(victim) || rooms == NULL )
        return;
    for ( obj = victim->carrying; obj != NULL; obj = obj->next_content )
        if ( dungeon_map_item_is( obj ) && obj->value[1] == run_id )
            return;                         /* the carrier itself */
    for ( i = 0; i < count; i++ )
        for ( mob = rooms[i] != NULL ? rooms[i]->people : NULL; mob != NULL;
              mob = mob->next_in_room )
        {
            if ( mob == victim || !IS_NPC(mob) )
                continue;
            for ( obj = mob->carrying; obj != NULL; obj = obj->next_content )
                if ( dungeon_map_item_is( obj ) && obj->value[1] == run_id )
                {
                    obj_from_char( obj );
                    obj_to_char( obj, victim );
                    return;
                }
        }
}

void dungeon_map_item_found( CHAR_DATA *victim, CHAR_DATA *receiver )
{
    OBJ_DATA *obj;

    if ( victim == NULL || receiver == NULL || IS_NPC(receiver) || receiver->name == NULL )
        return;
    for ( obj = victim->carrying; obj != NULL; obj = obj->next_content )
        if ( dungeon_map_item_is( obj ) )
        {
            /* Personal, as every drop: its finder's to take (dungeon_loot.c). */
            free_string( obj->owner );
            obj->owner = str_dup( receiver->name );
            act( "Found for you: $p.", receiver, obj, NULL, TO_CHAR );
        }
}

bool dungeon_map_item_strip( OBJ_DATA *obj )
{
    if ( !dungeon_map_item_is( obj ) )
        return false;
    if ( obj->carried_by != NULL && !IS_NPC(obj->carried_by) )
        act( "$p crumbles to dust: it was a map of a place you have left.",
             obj->carried_by, obj, NULL, TO_CHAR );
    extract_obj( obj );
    return true;
}

static void dmap_strip_list( OBJ_DATA *list )
{
    OBJ_DATA *obj, *next;

    for ( obj = list; obj != NULL; obj = next )
    {
        next = obj->next_content;
        if ( obj->contains != NULL )
            dmap_strip_list( obj->contains );
        dungeon_map_item_strip( obj );
    }
}

void dungeon_map_item_strip_char( CHAR_DATA *ch )
{
    if ( ch != NULL )
        dmap_strip_list( ch->carrying );
}

/* The symbol a room is drawn with. */
static char dmap_symbol( const DUNGEON_MAP_FLOOR *fl, int i, int here )
{
    if ( i == here )
        return '@';
    if ( dfeat_secret( fl->layout->room[i].feature ) )
        return '?';             /* a hidden room (Dec 2026) */
    if ( dmap_is_stairs( fl, i ) )
        return fl->bonus ? 'V' : fl->last ? 'B' : 'v';
    if ( i == fl->layout->entry )
        return 'E';
    if ( dmap_is_vault( fl, i ) )
        return 'V';
    if ( fl->layout->room[i].feature == DFEAT_SHRINE )
        return 'S';
    if ( fl->layout->room[i].feature == DFEAT_HEALING )
        return 'H';
    return ' ';
}

/* "3 east and 2 south of you", or "here". */
static void dmap_where( int dx, int dy, char *buf, size_t size )
{
    char ew[32] = "", ns[32] = "";

    if ( dx != 0 )
        snprintf( ew, sizeof(ew), "%d %s", dx < 0 ? -dx : dx, dx < 0 ? "west" : "east" );
    if ( dy != 0 )
        snprintf( ns, sizeof(ns), "%d %s", dy < 0 ? -dy : dy, dy < 0 ? "north" : "south" );
    if ( dx == 0 && dy == 0 )
        toc_strlcpy( buf, "where you stand", size );
    else
        snprintf( buf, size, "%s%s%s of you", ew, ew[0] != '\0' && ns[0] != '\0' ? " and " : "",
                  ns );
}

/* A screen reader: the floor in words, nearest things first in reading
   order -- the stair or the boss, then vaults and shrines. */
static void dmap_say( const DUNGEON_MAP_FLOOR *fl, DString *out )
{
    const DLAYOUT *l = fl->layout;
    const DLAYOUT_ROOM *me = &l->room[fl->index];
    char where[80];
    int i;

    if ( fl->bonus )
        dstring_printf( out, "The map shows the vault level below floor %d of %s: %d rooms.  ",
                        fl->parent + 1, fl->name, l->count );
    else
        dstring_printf( out, "The map shows floor %d of %d of %s: %d rooms.  ", fl->floor + 1,
                        fl->floors, fl->name, l->count );
    for ( i = 0; i < l->count; i++ )
    {
        const char *what = dfeat_secret( l->room[i].feature ) ? "A hidden room"
                         : dmap_is_stairs( fl, i ) ? ( fl->bonus ? "The hoard"
                                                       : fl->last ? "The boss's chamber"
                                                                  : "The stair down" )
                         : dmap_is_vault( fl, i ) ? "A vault"
                         : l->room[i].feature == DFEAT_SHRINE ? "A shrine"
                         : l->room[i].feature == DFEAT_HEALING ? "The healing room"
                         : i == l->entry ? "The entry" : NULL;

        if ( what == NULL )
            continue;
        dmap_where( l->room[i].x - me->x, l->room[i].y - me->y, where, sizeof(where) );
        dstring_printf( out, "%s: %s.  ", what, where );
    }
    dstring_append_cstr( out, "\n\r" );
}

/* A layout link the sketch draws: none to or from a secret room while its
   way is hidden (Dec 2026). */
static int dmap_link( const DUNGEON_MAP_FLOOR *fl, int k, int d )
{
    int e = fl->layout->room[k].exits[d];

    if ( e < 0 )
        return -1;
    if ( ( dfeat_secret( fl->layout->room[k].feature ) && !dmap_secret_found( fl, k ) )
    ||   ( dfeat_secret( fl->layout->room[e].feature ) && !dmap_secret_found( fl, e ) ) )
        return -1;
    return e;
}

/* The floor as a sketch: a room is [x], a way east '-', south '|', a
   locked door '+'. Ten rooms across at most: 42 columns. */
static void dmap_draw( const DUNGEON_MAP_FLOOR *fl, DString *out )
{
    const DLAYOUT *l = fl->layout;
    int cell[DLAYOUT_MAX_GRID][DLAYOUT_MAX_GRID];
    int x, y, i, minx = DLAYOUT_MAX_GRID, maxx = -1, miny = DLAYOUT_MAX_GRID, maxy = -1;
    char line[96];

    for ( y = 0; y < DLAYOUT_MAX_GRID; y++ )
        for ( x = 0; x < DLAYOUT_MAX_GRID; x++ )
            cell[y][x] = -1;
    for ( i = 0; i < l->count; i++ )
    {
        x = l->room[i].x;
        y = l->room[i].y;
        if ( x < 0 || y < 0 || x >= DLAYOUT_MAX_GRID || y >= DLAYOUT_MAX_GRID )
            continue;
        cell[y][x] = i;
        minx = UMIN( minx, x );
        maxx = UMAX( maxx, x );
        miny = UMIN( miny, y );
        maxy = UMAX( maxy, y );
    }
    if ( fl->bonus )
        dstring_printf( out, "A tattered map of the vault level below floor %d of %s:\n\r\n\r",
                        fl->parent + 1, fl->name );
    else
        dstring_printf( out, "A tattered map of floor %d of %d of %s:\n\r\n\r", fl->floor + 1,
                        fl->floors, fl->name );
    for ( y = miny; y <= maxy; y++ )
    {
        size_t n = 0;

        /* The rooms and the ways east. */
        line[n++] = ' ';
        line[n++] = ' ';
        for ( x = minx; x <= maxx && n + 5 < sizeof(line); x++ )
        {
            int k = cell[y][x], e = k >= 0 ? dmap_link( fl, k, 1 ) : -1;
            bool door = e >= 0 && ( dmap_is_vault( fl, k ) || dmap_is_vault( fl, e ) );

            line[n++] = k >= 0 ? '[' : ' ';
            line[n++] = k >= 0 ? dmap_symbol( fl, k, fl->index ) : ' ';
            line[n++] = k >= 0 ? ']' : ' ';
            line[n++] = e < 0 ? ' ' : door ? '+' : '-';
        }
        while ( n > 0 && line[n - 1] == ' ' )
            n--;
        line[n] = '\0';
        dstring_printf( out, "%s\n\r", line );
        if ( y == maxy )
            break;
        /* The ways south. */
        n = 0;
        line[n++] = ' ';
        line[n++] = ' ';
        for ( x = minx; x <= maxx && n + 5 < sizeof(line); x++ )
        {
            int k = cell[y][x], s = k >= 0 ? dmap_link( fl, k, 2 ) : -1;
            bool door = s >= 0 && ( dmap_is_vault( fl, k ) || dmap_is_vault( fl, s ) );

            line[n++] = ' ';
            line[n++] = s < 0 ? ' ' : door ? '+' : '|';
            line[n++] = ' ';
            line[n++] = ' ';
        }
        while ( n > 0 && line[n - 1] == ' ' )
            n--;
        line[n] = '\0';
        dstring_printf( out, "%s\n\r", line );
    }
    /* The hidden-room key gets a line of its own: on one line the legend
       ran past 80 columns (test_dungeon_mudlet_map). */
    dstring_printf( out, "\n\r  @ you  E entry  %s  V vault  S shrine  + a locked door\n\r",
                    fl->bonus ? "V the hoard" : fl->last ? "B the boss" : "v the stair down" );
    if ( l->secrets > 0 )
        dstring_printf( out, "  ? a hidden room (SEARCH)\n\r" );
    /* Its own line too, for the same 80 columns (Dec 5, 2026). */
    {
        int k;

        for ( k = 0; k < l->count; k++ )
            if ( l->room[k].feature == DFEAT_HEALING )
            {
                dstring_printf( out, "  H the healing room: rest or sleep there, eat and drink\n\r" );
                break;
            }
    }
}

bool dungeon_map_item_look( CHAR_DATA *ch, char *argument )
{
    DUNGEON_MAP_FLOOR fl;
    OBJ_DATA *obj;
    DString out;

    if ( ch == NULL || argument == NULL || argument[0] == '\0' )
        return false;
    if ( ( obj = get_obj_carry( ch, argument ) ) == NULL )
        obj = get_obj_here( ch, argument );
    if ( !dungeon_map_item_is( obj ) )
        return false;
    if ( !dungeon_map_floor( ch->in_room, &fl ) || fl.run_id != obj->value[1] )
    {
        act( "$p shows halls you are not in; here it is no use.", ch, obj, NULL, TO_CHAR );
        return true;
    }
    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->screenreader )
        dmap_say( &fl, &out );
    else
        dmap_draw( &fl, &out );
    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
    return true;
}
