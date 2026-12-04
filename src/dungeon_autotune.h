/*
 * dungeon_autotune.h -- the nightly auto-balancer's game side, phase 4
 * (wiki/dungeon-design.md, sections 9 and 12; AGENTS.md, "Dungeons phase
 * 4: auto-balancer (off)").
 *
 * tools/dungeon_report.py --autotune (run by toc-dungeon-autotune.timer)
 * writes area/dungeon/tuning.live.dat with a "# autotune <stamp>" line and
 * a "# autotune-why ..." line a change. The game reloads such a file at the
 * next tick (while DUNGEON AUTOTUNE is ON) or at RELOAD, and names each
 * change and its reason on WIZINFO. The switch is area/dungeon_autotune.txt,
 * OFF when there is none.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_AUTOTUNE_H
#define DUNGEON_AUTOTUNE_H

#include <stddef.h>

/* dungeon_autotune.c */
void  dungeon_autotune_command  ( CHAR_DATA *ch, char *argument ); /* DUNGEON AUTOTUNE */
void  dungeon_autotune_update   ( void );           /* each tick (update.c) */
void  dungeon_autotune_reloaded ( CHAR_DATA *ch );  /* after a staff RELOAD */
/* `merc --dungeon-tune-check <tuning.dat> <tuning.live.dat>` (comm.c):
   the overrides laid over the defaults and checked by the game's own
   dtune_parse/dtune_layer/dtune_validate. Prints "ok <version> <hash>" and
   returns true, or prints "refused: <why>" to stderr and returns false. */
bool  dungeon_tune_check_files  ( const char *defaults, const char *overrides );

/* The tuning writers' lock (an flock on area/dungeon, shared with the
   nightly tool's commit): taken around every write of tuning.live.dat and
   of the switch's ON/OFF. False when it stayed busy for half a second --
   refuse and say try again; *fd is -1 when no lock could be had at all
   (write anyway). dungeon_tune_unlock(-1) does nothing. */
bool  dungeon_tune_lock         ( int *fd );
void  dungeon_tune_unlock       ( int fd );

/* dungeon.c (its phase 4 hook): reload the tuning as RELOAD does. 1 loaded,
   0 refused (the old table kept), -1 held because an unsaved TUNE
   experiment is in force; why says which. */
int   dungeon_tuning_autoload   ( char *why, size_t whysz );

#endif /* DUNGEON_AUTOTUNE_H */
