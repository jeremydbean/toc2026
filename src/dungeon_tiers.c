/*
 * dungeon_tiers.c -- Nightmare tiers beyond Hard mode (dungeon_tiers.h).
 *
 * The arithmetic is dungeon_tiers_rules.c's; this file keeps each
 * Nightmare run's tier and the tuning it started with, answers dungeon.c's
 * hooks (START and JOIN, a creature's scaling, a quality roll, a clear, a
 * run that ends unfinished, STATUS, the Oracle, the journal) and posts
 * finished runs to the leaderboards (dungeon_top.c).
 *
 * The party rule (owner's request left it open; chosen 2026-12-02): every
 * member must have the tier open, at START and at JOIN, as Hard mode asks
 * every member for a Normal clear. A leader cannot carry anyone deeper
 * than they have earned, and each member's next tier is their own.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "merc.h"
#include "numparse.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_tiers_rules.h"
#include "dungeon_tiers.h"
#include "dungeon_top.h"
#include "dungeon_renown.h"     /* Marks: a tier's run pays more */

typedef struct dtier_run
{
    int  id;                    /* 0: a free entry */
    int  tier;
    bool test;
    DTIER_TUNING tu;            /* the tuning it started with, kept */
} DTIER_RUN;

static DTIER_RUN dtier_runs[DUNGEON_MAX_RUNS];

/* The tuning in force: checked whole when it was committed, so a failure
   here means no table yet (the defaults). */
static void dtier_now( DTIER_TUNING *tu )
{
    char err[200];

    if ( !dtier_read( dungeon_tuning_table(), tu, err, sizeof(err) ) )
        dtier_builtin( tu );
}

static DTIER_RUN *dtier_find( int run_id )
{
    int i;

    if ( run_id <= 0 )
        return NULL;
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( dtier_runs[i].id == run_id )
            return &dtier_runs[i];
    return NULL;
}

static int dtier_pct( double mult )
{
    return (int) ( ( mult - 1.0 ) * 100.0 + 0.5 );
}

/* ------------------------------------------------------- who may go */

int dungeon_tier_best( const CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    return URANGE( 0, ch->pcdata->dungeon_tier_best, DTIER_MAX_CAP );
}

/* A Hard clear on record: the Hard-runs counter hard-first reads (so a
   Hard clear from before the tiers counts), or any tier cleared. */
static bool dtier_hard_cleared( const CHAR_DATA *ch )
{
    return ch->pcdata->achievement_counter[ACH_CTR_DUNGEON_HARD] > 0
        || dungeon_tier_best( ch ) > 0;
}

int dungeon_tier_open( CHAR_DATA *ch )
{
    DTIER_TUNING tu;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    dtier_now( &tu );
    if ( is_staff( ch ) )
        return tu.max;
    return dtier_open_max( &tu, dungeon_tier_best( ch ), dtier_hard_cleared( ch ) );
}

bool dungeon_tier_parse( CHAR_DATA *ch, const char *argument, int *tier )
{
    char copy[MAX_INPUT_LENGTH], word[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    int open = dungeon_tier_open( ch );

    toc_strlcpy( copy, argument != NULL ? argument : "", sizeof(copy) );
    one_argument( copy, word );
    if ( word[0] != '\0' && parse_int( word, 1, DTIER_MAX_CAP, tier ) )
        return true;
    if ( open > 0 )
        snprintf( buf, sizeof(buf), "DUNGEON START NIGHTMARE <tier>: Nightmare 1 to %d %s open "
                  "to you.\n\r", open, open == 1 ? "is" : "are" );
    else
        snprintf( buf, sizeof(buf), "DUNGEON START NIGHTMARE <tier>.  Nightmare 1 opens to you "
                  "after your first Hard clear.\n\r" );
    send_to_char( buf, ch );
    return false;
}

bool dungeon_tier_refuses( CHAR_DATA *who, CHAR_DATA *to, int tier, bool joining )
{
    char buf[MAX_STRING_LENGTH];
    DTIER_TUNING tu;
    int open;

    if ( tier <= 0 || who == NULL || to == NULL )
        return false;
    dtier_now( &tu );
    if ( tier > tu.max && !joining )
    {
        snprintf( buf, sizeof(buf), "The nightmares go down to tier %d.\n\r", tu.max );
        send_to_char( buf, to );
        return true;
    }
    open = dungeon_tier_open( who );
    if ( tier <= open )
        return false;
    if ( joining )
        snprintf( buf, sizeof(buf), "That run is Nightmare %d, and %s.\n\r", tier,
                  open > 0 ? "a deeper tier than you have opened"
                           : "Nightmare opens to you after your first Hard clear" );
    else if ( open == 0 )
        snprintf( buf, sizeof(buf), "%s has not cleared a Hard dungeon yet: Nightmare 1 opens "
                  "after the first.\n\r", who->name );
    else
        snprintf( buf, sizeof(buf), "%s may go down to Nightmare %d at most: each tier cleared "
                  "opens the next, and every one of you must have it open.\n\r", who->name, open );
    send_to_char( buf, to );
    return true;
}

/* ------------------------------------------------------- a run's tier */

void dungeon_tier_begin( int run_id, int tier, bool test, time_t started, time_t *limit_at )
{
    DTIER_RUN *r = NULL;
    char fields[300];
    int i;

    dungeon_tier_end( run_id );
    if ( tier <= 0 || run_id <= 0 )
        return;
    for ( i = 0; i < DUNGEON_MAX_RUNS && r == NULL; i++ )
        if ( dtier_runs[i].id == 0 )
            r = &dtier_runs[i];
    if ( r == NULL )
    {
        bug( "dungeon_tier_begin: no room for run %d's tier.", run_id );
        return;
    }
    memset( r, 0, sizeof(*r) );
    dtier_now( &r->tu );
    r->id = run_id;
    r->tier = URANGE( 1, tier, r->tu.max );
    r->test = test;
    if ( limit_at != NULL )
        *limit_at = started + (time_t) dtier_limit( &r->tu, r->tier ) * 60;
    /* Marks (dungeon_renown.c): every floor and the run pay the tier's
       percent more (renown.marks tier, +25% a tier by default). */
    dungeon_renown_run_tier( run_id, r->tier );
    snprintf( fields, sizeof(fields), "tier=%d result=begin limit=%d hp_mult=%d dmg_mult=%d "
              "levels=%d rare=%d epic=%d legendary=%d", r->tier, dtier_limit( &r->tu, r->tier ),
              (int) ( dtier_hp_mult( &r->tu, r->tier ) * 1000.0 + 0.5 ),
              (int) ( dtier_dmg_mult( &r->tu, r->tier ) * 1000.0 + 0.5 ),
              dtier_levels( &r->tu, r->tier ),
              (int) ( dtier_quality_mult( &r->tu, r->tier, 3 ) * 1000.0 + 0.5 ),
              (int) ( dtier_quality_mult( &r->tu, r->tier, 4 ) * 1000.0 + 0.5 ),
              (int) ( dtier_quality_mult( &r->tu, r->tier, 5 ) * 1000.0 + 0.5 ) );
    dungeon_log_event( run_id, "tier", fields );
}

void dungeon_tier_end( int run_id )
{
    DTIER_RUN *r = dtier_find( run_id );

    if ( r != NULL )
        memset( r, 0, sizeof(*r) );
}

int dungeon_run_tier( int run_id )
{
    DTIER_RUN *r = dtier_find( run_id );

    return r != NULL ? r->tier : 0;
}

const char *dungeon_tier_mode( int run_id, bool hard )
{
    static char buf[2][32];
    static int which;
    int tier = dungeon_run_tier( run_id );

    if ( tier <= 0 )
        return hard ? "hard" : "normal";
    which = !which;
    snprintf( buf[which], sizeof(buf[which]), "nightmare tier=%d", tier );
    return buf[which];
}

const char *dungeon_tier_tag( int run_id, bool hard )
{
    static char buf[32];
    int tier = dungeon_run_tier( run_id );

    if ( tier <= 0 )
        return hard ? " (Hard)" : "";
    snprintf( buf, sizeof(buf), " (Nightmare %d)", tier );
    return buf;
}

/* ------------------------------------------------- creatures and loot */

void dungeon_tier_scale( int run_id, double *hp_mult, double *dmg_mult )
{
    DTIER_RUN *r = dtier_find( run_id );

    if ( r == NULL )
        return;
    if ( hp_mult != NULL )
        *hp_mult *= dtier_hp_mult( &r->tu, r->tier );
    if ( dmg_mult != NULL )
        *dmg_mult *= dtier_dmg_mult( &r->tu, r->tier );
}

int dungeon_tier_levels( int run_id )
{
    DTIER_RUN *r = dtier_find( run_id );

    return r != NULL ? dtier_levels( &r->tu, r->tier ) : 0;
}

void dungeon_tier_quality( int run_id, double w[6] )
{
    DTIER_RUN *r = dtier_find( run_id );

    if ( r != NULL )
        dtier_quality_weights( &r->tu, r->tier, w );
}

/* ----------------------------------------------- start, clear, failure */

void dungeon_tier_announce( CHAR_DATA *ch, int run_id )
{
    DTIER_RUN *r = dtier_find( run_id );
    char buf[MAX_STRING_LENGTH];

    if ( r == NULL || ch == NULL )
        return;
    snprintf( buf, sizeof(buf), "{0BNightmare %d: its creatures have %d%% more hit points, deal "
              "%d%% more damage and stand %d level%s higher, and rare, epic and legendary finds "
              "come more often.  You have %d minutes: clear it in time %s.{00\n\r", r->tier,
              dtier_pct( dtier_hp_mult( &r->tu, r->tier ) ),
              dtier_pct( dtier_dmg_mult( &r->tu, r->tier ) ),
              dtier_levels( &r->tu, r->tier ), dtier_levels( &r->tu, r->tier ) == 1 ? "" : "s",
              dtier_limit( &r->tu, r->tier ),
              r->tier < r->tu.max ? "and the next tier opens to each of you"
                                  : "to beat the deepest nightmare of all" );
    send_to_char( buf, ch );
}

/* The board a finished run posts to. */
static const char *dtier_board( int tier, bool hard, const char *theme )
{
    if ( tier > 0 )
        return "nightmare";
    if ( hard )
        return "hard";
    return theme != NULL && dtheme_key_ok( theme ) ? theme : NULL;
}

void dungeon_tier_cleared( CHAR_DATA *ch, int run_id, const char *theme, bool hard, bool test,
                           long secs, time_t limit_at )
{
    DTIER_RUN *r = dtier_find( run_id );
    char buf[MAX_STRING_LENGTH], fields[200];
    const char *board;
    int tier = r != NULL ? r->tier : 0, place, bonus = 0;
    bool improved;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || test )
        return;
    if ( tier > 0 )
    {
        if ( current_time > limit_at )
        {
            /* The boss fell after the timer (the tick had not yet come):
               the tier is not beaten. */
            send_to_char( "{0BToo late: the nightmare's time had run out.  The tier stays as "
                          "it was.{00\n\r", ch );
            snprintf( fields, sizeof(fields), "tier=%d result=late member=%d", tier,
                      player_serial( ch ) );
            dungeon_log_event( run_id, "tier", fields );
            return;
        }
        if ( tier > dungeon_tier_best( ch ) )
        {
            ch->pcdata->dungeon_tier_best = tier;
            if ( tier < r->tu.max )
                snprintf( buf, sizeof(buf), "{0BNightmare %d beaten: Nightmare %d is open to you "
                          "(DUNGEON START NIGHTMARE %d).{00\n\r", tier, tier + 1, tier + 1 );
            else
                snprintf( buf, sizeof(buf), "{0BNightmare %d beaten: the deepest nightmare of "
                          "all.{00\n\r", tier );
            send_to_char( buf, ch );
        }
        if ( tier >= 1 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_NIGHTMARE_ONE, true );
        if ( tier >= 5 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_NIGHTMARE_FIVE, true );
        if ( tier >= 10 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_NIGHTMARE_TEN, true );
        /* The percent more Marks the tier paid on every floor and the run
           (dungeon_renown.c, told the tier at the start), for the log. */
        bonus = dungeon_renown_tier_bonus( tier );
        snprintf( fields, sizeof(fields), "tier=%d result=cleared member=%d secs=%ld best=%d "
                  "renown_bonus=%d", tier, player_serial( ch ), secs,
                  dungeon_tier_best( ch ), bonus );
        dungeon_log_event( run_id, "tier", fields );
        /* Saved by dungeon.c's dungeon_save_finished once every reward of
           the clear is paid (review, Dec 3, 2026). */
    }
    if ( is_staff( ch ) || ( board = dtier_board( tier, hard, theme ) ) == NULL )
        return;
    place = dungeon_top_record( ch, board, (int) URANGE( 1L, secs, (long) INT_MAX ), tier,
                                &improved );
    if ( place > 0 && improved )
    {
        snprintf( buf, sizeof(buf), "{0CDungeon leaderboard: you are #%d on the %s board "
                  "(DUNGEON TOP %s).{00\n\r", place, board, board );
        send_to_char( buf, ch );
    }
    if ( place == 1 )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_TOP_OF_BOARD, true );
}

const char *dungeon_tier_failed( int run_id, bool complete, const char *reason )
{
    static char buf[300];
    DTIER_RUN *r = dtier_find( run_id );
    char fields[120];
    const char *why;

    if ( r == NULL || complete )
        return NULL;
    snprintf( fields, sizeof(fields), "tier=%d result=failed reason=%.20s", r->tier,
              reason != NULL ? reason : "?" );
    dungeon_log_event( run_id, "tier", fields );
    why = reason == NULL ? "it ended"
        : !strcmp( reason, "limit" ) ? "time ran out"
        : !strcmp( reason, "wipe" ) ? "everyone fell"
        : !strcmp( reason, "empty" ) ? "everyone left"
        : !strcmp( reason, "close" ) ? "the warden called it off" : "it ended";
    snprintf( buf, sizeof(buf), "{0BThe nightmare ends unbeaten (%s): Nightmare %d opens nothing "
              "new.{00\n\r", why, r->tier );
    return buf;
}

/* ---------------------------------------------- STATUS, Oracle, journal */

void dungeon_tier_status( CHAR_DATA *ch, int run_id )
{
    DTIER_RUN *r = dtier_find( run_id );
    char buf[MAX_STRING_LENGTH];
    int best = dungeon_tier_best( ch ), open = dungeon_tier_open( ch );

    if ( r != NULL )
    {
        snprintf( buf, sizeof(buf), "Nightmare %d: creatures +%d%% hit points, +%d%% damage, +%d "
                  "level%s; rare finds x%.2f, epic x%.2f, legendary x%.2f.\n\r", r->tier,
                  dtier_pct( dtier_hp_mult( &r->tu, r->tier ) ),
                  dtier_pct( dtier_dmg_mult( &r->tu, r->tier ) ), dtier_levels( &r->tu, r->tier ),
                  dtier_levels( &r->tu, r->tier ) == 1 ? "" : "s",
                  dtier_quality_mult( &r->tu, r->tier, 3 ), dtier_quality_mult( &r->tu, r->tier, 4 ),
                  dtier_quality_mult( &r->tu, r->tier, 5 ) );
        send_to_char( buf, ch );
    }
    if ( open > 0 )
    {
        snprintf( buf, sizeof(buf), "Best Nightmare tier: %d.  Nightmare 1 to %d %s open to you "
                  "(DUNGEON START NIGHTMARE <tier>).\n\r", best, open, open == 1 ? "is" : "are" );
        send_to_char( buf, ch );
    }
    else if ( ch->pcdata != NULL && ch->pcdata->dungeon_best > 0 )
        send_to_char( "Nightmare tiers open to you after your first Hard clear.\n\r", ch );
}

void dungeon_tier_oracle( CHAR_DATA *ch, int run_id, char *out, size_t size )
{
    char part[96];
    int tier = dungeon_run_tier( run_id );

    snprintf( part, sizeof(part), "|tier_best:%d|tier_open:%d", dungeon_tier_best( ch ),
              dungeon_tier_open( ch ) );
    toc_strlcat( out, part, size );
    if ( tier > 0 )
    {
        snprintf( part, sizeof(part), "|tier:%d", tier );
        toc_strlcat( out, part, size );
    }
}

void dungeon_tier_journal( FILE *fp, int run_id )
{
    int tier = dungeon_run_tier( run_id );

    if ( fp != NULL && tier > 0 )
        fprintf( fp, "tier %d %d\n", run_id, tier );
}

/* A crashed run's "tier <id> <n>" line: "mode=hard " becomes
   "mode=nightmare tier=<n> " in its end row. */
void dungeon_tier_journal_mode( const char *text, int id, char *mode, size_t size )
{
    const char *line;

    for ( line = text; line != NULL && *line != '\0'; )
    {
        int tid, tier;

        if ( sscanf( line, "tier %d %d", &tid, &tier ) == 2 && tid == id
        &&   tier >= 1 && tier <= DTIER_MAX_CAP )
        {
            char rest[160];

            if ( !strncmp( mode, "mode=hard ", 10 ) )
            {
                toc_strlcpy( rest, mode + 10, sizeof(rest) );
                snprintf( mode, size, "mode=nightmare tier=%d %s", tier, rest );
            }
            return;
        }
        line = strchr( line, '\n' );
        if ( line != NULL )
            line++;
    }
}
