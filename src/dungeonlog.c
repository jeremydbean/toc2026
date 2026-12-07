/*
 * dungeonlog.c -- the dungeons' detail log (wiki/dungeon-design.md,
 * section 9; AGENTS.md, "Dungeons: wave B compare, scaling, logging").
 *
 * Two files:
 *   log/dungeons.tsv                public, dungeon.c's: a row a run, the
 *                                   tuning and switch rows, and from here
 *                                   the `gear` snapshot of everyone online
 *                                   every 30 minutes (uid, level, class,
 *                                   gear score, the dungeon items' share)
 *                                   for tools/dungeon_report.py drift.
 *   log/dungeons/<yyyymmdd>-<run>.tsv  a run's whole record, host only:
 *                                   toc-state-sync's log/ mirror leaves
 *                                   the folder out, and it is pulled over
 *                                   ssh (dungeon_report.py fetch). A test
 *                                   run (START TEST) writes under test/.
 *
 * A run file's row is `epoch_ms <tab> kind <tab> key=value ...`, every
 * character by serial, never by name. Rows gather in a 64 KB buffer a
 * run, written with one write() at 48 KB, at a floor's end, at the run's
 * end and once a tick (a minute); no fsync. A run's file stops at 4 MB,
 * and the folder is pruned to its newest 1,000 runs and 300 MB.
 *
 * Also the staff's DUNGEON REPORT <run> (a run file summed up) and
 * DUNGEON SIMULATE <seed|RUN id> [level] (a run's floors laid out again
 * from its seed under the tuning in force, without making a room).
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <sys/types.h>
#include <sys/stat.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "merc.h"
#include "interp.h"
#include "numparse.h"
#include "dungeon.h"
#include "dungeon_rules.h"

#define DLOG_DIR            "../log/dungeons"
#define DLOG_TEST_DIR       "../log/dungeons/test"
#define DLOG_SUMMARY        "../log/dungeons.tsv"
#define DLOG_BUF            65536
#define DLOG_FLUSH_AT       49152
#define DLOG_RUN_CAP        ( 4L * 1024 * 1024 )
#define DLOG_KEEP_RUNS      1000
#define DLOG_KEEP_BYTES     ( 300L * 1024 * 1024 )
#define DLOG_GEAR_TICKS     30          /* a tick is a minute */
#define DLOG_ROW            4096

typedef struct dlog_run
{
    bool   open, test, capped;
    int    id;
    char   path[96];
    char  *buf;
    size_t len;
    long   written;
} DLOG_RUN;

static DLOG_RUN dlog_runs[DUNGEON_MAX_RUNS];
static int dlog_ticks;

static bool dlog_path_of( int run_id, char *out, size_t size );

/* Wall-clock milliseconds. */
static long long dlog_ms( void )
{
    struct timespec ts;

    if ( timespec_get( &ts, TIME_UTC ) == TIME_UTC )
        return (long long) ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
    return (long long) current_time * 1000LL;
}

static DLOG_RUN *dlog_find( int run_id )
{
    int i;

    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( dlog_runs[i].open && dlog_runs[i].id == run_id )
            return &dlog_runs[i];
    return NULL;
}

/* One write() of what the buffer holds. */
static void dlog_flush( DLOG_RUN *r )
{
    int fd;
    ssize_t n;
    size_t len = r->len;

    if ( r->len == 0 )
        return;
    r->len = 0;
    if ( r->capped )
        return;
    if ( r->written + (long) len > DLOG_RUN_CAP )
    {
        static const char cut[] = "0\terror\treason=cap\n";

        /* The last whole row that fits, then a row saying the rest went. */
        while ( len > 0 && r->written + (long) len + (long) sizeof(cut) > DLOG_RUN_CAP )
        {
            char *nl;

            r->buf[len - 1] = '\0';
            nl = strrchr( r->buf, '\n' );
            len = nl != NULL ? (size_t) ( nl - r->buf ) + 1 : 0;
        }
        if ( len + sizeof(cut) <= DLOG_BUF )
        {
            memcpy( r->buf + len, cut, sizeof(cut) - 1 );
            len += sizeof(cut) - 1;
        }
        r->capped = true;
    }
    if ( len == 0 )
        return;
    if ( ( fd = open( r->path, O_WRONLY | O_CREAT | O_APPEND, 0640 ) ) < 0 )
        return;
    n = write( fd, r->buf, len );
    if ( n > 0 )
        r->written += (long) n;
    close( fd );
}

typedef struct dlog_file
{
    char   file[64];
    long   size;
    time_t when;
} DLOG_FILE;

static int dlog_file_cmp( const void *x, const void *y )
{
    const DLOG_FILE *a = x, *b = y;

    if ( a->when != b->when )
        return a->when > b->when ? -1 : 1;  /* newest first */
    return strcmp( b->file, a->file );
}

/* The newest DLOG_KEEP_RUNS run files and DLOG_KEEP_BYTES are kept. */
static void dlog_prune( const char *dir )
{
    DIR *dp;
    struct dirent *de;
    DLOG_FILE *files = NULL;
    int n = 0, cap = 0, i;
    long total = 0;

    if ( ( dp = opendir( dir ) ) == NULL )
        return;
    while ( ( de = readdir( dp ) ) != NULL )
    {
        char path[192];
        struct stat st;
        size_t len = strlen( de->d_name );

        if ( len < 5 || len >= sizeof(files[0].file) || strcmp( de->d_name + len - 4, ".tsv" ) )
            continue;
        if ( !toc_path_join( path, sizeof(path), dir, "/", de->d_name )
        ||   stat( path, &st ) != 0 || !S_ISREG( st.st_mode ) )
            continue;
        if ( n == cap )
        {
            DLOG_FILE *more = realloc( files, sizeof(DLOG_FILE) * (size_t) ( cap = cap * 2 + 64 ) );

            if ( more == NULL )
                break;
            files = more;
        }
        toc_strlcpy( files[n].file, de->d_name, sizeof(files[n].file) );
        files[n].size = (long) st.st_size;
        files[n].when = st.st_mtime;
        n++;
    }
    closedir( dp );
    if ( files == NULL )
        return;
    qsort( files, (size_t) n, sizeof(DLOG_FILE), dlog_file_cmp );
    for ( i = 0; i < n; i++ )
    {
        total += files[i].size;
        if ( i >= DLOG_KEEP_RUNS || total > DLOG_KEEP_BYTES )
        {
            char path[192];

            snprintf( path, sizeof(path), "%.100s/%.63s", dir, files[i].file );
            remove( path );
        }
    }
    free( files );
}

void dungeon_log_begin( int run_id, bool test )
{
    DLOG_RUN *r = dlog_find( run_id );
    struct tm *tm;
    time_t now = current_time;
    int i;

    if ( r != NULL )
        return;
    for ( i = 0; i < DUNGEON_MAX_RUNS && r == NULL; i++ )
        if ( !dlog_runs[i].open )
            r = &dlog_runs[i];
    if ( r == NULL || ( r->buf == NULL && ( r->buf = malloc( DLOG_BUF ) ) == NULL ) )
        return;
    mkdir( "../log", 0750 );
    mkdir( DLOG_DIR, 0750 );
    if ( test )
        mkdir( DLOG_TEST_DIR, 0750 );
    tm = gmtime( &now );
    /* A run's file already begun (its crash row at the next boot) goes
       on in the same file. */
    if ( !dlog_path_of( run_id, r->path, sizeof(r->path) ) )
        snprintf( r->path, sizeof(r->path), "%s/%04d%02d%02d-%d.tsv",
                  test ? DLOG_TEST_DIR : DLOG_DIR,
                  tm != NULL ? URANGE( 0, tm->tm_year + 1900, 9999 ) : 1970,
                  tm != NULL ? URANGE( 1, tm->tm_mon + 1, 12 ) : 1,
                  tm != NULL ? URANGE( 1, tm->tm_mday, 31 ) : 1, run_id );
    r->open = true;
    r->test = test;
    r->capped = false;
    r->id = run_id;
    r->len = 0;
    r->written = 0;
    dlog_prune( test ? DLOG_TEST_DIR : DLOG_DIR );
}

void dungeon_log_finish( int run_id )
{
    DLOG_RUN *r = dlog_find( run_id );

    if ( r == NULL )
        return;
    dlog_flush( r );
    free( r->buf );
    r->buf = NULL;
    r->open = false;
}

void dungeon_log_event( int run_id, const char *kind, const char *fields )
{
    DLOG_RUN *r;
    char clean[DLOG_ROW], row[DLOG_ROW + 96];
    int n;
    size_t i;

    if ( kind == NULL || run_id <= 0 )
        return;
    if ( ( r = dlog_find( run_id ) ) == NULL )
    {
        /* A row for a run never begun (dungeon.c begins every one): the
           host-only folder's file, never the public summary. */
        dungeon_log_begin( run_id, false );
        if ( ( r = dlog_find( run_id ) ) == NULL )
            return;
    }
    /* A field's tab or newline would cut the row. */
    snprintf( clean, sizeof(clean), "%s", fields != NULL ? fields : "" );
    for ( i = 0; clean[i] != '\0'; i++ )
        if ( clean[i] == '\t' || clean[i] == '\n' || clean[i] == '\r' )
            clean[i] = ' ';
    n = snprintf( row, sizeof(row), "%lld\t%.40s\t%s\n", dlog_ms(), kind, clean );
    if ( n <= 0 )
        return;
    if ( (size_t) n >= sizeof(row) )
    {
        n = (int) sizeof(row) - 1;
        row[n - 1] = '\n';
    }
    if ( r->len + (size_t) n > DLOG_BUF )
        dlog_flush( r );
    memcpy( r->buf + r->len, row, (size_t) n );
    r->len += (size_t) n;
    if ( r->len >= DLOG_FLUSH_AT || !strcmp( kind, "floor" ) || !strcmp( kind, "end" ) )
        dlog_flush( r );
}

/* A drop or a gem: who it was for and what it is. */
void dungeon_log_item( int run_id, const char *kind, CHAR_DATA *owner, OBJ_DATA *obj,
                       int source )
{
    dungeon_log_item_with( run_id, kind, owner, obj, source, NULL );
}

/* The same, with the maker's own key=value fields (dungeon_loot.c: the
   aim, the slot, the sockets, the share of the ceiling; a gem's grade and
   whether it was aimed) before name=, which stays last. */
void dungeon_log_item_with( int run_id, const char *kind, CHAR_DATA *owner, OBJ_DATA *obj,
                            int source, const char *extra )
{
    static const char *const sources[] = { "?", "trash", "mini", "vault", "boss" };
    char fields[1024], name[160], score[32];
    double s;
    size_t i;

    if ( obj == NULL )
        return;
    snprintf( name, sizeof(name), "%s", obj->short_descr != NULL ? obj->short_descr : "?" );
    for ( i = 0; name[i] != '\0'; i++ )
        if ( name[i] == '\t' || name[i] == '\n' || name[i] == '\r' )
            name[i] = ' ';
    s = owner != NULL && !IS_NPC(owner) ? dungeon_item_score( obj, owner->class ) : 0.0;
    snprintf( score, sizeof(score), "%ld", (long) ( s * 10.0 ) );
    snprintf( fields, sizeof(fields),
              "vnum=%d source=%s owner=%d class=%s quality=%d level=%d type=%d score10=%s "
              "%s%sname=%s", obj->pIndexData != NULL ? obj->pIndexData->vnum : 0,
              source >= 1 && source <= 4 ? sources[source] : "?",
              owner != NULL && owner->pcdata != NULL ? owner->pcdata->serial : 0,
              owner != NULL && !IS_NPC(owner) && owner->class >= 0 && owner->class < MAX_CLASS
              ? class_table[owner->class].name : "-",
              dungeon_item_quality( obj ), obj->level, obj->item_type, score,
              extra != NULL ? extra : "", extra != NULL && extra[0] != '\0' ? " " : "", name );
    dungeon_log_event( run_id, kind != NULL ? kind : "loot", fields );
}

/* The gear snapshot: every mortal online, by serial (section 4, drift). */
static void dlog_gear_snapshot( void )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *ch = d->original != NULL ? d->original : d->character;
        char fields[512], gear[256];
        double score, part;

        if ( d->connected != CON_PLAYING || ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
        ||   is_staff( ch ) || IS_SET( ch->act, PLR_WIZINVIS ) || ch->pcdata->serial <= 0 )
            continue;
        score = dungeon_gear_score( ch, &part );
        dungeon_gear_fields( ch, gear, sizeof(gear) );
        snprintf( fields, sizeof(fields), "member=%s share=%ld", gear,
                  score > 0.0 ? (long) ( part * 1000.0 / score ) : 0L );
        dungeon_summary_row( "gear", 0, fields );
    }
}

void dungeon_log_tick( void )
{
    int i;

    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( dlog_runs[i].open )
            dlog_flush( &dlog_runs[i] );
    if ( ++dlog_ticks >= DLOG_GEAR_TICKS )
    {
        dlog_ticks = 0;
        dlog_gear_snapshot();
    }
}

/* ================================================== DUNGEON REPORT */

/* The file of a run, in the public folder or test/. */
static bool dlog_path_of( int run_id, char *out, size_t size )
{
    static const char *const dirs[] = { DLOG_DIR, DLOG_TEST_DIR };
    char suffix[32];
    size_t i;

    snprintf( suffix, sizeof(suffix), "-%d.tsv", run_id );
    for ( i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++ )
    {
        DIR *dp = opendir( dirs[i] );
        struct dirent *de;

        if ( dp == NULL )
            continue;
        while ( ( de = readdir( dp ) ) != NULL )
        {
            size_t len = strlen( de->d_name ), sl = strlen( suffix );

            if ( len == 8 + sl && !strcmp( de->d_name + 8, suffix )
            &&   toc_path_join( out, size, dirs[i], "/", de->d_name ) )
            {
                closedir( dp );
                return true;
            }
        }
        closedir( dp );
    }
    return false;
}

/* The value of key= in a row, into out. */
static bool dlog_value( const char *row, const char *key, char *out, size_t size )
{
    size_t kl = strlen( key );
    const char *p = row;

    while ( ( p = strstr( p, key ) ) != NULL )
    {
        if ( ( p == row || p[-1] == ' ' || p[-1] == '\t' ) && p[kl] == '=' )
        {
            size_t n = UMIN( strcspn( p + kl + 1, " \t\n" ), size - 1 );

            /* A bounded copy: an snprintf "%.*s" here reads to gcc as an
             * unbounded directive (-Wformat-truncation=2). */
            memcpy( out, p + kl + 1, n );
            out[n] = '\0';
            return true;
        }
        p += kl;
    }
    out[0] = '\0';
    return false;
}

void dungeon_log_report( CHAR_DATA *ch, char *argument )
{
    static const char *const kinds[] =
        { "run", "floor-gen", "kill", "death", "loot", "gem", "xp", "qp", "xp-cut", "floor",
          "shrine", "band-warning", "end", "error" };
    char arg[MAX_INPUT_LENGTH], path[160], buf[MAX_STRING_LENGTH], line[DLOG_ROW];
    char run_row[DLOG_ROW], end_row[DLOG_ROW], val[64];
    long counts[sizeof(kinds) / sizeof(kinds[0])];
    long xp = 0, qp = 0, quality[6];
    int run_id, i;
    FILE *fp;
    DLOG_RUN *open;

    one_argument( argument, arg );
    if ( !parse_int( arg, 1, INT_MAX, &run_id ) )
    {
        send_to_char( "DUNGEON REPORT <run number>.\n\r", ch );
        return;
    }
    if ( ( open = dlog_find( run_id ) ) != NULL )
        dlog_flush( open );
    if ( !dlog_path_of( run_id, path, sizeof(path) ) || ( fp = fopen( path, "r" ) ) == NULL )
    {
        send_to_char( "No record of that run on this host.\n\r", ch );
        return;
    }
    memset( counts, 0, sizeof(counts) );
    memset( quality, 0, sizeof(quality) );
    run_row[0] = end_row[0] = '\0';
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        char *kind = strchr( line, '\t' ), *fields;
        size_t k;

        if ( kind == NULL )
            continue;
        kind++;
        if ( ( fields = strchr( kind, '\t' ) ) == NULL )
            continue;
        *fields++ = '\0';
        for ( k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++ )
            if ( !strcmp( kind, kinds[k] ) )
                counts[k]++;
        if ( !strcmp( kind, "run" ) )
            snprintf( run_row, sizeof(run_row), "%s", fields );
        else if ( !strcmp( kind, "end" ) )
            snprintf( end_row, sizeof(end_row), "%s", fields );
        else if ( !strcmp( kind, "xp" ) && dlog_value( fields, "xp", val, sizeof(val) ) )
        {
            long n;

            if ( parse_long( val, 0, LONG_MAX / 2, &n ) && xp <= LONG_MAX / 2 )
                xp += n;
        }
        else if ( !strcmp( kind, "qp" ) && dlog_value( fields, "qp", val, sizeof(val) ) )
        {
            long n;

            if ( parse_long( val, 0, LONG_MAX / 2, &n ) && qp <= LONG_MAX / 2 )
                qp += n;
        }
        else if ( !strcmp( kind, "loot" ) && dlog_value( fields, "quality", val, sizeof(val) ) )
        {
            int q;

            if ( parse_int( val, 0, 5, &q ) )
                quality[q]++;
        }
    }
    fclose( fp );
    snprintf( buf, sizeof(buf), "Run #%d (%s):\n\r", run_id, path );
    send_to_char( buf, ch );
    if ( run_row[0] != '\0' )
    {
        snprintf( buf, sizeof(buf), "  start: %.900s", run_row );
        send_to_char( buf, ch );
    }
    if ( end_row[0] != '\0' )
    {
        snprintf( buf, sizeof(buf), "  end:   %.900s", end_row );
        send_to_char( buf, ch );
    }
    toc_strlcpy( buf, "  rows:", sizeof(buf) );
    for ( i = 0; i < (int) ( sizeof(kinds) / sizeof(kinds[0]) ); i++ )
        if ( counts[i] > 0 )
        {
            char part[64];

            snprintf( part, sizeof(part), " %s %ld", kinds[i], counts[i] );
            toc_strlcat( buf, part, sizeof(buf) );
        }
    toc_strlcat( buf, "\n\r", sizeof(buf) );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "  experience %ld, quest points %ld; loot junk %ld common %ld "
              "magic %ld rare %ld epic %ld legendary %ld.\n\r", xp, qp, quality[0], quality[1],
              quality[2], quality[3], quality[4], quality[5] );
    send_to_char( buf, ch );
}

/* ================================================= DUNGEON SIMULATE */

/* A run's seed from its record here, or 0. */
static uint32_t dlog_seed_of( int run_id )
{
    char path[160], line[DLOG_ROW], val[64];
    FILE *fp;
    uint32_t seed = 0;

    if ( dlog_path_of( run_id, path, sizeof(path) ) && ( fp = fopen( path, "r" ) ) != NULL )
    {
        while ( seed == 0 && fgets( line, sizeof(line), fp ) != NULL )
            if ( strstr( line, "\trun\t" ) != NULL && dlog_value( line, "seed", val, sizeof(val) ) )
                seed = (uint32_t) strtoul( val, NULL, 10 );
        fclose( fp );
    }
    if ( seed == 0 && ( fp = fopen( DLOG_SUMMARY, "r" ) ) != NULL )
    {
        char want[32];

        snprintf( want, sizeof(want), "\trun=%d\t", run_id );
        while ( seed == 0 && fgets( line, sizeof(line), fp ) != NULL )
            if ( strstr( line, "\tstart\t" ) != NULL && strstr( line, want ) != NULL
            &&   dlog_value( line, "seed", val, sizeof(val) ) )
                seed = (uint32_t) strtoul( val, NULL, 10 );
        fclose( fp );
    }
    return seed;
}

void dungeon_log_simulate( CHAR_DATA *ch, char *argument )
{
    const DUNGEON_TUNING *tu = dungeon_tuning_now();
    char arg[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    DLAYOUT_PARAMS p;
    DLAYOUT layout;
    uint32_t seed = 0;
    int level = 0, f, n, bonus;

    argument = one_argument( argument, arg );
    if ( !str_cmp( arg, "run" ) )
    {
        argument = one_argument( argument, arg2 );
        if ( !parse_int( arg2, 1, INT_MAX, &n ) || ( seed = dlog_seed_of( n ) ) == 0 )
        {
            send_to_char( "No seed on record for that run.\n\r", ch );
            return;
        }
    }
    else if ( parse_int( arg, 1, INT_MAX, &n ) )
        seed = (uint32_t) n;
    one_argument( argument, arg2 );
    if ( seed == 0 || tu == NULL
    ||   ( arg2[0] != '\0' && !parse_int( arg2, 1, LEVEL_HERO + 8, &level ) ) )
    {
        send_to_char( "DUNGEON SIMULATE <seed> [level], or SIMULATE RUN <number> [level].\n\r", ch );
        return;
    }
    if ( level == 0 )
        level = URANGE( 1, ch->level, LEVEL_HERO + 8 );
    dlayout_params_of( tu, &p );    /* as dungeon_make_floor: shapes and secrets too */
    bonus = dbonus_floor( tu, seed, tu->floors_normal );
    snprintf( buf, sizeof(buf), "Seed %u at level %d, a party of one, under the tuning in force "
              "(no rooms made):\n\r", seed, level );
    send_to_char( buf, ch );
    for ( f = 0; f < tu->floors_normal && f < DUNGEON_MAX_FLOORS; f++ )
    {
        bool last = f == tu->floors_normal - 1;

        if ( !dlayout_generate( &layout, seed, f, last, &p ) || !dlayout_reachable( &layout ) )
        {
            snprintf( buf, sizeof(buf), "  floor %d: could not be laid out.\n\r", f + 1 );
            send_to_char( buf, ch );
            continue;
        }
        /* The floor's healing room, as dungeon_make_floor marks it (Dec 5,
           2026): it is part of the layout's hash. */
        {
            int h = dheal_pick( &layout, seed, f );

            if ( h >= 0 )
                layout.room[h].feature = DFEAT_HEALING;
        }
        snprintf( buf, sizeof(buf), "  floor %d: %d rooms on %dx%d, %d loops, %d vaults, %d shrines, "
                  "%d traps, about %d foes; layout %08x%s\n\r", f + 1, layout.count, layout.width,
                  layout.height, layout.loops, layout.vaults, layout.shrines, layout.traps,
                  (int) ( tu->trash_per_room * layout.count + 0.5 ), dlayout_hash( &layout ),
                  last ? " (the boss)" : "" );
        send_to_char( buf, ch );
        /* Dec 2026: its shape, secret rooms, modifier (as the seed rolls
           it; staff's DUNGEON MODIFIER and a test world's switch aside) and
           side passage. */
        snprintf( buf, sizeof(buf), "    shape %s, %d secret room%s, modifier %s%s\n\r",
                  dshape_key( layout.shape ), layout.secrets, layout.secrets == 1 ? "" : "s",
                  dmod_key( dmod_roll( tu, seed, f, false ) ),
                  f == bonus ? ", a side passage to a vault level" : "" );
        send_to_char( buf, ch );
    }
    snprintf( buf, sizeof(buf), "  hit points at level %d: foe %ld, guardian %ld, boss %ld (before "
              "gear scaling, up to +%d%%).\n\r", level,
              (long) ( (double) dummy_typical_hp( level ) * tu->hp_trash
                       * dscale_level_taper( level, DROLE_TRASH ) ),
              (long) ( (double) dummy_typical_hp( level ) * tu->hp_mini
                       * dscale_level_taper( level, DROLE_MINI ) ),
              (long) ( (double) dummy_typical_hp( level ) * tu->hp_boss
                       * dscale_level_taper( level, DROLE_BOSS ) ), (int) ( tu->gs_hp * 100.0 + 0.5 ) );
    send_to_char( buf, ch );
}
