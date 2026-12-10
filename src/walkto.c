/***************************************************************************
 * WALKTO: walk to a named place from wherever you are standing.            *
 *                                                                          *
 * The routes the website, the Mudlet package and HELP WALKTO publish all   *
 * start at the Oak Tree Square, which is no help to somebody standing      *
 * anywhere else. This finds the way from the room the player is in and     *
 * walks it for them, one room at a time on the game's pulse, through       *
 * move_char like any other step -- so every rule a walking player obeys    *
 * (private rooms, guild guards, boats, flying, lag, movement points)       *
 * still applies, and a refusal simply ends the walk.                       *
 *                                                                          *
 * The way is found again before every step rather than planned once. A     *
 * door somebody shuts, a portal that is gone, a room that has filled up    *
 * or a teleport that carried the walker on are then just the next step     *
 * of the search, not a stale plan walked into a wall.                      *
 *                                                                          *
 * The destinations are area/walkto.dat, which tools/build_directions.py    *
 * writes from the same data as webadmin/directions.json, so WALKTO, the    *
 * website and the Oracle name the same places.                             *
 ***************************************************************************/

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"

extern char * const dir_name[];
extern AREA_DATA *area_first;
bool has_key( CHAR_DATA *ch, int key );

#define WALKTO_FILE            "walkto.dat"
#define WALKTO_MAX_DEST        400

/* A room every half second: quick enough to be worth using, slow enough
   that a walker still reads like somebody walking. */
#define WALKTO_STEP_PULSES     2

/* Bounds on one walk. A route the size of the world is under 120 rooms;
   600 steps means something is going round in circles. Waiting in a
   room that carries you is allowed two minutes, looked at once a second. */
#define WALKTO_MAX_STEPS       600
#define WALKTO_MAX_WAIT        120

/* What a move is worth, as tools/build_directions.py prices it: a step
   or a portal is one room, a room that carries you on a timer is eight,
   because you wait on it and cannot steer. */
#define WALK_COST_MOVE         1
#define WALK_COST_WAIT         8
/* A portal that takes 500 gold: used only where nothing free goes. */
#define WALK_COST_FARE         40
#define WALK_FARE_GOLD         500

/* A slot for every room vnum there can be (MAX_VNUM). The arrays below
   are stamped by generation and never cleared in the ordinary way, so
   only the pages holding vnums in use are ever touched. */
#define WALK_SLOTS             ( MAX_VNUM + 1 )
#define WALK_MAX_MOVES         48
#define WALK_MAX_CLOSED        512

/* Hyrule, as act_move.c numbers it (HYRULE_ROOM_MIN/MAX and the two
   items its water and gaps ask for). */
#define WALK_HYRULE_FIRST      30200
#define WALK_HYRULE_LAST       30799
#define WALK_HYRULE_RAFT       30411
#define WALK_HYRULE_STEPLADDER 30412

typedef struct walkto_dest
{
    char kind[12];          /* place, guild, clerk, trainer, area */
    int  vnum;
    char name[96];
    char place[64];
    char keywords[256];
    char who[96];           /* who a guard lets in, or "" */
} WALKTO_DEST;

static WALKTO_DEST walkto_dests[WALKTO_MAX_DEST];
static int         walkto_count = 0;

enum { WALK_EXIT, WALK_OBJECT, WALK_WAIT };

typedef struct walk_move
{
    int               kind;
    int               door;      /* WALK_EXIT */
    OBJ_DATA *        obj;       /* WALK_OBJECT */
    ROOM_INDEX_DATA * to;
    int               cost;
} WALK_MOVE;

typedef struct walk_heap_node
{
    int               cost;
    ROOM_INDEX_DATA * room;
} WALK_HEAP_NODE;

/* Scratch for the search, stamped with a generation rather than cleared:
   a slot belongs to this search only when its stamp says so. */
static unsigned int walk_generation = 0;
static unsigned int walk_seen_gen[WALK_SLOTS];
static unsigned int walk_closed_gen[WALK_SLOTS];
static int          walk_cost[WALK_SLOTS];
static short        walk_first[WALK_SLOTS];
static bool         walk_done[WALK_SLOTS];

static WALK_HEAP_NODE *walk_heap = NULL;
static int             walk_heap_size = 0;
static int             walk_heap_cap = 0;


/* ---------------------------------------------------------------------
 * The destination list.
 * ------------------------------------------------------------------- */

/* One tab-separated field into dst; "-" means empty. */
static char *walkto_field( char *src, char *dst, size_t size )
{
    char *tab = src != NULL ? strchr( src, '\t' ) : NULL;

    if ( src == NULL )
    {
        dst[0] = '\0';
        return NULL;
    }
    if ( tab != NULL )
        *tab = '\0';
    toc_strlcpy( dst, strcmp( src, "-" ) ? src : "", size );
    return tab != NULL ? tab + 1 : NULL;
}

void walkto_load( void )
{
    FILE *fp;
    char line[1024];
    char vnum[16];

    walkto_count = 0;
    if ( ( fp = fopen( WALKTO_FILE, "r" ) ) == NULL )
    {
        log_string( "walkto_load: no " WALKTO_FILE "; WALKTO knows no places." );
        return;
    }

    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        WALKTO_DEST *d;
        char *p;
        size_t len = strlen( line );

        while ( len > 0 && ( line[len - 1] == '\n' || line[len - 1] == '\r' ) )
            line[--len] = '\0';
        if ( line[0] == '\0' || line[0] == '#' )
            continue;
        if ( walkto_count >= WALKTO_MAX_DEST )
        {
            bug( "walkto_load: more than %d destinations; the rest ignored.",
                 WALKTO_MAX_DEST );
            break;
        }

        d = &walkto_dests[walkto_count];
        p = walkto_field( line, d->kind, sizeof(d->kind) );
        p = walkto_field( p, vnum, sizeof(vnum) );
        p = walkto_field( p, d->name, sizeof(d->name) );
        p = walkto_field( p, d->place, sizeof(d->place) );
        p = walkto_field( p, d->keywords, sizeof(d->keywords) );
        walkto_field( p, d->who, sizeof(d->who) );

        if ( !parse_int( vnum, 1, WALK_SLOTS - 1, &d->vnum )
        ||   d->name[0] == '\0' )
            continue;
        walkto_count++;
    }
    fclose( fp );

    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "walkto_load: %d destinations.",
                  walkto_count );
        log_string( buf );
    }
}


/* ---------------------------------------------------------------------
 * Finding the way.
 * ------------------------------------------------------------------- */

/* A vnum the scratch arrays have a slot for: every room the loader
   accepts (1..MAX_VNUM); asked anyway, in case the ceiling ever grows. */
static bool walk_slot( int vnum )
{
    return vnum > 0 && vnum < WALK_SLOTS;
}

static bool walk_is_hyrule( ROOM_INDEX_DATA *room )
{
    return room->vnum >= WALK_HYRULE_FIRST && room->vnum <= WALK_HYRULE_LAST;
}

bool walkto_room_is_hyrule( ROOM_INDEX_DATA *room )
{
    return room != NULL && walk_is_hyrule( room );
}

static TELEPORT_ROOM_DATA *walk_teleport( ROOM_INDEX_DATA *room )
{
    TELEPORT_ROOM_DATA *t;

    if ( !IS_SET(room->room_flags, ROOM_TELEPORT) )
        return NULL;
    for ( t = teleport_room_list; t != NULL; t = t->next )
        if ( t->room == room )
            return t;
    return NULL;
}

/* A room that teleports whoever stands in it to the Temple is a trap or
   a joke -- the House of Pancakes -- and never a way anywhere. */
static bool walk_is_ejector( ROOM_INDEX_DATA *room )
{
    TELEPORT_ROOM_DATA *t = walk_teleport( room );

    return t != NULL && ( t->to_room == ROOM_VNUM_TEMPLE
                       || t->to_room == ROOM_VNUM_ALTAR );
}

static bool walk_has_boat( CHAR_DATA *ch )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( obj->item_type == ITEM_BOAT )
            return true;
    return false;
}

/* Whether this character may stand in this room on the way. */
static bool walk_room_ok( CHAR_DATA *ch, ROOM_INDEX_DATA *room,
                          ROOM_INDEX_DATA *target )
{
    int iClass, iGuild;

    if ( room == NULL || !walk_slot( room->vnum ) )
        return false;
    /* Never, not even as the destination. */
    if ( IS_SET(room->room_flags, ROOM_DT) )
        return false;
    if ( walk_closed_gen[room->vnum] == walk_generation )
        return false;
    if ( !can_see_room( ch, room ) || !can_enter_private_room( ch, room ) )
        return false;
    if ( newbie_room_refuses( ch, room ) )
        return false;
    if ( room != target && walk_is_ejector( room ) )
        return false;

    /* move_char's "You aren't allowed in there": another class's room. */
    for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
    {
        if ( iClass == ch->class )
            continue;
        for ( iGuild = 0; iGuild < MAX_GUILD; iGuild++ )
            if ( class_table[iClass].guild[iGuild] == room->vnum )
                return false;
    }
    return true;
}

/* Whether this exit can be walked, opening it on the way if it is shut. */
static bool walk_exit_ok( CHAR_DATA *ch, ROOM_INDEX_DATA *from, EXIT_DATA *pexit,
                          bool flying, bool boat )
{
    ROOM_INDEX_DATA *to;

    if ( pexit == NULL || ( to = pexit->u1.to_room ) == NULL )
        return false;
    if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) && ch->level < 68 )
        return false;
    if ( IS_SET(pexit->exit_info, EX_LOCKED) )
        return false;
    if ( IS_SET(pexit->exit_info, EX_SECRET) )
    {
        /* A Hyrule seal opens only to its own act with its own tool
           (hyrule_seal_refuses), and a secret door with no name cannot
           be opened by name at all. */
        if ( walk_is_hyrule( from ) || pexit->keyword == NULL
        ||   pexit->keyword[0] == '\0' )
            return false;
    }
    if ( walk_is_hyrule( from ) && pexit->keyword != NULL )
    {
        if ( is_name( "raft", pexit->keyword ) && !has_key( ch, WALK_HYRULE_RAFT ) )
            return false;
        if ( is_name( "stepladder", pexit->keyword )
        &&   !has_key( ch, WALK_HYRULE_STEPLADDER ) )
            return false;
        if ( is_name( "triforce", pexit->keyword ) )
            return false;
    }
    if ( ( from->sector_type == SECT_AIR || to->sector_type == SECT_AIR )
    &&   !flying )
        return false;
    if ( ( from->sector_type == SECT_WATER_NOSWIM
        || to->sector_type == SECT_WATER_NOSWIM )
    &&   !flying && !boat )
        return false;
    return true;
}

/* Whether an object in the room is a way through that WALKTO may use:
   a portal, or a rope, hole or ledge you climb, crawl or jump. A portal
   that takes 500 gold is one only for somebody who can pay it, and costs
   enough in the search that any free way wins. Levers, buttons and
   anything wanting a tool are not ways anywhere. */
static ROOM_INDEX_DATA *walk_object_to( CHAR_DATA *ch, OBJ_DATA *obj )
{
    if ( !can_see_obj( ch, obj ) )
        return NULL;

    if ( obj->item_type == ITEM_PORTAL )
    {
        switch ( obj->value[0] )
        {
        case 0:
        case 5:
            break;
        case 6:
            if ( obj->value[4] > 0 && !has_key( ch, obj->value[4] ) )
                return NULL;
            break;
        case 1:         /* the Hall of Heroes' windows: 500 gold */
            if ( !IS_IMMORTAL(ch) && !has_enough_gold( ch, WALK_FARE_GOLD ) )
                return NULL;
            break;
        default:        /* 2 and 3 are spells, 4 a crystal ball */
            return NULL;
        }
        return get_room_index( obj->value[1] );
    }

    if ( obj->item_type == ITEM_MANIPULATION )
    {
        switch ( obj->value[0] )
        {
        case 6:         /* climb up */
        case 7:         /* climb down */
        case 8:         /* crawl */
            break;
        case 9:         /* jump: down, up or over */
            if ( obj->value[2] < 1 || obj->value[2] > 3 )
                return NULL;
            break;
        default:
            return NULL;
        }
        return get_room_index( obj->value[1] );
    }

    return NULL;
}

/* Every move out of a room this character could make, in moves[]. */
static int walk_moves( CHAR_DATA *ch, ROOM_INDEX_DATA *room,
                       ROOM_INDEX_DATA *target, WALK_MOVE *moves,
                       bool flying, bool boat )
{
    TELEPORT_ROOM_DATA *tele;
    OBJ_DATA *obj;
    int count = 0;
    int door;

    for ( door = 0; door <= DIR_SOUTHWEST && count < WALK_MAX_MOVES; door++ )
    {
        EXIT_DATA *pexit = room->exit[door];

        if ( !walk_exit_ok( ch, room, pexit, flying, boat )
        ||   !walk_room_ok( ch, pexit->u1.to_room, target )
        ||   hyrule_gate_would_refuse( ch, room, pexit->u1.to_room ) )
            continue;
        moves[count].kind = WALK_EXIT;
        moves[count].door = door;
        moves[count].obj  = NULL;
        moves[count].to   = pexit->u1.to_room;
        moves[count].cost = WALK_COST_MOVE;
        count++;
    }

    for ( obj = room->contents; obj != NULL && count < WALK_MAX_MOVES;
          obj = obj->next_content )
    {
        ROOM_INDEX_DATA *to = walk_object_to( ch, obj );

        if ( to == NULL || to == room || !walk_room_ok( ch, to, target ) )
            continue;
        moves[count].kind = WALK_OBJECT;
        moves[count].door = -1;
        moves[count].obj  = obj;
        moves[count].to   = to;
        moves[count].cost = ( obj->item_type == ITEM_PORTAL
                              && obj->value[0] == 1 && !IS_IMMORTAL(ch) )
                            ? WALK_COST_FARE : WALK_COST_MOVE;
        count++;
    }

    if ( count < WALK_MAX_MOVES && ( tele = walk_teleport( room ) ) != NULL )
    {
        ROOM_INDEX_DATA *to = get_room_index( tele->to_room );

        if ( to != NULL && to != room && !walk_is_ejector( room )
        &&   walk_room_ok( ch, to, target ) )
        {
            moves[count].kind = WALK_WAIT;
            moves[count].door = -1;
            moves[count].obj  = NULL;
            moves[count].to   = to;
            moves[count].cost = WALK_COST_WAIT;
            count++;
        }
    }

    return count;
}

static void walk_heap_push( int cost, ROOM_INDEX_DATA *room )
{
    int i;

    if ( walk_heap_size >= walk_heap_cap )
    {
        int cap = walk_heap_cap > 0 ? walk_heap_cap * 2 : 4096;
        WALK_HEAP_NODE *grown = realloc( walk_heap, (size_t)cap * sizeof(*grown) );

        if ( grown == NULL )
            return;
        walk_heap = grown;
        walk_heap_cap = cap;
    }

    i = walk_heap_size++;
    while ( i > 0 && walk_heap[(i - 1) / 2].cost > cost )
    {
        walk_heap[i] = walk_heap[(i - 1) / 2];
        i = (i - 1) / 2;
    }
    walk_heap[i].cost = cost;
    walk_heap[i].room = room;
}

static WALK_HEAP_NODE walk_heap_pop( void )
{
    WALK_HEAP_NODE top = walk_heap[0];
    WALK_HEAP_NODE last = walk_heap[--walk_heap_size];
    int i = 0;

    for ( ;; )
    {
        int child = 2 * i + 1;

        if ( child >= walk_heap_size )
            break;
        if ( child + 1 < walk_heap_size
        &&   walk_heap[child + 1].cost < walk_heap[child].cost )
            child++;
        if ( walk_heap[child].cost >= last.cost )
            break;
        walk_heap[i] = walk_heap[child];
        i = child;
    }
    if ( walk_heap_size > 0 )
        walk_heap[i] = last;
    return top;
}

/*
 * The cheapest way from the character's room to target. Returns the cost
 * and fills *first with the move to make now; 0 means already there and
 * -1 means no way this character can walk.
 */
static int walk_find( CHAR_DATA *ch, ROOM_INDEX_DATA *target, WALK_MOVE *first )
{
    ROOM_INDEX_DATA *src = ch->in_room;
    ROOM_INDEX_DATA *closed[WALK_MAX_CLOSED];
    WALK_MOVE start[WALK_MAX_MOVES];
    WALK_MOVE moves[WALK_MAX_MOVES];
    bool flying, boat;
    int nstart, nclosed, i;

    if ( src == NULL || target == NULL )
        return -1;
    if ( src == target )
        return 0;
    if ( !walk_slot( target->vnum ) || !walk_slot( src->vnum ) )
        return -1;

    if ( ++walk_generation == 0 )
    {
        /* Wrapped: every stamp is now ambiguous, so start them over. */
        memset( walk_seen_gen, 0, sizeof(walk_seen_gen) );
        memset( walk_closed_gen, 0, sizeof(walk_closed_gen) );
        walk_generation = 1;
    }

    /* The rooms behind a guild guard who would turn this character away
       (special.c). The guard would stop them at the door anyway; knowing
       it here means WALKTO says so instead of walking them up to him. */
    nclosed = guild_closed_rooms( ch, closed, WALK_MAX_CLOSED );
    for ( i = 0; i < nclosed; i++ )
        if ( closed[i] != NULL && walk_slot( closed[i]->vnum ) )
            walk_closed_gen[closed[i]->vnum] = walk_generation;

    if ( !walk_room_ok( ch, target, target ) )
        return -1;

    flying = IS_AFFECTED(ch, AFF_FLYING) || IS_IMMORTAL(ch);
    boat   = IS_IMMORTAL(ch) || walk_has_boat( ch );

    walk_heap_size = 0;
    walk_seen_gen[src->vnum] = walk_generation;
    walk_cost[src->vnum] = 0;
    walk_done[src->vnum] = true;

    nstart = walk_moves( ch, src, target, start, flying, boat );
    for ( i = 0; i < nstart; i++ )
    {
        int v = start[i].to->vnum;

        if ( walk_seen_gen[v] == walk_generation && walk_cost[v] <= start[i].cost )
            continue;
        walk_seen_gen[v] = walk_generation;
        walk_cost[v] = start[i].cost;
        walk_first[v] = (short)i;
        walk_done[v] = false;
        walk_heap_push( start[i].cost, start[i].to );
    }

    while ( walk_heap_size > 0 )
    {
        WALK_HEAP_NODE node = walk_heap_pop();
        ROOM_INDEX_DATA *here = node.room;
        int n, j;

        if ( walk_done[here->vnum] || node.cost > walk_cost[here->vnum] )
            continue;
        walk_done[here->vnum] = true;

        if ( here == target )
        {
            *first = start[walk_first[here->vnum]];
            return node.cost;
        }

        n = walk_moves( ch, here, target, moves, flying, boat );
        for ( j = 0; j < n; j++ )
        {
            int v = moves[j].to->vnum;
            int cost = node.cost + moves[j].cost;

            if ( walk_seen_gen[v] == walk_generation
            &&   ( walk_done[v] || walk_cost[v] <= cost ) )
                continue;
            walk_seen_gen[v] = walk_generation;
            walk_cost[v] = cost;
            walk_first[v] = walk_first[here->vnum];
            walk_done[v] = false;
            walk_heap_push( cost, moves[j].to );
        }
    }

    return -1;
}


/*
 * Every room this character could walk to from where they stand, by the
 * rules walk_find walks by: walk_find with no target, run to exhaustion.
 * walkto_reached() then answers for any room, until the next search.
 *
 * The quest master asks it before choosing a target. It used to choose
 * from every suitable mobile in the world, and sent Alaric to a Storage
 * Room in the Valley of the Elves that no way he could walk reached --
 * which WALKTO QUEST, built on the same search, then could not find a way
 * to either (bug report, 2026-10-07).
 */
void walkto_mark_reachable( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *src = ch->in_room;
    ROOM_INDEX_DATA *closed[WALK_MAX_CLOSED];
    WALK_MOVE moves[WALK_MAX_MOVES];
    bool flying, boat;
    int nclosed, i;

    if ( ++walk_generation == 0 )
    {
        memset( walk_seen_gen, 0, sizeof(walk_seen_gen) );
        memset( walk_closed_gen, 0, sizeof(walk_closed_gen) );
        walk_generation = 1;
    }
    if ( src == NULL || !walk_slot( src->vnum ) )
        return;

    nclosed = guild_closed_rooms( ch, closed, WALK_MAX_CLOSED );
    for ( i = 0; i < nclosed; i++ )
        if ( closed[i] != NULL && walk_slot( closed[i]->vnum ) )
            walk_closed_gen[closed[i]->vnum] = walk_generation;

    flying = IS_AFFECTED(ch, AFF_FLYING) || IS_IMMORTAL(ch);
    boat   = IS_IMMORTAL(ch) || walk_has_boat( ch );

    walk_heap_size = 0;
    walk_seen_gen[src->vnum] = walk_generation;
    walk_cost[src->vnum] = 0;
    walk_done[src->vnum] = false;
    walk_heap_push( 0, src );

    while ( walk_heap_size > 0 )
    {
        WALK_HEAP_NODE node = walk_heap_pop();
        ROOM_INDEX_DATA *here = node.room;
        int n, j;

        if ( walk_done[here->vnum] || node.cost > walk_cost[here->vnum] )
            continue;
        walk_done[here->vnum] = true;

        n = walk_moves( ch, here, NULL, moves, flying, boat );
        for ( j = 0; j < n; j++ )
        {
            int v = moves[j].to->vnum;
            int cost = node.cost + moves[j].cost;

            if ( walk_seen_gen[v] == walk_generation
            &&   ( walk_done[v] || walk_cost[v] <= cost ) )
                continue;
            walk_seen_gen[v] = walk_generation;
            walk_cost[v] = cost;
            walk_done[v] = false;
            walk_heap_push( cost, moves[j].to );
        }
    }
}

/* Whether the last walkto_mark_reachable() reached this room. */
bool walkto_reached( ROOM_INDEX_DATA *room )
{
    return room != NULL && walk_slot( room->vnum )
        && walk_seen_gen[room->vnum] == walk_generation
        && walk_done[room->vnum];
}


/* ---------------------------------------------------------------------
 * Walking it.
 * ------------------------------------------------------------------- */

static const char *walkto_dest_name( CHAR_DATA *ch )
{
    int i = ch->pcdata->walkto_dest;
    ROOM_INDEX_DATA *room;

    if ( i >= 0 && i < walkto_count && walkto_dests[i].vnum == ch->pcdata->walkto_vnum )
        return walkto_dests[i].name;
    room = get_room_index( ch->pcdata->walkto_vnum );
    return room != NULL ? room->name : "where you were going";
}

void walkto_clear( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    ch->pcdata->walkto_vnum   = 0;
    ch->pcdata->walkto_dest   = -1;
    ch->pcdata->walkto_steps  = 0;
    ch->pcdata->walkto_waited = 0;
    ch->pcdata->walkto_expect = 0;
}

static void walkto_stop( CHAR_DATA *ch, const char *msg )
{
    walkto_clear( ch );
    if ( msg != NULL && msg[0] != '\0' )
        send_to_char( msg, ch );
}

static void walkto_arrive( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "You have arrived at %s.\n\r",
              walkto_dest_name( ch ) );
    walkto_stop( ch, buf );
}

/* "2.rope": how get_obj_here will find exactly this object. */
static void walk_object_arg( CHAR_DATA *ch, OBJ_DATA *obj, char *out, size_t size )
{
    char name[MAX_INPUT_LENGTH];
    char word[MAX_INPUT_LENGTH];
    OBJ_DATA *o;
    int count = 0;

    toc_strlcpy( name, obj->name != NULL ? obj->name : "", sizeof(name) );
    one_argument( name, word );
    for ( o = ch->in_room->contents; o != NULL; o = o->next_content )
    {
        if ( can_see_obj( ch, o ) && is_name( word, o->name ) )
            count++;
        if ( o == obj )
            break;
    }
    snprintf( out, size, "%d.%.60s", UMAX( count, 1 ), word );
}

/* One step, or one pulse of waiting. */
static void walkto_step( CHAR_DATA *ch )
{
    PC_DATA *pc = ch->pcdata;
    ROOM_INDEX_DATA *here = ch->in_room;
    ROOM_INDEX_DATA *target;
    WALK_MOVE move;
    int cost;

    if ( here == NULL )
    {
        walkto_clear( ch );
        return;
    }

    if ( ( target = get_room_index( pc->walkto_vnum ) ) == NULL )
    {
        walkto_stop( ch, "You have lost the way, and stop walking.\n\r" );
        return;
    }

    /* Moved by something other than the walk -- a recall, a summons, a
       death, a leader you follow. That is the end of this walk, unless
       the room it left was one that carries you on: then being carried
       was the plan, or at worst a detour the next search starts from. */
    if ( pc->walkto_expect != 0 && here->vnum != pc->walkto_expect )
    {
        ROOM_INDEX_DATA *was = get_room_index( pc->walkto_expect );

        if ( was == NULL
        ||   !IS_SET(was->room_flags, ROOM_TELEPORT | ROOM_RIVER) )
        {
            walkto_stop( ch, "You have been taken off your path, and stop walking.\n\r" );
            return;
        }
        pc->walkto_expect = here->vnum;
        pc->walkto_waited = 0;
    }

    if ( here == target )
    {
        walkto_arrive( ch );
        return;
    }
    if ( ch->fighting != NULL )
    {
        walkto_stop( ch, "You stop walking to fight.\n\r" );
        return;
    }
    if ( ch->position != POS_STANDING )
    {
        walkto_stop( ch, "You stop walking.\n\r" );
        return;
    }

    if ( ( cost = walk_find( ch, target, &move ) ) < 0 )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf),
                  "You can find no way on to %s from here, and stop walking.\n\r",
                  walkto_dest_name( ch ) );
        walkto_stop( ch, buf );
        return;
    }
    if ( cost == 0 )
    {
        walkto_arrive( ch );
        return;
    }

    if ( move.kind == WALK_WAIT )
    {
        /* Stand still and let the room carry you, looking again once a
           second rather than every pulse. */
        if ( ++pc->walkto_waited > WALKTO_MAX_WAIT )
            walkto_stop( ch, "Nothing has carried you on, and you stop waiting.\n\r" );
        else
            WAIT_STATE( ch, PULSE_PER_SECOND );
        return;
    }

    if ( ++pc->walkto_steps > WALKTO_MAX_STEPS )
    {
        walkto_stop( ch, "You have walked a long way without arriving, and stop.\n\r" );
        return;
    }

    /* walk_room_ok already refused it; this is the belt to those braces. */
    if ( move.to == NULL || IS_SET(move.to->room_flags, ROOM_DT) )
    {
        walkto_stop( ch, "You stop walking.\n\r" );
        return;
    }

    if ( move.kind == WALK_OBJECT )
    {
        char arg[MAX_INPUT_LENGTH];

        walk_object_arg( ch, move.obj, arg, sizeof(arg) );
        if ( move.obj->item_type == ITEM_PORTAL && move.obj->value[0] == 1
        &&   !IS_IMMORTAL(ch) )
            act( "You pay the 500 gold $p asks.", ch, move.obj, NULL, TO_CHAR );
        if ( move.obj->item_type == ITEM_PORTAL )
            do_enter( ch, arg );
        else
            do_manipulate( ch, arg );
    }
    else
    {
        EXIT_DATA *pexit = here->exit[move.door];

        if ( IS_SET(pexit->exit_info, EX_CLOSED | EX_SECRET) )
        {
            char word[MAX_INPUT_LENGTH];

            if ( IS_SET(pexit->exit_info, EX_SECRET) )
            {
                char name[MAX_INPUT_LENGTH];

                toc_strlcpy( name, pexit->keyword, sizeof(name) );
                one_argument( name, word );
            }
            else
                toc_strlcpy( word, dir_name[move.door], sizeof(word) );

            do_open( ch, word );
            if ( ch->in_room != here )
            {
                walkto_clear( ch );     /* whatever was behind it moved them */
                return;
            }
            if ( IS_SET(pexit->exit_info, EX_CLOSED | EX_SECRET) )
            {
                walkto_stop( ch, "The way is shut, and you stop walking.\n\r" );
                return;
            }
            if ( ch->fighting != NULL )
            {
                walkto_stop( ch, "You stop walking to fight.\n\r" );
                return;
            }
        }
        /* The player's own walk: each step is play (act_comm.c). */
        afk_typed_mover = ch;
        move_char( ch, move.door, false );
        afk_typed_mover = NULL;
    }

    if ( ch->in_room == NULL )
    {
        walkto_clear( ch );
        return;
    }
    if ( ch->in_room == here )
    {
        /* Refused: move_char, the portal or the guard has said why. */
        walkto_stop( ch, "You stop walking.\n\r" );
        return;
    }

    pc->walkto_expect = ch->in_room->vnum;
    pc->walkto_waited = 0;
    WAIT_STATE( ch, WALKTO_STEP_PULSES );

    if ( ch->in_room == target )
        walkto_arrive( ch );
}

/* Every pulse: each walker who is not lagged takes a step. */
void walkto_update( void )
{
    DESCRIPTOR_DATA *d, *d_next;

    for ( d = descriptor_list; d != NULL; d = d_next )
    {
        CHAR_DATA *ch;

        d_next = d->next;
        if ( d->connected != CON_PLAYING || ( ch = d->character ) == NULL
        ||   IS_NPC(ch) || ch->pcdata == NULL || ch->pcdata->walkto_vnum == 0 )
            continue;

        /* A command is waiting: let it run. Typing one stops the walk
           (walkto_interrupt), so this only holds the step back a pulse. */
        if ( d->incomm[0] != '\0' )
            continue;

        /* The input loop only counts lag down when there is input to
           hold back, and a walker typing nothing has none. */
        if ( ch->wait > 0 )
        {
            --ch->wait;
            continue;
        }

        {
            const char *was = playlog_reason( "walkto" );

            walkto_step( ch );
            playlog_reason( was );
        }
    }
}

/*
 * A typed line while walking. Anything but WALKTO itself stops the walk
 * before it runs, so a player is never carried on through a fight they
 * started or past the shop they stopped to look at. A blank line is just
 * asking for the prompt, and leaves the walk going.
 */
void walkto_interrupt( CHAR_DATA *ch, const char *line )
{
    char copy[MAX_INPUT_LENGTH];
    char word[MAX_INPUT_LENGTH];
    int cmd;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ch->pcdata->walkto_vnum == 0 || line == NULL )
        return;

    toc_strlcpy( copy, line, sizeof(copy) );
    one_argument( copy, word );
    if ( word[0] == '\0' )
        return;

    cmd = cmd_tab_sn_lookup( word, get_trust( ch ) );
    if ( cmd >= 0 && ( cmd_table[cmd].do_fun == do_walkto
                    || cmd_table[cmd].do_fun == do_stop ) )
        return;

    walkto_stop( ch, "You stop walking.\n\r" );
}


/* ---------------------------------------------------------------------
 * Naming a place.
 * ------------------------------------------------------------------- */

/* Lower-case words of letters and digits, one space apart: "Wyvern's
   Tower (Tyrst)" is "wyverns tower tyrst". */
static void walk_words( const char *src, char *dst, size_t size )
{
    size_t n = 0;
    bool space = false;

    if ( size == 0 )
        return;
    for ( ; src != NULL && *src != '\0' && n + 1 < size; src++ )
    {
        unsigned char c = (unsigned char)*src;

        if ( isalnum( c ) )
        {
            if ( space && n > 0 && n + 2 < size )
                dst[n++] = ' ';
            space = false;
            dst[n++] = (char)LOWER( c );
        }
        else if ( c == '\'' )
            continue;
        else
            space = true;
    }
    dst[n] = '\0';
}

static bool walk_is_filler( const char *word )
{
    return !str_cmp( word, "the" ) || !str_cmp( word, "of" )
        || !str_cmp( word, "a" ) || !str_cmp( word, "an" )
        || !str_cmp( word, "to" );
}

/* Whether every word of want starts some word of hay. */
static bool walk_words_match( const char *want, const char *hay )
{
    char wbuf[MAX_INPUT_LENGTH];
    char *w = wbuf;
    bool any = false;

    toc_strlcpy( wbuf, want, sizeof(wbuf) );
    while ( *w != '\0' )
    {
        char word[MAX_INPUT_LENGTH];
        const char *h = hay;
        bool found = false;

        w = one_argument( w, word );
        if ( word[0] == '\0' || walk_is_filler( word ) )
            continue;
        any = true;
        while ( *h != '\0' )
        {
            size_t len = strlen( word );

            if ( !strncmp( h, word, len ) )
            {
                found = true;
                break;
            }
            h = strchr( h, ' ' );
            if ( h == NULL )
                break;
            h++;
        }
        if ( !found )
            return false;
    }
    return any;
}

/* 3 an exact name, 2 the start of a name, 1 every word found, 0 none. */
static int walk_quality( const WALKTO_DEST *d, const char *want )
{
    char name[256];
    char hay[512];
    char words[256];

    walk_words( d->name, name, sizeof(name) );
    if ( !strcmp( name, want ) )
        return 3;
    if ( !str_prefix( want, name ) )
        return 2;
    snprintf( hay, sizeof(hay), "%s %s %s", d->name, d->place, d->keywords );
    walk_words( hay, words, sizeof(words) );
    return walk_words_match( want, words ) ? 1 : 0;
}

/* Where WALKTO would take you to find the trainer called name ("Soul
   Trapper", or a short description such as "Seraloi, the lost."), for
   GAINLIST (abilities.c): the place into place, and what to type after
   WALKTO into walk. False when WALKTO has no such trainer. */
bool walkto_trainer_place( const char *name, char *place, size_t place_size,
                           char *walk, size_t walk_size )
{
    char want[256];
    char have[256];
    int i;

    walk_words( name, want, sizeof(want) );
    if ( want[0] == '\0' )
        return false;
    for ( i = 0; i < walkto_count; i++ )
    {
        const WALKTO_DEST *d = &walkto_dests[i];
        const char *paren = strchr( d->name, '(' );
        char bare[96];

        if ( strcmp( d->kind, "trainer" ) && strcmp( d->kind, "clerk" ) )
            continue;
        toc_strlcpy( bare, d->name, sizeof(bare) );
        if ( paren != NULL && (size_t)( paren - d->name ) < sizeof(bare) )
            bare[paren - d->name] = '\0';
        walk_words( bare, have, sizeof(have) );
        if ( strcmp( have, want ) )
            continue;
        toc_strlcpy( place, d->place, place_size );
        toc_strlcpy( walk, have, walk_size );
        return true;
    }
    return false;
}

/* The best match for what was typed, or -1. *also counts the others
   that matched as well, and others[] names up to three of them. */
static int walkto_find( const char *argument, int *also, int others[3] )
{
    char want[MAX_INPUT_LENGTH];
    int best = -1, best_q = 0, i;

    *also = 0;
    walk_words( argument, want, sizeof(want) );
    if ( want[0] == '\0' )
        return -1;

    for ( i = 0; i < walkto_count; i++ )
    {
        int q = walk_quality( &walkto_dests[i], want );

        if ( q == 0 )
            continue;
        if ( q > best_q )
        {
            best = i;
            best_q = q;
            *also = 0;
        }
        else if ( q == best_q )
        {
            if ( *also < 3 )
                others[*also] = i;
            (*also)++;
        }
    }
    return best;
}


/*
 * An area built in game (ANEW) whose name the words match: its lowest
 * room, and the area's name in *name. Asked only when no published place
 * matches, so a built area cannot take a name from the shipped world.
 */
static ROOM_INDEX_DATA *walkto_built_area( const char *argument, const char **name )
{
    char want[MAX_INPUT_LENGTH];
    char hay[MAX_INPUT_LENGTH];
    AREA_DATA *pArea;

    walk_words( argument, want, sizeof(want) );
    if ( want[0] == '\0' )
        return NULL;

    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        int vnum;

        if ( !area_is_built( pArea ) || pArea->name == NULL )
            continue;
        walk_words( pArea->name, hay, sizeof(hay) );
        if ( !walk_words_match( want, hay ) )
            continue;
        for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
        {
            ROOM_INDEX_DATA *room = get_room_index( vnum );

            if ( room != NULL && room->area == pArea )
            {
                *name = pArea->name;
                return room;
            }
        }
    }
    return NULL;
}


/*
 * The entrance room of the area named by argument, for GOTO, GATE, PORTAL
 * and EARTH TRAVEL (owner, 2026-12-01), and the area's name into name.
 * WALKTO's own list: an 'area' row of walkto.dat, matched as WALKTO
 * matches (an exact name, the start of one, or every word) against the
 * name without its builder's parenthesis, so a builder's name is not an
 * area's; then an area built in game. NULL when nothing matches. The
 * callers try a character first: a name always wins over an area.
 */
ROOM_INDEX_DATA *walkto_area_entrance( const char *argument, char *name, size_t size )
{
    char want[MAX_INPUT_LENGTH];
    const char *built_name = NULL;
    ROOM_INDEX_DATA *room;
    int best = -1, best_q = 0, i;

    if ( size > 0 )
        name[0] = '\0';
    walk_words( argument, want, sizeof(want) );
    if ( strlen( want ) < 2 )
        return NULL;

    for ( i = 0; i < walkto_count; i++ )
    {
        char bare[96];
        char have[256];
        char *paren;
        int q;

        if ( str_cmp( walkto_dests[i].kind, "area" ) )
            continue;
        toc_strlcpy( bare, walkto_dests[i].name, sizeof(bare) );
        if ( ( paren = strrchr( bare, '(' ) ) != NULL && paren > bare )
            *paren = '\0';
        walk_words( bare, have, sizeof(have) );
        if ( !strcmp( have, want ) )
            q = 3;
        else if ( !str_prefix( want, have ) )
            q = 2;
        else
            q = walk_words_match( want, have ) ? 1 : 0;
        if ( q > best_q )
        {
            best = i;
            best_q = q;
        }
    }

    if ( best >= 0 && ( room = get_room_index( walkto_dests[best].vnum ) ) != NULL )
    {
        toc_strlcpy( name, walkto_dests[best].name, size );
        return room;
    }
    if ( ( room = walkto_built_area( argument, &built_name ) ) != NULL )
    {
        toc_strlcpy( name, built_name != NULL ? built_name : "", size );
        return room;
    }
    return NULL;
}


/* ---------------------------------------------------------------------
 * The lists.
 * ------------------------------------------------------------------- */

/* Append item to a comma-separated list in out, wrapping lines at 76
   columns under an indent. */
static void walk_wrap( DString *out, size_t *col, const char *item,
                       bool first, int indent )
{
    size_t len = strlen( item );

    if ( !first )
    {
        dstring_append_cstr( out, "," );
        (*col)++;
        if ( *col + 1 + len > 76 )
        {
            int i;

            dstring_append_cstr( out, "\n\r" );
            for ( i = 0; i < indent; i++ )
                dstring_append_cstr( out, " " );
            *col = (size_t)indent;
        }
        else
        {
            dstring_append_cstr( out, " " );
            (*col)++;
        }
    }
    dstring_append_cstr( out, item );
    *col += len;
}

/* A trainer's name without the "(place)" the list already heads it with. */
static void walk_short_name( const WALKTO_DEST *d, char *out, size_t size )
{
    char suffix[96];
    size_t nlen = strlen( d->name ), slen;

    toc_strlcpy( out, d->name, size );
    snprintf( suffix, sizeof(suffix), " (%s)", d->place );
    slen = strlen( suffix );
    if ( d->place[0] != '\0' && nlen > slen
    &&   !strcmp( d->name + nlen - slen, suffix ) && nlen - slen < size )
        out[nlen - slen] = '\0';
}

static void walkto_show_summary( CHAR_DATA *ch )
{
    DString out;
    size_t col;
    bool first;
    int i;

    /* One screen, sent whole (never paged): walk_wrap builds in a DString,
       bounded like every listing, though this one is a few lines. */
    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    dstring_append_cstr( &out,
        "WALKTO <place> walks you there from wherever you are standing.\n\r"
        "WALKTO STOP, or any other command, stops you on the way.\n\r\n\r" );

    dstring_append_cstr( &out, "Places:      " );
    col = 13;
    first = true;
    for ( i = 0; i < walkto_count; i++ )
        if ( !str_cmp( walkto_dests[i].kind, "place" )
        ||   !str_cmp( walkto_dests[i].kind, "clerk" ) )
        {
            walk_wrap( &out, &col, walkto_dests[i].name, first, 13 );
            first = false;
        }
    dstring_append_cstr( &out, "\n\rGuild halls: " );
    col = 13;
    first = true;
    for ( i = 0; i < walkto_count; i++ )
        if ( !str_cmp( walkto_dests[i].kind, "guild" ) )
        {
            walk_wrap( &out, &col, walkto_dests[i].name, first, 13 );
            first = false;
        }
    dstring_append_cstr( &out,
        "\n\r\n\rWALKTO GUILDS, WALKTO TRAINERS and WALKTO AREAS list the rest.\n\r"
        "Name a place by any part of its name: WALKTO NECRO MASTER.\n\r" );
    send_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

static void walkto_show_guilds( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH * 2];
    char line[MAX_STRING_LENGTH];
    int i;

    toc_strlcpy( buf, "Guild halls, and who the guards let in:\n\r", sizeof(buf) );
    for ( i = 0; i < walkto_count; i++ )
    {
        const WALKTO_DEST *d = &walkto_dests[i];

        if ( !str_cmp( d->kind, "guild" ) )
            snprintf( line, sizeof(line), "  %-36s %s\n\r", d->name,
                      d->who[0] != '\0' ? d->who : "anyone" );
        else if ( !str_cmp( d->kind, "clerk" ) )
            snprintf( line, sizeof(line), "  %-36s %s\n\r", d->name,
                      "joins you to a guild" );
        else
            continue;
        toc_strlcat( buf, line, sizeof(buf) );
    }
    toc_strlcat( buf, "WALKTO TRAINERS names everyone who teaches inside them.\n\r",
                 sizeof(buf) );
    send_to_char( buf, ch );
}

static void walkto_show_trainers( CHAR_DATA *ch )
{
    DString out;
    char place[64];
    char name[96];
    size_t col = 0;
    bool first = true;
    bool cut = false;
    int i;

    /* A bounded DString, never a fixed array (growable output buffers):
       16K of it cut the list short once the world held enough trainers. */
    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    dstring_append_cstr( &out, "Guildmasters and trainers, by where they are:\n\r" );
    place[0] = '\0';
    for ( i = 0; i < walkto_count; i++ )
    {
        const WALKTO_DEST *d = &walkto_dests[i];

        if ( str_cmp( d->kind, "trainer" ) )
            continue;
        /* Room kept for this name, its heading and the closing lines. */
        if ( !dstring_fits( &out, 2 * MAX_STRING_LENGTH ) )
        {
            cut = true;
            break;
        }
        if ( strcmp( place, d->place ) )
        {
            char head[256];

            toc_strlcpy( place, d->place, sizeof(place) );
            snprintf( head, sizeof(head), "%s%s%s%s:\n\r    ",
                      first ? "" : "\n\r",
                      place[0] != '\0' ? place : "Elsewhere",
                      d->who[0] != '\0' ? " -- " : "",
                      d->who );
            dstring_append_cstr( &out, head );
            col = 4;
            first = true;
        }
        walk_short_name( d, name, sizeof(name) );
        walk_wrap( &out, &col, name, first, 4 );
        first = false;
    }
    if ( cut || out.truncated )
        dstring_append_cstr( &out, ",\n\r    ... and more than one list holds." );
    dstring_append_cstr( &out,
        "\n\rTEACHLIST and GAINLIST say which of them will teach you.\n\r" );
    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

static void walkto_show_areas( CHAR_DATA *ch )
{
    DString out;
    char cell[64];
    bool cut = false;
    int i, n = 0;

    /* A bounded DString, never a fixed array (growable output buffers). */
    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    dstring_append_cstr( &out,
        "Areas you can walk to (HELP WALKTO says how far each is):\n\r" );
    for ( i = 0; i < walkto_count; i++ )
    {
        const WALKTO_DEST *d = &walkto_dests[i];
        char *paren;

        if ( str_cmp( d->kind, "area" ) )
            continue;
        /* Room kept for this cell and the closing lines. */
        if ( !dstring_fits( &out, MAX_STRING_LENGTH ) )
        {
            cut = true;
            break;
        }
        /* "Moria (Alfa)": the builder's name is the help's business. */
        toc_strlcpy( cell, d->name, sizeof(cell) );
        if ( ( paren = strrchr( cell, '(' ) ) != NULL && paren > cell )
        {
            *paren = '\0';
            while ( paren > cell && paren[-1] == ' ' )
                *--paren = '\0';
        }
        if ( strlen( cell ) > 25 )
            cell[25] = '\0';
        {
            char item[64];

            snprintf( item, sizeof(item), "%-26s", cell );
            dstring_append_cstr( &out, item );
        }
        if ( ++n % 3 == 0 )
            dstring_append_cstr( &out, "\n\r" );
    }
    if ( n % 3 != 0 )
        dstring_append_cstr( &out, "\n\r" );
    if ( cut || out.truncated )
        dstring_append_cstr( &out, "... and more areas than one list holds.\n\r" );
    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}


/* ---------------------------------------------------------------------
 * The command.
 * ------------------------------------------------------------------- */

/* The published entrance of the area a room is in, or -1. */
static int walkto_area_dest( AREA_DATA *area )
{
    ROOM_INDEX_DATA *entry;
    int i;

    if ( area == NULL )
        return -1;
    for ( i = 0; i < walkto_count; i++ )
    {
        if ( str_cmp( walkto_dests[i].kind, "area" ) )
            continue;
        if ( ( entry = get_room_index( walkto_dests[i].vnum ) ) != NULL
        &&   entry->area == area )
            return i;
    }
    return -1;
}

/*
 * The name a player types to WALKTO the published area at walkto_dests[i]:
 * its name without the builder's parenthesis ("Moria (Alfa)" is MORIA), as
 * WALKTO AREAS shows it, when WALKTO still finds that area alone by it;
 * else the whole name; false when neither finds it alone.
 */
static bool walkto_dest_walk_name( int i, char *out, size_t size )
{
    char shown[ADVENTURE_PLACE_LEN];
    char *paren;
    int also, others[3];

    toc_strlcpy( shown, walkto_dests[i].name, sizeof(shown) );
    if ( ( paren = strrchr( shown, '(' ) ) != NULL && paren > shown )
    {
        *paren = '\0';
        while ( paren > shown && paren[-1] == ' ' )
            *--paren = '\0';
    }
    if ( walkto_find( shown, &also, others ) != i || also != 0 )
        toc_strlcpy( shown, walkto_dests[i].name, sizeof(shown) );
    if ( walkto_find( shown, &also, others ) != i || also != 0 )
        return false;
    toc_strlcpy( out, shown, size );
    return true;
}

/* Whether WALKTO could walk this character to the published entrance of
   destination i from where they stand now (or they are there): the same
   search a walk makes, so a suggestion never names a place it would then
   answer "no way" to. */
static bool walkto_dest_reachable( CHAR_DATA *ch, int i )
{
    ROOM_INDEX_DATA *target = get_room_index( walkto_dests[i].vnum );
    WALK_MOVE move;

    return target != NULL && walk_find( ch, target, &move ) >= 0;
}

/* Whether WALKTO can walk the character to an area's entrance now. */
bool walkto_area_reachable( CHAR_DATA *ch, AREA_DATA *area )
{
    int i = walkto_area_dest( area );

    return i >= 0 && walkto_dest_reachable( ch, i );
}

/* What to type after WALKTO to reach an area's published entrance (HUNTING,
   hunting.c), or false when WALKTO publishes none for it. */
bool walkto_area_walk_name( AREA_DATA *area, char *out, size_t size )
{
    int i = walkto_area_dest( area );

    return i >= 0 && walkto_dest_walk_name( i, out, size );
}

/*
 * ADVENTURE's places at the character's level (adventure.c, 2026-11-15).
 * Only what WALKTO already publishes -- the areas HELP WALKTO lists -- so
 * nothing hidden is ever named; each name is checked to be one WALKTO
 * finds as this area again. The range is the one the area's own name
 * opens with ("{ 5 15} Raff Gangland"); an area without one, Hyrule (its
 * own campaign, with its own guide) and an entrance this character may
 * not walk into (a death trap, a room they cannot see, a newbie room past
 * level 10) are left out. What the
 * character has done is read from the achievements' sets: entered
 * (ACH_SET_AREAS) and walked end to end (ACH_SET_EXPLORED_AREAS).
 */
static bool adventure_range( const char *name, int *low, int *high )
{
    const char *p = name;
    long lo, hi;
    char *end;

    if ( p == NULL || *p != '{' )
        return false;
    lo = strtol( p + 1, &end, 10 );
    if ( end == p + 1 )
        return false;
    p = end;
    hi = strtol( p, &end, 10 );
    if ( end == p || *end != '}' || lo < 1 || hi < lo || hi > MAX_LEVEL )
        return false;
    *low = (int) lo;
    *high = (int) hi;
    return true;
}

/* The level range an area's name opens with, for EXPEDITION (errand.c). */
bool walkto_area_level_range( AREA_DATA *area, int *low, int *high )
{
    return area != NULL && adventure_range( area->name, low, high );
}

int walkto_adventure_areas( CHAR_DATA *ch, char names[][ADVENTURE_PLACE_LEN],
                            int kind[], int max )
{
    int pass, i, n = 0;

    if ( ch == NULL || IS_NPC(ch) || max <= 0 )
        return 0;
    for ( pass = ADVENTURE_NEW; pass <= ADVENTURE_UNWALKED && n < max; pass++ )
        for ( i = 0; i < walkto_count && n < max; i++ )
        {
            const WALKTO_DEST *d = &walkto_dests[i];
            ROOM_INDEX_DATA *entry;
            char shown[ADVENTURE_PLACE_LEN];
            long id;
            int low, high;

            if ( str_cmp( d->kind, "area" )
            ||   ( entry = get_room_index( d->vnum ) ) == NULL || entry->area == NULL
            ||   walk_is_hyrule( entry )
            ||   !adventure_range( entry->area->name, &low, &high )
            ||   ch->level < low || ch->level > high
            ||   IS_SET(entry->room_flags, ROOM_DT)
            ||   !can_see_room( ch, entry ) || newbie_room_refuses( ch, entry ) )
                continue;
            id = achievement_area_id( entry->area );
            if ( achievement_set_has( ch, ACH_SET_EXPLORED_AREAS, id ) )
                continue;
            if ( ( pass == ADVENTURE_NEW ) == achievement_set_has( ch, ACH_SET_AREAS, id ) )
                continue;
            if ( !walkto_dest_walk_name( i, shown, sizeof(shown) )
            ||   !walkto_dest_reachable( ch, i ) )
                continue;
            toc_strlcpy( names[n], shown, ADVENTURE_PLACE_LEN );
            kind[n] = pass;
            n++;
        }
    return n;
}

/*
 * STOP, and STOP WALK: what a player types to end a walk (play journal,
 * 2026-11-08: Trentlin typed both during a walk and was told Huh?).
 * WALKTO's walk ends here; a walk a client makes, typing the steps
 * itself, is the client's to stop, and the Times of Chaos Mudlet package
 * answers STOP itself while it walks.
 */
void do_stop( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    if ( ch->pcdata->walkto_vnum != 0 )
    {
        walkto_stop( ch, "You stop walking.\n\r" );
        return;
    }
    send_to_char( "You are not walking anywhere. A walk your client makes"
                  " for you stops with the client's own command (WALK STOP"
                  " in the Times of Chaos Mudlet package).\n\r", ch );
}

/* Hermie (MOB_VNUM_SPELLUP) where she stands, or NULL. */
static CHAR_DATA *walkto_hermie( void )
{
    CHAR_DATA *mob;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, mob )
    {
        if ( IS_NPC(mob) && mob->pIndexData != NULL && mob->in_room != NULL
          && mob->pIndexData->vnum == MOB_VNUM_SPELLUP )
            return mob;
    }
    return NULL;
}

void do_walkto( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char want[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    ROOM_INDEX_DATA *target;
    WALK_MOVE move;
    const char *name;
    const char *who;
    int found, also, others[3], cost, i;
    size_t len;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
    {
        send_to_char( "Only players can walk to places.\n\r", ch );
        return;
    }

    while ( isspace( (unsigned char)*argument ) )
        argument++;
    toc_strlcpy( want, argument, sizeof(want) );
    len = strlen( want );
    while ( len > 0 && isspace( (unsigned char)want[len - 1] ) )
        want[--len] = '\0';
    argument = want;
    one_argument( argument, arg );

    if ( walkto_count == 0 )
    {
        send_to_char( "Nobody has told you where anything is.\n\r", ch );
        return;
    }

    if ( arg[0] == '\0' )
    {
        walkto_show_summary( ch );
        return;
    }
    if ( !str_cmp( argument, "stop" ) )
    {
        if ( ch->pcdata->walkto_vnum == 0 )
            send_to_char( "You are not walking anywhere.\n\r", ch );
        else
            walkto_stop( ch, "You stop walking.\n\r" );
        return;
    }
    if ( !str_cmp( argument, "guild" ) || !str_cmp( argument, "guilds" ) )
    {
        walkto_show_guilds( ch );
        return;
    }
    if ( !str_cmp( argument, "trainer" ) || !str_cmp( argument, "trainers" )
    ||   !str_cmp( argument, "guildmasters" ) )
    {
        walkto_show_trainers( ch );
        return;
    }
    if ( !str_cmp( argument, "area" ) || !str_cmp( argument, "areas" ) )
    {
        walkto_show_areas( ch );
        return;
    }

    /* Any other WALKTO replaces the walk under way, whether or not it
       finds somewhere to go. */
    if ( ch->pcdata->walkto_vnum != 0 )
        walkto_clear( ch );

    if ( is_number( argument ) && is_staff( ch ) )
    {
        int vnum;

        /* Staff may name a room by number; nobody else, since a vnum is
           no name a player is ever shown. */
        found = -1;
        also = 0;
        if ( !parse_int( argument, INT_MIN, INT_MAX, &vnum )
          || ( target = get_room_index( vnum ) ) == NULL )
        {
            send_to_char( "No room has that number.\n\r", ch );
            return;
        }
        name = target->name;
        who = "";
    }
    else if ( !str_cmp( argument, "quest" ) )
    {
        /* Where the quest master said the target was. A mobile may have
           wandered on since; this walks staff to the room it was named
           in. A mortal is walked to the area's entrance and no further
           (owner, 2026-10-20: finding the quarry from the quest
           master's directions is the quest). It used to refuse mortals
           outright, and "WALKTO QUEST is for immortals" read to Trentlin
           (2026-10-24) as though the area walk was staff-only too. */
        found = -1;
        also = 0;
        if ( !IS_SET(ch->act, PLR_QUESTOR) || ch->questroom <= 0
        ||   ( target = get_room_index( ch->questroom ) ) == NULL )
        {
            send_to_char( "You are not on a quest.  The quest master gives "
                          "you one: AQUEST REQUEST.\n\r", ch );
            return;
        }
        name = target->name;
        who = "";
        if ( !is_staff( ch ) )
        {
            if ( ch->in_room != NULL && ch->in_room->area == target->area )
            {
                send_to_char( "You are already in the area your quest lies in; "
                              "the quarry is yours to find.\n\r", ch );
                return;
            }
            if ( ( found = walkto_area_dest( target->area ) ) < 0
            ||   ( target = get_room_index( walkto_dests[found].vnum ) ) == NULL )
            {
                send_to_char( "Your quest lies somewhere WALKTO has no road into.  "
                              "AQUEST INFO repeats the quest master's "
                              "directions.\n\r", ch );
                return;
            }
            name = walkto_dests[found].name;
            who = walkto_dests[found].who;
            send_to_char( "You will be walked to the area's entrance; the "
                          "quarry is yours to find.\n\r", ch );
        }
    }
    else if ( !str_cmp( argument, "hermie" ) )
    {
        /* The free healer stands wherever the staff, a restart, or a daily
           scheduled visit put her (BUFF HERMIE), so she is no fixed place
           in walkto.dat. */
        CHAR_DATA *hermie = walkto_hermie( );

        found = -1;
        also = 0;
        who = "";
        if ( hermie == NULL )
        {
            send_to_char( "Hermie is not in the world just now.  She visits the "
                          "center of Oak Tree Square for an hour at random times "
                          "during the day, or after a restart (HELP BUFF).\n\r", ch );
            return;
        }
        target = hermie->in_room;
        name = "Hermie";
    }
    else if ( !str_cmp( argument, "corpse" ) || !str_cmp( argument, "corpses" ) )
    {
        OBJ_DATA *obj;
        OBJ_DATA *found_corpse = NULL;
        LIST_ITERATOR iter;
        char mine[MAX_INPUT_LENGTH];

        found = -1;
        also = 0;
        who = "";
        snprintf( mine, sizeof(mine), "%s corpse", ch->name );
        FOR_EACH_OBJECT( iter, obj )
        {
            if ( obj->item_type != ITEM_CORPSE_PC )
                continue;
            if ( ( obj->owner != NULL && !str_cmp( obj->owner, ch->name ) )
              || ( obj->name != NULL && !str_cmp( obj->name, mine ) ) )
            {
                found_corpse = obj;
                break;
            }
        }
        if ( found_corpse == NULL )
        {
            send_to_char( "You have no corpse lying anywhere.\n\r", ch );
            return;
        }
        while ( found_corpse->in_obj != NULL )
            found_corpse = found_corpse->in_obj;
        if ( found_corpse->carried_by != NULL )
        {
            snprintf( buf, sizeof(buf), "Your corpse is being carried by %s.\n\r",
                      PERS( found_corpse->carried_by, ch ) );
            send_to_char( buf, ch );
            return;
        }
        if ( found_corpse->in_room == NULL )
        {
            send_to_char( "Your corpse cannot be located right now.\n\r", ch );
            return;
        }
        if ( found_corpse->in_room == ch->in_room )
        {
            send_to_char( "Your corpse is right here.\n\r", ch );
            return;
        }
        if ( dungeon_room_where( found_corpse->in_room ) != NULL )
        {
            snprintf( buf, sizeof(buf),
                      "Your corpse lies in %s, %s.  Use DUNGEON RETURN to re-enter your run, "
                      "or WALKTO DUNGEON for the entrance.\n\r",
                      found_corpse->in_room->name,
                      dungeon_room_where( found_corpse->in_room ) );
            send_to_char( buf, ch );
            return;
        }
        target = found_corpse->in_room;
        name = "your corpse";
        /* If the exact corpse room is behind a barrier or unreachable by BFS,
           fall back to walking to that area's published entrance. */
        if ( walk_find( ch, target, &move ) < 0
        &&   target->area != NULL
        &&   ( found = walkto_area_dest( target->area ) ) >= 0
        &&   get_room_index( walkto_dests[found].vnum ) != NULL )
        {
            snprintf( buf, sizeof(buf),
                      "Walking you to the entrance of %s; your corpse lies in %s.\n\r",
                      walkto_dests[found].name, target->name );
            send_to_char( buf, ch );
            target = get_room_index( walkto_dests[found].vnum );
            name = walkto_dests[found].name;
            who = walkto_dests[found].who;
        }
    }
    else if ( ( found = walkto_find( argument, &also, others ) ) < 0 )
    {
        /* Not a published place: perhaps an area built in game, which
           walkto.dat cannot list -- it is generated and committed, and
           built areas arrive by the state sync. */
        if ( ( target = walkto_built_area( argument, &name ) ) == NULL )
        {
            snprintf( buf, sizeof(buf),
                      "You know of nowhere called '%s'.  WALKTO lists the places.\n\r",
                      argument );
            send_to_char( buf, ch );
            return;
        }
        also = 0;
        who = "";
    }
    else
    {
        if ( ( target = get_room_index( walkto_dests[found].vnum ) ) == NULL )
        {
            send_to_char( "That place is not in the world just now.\n\r", ch );
            return;
        }
        name = walkto_dests[found].name;
        who = walkto_dests[found].who;
    }

    if ( ch->in_room == target )
    {
        snprintf( buf, sizeof(buf), "You are already at %s.\n\r", name );
        send_to_char( buf, ch );
        return;
    }
    if ( ch->fighting != NULL )
    {
        send_to_char( "Not while you are fighting.\n\r", ch );
        return;
    }
    if ( ch->position != POS_STANDING )
    {
        send_to_char( "You will have to stand up first.\n\r", ch );
        return;
    }

    if ( ( cost = walk_find( ch, target, &move ) ) < 0 )
    {
        if ( who[0] != '\0' )
            snprintf( buf, sizeof(buf),
                      "You can find no way to %s from here.  Only %s are let in.\n\r",
                      name, who );
        else
            snprintf( buf, sizeof(buf),
                      "You can find no way to %s from here that you can walk.\n\r",
                      name );
        send_to_char( buf, ch );
        return;
    }

    ch->pcdata->walkto_vnum   = target->vnum;
    tutorial_learned( ch, "walkto" );   /* a walk that set off: tutorial.c */
    feature_used( ch, FEAT_WALKTO );
    ch->pcdata->walkto_dest   = found;
    ch->pcdata->walkto_steps  = 0;
    ch->pcdata->walkto_waited = 0;
    ch->pcdata->walkto_expect = ch->in_room->vnum;

    snprintf( buf, sizeof(buf),
              "You set off for %s, about %d room%s away.\n\r"
              "WALKTO STOP, or any other command, stops you.\n\r",
              name, cost, cost == 1 ? "" : "s" );
    send_to_char( buf, ch );

    if ( also > 0 )
    {
        toc_strlcpy( buf, "Also called that:", sizeof(buf) );
        for ( i = 0; i < also && i < 3; i++ )
        {
            toc_strlcat( buf, i == 0 ? " " : ", ", sizeof(buf) );
            toc_strlcat( buf, walkto_dests[others[i]].name, sizeof(buf) );
        }
        if ( also > 3 )
            toc_strlcat( buf, ", and more", sizeof(buf) );
        toc_strlcat( buf, ".  Name more of it to choose.\n\r", sizeof(buf) );
        send_to_char( buf, ch );
    }
}
