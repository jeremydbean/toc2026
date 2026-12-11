/***************************************************************************
 * Hyrule's NES machinery: what the dungeon maps and compasses tell you,   *
 * the secret caves and what they give, the seals on hidden entrances, and *
 * what the items do in your hands.                                         *
 *                                                                          *
 * Movement, the dungeon gates and the small keys stay in act_move.c and    *
 * combat in fight.c; this file holds what the NES game did with the items  *
 * and the caves. The plan, and why each rule is the NES one, is in         *
 * wiki/hyrule-area.md; scripts/build_hyrule_area.py writes the objects     *
 * and rooms these rules read, and tests/test_hyrule_progression.py holds   *
 * the tables here to the generator's.                                      *
 ***************************************************************************/

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "merc.h"
#include "interp.h"
#include "dungeon_loot.h"
#include "dungeon_map.h"
#include "dstring.h"
#include "magic.h"

extern const char *dir_name[];
void    check_killer    ( CHAR_DATA *ch, CHAR_DATA *victim );

/* --------------------------------------------------------------------
 * Dungeon maps and compasses.
 *
 * Each dungeon's map is an ITEM_MAP with value[0] HYRULE_DUNGEON_MAP and
 * its compass one with HYRULE_DUNGEON_COMPASS; value[4] is the dungeon's
 * level. The map carries its floor plan as an extra description the
 * generator writes (HYRULE_PLAN_KEYWORD): eight rows of eight room vnums,
 * north row first and 0 for no room, then the map and compass rooms and
 * each block-stair cellar with the room above it. Everything else -- the
 * entrance, the guardian, the treasure room and what the guardian's door
 * asks for -- is the dungeon's row of hyrule_progress_gate (act_move.c),
 * so the map can never disagree with the gate.
 * ------------------------------------------------------------------ */

#define HYRULE_PLAN_KEYWORD     "hyrule-floor-plan"
#define HYRULE_PLAN_SIDE        8
#define HYRULE_PLAN_CELLARS     4
#define HYRULE_DUNGEON_SPAN     128     /* rooms a dungeon may hold */

static const char *const hyrule_dungeon_titles[10] =
{
    "", "The Eagle", "The Moon", "The Manji", "The Snake", "The Lizard",
    "The Dragon", "The Demon", "The Lion", "Death Mountain"
};

typedef struct hyrule_plan
{
    int cell[HYRULE_PLAN_SIDE][HYRULE_PLAN_SIDE];
    int map_room;
    int compass_room;
    int cellar[HYRULE_PLAN_CELLARS];
    int cellar_above[HYRULE_PLAN_CELLARS];
    int cellars;
} HYRULE_PLAN;

bool hyrule_is_dungeon_tool( const OBJ_DATA *obj )
{
    return obj != NULL && obj->item_type == ITEM_MAP
        && ( obj->value[0] == HYRULE_DUNGEON_MAP
          || obj->value[0] == HYRULE_DUNGEON_COMPASS )
        && obj->value[4] >= 1 && obj->value[4] <= 9;
}

static const char *plan_text( const OBJ_DATA *obj )
{
    const char *text;

    text = get_extra_descr( HYRULE_PLAN_KEYWORD, obj->extra_descr );
    if ( text == NULL && obj->pIndexData != NULL )
        text = get_extra_descr( HYRULE_PLAN_KEYWORD, obj->pIndexData->extra_descr );
    return text;
}

/* Reads the next integer from *cursor, skipping anything that is not a
   digit; false at the end of the text. */
static bool plan_number( const char **cursor, int *value )
{
    const char *p = *cursor;
    char *end;
    long n;

    while ( *p != '\0' && !isdigit( (unsigned char) *p ) )
        p++;
    if ( *p == '\0' )
        return false;
    n = strtol( p, &end, 10 );
    *cursor = end;
    if ( n < 0 || n > 99999 )
        return false;
    *value = (int) n;
    return true;
}

static bool read_plan_text( const char *text, HYRULE_PLAN *plan );

static bool read_plan( const OBJ_DATA *obj, HYRULE_PLAN *plan )
{
    return read_plan_text( plan_text( obj ), plan );
}

static bool read_plan_text( const char *text, HYRULE_PLAN *plan )
{
    const char *cursor;
    int row;
    int col;

    memset( plan, 0, sizeof(*plan) );
    if ( text == NULL )
        return false;

    cursor = text;
    for ( row = 0; row < HYRULE_PLAN_SIDE; row++ )
        for ( col = 0; col < HYRULE_PLAN_SIDE; col++ )
            if ( !plan_number( &cursor, &plan->cell[row][col] ) )
                return false;
    if ( !plan_number( &cursor, &plan->map_room )
    ||   !plan_number( &cursor, &plan->compass_room ) )
        return false;
    while ( plan->cellars < HYRULE_PLAN_CELLARS
    &&      plan_number( &cursor, &plan->cellar[plan->cellars] )
    &&      plan_number( &cursor, &plan->cellar_above[plan->cellars] ) )
        plan->cellars++;
    return true;
}

static bool plan_find( const HYRULE_PLAN *plan, int vnum, int *row, int *col )
{
    int r;
    int c;

    for ( r = 0; r < HYRULE_PLAN_SIDE; r++ )
        for ( c = 0; c < HYRULE_PLAN_SIDE; c++ )
            if ( vnum > 0 && plan->cell[r][c] == vnum )
            {
                *row = r;
                *col = c;
                return true;
            }
    return false;
}

/*
 * Where a dungeon room sits on a client's map (owner, 2026-11-12: "the way
 * the layers look on the map in mudlet is disorienting"). Every dungeon is
 * a Mudlet area of its own, named here, laid out on its floor plan --
 * column x, row -y, z 0 -- with each cellar a level below the room it opens
 * from. Room.Info carries it for a dungeon room (gmcp_send_room) and
 * Hyrule.MapRoom for the whole plan (hyrule_send_map), so a room walked
 * into and the same room drawn from the map land on one square. Before, a
 * room walked into was put in the overworld's area one step from the room
 * walked from, and a plan ten levels below it: every dungeon stacked under
 * the overworld and each other.
 */
static const char *const hyrule_map_area_names[10] =
{
    "",
    "Hyrule: Level 1 (The Eagle)",
    "Hyrule: Level 2 (The Moon)",
    "Hyrule: Level 3 (The Manji)",
    "Hyrule: Level 4 (The Snake)",
    "Hyrule: Level 5 (The Lizard)",
    "Hyrule: Level 6 (The Dragon)",
    "Hyrule: Level 7 (The Demon)",
    "Hyrule: Level 8 (The Lion)",
    "Hyrule: Level 9 (Death Mountain)"
};

const char *hyrule_map_area_name( int level )
{
    return level >= 1 && level <= 9 ? hyrule_map_area_names[level] : NULL;
}

/* A dungeon's floor plan as its map's prototype carries it, read once. */
static const HYRULE_PLAN *dungeon_plan( int level )
{
    static HYRULE_PLAN plans[10];
    static signed char state[10];       /* 0 unread, 1 read, -1 none */
    int vnum;

    if ( level < 1 || level > 9 )
        return NULL;
    if ( state[level] == 0 )
    {
        state[level] = -1;
        for ( vnum = HYRULE_OBJ_FIRST; vnum <= HYRULE_OBJ_LAST; vnum++ )
        {
            OBJ_INDEX_DATA *proto = get_obj_index( vnum );

            if ( proto != NULL && proto->item_type == ITEM_MAP
            &&   proto->value[0] == HYRULE_DUNGEON_MAP && proto->value[4] == level
            &&   read_plan_text( get_extra_descr( HYRULE_PLAN_KEYWORD, proto->extra_descr ),
                                 &plans[level] ) )
            {
                state[level] = 1;
                break;
            }
        }
    }
    return state[level] == 1 ? &plans[level] : NULL;
}

bool hyrule_map_place( const ROOM_INDEX_DATA *room, int *level, int *x, int *y, int *z )
{
    const HYRULE_DUNGEON_GATE *gate = NULL;
    const HYRULE_PLAN *plan;
    int dungeon;
    int row = 0;        /* set by plan_find on every way that reads them */
    int col = 0;
    int i;

    if ( room == NULL )
        return false;
    for ( dungeon = 1; dungeon <= 9; dungeon++ )
        if ( ( gate = hyrule_dungeon_gate( dungeon ) ) != NULL
        &&   room->vnum >= gate->first_room && room->vnum <= gate->last_room )
            break;
    if ( dungeon > 9 || ( plan = dungeon_plan( dungeon ) ) == NULL )
        return false;
    if ( plan_find( plan, room->vnum, &row, &col ) )
        *z = 0;
    else
    {
        for ( i = 0; i < plan->cellars; i++ )
            if ( plan->cellar[i] == room->vnum
            &&   plan_find( plan, plan->cellar_above[i], &row, &col ) )
                break;
        if ( i >= plan->cellars )
            return false;
        *z = -1;
    }
    *level = dungeon;
    *x = col;
    *y = -row;
    return true;
}

/* What joins two neighbouring rooms on the map: ' ' nothing the player can
   see, '!' the way into the guardian's chamber (its gate), '+' a door shut
   now, or the open way in `open'. Bomb walls stay hidden until bombed, as
   they are on the NES map. */
static char plan_link( const HYRULE_DUNGEON_GATE *gate, int from_vnum,
                       int to_vnum, int door, char open )
{
    ROOM_INDEX_DATA *from;
    EXIT_DATA *pexit;

    if ( from_vnum <= 0 || to_vnum <= 0
    ||   ( from = get_room_index( from_vnum ) ) == NULL
    ||   ( pexit = from->exit[door] ) == NULL
    ||   pexit->u1.to_room == NULL
    ||   pexit->u1.to_room->vnum != to_vnum
    ||   IS_SET( pexit->exit_info, EX_SECRET ) )
        return ' ';

    if ( ( to_vnum == gate->boss_room && from_vnum != gate->goal_room )
    ||   ( from_vnum == gate->boss_room && to_vnum != gate->goal_room ) )
        return gate->boss_need != 0 ? '!' : open;
    if ( IS_SET( pexit->exit_info, EX_CLOSED ) )
        return '+';
    return open;
}

static char plan_symbol( const HYRULE_DUNGEON_GATE *gate,
                         const HYRULE_PLAN *plan, int vnum, int here_vnum,
                         bool compass )
{
    int i;

    if ( vnum <= 0 )
        return ' ';
    if ( vnum == here_vnum )
        return '@';
    /* The guardian and the Triforce are the compass's to find (owner,
       Dec 11, 2026): the map alone shows them as plain rooms. */
    if ( compass && vnum == gate->boss_room )
        return 'B';
    if ( compass && vnum == gate->goal_room )
        return 'T';
    if ( vnum == gate->entrance )
        return 'E';
    if ( vnum == plan->map_room )
        return 'M';
    if ( vnum == plan->compass_room )
        return 'C';
    for ( i = 0; i < plan->cellars; i++ )
        if ( vnum == plan->cellar_above[i] )
            return 'S';
    return '.';
}

static const char *plan_colour( char symbol )
{
    switch ( symbol )
    {
    case '@': return "{09";     /* you, as on the Marauder's Map */
    case 'E': return "{11";     /* bright green */
    case 'M':
    case 'C': return "{04";     /* bright cyan */
    case 'S': return "{10";     /* brown, a stair */
    case 'B': return "{12";     /* bright red */
    case 'T': return "{0D";     /* yellow */
    default:  return "{0B";     /* grey */
    }
}

static const char *object_name( int vnum )
{
    OBJ_INDEX_DATA *index = get_obj_index( vnum );

    return index != NULL && index->short_descr != NULL
         ? index->short_descr : "something";
}

/* Whether CH carries (worn, in hand, in the pack or one bag down) the
   compass of dungeon LEVEL. */
static bool carries_compass( CHAR_DATA *ch, int level )
{
    OBJ_DATA *obj;
    OBJ_DATA *in;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( hyrule_is_dungeon_tool( obj ) && obj->value[0] == HYRULE_DUNGEON_COMPASS
        &&   obj->value[4] == level )
            return true;
        for ( in = obj->contains; in != NULL; in = in->next_content )
            if ( hyrule_is_dungeon_tool( in ) && in->value[0] == HYRULE_DUNGEON_COMPASS
            &&   in->value[4] == level )
                return true;
    }
    return false;
}

/* "2N 1E" from the room you stand in (rows grow south, columns east). */
static void plan_offset( int drow, int dcol, char *buf, size_t size )
{
    char ns[16] = "";
    char ew[16] = "";

    if ( drow == 0 && dcol == 0 )
    {
        toc_strlcpy( buf, "here", size );
        return;
    }
    if ( drow != 0 )
        snprintf( ns, sizeof(ns), "%d%c", drow < 0 ? -drow : drow, drow < 0 ? 'N' : 'S' );
    if ( dcol != 0 )
        snprintf( ew, sizeof(ew), "%d%c", dcol < 0 ? -dcol : dcol, dcol < 0 ? 'W' : 'E' );
    snprintf( buf, size, "%s%s%s", ns, ns[0] && ew[0] ? " " : "", ew );
}

/* One line for a screen reader: where a marked room lies. */
static void plan_say( DString *out, const HYRULE_PLAN *plan, const char *what,
                      int vnum, int here_row, int here_col, bool inside )
{
    char where[48];   /* "row N, column N": two ints of up to 11 bytes */
    int row, col;

    if ( vnum <= 0 || !plan_find( plan, vnum, &row, &col ) )
        return;
    if ( inside )
        plan_offset( row - here_row, col - here_col, where, sizeof(where) );
    else
        snprintf( where, sizeof(where), "row %d, column %d", row + 1, col + 1 );
    dstring_printf( out, "  %s: %s.\n\r", what, where );
}

/*
 * LOOK, READ or EXAMINE a dungeon map (owner, Dec 11, 2026: "as good as
 * the Marauder's map"): the same frame, [x] rooms, colours and legend.
 * The guardian's chamber, the Triforce chest and the guardian's gate are
 * marked only for one who carries this dungeon's compass too.
 */
void hyrule_show_map( CHAR_DATA *ch, OBJ_DATA *obj )
{
    const HYRULE_DUNGEON_GATE *gate;
    HYRULE_PLAN plan;
    DString out;
    int here_vnum = 0;
    int here_row = 0, here_col = 0;
    bool below = false;
    bool inside;
    bool compass;
    bool reader;
    int first_row = HYRULE_PLAN_SIDE, last_row = -1;
    int first_col = HYRULE_PLAN_SIDE, last_col = -1;
    int rooms = 0;
    int row, col, i;

    gate = hyrule_dungeon_gate( obj->value[4] );
    if ( gate == NULL || !read_plan( obj, &plan ) )
    {
        send_to_char( "The parchment is smudged past reading.\n\r", ch );
        return;
    }
    compass = carries_compass( ch, gate->level );
    reader = !IS_NPC( ch ) && ch->pcdata != NULL && ch->pcdata->screenreader;

    inside = ch->in_room != NULL
          && ch->in_room->vnum >= gate->first_room
          && ch->in_room->vnum <= gate->last_room;
    if ( inside )
    {
        here_vnum = ch->in_room->vnum;
        if ( !plan_find( &plan, here_vnum, &row, &col ) )
            for ( i = 0; i < plan.cellars; i++ )
                if ( plan.cellar[i] == here_vnum )
                {
                    here_vnum = plan.cellar_above[i];
                    below = true;
                }
        if ( !plan_find( &plan, here_vnum, &here_row, &here_col ) )
            inside = false, here_vnum = 0;
    }

    for ( row = 0; row < HYRULE_PLAN_SIDE; row++ )
        for ( col = 0; col < HYRULE_PLAN_SIDE; col++ )
            if ( plan.cell[row][col] > 0 )
            {
                rooms++;
                first_row = UMIN( first_row, row );
                last_row = UMAX( last_row, row );
                first_col = UMIN( first_col, col );
                last_col = UMAX( last_col, col );
            }

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    if ( reader )
    {
        dstring_printf( &out, "Level %d: %s -- the dungeon map, %d rooms.\n\r",
                        gate->level, hyrule_dungeon_titles[gate->level], rooms );
        if ( inside )
            dstring_printf( &out, "You are in %s%s.\n\r",
                            ch->in_room->name, below ? ", the cellar beneath a stair room" : "" );
        plan_say( &out, &plan, "Entrance", gate->entrance, here_row, here_col, inside );
        plan_say( &out, &plan, "Map room", plan.map_room, here_row, here_col, inside );
        plan_say( &out, &plan, "Compass room", plan.compass_room, here_row, here_col, inside );
        for ( i = 0; i < plan.cellars; i++ )
            plan_say( &out, &plan, "Stair to a cellar", plan.cellar_above[i],
                      here_row, here_col, inside );
        if ( compass )
        {
            plan_say( &out, &plan, "Guardian's chamber", gate->boss_room,
                      here_row, here_col, inside );
            plan_say( &out, &plan, "Triforce chest", gate->goal_room,
                      here_row, here_col, inside );
        }
    }
    else
    {
        dstring_printf( &out,
            "{09.-[ The Dungeon Map ]--------------------------------------------.{00\n\r"
            "{09|{00  {0DLevel %d: %s -- the dungeon map{00  {0B(%d rooms){00\n\r"
            "{09'----------------------------------------------------------------'{00\n\r",
            gate->level, hyrule_dungeon_titles[gate->level], rooms );

        for ( row = first_row; row <= last_row; row++ )
        {
            dstring_append_cstr( &out, "  " );
            for ( col = first_col; col <= last_col; col++ )
            {
                int vnum = plan.cell[row][col];
                char symbol = plan_symbol( gate, &plan, vnum, here_vnum, compass );

                if ( vnum <= 0 )
                    dstring_append_cstr( &out, "   " );
                else
                    dstring_printf( &out, "%s[%c]{00", plan_colour( symbol ), symbol );
                if ( col < last_col )
                {
                    char link = plan_link( gate, vnum, plan.cell[row][col + 1], DIR_EAST, '-' );

                    if ( link == '!' && !compass )
                        link = '+';
                    dstring_printf( &out, "%s%c{00",
                                    link == '!' ? "{12" : link == '+' ? "{0D" : "{0B", link );
                }
            }
            dstring_append_cstr( &out, "\n\r" );

            if ( row == last_row )
                break;
            dstring_append_cstr( &out, "  " );
            for ( col = first_col; col <= last_col; col++ )
            {
                char link = plan_link( gate, plan.cell[row][col], plan.cell[row + 1][col],
                                       DIR_SOUTH, '|' );

                if ( link == '!' && !compass )
                    link = '+';
                dstring_printf( &out, " %s%c{00 ",
                                link == '!' ? "{12" : link == '+' ? "{0D" : "{0B", link );
                if ( col < last_col )
                    dstring_append_cstr( &out, " " );
            }
            dstring_append_cstr( &out, "\n\r" );
        }

        dstring_append_cstr( &out,
            "\n\r  {09@{00 You  {11E{00 Entrance  {04M{00 Map  {04C{00 Compass  {10S{00 Stair to a cellar\n\r" );
        if ( compass )
            dstring_append_cstr( &out,
                "  {12B{00 The guardian's chamber  {0DT{00 The Triforce chest\n\r"
                "  {0B- |{00 An open way  {0D+{00 A shut door  {12!{00 The way to the guardian\n\r" );
        else
            dstring_append_cstr( &out,
                "  {0B- |{00 An open way  {0D+{00 A shut door\n\r" );
    }

    if ( compass )
    {
        if ( gate->boss_need != 0 )
            dstring_printf( &out,
                "  ! The way to the guardian needs %s, from Level %d's chest.\n\r",
                object_name( gate->boss_need ), gate->level - 1 );
        dstring_append_cstr( &out,
            "  T The chest is locked; the guardian's death gives each of its foes a key.\n\r" );
    }
    else
        dstring_append_cstr( &out,
            "  Carry this dungeon's compass to see the guardian's chamber and the Triforce chest.\n\r" );

    if ( !inside )
        dstring_append_cstr( &out,
            "  You are not in this dungeon, so the map cannot show where you stand.\n\r" );
    else if ( below )
        dstring_append_cstr( &out,
            "  You are in the cellar beneath the room marked @.\n\r" );

    send_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
    hyrule_send_map( ch, obj );
}

/*
 * The dungeon's floor plan for a client's map (Mudlet): every room of the
 * plan at its row and column, cellars a level below the room they open
 * from, then a closing message for the client to link the exits (owner,
 * 2026-10-04: the starter map leaves the dungeons out, and the map item is
 * what fills one in). Sent on picking the map up, on reading it, and on
 * walking into its dungeon with it in hand, once a session.
 */
static void send_plan( CHAR_DATA *ch, int level, const HYRULE_PLAN *plan )
{
    ROOM_INDEX_DATA *room;
    DESCRIPTOR_DATA *d;
    int row;
    int col;
    int i;
    int sent = 0;

    if ( ch == NULL || IS_NPC(ch) || ( d = ch->desc ) == NULL || !d->gmcp_enabled
    ||   plan == NULL || level < 1 || level > 9 )
        return;

    for ( row = 0; row < HYRULE_PLAN_SIDE; row++ )
        for ( col = 0; col < HYRULE_PLAN_SIDE; col++ )
            if ( plan->cell[row][col] > 0
            &&   ( room = get_room_index( plan->cell[row][col] ) ) != NULL )
            {
                gmcp_send_map_room( d, room, level, col, -row, 0 );
                sent++;
            }
    for ( i = 0; i < plan->cellars; i++ )
        if ( plan_find( plan, plan->cellar_above[i], &row, &col )
        &&   ( room = get_room_index( plan->cellar[i] ) ) != NULL )
        {
            gmcp_send_map_room( d, room, level, col, -row, -1 );
            sent++;
        }
    gmcp_send_map_done( d, level, sent );
    d->hyrule_maps_sent |= 1 << level;
}

void hyrule_send_map( CHAR_DATA *ch, OBJ_DATA *obj )
{
    HYRULE_PLAN plan;

    if ( !hyrule_is_dungeon_tool( obj ) || obj->value[0] != HYRULE_DUNGEON_MAP
    ||   !read_plan( obj, &plan ) )
        return;
    send_plan( ch, obj->value[4], &plan );
}

/* Whether a character has ever held dungeon `level`'s map: the
   achievements' bit, set on getting it (AchMaps), which maps.c reads for
   Map.Known too. The map item crumbles when its dungeon is left
   (hyrule_crumble_update); what it taught does not. */
static bool map_learned( CHAR_DATA *ch, int level )
{
    return ch != NULL && ch->pcdata != NULL && level >= 1 && level <= 9
        && ( ch->pcdata->achievement_hyrule_maps & ( 1UL << ( level - 1 ) ) ) != 0;
}

/* Into a dungeon whose map you carry, in hand or one bag down, or have
   held before: its plan goes to the client, if it has not this session. */
void hyrule_map_on_arrival( CHAR_DATA *ch )
{
    const HYRULE_DUNGEON_GATE *gate;
    OBJ_DATA *obj;
    OBJ_DATA *in;
    int vnum;
    int level;

    if ( ch == NULL || IS_NPC(ch) || ch->desc == NULL || ch->in_room == NULL )
        return;
    vnum = ch->in_room->vnum;
    if ( vnum < 30400 || vnum > 30699 )
        return;
    for ( level = 1; level <= 9; level++ )
        if ( ( gate = hyrule_dungeon_gate( level ) ) != NULL
        &&   vnum >= gate->first_room && vnum <= gate->last_room )
            break;
    if ( level > 9 || ( ch->desc->hyrule_maps_sent & ( 1 << level ) ) )
        return;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( hyrule_is_dungeon_tool( obj ) && obj->value[0] == HYRULE_DUNGEON_MAP
        &&   obj->value[4] == level )
        {
            hyrule_send_map( ch, obj );
            return;
        }
        for ( in = obj->contains; in != NULL; in = in->next_content )
            if ( hyrule_is_dungeon_tool( in ) && in->value[0] == HYRULE_DUNGEON_MAP
            &&   in->value[4] == level )
            {
                hyrule_send_map( ch, in );
                return;
            }
    }
    /* The map crumbled when its dungeon was last left; the plan it taught
       is still theirs (owner, 2026-11-12). */
    if ( map_learned( ch, level ) )
        send_plan( ch, level, dungeon_plan( level ) );
}

/*
 * The compass's shortest path: breadth first over the dungeon's own exits,
 * stairs and cellars included, never leaving its vnum range. Rooms are
 * indexed by their offset in the range, so no room flags are touched and
 * nothing is allocated.
 */
static int compass_route( const HYRULE_DUNGEON_GATE *gate,
                          ROOM_INDEX_DATA *source, int target_vnum,
                          int *first_door, bool *first_hidden )
{
    int distance[HYRULE_DUNGEON_SPAN];
    int first[HYRULE_DUNGEON_SPAN];
    bool hidden[HYRULE_DUNGEON_SPAN];
    int queue[HYRULE_DUNGEON_SPAN];
    int head = 0;
    int tail = 0;
    int span = gate->last_room - gate->first_room + 1;
    int i;

    *first_door = -1;
    *first_hidden = false;
    if ( span <= 0 || span > HYRULE_DUNGEON_SPAN || source == NULL
    ||   source->vnum < gate->first_room || source->vnum > gate->last_room
    ||   target_vnum < gate->first_room || target_vnum > gate->last_room )
        return -1;

    for ( i = 0; i < span; i++ )
    {
        distance[i] = -1;
        first[i] = -1;
        hidden[i] = false;
    }
    distance[source->vnum - gate->first_room] = 0;
    queue[tail++] = source->vnum - gate->first_room;

    while ( head < tail )
    {
        int at = queue[head++];
        ROOM_INDEX_DATA *room = get_room_index( gate->first_room + at );
        int door;

        if ( room == NULL )
            continue;
        if ( gate->first_room + at == target_vnum )
        {
            *first_door = first[at];
            *first_hidden = hidden[at];
            return distance[at];
        }
        for ( door = 0; door <= DIR_DOWN; door++ )
        {
            EXIT_DATA *pexit = room->exit[door];
            int next;

            if ( pexit == NULL || pexit->u1.to_room == NULL )
                continue;
            next = pexit->u1.to_room->vnum - gate->first_room;
            if ( next < 0 || next >= span || distance[next] >= 0 )
                continue;
            distance[next] = distance[at] + 1;
            first[next] = at == source->vnum - gate->first_room ? door : first[at];
            hidden[next] = at == source->vnum - gate->first_room
                         ? IS_SET( pexit->exit_info, EX_SECRET ) != 0 : hidden[at];
            queue[tail++] = next;
        }
    }
    return -1;
}

static const char *compass_heading( int door )
{
    switch ( door )
    {
    case DIR_UP:   return "upward, to the stair above";
    case DIR_DOWN: return "downward, to the stair below";
    default:       return dir_name[door];
    }
}

void hyrule_show_compass( CHAR_DATA *ch, OBJ_DATA *obj )
{
    const HYRULE_DUNGEON_GATE *gate;
    char buf[MAX_STRING_LENGTH];
    int door;
    bool hidden;
    int to_chest;
    int to_guardian;
    int guardian_door;
    bool guardian_hidden;

    gate = hyrule_dungeon_gate( obj->value[4] );
    if ( gate == NULL )
    {
        send_to_char( "The compass needle hangs loose and lifeless.\n\r", ch );
        return;
    }

    if ( ch->in_room == NULL
    ||   ch->in_room->vnum < gate->first_room
    ||   ch->in_room->vnum > gate->last_room )
    {
        snprintf( buf, sizeof(buf),
                  "The needle circles and will not settle. It knows only the halls of Level %d: %s.\n\r",
                  gate->level, hyrule_dungeon_titles[gate->level] );
        send_to_char( buf, ch );
        return;
    }

    if ( ch->in_room->vnum == gate->goal_room )
    {
        send_to_char( "The needle swings round and settles on the chest beside you: the Triforce is here.\n\r", ch );
        return;
    }

    to_chest = compass_route( gate, ch->in_room, gate->goal_room, &door, &hidden );
    to_guardian = compass_route( gate, ch->in_room, gate->boss_room,
                                 &guardian_door, &guardian_hidden );
    if ( to_chest < 0 || door < 0 )
    {
        send_to_char( "The needle trembles; no way from here leads to the Triforce.\n\r", ch );
        return;
    }

    if ( ch->in_room->vnum == gate->boss_room )
    {
        snprintf( buf, sizeof(buf),
                  "The needle points %s, through the guardian's locked door: the Triforce chest is in the next room.\n\r",
                  compass_heading( door ) );
        send_to_char( buf, ch );
        return;
    }

    if ( hidden )
        snprintf( buf, sizeof(buf),
                  "The needle points %s -- at the bare wall, as though the way lay through the stone.\n\r",
                  compass_heading( door ) );
    else
        snprintf( buf, sizeof(buf), "The needle swings %s.\n\r",
                  compass_heading( door ) );
    send_to_char( buf, ch );

    if ( to_guardian > 0 && to_guardian < to_chest )
        snprintf( buf, sizeof(buf),
                  "The Triforce chest lies %d room%s away, behind the guardian's chamber, which is %d room%s away.\n\r",
                  to_chest, to_chest == 1 ? "" : "s",
                  to_guardian, to_guardian == 1 ? "" : "s" );
    else
        snprintf( buf, sizeof(buf), "The Triforce chest lies %d room%s away.\n\r",
                  to_chest, to_chest == 1 ? "" : "s" );
    send_to_char( buf, ch );
}

/* LOOK, EXAMINE and READ all come here for a dungeon map or compass. */
bool hyrule_look_tool( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *obj;

    if ( ch == NULL || argument == NULL || argument[0] == '\0' )
        return false;
    /* A random dungeon's tattered map draws its floor (dungeon_map.c). */
    if ( dungeon_map_item_look( ch, argument ) )
        return true;
    obj = get_obj_carry( ch, argument );
    if ( obj == NULL )
        obj = get_obj_here( ch, argument );
    if ( !hyrule_is_dungeon_tool( obj ) )
        return false;

    if ( obj->value[0] == HYRULE_DUNGEON_MAP )
        hyrule_show_map( ch, obj );
    else
        hyrule_show_compass( ch, obj );
    return true;
}

/* --------------------------------------------------------------------
 * What a character has had from Hyrule's secrets.
 *
 * pcdata->hyrule_secrets is one saved word (HyruleSecrets, case 'H' in
 * fread_char), a bit per cave: anything that pays out once is paid once
 * per character, for good, however many times the area resets.
 *
 *   0-13   the fourteen "It's a secret to everybody" money caves
 *   16-20  a Heart Container taken: the four take-any caves, then the dock
 *   21-24  the choice made in each take-any cave (heart or potion)
 *   25-26  the bigger bomb bags of Levels 5 and 7
 * ------------------------------------------------------------------ */

#define SECRET_HEART_FIRST      16
#define SECRET_CHOICE_FIRST     21
#define SECRET_BOMB_BAG_FIRST   25
#define SECRET_MASK             0xffffffffUL

static bool secret_has( const CHAR_DATA *ch, int bit )
{
    return ch->pcdata != NULL && bit >= 0 && bit < 32
        && ( ch->pcdata->hyrule_secrets & ( 1UL << bit ) ) != 0;
}

static void secret_set( CHAR_DATA *ch, int bit )
{
    if ( ch->pcdata == NULL || bit < 0 || bit >= 32 )
        return;
    ch->pcdata->hyrule_secrets |= 1UL << bit;
    ch->pcdata->hyrule_secrets &= SECRET_MASK;
    gmcp_play_sound( ch, "secret" );
    /* log/hyrule.tsv: which claim, numbered within its kind. */
    if ( bit < SECRET_HEART_FIRST )
        hylog_claim( ch, "money-cave", bit );
    else if ( bit < SECRET_CHOICE_FIRST )
        hylog_claim( ch, "heart-container", bit - SECRET_HEART_FIRST );
    else if ( bit < SECRET_BOMB_BAG_FIRST )
        hylog_claim( ch, "take-any-choice", bit - SECRET_CHOICE_FIRST );
    else
        hylog_claim( ch, "bomb-bag", bit - SECRET_BOMB_BAG_FIRST );
}

/*
 * A Hyrule object that is NODROP on purpose -- a Triforce piece, a gift
 * the old men hand over -- so one character cannot carry another through.
 * REMOVE CURSE stripped NODROP from anything, which let a piece be
 * dropped and given away (found 2026-10-21).
 */
bool hyrule_bound_object( const OBJ_DATA *obj )
{
    /* A dungeon epic or legendary its finder took binds the same way
       (dungeon_loot.c): remove curse leaves it, nobody else takes it. */
    if ( dungeon_bound_object( obj ) )
        return true;
    return obj != NULL && obj->pIndexData != NULL
        && obj->pIndexData->vnum >= HYRULE_OBJ_FIRST
        && obj->pIndexData->vnum <= HYRULE_OBJ_LAST
        && IS_SET( obj->extra_flags, ITEM_NODROP );
}

/* obj, or anything inside it at any depth, is bound (above). */
bool hyrule_holds_bound( const OBJ_DATA *obj )
{
    const OBJ_DATA *in;

    if ( obj == NULL )
        return false;
    if ( hyrule_bound_object( obj ) )
        return true;
    for ( in = obj->contains; in != NULL; in = in->next_content )
        if ( hyrule_holds_bound( in ) )
            return true;
    return false;
}

/* Takes every bound object out of obj's contents, at any depth, and
   destroys it: a rotting corpse spills what it held for anybody, and a
   piece is the dead character's alone (audit, 2026-11-10). They are in
   the corpse's history, and the chests and gifts give them again. */
void hyrule_destroy_bound_within( OBJ_DATA *obj )
{
    OBJ_DATA *in, *next;

    if ( obj == NULL )
        return;
    for ( in = obj->contains; in != NULL; in = next )
    {
        next = in->next_content;
        if ( hyrule_bound_object( in ) )
            extract_obj( in );
        else
            hyrule_destroy_bound_within( in );
    }
}

static bool is_hyrule_vnum( int vnum )
{
    return IS_HYRULE_ROOM_VNUM( vnum );
}

/* The money caves, in the order of their secret bits. The amounts are the
   NES's; scripts/build_hyrule_area.py writes the caves at these rooms and
   tests/test_hyrule_progression.py holds the two to each other. */
static const struct hyrule_money_cave
{
    int room;
    int rupees;
} hyrule_money_caves[] =
{
    { 30660,  10 }, { 30661,  30 }, { 30662, 100 }, { 30663,  30 },
    { 30664,  10 }, { 30665,  30 }, { 30666,  30 }, { 30667,  30 },
    { 30668,  10 }, { 30669, 100 }, { 30670,  30 }, { 30671,  30 },
    { 30672,  10 }, { 30673, 100 },
};

/* Called whenever a character arrives in a room (move_char and do_enter):
   the moblin of a money cave pays once, as he did on the NES. */
void hyrule_enter_room( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    size_t i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ch->in_room == NULL
    ||   !is_hyrule_vnum( ch->in_room->vnum ) )
        return;

    for ( i = 0; i < sizeof(hyrule_money_caves) / sizeof(hyrule_money_caves[0]); i++ )
    {
        if ( hyrule_money_caves[i].room != ch->in_room->vnum )
            continue;
        if ( secret_has( ch, (int) i ) )
        {
            send_to_char( "The moblin shrugs and spreads empty paws: you have had your share.\n\r", ch );
            return;
        }
        /* Paid first and claimed only once paid: a purse that cannot hold
           the coin keeps the claim for another visit. */
        if ( !gain_copper( ch, (long) hyrule_money_caves[i].rupees * COPPER_PER_GOLD ) )
        {
            send_to_char( "The moblin holds out the gold, but your purse can hold no more.\n\r", ch );
            return;
        }
        secret_set( ch, (int) i );
        snprintf( buf, sizeof(buf),
                  "The moblin grins, presses %d gold into your hand and taps his snout.\n\r",
                  hyrule_money_caves[i].rupees );
        send_to_char( buf, ch );
        act( "The moblin slips $n a handful of gold coins.", ch, NULL, NULL, TO_ROOM );
        save_char_obj( ch );
        return;
    }
}

/* --------------------------------------------------------------------
 * What a cleared room gives. The NES hides some keys, maps, compasses and
 * the boomerangs until the room's last enemy dies -- trigger 7 in its room
 * data, or a Stalfos or Gibdo carrying the item -- and these rows are
 * those rooms (CLEAR_REWARDS in scripts/build_hyrule_area.py, which lays
 * none of them out; tests/test_hyrule_nes.py holds the two together).
 *
 * A room gives its item once for each time a reset fills it with enemies
 * (review, 2026-10-26). raw_kill used to ask after every mobile's death
 * whether any foe was left, so once the item had been picked up, any
 * other death in the cleared room -- a mobile staff loaded, a pet --
 * laid another. Now only the death of one of Hyrule's own foes can clear
 * a room, and hyrule_reward_issued[] remembers the item was given until
 * reset_area puts a foe back there (hyrule_room_populated).
 * ------------------------------------------------------------------ */
static const struct
{
    int room;
    int obj;
} hyrule_clear_rewards[] =
{
    { 30416, 30227 },   /* L1 C6 */
    { 30405, 30227 },   /* L1 C3 */
    { 30400, 30227 },   /* L1 B1 */
    { 30412, 30227 },   /* L1 C5 */
    { 30402, 30227 },   /* L1 D1 */
    { 30410, 30232 },   /* L1 D4 */
    { 30426, 30227 },   /* L2 C4 */
    { 30419, 30227 },   /* L2 C1 */
    { 30427, 30410 },   /* L2 D4 */
    { 30447, 30227 },   /* L3 C4 */
    { 30439, 30227 },   /* L3 C2 */
    { 30455, 30227 },   /* L4 A1 */
    { 30491, 30227 },   /* L5 C6 */
    { 30486, 30227 },   /* L5 D4 */
    { 30482, 30227 },   /* L5 B3 */
    { 30477, 30227 },   /* L5 D1 */
    { 30480, 30227 },   /* L5 C2 */
    { 30488, 30493 },   /* L5 D5 */
    { 30514, 30227 },   /* L6 F6 */
    { 30505, 30227 },   /* L6 A3 */
    { 30502, 30227 },   /* L6 C1 */
    { 30516, 30485 },   /* L6 B7 */
    { 30503, 30494 },   /* L6 A2 */
    { 30534, 30227 },   /* L7 F2 */
    { 30537, 30495 },   /* L7 C3 */
    { 30565, 30227 },   /* L8 B3 */
    { 30567, 30227 },   /* L8 D3 */
    { 30603, 30227 },   /* L9 G3 */
    { 30604, 30227 },   /* L9 H3 */
    { 30628, 30488 },   /* L9 H6 */
    { 30618, 30497 },   /* L9 F5 */
};

#define HYRULE_CLEAR_REWARD_COUNT \
    ( sizeof(hyrule_clear_rewards) / sizeof(hyrule_clear_rewards[0]) )

/* Given since the room was last filled by a reset. Memory only: a boot's
   resets fill every room, which is exactly when the items are owed again. */
static bool hyrule_reward_issued[HYRULE_CLEAR_REWARD_COUNT];

/* Called by reset_area for each mobile it puts in a room: a foe back in a
   reward room makes its item owed again. */
void hyrule_room_populated( ROOM_INDEX_DATA *room, CHAR_DATA *mob )
{
    size_t i;

    if ( room == NULL || mob == NULL || !IS_HYRULE_ROOM_VNUM( room->vnum )
    ||   !hyrule_foe( mob ) )
        return;
    for ( i = 0; i < HYRULE_CLEAR_REWARD_COUNT; i++ )
        if ( hyrule_clear_rewards[i].room == room->vnum )
            hyrule_reward_issued[i] = false;
}

/* Called from raw_kill once a mobile is gone. foe_died says whether it was
   one of Hyrule's foes, read before the mobile was extracted: nothing else
   dying clears a room. If it was the last foe there (bubbles, blade traps
   and people never count), the room's hidden items appear, once each until
   a reset fills the room again. */
void hyrule_room_cleared( ROOM_INDEX_DATA *room, bool foe_died )
{
    OBJ_INDEX_DATA *index;
    OBJ_DATA *obj;
    CHAR_DATA *rch;
    size_t i;
    bool here;

    if ( !foe_died || room == NULL || !IS_HYRULE_ROOM_VNUM( room->vnum ) )
        return;
    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( hyrule_foe( rch ) )
            return;

    for ( i = 0; i < HYRULE_CLEAR_REWARD_COUNT; i++ )
    {
        if ( hyrule_clear_rewards[i].room != room->vnum
        ||   hyrule_reward_issued[i] )
            continue;
        here = false;
        for ( obj = room->contents; obj != NULL; obj = obj->next_content )
            if ( obj->pIndexData != NULL
            &&   obj->pIndexData->vnum == hyrule_clear_rewards[i].obj )
                here = true;
        /* Still lying there from before counts as this clearing's. */
        hyrule_reward_issued[i] = true;
        if ( here || ( index = get_obj_index( hyrule_clear_rewards[i].obj ) ) == NULL )
            continue;
        obj = create_object( index, index->level );
        obj_to_room( obj, room );
        for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
            act( "As the last enemy falls, $p appears with a bright chime.",
                 rch, obj, NULL, TO_CHAR );
    }
}

/* --------------------------------------------------------------------
 * Hearts. The NES counts hearts and the MUD has hit points, so a heart is
 * counted the NES way: three to start, one for each guardian of Levels
 * 1-8 you have defeated (their achievements), and one for each Heart
 * Container taken from a take-any cave or the dock -- sixteen at most.
 * ------------------------------------------------------------------ */

static const char *const hyrule_guardian_keys[8] =
{
    "hyrule-eagle", "hyrule-moon", "hyrule-manji", "hyrule-snake",
    "hyrule-lizard", "hyrule-dragon", "hyrule-demon", "hyrule-lion"
};

int hyrule_hearts( CHAR_DATA *ch )
{
    int hearts = 3;
    int i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 3;
    for ( i = 0; i < 8; i++ )
        if ( achievement_has_key( ch, hyrule_guardian_keys[i] ) )
            hearts++;
    for ( i = SECRET_HEART_FIRST; i < SECRET_HEART_FIRST + 5; i++ )
        if ( secret_has( ch, i ) )
            hearts++;
    return hearts;
}

void do_hearts( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    int guardians = 0;
    int containers = 0;
    int i;

    UNUSED_PARAM(argument);
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    for ( i = 0; i < 8; i++ )
        if ( achievement_has_key( ch, hyrule_guardian_keys[i] ) )
            guardians++;
    for ( i = SECRET_HEART_FIRST; i < SECRET_HEART_FIRST + 5; i++ )
        if ( secret_has( ch, i ) )
            containers++;
    snprintf( buf, sizeof(buf),
              "You have %d hearts: 3 to start, %d from Hyrule's guardians and %d from\n\r"
              "Heart Containers you took. The White Sword wants 5, the Magical Sword 12.\n\r",
              hyrule_hearts( ch ), guardians, containers );
    send_to_char( buf, ch );
}

/* --------------------------------------------------------------------
 * Gifts that lie on a cave floor: the swords, the Letter, the Power
 * Bracelet, the take-any caves and the dock's Heart Container. GET gives
 * the character a copy and leaves the gift where it is, so nobody takes a
 * cave's prize from everybody else until the next reset.
 *
 * A row with a choice bit is once per character for good: a take-any
 * cave's two offerings share one, so taking either refuses the other. A
 * row without one gives a copy to anybody not already carrying one. A copy
 * is worth nothing to a shop, so no cave is a mine.
 * ------------------------------------------------------------------ */

typedef struct hyrule_claim
{
    int room;
    int obj;
    int heart_bit;      /* a Heart Container: counts as a heart, or -1 */
    int choice_bit;     /* once per character, or -1: one at a time */
    int hearts;         /* hearts needed, or 0 */
} HYRULE_CLAIM;

static const HYRULE_CLAIM hyrule_claims[] =
{
    /* Take any one you want: L8, M3, H5 and P3 on the NES map. */
    { 30654, OBJ_VNUM_HYRULE_HEART_CONTAINER, 16, 21, 0 },
    { 30654, OBJ_VNUM_HYRULE_RED_POTION,      -1, 21, 0 },
    { 30655, OBJ_VNUM_HYRULE_HEART_CONTAINER, 17, 22, 0 },
    { 30655, OBJ_VNUM_HYRULE_RED_POTION,      -1, 22, 0 },
    { 30656, OBJ_VNUM_HYRULE_HEART_CONTAINER, 18, 23, 0 },
    { 30656, OBJ_VNUM_HYRULE_RED_POTION,      -1, 23, 0 },
    { 30657, OBJ_VNUM_HYRULE_HEART_CONTAINER, 19, 24, 0 },
    { 30657, OBJ_VNUM_HYRULE_RED_POTION,      -1, 24, 0 },
    /* The Heart Container on the P6 dock. */
    { 30658, OBJ_VNUM_HYRULE_HEART_CONTAINER, 20, 20, 0 },
    /* "Master using it and you can have this." */
    { 30651, OBJ_VNUM_HYRULE_WHITE_SWORD,     -1, -1, 5 },
    { 30652, OBJ_VNUM_HYRULE_MAGICAL_SWORD,   -1, -1, 12 },
    /* "It's dangerous to go alone! Take this." */
    { 30650, OBJ_VNUM_HYRULE_WOODEN_SWORD,    -1, -1, 0 },
    { 30653, OBJ_VNUM_HYRULE_LETTER,          -1, -1, 0 },
    { 30674, OBJ_VNUM_HYRULE_POWER_BRACELET,  -1, -1, 0 },
};

bool hyrule_claim( CHAR_DATA *ch, OBJ_DATA *obj )
{
    const HYRULE_CLAIM *claim = NULL;
    OBJ_DATA *copy;
    char buf[MAX_STRING_LENGTH];
    size_t i;

    if ( ch == NULL || obj == NULL || obj->in_room == NULL || obj->pIndexData == NULL
    ||   !is_hyrule_vnum( obj->in_room->vnum ) )
        return false;
    for ( i = 0; i < sizeof(hyrule_claims) / sizeof(hyrule_claims[0]); i++ )
        if ( hyrule_claims[i].room == obj->in_room->vnum
        &&   hyrule_claims[i].obj == obj->pIndexData->vnum )
        {
            claim = &hyrule_claims[i];
            break;
        }
    if ( claim == NULL )
        return false;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
    {
        send_to_char( "You can't take that.\n\r", ch );
        return true;
    }
    if ( claim->hearts > 0 && hyrule_hearts( ch ) < claim->hearts )
    {
        snprintf( buf, sizeof(buf),
                  "The old man shakes his head. \"Master using it and you can have this.\"\n\r"
                  "He wants a hero of %d hearts; you have %d. (See HEARTS.)\n\r",
                  claim->hearts, hyrule_hearts( ch ) );
        send_to_char( buf, ch );
        return true;
    }
    if ( claim->choice_bit >= 0 && secret_has( ch, claim->choice_bit ) )
    {
        send_to_char( claim->heart_bit == claim->choice_bit
            ? "You have already taken this Heart Container; it waits for someone else now.\n\r"
            : "You have already made your choice in this cave. The other gift is not yours to take.\n\r",
            ch );
        return true;
    }
    if ( claim->choice_bit < 0 && hyrule_carries( ch, claim->obj ) )
    {
        act( "You already carry $p; the old man will not give you two.", ch, obj, NULL, TO_CHAR );
        return true;
    }

    copy = create_object( obj->pIndexData, obj->level );
    copy->cost = 0;
    /* One at a time, and yours: the old man refuses a second only while
       you carry the first, so a gift stashed or handed over could be
       claimed again for ever -- Magical Swords and Letters for alts who
       never earned the hearts. NODROP keeps it with whoever claimed it;
       lose it, and he gives you another. */
    if ( claim->choice_bit < 0 )
        SET_BIT( copy->extra_flags, ITEM_NODROP );
    obj_to_char( copy, ch );
    act( "You take $p.", ch, copy, NULL, TO_CHAR );
    act( "$n takes $p.", ch, copy, NULL, TO_ROOM );
    /* The swords are given for hearts, which the checks above counted. */
    if ( copy->pIndexData->vnum == 30251 )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_WHITE_SWORD, true );
    else if ( copy->pIndexData->vnum == 30649 )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_MAGICAL_SWORD, true );

    if ( claim->choice_bit >= 0 )
    {
        secret_set( ch, claim->choice_bit );
        if ( claim->heart_bit >= 0 )
            secret_set( ch, claim->heart_bit );
        if ( claim->heart_bit != claim->choice_bit )
            send_to_char( "The old man nods, and the other gift is no longer yours to take.\n\r", ch );
        if ( claim->heart_bit >= 0 )
        {
            snprintf( buf, sizeof(buf), "Your heart swells: you have %d hearts now.\n\r",
                      hyrule_hearts( ch ) );
            send_to_char( buf, ch );
        }
        save_char_obj( ch );
    }
    return true;
}

/* --------------------------------------------------------------------
 * Bombs. A purchase is four, in one object whose value[0] counts them;
 * BOMB uses one. The bag carries eight, and the old men of Levels 5 and 7
 * each sell room for four more (a bigger bomb bag, 100 rupees, once).
 * ------------------------------------------------------------------ */

#define HYRULE_BOMB_BAG_BASE    8
#define HYRULE_BOMB_BAG_STEP    4
#define HYRULE_BOMB_BAG_ROOM_L5 30496
#define HYRULE_BOMB_BAG_ROOM_L7 30539

static bool is_bombs( const OBJ_DATA *obj )
{
    return obj != NULL && obj->pIndexData != NULL
        && obj->pIndexData->vnum == OBJ_VNUM_HYRULE_BOMBS;
}

/* The first bundle with a bomb in it in a list, however deep the bags
   go. Usable means carried: the stash counts against the bag (below) but
   is never reached into from afar. Only hand and one bag down were
   searched, while the count reached every depth and the stash, so BOMB
   went off with nothing to spend (review, 2026-10-22). */
static OBJ_DATA *find_bombs_in( OBJ_DATA *list, int depth )
{
    OBJ_DATA *obj;
    OBJ_DATA *found;

    if ( depth > 16 )
        return NULL;
    for ( obj = list; obj != NULL; obj = obj->next_content )
        if ( is_bombs( obj ) && obj->value[0] > 0 )
            return obj;
    for ( obj = list; obj != NULL; obj = obj->next_content )
        if ( obj->contains != NULL
        &&   ( found = find_bombs_in( obj->contains, depth + 1 ) ) != NULL )
            return found;
    return NULL;
}

static OBJ_DATA *find_bombs( CHAR_DATA *ch )
{
    return find_bombs_in( ch->carrying, 0 );
}

/* Every bomb in a list, however deep the bags go. */
static int count_bombs_in( OBJ_DATA *list, int depth )
{
    OBJ_DATA *obj;
    int count = 0;

    if ( depth > 16 )
        return 0;
    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( is_bombs( obj ) )
            count += UMAX( 0, obj->value[0] );
        if ( obj->contains != NULL )
            count += count_bombs_in( obj->contains, depth + 1 );
    }
    return count;
}

/* What counts against the bag: everything carried, at any depth, and the
   stash. Only hand and one bag down used to count, so a character could
   stash eight, buy eight more, and carry on for good. */
int hyrule_bombs_carried( CHAR_DATA *ch )
{
    int count = count_bombs_in( ch->carrying, 0 );

    if ( !IS_NPC(ch) && ch->pcdata != NULL )
        count += count_bombs_in( ch->pcdata->stash, 0 );
    return count;
}

/* What BOMB can spend: carried, at any depth. Never the stash. */
int hyrule_bombs_usable( CHAR_DATA *ch )
{
    return count_bombs_in( ch->carrying, 0 );
}

/* Says why there is no bomb to throw, and true when there is none. */
bool hyrule_no_bomb_to_use( CHAR_DATA *ch )
{
    if ( hyrule_bombs_usable( ch ) > 0 )
        return false;
    if ( hyrule_bombs_carried( ch ) > 0 )
        send_to_char( "Your bombs are in your stash. Take some out at the altar first.\n\r", ch );
    else
        send_to_char( "You have no bombs. The arrow shops sell four for 20 gold.\n\r", ch );
    return true;
}

int hyrule_bomb_capacity( CHAR_DATA *ch )
{
    int capacity = HYRULE_BOMB_BAG_BASE;

    if ( secret_has( ch, SECRET_BOMB_BAG_FIRST ) )
        capacity += HYRULE_BOMB_BAG_STEP;
    if ( secret_has( ch, SECRET_BOMB_BAG_FIRST + 1 ) )
        capacity += HYRULE_BOMB_BAG_STEP;
    return capacity;
}

static void name_bombs( OBJ_DATA *obj )
{
    char buf[MAX_INPUT_LENGTH];
    static const char *const words[] =
        { "no bombs", "a bomb", "two bombs", "three bombs", "four bombs" };

    if ( obj->value[0] >= 0 && obj->value[0] <= 4 )
        toc_strlcpy( buf, words[obj->value[0]], sizeof(buf) );
    else
        snprintf( buf, sizeof(buf), "%d bombs", obj->value[0] );
    free_string( obj->short_descr );
    obj->short_descr = str_dup( buf );
}

/* Uses one bomb; false, and nothing used, when there is none. */
bool hyrule_use_bomb( CHAR_DATA *ch )
{
    OBJ_DATA *bombs = find_bombs( ch );

    if ( bombs == NULL )
        return false;
    if ( --bombs->value[0] <= 0 )
        extract_obj( bombs );
    else
        name_bombs( bombs );
    return true;
}

static int bomb_bag_bit( CHAR_DATA *ch )
{
    if ( ch->in_room == NULL )
        return -1;
    if ( ch->in_room->vnum == HYRULE_BOMB_BAG_ROOM_L5 )
        return SECRET_BOMB_BAG_FIRST;
    if ( ch->in_room->vnum == HYRULE_BOMB_BAG_ROOM_L7 )
        return SECRET_BOMB_BAG_FIRST + 1;
    return -1;
}

/* do_buy asks before it takes the money. */
bool hyrule_buy_refuses( CHAR_DATA *ch, OBJ_DATA *obj )
{
    char buf[MAX_STRING_LENGTH];

    if ( obj == NULL || obj->pIndexData == NULL || IS_NPC(ch) )
        return false;
    if ( obj->pIndexData->vnum == OBJ_VNUM_HYRULE_BOMBS
    &&   hyrule_bombs_carried( ch ) + obj->value[0] > hyrule_bomb_capacity( ch ) )
    {
        snprintf( buf, sizeof(buf),
                  "Your bomb bag will not take four more: it holds %d, and you carry %d.\n\r",
                  hyrule_bomb_capacity( ch ), hyrule_bombs_carried( ch ) );
        send_to_char( buf, ch );
        return true;
    }
    if ( obj->pIndexData->vnum == OBJ_VNUM_HYRULE_BOMB_BAG )
    {
        int bit = bomb_bag_bit( ch );

        if ( bit < 0 || secret_has( ch, bit ) )
        {
            send_to_char( "\"You have had your bigger bag from me already,\" the old man says.\n\r", ch );
            return true;
        }
    }
    return false;
}

/* do_buy's last word: a bag becomes room in yours, and four bombs join
   the ones you have. True when obj has been used up and is gone. */
bool hyrule_bought( CHAR_DATA *ch, OBJ_DATA *obj )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *other;

    if ( obj == NULL || obj->pIndexData == NULL || IS_NPC(ch) )
        return false;

    if ( obj->pIndexData->vnum == OBJ_VNUM_HYRULE_BOMB_BAG )
    {
        int bit = bomb_bag_bit( ch );

        extract_obj( obj );
        secret_set( ch, bit );
        snprintf( buf, sizeof(buf),
                  "The old man stitches the bigger bag into yours. It carries %d bombs now.\n\r",
                  hyrule_bomb_capacity( ch ) );
        send_to_char( buf, ch );
        save_char_obj( ch );
        return true;
    }

    if ( is_bombs( obj ) )
    {
        for ( other = ch->carrying; other != NULL; other = other->next_content )
            if ( other != obj && is_bombs( other ) )
            {
                other->value[0] += obj->value[0];
                name_bombs( other );
                extract_obj( obj );
                return true;
            }
        name_bombs( obj );
    }
    return false;
}

static bool hyrule_kind_is( const CHAR_DATA *victim, int kind );

static bool hyrule_is_dodongo( const CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim) && victim->pIndexData != NULL
        && ( victim->pIndexData->vnum == HYRULE_DODONGO_VNUM
          || hyrule_kind_is( victim, HYRULE_DODONGO_VNUM ) );
}

/* BOMB at a creature: fire, one bomb used, a round of lag. Dodongo
   swallows it whole and loses a quarter of his health; the fourth he
   swallows finishes him (owner, 2026-11-12: four bombs, not the NES's
   two). */
bool hyrule_bomb_creature( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int dam;

    if ( victim == NULL || victim == ch )
        return false;
    if ( hyrule_no_bomb_to_use( ch ) )
        return true;
    if ( is_safe( ch, victim ) )
        return true;

    /* Spent before the blast, and no blast without one: the count above
       is of carried bombs, but say so rather than trust it. */
    if ( !hyrule_use_bomb( ch ) )
    {
        send_to_char( "You fumble for a bomb and find none.\n\r", ch );
        return true;
    }
    WAIT_STATE( ch, PULSE_VIOLENCE );
    /* Every Dodongo, the Level 2 guardian and the ones that roam Levels 5
       and 7 alike (UpdateDodongo, Z_04.asm:5945: each counts the bombs it
       eats). Each blast is a quarter of its health, and the bombs it has
       swallowed are counted in its hyrule_state, so the fourth kills it
       whatever a tick healed between them. */
    if ( hyrule_is_dodongo( victim ) )
    {
        act( "You roll a bomb beneath $N. It swallows it -- and the blast tears through its hide!",
             ch, NULL, victim, TO_CHAR );
        act( "$n rolls a bomb beneath $N, which swallows it. The explosion fills the chamber!",
             ch, NULL, victim, TO_ROOM );
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_DODONGO_BOMB, true );
        /* The blast is inside it, past the hide: no damage type, so its
           immunity to fire -- the guardian's -- turns none of it aside.
           Rolled as DAM_FIRE, Level 2's guardian took nothing at all. */
        {
            int quarter = UMAX( 1, ( victim->max_hit + HYRULE_DODONGO_BOMBS - 1 )
                                   / HYRULE_DODONGO_BOMBS );
            int blast = quarter;

            if ( victim->hyrule_state < HYRULE_DODONGO_BOMBS )
                victim->hyrule_state = sh_int_clamp( victim->hyrule_state + 1 );
            if ( victim->hyrule_state >= HYRULE_DODONGO_BOMBS )
                blast = UMAX( quarter, victim->hit );
            hyrule_exact_blow = true;
            damage( ch, victim, blast, TYPE_UNDEFINED, DAM_NONE );
        }
        return true;
    }

    act( "You light a bomb and toss it at $N. It goes off with a roar!", ch, NULL, victim, TO_CHAR );
    act( "$n tosses a lit bomb at $N, and it goes off with a roar!", ch, NULL, victim, TO_NOTVICT );
    act( "$n tosses a lit bomb at you, and it goes off with a roar!", ch, NULL, victim, TO_VICT );
    dam = ch->level + dice( 2, UMAX( 4, ch->level ) );
    damage( ch, victim, dam, TYPE_UNDEFINED, DAM_FIRE );
    return true;
}

/* --------------------------------------------------------------------
 * The bow and the boomerangs: SHOOT with one wielded.
 * ------------------------------------------------------------------ */

static bool hyrule_kind_is( const CHAR_DATA *victim, int kind )
{
    int vnum;

    if ( victim == NULL || !IS_NPC(victim) || victim->pIndexData == NULL )
        return false;
    vnum = victim->pIndexData->vnum;
    return vnum >= HYRULE_TIER_FIRST_VNUM && vnum <= HYRULE_TIER_LAST_VNUM
        && HYRULE_KIND_FROM_TIER( vnum ) == kind;
}

#define HYRULE_DIGDOGGER_SHRUNK 1

/* A digdogger: Level 5's guardian (its catalog record is the kind) and the
   ones that roll through Level 7. */
bool hyrule_is_digdogger( const CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim) && victim->pIndexData != NULL
        && ( victim->pIndexData->vnum == HYRULE_KIND_DIGDOGGER
          || hyrule_kind_is( victim, HYRULE_KIND_DIGDOGGER ) );
}

/* Bubbles and blade traps: nothing harms them on the NES, and clearing a
   room never asks for them (a shutter opens with them still about). */
bool hyrule_enemy_is_invincible( CHAR_DATA *victim )
{
    return hyrule_kind_is( victim, HYRULE_KIND_BUBBLE )
        || hyrule_kind_is( victim, HYRULE_KIND_BLADE_TRAP );
}

int hyrule_patra_eyes_left( CHAR_DATA *mob )
{
    if ( !hyrule_kind_is( mob, HYRULE_KIND_PATRA ) )
        return 0;
    return UMAX( 0, HYRULE_PATRA_EYES - mob->hyrule_state );
}

/*
 * Whether a Hyrule creature can be harmed at all just now -- a bubble or
 * blade trap, a patra inside its ring of eyes, a digdogger the Recorder has
 * not shrunk -- asked in silence where hit points come off outside a blow:
 * a fire or frost shield's reflection, and the poison and plague ticks. A
 * reflection brought an unshrunk Digdogger to one hit point and a poison
 * tick finished it, with no Recorder (audit, 2026-11-10).
 */
bool hyrule_shrugs_off( CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim)
        && ( hyrule_enemy_is_invincible( victim )
          || hyrule_patra_eyes_left( victim ) > 0
          || ( hyrule_is_digdogger( victim )
            && victim->hyrule_state != HYRULE_DIGDOGGER_SHRUNK ) );
}

/*
 * damage()'s question, before a landed blow comes off: does something
 * turn it aside? A bubble or a blade trap cannot be harmed at all, and the
 * fight with it is over at once. A patra's great eye cannot be reached while its ring of
 * eyes orbits it -- each landed blow cuts one down instead (the NES Patra
 * cannot be hurt while children remain, Z_04.asm:10044) -- and a digdogger
 * the Recorder has not shrunk is far too big to hurt (Z_04.asm:5166). Each
 * says so, so nobody keeps swinging without knowing why.
 */
/* A refused blow on an unshrunk digdogger is told once in this long --
   under a round (PULSE_VIOLENCE, 3 s) -- and its hint once in this. */
#define HYRULE_BOUNCE_QUIET_MS  2500L
#define HYRULE_BOUNCE_HINT_MS   60000L

bool hyrule_blow_turned_aside( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];
    int left;

    if ( ch == NULL || victim == NULL || ch == victim )
        return false;

    if ( hyrule_enemy_is_invincible( victim ) )
    {
        act( "Your blow passes through $N without effect: nothing harms it. Go round it.",
             ch, NULL, victim, TO_CHAR );
        act( "$n's blow passes through $N without effect.", ch, NULL, victim, TO_NOTVICT );
        stop_fighting( victim, true );
        return true;
    }

    if ( hyrule_patra_eyes_left( victim ) > 0 )
    {
        victim->hyrule_state++;
        left = hyrule_patra_eyes_left( victim );
        if ( left > 0 )
            snprintf( buf, sizeof(buf),
                      "Your blow cuts down one of the eyes orbiting $N -- %d left. The great "
                      "eye is out of reach until the ring is broken.", left );
        else
            snprintf( buf, sizeof(buf),
                      "Your blow cuts down the last orbiting eye: $N is open to attack!" );
        act( buf, ch, NULL, victim, TO_CHAR );
        act( "$n cuts down one of the eyes orbiting $N.", ch, NULL, victim, TO_NOTVICT );
        return true;
    }

    /* Every digdogger, Level 5's guardian included, as on the NES; the
       Recorder lies in Level 5's own cellar, before its guardian. */
    if ( hyrule_is_digdogger( victim )
    &&   victim->hyrule_state != HYRULE_DIGDOGGER_SHRUNK )
    {
        long now = playlog_now_ms();

        /* Once a round, not once a blow (owner, 2026-11-10: a hasted
           Master Sword said it nine times a round), and the hint at most
           once a minute: a round's blows all bounce alike. */
        if ( ch->bounce_said_ms > 0 && now - ch->bounce_said_ms < HYRULE_BOUNCE_QUIET_MS
        &&   now >= ch->bounce_said_ms )
            return true;
        ch->bounce_said_ms = now;
        if ( ch->bounce_hint_ms <= 0 || now - ch->bounce_hint_ms >= HYRULE_BOUNCE_HINT_MS
        ||   now < ch->bounce_hint_ms )
        {
            ch->bounce_hint_ms = now;
            act( "Your blows bounce off $N's great rolling bulk: it is far too big to hurt. "
                 "Something must make it smaller -- a tune, the old men say.",
                 ch, NULL, victim, TO_CHAR );
        }
        else
            act( "Your blows bounce off $N's great rolling bulk.", ch, NULL, victim, TO_CHAR );
        act( "$n's blows bounce off $N's great rolling bulk.", ch, NULL, victim, TO_NOTVICT );
        return true;
    }
    return false;
}

static bool is_hyrule_enemy( const CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim) && victim->pIndexData != NULL
        && victim->pIndexData->vnum >= HYRULE_TIER_FIRST_VNUM
        && victim->pIndexData->vnum <= HYRULE_TIER_LAST_VNUM;
}

/* Whether victim is still standing in ch's room: the safe question after
   anything that may have killed it, since a dead mobile is freed. */
static bool still_here( CHAR_DATA *ch, CHAR_DATA *victim )
{
    CHAR_DATA *here;

    if ( ch == NULL || ch->in_room == NULL || victim == NULL )
        return false;
    for ( here = ch->in_room->people; here != NULL; here = here->next_in_room )
        if ( here == victim )
            return true;
    return false;
}

static bool shot_refused( CHAR_DATA *ch, CHAR_DATA *victim, const char *verb )
{
    char buf[MAX_STRING_LENGTH];

    if ( victim == NULL )
    {
        snprintf( buf, sizeof(buf), "%s at whom? They must be here with you.\n\r", verb );
        send_to_char( buf, ch );
        return true;
    }
    if ( victim == ch )
    {
        send_to_char( "Not at yourself.\n\r", ch );
        return true;
    }
    if ( is_safe( ch, victim ) )
        return true;
    if ( victim->fighting != NULL && victim->fighting != ch
    &&   !is_same_group( ch, victim->fighting ) )
    {
        send_to_char( "Kill stealing is not permitted.\n\r", ch );
        return true;
    }
    return false;
}

static void calm_stun( CHAR_DATA *victim )
{
    AFFECT_DATA af;
    int sn = skill_lookup( "calm" );

    if ( sn < 0 || IS_AFFECTED(victim, AFF_CALM) )
        return;
    stop_fighting( victim, true );
    af.type      = (sh_int) sn;
    af.level     = victim->level;
    af.duration  = 0;
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_CALM;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
}

/*
 * do_shoot asks this first. True when it was a Hyrule bow or boomerang
 * and the shot has been dealt with, whatever came of it.
 *
 * The bow needs no Archery: it shoots an enemy in the room for its dice,
 * your damroll and half your level, and each arrow costs a rupee, as on
 * the NES. A pols voice dies to one arrow. Gohma's finishing blow is the
 * bow's already (damage() in fight.c).
 *
 * A boomerang is thrown and comes back: light damage, and the enemy is
 * stunned out of the fight until it is struck again; a keese or a gel dies
 * outright. A guardian is too big to stun.
 */
bool hyrule_shoot( CHAR_DATA *ch, OBJ_DATA *weapon, char *argument )
{
    CHAR_DATA *victim;
    int vnum;
    int dam;

    if ( weapon == NULL || weapon->pIndexData == NULL )
        return false;
    vnum = weapon->pIndexData->vnum;
    if ( vnum != OBJ_VNUM_HYRULE_BOW && vnum != OBJ_VNUM_HYRULE_BOOMERANG
    &&   vnum != OBJ_VNUM_HYRULE_MAGICAL_BOOMERANG )
        return false;

    victim = argument[0] != '\0' ? get_char_room( ch, argument ) : ch->fighting;

    if ( vnum == OBJ_VNUM_HYRULE_BOW )
    {
        if ( !hyrule_carries( ch, OBJ_VNUM_HYRULE_ARROWS ) )
        {
            send_to_char( "You have no arrows. The arrow shops sell a quiver for 80 gold.\n\r", ch );
            return true;
        }
        if ( shot_refused( ch, victim, "Shoot" ) )
            return true;
        if ( !has_enough_gold( ch, 1 ) )
        {
            send_to_char( "Each arrow costs a gold coin, and you have none.\n\r", ch );
            return true;
        }
        add_money( ch, -1 );
        check_killer( ch, victim );
        WAIT_STATE( ch, PULSE_VIOLENCE );
        act( "You draw, aim at $N and let an arrow fly.", ch, NULL, victim, TO_CHAR );
        act( "$n draws, aims at $N and lets an arrow fly.", ch, NULL, victim, TO_NOTVICT );
        act( "$n draws and looses an arrow at you!", ch, NULL, victim, TO_VICT );
        if ( hyrule_kind_is( victim, HYRULE_KIND_POLS_VOICE ) )
        {
            act( "$N shrieks at the arrow's whistle and bursts like a bubble!",
                 ch, NULL, victim, TO_CHAR );
            act( "$N shrieks at the arrow's whistle and bursts like a bubble!",
                 ch, NULL, victim, TO_NOTVICT );
            hyrule_exact_blow = true;
            damage( ch, victim, victim->hit + 10, gsn_archery, DAM_PIERCE );
            /* Gone means the arrow killed it; the pointer is not read. */
            if ( !still_here( ch, victim ) )
                achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_POLS_ARROW, true );
            return true;
        }
        dam = dice( weapon->value[1], weapon->value[2] ) + GET_DAMROLL(ch) + ch->level / 2;
        damage( ch, victim, UMAX( 1, dam ), gsn_archery, DAM_PIERCE );
        return true;
    }

    if ( shot_refused( ch, victim, "Throw" ) )
        return true;
    check_killer( ch, victim );
    WAIT_STATE( ch, PULSE_VIOLENCE );
    act( "You hurl $p at $N; it whirls out and back to your hand.", ch, weapon, victim, TO_CHAR );
    act( "$n hurls $p at $N, and it whirls back to $s hand.", ch, weapon, victim, TO_NOTVICT );
    act( "$n hurls $p at you!", ch, weapon, victim, TO_VICT );
    if ( hyrule_kind_is( victim, HYRULE_KIND_KEESE ) || hyrule_kind_is( victim, HYRULE_KIND_GEL ) )
    {
        hyrule_exact_blow = true;
        damage( ch, victim, victim->hit + 10, TYPE_UNDEFINED, DAM_BASH );
        return true;
    }
    dam = dice( weapon->value[1], weapon->value[2] ) + ch->level / 4
        + ( vnum == OBJ_VNUM_HYRULE_MAGICAL_BOOMERANG ? ch->level / 4 : 0 );
    damage( ch, victim, UMAX( 1, dam ), TYPE_UNDEFINED, DAM_BASH );
    /* The blow may have killed it, and a dead mobile is freed: look for it
       in the room again rather than trust the pointer. */
    if ( still_here( ch, victim ) && victim->position > POS_STUNNED
    &&   is_hyrule_enemy( victim ) && !IS_AFFECTED(victim, AFF_CALM) )
    {
        calm_stun( victim );
        act( "$N reels, stunned, and forgets the fight.", ch, NULL, victim, TO_CHAR );
        act( "$N reels, stunned, and forgets the fight.", ch, NULL, victim, TO_NOTVICT );
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_BOOMERANG_STUN, true );
    }
    return true;
}

/* --------------------------------------------------------------------
 * Candles, bait, the Recorder, the potions and the Rod.
 * ------------------------------------------------------------------ */

/* BURN at a creature: a lick of flame from the candle in the light slot.
   The Red Candle burns hotter, and a gibdo's wrappings catch at once. */
void hyrule_burn_creature( CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *candle )
{
    bool red = candle->pIndexData != NULL
            && candle->pIndexData->vnum == OBJ_VNUM_HYRULE_RED_CANDLE;
    int dam;

    if ( victim == ch || is_safe( ch, victim ) )
        return;
    /* The Blue Candle flares once a room, as on the NES; the Red Candle
       as often as you like. Said before anything is spent. */
    if ( !red && !IS_NPC(ch) && ch->pcdata != NULL
    &&   ch->pcdata->hyrule_candle_room == ch->in_room->vnum )
    {
        send_to_char( "The Blue Candle has flared once in this room already; it will flare\n\r"
                      "again in the next. (The Red Candle burns as often as you like.)\n\r", ch );
        return;
    }
    if ( !red && !IS_NPC(ch) && ch->pcdata != NULL )
        ch->pcdata->hyrule_candle_room = ch->in_room->vnum;
    check_killer( ch, victim );
    WAIT_STATE( ch, PULSE_VIOLENCE );
    act( "You thrust $p at $N and a tongue of flame leaps from it!", ch, candle, victim, TO_CHAR );
    act( "$n thrusts $p at $N, and a tongue of flame leaps out!", ch, candle, victim, TO_NOTVICT );
    act( "$n thrusts $p at you, and fire leaps out!", ch, candle, victim, TO_VICT );
    dam = red ? ch->level + dice( 3, 8 ) : ch->level / 2 + dice( 2, 6 );
    if ( hyrule_kind_is( victim, HYRULE_KIND_GIBDO ) )
        dam *= 2;
    damage( ch, victim, UMAX( 1, dam ), TYPE_UNDEFINED, DAM_FIRE );
}

/* FEED BAIT with no hungry Goriya about: set it down, and the room's
   enemies forget the fight and turn to the smell. The bait is kept, as on
   the NES; a guardian is not fooled. */
bool hyrule_set_bait( CHAR_DATA *ch, OBJ_DATA *bait )
{
    CHAR_DATA *victim;
    bool calmed = false;

    if ( ch->in_room == NULL || !is_hyrule_vnum( ch->in_room->vnum ) )
    {
        send_to_char( "Nothing here is hungry for it.\n\r", ch );
        return false;
    }
    WAIT_STATE( ch, 2 * PULSE_VIOLENCE );
    act( "You set $p down and step back.", ch, bait, NULL, TO_CHAR );
    act( "$n sets $p down and steps back.", ch, bait, NULL, TO_ROOM );
    for ( victim = ch->in_room->people; victim != NULL; victim = victim->next_in_room )
    {
        if ( !is_hyrule_enemy( victim ) || IS_AFFECTED(victim, AFF_CALM) )
            continue;
        calm_stun( victim );
        act( "$n sniffs, forgets you, and noses at the bait.", victim, NULL, NULL, TO_ROOM );
        calmed = true;
    }
    if ( !calmed )
        send_to_char( "Nothing here takes any notice of it.\n\r", ch );
    act( "You pick $p up again.", ch, bait, NULL, TO_CHAR );
    return calmed;
}

/* Where the Recorder's whirlwind sets you down: each dungeon's screen. */
static const int hyrule_dungeon_screens[9] =
{
    30271, 30276, 30205, 30253, 30323, 30282, 30250, 30229, 30317
};

/* The dungeon a character is working on: the lowest whose Triforce piece
   they do not carry, or 0 once all nine are theirs. */
int hyrule_next_level( CHAR_DATA *ch )
{
    int level;

    for ( level = 1; level <= 9; level++ )
        if ( !hyrule_carries( ch, HYRULE_PIECE_VNUM( level ) ) )
            return level;
    return 0;
}

/* Where the whirlwind may take a character: a dungeon they have won, and
   the one they are working on (owner, 2026-10-04). */
static bool recorder_may_visit( CHAR_DATA *ch, int level )
{
    int next = hyrule_next_level( ch );

    return next == 0 || level == next
        || hyrule_carries( ch, HYRULE_PIECE_VNUM( level ) );
}

/* "1 2 3 4" -- the levels the whirlwind will take this character to. */
static void recorder_choices( CHAR_DATA *ch, char *out, size_t size )
{
    char item[16];
    int level;

    out[0] = '\0';
    for ( level = 1; level <= 9; level++ )
        if ( recorder_may_visit( ch, level ) )
        {
            snprintf( item, sizeof(item), "%s%d", out[0] != '\0' ? " " : "", level );
            toc_strlcat( out, item, size );
        }
}

/*
 * The Recorder's tune on one digdogger: 1 when it shrinks to a third and
 * a blade can bite, -1 for one already shrunk (the tune does nothing
 * more), 0 for anything that is not a digdogger. Once for each digdogger
 * (L_Digdogger_AfterFlute, Z_04.asm:5166: the flute splits it for good);
 * it used to shrink again whenever one had healed back above a third.
 * Level 5's guardian room holds a PLAY puzzle aimed at Digdogger (its
 * resonant shell), and the puzzle took a third of its health without
 * marking it shrunk, so the first tune there left every blow bouncing
 * (playtest, 2026-11-13): trigger_puzzle_manipulation asks this first.
 */
int hyrule_digdogger_shrink( CHAR_DATA *victim )
{
    if ( !hyrule_is_digdogger( victim ) )
        return 0;
    if ( victim->hyrule_state == HYRULE_DIGDOGGER_SHRUNK )
        return -1;
    victim->hyrule_state = HYRULE_DIGDOGGER_SHRUNK;
    victim->hit = UMIN( victim->hit, UMAX( 1, victim->max_hit / 3 ) );
    act( "$n shudders at the melody and shrinks to a third of its size -- now a blade can bite!",
         victim, NULL, NULL, TO_ROOM );
    return 1;
}

/*
 * The Recorder with no lake to drain. It shrinks every digdogger in the
 * room to a third of its health, once; and on the overworld its whirlwind
 * carries you to a dungeon's entrance -- any you have won, and the one you
 * are working on next. PLAY RECORDER goes to the next of those in turn
 * (the one you are working on first, from anywhere that is not a dungeon's
 * screen); PLAY RECORDER <level> goes straight to that one. True when the
 * tune did something.
 */
bool hyrule_play_recorder( CHAR_DATA *ch, const char *argument )
{
    CHAR_DATA *victim;
    ROOM_INDEX_DATA *to_room;
    char buf[MAX_STRING_LENGTH];
    char choices[64];
    bool shrank = false;
    int here = -1;
    int want = 0;
    int step;
    int i;

    for ( victim = ch->in_room->people; victim != NULL; victim = victim->next_in_room )
        if ( hyrule_digdogger_shrink( victim ) > 0 )
            shrank = true;
    if ( shrank )
    {
        WAIT_STATE( ch, PULSE_VIOLENCE );
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_DIGDOGGER_RECORDER, true );
        return true;
    }

    if ( ch->in_room->vnum < HYRULE_OVERWORLD_FIRST
    ||   ch->in_room->vnum > HYRULE_OVERWORLD_LAST )
    {
        if ( IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) )
        {
            send_to_char( "Down here the tune finds no wind to call. Play it under the open sky.\n\r", ch );
            return true;
        }
        return false;
    }
    if ( ch->fighting != NULL )
    {
        send_to_char( "A whirlwind will not come for someone in the middle of a fight.\n\r", ch );
        return true;
    }

    recorder_choices( ch, choices, sizeof(choices) );
    if ( argument != NULL && argument[0] != '\0' )
    {
        if ( !is_number( argument )
        ||   !parse_int( argument, 1, 9, &want ) )
        {
            snprintf( buf, sizeof(buf),
                      "Name a dungeon by its level: PLAY RECORDER <1-9>. "
                      "The wind will carry you to %s.\n\r", choices );
            send_to_char( buf, ch );
            return true;
        }
        if ( !recorder_may_visit( ch, want ) )
        {
            snprintf( buf, sizeof(buf),
                      "The wind stirs, then dies. It knows the way to the dungeons you have\n\r"
                      "won and to the one you are working on: %s.\n\r", choices );
            send_to_char( buf, ch );
            return true;
        }
    }
    else
    {
        int next = hyrule_next_level( ch );

        for ( i = 0; i < 9; i++ )
            if ( hyrule_dungeon_screens[i] == ch->in_room->vnum )
                here = i;
        if ( here < 0 && next > 0 )
            want = next;
        else
            for ( step = 1; step <= 9; step++ )
            {
                i = ( here + step + 9 ) % 9;
                if ( recorder_may_visit( ch, i + 1 ) )
                {
                    want = i + 1;
                    break;
                }
            }
    }

    if ( want < 1 || ( to_room = get_room_index( hyrule_dungeon_screens[want - 1] ) ) == NULL )
    {
        send_to_char( "The wind stirs, then dies.\n\r", ch );
        return true;
    }
    if ( to_room == ch->in_room )
    {
        snprintf( buf, sizeof(buf),
                  "The wind circles you and settles: you are already at Level %d's door.\n\r"
                  "PLAY RECORDER <level> goes to another -- %s.\n\r", want, choices );
        send_to_char( buf, ch );
        return true;
    }

    act( "A whirlwind spins down out of a clear sky and snatches you up!", ch, NULL, NULL, TO_CHAR );
    act( "A whirlwind spins down, snatches $n up and is gone.", ch, NULL, NULL, TO_ROOM );
    char_from_room( ch );
    char_to_room( ch, to_room );
    act( "A whirlwind spins down and sets $n on the grass.", ch, NULL, NULL, TO_ROOM );
    do_look( ch, "auto" );
    snprintf( buf, sizeof(buf),
              "The whirlwind sets you down at Level %d. Play again to ride on, or\n\r"
              "PLAY RECORDER <level> to go straight to one: %s.\n\r", want, choices );
    send_to_char( buf, ch );
    WAIT_STATE( ch, PULSE_VIOLENCE );
    return true;
}

/* --------------------------------------------------------------------
 * The owl.
 *
 * Owner, 2026-10-04: coming out of a dungeon you have won by its returning
 * light (or Zelda's portal), an owl lands and says where the next dungeon
 * is and what opens it. The directions are walked from the overworld as
 * it is generated; tests/test_hyrule_walkthrough.py walks them.
 * ------------------------------------------------------------------ */

static const char *const hyrule_owl_hints[10] =
{
    /* 0: all nine pieces */
    "All nine pieces of the Triforce are yours. Hold them together and "
    "COMBINE TRIFORCE, and Hyrule is whole again. Well done, hero!",
    /* 1 */
    "Level 1, the Eagle's Gate, stands across the river west of the River "
    "Landing. From where you came into Hyrule go north, then east to Bush Row, "
    "then north three times to the Landing, and cross the stepping stones "
    "west.",
    /* 2 */
    "Level 2, the Moon Gate, lies to the east across the water. From the "
    "Crossroads South of the Lake go east through the meadows to Moblin "
    "Hollow, north to the Wooded Crossroads, west to the Eastern Dock, and "
    "north from the dock to it.",
    /* 3 */
    "Level 3, the Grove of the Manji, is in the south-west. From the Rock "
    "Wall Above the Start go west past the Candle Shop Knoll, the Forest "
    "Stream, the Herb-Gatherers' Wood and the Bramble Wood, then south to the Path to "
    "the Manji and east into the grove.",
    /* 4 */
    "Level 4 is on the Isle of the Snake in Lake Hylia. From the Forest "
    "Stream go north to the Shore Below the Snake and over the plank bridge, "
    "and ENTER RAFT: Level 3's raft carries you in.",
    /* 5 */
    "Level 5, the Lizard's Gate, is in the north-east, beyond the Lost "
    "Hills. From the Southern Sands go north through the Shaded Grove to the "
    "Sands Below the Hills, east to the North Cliffs, north to Lone Armos "
    "Ridge and west into the Lost Hills -- then north four times. Going "
    "west always leads out; any other way, the hills turn you round.",
    /* 6 */
    "Level 6, the Dragon's Gate, is in the far north-west. Go west from the "
    "Old Forest Clearing into the Lost Woods and walk north, west, south, "
    "west to come out at the Western Meadow Edge; then north twice into the "
    "graveyard, east to the Hollow of Headstones, north to the Graveyard "
    "Gate, east to Ghost Hill, and north up the steps.",
    /* 7 */
    "Level 7 lies beneath the Still Pond in the west. From the Shore Below "
    "the Snake go west past the Forest River Ford and the Fairy Path to the "
    "Lost Woods Crossing, then north. PLAY RECORDER at the pond to drain it.",
    /* 8 */
    "Level 8 hides in the Lion's Thicket, east of where you came into "
    "Hyrule. From Bush Row go east along the river to the Dark Pine Stand "
    "and on into the thicket, and BURN the bush there with a candle.",
    /* 9 */
    "Level 9 is beneath Spectacle Rock on Death Mountain. From the River "
    "Landing go north to the Withered Thicket, west to the Foot of Death "
    "Mountain, north up the Mountain Stair to the Summit Road, and west "
    "twice. BOMB the rock with all eight pieces in hand."
};

/* Send text word-wrapped at 76 columns, each line indented by indent. */
static void hyrule_send_wrapped( CHAR_DATA *ch, const char *text, int indent )
{
    char out[2 * MAX_STRING_LENGTH];
    size_t col = 0;
    const char *p = text;

    out[0] = '\0';
    while ( *p != '\0' )
    {
        const char *end = strchr( p, ' ' );
        size_t word = end != NULL ? (size_t)( end - p ) : strlen( p );
        char piece[MAX_INPUT_LENGTH];

        if ( col == 0 )
        {
            int i;

            for ( i = 0; i < indent; i++ )
                toc_strlcat( out, " ", sizeof(out) );
            col = indent > 0 ? (size_t) indent : 0;
        }
        else if ( col + 1 + word > 76 )
        {
            toc_strlcat( out, "\n\r", sizeof(out) );
            col = 0;
            continue;
        }
        else
        {
            toc_strlcat( out, " ", sizeof(out) );
            col++;
        }
        if ( word >= sizeof(piece) )
            word = sizeof(piece) - 1;
        memcpy( piece, p, word );
        piece[word] = '\0';
        toc_strlcat( out, piece, sizeof(out) );
        col += word;
        p += word;
        while ( *p == ' ' )
            p++;
    }
    if ( col > 0 )
        toc_strlcat( out, "\n\r", sizeof(out) );
    send_to_char( out, ch );
}

/* The owl's advice for the dungeon this character is working on. */
void hyrule_owl_advice( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int next = hyrule_next_level( ch );

    hyrule_send_wrapped( ch, hyrule_owl_hints[next], 2 );
    if ( next > 0 )
    {
        snprintf( buf, sizeof(buf),
                  "Its door asks for the Triforce piece of Level %d, and its "
                  "guardian's chamber for Level %d's treasure; the Oracle knows "
                  "every path in Hyrule if you lose the way, and once you hold the "
                  "Recorder, PLAY RECORDER carries you to any dungeon you have won "
                  "and to the next.", next > 1 ? next - 1 : 0, next > 1 ? next - 1 : 0 );
        if ( next > 1 )
            hyrule_send_wrapped( ch, buf, 2 );
        else
            hyrule_send_wrapped( ch, "The Oracle knows every path in Hyrule if you lose the way.", 2 );
    }
}

/* Coming out of a dungeon you have won, by its returning light: the owl. */
void hyrule_owl_after_portal( CHAR_DATA *ch, ROOM_INDEX_DATA *from )
{
    const HYRULE_DUNGEON_GATE *gate;
    int level;

    if ( IS_NPC(ch) || from == NULL || ch->in_room == NULL
    ||   ch->in_room->vnum < HYRULE_OVERWORLD_FIRST
    ||   ch->in_room->vnum > HYRULE_OVERWORLD_LAST )
        return;
    for ( level = 1; level <= 9; level++ )
        if ( ( gate = hyrule_dungeon_gate( level ) ) != NULL
        &&   from->vnum >= gate->first_room && from->vnum <= gate->last_room )
            break;
    if ( level > 9 || !hyrule_carries( ch, HYRULE_PIECE_VNUM( level ) ) )
        return;

    send_to_char( "\n\rWith a rush of wings, a great owl drops out of the sky and lands on a\n\r"
                  "branch beside you. It blinks at you and hoots:\n\r\n\r", ch );
    act( "A great owl drops out of the sky beside $n and hoots at $m.",
         ch, NULL, NULL, TO_ROOM );
    hyrule_owl_advice( ch );
    send_to_char( "\n\rThe owl spreads its wings and is gone.\n\r", ch );
}

/* The red 2nd Potion turns blue when drunk, as on the NES. */
void hyrule_after_quaff( CHAR_DATA *ch, int vnum )
{
    OBJ_INDEX_DATA *blue;
    OBJ_DATA *potion;

    if ( vnum != OBJ_VNUM_HYRULE_RED_POTION || ch == NULL || ch->in_room == NULL
    ||   ( blue = get_obj_index( OBJ_VNUM_HYRULE_BLUE_POTION ) ) == NULL )
        return;
    potion = create_object( blue, blue->level );
    potion->cost = 0;
    obj_to_char( potion, ch );
    act( "What is left in the bottle turns blue: $p.", ch, potion, NULL, TO_CHAR );
}

bool hyrule_rod_is_endless( const OBJ_DATA *wand )
{
    return wand != NULL && wand->pIndexData != NULL
        && wand->pIndexData->vnum == OBJ_VNUM_HYRULE_MAGICAL_ROD;
}

/* After the Rod's blast: with the Magic Book carried it bursts into flame
   as well. victim may not have survived the blast, so it is looked for in
   the room again rather than trusted. */
void hyrule_after_zap( CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *wand )
{
    if ( !hyrule_rod_is_endless( wand ) || victim == NULL || ch->in_room == NULL
    ||   !hyrule_carries( ch, OBJ_VNUM_HYRULE_MAGIC_BOOK ) )
        return;
    if ( !still_here( ch, victim ) || victim == ch || is_safe( ch, victim ) )
        return;
    act( "The Magic Book flares, and the Rod's blast bursts into flame around $N!",
         ch, NULL, victim, TO_CHAR );
    act( "A burst of flame from $n's rod engulfs $N!", ch, NULL, victim, TO_NOTVICT );
    act( "A burst of flame from $n's rod engulfs you!", ch, NULL, victim, TO_VICT );
    achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_ROD_FIRE, true );
    damage( ch, victim, dice( 4, 10 ) + ch->level, TYPE_UNDEFINED, DAM_FIRE );
}

/* --------------------------------------------------------------------
 * The old women who sell a hint. GIVE her rupees.
 * ------------------------------------------------------------------ */

#define HYRULE_HINT_ROOM_WOODS      30330   /* A8 on the NES map */
#define HYRULE_HINT_ROOM_WATERFALL  30331   /* K2, behind the waterfall */

/* What she will take, for her refusal and for LIST. NULL in any other room. */
static const char *hint_prices( int room )
{
    if ( room == HYRULE_HINT_ROOM_WOODS )
        return "She will take 10, 30 or 50 gold.\n\r";
    if ( room == HYRULE_HINT_ROOM_WATERFALL )
        return "She will take 5, 10 or 20 gold.\n\r";
    return NULL;
}

/* do_give asks before gold changes hands. True when she has dealt with it
   (whether or not she kept the money). */
bool hyrule_paid_to_talk( CHAR_DATA *ch, CHAR_DATA *victim, int amount )
{
    const char *answer = NULL;

    if ( IS_NPC(ch) || victim == NULL || !IS_NPC(victim) || ch->in_room == NULL )
        return false;

    if ( ch->in_room->vnum == HYRULE_HINT_ROOM_WOODS )
    {
        if ( amount == 10 )
            answer = "\"This ain't enough to talk.\" She pockets it all the same.";
        else if ( amount == 30 )
            answer = "\"Go north, west, south, west to the forest of maze.\"";
        else if ( amount == 50 )
            answer = "\"Boy, you're rich!\" And that is all she says.";
    }
    else if ( ch->in_room->vnum == HYRULE_HINT_ROOM_WATERFALL )
    {
        if ( amount == 5 || amount == 10 )
            answer = "\"This ain't enough to talk.\" She pockets it all the same.";
        else if ( amount == 20 )
            answer = "\"Go up, up, the mountain ahead.\"";
    }
    else
        return false;

    if ( answer == NULL )
    {
        act( "$N pushes the coins back at you. \"Pay me and I'll talk.\"", ch, NULL, victim, TO_CHAR );
        send_to_char( hint_prices( ch->in_room->vnum ), ch );
        return true;
    }

    adjust_coin_balance( ch, -amount, TYPE_GOLD );
    act( "You pay $N.", ch, NULL, victim, TO_CHAR );
    act( "$n pays $N.", ch, NULL, victim, TO_ROOM );
    act( answer, ch, NULL, victim, TO_CHAR );
    /* Only the right sum buys words worth having. */
    if ( !str_prefix( "\"Go ", answer ) )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_HINT, true );
    return true;
}

/* The potion shops sell only to someone carrying Princess Zelda's Letter. */
bool hyrule_keeper_refuses( CHAR_DATA *keeper, CHAR_DATA *ch )
{
    if ( IS_NPC(ch) || keeper == NULL || keeper->in_room == NULL
    ||   keeper->in_room->vnum < HYRULE_POTION_SHOP_FIRST
    ||   keeper->in_room->vnum > HYRULE_POTION_SHOP_LAST
    ||   hyrule_carries( ch, OBJ_VNUM_HYRULE_LETTER ) )
        return false;
    act( "$n looks you over for a royal seal. \"Show me the Princess's letter first.\"",
         keeper, NULL, ch, TO_VICT );
    return true;
}

/* --------------------------------------------------------------------
 * LIST where somebody stands who keeps no shop (owner, 2026-11-13: LIST
 * was refused 21 times in the old men's and old women's caves; players
 * take every cave keeper for a shopkeeper). Each kind of cave says what
 * it offers and how to have it, from the tables the cave itself uses:
 * the gifts (hyrule_claims), the paid hints (hint_prices), the money
 * caves, the door repair and the money-making game. Anyone else -- the
 * dungeons' old men, the free hints -- has nothing to sell, and says
 * what they say for nothing.
 * ------------------------------------------------------------------ */

/* The first word of an object's keywords, upper case: what GET takes. */
static void get_word( const OBJ_DATA *obj, char *out, size_t size )
{
    char word[MAX_INPUT_LENGTH];
    size_t i;

    one_argument_const( obj->name != NULL ? obj->name : "", word );
    for ( i = 0; word[i] != '\0'; i++ )
        word[i] = (char) UPPER( word[i] );
    toc_strlcpy( out, word, size );
}

/* The gifts lying in this cave: a line each, and true when there were any. */
static bool list_cave_gifts( CHAR_DATA *ch, CHAR_DATA *keeper )
{
    char buf[MAX_STRING_LENGTH];
    char word[MAX_INPUT_LENGTH];
    const char *note;
    OBJ_DATA *obj;
    size_t i;
    bool found = false;
    bool choice = false;

    for ( i = 0; i < sizeof(hyrule_claims) / sizeof(hyrule_claims[0]); i++ )
    {
        const HYRULE_CLAIM *claim = &hyrule_claims[i];

        if ( claim->room != ch->in_room->vnum )
            continue;
        for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
            if ( obj->pIndexData != NULL && obj->pIndexData->vnum == claim->obj
            &&   can_see_obj( ch, obj ) )
                break;
        if ( obj == NULL )
            continue;
        if ( !found )
            act( "$N sells nothing. What lies here is a gift, free for the taking:",
                 ch, NULL, keeper, TO_CHAR );
        found = true;
        get_word( obj, word, sizeof(word) );
        note = "";
        if ( claim->choice_bit >= 0 )
        {
            choice = choice || claim->heart_bit != claim->choice_bit;
            if ( secret_has( ch, claim->choice_bit ) )
                note = "  (you have had yours)";
        }
        else if ( hyrule_carries( ch, claim->obj ) )
            note = "  (you carry one already)";
        snprintf( buf, sizeof(buf), "  %s: GET %s%s\n\r", obj->short_descr, word, note );
        send_to_char( buf, ch );
        if ( claim->hearts > 0 )
        {
            snprintf( buf, sizeof(buf),
                      "    He gives it only to a hero of %d hearts; you have %d (see HEARTS).\n\r",
                      claim->hearts, hyrule_hearts( ch ) );
            send_to_char( buf, ch );
        }
    }
    if ( choice )
        send_to_char( "Take ONE of them, once for good: the other is then no longer yours.\n\r", ch );
    return found;
}

bool hyrule_list_cave( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char said[MAX_INPUT_LENGTH];
    CHAR_DATA *keeper;
    const char *open;
    const char *close;
    const char *prices;
    size_t i;
    int room;

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL
    ||   !is_hyrule_vnum( ch->in_room->vnum ) )
        return false;
    /* A real shop answers as a shop, however its keeper is dressed. */
    for ( keeper = ch->in_room->people; keeper != NULL; keeper = keeper->next_in_room )
        if ( IS_NPC(keeper) && keeper->pIndexData != NULL && keeper->pIndexData->pShop != NULL )
            return false;
    for ( keeper = ch->in_room->people; keeper != NULL; keeper = keeper->next_in_room )
        if ( is_hyrule_bystander( keeper ) && can_see( ch, keeper ) )
            break;
    if ( keeper == NULL )
        return false;
    room = ch->in_room->vnum;

    if ( list_cave_gifts( ch, keeper ) )
        return true;

    if ( ( prices = hint_prices( room ) ) != NULL )
    {
        act( "$N sells nothing but words. Pay her for a hint: GIVE <amount> GOLD WOMAN.",
             ch, NULL, keeper, TO_CHAR );
        send_to_char( prices, ch );
        send_to_char( "The right sum buys the hint worth having.\n\r", ch );
        return true;
    }

    for ( i = 0; i < sizeof(hyrule_money_caves) / sizeof(hyrule_money_caves[0]); i++ )
    {
        if ( hyrule_money_caves[i].room != room )
            continue;
        snprintf( buf, sizeof(buf),
                  "$N sells nothing. He pays %d gold to each adventurer who finds\n\r"
                  "this cave, once, as they walk in%s",
                  hyrule_money_caves[i].rupees,
                  secret_has( ch, (int) i ) ? " -- and you have had your share." : "." );
        act( buf, ch, NULL, keeper, TO_CHAR );
        return true;
    }

    if ( room >= HYRULE_REPAIR_ROOM_FIRST && room <= HYRULE_REPAIR_ROOM_LAST )
    {
        snprintf( buf, sizeof(buf),
                  "$N sells nothing. He takes %d gold for the door repair from\n\r"
                  "anyone who walks in without his receipt, and nothing more.",
                  HYRULE_DOOR_REPAIR_GOLD );
        act( buf, ch, NULL, keeper, TO_CHAR );
        return true;
    }

    if ( room >= HYRULE_GAMBLE_LOW && room <= HYRULE_GAMBLE_HIGH )
    {
        snprintf( buf, sizeof(buf),
                  "$N sells nothing, but he will play: GAMBLE LEFT, GAMBLE MIDDLE\n\r"
                  "or GAMBLE RIGHT. You need %d gold to play.", HYRULE_GAMBLE_STAKE );
        act( buf, ch, NULL, keeper, TO_CHAR );
        return true;
    }

    if ( keeper->spec_fun != NULL && keeper->spec_fun == spec_lookup( "spec_hyrule_fairy" ) )
    {
        act( "$N sells nothing.\n\rStay here, out of a fight, and every wound you carry will close.",
             ch, NULL, keeper, TO_CHAR );
        return true;
    }

    /* Everyone else has a word to give for nothing: the quoted part of the
       line the room shows them by, when there is one. */
    open = keeper->long_descr != NULL ? strchr( keeper->long_descr, '"' ) : NULL;
    close = open != NULL ? strrchr( open + 1, '"' ) : NULL;
    if ( open != NULL && close != NULL && close > open + 1 )
    {
        toc_strlcpy( said, open, UMIN( sizeof(said), (size_t) ( close - open ) + 2 ) );
        snprintf( buf, sizeof(buf), "$N has nothing to sell, and these words cost nothing:\n\r  %s",
                  said );
        act( buf, ch, NULL, keeper, TO_CHAR );
    }
    else
        act( "$N has nothing to sell.", ch, NULL, keeper, TO_CHAR );
    return true;
}

/* --------------------------------------------------------------------
 * What a guardian leaves besides its key, Heart Container, weapon and
 * Heart Guard: three pieces of its drop table, at random -- a piece for
 * every armour slot but the neck (and Ganon's head), each the best in its
 * slot for the guardian's band (owner, 2026-10-04). The first five are
 * written by scripts/build_hyrule_area.py at
 * OBJ_VNUM_HYRULE_BOSS_DROP_FIRST + (level - 1) * 5 + n, the rest at
 * OBJ_VNUM_HYRULE_BOSS_EXTRA_FIRST + (level - 1) * 7 + n - 5, and
 * hyrule_boss_extra_drops counts the rest (BOSS_EXTRA_DROPS).
 * ------------------------------------------------------------------ */

static const int hyrule_guardian_vnums[9] =
{
    30222, 30218, 30305, 30307, 30309, 30223, 30314, 30316, 30225
};

static const int hyrule_boss_extra_drops[9] =
{
    6, 6, 6, 6, 6, 6, 6, 6, 5
};

/* The guardian of a dungeon (1 to 9), or 0: for COMPARE UPGRADES, which
   lists the drop tables beside what resets place (gear_compare.c). */
int hyrule_guardian_vnum( int level )
{
    return level >= 1 && level <= 9 ? hyrule_guardian_vnums[level - 1] : 0;
}

/* How many pieces a guardian's drop table holds; three of them fall. */
int hyrule_boss_drop_count( int level )
{
    return level >= 1 && level <= 9
        ? HYRULE_BOSS_DROPS_PER_GUARDIAN + hyrule_boss_extra_drops[level - 1] : 0;
}

/* The nth piece of a guardian's drop table: the first five, then the rest. */
int hyrule_boss_drop_vnum( int level, int n )
{
    if ( n < 0 || n >= hyrule_boss_drop_count( level ) )
        return 0;
    return n < HYRULE_BOSS_DROPS_PER_GUARDIAN
        ? OBJ_VNUM_HYRULE_BOSS_DROP_FIRST
          + ( level - 1 ) * HYRULE_BOSS_DROPS_PER_GUARDIAN + n
        : OBJ_VNUM_HYRULE_BOSS_EXTRA_FIRST
          + ( level - 1 ) * HYRULE_BOSS_EXTRA_STRIDE
          + n - HYRULE_BOSS_DROPS_PER_GUARDIAN;
}

void hyrule_boss_drops( CHAR_DATA *boss, OBJ_DATA *corpse )
{
    OBJ_INDEX_DATA *index;
    int picked[HYRULE_BOSS_DROPS_PER_KILL];
    int level = 0;
    int count = 0;
    int total;
    int i;

    if ( boss == NULL || corpse == NULL || !IS_NPC(boss) || boss->pIndexData == NULL )
        return;
    for ( i = 0; i < 9; i++ )
        if ( hyrule_guardian_vnums[i] == boss->pIndexData->vnum )
            level = i + 1;
    if ( level == 0 )
        return;

    total = hyrule_boss_drop_count( level );
    while ( count < HYRULE_BOSS_DROPS_PER_KILL && count < total )
    {
        int n = number_range( 0, total - 1 );
        bool seen = false;

        for ( i = 0; i < count; i++ )
            if ( picked[i] == n )
                seen = true;
        if ( seen )
            continue;
        picked[count++] = n;
        index = get_obj_index( hyrule_boss_drop_vnum( level, n ) );
        if ( index == NULL )
        {
            bug( "hyrule_boss_drops: missing drop for Level %d.", level );
            continue;
        }
        obj_to_obj( create_object( index, index->level ), corpse );
    }
}

/* --------------------------------------------------------------------
 * The guardians' keys, each its winner's own (owner, 2026-11-10).
 *
 * A guardian used to carry its dungeon's key by a G reset, so one key fell
 * into the corpse for whoever looted it, and it could be given, lent and
 * kept: one player handed all eight keys to a friend who took every piece
 * past living guardians, a bystander took the piece from a chest somebody
 * else had opened, and a key kept over a reset opened the refilled chest
 * with the guardian standing there again. Now:
 *
 * - the guardian carries no key; at its death every player the kill
 *   credits -- the killer (a pet's or servant's master) and the mortals
 *   of their group standing in the room, the boss achievements' own rule
 *   -- is handed a key of their own, NODROP and so bound (it goes nowhere
 *   but its holder's hands, their own corpse and the floor at a quit);
 * - a dungeon's chest gives its prize only to somebody carrying that
 *   dungeon's key, as a copy, leaving the chest's for the next of the
 *   party; and the claim spends the key -- for Ganon's chest once both
 *   the ninth piece and the Master Sword are held.
 * ------------------------------------------------------------------ */

/* The key of dungeon `level`, BOSS_KEYS in scripts/build_hyrule_area.py:
   30630-30637, and Ganon's Golden Key. */
int hyrule_guardian_key( int level )
{
    if ( level >= 1 && level <= 8 )
        return 30629 + level;
    return level == 9 ? OBJ_VNUM_HYRULE_GOLDEN_KEY : 0;
}

static int guardian_level( const CHAR_DATA *mob )
{
    int i;

    if ( mob == NULL || !IS_NPC(mob) || mob->pIndexData == NULL )
        return 0;
    for ( i = 0; i < 9; i++ )
        if ( hyrule_guardian_vnums[i] == mob->pIndexData->vnum )
            return i + 1;
    return 0;
}

static OBJ_DATA *carried_top( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return obj;
    return NULL;
}

/* raw_kill, before the corpse is made: a key for each player credited. */
/* A player, or a pet's or servant's master, struck a guardian: they
   fought it, and are owed its key if they are in the room when it dies,
   whether they joined the killer's group or the fight late (owner,
   2026-11-10: "joined late yes, left room no"). Staff never. They are
   known by serial, never by the file Id: two characters can share an Id,
   and an idle bystander sharing the fighter's was handed the key (review
   of d19b0e92). A serial is saved, so one who strikes, quits and comes
   back before it falls is still known. */
/*
 * Hyrule's order, its keys, chests and tools treat an immortal by level as
 * staff, never a mortal by trust (owner, 2026-11-12: a trusted level 14
 * killed Aquamentus and got no key -- the key handout skipped anyone at
 * staff trust). A trusted mortal plays Hyrule as a player does.
 */
void hyrule_note_striker( CHAR_DATA *ch, CHAR_DATA *guardian )
{
    int i, serial;

    if ( ch == NULL || guardian == NULL || !IS_NPC(guardian) || !is_hyrule_guardian( guardian ) )
        return;
    if ( IS_NPC(ch) && ch->master != NULL && !IS_NPC(ch->master) && IS_AFFECTED(ch, AFF_CHARM) )
        ch = ch->master;
    if ( IS_NPC(ch) || ch->pcdata == NULL || IS_IMMORTAL(ch) )
        return;
    if ( ( serial = player_serial( ch ) ) <= 0 )
        return;
    for ( i = 0; i < guardian->hyrule_struck_n; i++ )
        if ( guardian->hyrule_struck[i] == serial )
            return;
    if ( guardian->hyrule_struck_n >= HYRULE_STRUCK_MAX )
    {
        /* Full: the oldest goes, so a fighter now is never refused. */
        memmove( guardian->hyrule_struck, guardian->hyrule_struck + 1,
                 sizeof(guardian->hyrule_struck[0]) * ( HYRULE_STRUCK_MAX - 1 ) );
        guardian->hyrule_struck_n = HYRULE_STRUCK_MAX - 1;
    }
    guardian->hyrule_struck[guardian->hyrule_struck_n++] = serial;
}

bool hyrule_struck_by( const CHAR_DATA *guardian, CHAR_DATA *ch )
{
    int i, serial;

    if ( ( serial = player_serial( ch ) ) <= 0 )
        return false;
    for ( i = 0; i < guardian->hyrule_struck_n; i++ )
        if ( guardian->hyrule_struck[i] == serial )
            return true;
    return false;
}

void hyrule_guardian_slain( CHAR_DATA *killer, CHAR_DATA *guardian )
{
    OBJ_INDEX_DATA *index;
    CHAR_DATA *credit = killer;
    CHAR_DATA *rch;
    OBJ_DATA *obj, *obj_next;
    int level = guardian_level( guardian );
    int key = hyrule_guardian_key( level );
    int i;

    if ( level == 0 || guardian->in_room == NULL )
        return;
    /* A key it still holds -- given by an older reset -- goes with it. */
    for ( obj = guardian->carrying; obj != NULL; obj = obj_next )
    {
        obj_next = obj->next_content;
        for ( i = 1; i <= 9; i++ )
            if ( obj->pIndexData != NULL
            &&   obj->pIndexData->vnum == hyrule_guardian_key( i ) )
            {
                extract_obj( obj );
                break;
            }
    }

    if ( credit != NULL && IS_NPC(credit) && credit->master != NULL
    &&   !IS_NPC(credit->master) )
        credit = credit->master;
    if ( credit != NULL && ( IS_NPC(credit) || IS_IMMORTAL(credit) ) )
        credit = NULL;
    if ( ( index = get_obj_index( key ) ) == NULL )
        return;
    /* Everybody in the room at its death who fought it -- the one who
       struck it down, their group, and anybody who joined the fight late,
       grouped or not. Anybody who left the room before it fell has none. */
    for ( rch = guardian->in_room->people; rch != NULL; rch = rch->next_in_room )
    {
        if ( IS_NPC(rch) || IS_IMMORTAL(rch) )
            continue;
        if ( rch != credit && ( credit == NULL || !is_same_group( rch, credit ) )
        &&   !hyrule_struck_by( guardian, rch ) )
            continue;
        if ( carried_top( rch, key ) != NULL )
            continue;           /* one at a time: the last is unspent */
        obj = create_object( index, index->level );
        {
            const char *was = playlog_reason( "guardian-key" );

            obj_to_char( obj, rch );
            playlog_reason( was );
        }
        act( "$p comes to your hand as $N falls: it is yours alone.",
             rch, obj, guardian, TO_CHAR );
    }
}

/* What the progression asks for, bound to its finder: PROGRESSION_TOOLS in
   scripts/build_hyrule_area.py, which makes each NODROP. */
static const int hyrule_progression_tools[] =
{
    30232, 30410, 30411, 30412, 30222, 30413, 30414, 30416, 30218
};

bool hyrule_progression_tool( int vnum )
{
    size_t i;

    for ( i = 0; i < sizeof(hyrule_progression_tools) / sizeof(hyrule_progression_tools[0]); i++ )
        if ( hyrule_progression_tools[i] == vnum )
            return true;
    return false;
}

/*
 * GET of a progression tool lying in Hyrule, on the floor or in a box
 * there (get_obj, after every check that could refuse it): each player is
 * handed a copy of their own and the original stays for the next, so a
 * party equips without waiting on a reset -- a bound tool cannot be passed
 * along (owner, 2026-11-10). One each.
 */
bool hyrule_tool_claim( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container )
{
    ROOM_INDEX_DATA *where;
    OBJ_DATA *copy;

    if ( obj == NULL || obj->pIndexData == NULL || IS_NPC(ch)
    ||   IS_IMMORTAL(ch)
    ||   !hyrule_progression_tool( obj->pIndexData->vnum ) )
        return false;
    /* Lying on the floor, where the dungeon lays them, and nowhere else:
       from a corpse, a bag or any box, the object itself is taken by the
       ordinary rules (review, 2026-11-10: the chest claim's twin mistake
       took any container in Hyrule for the authored one). */
    if ( container != NULL )
        return false;
    where = obj->in_room;
    if ( where == NULL || !IS_HYRULE_ROOM_VNUM( where->vnum ) )
        return false;

    if ( hyrule_carries( ch, obj->pIndexData->vnum ) )
    {
        act( "You already carry $p; this one is for somebody else.", ch, obj, NULL, TO_CHAR );
        return true;
    }
    /* A room's reward stays where it appeared for the rest of the party,
       so it is earned again after a reset fills the room: while the
       room's foes stand, it is theirs. */
    {
        CHAR_DATA *rch;

        for ( rch = where->people; rch != NULL; rch = rch->next_in_room )
            if ( hyrule_foe( rch ) )
            {
                act( "$N stands between you and $p; clear the room first.",
                     ch, obj, rch, TO_CHAR );
                return true;
            }
    }
    copy = create_object( obj->pIndexData, obj->level );
    obj_to_char( copy, ch );
    if ( container != NULL )
    {
        act( "You get $p from $P.", ch, copy, container, TO_CHAR );
        act( "$n gets $p from $P.", ch, copy, container, TO_ROOM );
    }
    else
    {
        act( "You get $p.", ch, copy, NULL, TO_CHAR );
        act( "$n gets $p.", ch, copy, NULL, TO_ROOM );
    }
    return true;
}

/* The dungeon a prize belongs to: its Triforce piece, or Ganon's Master
   Sword. 0 for anything else. */
static int prize_level( const OBJ_DATA *obj )
{
    int vnum;

    if ( obj == NULL || obj->pIndexData == NULL )
        return 0;
    vnum = obj->pIndexData->vnum;
    if ( vnum >= HYRULE_PIECE_FIRST_VNUM && vnum <= HYRULE_PIECE_LAST_VNUM )
        return vnum - HYRULE_PIECE_FIRST_VNUM + 1;
    return vnum == OBJ_VNUM_HYRULE_MASTER_SWORD ? 9 : 0;
}

/*
 * GET of a prize from a container lying in Hyrule (get_obj, after every
 * check that could refuse it). True when this handled it: refused for
 * want of the key, or given. The chest keeps its own copy for the rest of
 * the party, as a cave keeps its gift (hyrule_claim).
 */
bool hyrule_chest_claim( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container )
{
    OBJ_DATA *copy, *key_obj;
    int level = prize_level( obj );
    int key = hyrule_guardian_key( level );

    /* The dungeon's own chest, lying where it stands, and nothing else: a
       claim on any container in Hyrule took a player's own corpse for a
       chest, and refused its owner the piece and the Master Sword they
       had died holding, their keys long spent (review, 2026-11-10). A
       corpse, a bag or anything else gives up the very object it holds,
       by the ordinary rules (the bound-item guard in get_obj). */
    if ( level == 0 || container == NULL || container->in_room == NULL
    ||   container->pIndexData == NULL
    ||   container->pIndexData->vnum != OBJ_VNUM_HYRULE_CHEST_FIRST + level - 1
    ||   !IS_HYRULE_ROOM_VNUM( container->in_room->vnum )
    ||   IS_NPC(ch) || IS_IMMORTAL(ch) )
        return false;

    if ( ( key_obj = carried_top( ch, key ) ) == NULL )
    {
        act( "$p is for those who defeated this dungeon's guardian, each with its key; "
             "you carry none.", ch, obj, NULL, TO_CHAR );
        return true;
    }
    if ( obj->pIndexData->vnum == OBJ_VNUM_HYRULE_MASTER_SWORD
    &&   hyrule_carries( ch, OBJ_VNUM_HYRULE_MASTER_SWORD ) )
    {
        act( "You already hold $p.", ch, obj, NULL, TO_CHAR );
        return true;
    }

    copy = create_object( obj->pIndexData, obj->level );
    obj_to_char( copy, ch );
    act( "You get $p from $P.", ch, copy, container, TO_CHAR );
    act( "$n gets $p from $P.", ch, copy, container, TO_ROOM );
    /* The chest's achievement for every keyholder who claims from it, not
       only whoever OPENed it closed (review, 2026-11-13: a chest left open
       credited nobody after the first). The key proves the guardian. */
    achievement_record_hyrule_chest( ch, level - 1 );

    /* The claim is made: the key is spent -- for Ganon's chest once both
       of its prizes are held, whichever was taken first. */
    if ( level < 9
    ||   ( hyrule_carries( ch, HYRULE_PIECE_LAST_VNUM )
        && hyrule_carries( ch, OBJ_VNUM_HYRULE_MASTER_SWORD ) ) )
    {
        act( "$p crumbles away in your hand, its work done.", ch, key_obj, NULL, TO_CHAR );
        extract_obj( key_obj );
    }
    save_char_obj( ch );
    return true;
}

/* --------------------------------------------------------------------
 * The tenth enemy has the bomb: ten Hyrule enemies killed in a row
 * without a wound, and the tenth leaves you a bomb (Level 8's old man).
 * ------------------------------------------------------------------ */

/* Whether an exit is a way that has to be bombed open: a cracked wall or
   rock, a bomb cave, Level 9's door. */
static bool exit_wants_bomb( const EXIT_DATA *pexit )
{
    return pexit != NULL && pexit->keyword != NULL
        && ( is_name( "cracked", pexit->keyword ) || is_name( "bomb", pexit->keyword ) );
}

/* A room with a bomb wall in it, or next door to one. */
static bool near_bomb_wall( ROOM_INDEX_DATA *room )
{
    int door;

    if ( room == NULL )
        return false;
    for ( door = 0; door < 10; door++ )
    {
        EXIT_DATA *pexit = room->exit[door];
        int other;

        if ( pexit == NULL )
            continue;
        if ( exit_wants_bomb( pexit ) )
            return true;
        if ( pexit->u1.to_room == NULL )
            continue;
        for ( other = 0; other < 10; other++ )
            if ( exit_wants_bomb( pexit->u1.to_room->exit[other] ) )
                return true;
    }
    return false;
}

/* One bomb into a character's bag, if it has room. True when given. */
static bool give_one_bomb( CHAR_DATA *ch )
{
    OBJ_INDEX_DATA *index;
    OBJ_DATA *bomb;

    if ( hyrule_bombs_carried( ch ) >= hyrule_bomb_capacity( ch )
    ||   ( index = get_obj_index( OBJ_VNUM_HYRULE_BOMBS ) ) == NULL )
        return false;
    bomb = create_object( index, 0 );
    bomb->value[0] = 1;
    bomb->cost = 0;
    obj_to_char( bomb, ch );
    if ( !hyrule_bought( ch, bomb ) )
        name_bombs( bomb );
    return true;
}

/* A bomb in four from an enemy killed where the walls want bombing
   (owner, 2026-10-04): nobody should have to walk out to a shop to get
   past a cracked wall the dungeon put in front of them. */
#define HYRULE_BOMB_DROP_CHANCE 25

void hyrule_note_kill( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || !is_hyrule_enemy( victim ) )
        return;
    if ( near_bomb_wall( ch->in_room )
    &&   number_percent() <= HYRULE_BOMB_DROP_CHANCE
    &&   give_one_bomb( ch ) )
        act( "$N leaves a bomb behind, and you tuck it into your bag.",
             ch, NULL, victim, TO_CHAR );
    if ( ++ch->pcdata->hyrule_streak < 10 )
        return;
    ch->pcdata->hyrule_streak = 0;
    if ( give_one_bomb( ch ) )
    {
        send_to_char( "Ten foes in a row without a scratch: the tenth leaves you a bomb.\n\r", ch );
        achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_TENTH_BOMB, true );
    }
}

void hyrule_note_wound( CHAR_DATA *victim )
{
    if ( victim != NULL && !IS_NPC(victim) && victim->pcdata != NULL )
        victim->pcdata->hyrule_streak = 0;
}

/* --------------------------------------------------------------------
 * The fountain fairies (spec_hyrule_fairy in special.c calls this).
 * ------------------------------------------------------------------ */

bool hyrule_fairy_restores( CHAR_DATA *fairy )
{
    CHAR_DATA *ch;
    bool healed = false;

    if ( fairy == NULL || fairy->in_room == NULL )
        return false;
    for ( ch = fairy->in_room->people; ch != NULL; ch = ch->next_in_room )
    {
        if ( IS_NPC(ch) || ch->fighting != NULL
        || ( ch->hit >= ch->max_hit && ch->mana >= ch->max_mana && ch->move >= ch->max_move ) )
            continue;
        ch->hit  = UMAX( ch->hit, ch->max_hit );
        ch->mana = UMAX( ch->mana, ch->max_mana );
        ch->move = UMAX( ch->move, ch->max_move );
        update_pos( ch );
        act( "$n circles you in a ring of light, and every wound closes.", fairy, NULL, ch, TO_VICT );
        act( "$n circles $N in a ring of light.", fairy, NULL, ch, TO_NOTVICT );
        healed = true;
    }
    return healed;
}


/*
 * HYRULESTATUS <player>: staff, read-only, and full of spoilers -- which
 * is why no player has it. Hearts and where they came from, the caves
 * paid out, the bomb bag, and dungeon by dungeon what each gate asks for
 * and whether this character carries it now (hyrule_carries, the gates'
 * own test; staff pass the real gates by level, which this ignores).
 */
void do_hyrulestatus( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    const HYRULE_DUNGEON_GATE *gate;
    OBJ_INDEX_DATA *need;
    int i, caves = 0, containers = 0, bags = 0, level;
    bool next_named = false;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "HYRULESTATUS <player>: Hyrule progress and what each gate asks, changing nothing.\n\r", ch );
        return;
    }
    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC(victim)
    ||   victim->pcdata == NULL )
    {
        send_to_char( "No player by that name is in the game.\n\r", ch );
        return;
    }
    if ( victim != ch && rank_protects( ch, victim ) )
    {
        send_to_char( "They outrank you.\n\r", ch );
        return;
    }
    for ( i = 0; i < (int) ( sizeof(hyrule_money_caves) / sizeof(hyrule_money_caves[0]) ); i++ )
        if ( secret_has( victim, i ) )
            caves++;
    for ( i = SECRET_HEART_FIRST; i < SECRET_HEART_FIRST + 5; i++ )
        if ( secret_has( victim, i ) )
            containers++;
    for ( i = SECRET_BOMB_BAG_FIRST; i < SECRET_BOMB_BAG_FIRST + 2; i++ )
        if ( secret_has( victim, i ) )
            bags++;
    snprintf( buf, sizeof(buf),
        "Hyrule progress of %s:\n\r"
        "  Hearts %d (%d Heart Container%s of 5); money caves paid %d of %d; bigger bomb bags %d of 2.\n\r"
        "  Bombs: %d owned (stash included), %d carried and usable, the bag holds %d.\n\r",
        victim->name, hyrule_hearts( victim ), containers, containers == 1 ? "" : "s",
        caves, (int) ( sizeof(hyrule_money_caves) / sizeof(hyrule_money_caves[0]) ), bags,
        hyrule_bombs_carried( victim ), hyrule_bombs_usable( victim ),
        hyrule_bomb_capacity( victim ) );
    send_to_char( buf, ch );

    for ( level = 1; level <= 9; level++ )
    {
        bool beaten = level <= 8 && achievement_has_key( victim, hyrule_guardian_keys[level - 1] );
        bool enter, face;

        if ( ( gate = hyrule_dungeon_gate( level ) ) == NULL )
            continue;
        enter = hyrule_carries( victim, gate->entry_need );
        face = hyrule_carries( victim, gate->boss_need )
            || ( gate->boss_also > 0 && hyrule_carries( victim, gate->boss_also ) );
        snprintf( buf, sizeof(buf), "  Level %d: entrance %s, guardian %s%s.\n\r", level,
                  enter ? "open" : "shut", face ? "open" : "shut",
                  level <= 8 ? ( beaten ? ", guardian defeated" : "" ) : "" );
        send_to_char( buf, ch );
        if ( next_named || ( enter && face ) )
            continue;
        need = get_obj_index( !enter ? gate->entry_need : gate->boss_need );
        snprintf( buf, sizeof(buf), "    next requirement: carry %s [%d] for the %s.\n\r",
                  need != NULL ? need->short_descr : "an object that no longer exists",
                  !enter ? gate->entry_need : gate->boss_need,
                  !enter ? "entrance" : "guardian's chamber" );
        send_to_char( buf, ch );
        next_named = true;
    }
}

/* --------------------------------------------------------------------
 * What serves only inside one dungeon crumbles once you are out of it
 * (owner, 2026-11-12: "once you leave a dungeon in hyrule, the items that
 * are used only in that dungeon, like small keys and compass and map once
 * used should crumble"). Those things are:
 *
 *   - a dungeon's map and compass (value[4] names the dungeon). What the
 *     map taught stays: the achievements' AchMaps bit, which Map.Known and
 *     hyrule_map_on_arrival read, is never touched;
 *   - the dungeons' own small keys (HYRULE_SMALL_KEY), which only resets
 *     inside a dungeon lay: one carried out of its dungeon, or into one
 *     from outside, belongs to no door ahead. The two keys Hyrule's shops
 *     sell are bought for any dungeon and are kept;
 *   - a guardian's key whose holder already has what its chest gives (the
 *     piece, and for Ganon's the Master Sword too). One still unspent is
 *     kept, so a hurt player may step out to heal and come back for the
 *     chest; keys go at a quit anyway.
 *
 * Progression tools, pieces, the Master Sword, hearts, gear, bombs,
 * potions and coin are never touched. Only what a character carries or
 * wears, at any depth; the stash and the floor are left alone.
 *
 * It is checked once a pulse, for every playing character, against where
 * they were at the last check (pcdata->hyrule_crumble_zone, memory only):
 * not inside char_to_room, so a move that comes straight back -- SCAN and
 * AT within a pass, the idle void and the Oracle's audience, whose room is
 * taken to be the one left -- crumbles nothing, and no caller of char_to_room has an object it holds taken from
 * under it. A login starts unknown, so quitting inside a dungeon and
 * coming back to it keeps its things. Immortals by level are left alone.
 * ------------------------------------------------------------------ */

#define CRUMBLE_MAX     64      /* objects taken in one pass of the walk */

/* 0 outside Hyrule, 1 the overworld, 2-10 dungeons 1-9 -- the same
   numbering as log/hyrule.tsv's zones. The idle void and an audience in
   the Oracle's sanctum are trips there and back: each counts as the room
   the character was taken from, and goes back to. */
static int crumble_zone( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *room = ch->in_room;
    const HYRULE_DUNGEON_GATE *gate;
    int level;

    if ( room != NULL && room->vnum == ROOM_VNUM_LIMBO && ch->was_in_room != NULL )
        room = ch->was_in_room;
    else if ( room != NULL && room->vnum == ROOM_VNUM_ORACLE )
    {
        int origin = oracle_saved_room( ch );

        if ( origin > 0 )
            room = get_room_index( origin );
    }
    if ( room == NULL || !IS_HYRULE_ROOM_VNUM( room->vnum ) )
        return 0;
    for ( level = 1; level <= 9; level++ )
        if ( ( gate = hyrule_dungeon_gate( level ) ) != NULL
        &&   room->vnum >= gate->first_room && room->vnum <= gate->last_room )
            return level + 1;
    return 1;
}

/* The level of a guardian's key, 1-9, or 0. */
static int guardian_key_level( int vnum )
{
    int level;

    for ( level = 1; level <= 9; level++ )
        if ( hyrule_guardian_key( level ) == vnum )
            return level;
    return 0;
}

/* Whether `ch` already has what dungeon `level`'s chest gives. */
static bool holds_chest_prize( CHAR_DATA *ch, int level )
{
    if ( !hyrule_carries( ch, HYRULE_PIECE_FIRST_VNUM + level - 1 ) )
        return false;
    return level < 9 || hyrule_carries( ch, OBJ_VNUM_HYRULE_MASTER_SWORD );
}

/* Kinds, for the counts the Hyrule log keeps. */
#define CRUMBLE_NONE    0
#define CRUMBLE_MAP     1
#define CRUMBLE_COMPASS 2
#define CRUMBLE_KEY     3
#define CRUMBLE_BOSSKEY 4

/* What kind of dungeon-only thing `obj` is, and so whether it goes when
   its holder is in dungeon `to` (0 for none) having last been in dungeon
   `from` (0 for none). */
static int crumble_kind( CHAR_DATA *ch, const OBJ_DATA *obj, int from, int to )
{
    int vnum;
    int level;

    if ( obj == NULL || obj->pIndexData == NULL )
        return CRUMBLE_NONE;
    vnum = obj->pIndexData->vnum;
    if ( hyrule_is_dungeon_tool( obj ) )
    {
        if ( obj->value[4] == to )
            return CRUMBLE_NONE;
        return obj->value[0] == HYRULE_DUNGEON_MAP ? CRUMBLE_MAP : CRUMBLE_COMPASS;
    }
    /* A small key belongs to the dungeon it is carried in; crossing in or
       out of one leaves it nothing to open. */
    if ( vnum == HYRULE_SMALL_KEY )
        return from != 0 && from == to ? CRUMBLE_NONE : CRUMBLE_KEY;
    if ( ( level = guardian_key_level( vnum ) ) != 0 )
        return level != to && holds_chest_prize( ch, level ) ? CRUMBLE_BOSSKEY : CRUMBLE_NONE;
    return CRUMBLE_NONE;
}

/* Every dungeon-only thing in `list` and the containers in it, into
   gone[]; the walk does not go inside one it takes. */
static void crumble_collect( CHAR_DATA *ch, OBJ_DATA *list, int from, int to,
                             OBJ_DATA **gone, int *kinds, int *count )
{
    OBJ_DATA *obj;
    int kind;

    for ( obj = list; obj != NULL && *count < CRUMBLE_MAX; obj = obj->next_content )
    {
        if ( ( kind = crumble_kind( ch, obj, from, to ) ) != CRUMBLE_NONE )
        {
            kinds[*count] = kind;
            gone[(*count)++] = obj;
        }
        else if ( obj->contains != NULL )
            crumble_collect( ch, obj->contains, from, to, gone, kinds, count );
    }
}

/*
 * Takes them. `from` and `to` are dungeons (1-9) or 0; `leaving` says the
 * character has just stepped out of `from`, for the words. Returns how
 * many objects crumbled.
 */
static int crumble_sweep( CHAR_DATA *ch, int from, int to, bool leaving )
{
    OBJ_DATA *gone[CRUMBLE_MAX];
    int kinds[CRUMBLE_MAX];
    int tally[5] = { 0, 0, 0, 0, 0 };
    unsigned of_mask = 0;
    char buf[MAX_STRING_LENGTH];
    char why[64];
    char line[MAX_STRING_LENGTH];
    int count, total = 0, round, i, j;
    bool told = false;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    if ( leaving && from >= 1 && from <= 9 )
        snprintf( why, sizeof(why), "crumbled leaving Level %d", from );
    else
        snprintf( why, sizeof(why), "crumbled outside its dungeon" );

    /* A pass takes at most CRUMBLE_MAX; nobody carries more, but a pack
       that did is emptied in a few. Nothing is taken from a list while
       it is walked. */
    for ( round = 0; round < 8; round++ )
    {
        count = 0;
        crumble_collect( ch, ch->carrying, from, to, gone, kinds, &count );
        if ( count == 0 )
            break;
        if ( !told )
        {
            if ( leaving && from >= 1 && from <= 9 )
                snprintf( buf, sizeof(buf),
                          "As you leave Level %d (%s), what served only inside it crumbles to dust:\n\r",
                          from, hyrule_dungeon_titles[from] );
            else
                snprintf( buf, sizeof(buf),
                          "What you carry for a Hyrule dungeon you are not in crumbles to dust:\n\r" );
            send_to_char( buf, ch );
            told = true;
        }
        /* One line a kind of thing, with how many. */
        for ( i = 0; i < count; i++ )
        {
            int same = 0;
            bool listed = false;

            for ( j = 0; j < i; j++ )
                if ( gone[j]->pIndexData == gone[i]->pIndexData )
                    listed = true;
            if ( listed )
                continue;
            for ( j = i; j < count; j++ )
                if ( gone[j]->pIndexData == gone[i]->pIndexData )
                    same++;
            if ( same > 1 )
                snprintf( line, sizeof(line), "  %s (%d)\n\r", gone[i]->short_descr, same );
            else
                snprintf( line, sizeof(line), "  %s\n\r", gone[i]->short_descr );
            send_to_char( line, ch );
        }
        playlog_obj_gone_as( why );
        for ( i = 0; i < count; i++ )
        {
            int of_level = kinds[i] == CRUMBLE_BOSSKEY
                ? guardian_key_level( gone[i]->pIndexData->vnum )
                : kinds[i] == CRUMBLE_MAP || kinds[i] == CRUMBLE_COMPASS ? gone[i]->value[4] : 0;

            if ( of_level >= 1 && of_level <= 9 )
                of_mask |= 1u << of_level;
            tally[kinds[i]]++;
            extract_obj( gone[i] );
        }
        playlog_obj_gone_as( NULL );
        total += count;
    }
    if ( total == 0 )
        return 0;
    if ( tally[CRUMBLE_MAP] > 0 )
        send_to_char( "What the map showed you stays with you: the dungeon is still on your map.\n\r", ch );
    if ( tally[CRUMBLE_MAP] + tally[CRUMBLE_COMPASS] + tally[CRUMBLE_KEY] > 0 )
        send_to_char( "A dungeon's map, compass and small keys are found again on your next visit.\n\r", ch );
    if ( tally[CRUMBLE_BOSSKEY] > 0 )
        send_to_char( "A guardian's key whose chest has given you its prize has nothing left to open.\n\r", ch );
    hylog_crumbled( ch, from, tally[CRUMBLE_MAP], tally[CRUMBLE_COMPASS],
                    tally[CRUMBLE_KEY], tally[CRUMBLE_BOSSKEY], leaving, of_mask );
    return total;
}

/* Once a pulse (update_handler): each playing character who has moved
   between outside, the overworld and the dungeons since the last check. */
void hyrule_crumble_update( void )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *ch = d->original != NULL ? d->original : d->character;
        int zone, was, from, to;

        if ( d->connected != CON_PLAYING || ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
            continue;
        zone = crumble_zone( ch );
        was = ch->pcdata->hyrule_crumble_zone - 1;      /* -1: not known yet */
        ch->pcdata->hyrule_crumble_zone = zone + 1;
        if ( was < 0 || was == zone || IS_IMMORTAL( ch ) )
            continue;
        from = was >= 2 ? was - 1 : 0;
        to = zone >= 2 ? zone - 1 : 0;
        if ( crumble_sweep( ch, from, to, from != 0 ) > 0 )
            save_char_obj( ch );
    }
}

/* The login fix (fixes.c): what a character brought into this login that
   serves only in a dungeon they are not in -- from before things
   crumbled. Inside a dungeon its own things stay. Returns how many went. */
int hyrule_crumble_leftovers( CHAR_DATA *ch )
{
    int zone, here;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    zone = crumble_zone( ch );
    here = zone >= 2 ? zone - 1 : 0;
    ch->pcdata->hyrule_crumble_zone = zone + 1;
    return crumble_sweep( ch, here, here, false );
}
