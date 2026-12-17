/*
 * dungeon_top.c -- the dungeon leaderboards (dungeon_top.h).
 *
 * area/dungeon_top.txt, one entry a line under a "# dungeon_top 1" header:
 *
 *   <board> <name> <class> <level> <secs> <tier> <when>
 *
 * read once at the first use, written aside and moved into place after
 * each change (temp_file_commit, as the training yard's board is). A line
 * that does not read -- a board key or name of the wrong shape, a class
 * out of range, a negative number -- is skipped, never trusted. Each board
 * keeps a character's best entry only, the best DTOP_KEEP of them.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "merc.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_tiers_rules.h"
#include "dungeon_tiers.h"
#include "dungeon_top.h"

#define DTOP_BOARDS     24
#define DTOP_NAME       16
#define DTOP_KEY        16

typedef struct dtop_entry
{
    char name[DTOP_NAME];
    int  cls, level, secs, tier;
    long when;
} DTOP_ENTRY;

typedef struct dtop_board
{
    char key[DTOP_KEY];
    int  n;
    DTOP_ENTRY e[DTOP_KEEP];
} DTOP_BOARD;

static DTOP_BOARD dtop[DTOP_BOARDS];
static int dtop_nboards;
static bool dtop_loaded;

static bool dtop_name_ok( const char *name )
{
    size_t i, len = strlen( name );

    if ( len < 1 || len > 12 )
        return false;
    for ( i = 0; i < len; i++ )
        if ( !isalpha( (unsigned char) name[i] ) )
            return false;
    return true;
}

static bool dtop_key_ok( const char *key )
{
    return !strcmp( key, "nightmare" ) || !strcmp( key, "hard" ) || dtheme_key_ok( key );
}

static bool dtop_tiered( const char *key )
{
    return !strcmp( key, "nightmare" );
}

/* Whether a is ahead of b: the deeper tier first on the Nightmare board,
   then the faster clear, then whoever set theirs first. */
static bool dtop_ahead( const char *key, const DTOP_ENTRY *a, const DTOP_ENTRY *b )
{
    if ( dtop_tiered( key ) && a->tier != b->tier )
        return a->tier > b->tier;
    if ( a->secs != b->secs )
        return a->secs < b->secs;
    return a->when < b->when;
}

static void dtop_sort( DTOP_BOARD *b )
{
    int i, j;

    for ( i = 1; i < b->n; i++ )
    {
        DTOP_ENTRY e = b->e[i];

        for ( j = i - 1; j >= 0 && dtop_ahead( b->key, &e, &b->e[j] ); j-- )
            b->e[j + 1] = b->e[j];
        b->e[j + 1] = e;
    }
}

static DTOP_BOARD *dtop_board( const char *key, bool make )
{
    int i;

    for ( i = 0; i < dtop_nboards; i++ )
        if ( !strcmp( dtop[i].key, key ) )
            return &dtop[i];
    if ( !make || dtop_nboards >= DTOP_BOARDS || !dtop_key_ok( key ) )
        return NULL;
    memset( &dtop[dtop_nboards], 0, sizeof(dtop[0]) );
    toc_strlcpy( dtop[dtop_nboards].key, key, sizeof(dtop[0].key) );
    return &dtop[dtop_nboards++];
}

static int dtop_find( const DTOP_BOARD *b, const char *name )
{
    int i;

    for ( i = 0; i < b->n; i++ )
        if ( !str_cmp( b->e[i].name, name ) )
            return i;
    return -1;
}

/* An entry onto a board in its place, the last pushed off when full. */
static void dtop_put( DTOP_BOARD *b, const DTOP_ENTRY *e )
{
    if ( b->n < DTOP_KEEP )
        b->e[b->n++] = *e;
    else if ( dtop_ahead( b->key, e, &b->e[b->n - 1] ) )
        b->e[b->n - 1] = *e;
    else
        return;
    dtop_sort( b );
}

static void dtop_load( void )
{
    FILE *fp;
    char line[256];

    if ( dtop_loaded )
        return;
    dtop_loaded = true;
    dtop_nboards = 0;
    reserve_release();
    if ( ( fp = fopen( DTOP_FILE, "r" ) ) == NULL )
    {
        fpReserve = fopen( NULL_FILE, "r" );
        return;                 /* no board yet */
    }
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        char key[64], name[64];
        DTOP_ENTRY e;
        DTOP_BOARD *b;
        int at;

        if ( line[0] == '#' || line[0] == '\n' || line[0] == '\r' )
            continue;
        memset( &e, 0, sizeof(e) );
        if ( sscanf( line, "%63s %63s %d %d %d %d %ld", key, name, &e.cls, &e.level, &e.secs,
                     &e.tier, &e.when ) != 7 )
            continue;
        if ( !dtop_key_ok( key ) || !dtop_name_ok( name ) || e.cls < 0 || e.cls >= MAX_CLASS
        ||   e.level < 1 || e.level > MAX_LEVEL || e.secs < 1 || e.tier < 0
        ||   e.tier > DTIER_MAX_CAP || e.when < 0 )
            continue;
        if ( ( b = dtop_board( key, true ) ) == NULL )
            continue;
        toc_strlcpy( e.name, name, sizeof(e.name) );
        /* A hand edit may repeat a name: the better entry stays. */
        if ( ( at = dtop_find( b, e.name ) ) >= 0 )
        {
            if ( !dtop_ahead( b->key, &e, &b->e[at] ) )
                continue;
            memmove( &b->e[at], &b->e[at + 1], (size_t) ( b->n - at - 1 ) * sizeof(b->e[0]) );
            b->n--;
        }
        dtop_put( b, &e );
    }
    fclose( fp );
    fpReserve = fopen( NULL_FILE, "r" );
}

static void dtop_save( void )
{
    FILE *fp;
    int i, j;

    reserve_release();
    if ( ( fp = fopen( DTOP_FILE ".tmp", "w" ) ) == NULL )
    {
        bug( "dungeon_top: cannot write " DTOP_FILE ".tmp", 0 );
        fpReserve = fopen( NULL_FILE, "r" );
        return;
    }
    fprintf( fp, "# dungeon_top 1\n"
                 "# The dungeon leaderboards (DUNGEON TOP): each character's best a board.\n"
                 "# board name class level secs tier when\n" );
    for ( i = 0; i < dtop_nboards; i++ )
        for ( j = 0; j < dtop[i].n; j++ )
        {
            const DTOP_ENTRY *e = &dtop[i].e[j];

            fprintf( fp, "%s %s %d %d %d %d %ld\n", dtop[i].key, e->name, e->cls, e->level,
                     e->secs, e->tier, e->when );
        }
    if ( !temp_file_commit( fp, DTOP_FILE ".tmp", DTOP_FILE ) )
        bug( "dungeon_top: the boards were not written; the old file is kept.", 0 );
    fpReserve = fopen( NULL_FILE, "r" );
}

int dungeon_top_record( CHAR_DATA *ch, const char *board, int secs, int tier, bool *improved )
{
    DTOP_BOARD *b;
    DTOP_ENTRY e;
    int at;

    if ( improved != NULL )
        *improved = false;
    if ( ch == NULL || IS_NPC(ch) || is_staff( ch ) || board == NULL || !dtop_name_ok( ch->name ) )
        return 0;
    dtop_load();
    if ( ( b = dtop_board( board, true ) ) == NULL )
        return 0;
    memset( &e, 0, sizeof(e) );
    toc_strlcpy( e.name, ch->name, sizeof(e.name) );
    e.cls = ch->class >= 0 && ch->class < MAX_CLASS ? ch->class : 0;
    e.level = URANGE( 1, ch->level, MAX_LEVEL );
    e.secs = UMAX( 1, secs );
    e.tier = URANGE( 0, tier, DTIER_MAX_CAP );
    e.when = (long) current_time;
    if ( ( at = dtop_find( b, e.name ) ) >= 0 )
    {
        if ( !dtop_ahead( b->key, &e, &b->e[at] ) )
            return at + 1;
        memmove( &b->e[at], &b->e[at + 1], (size_t) ( b->n - at - 1 ) * sizeof(b->e[0]) );
        b->n--;
    }
    dtop_put( b, &e );
    dtop_save();
    at = dtop_find( b, e.name );
    if ( at >= 0 && improved != NULL )
        *improved = true;
    return at + 1;
}

int dungeon_top_place( const char *name, const char *board )
{
    DTOP_BOARD *b;

    dtop_load();
    if ( name == NULL || ( b = dtop_board( board, false ) ) == NULL )
        return 0;
    return dtop_find( b, name ) + 1;
}

/* ------------------------------------------------------------ showing */

static void dtop_minutes( char *out, size_t size, int secs )
{
    snprintf( out, size, "%d:%02d", secs / 60, secs % 60 );
}

static void dtop_date( char *out, size_t size, long when )
{
    time_t t = (time_t) when;
    struct tm *tm = gmtime( &t );

    if ( tm == NULL || strftime( out, size, "%Y-%m-%d", tm ) == 0 )
        toc_strlcpy( out, "?", size );
}

static const char *dtop_title( const char *key )
{
    static char buf[64];

    if ( !strcmp( key, "nightmare" ) )
        return "Nightmare: the deepest tier cleared";
    if ( !strcmp( key, "hard" ) )
        return "Hard: the fastest clears";
    snprintf( buf, sizeof(buf), "Normal %.15s: the fastest clears", key );
    return buf;
}

static void dtop_line( char *out, size_t size, const char *key, int place, const DTOP_ENTRY *e )
{
    char time_s[24], date_s[24], cls[24];

    dtop_minutes( time_s, sizeof(time_s), e->secs );
    dtop_date( date_s, sizeof(date_s), e->when );
    toc_strlcpy( cls, class_table[e->cls].name, sizeof(cls) );
    cls[0] = UPPER( cls[0] );
    if ( dtop_tiered( key ) )
        snprintf( out, size, "%3d. %-12s %-11s level %2d  tier %2d in %7s  %s\n\r", place,
                  e->name, cls, e->level, e->tier, time_s, date_s );
    else
        snprintf( out, size, "%3d. %-12s %-11s level %2d  %7s  %s\n\r", place, e->name, cls,
                  e->level, time_s, date_s );
}

static void dtop_show_board( CHAR_DATA *ch, const char *key )
{
    DTOP_BOARD *b = dtop_board( key, false );
    char buf[MAX_STRING_LENGTH], line[256];
    int i, own;

    snprintf( buf, sizeof(buf), "%s\n\r", dtop_title( key ) );
    if ( b == NULL || b->n == 0 )
    {
        toc_strlcat( buf, "  Nobody has posted one yet.\n\r", sizeof(buf) );
        send_to_char( buf, ch );
        return;
    }
    for ( i = 0; i < b->n && i < DTOP_SHOW; i++ )
    {
        dtop_line( line, sizeof(line), key, i + 1, &b->e[i] );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    if ( !IS_NPC(ch) && ( own = dtop_find( b, ch->name ) ) >= DTOP_SHOW )
    {
        toc_strlcat( buf, "  ...\n\r", sizeof(buf) );
        dtop_line( line, sizeof(line), key, own + 1, &b->e[own] );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    send_to_char( buf, ch );
}

static void dtop_overview( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH], line[256];
    const char *key;
    int i;

    toc_strlcpy( buf, "The dungeon leaderboards (DUNGEON TOP <board> for the top ten):\n\r",
                 sizeof(buf) );
    for ( i = -2; ; i++ )
    {
        DTOP_BOARD *b;

        key = i == -2 ? "nightmare" : i == -1 ? "hard" : dungeon_theme_key_at( i );
        if ( key == NULL )
            break;
        b = dtop_board( key, false );
        snprintf( line, sizeof(line), "  %-10s ", key );
        toc_strlcat( buf, line, sizeof(buf) );
        if ( b == NULL || b->n == 0 )
            toc_strlcat( buf, "nobody yet\n\r", sizeof(buf) );
        else
        {
            dtop_line( line, sizeof(line), key, 1, &b->e[0] );
            toc_strlcat( buf, line + 5, sizeof(buf) );  /* without the "  1. " */
        }
    }
    toc_strlcat( buf, "Boards: nightmare, hard, and Normal clears by theme.  Staff and test "
                      "runs never post.\n\r", sizeof(buf) );
    send_to_char( buf, ch );
}

static bool dtop_shown_key( const char *key )
{
    int i;
    const char *k;

    if ( !strcmp( key, "nightmare" ) || !strcmp( key, "hard" ) )
        return true;
    for ( i = 0; ( k = dungeon_theme_key_at( i ) ) != NULL; i++ )
        if ( !strcmp( k, key ) )
            return true;
    return dtop_board( key, false ) != NULL;
}

/* ------------------------------------------------------------- staff */

static void dtop_staff_note( const char *text )
{
    log_string( text );
    wizinfo( text, LEVEL_IMMORTAL );
}

static void dtop_remove( CHAR_DATA *ch, const char *which, const char *who )
{
    char buf[MAX_STRING_LENGTH];
    int i, removed = 0;

    if ( which[0] == '\0' || who[0] == '\0' )
    {
        send_to_char( "DUNGEON TOP REMOVE <board|all> <name>.\n\r", ch );
        return;
    }
    for ( i = 0; i < dtop_nboards; i++ )
    {
        DTOP_BOARD *b = &dtop[i];
        int at;

        if ( str_cmp( which, "all" ) && strcmp( which, b->key ) )
            continue;
        if ( ( at = dtop_find( b, who ) ) < 0 )
            continue;
        memmove( &b->e[at], &b->e[at + 1], (size_t) ( b->n - at - 1 ) * sizeof(b->e[0]) );
        b->n--;
        removed++;
    }
    if ( removed == 0 )
    {
        snprintf( buf, sizeof(buf), "Nobody called %.12s is on %s.\n\r", who,
                  str_cmp( which, "all" ) ? "that board" : "any board" );
        send_to_char( buf, ch );
        return;
    }
    dtop_save();
    snprintf( buf, sizeof(buf), "Dungeon leaderboards: %s removed %.12s from %d board%s (%.15s).",
              ch->name, who, removed, removed == 1 ? "" : "s", which );
    dtop_staff_note( buf );
    send_to_char( "Done.\n\r", ch );
}

static void dtop_clear( CHAR_DATA *ch, const char *which, const char *confirm )
{
    char buf[MAX_STRING_LENGTH];
    int i, entries = 0;

    if ( which[0] == '\0' )
    {
        send_to_char( "DUNGEON TOP CLEAR <board|all> CONFIRM.\n\r", ch );
        return;
    }
    for ( i = 0; i < dtop_nboards; i++ )
        if ( !str_cmp( which, "all" ) || !strcmp( which, dtop[i].key ) )
            entries += dtop[i].n;
    if ( str_cmp( confirm, "confirm" ) )
    {
        snprintf( buf, sizeof(buf), "That takes %d entr%s off for good.  DUNGEON TOP CLEAR "
                  "%.15s CONFIRM to do it.\n\r", entries, entries == 1 ? "y" : "ies", which );
        send_to_char( buf, ch );
        return;
    }
    for ( i = 0; i < dtop_nboards; i++ )
        if ( !str_cmp( which, "all" ) || !strcmp( which, dtop[i].key ) )
            dtop[i].n = 0;
    dtop_save();
    snprintf( buf, sizeof(buf), "Dungeon leaderboards: %s cleared %.15s (%d entr%s).", ch->name,
              which, entries, entries == 1 ? "y" : "ies" );
    dtop_staff_note( buf );
    send_to_char( "Cleared.\n\r", ch );
}

void dungeon_top_command( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], which[MAX_INPUT_LENGTH], who[MAX_INPUT_LENGTH];
    int i;

    dtop_load();
    argument = one_argument( argument, arg );
    for ( i = 0; arg[i] != '\0'; i++ )
        arg[i] = LOWER( arg[i] );
    if ( arg[0] == '\0' )
    {
        dtop_overview( ch );
        return;
    }
    if ( !str_cmp( arg, "remove" ) || !str_cmp( arg, "clear" ) )
    {
        if ( !is_staff( ch ) )
        {
            send_to_char( "Only staff change the leaderboards.\n\r", ch );
            return;
        }
        argument = one_argument( argument, which );
        one_argument( argument, who );
        for ( i = 0; which[i] != '\0'; i++ )
            which[i] = LOWER( which[i] );
        if ( !str_cmp( arg, "remove" ) )
            dtop_remove( ch, which, who );
        else
            dtop_clear( ch, which, who );
        return;
    }
    if ( !str_cmp( arg, "normal" ) )
    {
        const char *key;

        for ( i = 0; ( key = dungeon_theme_key_at( i ) ) != NULL; i++ )
            dtop_show_board( ch, key );
        return;
    }
    if ( !dtop_key_ok( arg ) || !dtop_shown_key( arg ) )
    {
        send_to_char( "DUNGEON TOP [nightmare|hard|normal|<theme>]: the themes are", ch );
        {
            const char *key;
            char buf[64];

            for ( i = 0; ( key = dungeon_theme_key_at( i ) ) != NULL; i++ )
            {
                snprintf( buf, sizeof(buf), "%s %.15s", i > 0 ? "," : "", key );
                send_to_char( buf, ch );
            }
        }
        send_to_char( ".\n\r", ch );
        return;
    }
    dtop_show_board( ch, arg );
}
