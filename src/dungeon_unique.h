/*
 * dungeon_unique.h -- the random dungeons' named uniques (five more
 * themes; AGENTS.md, "Dungeons: five more themes").
 *
 * A theme's #UNIQUES (dungeon_rules.h, DUNIQUE) are named creatures a floor
 * holds now and then: `uniques chance` in a hundred a floor, at most
 * `uniques max` a run, never the same one twice in a run. One stands in a
 * room of its floor at the floor's level with a guardian's strength and a
 * guardian's drop (a mini-boss roll for every member inside), pays a
 * guardian's experience, and holds nothing shut: the stair opens with the
 * guardian, as ever. Every `uniques every` rounds of its fight it uses its
 * signature. dungeon.c places it and keeps the run's part (its "five more
 * themes" block); this file dresses it and acts for it.
 */
#ifndef DUNGEON_UNIQUE_H
#define DUNGEON_UNIQUE_H

#include "dungeon_rules.h"

/* dungeon.are: the uniques' template, beside the guardian's (39811). */
#define MOB_VNUM_DUNGEON_UNIQUE 39818

/* Whether ch is a dungeon unique (made from the template above). */
bool  dungeon_unique_mob    ( const CHAR_DATA *ch );
/* Its name, words and stance, over the look it borrowed. */
void  dungeon_unique_dress  ( CHAR_DATA *mob, const DUNIQUE *u );
/* At boot: every unique of a theme whose spell the game lacks is logged
   (it then never acts). Returns how many uniques the theme has. */
int   dungeon_unique_check  ( const char *key, const DTHEME_TEXT *t );
/* Its signature, once (dungeon.c asks every `uniques every` rounds): true
   when it acted; *n is who it reached and *amount the damage, drain or
   blows, for the unique-ability row. */
bool  dungeon_unique_use    ( CHAR_DATA *ch, const DUNIQUE *u, const DUNGEON_TUNING *tu,
                              int *n, int *amount );

#endif /* DUNGEON_UNIQUE_H */
