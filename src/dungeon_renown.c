/*
 * dungeon_renown.c -- Dungeon Marks, the Warden's shop, REFORGE and the
 * bounties (owner, 2026-12-02: "expand the dungeons even more. Make this
 * more valuable for players."). See dungeon_renown.h for the whole.
 *
 *   MARKS                   the Marks held, earned today and in all
 *   MARKS TITLE [name]      the Warden's titles owned; wear one again
 *   LIST MARKS, BUY <ware>  at Hollis Vane (act_obj.c's hooks); MARKS SHOP
 *                           shows the wares anywhere
 *   REFORGE <item> [n]      at Mirabel: one stat line of a dungeon piece
 *                           rolled again
 *   BOUNTY                  today's three and this week's one
 *   DUNGEON MARKS SET <player> <n>   staff (trust 65)
 *
 * Marks are paid at a floor clear and at a finished run (renown.marks),
 * never in a staff test run, to members who stood on that floor: the base
 * times (100 + hard + party + the Nightmare tier's percent) / 100, and the
 * first finished run of the day its bonus on top, all up to the daily cap.
 * A bounty's cache is paid whole, outside the cap. Every earning and
 * spending is a `renown` row of the public log/dungeons.tsv, by serial.
 *
 * Days are the dungeons' quest point day (current_time / 86400, UTC);
 * weeks begin on a Monday.
 */
#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#endif
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_loot.h"
#include "dungeon_renown.h"
#include "dungeon_sets.h"    /* item sets: a set piece keeps its set's share back */
#include "numparse.h"

#define DRN_AFFIX_FILE "../area/dungeon/names/affixes.dat"
#define DRN_LEVELS     59           /* a piece's levels, 1-59 (dungeon_loot.c) */
#define DRN_AFFIXES    40
#define DRN_LINES      12
#define DRN_REFORGED   "Reforged at Mirabel's bench: "

/* ============================================================ tuning */

typedef struct drn_field
{
    const char *key, *name;
    double def, lo, hi;
    bool whole;
} DRN_FIELD;

/* Every field of the four renown rows; the defaults are tuning.dat's. */
static const DRN_FIELD drn_fields[] =
{
    { "renown.marks",   "floor",        4,   0, 1000,   true },
    { "renown.marks",   "run",          10,  0, 1000,   true },
    { "renown.marks",   "hard",         50,  0, 1000,   false },  /* percent more */
    { "renown.marks",   "party",        25,  0, 1000,   false },  /* two or more */
    { "renown.marks",   "tier",         25,  0, 1000,   false },  /* a Nightmare tier */
    { "renown.marks",   "first_day",    15,  0, 1000,   true },
    { "renown.marks",   "daily_cap",    300, 0, 100000, true },
    { "renown.shop",    "pouch",        40,  1, 100000, true },
    { "renown.shop",    "pouch_gems",   3,   1, 10,     true },
    { "renown.shop",    "token",        150, 1, 100000, true },
    { "renown.shop",    "scroll",       30,  1, 100000, true },
    { "renown.shop",    "cache",        250, 1, 100000, true },
    { "renown.shop",    "cache_epic",   10,  0, 100,    false },  /* percent */
    { "renown.shop",    "draught",      10,  1, 100000, true },
    { "renown.shop",    "draughts",     3,   1, 10,     true },
    { "renown.shop",    "title",        100, 1, 100000, true },
    { "renown.reforge", "marks",        40,  1, 100000, true },
    { "renown.reforge", "step",         20,  0, 100000, true },
    { "renown.reforge", "most",         0,   0, 100,    true },   /* 0: no limit */
    { "renown.reforge", "kills",        2,   0, 100,    false },
    { "renown.reforge", "floor_pct",    50,  1, 100,    true },
    { "renown.bounty",  "marks",        30,  0, 10000,  true },
    { "renown.bounty",  "weekly",       120, 0, 10000,  true },
    { "renown.bounty",  "gems",         1,   0, 10,     true },
    { "renown.bounty",  "weekly_gems",  3,   0, 10,     true },
    { "renown.bounty",  "qp",           10,  0, 1000,   true },
    { "renown.bounty",  "weekly_qp",    40,  0, 1000,   true },
    { "renown.bounty",  "fast_minutes", 50,  5, 600,    true },
};
#define DRN_NFIELDS ( (int) ( sizeof(drn_fields) / sizeof(drn_fields[0]) ) )

static const char *const drn_rows[] =
    { "renown.marks", "renown.shop", "renown.reforge", "renown.bounty" };

static const DRN_FIELD *drn_field_of( const char *key, const char *name, int *index )
{
    int i;

    for ( i = 0; i < DRN_NFIELDS; i++ )
        if ( !strcmp( drn_fields[i].key, key ) && !strcmp( drn_fields[i].name, name ) )
        {
            if ( index != NULL )
                *index = i;
            return &drn_fields[i];
        }
    return NULL;
}

/* A number of a token, finite; false for anything else. */
static bool drn_number( const char *text, double *out )
{
    char *end;
    double v;

    if ( text == NULL || text[0] == '\0' )
        return false;
    v = strtod( text, &end );
    if ( end == text || *end != '\0' || !isfinite( v ) )
        return false;
    *out = v;
    return true;
}

bool dungeon_renown_validate( const DTUNE_TABLE *t, char *err, size_t errsz )
{
    size_t k;

    if ( t == NULL )
    {
        snprintf( err, errsz, "no table" );
        return false;
    }
    for ( k = 0; k < sizeof(drn_rows) / sizeof(drn_rows[0]); k++ )
    {
        const DTUNE_ROW *r = dtune_find( t, drn_rows[k] );
        bool seen[DRN_NFIELDS];
        int i;

        if ( r == NULL )
        {
            snprintf( err, errsz, "%s is missing", drn_rows[k] );
            return false;
        }
        if ( r->ntok == 0 || r->ntok % 2 != 0 )
        {
            snprintf( err, errsz, "%s: a name and a number for each field", drn_rows[k] );
            return false;
        }
        memset( seen, 0, sizeof(seen) );
        for ( i = 0; i < r->ntok; i += 2 )
        {
            const DRN_FIELD *f;
            int at = 0;
            double v = 0.0;

            if ( ( f = drn_field_of( drn_rows[k], r->tok[i], &at ) ) == NULL )
            {
                snprintf( err, errsz, "%s has no field \"%.31s\"", drn_rows[k], r->tok[i] );
                return false;
            }
            if ( seen[at] )
            {
                snprintf( err, errsz, "%s %s is given twice", f->key, f->name );
                return false;
            }
            seen[at] = true;
            if ( !drn_number( r->tok[i + 1], &v ) )
            {
                snprintf( err, errsz, "%s %s: \"%.31s\" is not a number", f->key, f->name,
                          r->tok[i + 1] );
                return false;
            }
            if ( v < f->lo || v > f->hi )
            {
                snprintf( err, errsz, "%s %s: %g is outside %g-%g", f->key, f->name, v, f->lo,
                          f->hi );
                return false;
            }
            if ( f->whole && floor( v ) != v )
            {
                snprintf( err, errsz, "%s %s: %g is not a whole number", f->key, f->name, v );
                return false;
            }
        }
        for ( i = 0; i < DRN_NFIELDS; i++ )
            if ( !strcmp( drn_fields[i].key, drn_rows[k] ) && !seen[i] )
            {
                snprintf( err, errsz, "%s %s is missing", drn_fields[i].key, drn_fields[i].name );
                return false;
            }
    }
    return true;
}

/* A field of the tuning in force; its default when the table lacks it
   (the table in force was checked whole, so only a builtin fallback
   does). */
static double drn_num( const char *key, const char *name )
{
    const DTUNE_TABLE *t = dungeon_tuning_table();
    const DRN_FIELD *f = drn_field_of( key, name, NULL );
    const DTUNE_ROW *r;
    double def = f != NULL ? f->def : 0.0, v = 0.0;
    int i;

    if ( t == NULL || ( r = dtune_find( t, key ) ) == NULL )
        return def;
    for ( i = 0; i + 1 < r->ntok; i += 2 )
        if ( !strcmp( r->tok[i], name ) )
            return drn_number( r->tok[i + 1], &v )
                && ( f == NULL || ( v >= f->lo && v <= f->hi ) ) ? v : def;
    return def;
}

static long drn_whole( const char *key, const char *name )
{
    return lround( drn_num( key, name ) );
}

/* ============================================================ the day */

static long drn_today( void )
{
    return (long) ( current_time / 86400 );
}

/* 1970-01-01 was a Thursday: day + 3 makes weeks start on a Monday. */
static long drn_week_of( long day )
{
    return ( day + 3 ) / 7;
}

static DUNGEON_RENOWN_DATA *drn_of( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return NULL;
    return &ch->pcdata->renown;
}

static void drn_new_day( DUNGEON_RENOWN_DATA *r )
{
    long day = drn_today();

    if ( r->day != day )
    {
        r->day = day;
        r->today = 0;
    }
}

/* "5 h 03 min" until a time. */
static void drn_until( long secs, char *out, size_t size )
{
    if ( secs < 0 )
        secs = 0;
    if ( secs >= 86400 )
        snprintf( out, size, "%ld day%s %ld h", secs / 86400, secs / 86400 == 1 ? "" : "s",
                  ( secs % 86400 ) / 3600 );
    else
        snprintf( out, size, "%ld h %02ld min", secs / 3600, ( secs % 3600 ) / 60 );
}

/* ============================================================ the log */

/* A row of the public log/dungeons.tsv, by serial; staff left out. */
static void drn_row( CHAR_DATA *ch, int run_id, const char *fields )
{
    char row[400];

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || is_staff( ch ) )
        return;
    snprintf( row, sizeof(row), "serial=%d %.360s", ch->pcdata->serial, fields );
    dungeon_summary_row( "renown", run_id, row );
}

/* ============================================================ earning */

/* Marks onto the balance: through the daily cap, or whole (a bounty).
   What was granted. */
static long drn_grant( CHAR_DATA *ch, int run_id, long amount, const char *why, bool capped )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    char buf[256], fields[200];
    long grant = amount, cap = drn_whole( "renown.marks", "daily_cap" );

    if ( r == NULL || amount <= 0 )
        return 0;
    drn_new_day( r );
    if ( capped )
        grant = UMIN( amount, UMAX( 0L, cap - r->today ) );
    if ( r->marks < 0 )
        r->marks = 0;
    grant = UMIN( grant, LONG_MAX / 4 - r->marks );
    if ( grant <= 0 )
    {
        snprintf( buf, sizeof(buf), "You have earned all the Dungeon Marks a day allows (%ld).\n\r",
                  cap );
        send_to_char( buf, ch );
        return 0;
    }
    r->marks += grant;
    r->earned += grant;
    if ( capped )
        r->today += grant;
    snprintf( buf, sizeof(buf), "{0CYou earn %ld Dungeon Mark%s (%.80s).%s{00\n\r", grant,
              grant == 1 ? "" : "s", why,
              grant < amount ? "  That is all a day allows." : "" );
    send_to_char( buf, ch );
    watch_log( ch, "dungeon marks: %ld (%s)", grant, why );
    snprintf( fields, sizeof(fields), "action=earn marks=%ld why=%.60s balance=%ld today=%ld",
              grant, why, r->marks, r->today );
    drn_row( ch, run_id, fields );
    return grant;
}

static void drn_spend( CHAR_DATA *ch, long amount, const char *what, const char *extra )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    char fields[256];

    if ( r == NULL || amount <= 0 )
        return;
    r->marks -= amount;
    r->spent += amount;
    achievement_count( ch, ACH_CTR_MARKS_SPENT, amount );
    snprintf( fields, sizeof(fields), "action=%.20s marks=%ld balance=%ld %.160s", what, amount,
              r->marks, extra != NULL ? extra : "" );
    drn_row( ch, 0, fields );
}

/* ----------------------------------------------- Nightmare tiers */

static int drn_tier_run[DUNGEON_MAX_RUNS], drn_tier_tier[DUNGEON_MAX_RUNS], drn_tier_next;

void dungeon_renown_run_tier( int run_id, int tier )
{
    int i;

    if ( run_id <= 0 )
        return;
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( drn_tier_run[i] == run_id )
        {
            drn_tier_tier[i] = tier;
            return;
        }
    /* Runs never outlive a boot; the oldest slot goes. */
    drn_tier_run[drn_tier_next] = run_id;
    drn_tier_tier[drn_tier_next] = tier;
    drn_tier_next = ( drn_tier_next + 1 ) % DUNGEON_MAX_RUNS;
}

static int drn_run_tier( int run_id )
{
    int i;

    for ( i = 0; i < DUNGEON_MAX_RUNS && run_id > 0; i++ )
        if ( drn_tier_run[i] == run_id )
            return drn_tier_tier[i];
    return 0;
}

int dungeon_renown_tier_bonus( int tier )
{
    if ( tier <= 0 )
        return 0;
    return (int) lround( UMIN( tier, 100 ) * drn_num( "renown.marks", "tier" ) );
}

/* A floor's or a run's Marks, with Hard mode's, the party's and the
   tier's percent. */
static long drn_scaled( long base, int run_id, bool hard, int party )
{
    double pct = 100.0;

    if ( hard )
        pct += drn_num( "renown.marks", "hard" );
    if ( party >= 2 )
        pct += drn_num( "renown.marks", "party" );
    pct += dungeon_renown_tier_bonus( drn_run_tier( run_id ) );
    return lround( (double) base * pct / 100.0 );
}

/* ============================================================ bounties */

/* The kinds, saved by number: append only. */
enum
{
    DB_NONE = 0, DB_FLOORS, DB_KILLS, DB_GUARDIANS, DB_RUN, DB_FAST, DB_DEATHLESS,
    DB_SALVAGE, DB_HARD, DB_ELITES, DB_THEME, DB_RUNS, DB_HARD_RUNS, DB_N
};
#define DB_WEEKLY ( DRENOWN_BOUNTIES - 1 )

static bool drn_elites;

void dungeon_renown_enable_elites( void )
{
    drn_elites = true;
}

static uint32_t drn_mix( uint32_t h, unsigned long v )
{
    int i;

    for ( i = 0; i < 8; i++ )
    {
        h ^= (uint32_t) ( v & 0xffUL );
        h *= 16777619u;
        v >>= 8;
    }
    return h;
}

static uint32_t drn_rand( uint32_t *s )
{
    uint32_t x = *s;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static int drn_pick( uint32_t *s, int n )
{
    return n <= 1 ? 0 : (int) ( drn_rand( s ) % (uint32_t) n );
}

static uint32_t drn_seed( long when, int serial, uint32_t salt )
{
    uint32_t s = drn_mix( drn_mix( 2166136261u ^ salt, (unsigned long) when ),
                          (unsigned long) (unsigned int) serial );

    return s != 0 ? s : 1u;
}

static int drn_goal( int kind, uint32_t *s, bool weekly )
{
    switch ( kind )
    {
    case DB_FLOORS:    return weekly ? 15 + 5 * drn_pick( s, 2 ) : 3 + drn_pick( s, 4 );
    case DB_KILLS:     return weekly ? 150 + 50 * drn_pick( s, 3 ) : 20 + 5 * drn_pick( s, 5 );
    case DB_GUARDIANS: return weekly ? 8 + drn_pick( s, 5 ) : 2 + drn_pick( s, 3 );
    case DB_SALVAGE:   return 3 + drn_pick( s, 4 );
    case DB_ELITES:    return 3 + drn_pick( s, 4 );
    case DB_RUNS:      return 4 + drn_pick( s, 3 );
    case DB_HARD_RUNS: return 3;
    default:           return 1;
    }
}

static bool drn_hard_open( CHAR_DATA *ch )
{
    return ch->pcdata->dungeon_best > 0;
}

/* The themes a weekly may name: the themes row's, weight above 0, loaded. */
static int drn_themes( const char *keys[], int max )
{
    const DTUNE_TABLE *t = dungeon_tuning_table();
    const DTUNE_ROW *r = t != NULL ? dtune_find( t, "themes" ) : NULL;
    int i, n = 0;
    double v = 0.0;

    for ( i = 0; r != NULL && i + 1 < r->ntok && n < max; i += 2 )
        if ( drn_number( r->tok[i + 1], &v ) && v > 0.0
        &&   strlen( r->tok[i] ) < 16 && dungeon_renown_theme_loaded( r->tok[i] ) )
            keys[n++] = r->tok[i];
    return n;
}

static void drn_draw_daily( CHAR_DATA *ch, long day )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    uint32_t s = drn_seed( day, ch->pcdata->serial, 0x44u );
    int pool[DB_N], n = 0, slot;

    pool[n++] = DB_FLOORS;
    pool[n++] = DB_KILLS;
    pool[n++] = DB_GUARDIANS;
    pool[n++] = DB_RUN;
    pool[n++] = DB_FAST;
    pool[n++] = DB_DEATHLESS;
    pool[n++] = DB_SALVAGE;
    if ( drn_hard_open( ch ) )
        pool[n++] = DB_HARD;
    if ( drn_elites )
        pool[n++] = DB_ELITES;
    for ( slot = 0; slot < DB_WEEKLY; slot++ )
    {
        int k = drn_pick( &s, n );

        r->bounty_kind[slot] = pool[k];
        pool[k] = pool[--n];
        r->bounty_goal[slot] = drn_goal( r->bounty_kind[slot], &s, false );
        r->bounty_have[slot] = 0;
        r->bounty_done &= ~( 1 << slot );
    }
    r->bounty_day = day;
}

static void drn_draw_weekly( CHAR_DATA *ch, long week )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    uint32_t s = drn_seed( week, ch->pcdata->serial, 0x57u );
    const char *keys[16];
    int pool[DB_N], n = 0, nthemes = drn_themes( keys, 16 );

    pool[n++] = DB_RUNS;
    pool[n++] = DB_FLOORS;
    pool[n++] = DB_GUARDIANS;
    pool[n++] = DB_KILLS;
    if ( nthemes > 0 )
        pool[n++] = DB_THEME;
    if ( drn_hard_open( ch ) )
        pool[n++] = DB_HARD_RUNS;
    r->bounty_kind[DB_WEEKLY] = pool[drn_pick( &s, n )];
    r->bounty_goal[DB_WEEKLY] = drn_goal( r->bounty_kind[DB_WEEKLY], &s, true );
    r->bounty_have[DB_WEEKLY] = 0;
    r->bounty_theme[0] = '\0';
    if ( r->bounty_kind[DB_WEEKLY] == DB_THEME )
        toc_strlcpy( r->bounty_theme, keys[drn_pick( &s, nthemes )], sizeof(r->bounty_theme) );
    r->bounty_done &= ~( 1 << DB_WEEKLY );
    r->bounty_week = week;
}

/* Today's and this week's drawn, if they were not yet. */
static void drn_bounty_fresh( CHAR_DATA *ch )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    long day = drn_today();

    if ( r == NULL )
        return;
    if ( r->bounty_day != day )
        drn_draw_daily( ch, day );
    if ( r->bounty_week != drn_week_of( day ) )
        drn_draw_weekly( ch, drn_week_of( day ) );
}

static const char *drn_theme_words( const char *key, char *buf, size_t size )
{
    static const struct { const char *key, *words; } named[] =
    {
        { "crypt", "a crypt" }, { "cave", "a cave" }, { "frost", "a frozen deep" },
        { "ember", "an ember deep" }, { "drowned", "a drowned temple" },
        { "fungal", "fungal caverns" }, { "forge", "a dwarven forge" },
        { "jungle", "a jungle temple" }, { "bandit", "a bandit fortress" },
        { "void", "a dungeon in the void" },
    };
    size_t i;

    for ( i = 0; i < sizeof(named) / sizeof(named[0]); i++ )
        if ( !str_cmp( key, named[i].key ) )
            return named[i].words;
    snprintf( buf, size, "a %.15s dungeon", key );
    return buf;
}

static void drn_bounty_text( const DUNGEON_RENOWN_DATA *r, int i, char *out, size_t size )
{
    int goal = r->bounty_goal[i];
    char theme[48];

    switch ( r->bounty_kind[i] )
    {
    case DB_FLOORS:
        snprintf( out, size, "Clear %d dungeon floor%s.", goal, goal == 1 ? "" : "s" );
        break;
    case DB_KILLS:
        snprintf( out, size, "Slay %d dungeon creatures.", goal );
        break;
    case DB_GUARDIANS:
        snprintf( out, size, "Slay %d floor guardians.", goal );
        break;
    case DB_RUN:
        snprintf( out, size, "Complete a dungeon." );
        break;
    case DB_FAST:
        snprintf( out, size, "Complete a dungeon in under %ld minutes.",
                  drn_whole( "renown.bounty", "fast_minutes" ) );
        break;
    case DB_DEATHLESS:
        snprintf( out, size, "Complete a dungeon without dying in it." );
        break;
    case DB_SALVAGE:
        snprintf( out, size, "Salvage %d dungeon pieces at Mirabel's bench.", goal );
        break;
    case DB_HARD:
        snprintf( out, size, "Complete a Hard dungeon." );
        break;
    case DB_ELITES:
        snprintf( out, size, "Slay %d champions or elites.", goal );
        break;
    case DB_THEME:
        snprintf( out, size, "Complete %s.", drn_theme_words( r->bounty_theme, theme,
                                                              sizeof(theme) ) );
        break;
    case DB_RUNS:
        snprintf( out, size, "Complete %d dungeons.", goal );
        break;
    case DB_HARD_RUNS:
        snprintf( out, size, "Complete %d Hard dungeons.", goal );
        break;
    default:
        snprintf( out, size, "Nothing." );
        break;
    }
}

/* Quest points from a bounty: at 50 and above through the dungeons' own
   daily cap (qp.hero daily_full/daily_half), as a floor's are. */
static int drn_pay_qp( CHAR_DATA *ch, int amount )
{
    char buf[128];

    if ( amount <= 0 )
        return 0;
    if ( ch->level >= 50 )
    {
        const DUNGEON_TUNING *tu = dungeon_tuning_now();
        long today = drn_today();
        int counted;

        if ( ch->pcdata->dungeon_qp_day != today )
        {
            ch->pcdata->dungeon_qp_day = today;
            ch->pcdata->dungeon_qp_today = 0;
        }
        counted = ch->pcdata->dungeon_qp_today;
        amount = dqp_hero_capped( amount, &counted, tu->qp_daily_full, tu->qp_daily_half );
        ch->pcdata->dungeon_qp_today = counted;
    }
    if ( ch->questpoints < 0 )
        ch->questpoints = 0;
    amount = UMIN( amount, INT_MAX - ch->questpoints );
    if ( amount <= 0 )
        return 0;
    ch->questpoints += amount;
    /* Never the streak, the gamble or the quest count (dungeon_pay_qp). */
    diary_quest_points( ch, amount );
    watch_log( ch, "dungeon quest points: %d (a bounty)", amount );
    snprintf( buf, sizeof(buf), "{0CYou earn %d quest point%s (a bounty).{00\n\r", amount,
              amount == 1 ? "" : "s" );
    send_to_char( buf, ch );
    return amount;
}

/* A gem at the character's level, given and taken (gem achievements):
   mostly their class's stone, the boss's way when `signature`. */
static OBJ_DATA *drn_gem( CHAR_DATA *ch, bool signature )
{
    int level = URANGE( 1, ch->level, DRN_LEVELS ), tries;
    OBJ_DATA *gem = NULL;

    /* A vault rolls a gem one time in four (tier.vault): asked until one
       comes, then the boss's, which always gives one at the defaults. */
    for ( tries = 0; tries < 60 && gem == NULL; tries++ )
        gem = dungeon_roll_gem( ch, level, signature || tries >= 40 ? DLOOT_BOSS : DLOOT_VAULT );
    if ( gem == NULL )
        return NULL;
    obj_to_char( gem, ch );
    dungeon_loot_taken( ch, gem );
    return gem;
}

static int drn_gems( CHAR_DATA *ch, int n, bool signature, char *list, size_t size )
{
    int i, made = 0;

    list[0] = '\0';
    for ( i = 0; i < n; i++ )
    {
        OBJ_DATA *gem = drn_gem( ch, signature );

        if ( gem == NULL )
            continue;
        if ( made > 0 )
            toc_strlcat( list, ", ", size );
        toc_strlcat( list, gem->short_descr, size );
        made++;
    }
    return made;
}

static void drn_bounty_pay( CHAR_DATA *ch, int slot )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    bool weekly = slot == DB_WEEKLY;
    long marks = drn_whole( "renown.bounty", weekly ? "weekly" : "marks" );
    int gems = (int) drn_whole( "renown.bounty", weekly ? "weekly_gems" : "gems" );
    int qp = (int) drn_whole( "renown.bounty", weekly ? "weekly_qp" : "qp" ), made, paid;
    char what[160], list[512], buf[MAX_STRING_LENGTH], fields[256];

    drn_bounty_text( r, slot, what, sizeof(what) );
    snprintf( buf, sizeof(buf), "{0C%s bounty complete: %s{00\n\r",
              weekly ? "The weekly" : "A daily", what );
    send_to_char( buf, ch );
    marks = drn_grant( ch, 0, marks, weekly ? "the weekly bounty" : "a bounty", false );
    made = drn_gems( ch, gems, true, list, sizeof(list) );
    if ( made > 0 )
    {
        snprintf( buf, sizeof(buf), "{0CThe warden's cache holds %s.{00\n\r", list );
        send_to_char( buf, ch );
    }
    paid = drn_pay_qp( ch, qp );
    r->bounties++;
    achievement_count( ch, ACH_CTR_DUNGEON_BOUNTIES, 1 );
    snprintf( fields, sizeof(fields), "action=bounty slot=%d kind=%d goal=%d marks=%ld gems=%d "
              "qp=%d", slot + 1, r->bounty_kind[slot], r->bounty_goal[slot], marks, made, paid );
    drn_row( ch, 0, fields );
}

/* Progress on every unpaid bounty of a kind; one that is met pays. */
static void drn_bounty_add( CHAR_DATA *ch, int kind, int n, const char *theme )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    int i;

    if ( r == NULL || n <= 0 )
        return;
    drn_bounty_fresh( ch );
    for ( i = 0; i < DRENOWN_BOUNTIES; i++ )
    {
        if ( r->bounty_kind[i] != kind || ( r->bounty_done & ( 1 << i ) ) )
            continue;
        if ( kind == DB_THEME && ( theme == NULL || str_cmp( theme, r->bounty_theme ) ) )
            continue;
        r->bounty_have[i] = UMIN( r->bounty_goal[i], r->bounty_have[i] + n );
        if ( r->bounty_have[i] >= r->bounty_goal[i] )
        {
            r->bounty_done |= 1 << i;
            drn_bounty_pay( ch, i );
        }
    }
}

/* ============================================================ the hooks */

void dungeon_renown_floor_cleared( CHAR_DATA *ch, int run_id, bool hard, int party,
                                   bool on_floor )
{
    if ( drn_of( ch ) == NULL || !on_floor )
        return;
    drn_grant( ch, run_id, drn_scaled( drn_whole( "renown.marks", "floor" ), run_id, hard, party ),
               "a floor cleared", true );
    drn_bounty_add( ch, DB_FLOORS, 1, NULL );
}

void dungeon_renown_run_complete( CHAR_DATA *ch, int run_id, bool hard, int party,
                                  const char *theme, long secs, bool on_floor, bool died )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    long amount;
    bool first;

    if ( r == NULL || !on_floor )
        return;
    amount = drn_scaled( drn_whole( "renown.marks", "run" ), run_id, hard, party );
    first = r->first_day != drn_today();
    if ( first )
    {
        r->first_day = drn_today();
        amount += drn_whole( "renown.marks", "first_day" );
    }
    drn_grant( ch, run_id, amount, first ? "the run, your first today" : "the run", true );
    drn_bounty_add( ch, DB_RUN, 1, NULL );
    drn_bounty_add( ch, DB_RUNS, 1, NULL );
    if ( secs < drn_whole( "renown.bounty", "fast_minutes" ) * 60 )
        drn_bounty_add( ch, DB_FAST, 1, NULL );
    if ( !died )
        drn_bounty_add( ch, DB_DEATHLESS, 1, NULL );
    if ( hard )
    {
        drn_bounty_add( ch, DB_HARD, 1, NULL );
        drn_bounty_add( ch, DB_HARD_RUNS, 1, NULL );
    }
    if ( theme != NULL )
        drn_bounty_add( ch, DB_THEME, 1, theme );
}

void dungeon_renown_kill( CHAR_DATA *ch, int kind )
{
    if ( drn_of( ch ) == NULL )
        return;
    switch ( kind )
    {
    case DROLE_TRASH:
    case DROLE_BOSS:
        drn_bounty_add( ch, DB_KILLS, 1, NULL );
        break;
    case DROLE_MINI:
        drn_bounty_add( ch, DB_KILLS, 1, NULL );
        drn_bounty_add( ch, DB_GUARDIANS, 1, NULL );
        break;
    case DRENOWN_KILL_ELITE:
        /* The kill itself was counted already: an elite is a floor's
           creature and dungeon_death passes it as DROLE_TRASH (review,
           Dec 4, 2026: it counted twice). */
        drn_bounty_add( ch, DB_ELITES, 1, NULL );
        break;
    default:
        break;      /* a summoner's add counts for nothing */
    }
}

void dungeon_renown_salvaged( CHAR_DATA *ch )
{
    drn_bounty_add( ch, DB_SALVAGE, 1, NULL );
}

static int drn_bounties_done_today( const DUNGEON_RENOWN_DATA *r )
{
    int i, n = 0;

    for ( i = 0; i < DB_WEEKLY; i++ )
        if ( r->bounty_done & ( 1 << i ) )
            n++;
    return n;
}

void dungeon_renown_status( CHAR_DATA *ch )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    char buf[MAX_STRING_LENGTH];

    if ( r == NULL || !dungeon_is_open() )
        return;
    drn_new_day( r );
    drn_bounty_fresh( ch );
    snprintf( buf, sizeof(buf), "Dungeon Marks: %ld (%ld of the %ld a day allows earned today).  "
              "Bounties: %d of 3 done today, the weekly %s (BOUNTY).\n\r", r->marks, r->today,
              drn_whole( "renown.marks", "daily_cap" ), drn_bounties_done_today( r ),
              ( r->bounty_done & ( 1 << DB_WEEKLY ) ) ? "done" : "not yet" );
    send_to_char( buf, ch );
}

/* ============================================================ BOUNTY */

void do_bounty( CHAR_DATA *ch, char *argument )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    char buf[MAX_STRING_LENGTH], line[256], what[160], until[48];
    long day = drn_today(), week = drn_week_of( day );
    int i;

    UNUSED_PARAM(argument);
    if ( r == NULL )
        return;
    drn_bounty_fresh( ch );
    drn_until( ( day + 1 ) * 86400 - (long) current_time, until, sizeof(until) );
    snprintf( buf, sizeof(buf), "Today's bounties (new ones at midnight UTC, in %s):\n\r", until );
    for ( i = 0; i < DRENOWN_BOUNTIES; i++ )
    {
        if ( i == DB_WEEKLY )
        {
            drn_until( ( ( week + 1 ) * 7 - 3 ) * 86400 - (long) current_time, until,
                       sizeof(until) );
            snprintf( line, sizeof(line), "This week's bounty (a new one on Monday, in %s):\n\r",
                      until );
            toc_strlcat( buf, line, sizeof(buf) );
        }
        drn_bounty_text( r, i, what, sizeof(what) );
        if ( r->bounty_done & ( 1 << i ) )
            snprintf( line, sizeof(line), "  %d) %-52s done, paid.\n\r", i + 1, what );
        else
            snprintf( line, sizeof(line), "  %d) %-52s %d/%d\n\r", i + 1, what, r->bounty_have[i],
                      r->bounty_goal[i] );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    snprintf( line, sizeof(line), "A daily bounty pays %ld Dungeon Marks, %ld gem%s and %ld quest "
              "points; the weekly %ld Marks, %ld gems and %ld quest points.  HELP BOUNTY.\n\r",
              drn_whole( "renown.bounty", "marks" ), drn_whole( "renown.bounty", "gems" ),
              drn_whole( "renown.bounty", "gems" ) == 1 ? "" : "s",
              drn_whole( "renown.bounty", "qp" ), drn_whole( "renown.bounty", "weekly" ),
              drn_whole( "renown.bounty", "weekly_gems" ),
              drn_whole( "renown.bounty", "weekly_qp" ) );
    toc_strlcat( buf, line, sizeof(buf) );
    send_to_char( buf, ch );
}

/* ============================================================ the shop */

enum { W_POUCH, W_TOKEN, W_SCROLL, W_CACHE, W_DRAUGHT, W_TITLE, W_N };

static const struct drn_ware
{
    const char *key;
    const char *words;      /* every word BUY knows it by, whole */
} drn_wares[W_N] =
{
    { "pouch",   "pouch pouches" },
    { "token",   "token tokens" },
    { "scroll",  "scroll scrolls" },
    { "cache",   "cache caches" },
    { "draught", "draught draughts potion potions" },
    { "title",   "title titles" },
};

/* The Warden's titles, by the word BUY TITLE and MARKS TITLE take. A title
   that starts with a comma follows the name without a space (set_title).
   A bit each in DUNGEON_RENOWN_DATA.titles: append only. */
static const struct { const char *key, *title; } drn_title_list[] =
{
    { "deepwalker", "the Deep-Walker" },
    { "lantern",    "the Warden's Lantern" },
    { "stair",      "of the Sealed Stair" },
    { "delver",     "the Unbowed Delver" },
    { "bane",       ", Bane of the Deep" },
};
#define DRN_NTITLES ( (int) ( sizeof(drn_title_list) / sizeof(drn_title_list[0]) ) )

static CHAR_DATA *drn_mob_here( CHAR_DATA *ch, int vnum )
{
    CHAR_DATA *mob;

    if ( ch == NULL || ch->in_room == NULL )
        return NULL;
    for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
        if ( IS_NPC(mob) && mob->pIndexData != NULL && mob->pIndexData->vnum == vnum
        &&   IS_AWAKE(mob) )
            return mob;
    return NULL;
}

/* Hollis Vane trading, unless a real shopkeeper stands here too. */
static CHAR_DATA *drn_warden( CHAR_DATA *ch )
{
    CHAR_DATA *mob;

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL )
        return NULL;
    for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
        if ( IS_NPC(mob) && mob->pIndexData != NULL && mob->pIndexData->pShop != NULL )
            return NULL;
    return drn_mob_here( ch, MOB_VNUM_DUNGEON_WARDEN );
}

static int drn_ware_named( const char *word )
{
    int w;

    if ( word == NULL || word[0] == '\0' )
        return -1;
    for ( w = 0; w < W_N; w++ )
    {
        char words[64], one[MAX_INPUT_LENGTH], *p = words;

        toc_strlcpy( words, drn_wares[w].words, sizeof(words) );
        while ( *p != '\0' )
        {
            p = one_argument( p, one );
            if ( !str_cmp( one, word ) )
                return w;
        }
    }
    return -1;
}

static long drn_price( int w )
{
    return drn_whole( "renown.shop", drn_wares[w].key );
}

static void drn_ware_text( int w, char *out, size_t size )
{
    switch ( w )
    {
    case W_POUCH:
        snprintf( out, size, "a gem pouch: %ld gems of your level", drn_whole( "renown.shop",
                                                                             "pouch_gems" ) );
        break;
    case W_TOKEN:
        snprintf( out, size, "a socket token: ADD SOCKET at Mirabel takes it, not coin" );
        break;
    case W_SCROLL:
        snprintf( out, size, "a portal scroll: one more DUNGEON PORTAL on a floor" );
        break;
    case W_CACHE:
        snprintf( out, size, "the warden's cache: a rare piece made for your class (%g%% an "
                  "epic)", drn_num( "renown.shop", "cache_epic" ) );
        break;
    case W_DRAUGHT:
        snprintf( out, size, "%ld healing draughts of your level", drn_whole( "renown.shop",
                                                                            "draughts" ) );
        break;
    default:
        snprintf( out, size, "a title of the deep (BUY TITLE shows them)" );
        break;
    }
}

static void drn_list( CHAR_DATA *ch )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    char buf[MAX_STRING_LENGTH], line[256], what[160];
    int w;

    if ( r == NULL )
        return;
    snprintf( buf, sizeof(buf), "Hollis Vane trades for Dungeon Marks; you have %ld.\n\r"
              "[Marks] Ware\n\r", r->marks );
    for ( w = 0; w < W_N; w++ )
    {
        drn_ware_text( w, what, sizeof(what) );
        snprintf( line, sizeof(line), "[%5ld] %-8s %s.\n\r", drn_price( w ), drn_wares[w].key,
                  what );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    toc_strlcat( buf, "BUY <ware> [count] in his hall; BUY TITLE <name> for a title.  HELP "
                 "MARKS.\n\r", sizeof(buf) );
    send_to_char( buf, ch );
}

bool dungeon_renown_shop_list( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    if ( IS_NPC(ch) || drn_warden( ch ) == NULL )
        return false;
    one_argument( argument, arg );
    if ( !str_cmp( arg, "marks" ) || !str_cmp( arg, "warden" ) || !str_cmp( arg, "hollis" )
    ||   drn_ware_named( arg ) >= 0
    ||   ( arg[0] == '\0' && drn_mob_here( ch, MOB_VNUM_DUNGEON_JEWELER ) == NULL ) )
    {
        drn_list( ch );
        return true;
    }
    return false;
}

void dungeon_renown_shop_hint( CHAR_DATA *ch )
{
    if ( !IS_NPC(ch) && drn_warden( ch ) != NULL )
        send_to_char( "Hollis Vane trades for Dungeon Marks: LIST MARKS.\n\r", ch );
}

/* A healing draught of the level, as a dungeon drops one. */
static OBJ_DATA *drn_draught( int level )
{
    OBJ_INDEX_DATA *p = get_obj_index( OBJ_VNUM_DUNGEON_POTION );
    OBJ_DATA *obj;
    const char *spell = level < 15 ? "cure light" : level < 30 ? "cure serious"
                      : level < 45 ? "cure critical" : "heal";
    const char *name = level < 15 ? "a pale healing draught" : level < 30 ? "a healing draught"
                     : level < 45 ? "a strong healing draught" : "a draught of deep healing";
    char buf[128];
    int sn = skill_lookup( spell );

    if ( p == NULL || sn <= 0 )
        return NULL;
    level = URANGE( 1, level, DRN_LEVELS );
    obj = create_object( p, -level );
    obj->level = (sh_int) level;
    obj->value[0] = level;
    obj->value[1] = sn;
    obj->value[2] = -1;
    obj->value[3] = -1;
    obj->value[4] = DRAUGHT_HEAL;
    obj->name = str_dup( "draught potion healing" );
    obj->short_descr = str_dup( name );
    snprintf( buf, sizeof(buf), "%s lies here.", name );
    buf[0] = UPPER( buf[0] );
    obj->description = str_dup( buf );
    obj->cost = dloot_kill_value( level ) / 2;
    return obj;
}

/* The warden's cache: a rare piece, an epic cache_epic percent of the
   time, at the buyer's level, made for their class (dungeon_roll_loot
   holds it under its quality's share of the ceiling). Rare pieces are
   made for another class aim.offclass percent of the time: rolled again
   until one is the buyer's. */
static OBJ_DATA *drn_cache_piece( CHAR_DATA *ch )
{
    int quality = number_range( 1, 10000 ) <= (int) lround( 100 * drn_num( "renown.shop",
                                                                         "cache_epic" ) )
                ? DQUALITY_EPIC : DQUALITY_RARE;
    int level = URANGE( 1, ch->level, DRN_LEVELS ), tries;
    OBJ_DATA *obj = NULL;

    for ( tries = 0; tries < 20; tries++ )
    {
        if ( obj != NULL )
            extract_obj( obj );
        if ( ( obj = dungeon_roll_loot( ch, level, DLOOT_VAULT, quality ) ) == NULL )
            return NULL;
        if ( dloot_aim_class( obj, NULL ) == ch->class )
            break;
    }
    return obj;
}

static OBJ_DATA *drn_goods( int vnum )
{
    OBJ_INDEX_DATA *p = get_obj_index( vnum );

    return p != NULL ? create_object( p, 0 ) : NULL;
}

static void drn_wear_title( CHAR_DATA *ch, int t )
{
    char title[64], buf[160];

    toc_strlcpy( title, drn_title_list[t].title, sizeof(title) );
    set_title( ch, title );
    ch->pcdata->title_custom = true;
    snprintf( buf, sizeof(buf), "You are %s%s now.\n\r", ch->name, ch->pcdata->title );
    send_to_char( buf, ch );
}

static int drn_title_named( const char *word )
{
    int t;

    for ( t = 0; t < DRN_NTITLES && word[0] != '\0'; t++ )
        if ( !str_prefix( word, drn_title_list[t].key ) )
            return t;
    return -1;
}

static void drn_titles_shown( CHAR_DATA *ch, bool owned_only )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    char buf[MAX_STRING_LENGTH], line[160];
    int t;

    snprintf( buf, sizeof(buf), "%s\n\r", owned_only ? "Your Warden's titles:"
              : "The Warden's titles, for Dungeon Marks:" );
    for ( t = 0; t < DRN_NTITLES; t++ )
    {
        if ( owned_only && !( r->titles & ( 1 << t ) ) )
            continue;
        snprintf( line, sizeof(line), "  %-11s %s%s%s\n\r", drn_title_list[t].key, ch->name,
                  drn_title_list[t].title[0] == ',' ? "" : " ", drn_title_list[t].title );
        if ( !owned_only && ( r->titles & ( 1 << t ) ) )
            snprintf( line, sizeof(line), "  %-11s %s%s%s (yours)\n\r", drn_title_list[t].key,
                      ch->name, drn_title_list[t].title[0] == ',' ? "" : " ",
                      drn_title_list[t].title );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    if ( owned_only )
        toc_strlcat( buf, "MARKS TITLE <name> wears one again; TITLE DEFAULT goes back to your "
                     "class title.\n\r", sizeof(buf) );
    else
    {
        snprintf( line, sizeof(line), "BUY TITLE <name> at Hollis Vane, %ld Marks each; one "
                  "bought is yours to wear again for nothing.\n\r", drn_price( W_TITLE ) );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    send_to_char( buf, ch );
}

static bool drn_title_refused( CHAR_DATA *ch )
{
    if ( IS_SET( ch->comm, COMM_NOTITLE ) )
    {
        send_to_char( "Your title command has been revoked.\n\r", ch );
        return true;
    }
    if ( ch->pcdata->on_quest )
    {
        send_to_char( "You can't change your title while on a Hero Quest.\n\r", ch );
        return true;
    }
    return false;
}

static void drn_buy_title( CHAR_DATA *ch, char *rest )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    char word[MAX_INPUT_LENGTH], buf[256], extra[64];
    long price = drn_price( W_TITLE );
    int t;

    one_argument( rest, word );
    if ( word[0] == '\0' || ( t = drn_title_named( word ) ) < 0 )
    {
        drn_titles_shown( ch, false );
        return;
    }
    if ( r->titles & ( 1 << t ) )
    {
        send_to_char( "That title is yours already: MARKS TITLE wears it again.\n\r", ch );
        return;
    }
    if ( drn_title_refused( ch ) )
        return;
    if ( r->marks < price )
    {
        snprintf( buf, sizeof(buf), "A title is %ld Dungeon Marks; you have %ld.\n\r", price,
                  r->marks );
        send_to_char( buf, ch );
        return;
    }
    snprintf( extra, sizeof(extra), "ware=title title=%s", drn_title_list[t].key );
    drn_spend( ch, price, "buy", extra );
    r->titles |= 1 << t;
    send_to_char( "Hollis Vane writes your name in his ledger, with a new title beside it.\n\r",
                  ch );
    drn_wear_title( ch, t );
}

static void drn_buy( CHAR_DATA *ch, CHAR_DATA *warden, int w, char *rest, int count )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    char buf[MAX_STRING_LENGTH], list[1024], extra[96];
    long price, total;
    int items, i, made = 0, level = URANGE( 1, ch->level, DRN_LEVELS );

    if ( w == W_TITLE )
    {
        drn_buy_title( ch, rest );
        return;
    }
    count = URANGE( 1, count, 10 );
    price = drn_price( w );
    total = price * count;
    if ( r->marks < total )
    {
        snprintf( buf, sizeof(buf), "That comes to %ld Dungeon Marks; you have %ld.\n\r", total,
                  r->marks );
        send_to_char( buf, ch );
        return;
    }
    items = count * ( w == W_POUCH ? (int) drn_whole( "renown.shop", "pouch_gems" )
                    : w == W_DRAUGHT ? (int) drn_whole( "renown.shop", "draughts" ) : 1 );
    if ( ch->carry_number + items > can_carry_n( ch ) )
    {
        send_to_char( "You can't carry that many items.\n\r", ch );
        return;
    }
    /* The goods are made first and only what was handed over is paid for
       (review, Dec 3, 2026: a missing template or a roll that made nothing
       took the Marks anyway). */
    list[0] = '\0';
    for ( i = 0; i < count; i++ )
    {
        OBJ_DATA *obj;
        int k;

        switch ( w )
        {
        case W_POUCH:
            {
                char some[512];

                made += drn_gems( ch, (int) drn_whole( "renown.shop", "pouch_gems" ), false, some,
                                  sizeof(some) );
                if ( some[0] != '\0' )
                {
                    if ( list[0] != '\0' )
                        toc_strlcat( list, ", ", sizeof(list) );
                    toc_strlcat( list, some, sizeof(list) );
                }
            }
            break;
        case W_TOKEN:
        case W_SCROLL:
            if ( ( obj = drn_goods( w == W_TOKEN ? OBJ_VNUM_RENOWN_TOKEN
                                                 : OBJ_VNUM_RENOWN_SCROLL ) ) != NULL )
            {
                obj_to_char( obj, ch );
                act( "$N hands you $p.", ch, obj, warden, TO_CHAR );
                made++;
            }
            break;
        case W_CACHE:
            if ( ( obj = drn_cache_piece( ch ) ) != NULL )
            {
                obj_to_char( obj, ch );
                act( "$N opens the warden's cache for you: $p.", ch, obj, warden, TO_CHAR );
                dungeon_loot_taken( ch, obj );   /* an epic binds; the finds' achievements */
                dungeon_upgrade_line( ch, obj );
                made++;
            }
            break;
        case W_DRAUGHT:
            for ( k = 0; k < (int) drn_whole( "renown.shop", "draughts" ); k++ )
                if ( ( obj = drn_draught( level ) ) != NULL )
                {
                    obj_to_char( obj, ch );
                    made++;
                }
            break;
        default:
            break;
        }
    }
    if ( made == 0 )
    {
        bug( "dungeon_renown: a %d bought made nothing.", w );
        send_to_char( "Hollis Vane searches his shelves and finds none to give you.  No Dungeon "
                      "Marks are taken.\n\r", ch );
        return;
    }
    if ( w == W_DRAUGHT )
    {
        snprintf( buf, sizeof(buf), "Hollis Vane hands you %d healing draught%s.\n\r", made,
                  made == 1 ? "" : "s" );
        send_to_char( buf, ch );
    }
    if ( w == W_POUCH )
    {
        snprintf( buf, sizeof(buf), "Hollis Vane hands you %s; in %s: %s.\n\r",
                  count == 1 ? "a gem pouch" : "gem pouches", count == 1 ? "it" : "them",
                  list[0] != '\0' ? list : "nothing at all" );
        send_to_char( buf, ch );
    }
    /* Short of what was paid for: the undelivered share is not charged
       (rounded in the buyer's favour). */
    if ( made < items )
    {
        total = total * made / items;
        snprintf( extra, sizeof(extra), "ware=%s count=%d made=%d of=%d", drn_wares[w].key,
                  count, made, items );
        send_to_char( "Hollis Vane comes up short and charges only for what he hands over.\n\r",
                      ch );
    }
    else
        snprintf( extra, sizeof(extra), "ware=%s count=%d", drn_wares[w].key, count );
    drn_spend( ch, total, "buy", extra );
    snprintf( buf, sizeof(buf), "%ld Dungeon Mark%s spent; %ld left.\n\r", total,
              total == 1 ? "" : "s", r->marks );
    send_to_char( buf, ch );
    act( "$n trades with Hollis Vane.", ch, NULL, NULL, TO_ROOM );
}

bool dungeon_renown_shop_buy( CHAR_DATA *ch, char *argument, int count )
{
    char word[MAX_INPUT_LENGTH];
    CHAR_DATA *warden;
    char *rest;
    int w;

    if ( IS_NPC(ch) || ( warden = drn_warden( ch ) ) == NULL )
        return false;
    rest = one_argument( argument, word );
    if ( ( w = drn_ware_named( word ) ) < 0 )
        return false;
    drn_buy( ch, warden, w, rest, count );
    return true;
}

/* A Warden's good carried (not in a bag), seen. */
static OBJ_DATA *drn_carried( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( obj->wear_loc == WEAR_NONE && obj->pIndexData != NULL
        &&   obj->pIndexData->vnum == vnum && can_see_obj( ch, obj ) )
            return obj;
    return NULL;
}

bool dungeon_renown_token_pays( CHAR_DATA *ch, CHAR_DATA *jeweler, OBJ_DATA *obj )
{
    OBJ_DATA *token;
    char buf[256], fields[200];
    int ids[DLOOT_MAX_SOCKETS + 4], n;

    if ( IS_NPC(ch) || ( token = drn_carried( ch, OBJ_VNUM_RENOWN_TOKEN ) ) == NULL )
        return false;
    if ( !dloot_socket_add( obj ) )
        return false;
    act( "You hand $N a warden's socket token; she cuts a new socket into $p.", ch, obj,
         jeweler, TO_CHAR );
    act( "$n has Mirabel cut a socket into $p.", ch, obj, NULL, TO_ROOM );
    extract_obj( token );
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    snprintf( buf, sizeof(buf), "It has %d socket%s now.\n\r", n, n == 1 ? "" : "s" );
    send_to_char( buf, ch );
    if ( !is_staff( ch ) && ch->pcdata != NULL )
    {
        snprintf( fields, sizeof(fields), "serial=%d action=add-socket gem=0 item_level=%d "
                  "quality=%d fee=0 token=1", ch->pcdata->serial, obj->level,
                  dloot_quality( obj ) );
        dungeon_summary_row( "jeweler", 0, fields );
    }
    return true;
}

bool dungeon_renown_portal_scroll( CHAR_DATA *ch )
{
    OBJ_DATA *scroll;

    if ( IS_NPC(ch) || ( scroll = drn_carried( ch, OBJ_VNUM_RENOWN_SCROLL ) ) == NULL )
        return false;
    act( "You read $p, and it crumbles: the way home may open here again.", ch, scroll, NULL,
         TO_CHAR );
    extract_obj( scroll );
    return true;
}

/* ============================================================ MARKS */

static void drn_marks_shown( CHAR_DATA *ch )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    char buf[MAX_STRING_LENGTH], until[48];

    drn_new_day( r );
    drn_until( ( drn_today() + 1 ) * 86400 - (long) current_time, until, sizeof(until) );
    snprintf( buf, sizeof(buf),
              "You have %ld Dungeon Mark%s: %ld earned today of the %ld a day allows (a new day "
              "in %s); %ld earned and %ld spent in all.\n\r"
              "A floor cleared pays %ld, a finished run %ld and your first of the day %ld more;"
              " Hard +%g%%, a party of two or more +%g%%.  Bounties pay on top (BOUNTY).\n\r"
              "Spend them with Hollis Vane in the warden's hall (LIST MARKS, BUY), or on "
              "REFORGE at Mirabel's bench.  HELP MARKS.\n\r",
              r->marks, r->marks == 1 ? "" : "s", r->today,
              drn_whole( "renown.marks", "daily_cap" ), until, r->earned, r->spent,
              drn_whole( "renown.marks", "floor" ), drn_whole( "renown.marks", "run" ),
              drn_whole( "renown.marks", "first_day" ), drn_num( "renown.marks", "hard" ),
              drn_num( "renown.marks", "party" ) );
    send_to_char( buf, ch );
}

static void drn_marks_set( CHAR_DATA *ch, char *argument )
{
    char name[MAX_INPUT_LENGTH], num[MAX_INPUT_LENGTH], buf[160];
    CHAR_DATA *victim;
    long n;

    argument = one_argument( argument, name );
    one_argument( argument, num );
    if ( get_trust( ch ) < L5 )
    {
        send_to_char( "Setting Dungeon Marks wants trust 65.\n\r", ch );
        return;
    }
    if ( name[0] == '\0' || !parse_long( num, 0, 10000000L, &n ) )
    {
        send_to_char( "DUNGEON MARKS SET <player> <0-10000000>.\n\r", ch );
        return;
    }
    if ( ( victim = get_char_world( ch, name ) ) == NULL || IS_NPC(victim )
    ||   victim->pcdata == NULL )
    {
        send_to_char( "No player by that name is here.\n\r", ch );
        return;
    }
    victim->pcdata->renown.marks = n;
    snprintf( buf, sizeof(buf), "%s has %ld Dungeon Marks now.\n\r", victim->name, n );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "%s sets %s's Dungeon Marks to %ld.", ch->name, victim->name, n );
    wizinfo( buf, LEVEL_IMMORTAL );
    log_string( buf );
}

void do_marks( CHAR_DATA *ch, char *argument )
{
    char word[MAX_INPUT_LENGTH];
    CHAR_DATA *warden;
    int t, w;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    argument = one_argument( argument, word );
    if ( word[0] == '\0' )
    {
        drn_marks_shown( ch );
        return;
    }
    if ( !str_cmp( word, "set" ) && is_staff( ch ) )
    {
        drn_marks_set( ch, argument );
        return;
    }
    if ( !str_cmp( word, "shop" ) || !str_cmp( word, "list" ) )
    {
        drn_list( ch );
        return;
    }
    if ( !str_cmp( word, "buy" ) )
    {
        if ( ( warden = drn_warden( ch ) ) == NULL )
        {
            send_to_char( "Hollis Vane trades in the warden's hall: from the centre of the Oak "
                          "Tree Square, DOWN then EAST.\n\r", ch );
            return;
        }
        argument = one_argument( argument, word );
        if ( ( w = drn_ware_named( word ) ) < 0 )
        {
            drn_list( ch );
            return;
        }
        drn_buy( ch, warden, w, argument, 1 );
        return;
    }
    if ( !str_cmp( word, "title" ) || !str_cmp( word, "titles" ) )
    {
        one_argument( argument, word );
        if ( word[0] == '\0' )
            drn_titles_shown( ch, true );
        else if ( ( t = drn_title_named( word ) ) < 0
             ||   !( ch->pcdata->renown.titles & ( 1 << t ) ) )
            send_to_char( "That is not a Warden's title of yours: MARKS TITLE lists them.\n\r",
                          ch );
        else if ( !drn_title_refused( ch ) )
            drn_wear_title( ch, t );
        return;
    }
    send_to_char( "MARKS, MARKS SHOP, MARKS BUY <ware>, MARKS TITLE [name].  HELP MARKS.\n\r", ch );
}

bool dungeon_renown_command( CHAR_DATA *ch, const char *arg, char *argument )
{
    if ( !str_cmp( arg, "marks" ) )
    {
        do_marks( ch, argument );
        return true;
    }
    if ( !str_cmp( arg, "bounty" ) || !str_cmp( arg, "bounties" ) )
    {
        do_bounty( ch, argument );
        return true;
    }
    return false;
}

/* ============================================================ REFORGE */

typedef struct drn_affix
{
    sh_int apply;
    int    slots;           /* 0 any, 1 armour, 2 weapon, 3 jewel */
    int    min, max;        /* at levels 1 and 59 */
    int    w[MAX_CLASS];    /* by class index */
} DRN_AFFIX;

static DRN_AFFIX drn_affix[DRN_AFFIXES];
static int drn_naffix;
static bool drn_affix_read;

static sh_int drn_apply_named( const char *name )
{
    static const struct { const char *name; sh_int apply; } table[] =
    {
        { "damroll", APPLY_DAMROLL }, { "hitroll", APPLY_HITROLL }, { "hp", APPLY_HIT },
        { "mana", APPLY_MANA },       { "armour", APPLY_AC },       { "saves", APPLY_SAVING_SPELL },
        { "str", APPLY_STR },         { "dex", APPLY_DEX },         { "int", APPLY_INT },
        { "wis", APPLY_WIS },         { "con", APPLY_CON },
    };
    size_t i;

    for ( i = 0; i < sizeof(table) / sizeof(table[0]); i++ )
        if ( !str_cmp( name, table[i].name ) )
            return table[i].apply;
    return -1;
}

/* affixes.dat's single-stat rows (the pairs, quality words and weapon
   flags are dungeon_loot.c's alone), read at the first REFORGE. The six
   weight columns are war thf monk cle mage necro. */
static void drn_load_affixes( void )
{
    static const int column[MAX_CLASS] = { 4, 3, 1, 0, 2, 5 };   /* by class index */
    FILE *fp;
    char line[256];

    drn_affix_read = true;
    drn_naffix = 0;
    if ( ( fp = fopen( DRN_AFFIX_FILE, "r" ) ) == NULL )
    {
        bug( "dungeon_renown: no " DRN_AFFIX_FILE "; REFORGE has nothing to roll.", 0 );
        return;
    }
    while ( fgets( line, sizeof(line), fp ) != NULL && drn_naffix < DRN_AFFIXES )
    {
        char words[16][32], *p = line;
        int n = 0, v[8], i, c;
        sh_int apply;
        bool ok = true;

        while ( n < 16 )
        {
            size_t len = 0;

            while ( *p != '\0' && isspace( (unsigned char) *p ) )
                p++;
            if ( *p == '\0' )
                break;
            while ( *p != '\0' && !isspace( (unsigned char) *p ) )
            {
                if ( len + 1 < sizeof(words[0]) )
                    words[n][len++] = *p;
                p++;
            }
            words[n][len] = '\0';
            n++;
        }
        if ( n != 12 || words[0][0] == '#' || strchr( words[3], '+' ) != NULL
        ||   ( apply = drn_apply_named( words[3] ) ) < 0 )
            continue;
        for ( i = 0; i < 8; i++ )
            if ( !parse_int( words[4 + i], 0, 1000, &v[i] ) )
                ok = false;
        if ( !ok )
            continue;
        drn_affix[drn_naffix].apply = apply;
        drn_affix[drn_naffix].slots = !str_cmp( words[2], "armor" ) ? 1
                                    : !str_cmp( words[2], "weapon" ) ? 2
                                    : !str_cmp( words[2], "jewel" ) ? 3 : 0;
        drn_affix[drn_naffix].min = v[0];
        drn_affix[drn_naffix].max = v[1];
        for ( c = 0; c < MAX_CLASS; c++ )
            drn_affix[drn_naffix].w[c] = URANGE( 0, v[2 + column[c]], 100 );
        drn_naffix++;
    }
    fclose( fp );
}

static bool drn_stat_apply( int location )
{
    switch ( location )
    {
    case APPLY_STR: case APPLY_DEX: case APPLY_INT: case APPLY_WIS: case APPLY_CON:
    case APPLY_HIT: case APPLY_MANA: case APPLY_HITROLL: case APPLY_DAMROLL: case APPLY_AC:
    case APPLY_SAVING_SPELL:
        return true;
    default:
        return false;
    }
}

/* AC and saves are better below zero (dungeon_loot.c's dl_modifier). */
static int drn_signed( int location, int amount )
{
    return location == APPLY_AC || location == APPLY_SAVING_SPELL ? -amount : amount;
}

/* A piece's stat lines -- its own affects, never a socket's stone or the
   legendary power -- in a fixed order (by apply, then amount), so the
   numbers hold however the affects were read back. */
static int drn_lines( OBJ_DATA *obj, AFFECT_DATA **out, int max )
{
    AFFECT_DATA *paf;
    int n = 0, i, j;

    for ( paf = obj->affected; paf != NULL && n < max; paf = paf->next )
        if ( paf->type == -1 && paf->bitvector == 0 && drn_stat_apply( paf->location ) )
            out[n++] = paf;
    for ( i = 1; i < n; i++ )
        for ( j = i; j > 0 && ( out[j - 1]->location > out[j]->location
                             || ( out[j - 1]->location == out[j]->location
                               && out[j - 1]->modifier > out[j]->modifier ) ); j-- )
        {
            AFFECT_DATA *swap = out[j];

            out[j] = out[j - 1];
            out[j - 1] = swap;
        }
    return n;
}

/* The amount a quality's line has at a level (dungeon_loot.c: magic 60%,
   rare 80%, epic 90%, legendary 95-100% of the row's amount there). */
static int drn_amount( int lo, int hi, int level, int quality )
{
    double pct = quality == DQUALITY_MAGIC ? 0.60 : quality == DQUALITY_RARE ? 0.80
               : quality == DQUALITY_EPIC ? 0.90 : 1.0;
    double v;

    level = URANGE( 1, level, DRN_LEVELS );
    v = ( lo + ( hi - lo ) * ( level - 1 ) / (double) ( DRN_LEVELS - 1 ) ) * pct;
    return UMAX( 1, (int) ( v + 0.5 ) );
}

static EXTRA_DESCR_DATA *drn_history( OBJ_DATA *obj )
{
    EXTRA_DESCR_DATA *ed;

    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
        if ( ed->keyword != NULL && is_name( "provenance", ed->keyword ) )
            return ed;
    return NULL;
}

/* How often a piece was reforged: its history's line. */
static int drn_reforged( OBJ_DATA *obj )
{
    EXTRA_DESCR_DATA *ed = drn_history( obj );
    const char *at;
    int n = 0;

    if ( ed == NULL || ed->description == NULL
    ||   ( at = strstr( ed->description, DRN_REFORGED ) ) == NULL )
        return 0;
    at += strlen( DRN_REFORGED );
    while ( isdigit( (unsigned char) *at ) && n < 100000 )
        n = n * 10 + ( *at++ - '0' );
    return n;
}

static void drn_reforged_set( OBJ_DATA *obj, int times )
{
    EXTRA_DESCR_DATA *ed = drn_history( obj );
    char text[MAX_STRING_LENGTH], line[96];
    const char *d, *at;

    if ( ed == NULL )
        return;
    d = ed->description != NULL ? ed->description : "";
    snprintf( line, sizeof(line), DRN_REFORGED "%d time%s.\n\r", times, times == 1 ? "" : "s" );
    if ( ( at = strstr( d, DRN_REFORGED ) ) != NULL )
    {
        const char *end = strstr( at, "\n\r" );
        size_t head = (size_t) ( at - d );

        if ( head >= sizeof(text) )
            head = sizeof(text) - 1;
        memcpy( text, d, head );
        text[head] = '\0';
        toc_strlcat( text, line, sizeof(text) );
        if ( end != NULL )
            toc_strlcat( text, end + 2, sizeof(text) );
    }
    else
    {
        toc_strlcpy( text, d, sizeof(text) );
        toc_strlcat( text, line, sizeof(text) );
    }
    free_string( ed->description );
    ed->description = str_dup( text );
}

/* One line rolled again: a single-stat affix the piece's class column
   weighs, for its slot, not already on another line; an amount between
   floor_pct of the quality's amount there and all of it; then trimmed a
   point at a time while the piece (its set stones too) scores past its
   quality's top share of the ceiling for that class -- or past what it
   scored before, if that was already more. Twelve tries, else nothing
   changes. */
static bool drn_reroll( CHAR_DATA *ch, OBJ_DATA *obj, AFFECT_DATA *paf, AFFECT_DATA **lines,
                        int nlines )
{
    int cls = dloot_aim_class( obj, ch ), quality = dloot_quality( obj ), tries;
    int floor_pct = (int) drn_whole( "renown.reforge", "floor_pct" );
    /* Item sets: a set piece keeps its set's share of the ceiling back
       (dungeon_sets.c), so a reforge never eats it. */
    double limit = dloot_ceiling_for( obj, cls )
                 * ( dloot_top_share_for( obj, quality ) - dungeon_set_reserve_pct( obj ) ) / 100.0;
    double before = dloot_score( obj, cls );
    bool weapon = obj->item_type == ITEM_WEAPON;
    bool jewel = CAN_WEAR( obj, ITEM_WEAR_FINGER ) || CAN_WEAR( obj, ITEM_WEAR_NECK )
              || CAN_WEAR( obj, ITEM_WEAR_WRIST );
    sh_int old_loc = paf->location;
    int old_mod = paf->modifier;

    if ( !drn_affix_read )
        drn_load_affixes();
    if ( cls < 0 || cls >= MAX_CLASS || limit <= 0.0 )
        return false;
    if ( before > limit )
        limit = before;
    for ( tries = 0; tries < 12; tries++ )
    {
        int w[DRN_AFFIXES], total = 0, a, i, roll, pick = -1, hi, lo, amount;

        for ( a = 0; a < drn_naffix; a++ )
        {
            const DRN_AFFIX *x = &drn_affix[a];
            bool taken = false, fits;

            for ( i = 0; i < nlines; i++ )
                if ( lines[i] != paf && lines[i]->location == x->apply )
                    taken = true;
            fits = x->slots == 0 || ( x->slots == 1 && !weapon ) || ( x->slots == 2 && weapon )
                || ( x->slots == 3 && jewel );
            w[a] = taken || !fits ? 0 : x->w[cls];
            total += w[a];
        }
        if ( total <= 0 )
            break;
        roll = number_range( 1, total );
        for ( a = 0; a < drn_naffix && pick < 0; a++ )
            if ( ( roll -= w[a] ) <= 0 )
                pick = a;
        if ( pick < 0 )
            break;
        hi = drn_amount( drn_affix[pick].min, drn_affix[pick].max, obj->level, quality );
        lo = URANGE( 1, (int) lround( hi * floor_pct / 100.0 ), hi );
        amount = number_range( lo, hi );
        paf->location = drn_affix[pick].apply;
        for ( ;; )
        {
            paf->modifier = drn_signed( paf->location, amount );
            if ( dloot_score( obj, cls ) <= limit + 1e-9 || amount <= 1 )
                break;
            amount--;
        }
        if ( dloot_score( obj, cls ) <= limit + 1e-9 )
            return true;
    }
    paf->location = old_loc;
    paf->modifier = old_mod;
    return false;
}

static const char *drn_line_words( int location, int modifier, char *buf, size_t size )
{
    snprintf( buf, size, "%s %+d", affect_loc_name( location ), modifier );
    return buf;
}

void do_reforge( CHAR_DATA *ch, char *argument )
{
    DUNGEON_RENOWN_DATA *r = drn_of( ch );
    char arg1[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], line[256];
    char price[64], was[64], now[64], fields[256];
    AFFECT_DATA *lines[DRN_LINES];
    CHAR_DATA *jeweler;
    OBJ_DATA *obj;
    int n, i, times, most, quality = -1, pick = 0;
    sh_int old_loc;
    int old_mod;
    long marks, coin;

    if ( r == NULL )
        return;
    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );
    if ( ( jeweler = drn_mob_here( ch, MOB_VNUM_DUNGEON_JEWELER ) ) == NULL )
    {
        send_to_char( "Only a jeweler reforges: Mirabel Ashgrove, in the Dungeon Warden's "
                      "hall.\n\r", ch );
        return;
    }
    if ( arg1[0] == '\0' )
    {
        send_to_char( "REFORGE <item> shows a dungeon piece's stat lines and the price; REFORGE "
                      "<item> <n> rolls line n again.  HELP REFORGE.\n\r", ch );
        return;
    }
    if ( ( obj = get_obj_carry( ch, arg1 ) ) == NULL )
    {
        if ( get_obj_wear( ch, arg1 ) != NULL )
            send_to_char( "Take it off first; Mirabel does not work on a moving hand.\n\r", ch );
        else
            send_to_char( "You carry nothing by that name.\n\r", ch );
        return;
    }
    if ( !dungeon_loot_item( obj ) || ( quality = dloot_quality( obj ) ) < DQUALITY_MAGIC )
    {
        act( "Mirabel reforges only magic and finer pieces from the dungeons; $p is not one.",
             ch, obj, NULL, TO_CHAR );
        return;
    }
    if ( ( n = drn_lines( obj, lines, DRN_LINES ) ) == 0 )
    {
        act( "$p has no stat line to reforge.", ch, obj, NULL, TO_CHAR );
        return;
    }
    times = drn_reforged( obj );
    most = (int) drn_whole( "renown.reforge", "most" );
    marks = drn_whole( "renown.reforge", "marks" ) + drn_whole( "renown.reforge", "step" ) * times;
    coin = lround( drn_num( "renown.reforge", "kills" ) * (double) dloot_kill_value( obj->level ) );
    format_price( coin, price, sizeof(price) );
    if ( arg2[0] == '\0' )
    {
        snprintf( buf, sizeof(buf), "%s's stat lines:\n\r", obj->short_descr );
        buf[0] = UPPER( buf[0] );
        for ( i = 0; i < n; i++ )
        {
            snprintf( line, sizeof(line), "  %d) %s\n\r", i + 1,
                      drn_line_words( lines[i]->location, lines[i]->modifier, was, sizeof(was) ) );
            toc_strlcat( buf, line, sizeof(buf) );
        }
        if ( most > 0 && times >= most )
            snprintf( line, sizeof(line), "It has been reforged %d time%s, as often as a piece "
                      "may be.\n\r", times, times == 1 ? "" : "s" );
        else
            snprintf( line, sizeof(line), "Reforging a line costs %ld Dungeon Marks and %s "
                      "(reforged %d time%s so far).\n\r", marks, price, times,
                      times == 1 ? "" : "s" );
        toc_strlcat( buf, line, sizeof(buf) );
        send_to_char( buf, ch );
        return;
    }
    if ( !parse_int( arg2, 1, n, &pick ) )
    {
        snprintf( buf, sizeof(buf), "Which line, 1 to %d?  REFORGE %s lists them.\n\r", n, arg1 );
        send_to_char( buf, ch );
        return;
    }
    if ( most > 0 && times >= most )
    {
        act( "$p has been reforged as often as a piece may be.", ch, obj, NULL, TO_CHAR );
        return;
    }
    if ( r->marks < marks )
    {
        snprintf( buf, sizeof(buf), "Reforging it costs %ld Dungeon Marks; you have %ld.\n\r",
                  marks, r->marks );
        send_to_char( buf, ch );
        return;
    }
    if ( !has_enough_copper( ch, coin ) )
    {
        snprintf( buf, sizeof(buf), "Reforging it costs %s as well, which you do not have.\n\r",
                  price );
        send_to_char( buf, ch );
        return;
    }
    old_loc = lines[pick - 1]->location;
    old_mod = lines[pick - 1]->modifier;
    if ( !drn_reroll( ch, obj, lines[pick - 1], lines, n ) )
    {
        act( "Mirabel turns $p over and shakes her head: nothing else would fit it.", ch, obj,
             NULL, TO_CHAR );
        return;
    }
    if ( coin > 0 && !spend_copper( ch, coin ) )
    {
        lines[pick - 1]->location = old_loc;
        lines[pick - 1]->modifier = old_mod;
        return;
    }
    snprintf( fields, sizeof(fields), "item_level=%d quality=%d line=%d from=%d:%d to=%d:%d "
              "coin=%ld times=%d", obj->level, quality, pick, old_loc, old_mod,
              lines[pick - 1]->location, lines[pick - 1]->modifier, coin, times + 1 );
    drn_spend( ch, marks, "reforge", fields );
    drn_reforged_set( obj, times + 1 );
    r->reforges++;
    achievement_count( ch, ACH_CTR_DUNGEON_REFORGES, 1 );
    snprintf( buf, sizeof(buf), "You pay Mirabel %ld Dungeon Marks and %s.  She heats $p and "
              "works line %d anew: %s becomes %s.", marks, price, pick,
              drn_line_words( old_loc, old_mod, was, sizeof(was) ),
              drn_line_words( lines[pick - 1]->location, lines[pick - 1]->modifier, now,
                              sizeof(now) ) );
    act( buf, ch, obj, jeweler, TO_CHAR );
    act( "Mirabel reforges $p for $n.", ch, obj, NULL, TO_ROOM );
}

/* ============================================================ the pfile */

void dungeon_renown_save( CHAR_DATA *ch, FILE *fp )
{
    const DUNGEON_RENOWN_DATA *r;
    int i;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    r = &ch->pcdata->renown;
    if ( r->marks == 0 && r->earned == 0 && r->spent == 0 && r->bounty_day == 0
    &&   r->bounty_week == 0 && r->bounties == 0 && r->reforges == 0 && r->titles == 0 )
        return;
    fprintf( fp, "DRenown %ld %ld %ld %ld %ld %ld %d %d %d %ld %ld %d", r->marks, r->earned,
             r->spent, r->day, r->today, r->first_day, r->bounties, r->reforges, r->titles,
             r->bounty_day, r->bounty_week, r->bounty_done );
    for ( i = 0; i < DRENOWN_BOUNTIES; i++ )
        fprintf( fp, " %d %d %d", r->bounty_kind[i], r->bounty_goal[i], r->bounty_have[i] );
    fprintf( fp, " %s\n", r->bounty_theme[0] != '\0' ? r->bounty_theme : "-" );
}

/* The rest of a DRenown line. Missing numbers are 0 and unknown extra
   words are ignored, so an older or newer line still loads; anything out
   of range is taken back into it, and a bounty that cannot be read is
   drawn again. */
void dungeon_renown_read( CHAR_DATA *ch, FILE *fp )
{
    DUNGEON_RENOWN_DATA *r = &ch->pcdata->renown;
    char *text = fread_string_eol( fp ), word[64];
    const char *p = text;
    long v[24];
    int n = 0, i;
    bool bad = false;

    memset( r, 0, sizeof(*r) );
    memset( v, 0, sizeof(v) );
    while ( p != NULL && *p != '\0' )
    {
        size_t len = 0;

        while ( *p != '\0' && isspace( (unsigned char) *p ) )
            p++;
        if ( *p == '\0' )
            break;
        while ( *p != '\0' && !isspace( (unsigned char) *p ) )
        {
            if ( len + 1 < sizeof(word) )
                word[len++] = *p;
            p++;
        }
        word[len] = '\0';
        if ( n < 24 )
        {
            if ( !parse_long( word, -LONG_MAX / 4, LONG_MAX / 4, &v[n] ) )
                v[n] = 0;
            n++;
        }
        else if ( n == 24 )
        {
            bool letters = len > 0 && len < sizeof(r->bounty_theme);

            for ( i = 0; i < (int) len && letters; i++ )
                if ( !islower( (unsigned char) word[i] ) )
                    letters = false;
            if ( letters )
                toc_strlcpy( r->bounty_theme, word, sizeof(r->bounty_theme) );
            n++;
        }
    }
    free_string( text );
    r->marks = UMAX( 0L, v[0] );
    r->earned = UMAX( 0L, v[1] );
    r->spent = UMAX( 0L, v[2] );
    r->day = v[3];
    r->today = UMAX( 0L, v[4] );
    r->first_day = v[5];
    r->bounties = (int) URANGE( 0L, v[6], (long) INT_MAX );
    r->reforges = (int) URANGE( 0L, v[7], (long) INT_MAX );
    r->titles = (int) URANGE( 0L, v[8], (long) INT_MAX );
    r->bounty_day = v[9];
    r->bounty_week = v[10];
    r->bounty_done = (int) ( v[11] & 15L );
    for ( i = 0; i < DRENOWN_BOUNTIES; i++ )
    {
        long kind = v[12 + 3 * i], goal = v[13 + 3 * i], have = v[14 + 3 * i];

        if ( kind <= DB_NONE || kind >= DB_N || goal < 1 || goal > 100000
        ||   ( kind == DB_THEME && r->bounty_theme[0] == '\0' ) )
        {
            bad = true;
            continue;
        }
        r->bounty_kind[i] = (int) kind;
        r->bounty_goal[i] = (int) goal;
        r->bounty_have[i] = (int) URANGE( 0L, have, goal );
    }
    if ( bad )
    {
        /* Drawn again at the next look: the same bounties, by the day. */
        r->bounty_day = 0;
        r->bounty_week = 0;
        r->bounty_done = 0;
    }
}
