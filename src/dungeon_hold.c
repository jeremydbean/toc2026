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
 */
#include <sys/types.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "dungeon_hold.h"

/* The game runs in area/, as the journal's path assumes. */
#define DEPLOY_PENDING_FILE "../area/deploy_pending.txt"
#define DEPLOY_PENDING_STALE 3600L     /* seconds */

bool dungeon_hold_pending( void )
{
    struct stat st;

    if ( stat( DEPLOY_PENDING_FILE, &st ) != 0 )
        return false;
    return (long) ( time( NULL ) - st.st_mtime ) < DEPLOY_PENDING_STALE;
}

bool dungeon_hold_refuses( CHAR_DATA *ch )
{
    if ( !dungeon_hold_pending() )
        return false;
    send_to_char( "The dungeons close briefly for an update -- try again in a few minutes.\n\r",
                  ch );
    return true;
}
