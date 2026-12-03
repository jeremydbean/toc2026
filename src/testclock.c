/***************************************************************************
 * TESTCLOCK: game time moved on by the test, not by the wall clock.        *
 *                                                                          *
 * The live tests (tests/live_mud.py) play real servers, and what counts    *
 * in rounds or ticks -- Hamstring wearing off, Renewal mending, a corpse   *
 * rotting, WIMPY firing -- used to be waited for in real time. On a loaded *
 * CI runner a round comes late, and a test that waited 40 seconds for one  *
 * failed (CI, 2026-12-01). Here the test says how much time passes:        *
 *                                                                          *
 *   TESTCLOCK ROUND [n]   n combat rounds: violence_update, which counts   *
 *                         the round effects down (abilities_round.c)       *
 *   TESTCLOCK TICK [n]    n ticks: update_handler's tick path (weather,    *
 *                         characters, objects, room affects, components)   *
 *   TESTCLOCK PULSE [n]   n whole pulses of update_handler                 *
 *   TESTCLOCK AGGR [n]    n aggression passes (aggr_update, hate_update)   *
 *                         and nothing else                                 *
 *   TESTCLOCK FREEZE      every game-driven update -- rounds, ticks, area  *
 *                         resets, rooms, mobiles (spec_funs, scavenging,   *
 *                         wandering), aggression, hunting, disasters,      *
 *                         death traps, the event boss -- comes only from   *
 *                         TESTCLOCK, and the wall clock's pulses do not    *
 *                         count towards them. PULSE runs them all as the   *
 *                         loop does; frozen, a ROUND first runs a round's  *
 *                         worth of the world's pulses (PULSE_VIOLENCE) and *
 *                         a TICK a tick's worth (update_world_pulse). Lag, *
 *                         walking and the once-a-second bookkeeping still  *
 *                         run on the wall clock.                           *
 *   TESTCLOCK THAW        and from the wall clock again                    *
 *   TESTCLOCK             which of the two it is                           *
 *                                                                          *
 * Each runs the very functions the main loop runs (update_round and        *
 * update_tick in update.c, which update_handler calls too), synchronously, *
 * before the reply, so "Test clock: ran ..." comes after everything those  *
 * rounds said.                                                             *
 *                                                                          *
 * It exists only in a server started with TOC_TEST_CLOCK=1 (or =freeze, to *
 * start frozen). Anywhere else TESTCLOCK is no command at all: it is not   *
 * in the command table, so no list shows it, and typing it is "Huh?". No   *
 * start script, unit or deploy sets the variable, and                      *
 * tests/test_test_clock.py fails if one ever does. Every use is logged.    *
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "numparse.h"
#include "testclock.h"

/* -1 not read yet, 0 off, 1 on. */
static int clock_mode = -1;
static bool clock_frozen = FALSE;
/* TESTCLOCK is moving time now: freeze does not hold what it runs, and
   it is never entered twice. */
static bool clock_driving = FALSE;

static bool testclock_enabled( void )
{
    if ( clock_mode < 0 )
    {
        const char *env = getenv( "TOC_TEST_CLOCK" );

        clock_mode = 0;
        if ( env != NULL && ( !strcmp( env, "1" ) || !strcmp( env, "freeze" ) ) )
        {
            clock_mode = 1;
            clock_frozen = !strcmp( env, "freeze" );
            log_string( clock_frozen
                ? "TESTCLOCK: test clock on, frozen (TOC_TEST_CLOCK=freeze)"
                : "TESTCLOCK: test clock on (TOC_TEST_CLOCK=1)" );
        }
    }
    return clock_mode == 1;
}

bool testclock_frozen( void )
{
    return testclock_enabled() && clock_frozen && !clock_driving;
}

/* Whether ch is still a character in the world after the updates ran. */
static bool still_here( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *vch;

    FOR_EACH_CHARACTER( iter, vch )
        if ( vch == ch )
            return TRUE;
    return FALSE;
}

bool testclock_command( CHAR_DATA *ch, const char *command, const char *argument )
{
    char what[MAX_INPUT_LENGTH];
    char count[MAX_INPUT_LENGTH];
    char line[MAX_STRING_LENGTH];
    const char *unit;
    int n = 1, i, limit, w, world;

    if ( !testclock_enabled() || str_cmp( command, "testclock" )
    ||   ch == NULL || IS_NPC( ch ) || get_trust( ch ) < IMPLEMENTOR )
        return FALSE;

    {
        char copy[MAX_INPUT_LENGTH];
        char *rest;

        toc_strlcpy( copy, argument, sizeof(copy) );
        rest = one_argument( copy, what );
        one_argument( rest, count );
    }

    snprintf( line, sizeof(line), "TESTCLOCK: %s: %s", ch->name, argument );
    log_string( line );

    if ( clock_driving || update_handler_active() )
    {
        send_to_char( "Test clock: refused, time is already moving.\n\r", ch );
        return TRUE;
    }

    if ( what[0] == '\0' )
    {
        send_to_char( clock_frozen ? "Test clock: frozen.\n\r"
                                   : "Test clock: running.\n\r", ch );
        return TRUE;
    }
    if ( !str_cmp( what, "freeze" ) || !str_cmp( what, "thaw" ) )
    {
        clock_frozen = !str_cmp( what, "freeze" );
        send_to_char( clock_frozen ? "Test clock: frozen.\n\r"
                                   : "Test clock: running.\n\r", ch );
        return TRUE;
    }

    if ( !str_cmp( what, "round" ) || !str_cmp( what, "rounds" ) )
        unit = "round", limit = 1000;
    else if ( !str_cmp( what, "tick" ) || !str_cmp( what, "ticks" ) )
        unit = "tick", limit = 100;
    else if ( !str_cmp( what, "pulse" ) || !str_cmp( what, "pulses" ) )
        unit = "pulse", limit = 10000;
    else if ( !str_cmp( what, "aggr" ) )
        unit = "aggr", limit = 1000;
    else
    {
        send_to_char( "Syntax: TESTCLOCK ROUND|TICK|PULSE|AGGR [n], FREEZE or THAW.\n\r", ch );
        return TRUE;
    }
    if ( count[0] != '\0' && !parse_int( count, 1, limit, &n ) )
    {
        snprintf( line, sizeof(line), "Test clock: a count is 1 to %d.\n\r", limit );
        send_to_char( line, ch );
        return TRUE;
    }

    /* Frozen, a round or a tick is that much time for the world too: its
       pulses run first, in update_handler's order, then the round or the
       tick. Running, the wall clock already moves the world. */
    world = 0;
    if ( clock_frozen && unit[0] == 'r' )
        world = PULSE_VIOLENCE;
    else if ( clock_frozen && unit[0] == 't' )
        world = update_tick_pulses( );

    clock_driving = TRUE;
    for ( i = 0; i < n; i++ )
    {
        for ( w = 0; w < world; w++ )
            update_world_pulse( );
        if ( unit[0] == 'r' )
            update_round( );
        else if ( unit[0] == 't' )
            update_tick( );
        else if ( unit[0] == 'a' )
            update_aggr_pass( );
        else
            update_handler( );
    }
    clock_driving = FALSE;
    playlog_phase_enter( "game loop" );

    /* Whatever those rounds did, the one who asked is told, if they are
       still here to be told. */
    if ( still_here( ch ) )
    {
        snprintf( line, sizeof(line), "Test clock: ran %d %s%s.\n\r",
                  n, unit, n == 1 || unit[0] == 'a' ? "" : "s" );
        send_to_char( line, ch );
    }
    return TRUE;
}
