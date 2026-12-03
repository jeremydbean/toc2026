/*
 * The test clock (testclock.c): TESTCLOCK moves game time on by exact
 * rounds, pulses or ticks, for the live tests. It exists only in a server
 * started with TOC_TEST_CLOCK in its environment; anywhere else the word
 * is unknown. Nothing here may be used by the game for anything else.
 */
#ifndef TESTCLOCK_H
#define TESTCLOCK_H

#include <stdbool.h>

/* TESTCLOCK typed by ch: true when it was the test clock's to answer.
   False -- the interpreter carries on and answers "Huh?" -- when the
   clock is off, the word is not exactly TESTCLOCK, or ch may not use it. */
bool testclock_command( CHAR_DATA *ch, const char *command, const char *argument );

/* Whether update_handler is to leave every game-driven update (rounds,
   ticks, area resets, rooms, mobiles, aggression, hunting, disasters,
   death traps, the event boss) to the test clock (TOC_TEST_CLOCK=freeze,
   or TESTCLOCK FREEZE). Always false in a server without the clock, and
   while TESTCLOCK itself runs. */
bool testclock_frozen( void );

/* update.c: one combat round and one tick, exactly as update_handler
   runs them, and whether update_handler is running now. */
void update_round( void );
void update_tick( void );
bool update_handler_active( void );

/* update.c: one pulse of the world's own counters only (rooms, mobiles,
   disasters, hunting, aggression, death traps, the event boss), and how
   many pulses a tick lasts. For TESTCLOCK ROUND and TICK on a frozen
   clock. */
void update_world_pulse( void );
int update_tick_pulses( void );

/* update.c: one aggression pass (aggr_update, hate_update), as the world's
   pulse runs it every PULSE_AGGR. For TESTCLOCK AGGR. */
void update_aggr_pass( void );

#endif
