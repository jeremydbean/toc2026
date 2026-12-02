/*
 * jeweler.c -- Mirabel Ashgrove, jewel-wright, in the Dungeon Warden's
 * hall: SOCKET and UNSOCKET (wiki/dungeon-design.md, section 5; AGENTS.md,
 * "Dungeons: wave B loot and gems").
 *
 *   SOCKET                      what she does, and HELP JEWELER
 *   SOCKET <item>               a piece's sockets and their stones
 *   SOCKET <gem> <item> [n]     sets a stone, free; into a filled socket n
 *                               it swaps, the old stone back for the
 *                               unsocket fee
 *   UNSOCKET <item> [n]         takes a stone out whole, for five kills'
 *                               worth at the piece's level (tuning.dat's
 *                               jeweler row)
 *
 * The sockets themselves, the ceiling a stone may not carry a piece past
 * and the gems are dungeon_loot.c's. COMBINE, ADD SOCKET and the gem shop
 * are phase 2.
 */
#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_loot.h"

/* Mirabel, if she stands here and is awake to business. */
static CHAR_DATA *jeweler_here( CHAR_DATA *ch )
{
    CHAR_DATA *mob;

    if ( ch->in_room == NULL )
        return NULL;
    for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
        if ( IS_NPC(mob) && mob->pIndexData != NULL
        &&   mob->pIndexData->vnum == MOB_VNUM_DUNGEON_JEWELER
        &&   IS_AWAKE(mob) )
            return mob;
    return NULL;
}

static void jeweler_say( CHAR_DATA *jeweler, CHAR_DATA *ch, const char *text, OBJ_DATA *obj )
{
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "$n tells you '%.3900s'", text );
    act( buf, jeweler, obj, ch, TO_VICT );
}

/* A piece the character carries, not wears, by name. */
static OBJ_DATA *jeweler_piece( CHAR_DATA *ch, CHAR_DATA *jeweler, char *name )
{
    OBJ_DATA *obj = get_obj_carry( ch, name );

    if ( obj == NULL )
    {
        jeweler_say( jeweler, ch, "You carry nothing by that name.", NULL );
        return NULL;
    }
    if ( obj->wear_loc != WEAR_NONE )
    {
        jeweler_say( jeweler, ch, "Take $p off first; I do not work on a moving hand.", obj );
        return NULL;
    }
    if ( !dungeon_loot_item( obj ) )
    {
        jeweler_say( jeweler, ch, "$p has no sockets; only what the dungeons give does.", obj );
        return NULL;
    }
    return obj;
}

static void jeweler_list( CHAR_DATA *ch, OBJ_DATA *obj )
{
    char buf[MAX_STRING_LENGTH], line[160], gem[64];
    int ids[DLOOT_MAX_SOCKETS + 4], n, i;

    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    if ( n == 0 )
    {
        act( "$p has no sockets.", ch, obj, NULL, TO_CHAR );
        return;
    }
    snprintf( buf, sizeof(buf), "%s has %d socket%s:\n\r", obj->short_descr, n,
              n == 1 ? "" : "s" );
    buf[0] = UPPER( buf[0] );
    for ( i = 0; i < n; i++ )
    {
        snprintf( line, sizeof(line), "  %d) %s\n\r", i + 1,
                  ids[i] > 0 ? dgem_name( ids[i], gem, sizeof(gem) ) : "empty" );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    send_to_char( buf, ch );
}

/* Which socket: the number given (1 up), or the first empty (want_empty)
   or the first filled one; -1 when there is none. */
static int jeweler_index( const int *ids, int n, const char *arg, bool want_empty )
{
    int i;

    if ( arg[0] != '\0' )
    {
        if ( !is_number( arg ) )
            return -1;
        i = atoi( arg ) - 1;
        return i >= 0 && i < n ? i : -1;
    }
    for ( i = 0; i < n; i++ )
        if ( ( ids[i] == 0 ) == want_empty )
            return i;
    return -1;
}

static void jeweler_log( CHAR_DATA *ch, const char *what, const OBJ_DATA *obj, int gem,
                         long fee )
{
    char fields[256];

    if ( IS_NPC(ch) || ch->pcdata == NULL || is_staff( ch ) )
        return;
    snprintf( fields, sizeof(fields), "action=%s gem=%d item_level=%d quality=%d fee=%ld",
              what, gem, obj->level, dloot_quality( obj ), fee );
    dungeon_log_event( 0, "jeweler", fields );
}

void do_socket( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], arg3[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH], name[64], price[64];
    CHAR_DATA *jeweler;
    OBJ_DATA *gem, *obj;
    int ids[DLOOT_MAX_SOCKETS + 4], n, index, id, old;
    long fee = 0;
    double pct;

    if ( IS_NPC(ch) )
        return;
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    one_argument( argument, arg3 );
    if ( ( jeweler = jeweler_here( ch ) ) == NULL )
    {
        send_to_char( "Only a jeweler sets stones: Mirabel Ashgrove, in the Dungeon Warden's "
                      "hall.\n\r", ch );
        return;
    }
    if ( arg1[0] == '\0' )
    {
        send_to_char( "SOCKET <item> shows its sockets; SOCKET <gem> <item> [n] sets a stone, "
                      "free.\n\rUNSOCKET <item> [n] takes one out whole, for a fee.  "
                      "HELP JEWELER.\n\r", ch );
        return;
    }
    if ( arg2[0] == '\0' )
    {
        if ( ( obj = jeweler_piece( ch, jeweler, arg1 ) ) != NULL )
            jeweler_list( ch, obj );
        return;
    }
    if ( ( gem = get_obj_carry( ch, arg1 ) ) == NULL || ( id = dgem_id( gem ) ) == 0 )
    {
        jeweler_say( jeweler, ch, "Show me the stone first: you carry no gem by that name.",
                     NULL );
        return;
    }
    if ( ( obj = jeweler_piece( ch, jeweler, arg2 ) ) == NULL )
        return;
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    if ( n == 0 )
    {
        jeweler_say( jeweler, ch, "$p has no sockets to fill.", obj );
        return;
    }
    if ( dgem_min_level( id ) > obj->level )
    {
        snprintf( buf, sizeof(buf), "%s is too fine a stone for $p: it wants a piece of level "
                  "%d or more.", dgem_name( id, name, sizeof(name) ), dgem_min_level( id ) );
        buf[0] = UPPER( buf[0] );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    if ( ( index = jeweler_index( ids, n, arg3, true ) ) < 0 )
    {
        jeweler_say( jeweler, ch, arg3[0] != '\0' ? "$p has no socket by that number."
                     : "Every socket in $p is filled: name one to swap, SOCKET <gem> <item> <n>.",
                     obj );
        return;
    }
    old = ids[index];
    if ( old > 0 )
    {
        fee = dloot_unsocket_fee( obj );
        if ( !has_enough_copper( ch, fee ) )
        {
            format_price( fee, price, sizeof(price) );
            snprintf( buf, sizeof(buf), "Taking the old stone out costs %s, which you do not "
                      "have.", price );
            jeweler_say( jeweler, ch, buf, obj );
            return;
        }
    }
    if ( !dloot_socket_fits( obj, index, id, ch, &pct ) )
    {
        snprintf( buf, sizeof(buf), "This stone would overwhelm $p (%.0f%% of the best of its "
                  "kind; a %s piece holds %.0f%%).", pct,
                  dloot_quality_name( dloot_quality( obj ) ),
                  dloot_top_share( UMAX( 0, dloot_quality( obj ) ) ) );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    if ( old > 0 )
    {
        OBJ_DATA *back;

        if ( fee > 0 && !spend_copper( ch, fee ) )
            return;
        if ( ( back = dgem_create( old ) ) != NULL )
        {
            obj_to_char( back, ch );
            act( "Mirabel prises $p out and hands it back to you.", ch, back, NULL, TO_CHAR );
        }
        jeweler_log( ch, "swap", obj, old, fee );
    }
    dloot_socket_set( obj, index, id );
    act( "Mirabel sets $p with a few quick turns of her pliers.", ch, gem, NULL, TO_CHAR );
    act( "$n has Mirabel set a stone in $p.", ch, obj, NULL, TO_ROOM );
    jeweler_log( ch, "socket", obj, id, 0 );
    extract_obj( gem );
    jeweler_list( ch, obj );
}

void do_unsocket( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], price[64];
    CHAR_DATA *jeweler;
    OBJ_DATA *obj, *gem;
    int ids[DLOOT_MAX_SOCKETS + 4], n, index, id;
    long fee;

    if ( IS_NPC(ch) )
        return;
    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );
    if ( ( jeweler = jeweler_here( ch ) ) == NULL )
    {
        send_to_char( "Only a jeweler takes stones out whole: Mirabel Ashgrove, in the "
                      "Dungeon Warden's hall.\n\r", ch );
        return;
    }
    if ( arg1[0] == '\0' )
    {
        send_to_char( "UNSOCKET <item> [n]: a stone out whole, for a fee.  HELP JEWELER.\n\r",
                      ch );
        return;
    }
    if ( ( obj = jeweler_piece( ch, jeweler, arg1 ) ) == NULL )
        return;
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    if ( ( index = jeweler_index( ids, n, arg2, false ) ) < 0 || ids[index] == 0 )
    {
        jeweler_say( jeweler, ch, arg2[0] != '\0' ? "There is no stone in that socket of $p."
                     : "There is no stone in $p to take out.", obj );
        return;
    }
    id = ids[index];
    fee = dloot_unsocket_fee( obj );
    format_price( fee, price, sizeof(price) );
    if ( !has_enough_copper( ch, fee ) )
    {
        snprintf( buf, sizeof(buf), "Taking a stone out whole costs %s, which you do not have.",
                  price );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    if ( ( gem = dgem_create( id ) ) == NULL || !spend_copper( ch, fee ) )
    {
        if ( gem != NULL )
            extract_obj( gem );
        send_to_char( "Mirabel frowns at the stone and hands the piece back untouched.\n\r", ch );
        return;
    }
    dloot_socket_set( obj, index, 0 );
    obj_to_char( gem, ch );
    snprintf( buf, sizeof(buf), "You pay Mirabel %s; she prises $p out of $P whole.", price );
    act( buf, ch, gem, obj, TO_CHAR );
    act( "$n has Mirabel take a stone out of $P.", ch, gem, obj, TO_ROOM );
    jeweler_log( ch, "unsocket", obj, id, fee );
}
