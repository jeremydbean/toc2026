/*
 * dungeon_top.h -- the dungeon leaderboards (DUNGEON TOP).
 *
 * Boards: "nightmare" (the deepest tier cleared, then the fastest), "hard"
 * (the fastest Hard clears) and one per theme key ("crypt", "cave", ...:
 * the fastest Normal clears of that theme). Each character's best on a
 * board, by name -- names are public in game, as WHO's are -- with class,
 * level, time, tier and date. Kept in area/dungeon_top.txt (runtime
 * state: backed up by toc-state-sync, never deployed over). Staff and
 * test runs never post. Staff REMOVE an entry or CLEAR a board.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_TOP_H
#define DUNGEON_TOP_H

#define DTOP_FILE   "../area/dungeon_top.txt"
#define DTOP_KEEP   20      /* entries kept a board */
#define DTOP_SHOW   10      /* shown a board */

/* A finished run for ch on `board`: kept when it is ch's first there or
   better than their last. Returns ch's place afterwards (1 the top, 0 off
   the board); *improved whether it was kept. */
int   dungeon_top_record     ( CHAR_DATA *ch, const char *board, int secs, int tier,
                               bool *improved );
/* ch's place on a board, 0 if not on it. */
int   dungeon_top_place      ( const char *name, const char *board );
/* DUNGEON TOP [board], and staff's REMOVE / CLEAR. */
void  dungeon_top_command    ( CHAR_DATA *ch, char *argument );

#endif /* DUNGEON_TOP_H */
