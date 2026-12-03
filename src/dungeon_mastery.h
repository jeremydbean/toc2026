/*
 * dungeon_mastery.h -- theme mastery (src/dungeon_mastery.c; HELP
 * MASTERY). Every completed run adds mastery points in its theme to each
 * member there at the boss's fall: area/dungeon/mastery.dat's points row
 * (Normal and Hard), times dungeon_mastery_tier_factor. Points make
 * levels; each level is a little more damage against that theme's
 * creatures and a little more loot from them, inside runs of that theme
 * only, and the top level gives a title (MASTERY TITLE <theme>).
 * Saved as "DMastery <theme> <points>" rows of the player file; a file
 * without them is a character with no mastery.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_MASTERY_H
#define DUNGEON_MASTERY_H

#include <stdio.h>

/* dungeon.c dungeon_complete, for each member there. */
void   dungeon_mastery_complete ( CHAR_DATA *ch, const char *theme, bool hard, bool test,
                                  int run_id );
/* A Nightmare tier's multiplier on the points (dungeon_tiers.c's
   dungeon_run_tier): 1 + tier x mastery.dat's tier row, 1 for no tier. */
double dungeon_mastery_tier_factor ( int run_id );

/* fight.c damage(): ch's blow against a dungeon creature of a theme ch
   has mastered, made bigger by the mastery's share. */
int    dungeon_mastery_damage   ( CHAR_DATA *ch, CHAR_DATA *victim, int dam );
/* dungeon_loot.c: how much likelier an ordinary drop is for ch in run_id. */
double dungeon_mastery_loot_factor ( CHAR_DATA *ch, int run_id );

int    dungeon_mastery_points   ( const CHAR_DATA *ch, const char *theme );
int    dungeon_mastery_level    ( const CHAR_DATA *ch, const char *theme );

/* save.c. */
void   dungeon_mastery_write    ( CHAR_DATA *ch, FILE *fp );
void   dungeon_mastery_read     ( CHAR_DATA *ch, FILE *fp );

/* DUNGEON MASTERY <player> [<theme> <points>] | RELOAD (staff). */
bool   dungeon_mastery_staff    ( CHAR_DATA *ch, const char *arg, char *argument );

#endif /* DUNGEON_MASTERY_H */
