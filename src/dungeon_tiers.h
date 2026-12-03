/*
 * dungeon_tiers.h -- Nightmare tiers beyond Hard mode (AGENTS.md, "Dungeons:
 * Nightmare tiers and leaderboards").
 *
 * DUNGEON START NIGHTMARE <n> is a Hard run at tier n: its creatures are
 * scaled up (dungeon_tiers_rules.c), its timer is shorter, its loot's
 * rare/epic/legendary odds are better, and clearing it in time opens tier
 * n+1 to every member who was there. Nightmare 1 opens with a Hard clear.
 * A party may start a tier only if every member has it open (and a JOIN
 * is refused to anyone who has not). Experience and quest points are
 * Hard mode's: a tier never reads them.
 *
 * dungeon.c calls these from small marked hooks; the run's tier lives
 * here, by run id, for the life of the run (runs never outlive a reboot;
 * the journal keeps a "tier <id> <n>" line for the crash row).
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_TIERS_H
#define DUNGEON_TIERS_H

#include <stdio.h>

/* A character's best Nightmare tier cleared (pcdata, saved as DungeonTier;
   0 for an old pfile), and the deepest they may start now (0: none yet). */
int   dungeon_tier_best      ( const CHAR_DATA *ch );
int   dungeon_tier_open      ( CHAR_DATA *ch );
/* START NIGHTMARE's argument: a tier from 1, or false with the usage sent. */
bool  dungeon_tier_parse     ( CHAR_DATA *ch, const char *argument, int *tier );
/* Whether `who` may go into tier n; the refusal goes to `to`. */
bool  dungeon_tier_refuses   ( CHAR_DATA *who, CHAR_DATA *to, int tier, bool joining );

/* The run's tier: set at its start (its timer into *limit_at), forgotten
   at its collapse. 0 for every run that is not a Nightmare one. */
void  dungeon_tier_begin     ( int run_id, int tier, bool test, time_t started,
                               time_t *limit_at );
void  dungeon_tier_end       ( int run_id );
int   dungeon_run_tier       ( int run_id );

/* Words for the logs and STATUS: "normal", "hard" or "nightmare tier=3";
   "", " (Hard)" or " (Nightmare 3)". */
const char *dungeon_tier_mode ( int run_id, bool hard );
const char *dungeon_tier_tag  ( int run_id, bool hard );

/* A creature's multipliers and level, and a quality roll's weights. */
void  dungeon_tier_scale     ( int run_id, double *hp_mult, double *dmg_mult );
int   dungeon_tier_levels    ( int run_id );
void  dungeon_tier_quality   ( int run_id, double w[6] );

/* The start's line to each member, a member's clear (unlock, achievements,
   the leaderboards; every finished run, any mode), and a run that ends
   unfinished (its text for the party, or NULL). */
void  dungeon_tier_announce  ( CHAR_DATA *ch, int run_id );
void  dungeon_tier_cleared   ( CHAR_DATA *ch, int run_id, const char *theme, bool hard,
                               bool test, long secs, time_t limit_at );
const char *dungeon_tier_failed ( int run_id, bool complete, const char *reason );

/* STATUS's lines, the Oracle's fields ("|tier_best:N|tier_open:M[|tier:N]")
   and the crash journal's line and its row's words. */
void  dungeon_tier_status    ( CHAR_DATA *ch, int run_id );
void  dungeon_tier_oracle    ( CHAR_DATA *ch, int run_id, char *out, size_t size );
void  dungeon_tier_journal   ( FILE *fp, int run_id );
void  dungeon_tier_journal_mode ( const char *text, int id, char *mode, size_t size );

/* dungeon.c: a theme's key by index (NULL past the last), for the boards. */
const char *dungeon_theme_key_at ( int i );

#endif /* DUNGEON_TIERS_H */
