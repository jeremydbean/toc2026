/*
 * dungeon_hold.h -- no new dungeon run while a deploy waits (AGENTS.md,
 * "Deploys wait for dungeon runs").
 *
 * toc-auto-deploy holds a deploy while a run is open and, meanwhile,
 * writes area/deploy_pending.txt; while that file is there DUNGEON START
 * and DUNGEON JOIN are refused, so the open runs drain. Runs already open
 * go on, RETURN included; staff START TEST is never held.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_HOLD_H
#define DUNGEON_HOLD_H

/* Whether a deploy is waiting: one stat() of the marker, made only when
   somebody asks to start or join a run. */
bool dungeon_hold_pending ( void );
/* True, after telling ch why, when a new run (or a place in one) must
   wait for the deploy; dungeon.c's START and JOIN call it. */
bool dungeon_hold_refuses ( CHAR_DATA *ch );

#endif /* DUNGEON_HOLD_H */
