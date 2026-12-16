/*
 * dungeon_sets.c -- the dungeons' item sets (HELP SETS; the agent notes,
 * "Dungeons: item sets and theme mastery").
 *
 * A set is four to six epic or legendary pieces of one theme, made for a
 * group of classes (area/dungeon/sets.dat). In a run of that theme an
 * epic or legendary found by one of those classes is now and then a set
 * piece instead of an ordinary one (dungeon_set_roll, from dungeon_loot.c),
 * for a slot the set has -- one the finder does not hold yet three times
 * as often. It binds on pickup as every epic does.
 *
 * Worn, two pieces, four and the whole set each give bonuses: stats, a
 * power (a bit like a legendary's) and, for the whole set, a spell now and
 * then in a fight. They are affects of the non-player skill 'set bonus'
 * (gsn_dungeon_set) on the character, put right whenever a piece goes on
 * or comes off, at login and each tick, and never saved: the next login
 * makes them again from what is worn, so an older binary never reads one.
 * A slot counts once, so two copies of a piece are one piece.
 *
 * The ceilings hold. A step's bonus is a share of the summed ceilings of
 * the pieces worn (sets.dat's budget row, cumulative: 2, 4, full), turned
 * into points by the wearer's class weights and rounded down, so its
 * Gear Finder score never passes that share. Every set piece keeps back
 * the full share of its own ceiling when it is made (dl_make lowers its
 * base by it, as it does for a socket's stone), so any number of pieces
 * worn gives back at most what they held: a full set with every socket
 * filled stays within the legendary cap, class by class (DUNGEON SETS
 * CHECK). dungeon_gear_score counts the worn bonus for gear scaling.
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
#include "magic.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_loot.h"
#include "dungeon_sets.h"
#include "numparse.h"

sh_int gsn_dungeon_set;

#define DSET_FILE       "../area/dungeon/sets.dat"
#define DSET_MAX        32
#define DSET_PIECES     6
#define DSET_STATS      4
#define DSET_TIERS      3           /* 2 pieces, 4 pieces, the whole set */
#define DSET_NAME       48
#define DSET_PIECE_NAME 37          /* dungeon_loot.c's 36 and the nul */
#define DSET_WORDS      24
#define DSET_WORD       48
#define DSET_GIFTS      64

typedef struct dset_stat
{
    sh_int apply;
    int    share;
} DSET_STAT;

typedef struct dset_tier
{
    bool      present;
    DSET_STAT stat[DSET_STATS];
    int       nstat;
    int       power;                /* an AFF_ bit, or 0 */
    int       proc;                 /* a spell's sn, or 0 */
} DSET_TIER;

typedef struct dset
{
    int    id;
    char   key[16];
    char   theme[DTHEME_KEY];
    char   name[DSET_NAME];
    bool   cls[MAX_CLASS];
    int    npiece;
    char   slot[DSET_PIECES][12];
    char   piece[DSET_PIECES][DSET_PIECE_NAME];
    bool   plural[DSET_PIECES];
    DSET_TIER tier[DSET_TIERS];
} DSET;

typedef struct dset_table
{
    int    version;
    double chance[2];               /* epic, legendary */
    double budget[DSET_TIERS];      /* cumulative percent: 2, 4, full */
    double proc_chance;
    DSET   set[DSET_MAX];
    int    nset;
} DSET_TABLE;

static DSET_TABLE dset_tab, dset_scratch;
static bool dset_tried;

static const char *const dset_slots[] =
    { "head", "body", "legs", "feet", "hands", "arms", "about", "waist", "wrist", "finger",
      "neck" };

static const struct { const char *word; sh_int apply; const char *says; } dset_stats[] =
{
    { "hitroll", APPLY_HITROLL, "hitroll" },   { "damroll", APPLY_DAMROLL, "damroll" },
    { "hp", APPLY_HIT, "hit points" },         { "mana", APPLY_MANA, "mana" },
    { "armour", APPLY_AC, "armour" },          { "saves", APPLY_SAVING_SPELL, "better saves" },
    { "str", APPLY_STR, "strength" },          { "dex", APPLY_DEX, "dexterity" },
    { "int", APPLY_INT, "intelligence" },      { "wis", APPLY_WIS, "wisdom" },
    { "con", APPLY_CON, "constitution" },
};
#define DSET_NSTATS ( (int) ( sizeof(dset_stats) / sizeof(dset_stats[0]) ) )

static const struct { const char *word; int bit; const char *says; } dset_powers[] =
{
    { "detect_invis", AFF_DETECT_INVIS, "seeing the invisible" },
    { "detect_hidden", AFF_DETECT_HIDDEN, "seeing the hidden" },
    { "infravision", AFF_INFRARED, "infravision" },
    { "fly", AFF_FLYING, "flying" },
};
#define DSET_NPOWERS ( (int) ( sizeof(dset_powers) / sizeof(dset_powers[0]) ) )

static const char *const dset_class_plural[MAX_CLASS] =
    { "mages", "clerics", "thieves", "warriors", "monks", "necromancers" };

/* ============================================================ reading */

static char *dset_read_file( const char *path )
{
    FILE *fp = fopen( path, "rb" );
    char *buf;
    long len;

    if ( fp == NULL )
        return NULL;
    if ( fseek( fp, 0, SEEK_END ) != 0 || ( len = ftell( fp ) ) < 0 || len > ( 1L << 18 )
    ||   fseek( fp, 0, SEEK_SET ) != 0 )
    {
        fclose( fp );
        return NULL;
    }
    buf = malloc( (size_t) len + 1 );
    if ( buf == NULL || fread( buf, 1, (size_t) len, fp ) != (size_t) len )
    {
        free( buf );
        fclose( fp );
        return NULL;
    }
    buf[len] = '\0';
    fclose( fp );
    return buf;
}

/* Words of a line, at most DSET_WORDS of DSET_WORD - 1; false when a word
   is too long or there are too many. */
static bool dset_split( const char *line, char words[][DSET_WORD], int *n )
{
    *n = 0;
    for ( ;; )
    {
        size_t len = 0;

        while ( *line == ' ' || *line == '\t' )
            line++;
        if ( *line == '\0' )
            return true;
        while ( line[len] != '\0' && line[len] != ' ' && line[len] != '\t' )
            len++;
        if ( len >= DSET_WORD || *n >= DSET_WORDS )
            return false;
        memcpy( words[*n], line, len );
        words[*n][len] = '\0';
        ( *n )++;
        line += len;
    }
}

/* What follows the first word of a line, blanks trimmed. */
static const char *dset_rest( const char *line )
{
    while ( *line == ' ' || *line == '\t' )
        line++;
    while ( *line != '\0' && *line != ' ' && *line != '\t' )
        line++;
    while ( *line == ' ' || *line == '\t' )
        line++;
    return line;
}

/* A finite number, all of the word, within [lo, hi]. */
static bool dset_number( const char *word, double lo, double hi, double *out )
{
    char *end;
    double v = strtod( word, &end );

    if ( end == word || *end != '\0' || !isfinite( v ) || v < lo || v > hi )
        return false;
    *out = v;
    return true;
}

/* Plain words a player reads: printable, no tilde (a string's end in the
   files), no brace (a colour code). */
static bool dset_text_ok( const char *text, size_t max )
{
    size_t n = strlen( text );
    const char *p;

    if ( n == 0 || n > max )
        return false;
    for ( p = text; *p != '\0'; p++ )
        if ( !isprint( (unsigned char) *p ) || *p == '~' || *p == '{' )
            return false;
    return true;
}

static bool dset_key_ok( const char *key )
{
    size_t n = strlen( key ), i;

    if ( n == 0 || n > 15 )
        return false;
    for ( i = 0; i < n; i++ )
        if ( !islower( (unsigned char) key[i] ) )
            return false;
    return true;
}

static int dset_slot_named( const char *word )
{
    size_t i;

    for ( i = 0; i < sizeof(dset_slots) / sizeof(dset_slots[0]); i++ )
        if ( !strcmp( word, dset_slots[i] ) )
            return (int) i;
    return -1;
}

static int dset_stat_named( const char *word )
{
    int i;

    for ( i = 0; i < DSET_NSTATS; i++ )
        if ( !strcmp( word, dset_stats[i].word ) )
            return i;
    return -1;
}

static int dset_stat_of( sh_int apply )
{
    int i;

    for ( i = 0; i < DSET_NSTATS; i++ )
        if ( dset_stats[i].apply == apply )
            return i;
    return 0;
}

static bool dset_theme_known( const char *key )
{
    int i, n = dungeon_theme_count();

    for ( i = 0; i < n; i++ )
        if ( dungeon_theme_key_at( i ) != NULL && !strcmp( dungeon_theme_key_at( i ), key ) )
            return true;
    return false;
}

/* A proc's spell: one that can be cast at a foe or at oneself. */
static int dset_spell_named( const char *word )
{
    char name[DSET_WORD];
    size_t i;
    int sn;

    toc_strlcpy( name, word, sizeof(name) );
    for ( i = 0; name[i] != '\0'; i++ )
        if ( name[i] == '_' )
            name[i] = ' ';
    if ( ( sn = skill_lookup( name ) ) <= 0 || sn >= MAX_SKILL
    ||   skill_table[sn].spell_fun == NULL || skill_table[sn].spell_fun == spell_null
    ||   strcmp( skill_table[sn].name, name ) != 0
    ||   ( skill_table[sn].target != TAR_CHAR_OFFENSIVE
        && skill_table[sn].target != TAR_CHAR_DEFENSIVE
        && skill_table[sn].target != TAR_CHAR_SELF ) )
        return 0;
    return sn;
}

#define DSET_FAIL( ... ) do { snprintf( err, errsz, __VA_ARGS__ ); return false; } while ( 0 )

/* A bonus line: bonus <2|4|full> <stat> <share> ... [power <bit>] [proc <spell>]. */
static bool dset_bonus_line( DSET *s, char w[][DSET_WORD], int n, int line, char *err,
                             size_t errsz )
{
    DSET_TIER *t;
    int i, k, total = 0;

    if ( n < 2 )
        DSET_FAIL( "line %d: bonus <2|4|full> ...", line );
    k = !strcmp( w[1], "2" ) ? 0 : !strcmp( w[1], "4" ) ? 1 : !strcmp( w[1], "full" ) ? 2 : -1;
    if ( k < 0 )
        DSET_FAIL( "line %d: a bonus is for 2, 4 or full, not %.20s", line, w[1] );
    t = &s->tier[k];
    if ( t->present )
        DSET_FAIL( "line %d: the %s bonus twice", line, w[1] );
    t->present = true;
    for ( i = 2; i < n; i += 2 )
    {
        if ( i + 1 >= n )
            DSET_FAIL( "line %d: %.20s wants a value", line, w[i] );
        if ( !strcmp( w[i], "power" ) )
        {
            int p;

            for ( p = 0; p < DSET_NPOWERS && strcmp( w[i + 1], dset_powers[p].word ); p++ )
                ;
            if ( p >= DSET_NPOWERS || t->power != 0 )
                DSET_FAIL( "line %d: power %.20s is none there is, or a second", line, w[i + 1] );
            t->power = dset_powers[p].bit;
        }
        else if ( !strcmp( w[i], "proc" ) )
        {
            if ( k != 2 || t->proc != 0 )
                DSET_FAIL( "line %d: only the full bonus has a spell, and one", line );
            if ( ( t->proc = dset_spell_named( w[i + 1] ) ) == 0 )
                DSET_FAIL( "line %d: %.30s is no spell cast at a foe or oneself", line, w[i + 1] );
        }
        else
        {
            int st = dset_stat_named( w[i] ), share, j;

            if ( st < 0 )
                DSET_FAIL( "line %d: %.20s is no stat", line, w[i] );
            if ( !parse_int( w[i + 1], 1, 100, &share ) )
                DSET_FAIL( "line %d: %.20s's share is a whole number 1-100", line, w[i] );
            for ( j = 0; j < t->nstat; j++ )
                if ( t->stat[j].apply == dset_stats[st].apply )
                    DSET_FAIL( "line %d: %.20s twice", line, w[i] );
            if ( t->nstat >= DSET_STATS )
                DSET_FAIL( "line %d: at most %d stats a bonus", line, DSET_STATS );
            t->stat[t->nstat].apply = dset_stats[st].apply;
            t->stat[t->nstat].share = share;
            t->nstat++;
            total += share;
        }
    }
    if ( t->nstat == 0 && t->power == 0 && t->proc == 0 )
        DSET_FAIL( "line %d: a bonus that gives nothing", line );
    if ( t->nstat > 0 && total != 100 )
        DSET_FAIL( "line %d: the shares add up to %d, not 100", line, total );
    return true;
}

/* The end of a #SET: the whole of it holds together. */
static bool dset_finish( const DSET *s, char *err, size_t errsz )
{
    int c;
    bool any = false;

    if ( s->name[0] == '\0' )
        DSET_FAIL( "set %d (%s) has no name", s->id, s->key );
    for ( c = 0; c < MAX_CLASS; c++ )
        any = any || s->cls[c];
    if ( !any )
        DSET_FAIL( "set %d (%s) is made for no class", s->id, s->key );
    if ( s->npiece < 4 || s->npiece > DSET_PIECES )
        DSET_FAIL( "set %d (%s) has %d pieces, not 4 to %d", s->id, s->key, s->npiece,
                   DSET_PIECES );
    if ( !s->tier[0].present || !s->tier[2].present )
        DSET_FAIL( "set %d (%s) wants a 2 and a full bonus", s->id, s->key );
    if ( s->tier[1].present != ( s->npiece > 4 ) )
        DSET_FAIL( "set %d (%s): a 4 bonus is for a set of more than four pieces, and such "
                   "a set has one", s->id, s->key );
    return true;
}

static bool dset_parse( char *text, DSET_TABLE *t, char *err, size_t errsz )
{
    char w[DSET_WORDS][DSET_WORD], *cursor = text, *line;
    DSET *s = NULL;
    int n, lineno = 0, i, j;
    bool have_chance = false, have_budget = false, have_proc = false;

    memset( t, 0, sizeof(*t) );
    while ( *cursor != '\0' )
    {
        char *nl = strchr( cursor, '\n' );
        size_t len;

        line = cursor;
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
        if ( line[0] == '\0' || ( line[0] == '#' && strncmp( line, "#SET", 4 ) != 0 ) )
            continue;
        if ( !dset_split( line, w, &n ) )
            DSET_FAIL( "line %d: too many words, or one too long", lineno );
        if ( n == 0 )
            continue;
        if ( !strcmp( w[0], "#SET" ) )
        {
            int id;

            if ( s != NULL && !dset_finish( s, err, errsz ) )
                return false;
            if ( t->nset >= DSET_MAX )
                DSET_FAIL( "line %d: more than %d sets", lineno, DSET_MAX );
            if ( n != 4 || !parse_int( w[1], 1, 999, &id ) )
                DSET_FAIL( "line %d: #SET <number 1-999> <key> <theme>", lineno );
            if ( !dset_key_ok( w[2] ) )
                DSET_FAIL( "line %d: a set's key is 1-15 small letters", lineno );
            if ( !dtheme_key_ok( w[3] ) || !dset_theme_known( w[3] ) )
                DSET_FAIL( "line %d: no theme %.20s", lineno, w[3] );
            for ( i = 0; i < t->nset; i++ )
                if ( t->set[i].id == id || !strcmp( t->set[i].key, w[2] ) )
                    DSET_FAIL( "line %d: set %d or %.20s twice", lineno, id, w[2] );
            s = &t->set[t->nset++];
            s->id = id;
            toc_strlcpy( s->key, w[2], sizeof(s->key) );
            toc_strlcpy( s->theme, w[3], sizeof(s->theme) );
            continue;
        }
        if ( s == NULL )
        {
            if ( !strcmp( w[0], "version" ) )
            {
                if ( n != 2 || !parse_int( w[1], 1, 1000000, &t->version ) )
                    DSET_FAIL( "line %d: version <n>", lineno );
            }
            else if ( !strcmp( w[0], "chance" ) )
            {
                if ( n != 5 || strcmp( w[1], "epic" ) || strcmp( w[3], "legendary" )
                ||   !dset_number( w[2], 0.0, 100.0, &t->chance[0] )
                ||   !dset_number( w[4], 0.0, 100.0, &t->chance[1] ) )
                    DSET_FAIL( "line %d: chance epic <0-100> legendary <0-100>", lineno );
                have_chance = true;
            }
            else if ( !strcmp( w[0], "budget" ) )
            {
                if ( n != 7 || strcmp( w[1], "2" ) || strcmp( w[3], "4" ) || strcmp( w[5], "full" )
                ||   !dset_number( w[2], 0.0, 15.0, &t->budget[0] )
                ||   !dset_number( w[4], 0.0, 15.0, &t->budget[1] )
                ||   !dset_number( w[6], 0.0, 15.0, &t->budget[2] )
                ||   t->budget[0] <= 0.0 || t->budget[0] > t->budget[1]
                ||   t->budget[1] > t->budget[2] )
                    DSET_FAIL( "line %d: budget 2 <a> 4 <b> full <c>, 0 < a <= b <= c <= 15",
                               lineno );
                have_budget = true;
            }
            else if ( !strcmp( w[0], "proc" ) )
            {
                if ( n != 3 || strcmp( w[1], "chance" )
                ||   !dset_number( w[2], 0.0, 50.0, &t->proc_chance ) )
                    DSET_FAIL( "line %d: proc chance <0-50>", lineno );
                have_proc = true;
            }
            else
                DSET_FAIL( "line %d: %.20s before any #SET", lineno, w[0] );
            continue;
        }
        if ( !strcmp( w[0], "name" ) )
        {
            if ( !dset_text_ok( dset_rest( line ), DSET_NAME - 1 ) )
                DSET_FAIL( "line %d: a name of 1-%d plain characters", lineno, DSET_NAME - 1 );
            toc_strlcpy( s->name, dset_rest( line ), sizeof(s->name) );
        }
        else if ( !strcmp( w[0], "classes" ) )
        {
            if ( n < 2 )
                DSET_FAIL( "line %d: classes <class> ...", lineno );
            for ( i = 1; i < n; i++ )
            {
                int c = dloot_class_named( w[i] );

                if ( c < 0 || s->cls[c] )
                    DSET_FAIL( "line %d: %.20s is no class, or twice", lineno, w[i] );
                s->cls[c] = true;
            }
        }
        else if ( !strcmp( w[0], "piece" ) )
        {
            const char *name;
            size_t nlen;

            if ( n < 3 || dset_slot_named( w[1] ) < 0 )
                DSET_FAIL( "line %d: piece <slot> <name>", lineno );
            if ( s->npiece >= DSET_PIECES )
                DSET_FAIL( "line %d: at most %d pieces", lineno, DSET_PIECES );
            for ( i = 0; i < s->npiece; i++ )
                if ( !strcmp( s->slot[i], w[1] ) )
                    DSET_FAIL( "line %d: two pieces for the %s", lineno, w[1] );
            name = dset_rest( dset_rest( line ) );     /* past the slot */
            nlen = strlen( name );
            s->plural[s->npiece] = nlen > 0 && name[nlen - 1] == '*';
            if ( s->plural[s->npiece] )
                nlen--;
            if ( nlen == 0 || nlen >= DSET_PIECE_NAME )
                DSET_FAIL( "line %d: a piece's name of 1-%d characters", lineno,
                           DSET_PIECE_NAME - 1 );
            memcpy( s->piece[s->npiece], name, nlen );
            s->piece[s->npiece][nlen] = '\0';
            if ( !dset_text_ok( s->piece[s->npiece], DSET_PIECE_NAME - 1 )
            ||   strchr( s->piece[s->npiece], '*' ) != NULL )
                DSET_FAIL( "line %d: a piece's name of plain characters", lineno );
            toc_strlcpy( s->slot[s->npiece], w[1], sizeof(s->slot[0]) );
            s->npiece++;
        }
        else if ( !strcmp( w[0], "bonus" ) )
        {
            if ( !dset_bonus_line( s, w, n, lineno, err, errsz ) )
                return false;
        }
        else
            DSET_FAIL( "line %d: %.20s is no field of a set", lineno, w[0] );
    }
    if ( s != NULL && !dset_finish( s, err, errsz ) )
        return false;
    if ( t->version <= 0 || !have_chance || !have_budget || !have_proc )
        DSET_FAIL( "the version, chance, budget and proc rows are all wanted" );
    for ( i = 0; i < t->nset; i++ )
        for ( j = 0; j < i; j++ )
            if ( t->set[i].id == t->set[j].id )
                DSET_FAIL( "set %d twice", t->set[i].id );
    return true;
}

/* Reads sets.dat; true and the table in force when it holds, else the old
   table stays and why says what was wrong. */
static bool dset_load( char *why, size_t size )
{
    char *text = dset_read_file( DSET_FILE ), line[MAX_STRING_LENGTH];
    bool ok;

    if ( text == NULL )
    {
        snprintf( why, size, "%s cannot be read", DSET_FILE );
        ok = false;
    }
    else
    {
        ok = dset_parse( text, &dset_scratch, why, size );
        free( text );
    }
    if ( ok )
    {
        dset_tab = dset_scratch;
        snprintf( line, sizeof(line), "dungeon_sets: %d sets read (version %d).", dset_tab.nset,
                  dset_tab.version );
        log_string( line );
        snprintf( line, sizeof(line), "action=read sets=%d version=%d", dset_tab.nset,
                  dset_tab.version );
        dungeon_summary_row( "sets", 0, line );
    }
    else
    {
        snprintf( line, sizeof(line), "dungeon_sets: sets.dat refused, the old table kept: %.300s",
                  why );
        bug( line, 0 );
    }
    return ok;
}

static void dset_ready( void )
{
    char why[256];

    if ( dset_tried )
        return;
    dset_tried = true;
    dset_load( why, sizeof(why) );
}

static const DSET *dset_find( int id )
{
    int i;

    dset_ready();
    for ( i = 0; i < dset_tab.nset; i++ )
        if ( dset_tab.set[i].id == id )
            return &dset_tab.set[i];
    return NULL;
}

static const DSET *dset_named( const char *key )
{
    int i;

    dset_ready();
    for ( i = 0; i < dset_tab.nset; i++ )
        if ( !str_cmp( dset_tab.set[i].key, key ) )
            return &dset_tab.set[i];
    return NULL;
}

static int dset_slot_index( const DSET *s, const char *slot )
{
    int k;

    for ( k = 0; k < s->npiece; k++ )
        if ( !strcmp( s->slot[k], slot ) )
            return k;
    return -1;
}

/* The pieces a step wants: 2, 4, the whole set. */
static int dset_needs( const DSET *s, int tier )
{
    return tier == 0 ? 2 : tier == 1 ? 4 : s->npiece;
}

/* The step's own share: its cumulative budget less the step before it. */
static double dset_step_pct( const DSET *s, int tier )
{
    double before = 0.0;
    int k;

    for ( k = tier - 1; k >= 0; k-- )
        if ( s->tier[k].present )
        {
            before = dset_tab.budget[k];
            break;
        }
    return UMAX( 0.0, dset_tab.budget[tier] - before );
}

/* ============================================================== pieces */

int dungeon_set_of( const OBJ_DATA *obj )
{
    const AFFECT_DATA *paf;

    if ( obj == NULL || gsn_dungeon_set <= 0 || !dungeon_loot_item( obj ) )
        return 0;
    for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( paf->type == gsn_dungeon_set && paf->level > 0 )
            return paf->level;
    return 0;
}

bool dungeon_set_piece( const OBJ_DATA *obj )
{
    int id = dungeon_set_of( obj );

    return id > 0 && dset_find( id ) != NULL;
}

double dungeon_set_reserve_pct( const OBJ_DATA *obj )
{
    return dungeon_set_piece( obj ) ? dset_tab.budget[2] : 0.0;
}

int dungeon_set_roll( CHAR_DATA *receiver, int cls, int quality, int run_id, const char **slot,
                      double *reserve_pct )
{
    const DSET *cand[DSET_MAX], *s;
    const char *theme;
    double weight[DSET_PIECES], total = 0.0, r;
    int n = 0, i, k;
    OBJ_DATA *obj;

    *slot = NULL;
    *reserve_pct = 0.0;
    if ( receiver == NULL || IS_NPC(receiver) || quality < DQUALITY_EPIC || run_id <= 0
    ||   cls < 0 || cls >= MAX_CLASS || ( theme = dungeon_run_theme_key( run_id ) ) == NULL )
        return 0;
    dset_ready();
    for ( i = 0; i < dset_tab.nset; i++ )
        if ( !strcmp( dset_tab.set[i].theme, theme ) && dset_tab.set[i].cls[cls] )
            cand[n++] = &dset_tab.set[i];
    if ( n == 0 || number_range( 1, 10000 )
                   > (int) ( 100.0 * dset_tab.chance[quality >= DQUALITY_LEGENDARY ? 1 : 0] ) )
        return 0;
    s = cand[number_range( 0, n - 1 )];
    /* A slot the finder does not hold yet is three times as likely. */
    for ( k = 0; k < s->npiece; k++ )
        weight[k] = 3.0;
    for ( obj = receiver->carrying; obj != NULL; obj = obj->next_content )
        if ( dungeon_set_of( obj ) == s->id
        &&   ( k = dset_slot_index( s, dloot_piece_slot_name( obj ) ) ) >= 0 )
            weight[k] = 1.0;
    for ( k = 0; k < s->npiece; k++ )
        total += weight[k];
    r = total * number_range( 0, 9999 ) / 10000.0;
    for ( k = 0; k < s->npiece - 1 && r >= weight[k]; k++ )
        r -= weight[k];
    *slot = s->slot[k];
    *reserve_pct = dset_tab.budget[2];
    return s->id;
}

/* A piece's keywords: its name's words, small, without apostrophes and
   the little words, then the set's key, "set" and the quality's word. */
static void dset_keywords( char *out, size_t size, const char *name, const char *key,
                           int quality )
{
    char buf[MAX_INPUT_LENGTH], word[MAX_INPUT_LENGTH];
    const char *p = buf;

    snprintf( buf, sizeof(buf), "%s %s set %s", name, key,
              quality >= 0 ? dloot_quality_name( quality ) : "" );
    out[0] = '\0';
    while ( *p != '\0' )
    {
        size_t n = 0;

        while ( *p == ' ' )
            p++;
        while ( *p != '\0' && *p != ' ' && n + 1 < sizeof(word) )
        {
            if ( *p != '\'' && *p != ',' )
                word[n++] = (char) tolower( (unsigned char) *p );
            p++;
        }
        word[n] = '\0';
        if ( n == 0 || !strcmp( word, "the" ) || !strcmp( word, "of" ) || !strcmp( word, "a" )
        ||   !strcmp( word, "s" ) || is_name( word, out ) )
            continue;
        if ( out[0] != '\0' )
            toc_strlcat( out, " ", size );
        toc_strlcat( out, word, size );
    }
}

void dungeon_set_mark( OBJ_DATA *obj, int set_id, int run_id, CHAR_DATA *receiver, int source )
{
    const DSET *s = dset_find( set_id );
    char keys[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    EXTRA_DESCR_DATA *ed;
    AFFECT_DATA *paf;
    int k;

    if ( obj == NULL || s == NULL || gsn_dungeon_set <= 0
    ||   ( k = dset_slot_index( s, dloot_piece_slot_name( obj ) ) ) < 0 )
        return;
    dset_keywords( keys, sizeof(keys), s->piece[k], s->key, dungeon_item_quality( obj ) );
    free_string( obj->name );
    obj->name = str_dup( keys );
    free_string( obj->short_descr );
    obj->short_descr = str_dup( s->piece[k] );
    snprintf( buf, sizeof(buf), "%s %s here.", s->piece[k], s->plural[k] ? "lie" : "lies" );
    buf[0] = UPPER( buf[0] );
    free_string( obj->description );
    obj->description = str_dup( buf );
    /* The history keeps its lines; its first names the piece anew, and it
       says whose set it is. */
    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
        if ( ed->keyword != NULL && is_name( "provenance", ed->keyword ) && ed->description != NULL )
        {
            const char *at = strstr( ed->description, ", item level" );

            snprintf( buf, sizeof(buf), "%s%s", s->piece[k], at != NULL ? at : ".\n\r" );
            toc_strlcat( buf, "One of ", sizeof(buf) );
            toc_strlcat( buf, s->name, sizeof(buf) );
            toc_strlcat( buf, ".\n\r", sizeof(buf) );
            free_string( ed->description );
            ed->description = str_dup( buf );
            if ( strcmp( ed->keyword, "provenance" ) != 0 )
            {
                snprintf( buf, sizeof(buf), "%s provenance", keys );
                free_string( ed->keyword );
                ed->keyword = str_dup( buf );
            }
            break;
        }
    paf = new_affect();
    paf->type = gsn_dungeon_set;
    paf->level = (sh_int) set_id;
    paf->duration = -1;
    paf->location = APPLY_NONE;
    paf->modifier = 0;
    paf->bitvector = 0;
    paf->bitvector2 = 0;
    paf->rounds = 0;
    paf->next = obj->affected;
    obj->affected = paf;
    if ( run_id > 0 )
    {
        char fields[128];

        snprintf( fields, sizeof(fields), "set=%d slot=", s->id );
        toc_strlcat( fields, s->slot[k], sizeof(fields) );
        toc_strlcat( fields, " key=", sizeof(fields) );
        toc_strlcat( fields, s->key, sizeof(fields) );
        dungeon_log_item_with( run_id, "set", receiver, obj, source, fields );
    }
}

/* =============================================================== worn */

typedef struct dset_worn
{
    const DSET *set;
    const OBJ_DATA *piece[DSET_PIECES];
    int    n;
    double sumc;                    /* the counted pieces' summed ceilings */
} DSET_WORN;

typedef struct dset_gift
{
    int    tag;                     /* set id x 10 + step (1-3) */
    sh_int apply;
    int    modifier;
    int    bitvector;
} DSET_GIFT;

static int dset_class( const CHAR_DATA *ch )
{
    return ch != NULL && ch->class >= 0 && ch->class < MAX_CLASS ? ch->class : CLASS_WARRIOR;
}

/* The sets ch wears: a slot counts once, by its best piece. */
static void dset_accum_piece( const OBJ_DATA *obj, DSET_WORN *w, int *n, int max )
{
    const DSET *s;
    int id, i, k;

    if ( obj == NULL || ( id = dungeon_set_of( obj ) ) <= 0
    ||   ( s = dset_find( id ) ) == NULL
    ||   ( k = dset_slot_index( s, dloot_piece_slot_name( obj ) ) ) < 0 )
        return;
    for ( i = 0; i < *n && w[i].set != s; i++ )
        ;
    if ( i == *n )
    {
        if ( *n >= max )
            return;
        memset( &w[*n], 0, sizeof(w[*n]) );
        w[*n].set = s;
        (*n)++;
    }
    if ( w[i].piece[k] == NULL || obj->level > w[i].piece[k]->level )
        w[i].piece[k] = obj;
}

static int dset_worn_sets_ex( CHAR_DATA *ch,
                              const OBJ_DATA *gone1, const OBJ_DATA *gone2,
                              const OBJ_DATA *gone3, const OBJ_DATA *added,
                              DSET_WORN *w, int max )
{
    OBJ_DATA *obj;
    int n = 0, i, k, cls = dset_class( ch );

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc == WEAR_NONE
        ||   obj == gone1 || obj == gone2 || obj == gone3 || obj == added )
            continue;
        dset_accum_piece( obj, w, &n, max );
    }
    if ( added != NULL )
        dset_accum_piece( added, w, &n, max );
    for ( i = 0; i < n; i++ )
        for ( k = 0; k < w[i].set->npiece; k++ )
            if ( w[i].piece[k] != NULL )
            {
                w[i].n++;
                w[i].sumc += dloot_ceiling_for( w[i].piece[k], cls );
            }
    return n;
}

static int dset_worn_sets( CHAR_DATA *ch, DSET_WORN *w, int max )
{
    return dset_worn_sets_ex( ch, NULL, NULL, NULL, NULL, w, max );
}

/* What one point of a stat is worth to a class (the Gear Finder's). */
static double dset_unit( int cls, sh_int apply )
{
    return dloot_affect_score( cls, apply,
                               apply == APPLY_AC || apply == APPLY_SAVING_SPELL ? -1 : 1 );
}

/* A step's stats for a class from its budget. The dearest point first:
   each stat its share rounded to whole points, never past what is left;
   the cheapest takes what remains; then any crumb left a point at a time
   while a whole point fits. Its score never passes the budget. Amounts
   into amt[], the score back. */
static double dset_amounts( const DSET_TIER *t, int cls, double budget, int amt[] )
{
    double unit[DSET_STATS], left = UMAX( 0.0, budget ), spent = 0.0;
    int order[DSET_STATS], i, j, guard, last = -1;
    bool grew;

    for ( i = 0; i < t->nstat; i++ )
    {
        amt[i] = 0;
        unit[i] = dset_unit( cls, t->stat[i].apply );
        order[i] = i;
    }
    for ( i = 1; i < t->nstat; i++ )
        for ( j = i; j > 0 && unit[order[j]] > unit[order[j - 1]]; j-- )
        {
            int k = order[j];

            order[j] = order[j - 1];
            order[j - 1] = k;
        }
    for ( i = 0; i < t->nstat; i++ )
        if ( unit[order[i]] > 1e-9 )
            last = order[i];
    for ( i = 0; i < t->nstat; i++ )
    {
        int k = order[i];
        double want;

        if ( unit[k] <= 1e-9 )
            continue;
        want = k == last ? left / unit[k]
             : UMIN( floor( left / unit[k] + 1e-9 ),
                     floor( budget * t->stat[k].share / 100.0 / unit[k] + 0.5 ) );
        amt[k] = (int) URANGE( 0.0, floor( want + 1e-9 ), 10000.0 );
        left -= amt[k] * unit[k];
        spent += amt[k] * unit[k];
    }
    for ( guard = 0, grew = true; grew && guard < 2000; guard++ )
    {
        grew = false;
        for ( i = 0; i < t->nstat; i++ )
            if ( unit[i] > 1e-9 && unit[i] <= left + 1e-9 && amt[i] < 10000 )
            {
                amt[i]++;
                left -= unit[i];
                spent += unit[i];
                grew = true;
            }
    }
    return spent;
}

/* The gifts of the steps n pieces reach, on summed ceilings sumc. */
static int dset_gifts( const DSET *s, int n, double sumc, int cls, DSET_GIFT *g, int max,
                       double *score )
{
    int tier, i, count = 0;

    if ( score != NULL )
        *score = 0.0;
    for ( tier = 0; tier < DSET_TIERS; tier++ )
    {
        const DSET_TIER *t = &s->tier[tier];
        int amt[DSET_STATS];
        double sc;

        if ( !t->present || n < dset_needs( s, tier ) )
            continue;
        sc = dset_amounts( t, cls, dset_step_pct( s, tier ) / 100.0 * sumc, amt );
        if ( score != NULL )
            *score += sc;
        for ( i = 0; i < t->nstat && count < max; i++ )
            if ( amt[i] > 0 )
            {
                g[count].tag = s->id * 10 + tier + 1;
                g[count].apply = t->stat[i].apply;
                g[count].modifier = t->stat[i].apply == APPLY_AC
                                 || t->stat[i].apply == APPLY_SAVING_SPELL ? -amt[i] : amt[i];
                g[count].bitvector = 0;
                count++;
            }
        if ( t->power != 0 && count < max )
        {
            g[count].tag = s->id * 10 + tier + 1;
            g[count].apply = APPLY_NONE;
            g[count].modifier = 0;
            g[count].bitvector = t->power;
            count++;
        }
    }
    return count;
}

/* The highest step n pieces reach: 0 none, 1-3. */
static int dset_step( const DSET *s, int n )
{
    int tier, top = 0;

    for ( tier = 0; tier < DSET_TIERS; tier++ )
        if ( s->tier[tier].present && n >= dset_needs( s, tier ) )
            top = tier + 1;
    return top;
}

double dungeon_set_worn_score( CHAR_DATA *ch )
{
    DSET_WORN w[DSET_MAX];
    DSET_GIFT g[DSET_GIFTS];
    double sum = 0.0, sc;
    int n, i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0.0;
    n = dset_worn_sets( ch, w, DSET_MAX );
    for ( i = 0; i < n; i++ )
    {
        dset_gifts( w[i].set, w[i].n, w[i].sumc, dset_class( ch ), g, DSET_GIFTS, &sc );
        sum += sc;
    }
    return sum;
}

int dungeon_set_preview( CHAR_DATA *ch,
                         const OBJ_DATA *gone1, const OBJ_DATA *gone2,
                         const OBJ_DATA *gone3, const OBJ_DATA *added,
                         AFFECT_DATA *out, int max )
{
    DSET_WORN w[DSET_MAX];
    DSET_GIFT g[DSET_GIFTS];
    int n, ng = 0, i, count = 0;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   out == NULL || max <= 0 || gsn_dungeon_set <= 0 )
        return 0;
    n = dset_worn_sets_ex( ch, gone1, gone2, gone3, added, w, DSET_MAX );
    for ( i = 0; i < n && ng < DSET_GIFTS; i++ )
        ng += dset_gifts( w[i].set, w[i].n, w[i].sumc, dset_class( ch ),
                          g + ng, DSET_GIFTS - ng, NULL );
    for ( i = 0; i < ng && count < max; i++ )
    {
        memset( &out[count], 0, sizeof(out[count]) );
        out[count].type = gsn_dungeon_set;
        out[count].location = g[i].apply;
        out[count].modifier = g[i].modifier;
        out[count].bitvector = g[i].bitvector;
        count++;
    }
    return count;
}

static void dset_strip( CHAR_DATA *ch )
{
    AFFECT_DATA *paf, *next;

    for ( paf = ch->affected; paf != NULL; paf = next )
    {
        next = paf->next;
        if ( paf->type == gsn_dungeon_set )
            affect_remove( ch, paf );
    }
}

static bool dset_refresh_once( CHAR_DATA *ch, bool quiet )
{
    DSET_WORN w[DSET_MAX];
    DSET_GIFT want[DSET_GIFTS];
    bool used[DSET_GIFTS];
    int old_id[DSET_MAX], old_step[DSET_MAX], nold = 0;
    int n, nwant = 0, have = 0, i, j;
    AFFECT_DATA *paf;
    bool same = true;

    n = dset_worn_sets( ch, w, DSET_MAX );
    for ( i = 0; i < n; i++ )
        nwant += dset_gifts( w[i].set, w[i].n, w[i].sumc, dset_class( ch ), want + nwant,
                             DSET_GIFTS - nwant, NULL );
    memset( used, 0, sizeof(used) );
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
    {
        if ( paf->type != gsn_dungeon_set )
            continue;
        have++;
        /* What was on, a set at a time, for the messages. */
        for ( j = 0; j < nold && old_id[j] != paf->level / 10; j++ )
            ;
        if ( j == nold && nold < DSET_MAX )
        {
            old_id[nold] = paf->level / 10;
            old_step[nold++] = 0;
        }
        if ( j < nold )
            old_step[j] = UMAX( old_step[j], paf->level % 10 );
        for ( j = 0; j < nwant; j++ )
            if ( !used[j] && want[j].tag == paf->level && want[j].apply == paf->location
            &&   want[j].modifier == paf->modifier && want[j].bitvector == paf->bitvector )
            {
                used[j] = true;
                break;
            }
        if ( j == nwant )
            same = false;
    }
    if ( same && have == nwant )
        return false;
    dset_strip( ch );
    for ( i = 0; i < nwant; i++ )
    {
        AFFECT_DATA af;

        memset( &af, 0, sizeof(af) );
        af.type = gsn_dungeon_set;
        af.duration = -1;
        af.location = want[i].apply;
        af.modifier = want[i].modifier;
        af.bitvector = want[i].bitvector;
        af.bitvector2 = 0;
        affect_to_char( ch, &af );
        /* affect_to_char puts it first, and keeps no level: the tag. */
        if ( ch->affected != NULL && ch->affected->type == gsn_dungeon_set )
            ch->affected->level = (sh_int) want[i].tag;
    }
    /* What changed, a set at a time. */
    for ( i = 0; i < n; i++ )
    {
        const DSET *s = w[i].set;
        int now = dset_step( s, w[i].n ), was = 0;
        char buf[MAX_STRING_LENGTH], fields[160];

        for ( j = 0; j < nold; j++ )
            if ( old_id[j] == s->id )
                was = old_step[j];
        if ( now == was )
            continue;
        if ( !quiet )
        {
            snprintf( buf, sizeof(buf), now > was
                      ? "%s awakens: %d of its %d pieces worn.\n\r"
                      : "%s weakens: %d of its %d pieces worn.\n\r", s->name, w[i].n, s->npiece );
            send_to_char( buf, ch );
        }
        if ( now == DSET_TIERS && was < DSET_TIERS )
        {
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_SET_COMPLETE, true );
            snprintf( fields, sizeof(fields), "serial=%d set=%d pieces=%d action=complete",
                      ch->pcdata->serial, s->id, w[i].n );
            dungeon_summary_row( "set", 0, fields );
        }
    }
    if ( !quiet )
        for ( j = 0; j < nold; j++ )
        {
            const DSET *s = dset_find( old_id[j] );
            char buf[MAX_STRING_LENGTH];

            for ( i = 0; i < n && w[i].set != s; i++ )
                ;
            if ( s != NULL && i == n && old_step[j] > 0 )
            {
                snprintf( buf, sizeof(buf), "%s falls quiet.\n\r", s->name );
                send_to_char( buf, ch );
            }
        }
    return true;
}

void dungeon_set_refresh( CHAR_DATA *ch, bool quiet )
{
    static int depth;
    static bool again;
    int pass;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || gsn_dungeon_set <= 0 )
        return;
    /* A bonus going on or off can drop a weapon (affect_modify), which
       comes back here: done once the outer refresh is. */
    if ( depth > 0 )
    {
        again = true;
        return;
    }
    depth++;
    for ( pass = 0; pass < 3; pass++ )
    {
        again = false;
        dset_refresh_once( ch, quiet );
        if ( !again )
            break;
    }
    depth--;
}

/* A pool's maximum and its carry (what lies past POOL_MAX), less a set's
   bonus, split again as hero_saved_pools stores them: the bonus came off
   the carry first, never off a capped maximum while the carry kept it
   (review, Dec 4, 2026). */
static void dset_pool_less( int *max, long long *carry, long long bonus )
{
    long long wide = (long long) *max + *carry - bonus;
    long long stored = wide > POOL_MAX ? POOL_MAX : wide < POOL_FLOOR ? POOL_FLOOR : wide;

    *carry = wide - stored;
    *max = (int) stored;
}

void dungeon_set_saved_pools( CHAR_DATA *ch, int *hit, int *max_hit, long long *carry_hit,
                              int *mana, int *max_mana, long long *carry_mana )
{
    const AFFECT_DATA *paf;
    long long hp = 0, mn = 0;

    if ( ch == NULL || IS_NPC(ch) || gsn_dungeon_set <= 0 )
        return;
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == gsn_dungeon_set )
        {
            if ( paf->location == APPLY_HIT )
                hp += paf->modifier;
            else if ( paf->location == APPLY_MANA )
                mn += paf->modifier;
        }
    if ( hp != 0 )
    {
        dset_pool_less( max_hit, carry_hit, hp );
        if ( *max_hit < 1 )
            *max_hit = 1;
        *hit = UMIN( *hit, *max_hit );
    }
    if ( mn != 0 )
    {
        dset_pool_less( max_mana, carry_mana, mn );
        if ( *max_mana < 1 )
            *max_mana = 1;
        if ( *mana > *max_mana )
            *mana = *max_mana;
    }
}

void dungeon_sets_tick( void )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *ch = d->original != NULL ? d->original : d->character;

        if ( d->connected == CON_PLAYING && ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL )
            dungeon_set_refresh( ch, true );
    }
}

void dungeon_set_round( CHAR_DATA *ch )
{
    DSET_WORN w[DSET_MAX];
    CHAR_DATA *victim;
    int n, i;

    /* Awake and never in a safe room, as ascendance_round_strike (review,
       Dec 4, 2026). */
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ( victim = ch->fighting ) == NULL
    ||   ch->in_room == NULL || victim->in_room != ch->in_room || !IS_AWAKE(ch)
    ||   IS_SET(ch->in_room->room_flags, ROOM_SAFE) )
        return;
    n = dset_worn_sets( ch, w, DSET_MAX );
    for ( i = 0; i < n; i++ )
    {
        const DSET *s = w[i].set;
        int sn = s->tier[2].proc;
        char buf[MAX_STRING_LENGTH];

        if ( sn <= 0 || w[i].n < s->npiece
        ||   number_range( 1, 10000 ) > (int) ( dset_tab.proc_chance * 100.0 ) )
            continue;
        if ( skill_table[sn].target != TAR_CHAR_OFFENSIVE && ch->hit >= ch->max_hit )
            continue;
        snprintf( buf, sizeof(buf), "%s answers the fight: %s.\n\r", s->name,
                  skill_table[sn].name );
        send_to_char( buf, ch );
        obj_cast_spell( sn, ch->level, ch,
                        skill_table[sn].target == TAR_CHAR_OFFENSIVE ? victim : ch, NULL );
        return;     /* one a round */
    }
}

/* =============================================================== card */

/* Colour off (dungeon_compare.c's dq_mode): the active steps say so. */
static bool dset_plain( CHAR_DATA *ch )
{
    return !color_is_enabled( ch ) || ( ch->desc != NULL && !ch->desc->color );
}

static void dset_card_line( CHAR_DATA *ch, bool reader, const char *label, const char *text,
                            bool lit )
{
    char buf[MAX_STRING_LENGTH];

    if ( reader )
        snprintf( buf, sizeof(buf), "%.31s: %.600s.\n\r", label, text );
    else if ( lit )
        snprintf( buf, sizeof(buf), "  {11%-13.31s %.600s{00\n\r", label, text );
    else
        snprintf( buf, sizeof(buf), "  %-13.31s %.600s\n\r", label, text );
    send_to_char( buf, ch );
}

/* A step's words: "+3 hitroll, +20 hit points; seeing the hidden". */
static void dset_step_words( const DSET *s, int tier, int cls, double sumc, char *out,
                             size_t size )
{
    const DSET_TIER *t = &s->tier[tier];
    int amt[DSET_STATS], i, p;
    char part[96];
    bool any = false;

    out[0] = '\0';
    dset_amounts( t, cls, dset_step_pct( s, tier ) / 100.0 * sumc, amt );
    for ( i = 0; i < t->nstat; i++ )
    {
        if ( amt[i] <= 0 )
            continue;
        snprintf( part, sizeof(part), "%s+%d ", any ? ", " : "", amt[i] );
        toc_strlcat( out, part, size );
        toc_strlcat( out, dset_stats[dset_stat_of( t->stat[i].apply )].says, size );
        any = true;
    }
    if ( !any && t->nstat > 0 )
    {
        toc_strlcat( out, "nothing yet at this level", size );
        any = true;
    }
    for ( p = 0; p < DSET_NPOWERS; p++ )
        if ( t->power == dset_powers[p].bit )
        {
            toc_strlcat( out, any ? "; " : "", size );
            toc_strlcat( out, dset_powers[p].says, size );
            any = true;
        }
    if ( t->proc > 0 )
    {
        toc_strlcat( out, any ? "; " : "", size );
        toc_strlcat( out, "now and then in a fight, ", size );
        toc_strlcat( out, skill_table[t->proc].name, size );
    }
}

void dungeon_set_card( CHAR_DATA *ch, OBJ_DATA *obj, bool reader )
{
    DSET_WORN w[DSET_MAX];
    const DSET *s;
    char text[MAX_STRING_LENGTH], label[32];
    int n, i, k, c, worn = 0, tier, cls, nclass = 0, said = 0;
    double sumc = 0.0, each;

    if ( ch == NULL || IS_NPC(ch) || obj == NULL || ( s = dset_find( dungeon_set_of( obj ) ) ) == NULL )
        return;
    cls = dset_class( ch );
    n = dset_worn_sets( ch, w, DSET_MAX );
    for ( i = 0; i < n; i++ )
        if ( w[i].set == s )
        {
            worn = w[i].n;
            sumc = w[i].sumc;
            break;
        }
    /* Steps not reached yet: as if the missing pieces were like these. */
    each = worn > 0 ? sumc / worn : dloot_ceiling_for( obj, cls );

    snprintf( text, sizeof(text), "%s, a %s set for ", s->name, s->theme );
    for ( c = 0; c < MAX_CLASS; c++ )
        nclass += s->cls[c] ? 1 : 0;
    for ( c = 0; c < MAX_CLASS; c++ )
        if ( s->cls[c] )
        {
            said++;
            toc_strlcat( text, said == 1 ? "" : said == nclass ? " and " : ", ", sizeof(text) );
            toc_strlcat( text, dset_class_plural[c], sizeof(text) );
        }
    dset_card_line( ch, reader, "Set", text, false );

    snprintf( text, sizeof(text), "%d of %d", worn, s->npiece );
    for ( k = 0, said = 0; k < s->npiece; k++ )
    {
        bool on = false;

        for ( i = 0; i < n; i++ )
            if ( w[i].set == s && w[i].piece[k] != NULL )
                on = true;
        if ( on )
            continue;
        toc_strlcat( text, said++ == 0 ? "; missing: " : ", ", sizeof(text) );
        toc_strlcat( text, s->slot[k], sizeof(text) );
    }
    dset_card_line( ch, reader, "Pieces worn", text, false );

    for ( tier = 0; tier < DSET_TIERS; tier++ )
    {
        int needs = dset_needs( s, tier );
        bool active = worn >= needs;
        char words[MAX_STRING_LENGTH];

        if ( !s->tier[tier].present )
            continue;
        dset_step_words( s, tier, cls, active ? sumc : each * needs, words, sizeof(words) );
        snprintf( label, sizeof(label), reader ? "With %d pieces" : "%d pieces", needs );
        toc_strlcpy( text, reader ? ( active ? "active, " : "not yet, " ) : "", sizeof(text) );
        toc_strlcat( text, words, sizeof(text) );
        if ( !reader && !active )
            toc_strlcat( text, " (about)", sizeof(text) );
        if ( !reader && active && dset_plain( ch ) )
            toc_strlcat( text, " [active]", sizeof(text) );
        dset_card_line( ch, reader, label, text, active );
    }
}

/* ============================================================== staff */

/* The worst a full set of a class reaches at a level and quality, as a
   percent of the legendary cap of its slots: every piece made at the
   quality and level for the class, each socket filled with the best stone
   the level takes, and the whole set's bonus. Also each first few. */
static void dset_check_one( const DSET *s, int cls, int level, int quality, double *worst,
                            long *over, long *pieces )
{
    OBJ_DATA *obj[DSET_PIECES];
    double score = 0.0, cap = 0.0, ceil_sum = 0.0, bonus;
    DSET_GIFT g[DSET_GIFTS];
    int k, made = 0;

    for ( k = 0; k < s->npiece; k++ )
    {
        obj[k] = dloot_make_set_piece( cls, level, quality, s->slot[k], dset_tab.budget[2],
                                       NULL );
        if ( obj[k] == NULL )
            continue;
        made++;
        ( *pieces )++;
        score += dloot_fill_best_gems( obj[k], cls );
        ceil_sum += dloot_ceiling_for( obj[k], cls );
        cap += dloot_top_share( DQUALITY_LEGENDARY ) / 100.0 * dloot_ceiling_for( obj[k], cls );
        /* The first k+1 worn: what they give with what they reach. */
        dset_gifts( s, made, ceil_sum, cls, g, DSET_GIFTS, &bonus );
        if ( cap > 0.0 )
        {
            double pct = 100.0 * ( score + bonus ) / cap;

            if ( pct > 100.0 + 1e-6 )
                ( *over )++;
            *worst = UMAX( *worst, pct );
        }
    }
    for ( k = 0; k < s->npiece; k++ )
        if ( obj[k] != NULL )
            extract_obj( obj[k] );
}

static void dset_check( CHAR_DATA *ch, int per )
{
    static const int levels[3] = { 20, 40, 55 };
    char buf[MAX_STRING_LENGTH];
    long over = 0, pieces = 0, sets = 0;
    int cls, l, q, i, r;

    dset_ready();
    for ( cls = 0; cls < MAX_CLASS; cls++ )
        for ( l = 0; l < 3; l++ )
        {
            double worst = 0.0;
            int have = 0;

            for ( q = DQUALITY_EPIC; q <= DQUALITY_LEGENDARY; q++ )
                for ( i = 0; i < dset_tab.nset; i++ )
                    if ( dset_tab.set[i].cls[cls] )
                        for ( r = 0; r < per; r++ )
                        {
                            dset_check_one( &dset_tab.set[i], cls, levels[l], q, &worst, &over,
                                            &pieces );
                            sets++;
                            have++;
                        }
            snprintf( buf, sizeof(buf), "  %-12s level %d: %d full sets, the worst at %.1f%% "
                      "of the legendary cap.\n\r", dloot_class_word( cls ), levels[l], have, worst );
            send_to_char( buf, ch );
        }
    snprintf( buf, sizeof(buf), "Set check: %ld sets of %ld pieces, %ld over the cap.\n\r", sets,
              pieces, over );
    send_to_char( buf, ch );
}

static void dset_list( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH], cls[96];
    int i, c, k;

    dset_ready();
    snprintf( buf, sizeof(buf), "Sets (version %d): chance epic %.1f%% legendary %.1f%%, budget "
              "2:%.1f%% 4:%.1f%% full:%.1f%%, proc %.1f%% a round.\n\r", dset_tab.version,
              dset_tab.chance[0], dset_tab.chance[1], dset_tab.budget[0], dset_tab.budget[1],
              dset_tab.budget[2], dset_tab.proc_chance );
    send_to_char( buf, ch );
    for ( i = 0; i < dset_tab.nset; i++ )
    {
        const DSET *s = &dset_tab.set[i];

        cls[0] = '\0';
        for ( c = 0; c < MAX_CLASS; c++ )
            if ( s->cls[c] )
            {
                toc_strlcat( cls, cls[0] != '\0' ? " " : "", sizeof(cls) );
                toc_strlcat( cls, dloot_class_word( c ), sizeof(cls) );
            }
        snprintf( buf, sizeof(buf), "  #%-3d %-12s %-8s %s (%s):", s->id, s->key, s->theme,
                  s->name, cls );
        for ( k = 0; k < s->npiece; k++ )
        {
            toc_strlcat( buf, " ", sizeof(buf) );
            toc_strlcat( buf, s->slot[k], sizeof(buf) );
        }
        toc_strlcat( buf, "\n\r", sizeof(buf) );
        send_to_char( buf, ch );
    }
}

static void dset_worn_show( CHAR_DATA *ch, CHAR_DATA *victim )
{
    DSET_WORN w[DSET_MAX];
    char buf[MAX_STRING_LENGTH];
    int n, i;

    n = dset_worn_sets( victim, w, DSET_MAX );
    snprintf( buf, sizeof(buf), "%s wears %d set%s; set bonus score %.2f.\n\r", victim->name, n,
              n == 1 ? "" : "s", dungeon_set_worn_score( victim ) );
    send_to_char( buf, ch );
    for ( i = 0; i < n; i++ )
    {
        double sc;
        DSET_GIFT g[DSET_GIFTS];
        int ng = dset_gifts( w[i].set, w[i].n, w[i].sumc, dset_class( victim ), g, DSET_GIFTS,
                             &sc ), j;

        snprintf( buf, sizeof(buf), "  #%d %s: %d of %d, step %d, ceilings %.2f, score %.2f:",
                  w[i].set->id, w[i].set->key, w[i].n, w[i].set->npiece,
                  dset_step( w[i].set, w[i].n ), w[i].sumc, sc );
        for ( j = 0; j < ng; j++ )
        {
            char part[64];

            snprintf( part, sizeof(part), " %d:%d:%d", g[j].apply, g[j].modifier, g[j].bitvector );
            toc_strlcat( buf, part, sizeof(buf) );
        }
        toc_strlcat( buf, "\n\r", sizeof(buf) );
        send_to_char( buf, ch );
    }
}

/* DUNGEON SETS [LIST] | RELOAD | CHECK [n] | WORN <player>
   | MAKE <key> <slot> <level> [epic|legendary] [class] */
bool dungeon_sets_staff( CHAR_DATA *ch, const char *arg, char *argument )
{
    char a1[MAX_INPUT_LENGTH], a2[MAX_INPUT_LENGTH], a3[MAX_INPUT_LENGTH], a4[MAX_INPUT_LENGTH],
         a5[MAX_INPUT_LENGTH], a6[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];

    if ( str_cmp( arg, "sets" ) )
        return false;
    argument = one_argument( argument, a1 );
    argument = one_argument( argument, a2 );
    argument = one_argument( argument, a3 );
    argument = one_argument( argument, a4 );
    argument = one_argument( argument, a5 );
    one_argument( argument, a6 );
    if ( a1[0] == '\0' || !str_cmp( a1, "list" ) )
        dset_list( ch );
    else if ( !str_cmp( a1, "reload" ) )
    {
        char why[300];

        dset_tried = true;
        if ( dset_load( why, sizeof(why) ) )
        {
            snprintf( buf, sizeof(buf), "Sets read again: %d sets.\n\r", dset_tab.nset );
            send_to_char( buf, ch );
        }
        else
        {
            snprintf( buf, sizeof(buf), "Refused, and the old sets kept: %s.\n\r", why );
            send_to_char( buf, ch );
        }
        /* Whoever wears a piece gets the new numbers at once. */
        dungeon_sets_tick();
    }
    else if ( !str_cmp( a1, "check" ) )
    {
        int per = 3;

        if ( a2[0] != '\0' && !parse_int( a2, 1, 50, &per ) )
            per = 3;
        dset_check( ch, per );
    }
    else if ( !str_cmp( a1, "worn" ) )
    {
        CHAR_DATA *victim = a2[0] != '\0' ? get_char_world( ch, a2 ) : ch;

        if ( victim == NULL || IS_NPC(victim) )
            send_to_char( "No player by that name.\n\r", ch );
        else
            dset_worn_show( ch, victim );
    }
    else if ( !str_cmp( a1, "make" ) )
    {
        const DSET *s = dset_named( a2 );
        int level = 0, quality = DQUALITY_LEGENDARY, cls = dset_class( ch );
        OBJ_DATA *obj;

        if ( a5[0] != '\0' )
            quality = !str_cmp( a5, "epic" ) ? DQUALITY_EPIC : DQUALITY_LEGENDARY;
        if ( a6[0] != '\0' && dloot_class_named( a6 ) >= 0 )
            cls = dloot_class_named( a6 );
        if ( s == NULL || dset_slot_index( s, a3 ) < 0 || !parse_int( a4, 1, 59, &level ) )
        {
            send_to_char( "DUNGEON SETS MAKE <set> <slot> <level 1-59> [epic|legendary] "
                          "[class].\n\r", ch );
            return true;
        }
        if ( ( obj = dloot_make_set_piece( cls, level, quality, a3, dset_tab.budget[2],
                                           ch->name ) ) == NULL )
        {
            send_to_char( "The dungeon's item templates are missing.\n\r", ch );
            return true;
        }
        dungeon_set_mark( obj, s->id, 0, ch, 0 );
        obj_to_char( obj, ch );
        snprintf( buf, sizeof(buf), "You make $p (%s, level %d, for a %s).",
                  dloot_quality_name( quality ), level, dloot_class_word( cls ) );
        act( buf, ch, obj, NULL, TO_CHAR );
    }
    else
        send_to_char( "DUNGEON SETS [LIST] | RELOAD | CHECK [n] | WORN <player> | MAKE <set> "
                      "<slot> <level> [epic|legendary] [class].\n\r", ch );
    return true;
}
