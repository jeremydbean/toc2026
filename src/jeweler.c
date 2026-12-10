/*
 * jeweler.c -- Mirabel Ashgrove, jewel-wright, in the Dungeon Warden's
 * hall (wiki/dungeon-design.md, section 5; AGENTS.md, "Dungeons: wave B
 * loot and gems" and "Dungeons phase 2b").
 *
 *   SOCKET                      what she does, and HELP JEWELER
 *   SOCKET <item>               a piece's sockets and their stones
 *   SOCKET <gem> <item> [n]     sets a stone, free; into a filled socket n
 *                               it swaps, the old stone back for the
 *                               unsocket fee
 *   UNSOCKET <item> [n]         takes a stone out whole, for five kills'
 *                               worth at the piece's level (tuning.dat's
 *                               jeweler row)
 *   COMBINE <gem> [count]       three of a grade into one of the next, for
 *   COMBINE ALL <type>          a fee a grade (jeweler combine); ALL climbs
 *                               as far as the stones and coin allow. The
 *                               hook is in act_info.c's do_combine.
 *   GEMS                        the stones carried, anywhere, and what three
 *                               of each would make
 *   SALVAGE <item> [CONFIRM]    a piece into coin (junk to magic) or gems and
 *   SALVAGE ALL <quality>       coin (rare and up), its stones back first;
 *                               epic and legendary one at a time, CONFIRMed
 *   ADD SOCKET <item>           one more socket, up to the quality's most
 *   LIST, BUY                   chipped and flawed stones (act_obj.c hooks)
 *
 * The sockets themselves, the ceiling a stone may not carry a piece past,
 * the gems and every price are dungeon_loot.c's.
 */
#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#endif
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_loot.h"
#include "dungeon_renown.h"   /* renown: salvage bounties, socket tokens */
#include "numparse.h"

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

    /* get_obj_carry passes over what is worn: name it, rather than say
       there is nothing. */
    if ( obj == NULL && ( obj = get_obj_wear( ch, name ) ) == NULL )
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
        if ( n < 1 || !parse_int( arg, 1, n, &i ) )
            return -1;
        return i - 1;
    }
    for ( i = 0; i < n; i++ )
        if ( ( ids[i] == 0 ) == want_empty )
            return i;
    return -1;
}

/* A jeweler row in the public log/dungeons.tsv (design, section 9: "jeweler
   events (socket, unsocket, combine, add-socket, buy)"), by serial, never
   by name; staff left out. dungeon_log_event is a run's own file, and
   these happen in the hall, outside any run. */
static void jeweler_row( CHAR_DATA *ch, const char *fields )
{
    char row[512];

    if ( IS_NPC(ch) || ch->pcdata == NULL || is_staff( ch ) )
        return;
    snprintf( row, sizeof(row), "serial=%d %.440s", ch->pcdata->serial, fields );
    dungeon_summary_row( "jeweler", 0, row );
}

static void jeweler_log( CHAR_DATA *ch, const char *what, const OBJ_DATA *obj, int gem,
                         long fee )
{
    char fields[256];

    snprintf( fields, sizeof(fields), "action=%s gem=%d item_level=%d quality=%d fee=%ld",
              what, gem, obj != NULL ? obj->level : 0, obj != NULL ? dloot_quality( obj ) : -1,
              fee );
    jeweler_row( ch, fields );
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
                      "free.\n\rUNSOCKET <item> [n] takes one out whole, for a fee.  COMBINE, "
                      "SALVAGE, ADD SOCKET,\n\rLIST and BUY too.  HELP JEWELER.\n\r", ch );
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
            dloot_gem_gained( ch, old );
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
    dloot_gem_gained( ch, id );
    snprintf( buf, sizeof(buf), "You pay Mirabel %s; she prises $p out of $P whole.", price );
    act( buf, ch, gem, obj, TO_CHAR );
    act( "$n has Mirabel take a stone out of $P.", ch, gem, obj, TO_ROOM );
    jeweler_log( ch, "unsocket", obj, id, fee );
}

/* ===================================================== phase 2b's trade */

#define JW_GRADES  DGEM_GRADES
#define JW_TYPES   DGEM_TYPES

/* "a chipped ruby", "4 chipped rubies". */
static const char *jeweler_count_words( int type, int grade, int n, char *buf, size_t size )
{
    char plural[32];

    if ( n == 1 )
        return dgem_name( DGEM_ID( type, grade ), buf, size );
    snprintf( buf, size, "%d %s %s", n, dgem_grade_word( grade ),
              dgem_plural( type, plural, sizeof(plural) ) );
    return buf;
}

/* "three chipped rubies" for a COMBINE line. */
static const char *jeweler_number( int n, char *buf, size_t size )
{
    static const char *const word[] =
        { "no", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
          "ten", "eleven", "twelve" };

    if ( n >= 0 && n <= 12 )
        toc_strlcpy( buf, word[n], size );
    else
        snprintf( buf, size, "%d", n );
    return buf;
}

/* The stones carried (not worn, seen), by type and grade. */
static int jeweler_tally( CHAR_DATA *ch, int count[JW_TYPES + 1][JW_GRADES] )
{
    OBJ_DATA *obj;
    int total = 0, t, g, id;

    for ( t = 0; t <= JW_TYPES; t++ )
        for ( g = 0; g < JW_GRADES; g++ )
            count[t][g] = 0;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( obj->wear_loc == WEAR_NONE && can_see_obj( ch, obj ) && ( id = dgem_id( obj ) ) > 0
        &&   DGEM_TYPE( id ) >= 1 && DGEM_TYPE( id ) <= JW_TYPES )
        {
            count[DGEM_TYPE( id )][DGEM_GRADE( id )]++;
            total++;
        }
    return total;
}

/* Takes n carried stones of one id out of the game; how many it found. */
static int jeweler_take( CHAR_DATA *ch, int id, int n )
{
    OBJ_DATA *obj, *next;
    int taken = 0;

    for ( obj = ch->carrying; obj != NULL && taken < n; obj = next )
    {
        next = obj->next_content;
        if ( obj->wear_loc == WEAR_NONE && can_see_obj( ch, obj ) && dgem_id( obj ) == id )
        {
            extract_obj( obj );
            taken++;
        }
    }
    return taken;
}

/* Hands n new stones of one id to the character; how many were made. */
static int jeweler_give( CHAR_DATA *ch, int id, int n )
{
    OBJ_DATA *gem;
    int made = 0;

    for ( ; made < n; made++ )
    {
        if ( ( gem = dgem_create( id ) ) == NULL )
            break;
        obj_to_char( gem, ch );
    }
    if ( made > 0 )
        dloot_gem_gained( ch, id );
    return made;
}

static void jeweler_combine_log( CHAR_DATA *ch, int id, int count, long fee )
{
    char fields[160];

    snprintf( fields, sizeof(fields), "action=combine gem=%d count=%d fee=%ld", id, count, fee );
    jeweler_row( ch, fields );
}

/* COMBINE <gem> [count]: count stones of the next grade, three each. */
static void jeweler_combine_some( CHAR_DATA *ch, CHAR_DATA *jeweler, int id, int count )
{
    int counts[JW_TYPES + 1][JW_GRADES], type = DGEM_TYPE( id ), grade = DGEM_GRADE( id ), have;
    char buf[MAX_STRING_LENGTH], price[64], from[64], into[64], n3[16];
    long fee, total;

    if ( grade >= JW_GRADES - 1 || ( fee = dloot_combine_fee( grade ) ) < 0 )
    {
        jeweler_say( jeweler, ch, "Nothing is finer than a Devotan stone; there is nothing to "
                     "make of three.", NULL );
        return;
    }
    jeweler_tally( ch, counts );
    have = counts[type][grade];
    if ( have < 3 * count )
    {
        snprintf( buf, sizeof(buf), "Three %s %s make %s; for %d of them I want %d, and you "
                  "carry %d.", dgem_grade_word( grade ), dgem_plural( type, from, sizeof(from) ),
                  dgem_name( DGEM_ID( type, grade + 1 ), into, sizeof(into) ), count, 3 * count,
                  have );
        jeweler_say( jeweler, ch, buf, NULL );
        return;
    }
    total = fee > LONG_MAX / 1000 ? LONG_MAX / 1000 : fee * count;
    format_price( total, price, sizeof(price) );
    if ( !has_enough_copper( ch, total ) )
    {
        snprintf( buf, sizeof(buf), "Joining them costs %s, which you do not have.", price );
        jeweler_say( jeweler, ch, buf, NULL );
        return;
    }
    if ( total > 0 && !spend_copper( ch, total ) )
        return;
    jeweler_take( ch, id, 3 * count );
    jeweler_give( ch, DGEM_ID( type, grade + 1 ), count );
    if ( count > 1 )
        snprintf( buf, sizeof(buf), "You pay Mirabel %s; she fuses %s into %s.\n\r", price,
                  jeweler_count_words( type, grade, 3 * count, from, sizeof(from) ),
                  jeweler_count_words( type, grade + 1, count, into, sizeof(into) ) );
    else
        snprintf( buf, sizeof(buf), "You pay Mirabel %s; she fuses %s %s %s into %s.\n\r", price,
                  jeweler_number( 3, n3, sizeof(n3) ), dgem_grade_word( grade ),
                  dgem_plural( type, from, sizeof(from) ),
                  dgem_name( DGEM_ID( type, grade + 1 ), into, sizeof(into) ) );
    send_to_char( buf, ch );
    act( "$n has Mirabel fuse some stones.", ch, NULL, NULL, TO_ROOM );
    achievement_count( ch, ACH_CTR_GEMS_COMBINED, count );
    jeweler_combine_log( ch, DGEM_ID( type, grade + 1 ), count, total );
}

/* COMBINE ALL <type>: every three of the lowest grade first, climbing, as
   far as the stones and the coin carried allow. */
static void jeweler_combine_all( CHAR_DATA *ch, CHAR_DATA *jeweler, const char *word )
{
    int counts[JW_TYPES + 1][JW_GRADES], start[JW_GRADES], made[JW_GRADES], g, type, steps = 0;
    char buf[MAX_STRING_LENGTH], line[256], price[64], from[64], into[64];
    long purse, total = 0, fees[JW_GRADES], short_fee = -1;
    int short_grade = -1;

    if ( ( type = dgem_type_named( word ) ) == 0 )
    {
        send_to_char( "COMBINE ALL <ruby|emerald|amethyst|topaz|sapphire|gloomstone|diamond>.\n\r",
                      ch );
        return;
    }
    jeweler_tally( ch, counts );
    purse = coins_to_copper( ch );
    for ( g = 0; g < JW_GRADES; g++ )
    {
        start[g] = counts[type][g];
        made[g] = 0;
        fees[g] = 0;
    }
    for ( g = 0; g < JW_GRADES - 1 && short_grade < 0; g++ )
    {
        long fee = dloot_combine_fee( g );

        if ( fee < 0 )
            break;
        while ( counts[type][g] >= 3 )
        {
            if ( fee > purse )
            {
                short_grade = g;
                short_fee = fee;
                break;
            }
            purse -= fee;
            total += fee;
            fees[g + 1] += fee;
            counts[type][g] -= 3;
            counts[type][g + 1]++;
            made[g + 1]++;
            steps++;
        }
    }
    if ( steps == 0 )
    {
        if ( short_grade >= 0 )
        {
            format_price( short_fee, price, sizeof(price) );
            snprintf( buf, sizeof(buf), "Joining three %s %s costs %s, which you do not have.",
                      dgem_grade_word( short_grade ), dgem_plural( type, from, sizeof(from) ),
                      price );
        }
        else
            snprintf( buf, sizeof(buf), "You carry no three %s of a grade below Devotan to join.",
                      dgem_plural( type, from, sizeof(from) ) );
        jeweler_say( jeweler, ch, buf, NULL );
        return;
    }
    if ( total > 0 && !spend_copper( ch, total ) )
        return;
    /* Only the difference changes hands: a stone made and joined again in
       the same pass never needs to exist. */
    for ( g = 0; g < JW_GRADES; g++ )
    {
        if ( counts[type][g] < start[g] )
            jeweler_take( ch, DGEM_ID( type, g ), start[g] - counts[type][g] );
        else if ( counts[type][g] > start[g] )
            jeweler_give( ch, DGEM_ID( type, g ), counts[type][g] - start[g] );
        if ( made[g] > 0 )
            dloot_gem_gained( ch, DGEM_ID( type, g ) );
    }
    format_price( total, price, sizeof(price) );
    snprintf( buf, sizeof(buf), "You pay Mirabel %s, and she works down the tray:\n\r", price );
    for ( g = 1; g < JW_GRADES; g++ )
        if ( made[g] > 0 )
        {
            snprintf( line, sizeof(line), "  %s into %s\n\r",
                      jeweler_count_words( type, g - 1, 3 * made[g], from, sizeof(from) ),
                      jeweler_count_words( type, g, made[g], into, sizeof(into) ) );
            toc_strlcat( buf, line, sizeof(buf) );
            jeweler_combine_log( ch, DGEM_ID( type, g ), made[g], fees[g] );
        }
    if ( short_grade >= 0 )
    {
        format_price( short_fee, price, sizeof(price) );
        snprintf( line, sizeof(line), "She stops there: joining three %s %s costs %s, more than "
                  "you have left.\n\r", dgem_grade_word( short_grade ),
                  dgem_plural( type, from, sizeof(from) ), price );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    send_to_char( buf, ch );
    act( "$n has Mirabel fuse a tray of stones.", ch, NULL, NULL, TO_ROOM );
    achievement_count( ch, ACH_CTR_GEMS_COMBINED, steps );
}

/* do_combine's hook (act_info.c): COMBINE ALL <type>, or COMBINE <gem>
   [count] for a gem carried. False for anything else (the inventory
   switch, COMBINE TRIFORCE). */
bool jeweler_combine( CHAR_DATA *ch, char *argument )
{
    char words[MAX_INPUT_LENGTH], first[MAX_INPUT_LENGTH], rest[MAX_INPUT_LENGTH];
    char *last;
    CHAR_DATA *jeweler;
    OBJ_DATA *gem;
    int count = 1, id;

    if ( ch == NULL || IS_NPC(ch) || argument == NULL )
        return false;
    toc_strlcpy( words, argument, sizeof(words) );
    one_argument( argument, first );
    if ( first[0] == '\0' )
        return false;
    if ( str_cmp( first, "all" ) )
    {
        /* COMBINE <gem> [count]: the count is a trailing number. */
        size_t n = strlen( words );

        while ( n > 0 && words[n - 1] == ' ' )
            words[--n] = '\0';
        if ( ( last = strrchr( words, ' ' ) ) != NULL && is_number( last + 1 ) )
        {
            if ( strlen( last + 1 ) > 3 || !parse_int( last + 1, 1, 333, &count ) )
            {
                send_to_char( "Combine how many? (1 to 333.)\n\r", ch );
                return true;
            }
            *last = '\0';
        }
        gem = get_obj_carry( ch, words );
        id = gem != NULL ? dgem_id( gem ) : 0;
        if ( id == 0 && dgem_type_named( first ) == 0 && dgem_grade_named( first ) < 0
        &&   str_cmp( first, "gem" ) && str_cmp( first, "gems" ) )
            return false;
    }
    else
        id = 0;
    if ( ( jeweler = jeweler_here( ch ) ) == NULL )
    {
        send_to_char( "Only a jeweler joins stones: Mirabel Ashgrove, in the Dungeon Warden's "
                      "hall.\n\r", ch );
        return true;
    }
    if ( !str_cmp( first, "all" ) )
    {
        one_argument( one_argument( argument, rest ), rest );
        jeweler_combine_all( ch, jeweler, rest );
        return true;
    }
    if ( id == 0 )
    {
        jeweler_say( jeweler, ch, "Show me the stones first: you carry no gem by that name.",
                     NULL );
        return true;
    }
    jeweler_combine_some( ch, jeweler, id, count );
    return true;
}

/* GEMS: the stones carried, by type and grade, and what three would make. */
void do_gems( CHAR_DATA *ch, char *argument )
{
    int counts[JW_TYPES + 1][JW_GRADES], t, g, total;
    char buf[MAX_STRING_LENGTH], line[320], have[64], into[64], price[64], n[16];

    UNUSED_PARAM( argument );
    if ( IS_NPC(ch) )
        return;
    if ( ( total = jeweler_tally( ch, counts ) ) == 0 )
    {
        send_to_char( "You carry no gems.  They drop in the dungeons, and Mirabel Ashgrove sells "
                      "chipped\n\rand flawed ones at her bench (LIST there).  HELP GEMS.\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf), "You carry %d gem%s:\n\r", total, total == 1 ? "" : "s" );
    for ( t = 1; t <= JW_TYPES; t++ )
        for ( g = 0; g < JW_GRADES; g++ )
        {
            int c = counts[t][g];
            long fee;

            if ( c == 0 )
                continue;
            jeweler_count_words( t, g, c, have, sizeof(have) );
            if ( g >= JW_GRADES - 1 || ( fee = dloot_combine_fee( g ) ) < 0 )
                snprintf( line, sizeof(line), "  %s: the finest grade; nothing is finer.\n\r",
                          have );
            else if ( c >= 3 )
            {
                format_price( fee, price, sizeof(price) );
                snprintf( line, sizeof(line), "  %s: three make %s, for %s; enough for %d.\n\r",
                          have, dgem_name( DGEM_ID( t, g + 1 ), into, sizeof(into) ), price, c / 3 );
            }
            else
                snprintf( line, sizeof(line), "  %s: %s more would make %s.\n\r", have,
                          jeweler_number( 3 - c, n, sizeof(n) ),
                          dgem_name( DGEM_ID( t, g + 1 ), into, sizeof(into) ) );
            line[2] = UPPER( line[2] );
            toc_strlcat( buf, line, sizeof(buf) );
        }
    toc_strlcat( buf, "COMBINE <gem> [count] or COMBINE ALL <type> at Mirabel Ashgrove's bench.  "
                 "HELP GEMS.\n\r", sizeof(buf) );
    send_to_char( buf, ch );
}

/* ------------------------------------------------------------- SALVAGE */

typedef struct jw_salvage
{
    int  pieces;
    long coin;
    int  gems[64], ngems;           /* the new stones */
    int  back[64], nback;           /* the stones that were set */
} JW_SALVAGE;

/* Breaks one piece down: its set stones back first, then what the salvage
   row gives; the piece out of the game. Coin is added up, not paid. */
static void jeweler_salvage_one( CHAR_DATA *ch, OBJ_DATA *obj, JW_SALVAGE *s )
{
    int set[DLOOT_MAX_SOCKETS + 4], nset, ids[16], n, i, back;
    long coin;
    char fields[256];

    nset = dloot_sockets( obj, set, DLOOT_MAX_SOCKETS + 4 );
    n = dloot_salvage_roll( obj, ch, ids, 16, &coin );
    for ( i = 0; i < nset; i++ )
        if ( set[i] > 0 && jeweler_give( ch, set[i], 1 ) == 1
        &&   s->nback < (int) ( sizeof(s->back) / sizeof(s->back[0]) ) )
            s->back[s->nback++] = set[i];
    for ( i = 0; i < n; i++ )
        if ( jeweler_give( ch, ids[i], 1 ) == 1
        &&   s->ngems < (int) ( sizeof(s->gems) / sizeof(s->gems[0]) ) )
            s->gems[s->ngems++] = ids[i];
    for ( i = 0, back = 0; i < nset; i++ )
        if ( set[i] > 0 )
            back++;
    snprintf( fields, sizeof(fields), "action=salvage item_level=%d quality=%d bound=%d gems=%d "
              "first_gem=%d returned=%d coin=%ld", obj->level, dloot_quality( obj ),
              dungeon_bound_object( obj ) ? 1 : 0, n, n > 0 ? ids[0] : 0, back, coin );
    jeweler_row( ch, fields );
    s->coin += coin;
    s->pieces++;
    extract_obj( obj );
    dungeon_renown_salvaged( ch );      /* renown: the salvage bounty */
}

/* "a flawed ruby, 2 chipped emeralds". */
static void jeweler_gem_list( const int *ids, int n, char *out, size_t size )
{
    int seen[64], times[64], k = 0, i, j;
    char one[64];

    out[0] = '\0';
    for ( i = 0; i < n && k < 64; i++ )
    {
        for ( j = 0; j < k && seen[j] != ids[i]; j++ )
            ;
        if ( j == k )
        {
            seen[k] = ids[i];
            times[k++] = 0;
        }
        times[j]++;
    }
    for ( i = 0; i < k; i++ )
    {
        if ( i > 0 )
            toc_strlcat( out, ", ", size );
        toc_strlcat( out, jeweler_count_words( DGEM_TYPE( seen[i] ), DGEM_GRADE( seen[i] ),
                                               times[i], one, sizeof(one) ), size );
    }
}

static void jeweler_salvage_said( CHAR_DATA *ch, const JW_SALVAGE *s )
{
    char buf[MAX_STRING_LENGTH], list[1024], price[64];

    if ( s->nback > 0 )
    {
        jeweler_gem_list( s->back, s->nback, list, sizeof(list) );
        snprintf( buf, sizeof(buf), "First the stones set in %s, back whole: %s.\n\r",
                  s->pieces == 1 ? "it" : "them", list );
        send_to_char( buf, ch );
    }
    format_price( s->coin, price, sizeof(price) );
    if ( s->ngems > 0 )
    {
        jeweler_gem_list( s->gems, s->ngems, list, sizeof(list) );
        snprintf( buf, sizeof(buf), "%d piece%s: %s and %d gem%s (%s).\n\r", s->pieces,
                  s->pieces == 1 ? "" : "s", price, s->ngems, s->ngems == 1 ? "" : "s", list );
    }
    else
        snprintf( buf, sizeof(buf), "%d piece%s: %s.\n\r", s->pieces, s->pieces == 1 ? "" : "s",
                  price );
    send_to_char( buf, ch );
}

static int jeweler_quality_named( const char *word )
{
    int q;

    for ( q = 0; q <= DQUALITY_LEGENDARY; q++ )
        if ( word[0] != '\0' && !str_prefix( word, dloot_quality_name( q ) ) )
            return q;
    return -1;
}

static int jeweler_exact_quality( const char *word )
{
    int q;

    for ( q = 0; q <= DQUALITY_LEGENDARY; q++ )
        if ( word[0] != '\0' && !str_cmp( word, dloot_quality_name( q ) ) )
            return q;
    return -1;
}

/* Whether the coin of a salvage can be carried, said if not. */
static bool jeweler_can_carry( CHAR_DATA *ch, CHAR_DATA *jeweler, long coin )
{
    long total = coins_to_copper( ch );

    if ( coin > 0 && ( query_carry_copper( ch, coin ) > can_carry_w( ch )
                    || total < 0 || coin > LONG_MAX - total ) )
    {
        jeweler_say( jeweler, ch, "You cannot safely carry that many coins; lighten your load "
                     "first.", NULL );
        return false;
    }
    return true;
}

static void jeweler_salvage_bulk( CHAR_DATA *ch, CHAR_DATA *jeweler, int quality, bool or_lower )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj, *next, *only = NULL;
    JW_SALVAGE s;
    long coin = 0, one;
    int ids[16];

    if ( quality > DQUALITY_RARE )
    {
        jeweler_say( jeweler, ch, "Epic and legendary pieces I break one at a time, and "
                     "only when you say so: SALVAGE <item> CONFIRM.", NULL );
        return;
    }
    memset( &s, 0, sizeof(s) );
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        int q;

        if ( obj->wear_loc != WEAR_NONE || !can_see_obj( ch, obj ) || !dungeon_loot_item( obj ) )
            continue;
        q = dloot_quality( obj );
        if ( q < 0 || ( or_lower ? q > quality : q != quality ) )
            continue;
        dloot_salvage_roll( obj, ch, ids, 16, &one );
        coin += one;
        only = obj;
        s.pieces++;
    }
    if ( s.pieces == 0 )
    {
        if ( !or_lower )
        {
            for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
                if ( obj->wear_loc != WEAR_NONE && can_see_obj( ch, obj )
                &&   dungeon_loot_item( obj ) && dloot_quality( obj ) == quality )
                {
                    jeweler_say( jeweler, ch,
                                 "Take $p off first; I never break down what you wear.", obj );
                    return;
                }
        }
        snprintf( buf, sizeof(buf), "You carry no %s piece%s to break down; worn ones I "
                  "never touch.", dloot_quality_name( quality ),
                  or_lower && quality != DQUALITY_JUNK ? " or lesser" : "" );
        jeweler_say( jeweler, ch, buf, NULL );
        return;
    }
    if ( !jeweler_can_carry( ch, jeweler, coin ) )
        return;
    if ( s.pieces == 1 && only != NULL )
    {
        act( "Mirabel breaks $p down at her bench.", ch, only, NULL, TO_CHAR );
        act( "$n has Mirabel break $p down.", ch, only, NULL, TO_ROOM );
    }
    else
    {
        act( "Mirabel breaks down a pile of pieces at her bench.", ch, NULL, NULL, TO_CHAR );
        act( "$n has Mirabel break down a pile of pieces.", ch, NULL, NULL, TO_ROOM );
    }
    s.pieces = 0;
    for ( obj = ch->carrying; obj != NULL; obj = next )
    {
        int q;

        next = obj->next_content;
        if ( obj->wear_loc != WEAR_NONE || !can_see_obj( ch, obj ) || !dungeon_loot_item( obj ) )
            continue;
        q = dloot_quality( obj );
        if ( q < 0 || ( or_lower ? q > quality : q != quality ) )
            continue;
        /* A gem handed back lands at the head of the list, never
           between this piece and the next. */
        jeweler_salvage_one( ch, obj, &s );
    }
    gain_copper( ch, s.coin );
    jeweler_salvage_said( ch, &s );
}

void do_salvage( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], price[64];
    CHAR_DATA *jeweler;
    OBJ_DATA *obj;
    JW_SALVAGE s;
    int quality;

    if ( IS_NPC(ch) )
        return;
    feature_used( ch, FEAT_SALVAGE );
    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );
    if ( ( jeweler = jeweler_here( ch ) ) == NULL )
    {
        send_to_char( "Only a jeweler breaks pieces down: Mirabel Ashgrove, in the Dungeon "
                      "Warden's hall.\n\r", ch );
        return;
    }
    if ( arg1[0] == '\0' )
    {
        send_to_char( "SALVAGE <item> [CONFIRM] breaks one dungeon piece down for coin, and rare "
                      "and finer for gems too;\n\rSALVAGE <junk|common|magic|rare> breaks all "
                      "carried pieces of that quality, or\n\rSALVAGE ALL <junk|common|magic|rare> "
                      "for that quality and lower.  HELP SALVAGE.\n\r", ch );
        return;
    }
    memset( &s, 0, sizeof(s) );
    if ( !str_cmp( arg1, "all" ) )
    {
        if ( ( quality = jeweler_quality_named( arg2 ) ) < 0 )
        {
            send_to_char( "SALVAGE ALL <junk|common|magic|rare>: every piece you carry of that "
                          "quality or lower.\n\r", ch );
            return;
        }
        jeweler_salvage_bulk( ch, jeweler, quality, true );
        return;
    }
    if ( !str_prefix( "all.", arg1 ) && arg1[4] != '\0' && arg2[0] == '\0' )
    {
        if ( ( quality = jeweler_quality_named( arg1 + 4 ) ) >= 0 )
        {
            jeweler_salvage_bulk( ch, jeweler, quality, false );
            return;
        }
    }
    if ( ( quality = jeweler_exact_quality( arg1 ) ) >= 0 )
    {
        if ( !str_cmp( arg2, "all" ) )
        {
            jeweler_salvage_bulk( ch, jeweler, quality, true );
            return;
        }
        if ( arg2[0] == '\0' && quality <= DQUALITY_RARE )
        {
            jeweler_salvage_bulk( ch, jeweler, quality, false );
            return;
        }
    }
    if ( ( obj = get_obj_carry( ch, arg1 ) ) == NULL )
    {
        if ( ( obj = get_obj_wear( ch, arg1 ) ) != NULL )
            jeweler_say( jeweler, ch, "Take $p off first; I never break down what you wear.",
                         obj );
        else
            jeweler_say( jeweler, ch, "You carry nothing by that name.", NULL );
        return;
    }
    if ( !dungeon_loot_item( obj ) || ( quality = dloot_quality( obj ) ) < 0 )
    {
        jeweler_say( jeweler, ch, "Only what the dungeons give breaks down at my bench; $p is "
                     "not that.", obj );
        return;
    }
    if ( quality >= DQUALITY_EPIC && str_cmp( arg2, "confirm" ) )
    {
        int ids[16], n, set[DLOOT_MAX_SOCKETS + 4], nset, i, back = 0;
        long coin;

        n = dloot_salvage_roll( obj, ch, ids, 16, &coin );
        nset = dloot_sockets( obj, set, DLOOT_MAX_SOCKETS + 4 );
        for ( i = 0; i < nset; i++ )
            if ( set[i] > 0 )
                back++;
        format_price( coin, price, sizeof(price) );
        snprintf( buf, sizeof(buf), "Breaking down $p gives %s and %d gem%s%s%s, and it is gone "
                  "for good.  Say SALVAGE %s CONFIRM if you mean it.", price, n,
                  n == 1 ? "" : "s",
                  quality == DQUALITY_LEGENDARY && n > 1 ? ", one a grade finer" : "",
                  back > 0 ? "; the stones set in it come back first" : "", arg1 );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    {
        int ids[16];
        long coin;

        dloot_salvage_roll( obj, ch, ids, 16, &coin );
        if ( !jeweler_can_carry( ch, jeweler, coin ) )
            return;
    }
    act( "Mirabel breaks $p down at her bench.", ch, obj, NULL, TO_CHAR );
    act( "$n has Mirabel break $p down.", ch, obj, NULL, TO_ROOM );
    jeweler_salvage_one( ch, obj, &s );
    gain_copper( ch, s.coin );
    jeweler_salvage_said( ch, &s );
}

/* ---------------------------------------------------------- ADD SOCKET */

void do_add( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], price[64];
    CHAR_DATA *jeweler;
    OBJ_DATA *obj;
    int ids[DLOOT_MAX_SOCKETS + 4], n, most, quality;
    long fee;

    if ( IS_NPC(ch) )
        return;
    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );
    if ( arg1[0] == '\0' || str_prefix( arg1, "socket" ) || strlen( arg1 ) < 4 )
    {
        send_to_char( "ADD SOCKET <item>: Mirabel Ashgrove cuts one more socket in a dungeon "
                      "piece.  HELP JEWELER.\n\r", ch );
        return;
    }
    if ( ( jeweler = jeweler_here( ch ) ) == NULL )
    {
        send_to_char( "Only a jeweler cuts sockets: Mirabel Ashgrove, in the Dungeon Warden's "
                      "hall.\n\r", ch );
        return;
    }
    if ( arg2[0] == '\0' )
    {
        send_to_char( "ADD SOCKET <item>.\n\r", ch );
        return;
    }
    if ( ( obj = jeweler_piece( ch, jeweler, arg2 ) ) == NULL )
        return;
    quality = dloot_quality( obj );
    if ( quality <= DQUALITY_COMMON )
    {
        jeweler_say( jeweler, ch, "I cut no sockets in junk or common work; it would not hold "
                     "a stone.", obj );
        return;
    }
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    most = dloot_socket_max( obj );
    if ( n >= most )
    {
        snprintf( buf, sizeof(buf), "$p has %d socket%s, all a %s piece of its kind may have.",
                  n, n == 1 ? "" : "s", dloot_quality_name( quality ) );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    /* Sockets need their skill entry (dloot_socket_add): without it the
       fee was taken and no socket cut (review, Dec 4, 2026). */
    if ( gsn_socket <= 0 )
    {
        jeweler_say( jeweler, ch, "My tools are not to hand today; come back another time.", obj );
        return;
    }
    if ( dungeon_renown_token_pays( ch, jeweler, obj ) )  /* renown: a socket token, not coin */
        return;
    fee = dloot_add_socket_fee( obj );
    format_price( fee, price, sizeof(price) );
    if ( !has_enough_copper( ch, fee ) )
    {
        snprintf( buf, sizeof(buf), "A new socket costs %s, which you do not have.", price );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    if ( ( fee > 0 && !spend_copper( ch, fee ) ) || !dloot_socket_add( obj ) )
        return;
    snprintf( buf, sizeof(buf), "You pay Mirabel %s; she cuts a new socket into $p.", price );
    act( buf, ch, obj, NULL, TO_CHAR );
    act( "$n has Mirabel cut a socket into $p.", ch, obj, NULL, TO_ROOM );
    jeweler_log( ch, "add-socket", obj, 0, fee );
    jeweler_list( ch, obj );
}

/* ----------------------------------------------------------- IDENTIFY */

void do_identify( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], price[64];
    CHAR_DATA *jeweler;
    OBJ_DATA *obj;
    long fee;

    if ( IS_NPC(ch) )
        return;
    feature_used( ch, FEAT_IDENTIFY );
    one_argument( argument, arg );
    if ( ( jeweler = jeweler_here( ch ) ) == NULL )
    {
        send_to_char( "Mirabel Ashgrove in the Dungeon Warden's hall can awaken hidden powers "
                      "for a fee, or use CAST IDENTIFY <item> (or a scroll of identify).\n\r",
                      ch );
        return;
    }
    if ( arg[0] == '\0' )
    {
        send_to_char( "IDENTIFY <item>: Mirabel Ashgrove awakens a dungeon piece's hidden power "
                      "for a fee.  HELP JEWELER.\n\r", ch );
        return;
    }
    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL
    &&   ( obj = get_obj_wear( ch, arg ) ) == NULL )
    {
        jeweler_say( jeweler, ch, "You carry nothing by that name.", NULL );
        return;
    }
    if ( !dungeon_loot_item( obj ) )
    {
        jeweler_say( jeweler, ch, "Only what the dungeons give carries a hidden power; $p is not "
                     "that.", obj );
        return;
    }
    if ( !dloot_has_hidden( obj ) )
    {
        jeweler_say( jeweler, ch, "$p has no hidden power waiting to be awakened.", obj );
        return;
    }
    fee = dloot_identify_fee( obj );
    format_price( fee, price, sizeof(price) );
    if ( !has_enough_copper( ch, fee ) )
    {
        snprintf( buf, sizeof(buf), "Awakening the hidden power in $p costs %s, which you do not "
                  "have.", price );
        jeweler_say( jeweler, ch, buf, obj );
        return;
    }
    if ( fee > 0 && !spend_copper( ch, fee ) )
        return;
    snprintf( buf, sizeof(buf), "You pay Mirabel %s; she examines $p closely.", price );
    act( buf, ch, obj, NULL, TO_CHAR );
    act( "$n has Mirabel examine $p.", ch, obj, NULL, TO_ROOM );
    dloot_reveal_hidden( ch, obj );
    jeweler_log( ch, "identify", obj, 0, fee );
}

/* ----------------------------------------------------------- the shop */

/* Mirabel's tray, unless a real shopkeeper stands here too (theirs wins). */
static CHAR_DATA *jeweler_shop( CHAR_DATA *ch )
{
    CHAR_DATA *mob;

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL )
        return NULL;
    for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
        if ( IS_NPC(mob) && mob->pIndexData != NULL && mob->pIndexData->pShop != NULL )
            return NULL;
    return jeweler_here( ch );
}

/* The stones she sells, in her order: every type, chipped then flawed. */
static int jeweler_stock( int k )
{
    return DGEM_ID( k / 2 + 1, k % 2 );
}

static bool jeweler_stock_named( int id, const char *arg )
{
    OBJ_INDEX_DATA *p = get_obj_index( OBJ_VNUM_DUNGEON_GEM_LO + 10 * ( DGEM_TYPE( id ) - 1 )
                                       + DGEM_GRADE( id ) );

    return arg[0] == '\0' || ( p != NULL && p->name != NULL && is_name( arg, p->name ) );
}

bool jeweler_shop_list( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH], line[160], arg[MAX_INPUT_LENGTH], price[64], name[64];
    int k, shown = 0;

    if ( jeweler_shop( ch ) == NULL )
        return false;
    one_argument( argument, arg );
    toc_strlcpy( buf, "[Lv Price] Item\n\r", sizeof(buf) );
    for ( k = 0; k < 2 * DGEM_TYPES; k++ )
    {
        int id = jeweler_stock( k );
        long cost = dloot_shop_price( id );

        if ( cost < 0 || !jeweler_stock_named( id, arg ) )
            continue;
        format_price( cost, price, sizeof(price) );
        snprintf( line, sizeof(line), "[%2d %10s] %s.\n\r", dgem_min_level( id ), price,
                  dgem_name( id, name, sizeof(name) ) );
        toc_strlcat( buf, line, sizeof(buf) );
        shown++;
    }
    if ( shown == 0 )
    {
        send_to_char( "Mirabel sells chipped and flawed stones of every kind; none by that "
                      "name.\n\r", ch );
        return true;
    }
    toc_strlcat( buf, "Finer stones are made, not sold: COMBINE three of a grade.  HELP "
                 "JEWELER.\n\r", sizeof(buf) );
    send_to_char( buf, ch );
    return true;
}

bool jeweler_shop_buy( CHAR_DATA *ch, char *argument, int count )
{
    char buf[MAX_STRING_LENGTH], price[64], name[64], fields[160];
    CHAR_DATA *jeweler;
    int k, id = 0, made;
    long cost, total;

    if ( ( jeweler = jeweler_shop( ch ) ) == NULL )
        return false;
    for ( k = 0; k < 2 * DGEM_TYPES && id == 0; k++ )
        if ( argument[0] != '\0' && jeweler_stock_named( jeweler_stock( k ), argument ) )
            id = jeweler_stock( k );
    if ( id == 0 || ( cost = dloot_shop_price( id ) ) < 0 )
    {
        jeweler_say( jeweler, ch, "I sell chipped and flawed stones; LIST shows them.", NULL );
        return true;
    }
    count = URANGE( 1, count, 50 );
    total = cost > LONG_MAX / 100 ? LONG_MAX / 100 : cost * count;
    format_price( total, price, sizeof(price) );
    if ( !has_enough_copper( ch, total ) )
    {
        snprintf( buf, sizeof(buf), "That comes to %s, which you do not have.", price );
        jeweler_say( jeweler, ch, buf, NULL );
        return true;
    }
    if ( ch->carry_number + count > can_carry_n( ch ) )
    {
        send_to_char( "You can't carry that many items.\n\r", ch );
        return true;
    }
    if ( !spend_copper( ch, total ) )
        return true;
    made = jeweler_give( ch, id, count );
    jeweler_count_words( DGEM_TYPE( id ), DGEM_GRADE( id ), made, name, sizeof(name) );
    snprintf( buf, sizeof(buf), "You buy %s from Mirabel for %s.\n\r", name, price );
    send_to_char( buf, ch );
    act( "$n buys a stone from Mirabel.", ch, NULL, NULL, TO_ROOM );
    snprintf( fields, sizeof(fields), "action=buy gem=%d count=%d fee=%ld", id, made, total );
    jeweler_row( ch, fields );
    return true;
}
