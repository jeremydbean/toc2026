/*
 * dungeon_autotune.c -- the nightly auto-balancer's game side, phase 4
 * (wiki/dungeon-design.md, sections 9 and 12; AGENTS.md, "Dungeons phase
 * 4: auto-balancer (off)").
 *
 * The balancing itself is tools/dungeon_report.py --autotune, run each
 * night by toc-dungeon-autotune.timer as the toc user. It does nothing at
 * all while this file's switch is OFF, and OFF is the default: no file
 * area/dungeon_autotune.txt, or one that does not start with "on".
 *
 * When ON, the tool may write area/dungeon/tuning.live.dat (never
 * tuning.dat), checked first by this file's dungeon_tune_check_files
 * (`merc --dungeon-tune-check`, the game's own parser and validator). It
 * stamps the file with "# autotune <stamp>" and one "# autotune-why
 * <key> <old> -> <new>: <reason>" line a change. Here:
 *
 *   - each tick, while ON, a tuning.live.dat whose stamp has not been
 *     announced is reloaded as DUNGEON RELOAD does (dungeon.c's
 *     dungeon_tuning_autoload: never over an unsaved TUNE experiment,
 *     which a reload would drop -- held, and said once, until it is saved
 *     or reset), and each reason goes to WIZINFO;
 *   - a staff RELOAD that loads such a file names its reasons too, ON or
 *     OFF;
 *   - DUNGEON AUTOTUNE ON|OFF (trust 65) and STATUS (SHOW).
 *
 * The switch file also keeps the last stamp announced, so a reboot does
 * not say the same change twice. It is runtime state like
 * dungeon_switch.txt: in toc-state-sync's STATE_FILES, never deployed over.
 *
 * Writes are coordinated (post-fix audit 2, 2026-12-04: the tool could
 * replace tuning.live.dat after staff turned it OFF or saved tuning while
 * its check ran). Everyone who writes tuning.live.dat or turns the switch
 * takes an exclusive flock(2) on the area/dungeon directory itself (no
 * new runtime file for the deploy and state lists to know):
 * dungeon_tune_lock below, for TUNE SAVE/RESET and AUTOTUNE ON/OFF, and
 * the tool around its commit only. Under the lock the tool reads the
 * switch and tuning.live.dat again and refuses (exit 5, a
 * `result=conflict` row) if the switch is no longer on or the file is
 * not the one it measured. The game never waits more than half a second
 * for it; a busy lock refuses the staff command with "try again".
 */

/* flock, nanosleep and open under the strict C17 builds; macOS hides
   flock (sys/file.h) under _POSIX_C_SOURCE without its full set (as
   update.c does). Before any header. */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif

#include <sys/types.h>
#include <sys/file.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_autotune.h"
#include "dungeon_renown.h"   /* renown: its tuning rows are checked too */
#include "dungeon_events.h"     /* dungeon events: their rows checked too */

#define AUTOTUNE_FILE       "../area/dungeon_autotune.txt"
#define AUTOTUNE_OVERRIDES  "../area/dungeon/tuning.live.dat"
#define AUTOTUNE_STAMP      32
#define AUTOTUNE_WHY_MAX    12
#define AUTOTUNE_WHY_LEN    240
#define AUTOTUNE_FILE_MAX   ( 1L << 20 )
#define AUTOTUNE_LOCK_DIR   "../area/dungeon"
#define AUTOTUNE_LOCK_TRIES 20          /* 25 ms apart: half a second */

typedef struct autotune_note
{
    char stamp[AUTOTUNE_STAMP];
    char version[AUTOTUNE_STAMP];
    int  nwhy;
    char why[AUTOTUNE_WHY_MAX][AUTOTUNE_WHY_LEN];
} AUTOTUNE_NOTE;

static bool   at_loaded;
static bool   at_on;
static char   at_announced[AUTOTUNE_STAMP];     /* the last stamp named on WIZINFO */
static char   at_held[AUTOTUNE_STAMP];          /* waiting on a TUNE experiment */

/* A whole file, at most `limit` bytes, NUL-ended; NULL if missing,
   unreadable or longer. */
static char *at_read_file( const char *path, long limit )
{
    FILE *fp = fopen( path, "rb" );
    char *buf;
    size_t len, cap = 4096;

    if ( fp == NULL )
        return NULL;
    /* Grown as it is read: /dev/stdin (the tool's check) has no size. */
    if ( ( buf = malloc( cap + 1 ) ) == NULL )
    {
        fclose( fp );
        return NULL;
    }
    len = 0;
    for ( ;; )
    {
        size_t got = fread( buf + len, 1, cap - len, fp );

        len += got;
        if ( len < cap )
            break;
        if ( cap >= (size_t) limit )
        {
            len = cap + 1;      /* too long */
            break;
        }
        {
            size_t grown = cap * 2 < (size_t) limit ? cap * 2 : (size_t) limit;
            char *more = realloc( buf, grown + 1 );

            if ( more == NULL )
            {
                len = cap + 1;
                break;
            }
            buf = more;
            cap = grown;
        }
    }
    if ( ferror( fp ) || len > cap )
    {
        fclose( fp );
        free( buf );
        return NULL;
    }
    fclose( fp );
    buf[len] = '\0';
    return buf;
}

/* One word of letters, digits, '.', '-' and '_', copied into out. */
static void at_word( const char *s, char *out, size_t size )
{
    size_t n = 0;

    while ( *s == ' ' || *s == '\t' )
        s++;
    while ( n + 1 < size && ( ( *s >= '0' && *s <= '9' ) || ( *s >= 'a' && *s <= 'z' )
                          ||  ( *s >= 'A' && *s <= 'Z' ) || *s == '.' || *s == '-' || *s == '_' ) )
        out[n++] = *s++;
    out[n] = '\0';
}

/* ============================================================ the lock */

/* The tuning writers' lock: an exclusive flock on area/dungeon, which the
   nightly tool (tools/dungeon_report.py, autotune_commit) takes around its
   re-check and rename. False only when it stayed busy; *fd is -1 when no
   lock could be taken at all (no flock on this file system), and the
   write goes on, the tool's re-check still standing. */
bool dungeon_tune_lock( int *fd )
{
    int i;

    *fd = open( AUTOTUNE_LOCK_DIR, O_RDONLY );
    if ( *fd < 0 )
        return true;
    for ( i = 0; i < AUTOTUNE_LOCK_TRIES; i++ )
    {
        struct timespec pause;

        if ( flock( *fd, LOCK_EX | LOCK_NB ) == 0 )
            return true;
        if ( errno != EWOULDBLOCK && errno != EAGAIN && errno != EINTR )
        {
            close( *fd );
            *fd = -1;
            return true;
        }
        pause.tv_sec = 0;
        pause.tv_nsec = 25L * 1000L * 1000L;
        nanosleep( &pause, NULL );
    }
    close( *fd );
    *fd = -1;
    return false;
}

void dungeon_tune_unlock( int fd )
{
    if ( fd < 0 )
        return;
    flock( fd, LOCK_UN );
    close( fd );
}

/* ============================================================ the switch */

static void at_load( void )
{
    char *text, *line;

    if ( at_loaded )
        return;
    at_loaded = true;
    at_on = false;
    at_announced[0] = '\0';
    if ( ( text = at_read_file( AUTOTUNE_FILE, 4096 ) ) == NULL )
        return;
    /* OFF unless the first word is "on". */
    at_on = !strncmp( text, "on", 2 ) && ( text[2] == '\n' || text[2] == '\0'
                                        || text[2] == ' ' || text[2] == '\r' );
    for ( line = text; line != NULL && *line != '\0'; )
    {
        char *next = strchr( line, '\n' );

        if ( !strncmp( line, "announced ", 10 ) )
            at_word( line + 10, at_announced, sizeof(at_announced) );
        line = next != NULL ? next + 1 : NULL;
    }
    free( text );
}

static bool at_save( void )
{
    FILE *fp = fopen( AUTOTUNE_FILE ".tmp", "w" );
    bool ok;

    if ( fp == NULL )
    {
        bug( "dungeon autotune: cannot write " AUTOTUNE_FILE, 0 );
        return false;
    }
    fprintf( fp, "%s\n", at_on ? "on" : "off" );
    if ( at_announced[0] != '\0' )
        fprintf( fp, "announced %s\n", at_announced );
    ok = fclose( fp ) == 0;
    if ( !ok || rename( AUTOTUNE_FILE ".tmp", AUTOTUNE_FILE ) != 0 )
    {
        remove( AUTOTUNE_FILE ".tmp" );
        bug( "dungeon autotune: cannot replace " AUTOTUNE_FILE, 0 );
        return false;
    }
    return true;
}

/* ======================================================= the tool's note */

/* The stamp, version and reasons of an overrides file the tool wrote;
   false when there is no file or it has no stamp (TUNE SAVE's own). */
static bool at_read_note( AUTOTUNE_NOTE *note )
{
    char *text = at_read_file( AUTOTUNE_OVERRIDES, AUTOTUNE_FILE_MAX );
    char *line;

    memset( note, 0, sizeof(*note) );
    if ( text == NULL )
        return false;
    for ( line = text; line != NULL && *line != '\0'; )
    {
        char *next = strchr( line, '\n' );
        size_t len = next != NULL ? (size_t) ( next - line ) : strlen( line );

        if ( len > 0 && line[len - 1] == '\r' )
            len--;
        if ( !strncmp( line, "# autotune-why ", 15 ) && len > 15 )
        {
            if ( note->nwhy < AUTOTUNE_WHY_MAX )
            {
                size_t n = len - 15 < AUTOTUNE_WHY_LEN - 1 ? len - 15 : AUTOTUNE_WHY_LEN - 1;
                size_t i;

                memcpy( note->why[note->nwhy], line + 15, n );
                note->why[note->nwhy][n] = '\0';
                /* Plain text for the channel: no colour codes. */
                for ( i = 0; i < n; i++ )
                    if ( note->why[note->nwhy][i] == '{' || (unsigned char) note->why[note->nwhy][i] < 32 )
                        note->why[note->nwhy][i] = ' ';
                note->nwhy++;
            }
        }
        else if ( !strncmp( line, "# autotune ", 11 ) && note->stamp[0] == '\0' )
            at_word( line + 11, note->stamp, sizeof(note->stamp) );
        else if ( !strncmp( line, "version ", 8 ) )
            at_word( line + 8, note->version, sizeof(note->version) );
        line = next != NULL ? next + 1 : NULL;
    }
    free( text );
    return note->stamp[0] != '\0';
}

/* Each reason on WIZINFO, the stamp marked announced and saved. */
static void at_announce( const AUTOTUNE_NOTE *note, const char *how, const char *changed,
                         const char *via )
{
    char buf[MAX_STRING_LENGTH], fields[1400];
    int i;

    snprintf( buf, sizeof(buf), "Dungeon auto-balancer: tuning.live.dat version %s %s; "
              "changed: %.300s.", note->version[0] != '\0' ? note->version : "?", how, changed );
    wizinfo( buf, LEVEL_IMMORTAL );
    for ( i = 0; i < note->nwhy; i++ )
    {
        snprintf( buf, sizeof(buf), "Dungeon auto-balancer: %s", note->why[i] );
        wizinfo( buf, LEVEL_IMMORTAL );
    }
    snprintf( fields, sizeof(fields), "who=game result=loaded stamp=%s version=%s how=%s "
              "changed=%.900s", note->stamp, note->version[0] != '\0' ? note->version : "?",
              via, changed );
    dungeon_summary_row( "autotune", 0, fields );
    snprintf( at_announced, sizeof(at_announced), "%s", note->stamp );
    at_held[0] = '\0';
    at_save();
}

/* "version 9, hash 1234abcd; changed: role.dmg" -> "role.dmg". */
static const char *at_changed( const char *why )
{
    const char *c = strstr( why, "changed: " );

    return c != NULL ? c + 9 : why;
}

/* ================================================================ hooks */

void dungeon_autotune_update( void )
{
    AUTOTUNE_NOTE note;
    char why[1024], buf[MAX_STRING_LENGTH], fields[1200];
    int done;

    at_load();
    /* A few hundred bytes read once a tick, only while ON. */
    if ( !at_on || !at_read_note( &note ) || !strcmp( note.stamp, at_announced ) )
        return;
    done = dungeon_tuning_autoload( why, sizeof(why) );
    if ( done > 0 )
    {
        at_announce( &note, "loaded at the tick", at_changed( why ), "tick" );
        return;
    }
    if ( done < 0 )
    {
        /* Said once a stamp; tried again each tick. */
        if ( strcmp( at_held, note.stamp ) )
        {
            snprintf( at_held, sizeof(at_held), "%s", note.stamp );
            snprintf( buf, sizeof(buf), "Dungeon auto-balancer: tuning.live.dat version %s "
                      "waits: %s (TUNE SAVE or TUNE RESET, then it loads).",
                      note.version[0] != '\0' ? note.version : "?", why );
            wizinfo( buf, LEVEL_IMMORTAL );
        }
        return;
    }
    snprintf( buf, sizeof(buf), "Dungeon auto-balancer: tuning.live.dat version %s refused, "
              "the old table kept: %.300s.", note.version[0] != '\0' ? note.version : "?", why );
    wizinfo( buf, LEVEL_IMMORTAL );
    snprintf( fields, sizeof(fields), "who=game result=refused stamp=%s why=%.900s", note.stamp,
              why );
    dungeon_summary_row( "autotune", 0, fields );
    /* Not tried again: the next night's run, or staff, settles it. */
    snprintf( at_announced, sizeof(at_announced), "%s", note.stamp );
    at_held[0] = '\0';
    at_save();
}

void dungeon_autotune_reloaded( CHAR_DATA *ch )
{
    AUTOTUNE_NOTE note;
    char how[160];

    at_load();
    if ( !at_read_note( &note ) || !strcmp( note.stamp, at_announced ) )
        return;
    snprintf( how, sizeof(how), "loaded by %s's RELOAD", ch != NULL ? ch->name : "a" );
    at_announce( &note, how, "as RELOAD said", "reload" );
}

void dungeon_autotune_command( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], fields[64];
    AUTOTUNE_NOTE note;
    int i;

    at_load();
    one_argument( argument, arg );
    if ( !str_cmp( arg, "on" ) || !str_cmp( arg, "off" ) )
    {
        int lock;

        if ( get_trust( ch ) < L5 )
        {
            send_to_char( "The auto-balancer's switch wants trust 65.\n\r", ch );
            return;
        }
        /* Under the tuning lock: a nightly run past its check sees OFF
           when it commits, or has committed before this. */
        if ( !dungeon_tune_lock( &lock ) )
        {
            send_to_char( "The auto-balancer is writing tuning.live.dat this moment; nothing "
                          "changed.  Try again.\n\r", ch );
            return;
        }
        at_on = !str_cmp( arg, "on" );
        at_held[0] = '\0';
        if ( !at_save() )
            send_to_char( "Could not write area/dungeon_autotune.txt: it holds until the "
                          "next reboot only.\n\r", ch );
        dungeon_tune_unlock( lock );
        snprintf( buf, sizeof(buf), "The dungeon auto-balancer is %s.\n\r",
                  at_on ? "ON: the nightly run may move its few keys"
                        : "OFF: the nightly run does nothing" );
        send_to_char( buf, ch );
        snprintf( buf, sizeof(buf), "Dungeon auto-balancer turned %s by %s.", at_on ? "ON" : "OFF",
                  ch->name );
        wizinfo( buf, LEVEL_IMMORTAL );
        snprintf( fields, sizeof(fields), "who=staff on=%d", at_on ? 1 : 0 );
        dungeon_summary_row( "autotune", 0, fields );
        return;
    }
    if ( arg[0] != '\0' && str_cmp( arg, "status" ) && str_cmp( arg, "show" ) )
    {
        send_to_char( "DUNGEON AUTOTUNE [ON|OFF|STATUS].\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf),
              "The dungeon auto-balancer is %s (area/dungeon_autotune.txt).\n\r"
              "Each night (toc-dungeon-autotune.timer) it may move xp.run.levels, xp.run.hero,\n\r"
              "role.hp, role.dmg and the rare/epic/legendary weights of loot.trash, tier.mini\n\r"
              "and tier.boss: at most 5%% a night, within fixed limits, only with 30 runs\n\r"
              "under the tuning in force behind a measure, and only into tuning.live.dat.\n\r",
              at_on ? "ON" : "OFF" );
    send_to_char( buf, ch );
    if ( !at_read_note( &note ) )
    {
        send_to_char( "tuning.live.dat holds no change of its.\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf), "Its last change, tuning.live.dat version %s (stamp %s), %s:\n\r",
              note.version[0] != '\0' ? note.version : "?", note.stamp,
              !strcmp( note.stamp, at_announced ) ? "loaded"
              : at_held[0] != '\0' ? "waiting on a TUNE experiment" : "not loaded yet" );
    send_to_char( buf, ch );
    for ( i = 0; i < note.nwhy; i++ )
    {
        snprintf( buf, sizeof(buf), "  %s\n\r", note.why[i] );
        send_to_char( buf, ch );
    }
}

/* ======================================= merc --dungeon-tune-check */

bool dungeon_tune_check_files( const char *defaults_path, const char *overrides_path )
{
    DTUNE_TABLE *defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *overrides = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *eff = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char err[256] = "", dropped[512] = "";
    char *dtext = NULL, *otext = NULL;
    bool ok = false;

    if ( defaults == NULL || overrides == NULL || eff == NULL )
        snprintf( err, sizeof(err), "out of memory" );
    else if ( ( dtext = at_read_file( defaults_path, AUTOTUNE_FILE_MAX ) ) == NULL )
        snprintf( err, sizeof(err), "cannot read the defaults (%.180s)", defaults_path );
    else if ( ( otext = at_read_file( overrides_path, AUTOTUNE_FILE_MAX ) ) == NULL )
        snprintf( err, sizeof(err), "cannot read the overrides (%.180s)", overrides_path );
    else if ( !dtune_parse( defaults, dtext, err, sizeof(err) ) )
    {
        char tmp[256];

        snprintf( tmp, sizeof(tmp), "tuning.dat: %.200s", err );
        snprintf( err, sizeof(err), "%s", tmp );
    }
    else if ( !dtune_parse( overrides, otext, err, sizeof(err) ) )
    {
        char tmp[256];

        snprintf( tmp, sizeof(tmp), "tuning.live.dat: %.200s", err );
        snprintf( err, sizeof(err), "%s", tmp );
    }
    else
    {
        dtune_layer( eff, defaults, overrides, dropped, sizeof(dropped) );
        ok = dtune_validate( eff, &tu, err, sizeof(err) )
          && dungeon_renown_validate( eff, err, sizeof(err) )   /* renown */
          && dungeon_events_tune_check( eff, err, sizeof(err) );
    }
    if ( ok )
    {
        printf( "ok %s %08x\n", overrides->version, dtune_hash( eff ) );
        if ( dropped[0] != '\0' )
            printf( "dropped %s\n", dropped );
    }
    else
        fprintf( stderr, "refused: %s\n", err );
    free( dtext );
    free( otext );
    free( defaults );
    free( overrides );
    free( eff );
    return ok;
}
