/*
 * dungeon_mastery.c -- theme mastery (HELP MASTERY; the agent notes,
 * "Dungeons: item sets and theme mastery").
 *
 * Each completed run of a theme gives each member there mastery points in
 * it, at the boss's fall: mastery.dat's points row by mode (Normal, Hard)
 * times dungeon_mastery_tier_factor() -- 1 + a Nightmare run's tier x the
 * tier row (a Nightmare run is a Hard one). Points make levels
 * (the levels row); each level is mastery.dat's damage percent more
 * damage against the theme's creatures and its loot percent more drops
 * from them -- inside runs of that theme only -- and the top level a
 * title, MASTERY TITLE <theme>. Staff runs (START TEST) give none.
 *
 * Saved as "DMastery <theme> <points>" rows of the player file, written
 * only for a theme with points; a file from before has none and loads as
 * no mastery. An older binary skips the rows (fread_char's no match).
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

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_sets.h"
#include "dungeon_mastery.h"
#include "dungeon_tiers.h"   /* Nightmare tiers: a deeper tier gives more */
#include "numparse.h"

#define DM_FILE         "../area/dungeon/mastery.dat"
#define DM_LEVELS       20
#define DM_TITLE        31
#define DM_POINTS_MAX   1000000000

typedef struct dm_table
{
    int    version;
    int    normal, hard;
    int    level[DM_LEVELS];        /* the points each level needs, rising */
    int    nlevel;
    double damage, loot;            /* percent a level */
    double tier;                    /* more points a Nightmare tier, x1 + tier x this */
    char   key[DMASTERY_MAX][DTHEME_KEY];
    char   title[DMASTERY_MAX][DM_TITLE];
    int    ntitle;
} DM_TABLE;

/* mastery.dat as shipped, for a world whose file is missing or refused at
   the first use. */
static DM_TABLE dm_tab =
{
    1, 1, 2, { 1, 3, 5, 8, 11, 15, 19, 24, 29, 35 }, 10, 0.5, 2.0, 0.25,
    { "crypt", "cave", "frost", "ember", "drowned", "fungal", "forge", "jungle", "bandit",
      "void" },
    { "the Cryptwarden", "the Deepdelver", "the Frostborn", "the Emberheart", "the Tidecaller",
      "the Sporewarden", "the Oathkeeper", "the Serpent-Sworn", "the Brigand-Bane",
      "the Starless" },
    10
};
static DM_TABLE dm_scratch;
static bool dm_tried;

/* ============================================================ reading */

static bool dm_number( const char *word, double lo, double hi, double *out )
{
    char *end;
    double v = strtod( word, &end );

    if ( end == word || *end != '\0' || !isfinite( v ) || v < lo || v > hi )
        return false;
    *out = v;
    return true;
}

#define DM_FAIL( ... ) do { snprintf( err, errsz, __VA_ARGS__ ); return false; } while ( 0 )

static bool dm_parse( char *text, DM_TABLE *t, char *err, size_t errsz )
{
    char *cursor = text;
    int lineno = 0;
    bool have_points = false, have_levels = false, have_damage = false, have_loot = false;
    bool have_tier = false;

    memset( t, 0, sizeof(*t) );
    while ( *cursor != '\0' )
    {
        char *line = cursor, *nl = strchr( cursor, '\n' ), w[24][32], *p;
        size_t len;
        int n = 0, i;

        if ( nl != NULL )
        {
            *nl = '\0';
            cursor = nl + 1;
        }
        else
            cursor = line + strlen( line );
        lineno++;
        len = strlen( line );
        while ( len > 0 && ( line[len - 1] == '\r' || line[len - 1] == ' '
                          || line[len - 1] == '\t' ) )
            line[--len] = '\0';
        if ( line[0] == '\0' || line[0] == '#' )
            continue;
        for ( p = line; *p != '\0'; )
        {
            size_t wl = 0;

            while ( *p == ' ' || *p == '\t' )
                p++;
            if ( *p == '\0' )
                break;
            while ( p[wl] != '\0' && p[wl] != ' ' && p[wl] != '\t' )
                wl++;
            if ( wl >= sizeof(w[0]) || n >= 24 )
                DM_FAIL( "line %d: too many words, or one too long", lineno );
            memcpy( w[n], p, wl );
            w[n][wl] = '\0';
            n++;
            p += wl;
        }
        if ( !strcmp( w[0], "version" ) )
        {
            if ( n != 2 || !parse_int( w[1], 1, 1000000, &t->version ) )
                DM_FAIL( "line %d: version <n>", lineno );
        }
        else if ( !strcmp( w[0], "points" ) )
        {
            if ( n != 5 || strcmp( w[1], "normal" ) || strcmp( w[3], "hard" )
            ||   !parse_int( w[2], 0, 100, &t->normal ) || !parse_int( w[4], 0, 100, &t->hard ) )
                DM_FAIL( "line %d: points normal <0-100> hard <0-100>", lineno );
            have_points = true;
        }
        else if ( !strcmp( w[0], "levels" ) )
        {
            if ( n < 2 || n - 1 > DM_LEVELS )
                DM_FAIL( "line %d: levels <points> ... (1 to %d levels)", lineno, DM_LEVELS );
            for ( i = 1; i < n; i++ )
                if ( !parse_int( w[i], 1, 100000, &t->level[i - 1] )
                ||   ( i > 1 && t->level[i - 1] <= t->level[i - 2] ) )
                    DM_FAIL( "line %d: each level's points a whole number 1-100000, rising",
                             lineno );
            t->nlevel = n - 1;
            have_levels = true;
        }
        else if ( !strcmp( w[0], "damage" ) )
        {
            if ( n != 2 || !dm_number( w[1], 0.0, 5.0, &t->damage ) )
                DM_FAIL( "line %d: damage <0-5>", lineno );
            have_damage = true;
        }
        else if ( !strcmp( w[0], "loot" ) )
        {
            if ( n != 2 || !dm_number( w[1], 0.0, 25.0, &t->loot ) )
                DM_FAIL( "line %d: loot <0-25>", lineno );
            have_loot = true;
        }
        else if ( !strcmp( w[0], "tier" ) )
        {
            if ( n != 2 || !dm_number( w[1], 0.0, 2.0, &t->tier ) )
                DM_FAIL( "line %d: tier <0-2>", lineno );
            have_tier = true;
        }
        else if ( !strcmp( w[0], "title" ) )
        {
            const char *rest = line;
            size_t k;

            if ( n < 3 || !dtheme_key_ok( w[1] ) )
                DM_FAIL( "line %d: title <theme> <title>", lineno );
            for ( k = 0; k < (size_t) t->ntitle; k++ )
                if ( !strcmp( t->key[k], w[1] ) )
                    DM_FAIL( "line %d: a second title for %.15s", lineno, w[1] );
            if ( t->ntitle >= DMASTERY_MAX )
                DM_FAIL( "line %d: more than %d titles", lineno, DMASTERY_MAX );
            /* The words after the theme, as written. */
            for ( i = 0; i < 2; i++ )
            {
                while ( *rest == ' ' || *rest == '\t' )
                    rest++;
                while ( *rest != '\0' && *rest != ' ' && *rest != '\t' )
                    rest++;
            }
            while ( *rest == ' ' || *rest == '\t' )
                rest++;
            if ( strlen( rest ) == 0 || strlen( rest ) >= DM_TITLE )
                DM_FAIL( "line %d: a title of 1-%d characters", lineno, DM_TITLE - 1 );
            for ( k = 0; rest[k] != '\0'; k++ )
                if ( !isprint( (unsigned char) rest[k] ) || rest[k] == '~' || rest[k] == '{' )
                    DM_FAIL( "line %d: a title of plain characters", lineno );
            toc_strlcpy( t->key[t->ntitle], w[1], sizeof(t->key[0]) );
            toc_strlcpy( t->title[t->ntitle], rest, sizeof(t->title[0]) );
            t->ntitle++;
        }
        else
            DM_FAIL( "line %d: %.20s is no row of mastery.dat", lineno, w[0] );
    }
    if ( t->version <= 0 || !have_points || !have_levels || !have_damage || !have_loot
    ||   !have_tier )
        DM_FAIL( "the version, points, levels, damage, loot and tier rows are all wanted" );
    return true;
}

static bool dm_load( char *why, size_t size )
{
    FILE *fp = fopen( DM_FILE, "rb" );
    char *text = NULL, line[MAX_STRING_LENGTH];
    long len = -1;
    bool ok = false;

    if ( fp != NULL && fseek( fp, 0, SEEK_END ) == 0 && ( len = ftell( fp ) ) >= 0
    &&   len <= 65536 && fseek( fp, 0, SEEK_SET ) == 0
    &&   ( text = malloc( (size_t) len + 1 ) ) != NULL
    &&   fread( text, 1, (size_t) len, fp ) == (size_t) len )
    {
        text[len] = '\0';
        ok = dm_parse( text, &dm_scratch, why, size );
    }
    else
        snprintf( why, size, "%s cannot be read", DM_FILE );
    if ( fp != NULL )
        fclose( fp );
    free( text );
    if ( ok )
    {
        dm_tab = dm_scratch;
        snprintf( line, sizeof(line), "dungeon_mastery: %d levels, %d titles (version %d).",
                  dm_tab.nlevel, dm_tab.ntitle, dm_tab.version );
        log_string( line );
    }
    else
    {
        snprintf( line, sizeof(line), "dungeon_mastery: mastery.dat refused, the old table "
                  "kept: %.300s", why );
        bug( line, 0 );
    }
    return ok;
}

static void dm_ready( void )
{
    char why[256];

    if ( dm_tried )
        return;
    dm_tried = true;
    dm_load( why, sizeof(why) );
}

/* ========================================================= the record */

static int dm_slot( const CHAR_DATA *ch, const char *theme )
{
    int i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || theme == NULL )
        return -1;
    for ( i = 0; i < DMASTERY_MAX; i++ )
        if ( ch->pcdata->dmastery_key[i][0] != '\0'
        &&   !strcmp( ch->pcdata->dmastery_key[i], theme ) )
            return i;
    return -1;
}

/* A theme's slot, made if there is room. */
static int dm_slot_new( CHAR_DATA *ch, const char *theme )
{
    int i = dm_slot( ch, theme );

    if ( i >= 0 || ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || !dtheme_key_ok( theme ) )
        return i;
    for ( i = 0; i < DMASTERY_MAX; i++ )
        if ( ch->pcdata->dmastery_key[i][0] == '\0' )
        {
            toc_strlcpy( ch->pcdata->dmastery_key[i], theme, sizeof(ch->pcdata->dmastery_key[i]) );
            ch->pcdata->dmastery_points[i] = 0;
            return i;
        }
    return -1;
}

static int dm_level_of( int points )
{
    int l = 0;

    dm_ready();
    while ( l < dm_tab.nlevel && points >= dm_tab.level[l] )
        l++;
    return l;
}

int dungeon_mastery_points( const CHAR_DATA *ch, const char *theme )
{
    int i = dm_slot( ch, theme );

    return i >= 0 ? ch->pcdata->dmastery_points[i] : 0;
}

int dungeon_mastery_level( const CHAR_DATA *ch, const char *theme )
{
    return dm_level_of( dungeon_mastery_points( ch, theme ) );
}

static const char *dm_title( const char *theme, char *buf, size_t size )
{
    int i;

    dm_ready();
    for ( i = 0; i < dm_tab.ntitle; i++ )
        if ( !strcmp( dm_tab.key[i], theme ) )
            return dm_tab.title[i];
    toc_strlcpy( buf, "the master of the ", size );
    toc_strlcat( buf, theme, size );
    return buf;
}

/* "1.5" for fifteen tenths: through integers, so no double runs long. */
static const char *dm_tenths( double v, char *buf, size_t size )
{
    long t = lround( URANGE( 0.0, v, 1.0e6 ) * 10.0 );

    if ( t % 10 == 0 )
        snprintf( buf, size, "%ld", t / 10 );
    else
        snprintf( buf, size, "%ld.%ld", t / 10, t % 10 );
    return buf;
}

/* A Nightmare run's points: 1 + its tier x mastery.dat's tier row (0.25:
   tier 4 doubles them); 1 for any other run (dungeon_tiers.c's tier 0). */
double dungeon_mastery_tier_factor( int run_id )
{
    int tier = run_id > 0 ? dungeon_run_tier( run_id ) : 0;

    dm_ready();
    return 1.0 + URANGE( 0, tier, 100 ) * dm_tab.tier;
}

static void dm_set_points( CHAR_DATA *ch, const char *theme, int points, bool quiet, int added,
                           bool hard )
{
    int i = dm_slot_new( ch, theme ), before, after;
    char buf[MAX_STRING_LENGTH], title[64], d[32], l[32], fields[192];

    if ( i < 0 )
        return;
    before = dm_level_of( ch->pcdata->dmastery_points[i] );
    ch->pcdata->dmastery_points[i] = URANGE( 0, points, DM_POINTS_MAX );
    after = dm_level_of( ch->pcdata->dmastery_points[i] );
    snprintf( fields, sizeof(fields), "serial=%d points=%d level=%d added=%d mode=%s theme=",
              ch->pcdata->serial, ch->pcdata->dmastery_points[i], after, added,
              hard ? "hard" : "normal" );
    toc_strlcat( fields, theme, sizeof(fields) );
    dungeon_summary_row( "mastery", 0, fields );
    if ( after > before && after >= dm_tab.nlevel && dm_tab.nlevel > 0 )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_MASTERY_MAX, true );
    if ( quiet )
        return;
    if ( after > before )
    {
        snprintf( buf, sizeof(buf), "Your mastery of the %s grows to level %d: %s%% more damage "
                  "and %s%% more finds in %s runs.\n\r", theme, after,
                  dm_tenths( after * dm_tab.damage, d, sizeof(d) ),
                  dm_tenths( after * dm_tab.loot, l, sizeof(l) ), theme );
        send_to_char( buf, ch );
        if ( after >= dm_tab.nlevel )
        {
            snprintf( buf, sizeof(buf), "You have mastered the %s.  MASTERY TITLE %s makes you "
                      "%s.\n\r", theme, theme, dm_title( theme, title, sizeof(title) ) );
            send_to_char( buf, ch );
        }
    }
    else if ( added > 0 )
    {
        snprintf( buf, sizeof(buf), "Your mastery of the %s grows (%d point%s; MASTERY).\n\r",
                  theme, ch->pcdata->dmastery_points[i],
                  ch->pcdata->dmastery_points[i] == 1 ? "" : "s" );
        send_to_char( buf, ch );
    }
}

void dungeon_mastery_complete( CHAR_DATA *ch, const char *theme, bool hard, bool test,
                               int run_id )
{
    double factor;
    int add;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || theme == NULL || test )
        return;
    dm_ready();
    factor = dungeon_mastery_tier_factor( run_id );
    if ( !isfinite( factor ) )
        factor = 1.0;
    add = (int) lround( ( hard ? dm_tab.hard : dm_tab.normal ) * URANGE( 0.0, factor, 100.0 ) );
    if ( add <= 0 )
        return;
    dm_set_points( ch, theme, (int) UMIN( (long) DM_POINTS_MAX,
                                          (long) dungeon_mastery_points( ch, theme ) + add ),
                   false, add, hard );
}

int dungeon_mastery_damage( CHAR_DATA *ch, CHAR_DATA *victim, int dam )
{
    const char *theme;
    int level;
    double more;

    if ( dam <= 0 || ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || victim == NULL
    ||   !IS_NPC(victim) || victim->dungeon_tag == 0
    ||   ( theme = dungeon_mob_theme_key( victim ) ) == NULL
    ||   ( level = dungeon_mastery_level( ch, theme ) ) <= 0 )
        return dam;
    more = floor( (double) dam * level * dm_tab.damage / 100.0 + 0.5 );
    return (int) UMIN( (double) INT_MAX / 2, (double) dam + more );
}

double dungeon_mastery_loot_factor( CHAR_DATA *ch, int run_id )
{
    const char *theme;
    int level;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || run_id <= 0
    ||   ( theme = dungeon_run_theme_key( run_id ) ) == NULL
    ||   ( level = dungeon_mastery_level( ch, theme ) ) <= 0 )
        return 1.0;
    return 1.0 + level * dm_tab.loot / 100.0;
}

/* =========================================================== the file */

void dungeon_mastery_write( CHAR_DATA *ch, FILE *fp )
{
    int i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || fp == NULL )
        return;
    for ( i = 0; i < DMASTERY_MAX; i++ )
        if ( ch->pcdata->dmastery_key[i][0] != '\0' && ch->pcdata->dmastery_points[i] > 0 )
            fprintf( fp, "DMastery %s %d\n", ch->pcdata->dmastery_key[i],
                     ch->pcdata->dmastery_points[i] );
}

void dungeon_mastery_read( CHAR_DATA *ch, FILE *fp )
{
    char key[DTHEME_KEY];
    int points, i;

    toc_strlcpy( key, fread_word( fp ), sizeof(key) );
    points = fread_number( fp );
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || !dtheme_key_ok( key ) || points <= 0 )
        return;
    if ( ( i = dm_slot_new( ch, key ) ) >= 0 )
        ch->pcdata->dmastery_points[i] = URANGE( 0, points, DM_POINTS_MAX );
}

/* ============================================================ MASTERY */

static void dm_theme_name( const char *key, char *buf, size_t size )
{
    toc_strlcpy( buf, key, size );
    if ( buf[0] != '\0' )
        buf[0] = UPPER( buf[0] );
}

void do_mastery( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], name[32], title[64], d[32], l[32];
    int i, n;
    bool reader;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    dm_ready();
    reader = ch->pcdata->screenreader;
    argument = one_argument( argument, arg );
    if ( !str_cmp( arg, "title" ) )
    {
        char theme[MAX_INPUT_LENGTH];

        one_argument( argument, theme );
        for ( i = 0; theme[i] != '\0'; i++ )
            theme[i] = (char) tolower( (unsigned char) theme[i] );
        if ( theme[0] == '\0' || !dtheme_key_ok( theme ) )
        {
            send_to_char( "MASTERY TITLE <theme>: the title of a theme you have mastered.\n\r",
                          ch );
            return;
        }
        if ( dm_tab.nlevel <= 0 || dungeon_mastery_level( ch, theme ) < dm_tab.nlevel )
        {
            snprintf( buf, sizeof(buf), "You have not mastered the %s yet (MASTERY).\n\r", theme );
            send_to_char( buf, ch );
            return;
        }
        if ( IS_SET( ch->comm, COMM_NOTITLE ) )
        {
            send_to_char( "Your title command has been revoked.\n\r", ch );
            return;
        }
        toc_strlcpy( buf, dm_title( theme, title, sizeof(title) ), sizeof(buf) );
        set_title( ch, buf );
        ch->pcdata->title_custom = true;
        snprintf( buf, sizeof(buf), "Your title is now:%s\n\r", ch->pcdata->title );
        send_to_char( buf, ch );
        return;
    }
    if ( arg[0] != '\0' )
    {
        send_to_char( "MASTERY shows your mastery of each kind of dungeon; MASTERY TITLE <theme> "
                      "takes a mastered one's title.\n\r", ch );
        return;
    }
    send_to_char( reader ? "Your dungeon mastery.\n\r"
                         : "Your dungeon mastery (HELP MASTERY):\n\r", ch );
    n = dungeon_theme_count();
    for ( i = 0; i < n; i++ )
    {
        const char *key = dungeon_theme_key_at( i );
        int points, level, next;

        if ( key == NULL )
            continue;
        points = dungeon_mastery_points( ch, key );
        level = dm_level_of( points );
        next = level < dm_tab.nlevel ? dm_tab.level[level] - points : 0;
        dm_theme_name( key, name, sizeof(name) );
        dm_tenths( level * dm_tab.damage, d, sizeof(d) );
        dm_tenths( level * dm_tab.loot, l, sizeof(l) );
        if ( reader )
        {
            snprintf( buf, sizeof(buf), "%s: level %d of %d, %d point%s", name, level,
                      dm_tab.nlevel, points, points == 1 ? "" : "s" );
            if ( next > 0 )
            {
                char more[64];

                snprintf( more, sizeof(more), ", %d more for level %d", next, level + 1 );
                toc_strlcat( buf, more, sizeof(buf) );
            }
            toc_strlcat( buf, level > 0 ? ". " : ".\n\r", sizeof(buf) );
            if ( level > 0 )
            {
                char more[160];

                snprintf( more, sizeof(more), "%s percent more damage and %s percent more finds "
                          "in its runs.\n\r", d, l );
                toc_strlcat( buf, more, sizeof(buf) );
            }
        }
        else
        {
            char more[64];

            if ( next > 0 )
                snprintf( more, sizeof(more), "%d to level %d", next, level + 1 );
            else
                toc_strlcpy( more, "mastered", sizeof(more) );
            snprintf( buf, sizeof(buf), "  %-9s level %2d of %d  %4d point%s  %-16s", name, level,
                      dm_tab.nlevel, points, points == 1 ? " " : "s", more );
            if ( level > 0 )
            {
                char gain[96];

                snprintf( gain, sizeof(gain), "+%s%% damage, +%s%% finds", d, l );
                toc_strlcat( buf, gain, sizeof(buf) );
            }
            toc_strlcat( buf, "\n\r", sizeof(buf) );
        }
        send_to_char( buf, ch );
        if ( level >= dm_tab.nlevel && dm_tab.nlevel > 0 )
        {
            snprintf( buf, sizeof(buf), reader ? "Its title, by MASTERY TITLE %s: %s.\n\r"
                                               : "            title (MASTERY TITLE %s): %s\n\r",
                      key, dm_title( key, title, sizeof(title) ) );
            send_to_char( buf, ch );
        }
    }
    snprintf( buf, sizeof(buf), reader
              ? "A completed run gives %d point in its theme, a Hard one %d; each level is %s "
                "percent more damage and %s percent more finds inside that theme's runs.\n\r"
              : "A completed run: %d point (Hard %d).  A level: +%s%% damage, +%s%% finds, inside "
                "that theme's runs.\n\r",
              dm_tab.normal, dm_tab.hard, dm_tenths( dm_tab.damage, d, sizeof(d) ),
              dm_tenths( dm_tab.loot, l, sizeof(l) ) );
    send_to_char( buf, ch );
}

/* DUNGEON MASTERY <player> CHECK <damage> [run]: what a blow of that much
   from the player does to each creature in staff's room, and how much
   likelier their finds are in a run. */
static void dm_check( CHAR_DATA *ch, CHAR_DATA *victim, const char *num, const char *run )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *rch;
    int dam, id;

    if ( !parse_int( num, 1, 1000000, &dam ) )
    {
        send_to_char( "DUNGEON MASTERY <player> CHECK <damage> [run].\n\r", ch );
        return;
    }
    for ( rch = ch->in_room != NULL ? ch->in_room->people : NULL; rch != NULL;
          rch = rch->next_in_room )
        if ( IS_NPC(rch) )
        {
            const char *theme = dungeon_mob_theme_key( rch );

            snprintf( buf, sizeof(buf), "%.40s (%.15s): %d -> %d.\n\r",
                      rch->short_descr != NULL ? rch->short_descr : "someone",
                      theme != NULL ? theme : "no dungeon", dam,
                      dungeon_mastery_damage( victim, rch, dam ) );
            send_to_char( buf, ch );
        }
    if ( run[0] != '\0' && parse_int( run, 1, INT_MAX, &id ) )
    {
        long p = lround( URANGE( 0.0, dungeon_mastery_tier_factor( id ), 1.0e6 ) * 100.0 );

        snprintf( buf, sizeof(buf), "Mastery points in run %d: x%ld.%02ld.\n\r", id, p / 100,
                  p % 100 );
        send_to_char( buf, ch );
        long h = lround( URANGE( 0.0, dungeon_mastery_loot_factor( victim, id ), 1.0e6 ) * 100.0 );

        snprintf( buf, sizeof(buf), "Finds in run %d: x%ld.%02ld.\n\r", id, h / 100, h % 100 );
        send_to_char( buf, ch );
    }
}

/* DUNGEON MASTERY <player> [<theme> <points>] | <player> CHECK <damage> [run]
   | RELOAD */
bool dungeon_mastery_staff( CHAR_DATA *ch, const char *arg, char *argument )
{
    char who[MAX_INPUT_LENGTH], theme[MAX_INPUT_LENGTH], num[MAX_INPUT_LENGTH],
         extra[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    int points, i;

    if ( str_cmp( arg, "mastery" ) )
        return false;
    argument = one_argument( argument, who );
    argument = one_argument( argument, theme );
    argument = one_argument( argument, num );
    one_argument( argument, extra );
    if ( !str_cmp( who, "reload" ) )
    {
        char why[300];

        dm_tried = true;
        if ( dm_load( why, sizeof(why) ) )
            snprintf( buf, sizeof(buf), "Mastery read again: %d levels, %d titles.\n\r",
                      dm_tab.nlevel, dm_tab.ntitle );
        else
            snprintf( buf, sizeof(buf), "Refused, and the old table kept: %s.\n\r", why );
        send_to_char( buf, ch );
        return true;
    }
    if ( who[0] == '\0' || ( victim = get_char_world( ch, who ) ) == NULL || IS_NPC(victim)
    ||   victim->pcdata == NULL )
    {
        send_to_char( "DUNGEON MASTERY <player> [<theme> <points>] | RELOAD.\n\r", ch );
        return true;
    }
    dm_ready();
    if ( !str_cmp( theme, "check" ) )
    {
        dm_check( ch, victim, num, extra );
        return true;
    }
    if ( theme[0] != '\0' )
    {
        for ( i = 0; theme[i] != '\0'; i++ )
            theme[i] = (char) tolower( (unsigned char) theme[i] );
        if ( !dtheme_key_ok( theme ) || !parse_int( num, 0, DM_POINTS_MAX, &points ) )
        {
            send_to_char( "DUNGEON MASTERY <player> <theme> <points 0 or more>.\n\r", ch );
            return true;
        }
        dm_set_points( victim, theme, points, true, 0, false );
    }
    snprintf( buf, sizeof(buf), "%s's mastery:", victim->name );
    for ( i = 0; i < DMASTERY_MAX; i++ )
        if ( victim->pcdata->dmastery_key[i][0] != '\0' )
        {
            char one[64];

            snprintf( one, sizeof(one), " %s %d (level %d)", victim->pcdata->dmastery_key[i],
                      victim->pcdata->dmastery_points[i],
                      dm_level_of( victim->pcdata->dmastery_points[i] ) );
            toc_strlcat( buf, one, sizeof(buf) );
        }
    toc_strlcat( buf, ".\n\r", sizeof(buf) );
    send_to_char( buf, ch );
    return true;
}
