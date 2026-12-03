/*
 * dungeon_tiers_rules.h -- Nightmare tiers' arithmetic with no game state
 * behind it (AGENTS.md, "Dungeons: Nightmare tiers and leaderboards"):
 * the tuning rows `nightmare` and `nightmare.loot`, their checks, and what
 * a tier does to a creature, a run's timer and the loot's quality odds.
 * dungeon_rules.c's dtune_validate calls dtier_validate, so every path
 * that commits a tuning table (boot, RELOAD, TUNE SET/SAVE/RESET, the
 * auto-balancer's check) checks these rows too. Nothing here may include
 * merc.h (tests/test_dungeon_tiers_rules.c compiles it on its own).
 */
#ifndef DUNGEON_TIERS_RULES_H
#define DUNGEON_TIERS_RULES_H

#include <stdbool.h>
#include <stddef.h>
#include "dungeon_rules.h"

/* The most tiers the nightmare row's `max` may allow. */
#define DTIER_MAX_CAP   25

typedef struct dtier_tuning
{
    int    max;             /* the deepest tier */
    double hp, dmg;         /* + a tier on the creatures' multipliers */
    int    levels;          /* + creature levels a tier */
    double cap_hp, cap_dmg; /* the most a tier's multipliers come to */
    int    cap_levels;      /* the most levels a tier adds */
    int    limit;           /* minutes: Nightmare 1's timer */
    int    limit_step;      /* minutes fewer each tier after the first */
    int    limit_min;       /* minutes: never shorter */
    double q_rare, q_epic, q_legendary;    /* + a tier on those weights */
    double q_cap;           /* the most those weights are multiplied by */
} DTIER_TUNING;

/* The shipped defaults (area/dungeon/tuning.dat's rows; a test holds them
   equal). A table without the rows runs on these. */
void   dtier_builtin   ( DTIER_TUNING *tu );
/* The rows read and checked: a missing row is the defaults, a present one
   must have every field, finite, whole where whole, in range, and its
   least timer no longer than its first. False with why in err. */
bool   dtier_read      ( const DTUNE_TABLE *t, DTIER_TUNING *tu, char *err, size_t errsz );
bool   dtier_validate  ( const DTUNE_TABLE *t, char *err, size_t errsz );

/* What tier n (1..max; anything below 1 is no tier) does. */
double dtier_hp_mult   ( const DTIER_TUNING *tu, int tier );  /* 1 + hp*n, capped */
double dtier_dmg_mult  ( const DTIER_TUNING *tu, int tier );
int    dtier_levels    ( const DTIER_TUNING *tu, int tier );
int    dtier_limit     ( const DTIER_TUNING *tu, int tier );  /* minutes */
/* A quality's weight multiplier: rare, epic and legendary (3, 4, 5) by
   1 + q*n under q_cap; junk, common and magic unchanged. */
double dtier_quality_mult ( const DTIER_TUNING *tu, int tier, int quality );
void   dtier_quality_weights ( const DTIER_TUNING *tu, int tier, double w[6] );
/* The deepest tier a character may start: none (0) until a Hard clear,
   then one past their best cleared tier, never past max. */
int    dtier_open_max  ( const DTIER_TUNING *tu, int best, bool hard_cleared );

#endif /* DUNGEON_TIERS_RULES_H */
