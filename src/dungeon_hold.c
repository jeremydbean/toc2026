/*
 * dungeon_hold.c -- no new dungeon run while a deploy waits (AGENTS.md,
 * "Deploys wait for dungeon runs"; owner, 2026-12-02, after a level-54
 * run was cut off at floor 4 by a deploy restart).
 *
 * toc-auto-deploy does not restart the game while the journal
 * (area/dungeon_runs.txt) shows a run open; it writes
 * area/deploy_pending.txt instead and looks again ten minutes later, for
 * three hours at most. While the marker is there no run starts and nobody
 * joins one, so the open runs end and the update goes out. The file's
 * content is the deployer's; only its presence counts here. It is checked
 * when somebody asks, never on a pulse: a stat() per START or JOIN.
 *
 * The deployer rewrites the marker every ten minutes while it waits and
 * removes it on every other way out, so one older than an hour is a
 * deployer that died mid-wait: it is ignored rather than closing the
 * dungeons for good. Wall-clock time, not current_time, which the test
 * clock moves: the file's time is the wall clock's.
 *
 * The barrier (post-fix audit 2, Dec 4 2026). The marker check alone
 * raced the deployer: a START could find no marker, the deployer then
 * write it and count the journal (no runs), and only then the START write
 * its run there -- a run the deploy cut off. So both sides take an
 * flock(2) on area/deploy_pending.lock: the deployer around writing the
 * marker and counting the journal, the game around the marker check and
 * the START or JOIN that journals the run (dungeon_hold_refuses, then
 * dungeon_hold_release once the command is done). The game never waits:
 * a lock it cannot have at once is a deployer between its two steps, and
 * the START is refused as if the marker were already there. A lock file
 * that cannot be opened at all is logged and the marker alone decides, as
 * before, rather than closing the dungeons for good.
 */
/* flock() and LOCK_EX/LOCK_NB (sys/file.h): glibc under -std=c17 shows
   them only with _DEFAULT_SOURCE; macOS hides them under _POSIX_C_SOURCE
   unless asked for its full set (update.c does the same). */
#define _DEFAULT_SOURCE
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "merc.h"
#include "dungeon_hold.h"

/* The game runs in area/, as the journal's path assumes. */
#define DEPLOY_PENDING_FILE "../area/deploy_pending.txt"
#define DEPLOY_PENDING_LOCK "../area/deploy_pending.lock"
#define DEPLOY_PENDING_STALE 3600L     /* seconds */

static const char dungeon_hold_refusal[] =
    "The dungeons close briefly for an update -- try again in a few minutes.\n\r";

/* The barrier's descriptor while a START or JOIN holds it, else -1. */
static int dungeon_hold_fd = -1;
/* Told once per boot that the lock file cannot be used, not every START. */
static bool dungeon_hold_lock_logged = false;

bool dungeon_hold_pending( void )
{
    struct stat st;

    if ( stat( DEPLOY_PENDING_FILE, &st ) != 0 )
        return false;
    return (long) ( time( NULL ) - st.st_mtime ) < DEPLOY_PENDING_STALE;
}

void dungeon_hold_release( void )
{
    if ( dungeon_hold_fd < 0 )
        return;
    flock( dungeon_hold_fd, LOCK_UN );
    close( dungeon_hold_fd );
    dungeon_hold_fd = -1;
}

static void dungeon_hold_lock_trouble( const char *what )
{
    char buf[MAX_STRING_LENGTH];

    if ( dungeon_hold_lock_logged )
        return;
    dungeon_hold_lock_logged = true;
    snprintf( buf, sizeof(buf), "dungeon_hold: %s " DEPLOY_PENDING_LOCK " (%s); the deploy "
              "marker alone holds new runs", what, strerror( errno ) );
    log_string( buf );
}

/* The barrier, without waiting: 1 held, 0 busy (a deployer between its
   marker and its count), -1 unusable (the marker alone decides). */
static int dungeon_hold_lock( void )
{
    int fd;

    dungeon_hold_release();         /* a caller that forgot: never two */
    fd = open( DEPLOY_PENDING_LOCK, O_RDONLY | O_CREAT | O_NOCTTY, 0644 );
    if ( fd < 0 )
    {
        dungeon_hold_lock_trouble( "cannot open" );
        return -1;
    }
    fcntl( fd, F_SETFD, FD_CLOEXEC );
    if ( flock( fd, LOCK_EX | LOCK_NB ) != 0 )
    {
        int busy = errno == EWOULDBLOCK || errno == EAGAIN;

        if ( !busy )
            dungeon_hold_lock_trouble( "cannot lock" );
        close( fd );
        return busy ? 0 : -1;
    }
    dungeon_hold_fd = fd;
    return 1;
}

bool dungeon_hold_refuses( CHAR_DATA *ch )
{
    if ( dungeon_hold_lock() == 0 || dungeon_hold_pending() )
    {
        dungeon_hold_release();
        send_to_char( dungeon_hold_refusal, ch );
        return true;
    }
    return false;
}
