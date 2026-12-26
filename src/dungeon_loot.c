/*
 * dungeon_loot.c -- the dungeons' loot and gems, wave B part 1
 * (wiki/dungeon-design.md, sections 4 and 5; AGENTS.md, "Dungeons: wave B
 * loot and gems").
 *
 * Every piece is rolled for one member at their own level, aimed at a
 * class (their own, or for a tradeable tier one time in ten another's),
 * and held under a ceiling: the best piece some mobile carries by reset
 * for that slot and level, scored as the Gear Finder scores it under the
 * aimed class's CLASS_WEIGHTS (webadmin/server.py gear_item_score; the
 * weights are tuning.dat's weights.* rows, held equal to it by a test).
 * A quality is a share of that ceiling with gems included: each socket
 * reserves the score the class's best stone of the best grade the level
 * allows would add, so a piece with every socket filled stays under its
 * quality's top share (104% for a legendary) by construction. SOCKET
 * checks it again as a backstop.
 *
 * Sockets are object affects of the non-player skill 'socket', so items
 * save and load with no change to the player file; the history line is
 * an extra description with the keyword "provenance". Epics and
 * legendaries bind when their finder takes them (NODROP, and
 * hyrule_bound_object asks dungeon_bound_object, so remove curse leaves
 * them and nobody else takes them from a corpse).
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
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_tiers.h"   /* nightmare tiers: dungeon_tier_quality */
#include "dungeon_loot.h"
#include "dungeon_map.h"     /* phase 3a: the tattered map is personal too */
#include "dungeon_sets.h"    /* item sets: set pieces, their share, their card */
#include "dungeon_mastery.h" /* theme mastery: more finds in a mastered theme */
#include "db.h"
#include "numparse.h"

sh_int gsn_socket;

/* dtune_validate (dungeon_rules.c) holds the sockets row to this. */
typedef char dl_sockets_row_agrees[DTUNE_SOCKETS_MAX == DLOOT_MAX_SOCKETS - 1 ? 1 : -1];

#define DL_GEMS_FILE       "../area/dungeon/gems.dat"
#define DL_AFFIX_FILE      "../area/dungeon/names/affixes.dat"
#define DL_QUALITY_FILE    "../area/dungeon/names/quality.dat"
#define DL_RARE_FILE       "../area/dungeon/names/rare.dat"
#define DL_EPIC_FILE       "../area/dungeon/names/epic.dat"
#define DL_LEGENDARY_FILE  "../area/dungeon/names/legendary.dat"

#define DL_LEVELS          59           /* item levels 1-59 */
#define DL_NAME_MAX        36           /* the design's cap on a name */
#define DL_WORDS           64
#define DL_LEGENDS         96
#define DL_AFFIXES         40
#define DL_COMPONENTS      12

static const char *const dl_class_name[MAX_CLASS] =
    { "mage", "cleric", "thief", "warrior", "monk", "necromancer" };
static const char *const dl_quality_name[6] =
    { "junk", "common", "magic", "rare", "epic", "legendary" };
/* affixes.dat's six weight columns are war thf monk cle mage necro. */
static const int dl_affix_column[MAX_CLASS] = { 4, 3, 1, 0, 2, 5 };

/* ------------------------------------------------------------- slots */

enum { DS_WEAPON, DS_HEAD, DS_BODY, DS_LEGS, DS_FEET, DS_HANDS, DS_ARMS, DS_SHIELD,
       DS_ABOUT, DS_WAIST, DS_WRIST, DS_FINGER, DS_NECK, DS_N };
enum { SK_WEAPON, SK_BODY, SK_OTHER, SK_JEWEL };
enum { GP_WEAPON, GP_FIST, GP_ARMOUR, GP_JEWEL, GP_N };

typedef struct dl_slot_info
{
    const char *name;
    int  wear;
    int  vnum;
    int  ac_times;          /* the Gear Finder's GEAR_AC_MULTIPLIER */
    int  sockets;           /* SK_ */
    int  place;             /* GP_ */
} DL_SLOT_INFO;

static const DL_SLOT_INFO dl_slot[DS_N] =
{
    { "weapon", ITEM_WIELD,       39820, 1, SK_WEAPON, GP_WEAPON },
    { "head",   ITEM_WEAR_HEAD,   39824, 2, SK_BODY,   GP_ARMOUR },
    { "body",   ITEM_WEAR_BODY,   39823, 3, SK_BODY,   GP_ARMOUR },
    { "legs",   ITEM_WEAR_LEGS,   39825, 2, SK_OTHER,  GP_ARMOUR },
    { "feet",   ITEM_WEAR_FEET,   39826, 1, SK_OTHER,  GP_ARMOUR },
    { "hands",  ITEM_WEAR_HANDS,  39827, 1, SK_OTHER,  GP_ARMOUR },
    { "arms",   ITEM_WEAR_ARMS,   39828, 1, SK_OTHER,  GP_ARMOUR },
    { "shield", ITEM_WEAR_SHIELD, 39829, 1, SK_OTHER,  GP_ARMOUR },
    { "about",  ITEM_WEAR_ABOUT,  39830, 2, SK_OTHER,  GP_ARMOUR },
    { "waist",  ITEM_WEAR_WAIST,  39831, 1, SK_OTHER,  GP_ARMOUR },
    { "wrist",  ITEM_WEAR_WRIST,  39832, 1, SK_OTHER,  GP_JEWEL  },
    { "finger", ITEM_WEAR_FINGER, 39833, 1, SK_JEWEL,  GP_JEWEL  },
    { "neck",   ITEM_WEAR_NECK,   39834, 1, SK_JEWEL,  GP_JEWEL  },
};
#define DL_VNUM_GREAT  39821
#define DL_VNUM_FIST   39822

/* The order blackmarket.c's bm_slot_of tries a prototype's wear flags. */
static const int dl_slot_order[] =
    { DS_FINGER, DS_NECK, DS_BODY, DS_HEAD, DS_LEGS, DS_FEET, DS_HANDS, DS_ARMS,
      DS_ABOUT, DS_WAIST, DS_WRIST, DS_SHIELD, DS_WEAPON };

/* Weapon bases: tuning's aim.base names, the weapon class, the attack
   (const.c attack_table) and the nouns. */
typedef struct dl_base
{
    const char *name;
    int  wclass;
    int  attack;
    const char *nouns[4];
} DL_BASE;

static const DL_BASE dl_bases[] =
{
    { "sword",   WEAPON_SWORD,   3,  { "longsword", "broadsword", "shortsword", "sabre" } },
    { "axe",     WEAPON_AXE,     3,  { "axe", "war axe", "hatchet", NULL } },
    { "polearm", WEAPON_POLEARM, 3,  { "halberd", "glaive", "poleaxe", NULL } },
    { "mace",    WEAPON_MACE,    7,  { "mace", "morning star", "cudgel", NULL } },
    { "flail",   WEAPON_FLAIL,   8,  { "flail", "chain flail", NULL, NULL } },
    { "spear",   WEAPON_SPEAR,   11, { "spear", "lance", NULL, NULL } },
    { "whip",    WEAPON_WHIP,    4,  { "whip", "scourge", NULL, NULL } },
    { "dagger",  WEAPON_DAGGER,  2,  { "dagger", "dirk", "stiletto", "knife" } },
};
#define DL_NBASES ( (int) ( sizeof(dl_bases) / sizeof(dl_bases[0]) ) )

/* Armour nouns, a trailing '*' marking a plural ("gauntlets"). */
static const char *const dl_nouns[DS_N][4] =
{
    { NULL, NULL, NULL, NULL },
    { "helm", "circlet", "hood", "coif" },
    { "breastplate", "hauberk", "jerkin", "robe" },
    { "greaves*", "leggings*", "legguards*", NULL },
    { "boots*", "sabatons*", "sandals*", NULL },
    { "gauntlets*", "gloves*", NULL, NULL },
    { "vambraces*", "sleeves*", "armguards*", NULL },
    { "buckler", "shield", "tower shield", "kite shield" },
    { "cloak", "mantle", "cape", NULL },
    { "belt", "girdle", "sash", NULL },
    { "bracer", "armband", "cuff", NULL },
    { "ring", "band", "signet", NULL },
    { "amulet", "pendant", "torc", NULL },
};

/* ------------------------------------------------------- loaded data */

typedef struct dl_gem_term
{
    sh_int apply;
    int    sign, ck, chh, half, plus_h;   /* sign x (ck k | chh h), /2, + plus_h h */
} DL_GEM_TERM;

typedef struct dl_grade
{
    char name[16];
    int  min, k, h;
} DL_GRADE;

typedef struct dl_gem_type
{
    char name[16];
    char owner[16];
    DL_GEM_TERM term[GP_N][4];
    int  nterm[GP_N];
    bool has_fist;
    int  flag, flag_grade;
} DL_GEM_TYPE;

typedef struct dl_affix
{
    bool  prefix;
    char  word[32];
    int   slots;            /* 0 any, 1 armour, 2 weapon, 3 jewel */
    int   kind;             /* 0 stats, 1 a quality word, 2 a weapon flag */
    sh_int apply[2];
    int   napply;
    int   flag;
    int   min, max;
    int   w[MAX_CLASS];     /* by class index */
} DL_AFFIX;

typedef struct dl_legend
{
    char name[48];
    int  slot;              /* DS_ */
    char lore[96];
} DL_LEGEND;

typedef struct dl_words
{
    int  n;
    char w[DL_WORDS][32];
} DL_WORDS_LIST;

static bool         dl_loaded;
static DL_GRADE     dl_grade[DGEM_GRADES];
static DL_GEM_TYPE  dl_gem[DGEM_TYPES + 1];        /* 1-7 */
static int          dl_ngrades, dl_ntypes;
static DL_AFFIX     dl_affix[DL_AFFIXES];
static int          dl_naffix;
static DL_WORDS_LIST dl_junk, dl_common, dl_rare_first, dl_epic_place;
static DL_WORDS_LIST dl_rare_second[DS_N];
static DL_LEGEND    dl_legend[DL_LEGENDS];
static int          dl_nlegend;

/* The run a drop is made in, for its history line. */
static int  dl_ctx_run, dl_ctx_floor;
static char dl_ctx_where[64];
static long long dl_serial_n;      /* the last serial given */
/* Item sets (dungeon_sets.c): the percent of its ceiling the piece being
   made keeps back for its set's bonuses, 0 for an ordinary piece. */
static double dl_set_pct;

/* ------------------------------------------------------------ reading */

static char *dl_read_file( const char *path )
{
    FILE *fp = fopen( path, "rb" );
    char *buf;
    long len;

    if ( fp == NULL )
        return NULL;
    if ( fseek( fp, 0, SEEK_END ) != 0 || ( len = ftell( fp ) ) < 0 || len > ( 1L << 20 )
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

/* The next line of text, its newline and trailing blanks cut; NULL at the end. */
static char *dl_next_line( char **cursor )
{
    char *line = *cursor, *nl;
    size_t len;

    if ( line == NULL || *line == '\0' )
        return NULL;
    nl = strchr( line, '\n' );
    if ( nl != NULL )
    {
        *nl = '\0';
        *cursor = nl + 1;
    }
    else
        *cursor = line + strlen( line );
    len = strlen( line );
    while ( len > 0 && ( line[len - 1] == '\r' || line[len - 1] == ' ' ) )
        line[--len] = '\0';
    return line;
}

/* Splits on blanks into at most max words of 32; the count. */
static int dl_split( const char *line, char words[][32], int max )
{
    int n = 0;

    while ( *line != '\0' && n < max )
    {
        size_t len = 0;

        while ( *line == ' ' || *line == '\t' )
            line++;
        if ( *line == '\0' )
            break;
        while ( line[len] != '\0' && line[len] != ' ' && line[len] != '\t' )
            len++;
        if ( len > 31 )
            len = 31;
        memcpy( words[n], line, len );
        words[n][len] = '\0';
        n++;
        while ( *line != '\0' && *line != ' ' && *line != '\t' )
            line++;
    }
    return n;
}

static void dl_words_add( DL_WORDS_LIST *list, const char *word )
{
    if ( list->n < DL_WORDS && word[0] != '\0' )
        toc_strlcpy( list->w[list->n++], word, sizeof(list->w[0]) );
}

static sh_int dl_apply_named( const char *name )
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

static int dl_flag_named( const char *name )
{
    if ( !str_cmp( name, "flaming" ) ) return WEAPON_FLAMING;
    if ( !str_cmp( name, "frost" ) )   return WEAPON_FROST;
    if ( !str_cmp( name, "vampiric" ) ) return WEAPON_VAMPIRIC;
    return 0;
}

static int dl_slot_named( const char *name )
{
    int s;

    for ( s = 0; s < DS_N; s++ )
        if ( !str_cmp( name, dl_slot[s].name ) )
            return s;
    return -1;
}

/* gems.dat's amounts: [-][n](k|h)[/2[+]][+[n]h]. */
static bool dl_gem_term_parse( DL_GEM_TERM *t, const char *apply, const char *expr )
{
    const char *s = expr;

    memset( t, 0, sizeof(*t) );
    if ( ( t->apply = dl_apply_named( apply ) ) < 0 )
        return false;
    t->sign = 1;
    if ( *s == '-' )
    {
        t->sign = -1;
        s++;
    }
    {
        int n = 1;

        if ( isdigit( (unsigned char) *s ) )
            n = *s++ - '0';
        if ( *s == 'k' )
            t->ck = n;
        else if ( *s == 'h' )
            t->chh = n;
        else
            return false;
        s++;
    }
    if ( s[0] == '/' && s[1] == '2' )
    {
        s += 2;
        t->half = 1;
        if ( *s == '+' && s[1] != 'h' && !isdigit( (unsigned char) s[1] ) )
        {
            t->half = 2;
            s++;
        }
    }
    if ( *s == '+' )
    {
        s++;
        t->plus_h = 1;
        if ( isdigit( (unsigned char) *s ) )
            t->plus_h = *s++ - '0';
        if ( *s++ != 'h' )
            return false;
    }
    return *s == '\0';
}

static int dl_gem_term_value( const DL_GEM_TERM *t, int k, int h )
{
    int v = t->ck * k + t->chh * h;

    if ( t->half == 1 )
        v /= 2;
    else if ( t->half == 2 )
        v = ( v + 1 ) / 2;
    v += t->plus_h * h;
    return t->sign * v;
}

/* A whole number from a data file or a staff argument, through numparse
   (never atoi: "5abc" is not 5). fallback when the text is not one. */
static int dl_int( const char *text, int fallback )
{
    int n;

    return parse_int( text, INT_MIN, INT_MAX, &n ) ? n : fallback;
}

/* Every listed word a whole number; a data row with one that is not is
   refused whole (logged), never half read. */
static bool dl_ints( const char *file, char words[][32], int first, int count, int *out )
{
    int i;

    for ( i = 0; i < count; i++ )
        if ( !parse_int( words[first + i], INT_MIN, INT_MAX, &out[i] ) )
        {
            char msg[MAX_STRING_LENGTH];

            snprintf( msg, sizeof(msg), "dungeon_loot: %s: '%.31s' is not a number; row skipped.",
                      file, words[first + i] );
            bug( msg, 0 );
            return false;
        }
    return true;
}

static void dl_load_gems( void )
{
    char *text = dl_read_file( DL_GEMS_FILE ), *cursor = text, *line;
    char words[40][32];

    dl_ngrades = dl_ntypes = 0;
    if ( text == NULL )
    {
        bug( "dungeon_loot: no " DL_GEMS_FILE "; no gems.", 0 );
        return;
    }
    while ( ( line = dl_next_line( &cursor ) ) != NULL )
    {
        int n, i, place;
        DL_GEM_TYPE *g;

        if ( line[0] == '#' || line[0] == '\0' )
            continue;
        n = dl_split( line, words, 40 );
        if ( n >= 5 && !str_cmp( words[0], "grade" ) && dl_ngrades < DGEM_GRADES )
        {
            int v[3];

            if ( dl_ints( "gems.dat", words, 2, 3, v ) )
            {
                DL_GRADE *gr = &dl_grade[dl_ngrades++];

                toc_strlcpy( gr->name, words[1], sizeof(gr->name) );
                gr->min = v[0];
                gr->k = v[1];
                gr->h = v[2];
            }
            continue;
        }
        if ( n < 4 || str_cmp( words[0], "type" ) || dl_ntypes >= DGEM_TYPES )
            continue;
        g = &dl_gem[++dl_ntypes];
        memset( g, 0, sizeof(*g) );
        toc_strlcpy( g->name, words[1], sizeof(g->name) );
        toc_strlcpy( g->owner, words[2], sizeof(g->owner) );
        place = -1;
        for ( i = 3; i < n; i++ )
        {
            if ( !strcmp( words[i], "|" ) )
            {
                place = place < 0 ? GP_WEAPON : place == GP_WEAPON || place == GP_FIST
                      ? GP_ARMOUR : GP_JEWEL;
                continue;
            }
            if ( place < 0 )
                continue;
            if ( !str_cmp( words[i], "fist" ) )
            {
                place = GP_FIST;
                g->has_fist = true;
                continue;
            }
            if ( !str_cmp( words[i], "flag" ) && i + 2 < n )
            {
                int gr;

                g->flag = dl_flag_named( words[i + 1] );
                for ( gr = 0; gr < dl_ngrades; gr++ )
                    if ( !str_cmp( dl_grade[gr].name, words[i + 2] ) )
                        g->flag_grade = gr;
                i += 2;
                continue;
            }
            if ( i + 1 < n && g->nterm[place] < 4
            &&   dl_gem_term_parse( &g->term[place][g->nterm[place]], words[i], words[i + 1] ) )
                g->nterm[place]++;
            else
                bug( "dungeon_loot: gems.dat has a bonus it cannot read (type %d).", dl_ntypes );
            i++;
        }
    }
    free( text );
    if ( dl_ngrades != DGEM_GRADES || dl_ntypes != DGEM_TYPES )
        bug( "dungeon_loot: gems.dat wants 10 grades and 7 types; it has %d types.", dl_ntypes );
}

static void dl_load_affixes( void )
{
    char *text = dl_read_file( DL_AFFIX_FILE ), *cursor = text, *line;
    char words[16][32];

    dl_naffix = 0;
    if ( text == NULL )
    {
        bug( "dungeon_loot: no " DL_AFFIX_FILE "; no affixes.", 0 );
        return;
    }
    while ( ( line = dl_next_line( &cursor ) ) != NULL )
    {
        DL_AFFIX *a;
        char *plus, *u;
        int c;

        if ( line[0] == '#' || line[0] == '\0' || dl_naffix >= DL_AFFIXES )
            continue;
        if ( dl_split( line, words, 16 ) != 12 )
            continue;
        a = &dl_affix[dl_naffix];
        memset( a, 0, sizeof(*a) );
        a->prefix = !str_cmp( words[0], "prefix" );
        toc_strlcpy( a->word, words[1], sizeof(a->word) );
        for ( u = a->word; *u != '\0'; u++ )
            if ( *u == '_' )
                *u = ' ';
        a->slots = !str_cmp( words[2], "armor" ) ? 1 : !str_cmp( words[2], "weapon" ) ? 2
                 : !str_cmp( words[2], "jewel" ) ? 3 : 0;
        if ( !str_cmp( words[3], "quality" ) )
            a->kind = 1;
        else if ( ( a->flag = dl_flag_named( words[3] ) ) != 0 )
            a->kind = 2;
        else
        {
            plus = strchr( words[3], '+' );
            if ( plus != NULL )
                *plus++ = '\0';
            a->apply[0] = dl_apply_named( words[3] );
            a->napply = 1;
            if ( plus != NULL )
            {
                a->apply[1] = dl_apply_named( plus );
                a->napply = 2;
            }
            if ( a->apply[0] < 0 || ( a->napply == 2 && a->apply[1] < 0 ) )
            {
                bug( "dungeon_loot: affixes.dat has an apply it cannot read.", 0 );
                continue;
            }
        }
        {
            int v[8];

            if ( !dl_ints( "affixes.dat", words, 4, 8, v ) )
                continue;
            a->min = v[0];
            a->max = v[1];
            for ( c = 0; c < MAX_CLASS; c++ )
                a->w[c] = URANGE( 0, v[2 + dl_affix_column[c]], 100 );
        }
        dl_naffix++;
    }
    free( text );
}

static void dl_load_names( void )
{
    char *text, *cursor, *line;
    char words[24][32];

    dl_junk.n = dl_common.n = dl_rare_first.n = dl_epic_place.n = 0;
    if ( ( text = dl_read_file( DL_QUALITY_FILE ) ) != NULL )
    {
        DL_WORDS_LIST *into = NULL;

        for ( cursor = text; ( line = dl_next_line( &cursor ) ) != NULL; )
        {
            if ( !str_cmp( line, "#JUNK" ) )
                into = &dl_junk;
            else if ( !str_cmp( line, "#COMMON" ) )
                into = &dl_common;
            else if ( line[0] == '#' )
                into = NULL;
            else if ( into != NULL )
                dl_words_add( into, line );
        }
        free( text );
    }
    if ( ( text = dl_read_file( DL_RARE_FILE ) ) != NULL )
    {
        int part = 0;

        for ( cursor = text; ( line = dl_next_line( &cursor ) ) != NULL; )
        {
            int n, i, s;

            if ( !str_cmp( line, "#FIRST" ) ) { part = 1; continue; }
            if ( !str_cmp( line, "#SECOND" ) ) { part = 2; continue; }
            if ( line[0] == '#' ) { part = 0; continue; }
            n = dl_split( line, words, 24 );
            if ( part == 1 )
                for ( i = 0; i < n; i++ )
                    dl_words_add( &dl_rare_first, words[i] );
            else if ( part == 2 && n >= 2 && ( s = dl_slot_named( words[0] ) ) >= 0 )
                for ( i = 1; i < n; i++ )
                    dl_words_add( &dl_rare_second[s], words[i] );
        }
        free( text );
    }
    if ( ( text = dl_read_file( DL_EPIC_FILE ) ) != NULL )
    {
        for ( cursor = text; ( line = dl_next_line( &cursor ) ) != NULL; )
            if ( line[0] != '#' && line[0] != '\0' )
                dl_words_add( &dl_epic_place, line );
        free( text );
    }
    dl_nlegend = 0;
    if ( ( text = dl_read_file( DL_LEGENDARY_FILE ) ) != NULL )
    {
        for ( cursor = text; ( line = dl_next_line( &cursor ) ) != NULL; )
        {
            char *bar1, *bar2;
            int s;

            if ( line[0] == '#' || dl_nlegend >= DL_LEGENDS
            ||   ( bar1 = strchr( line, '|' ) ) == NULL
            ||   ( bar2 = strchr( bar1 + 1, '|' ) ) == NULL )
                continue;
            *bar1++ = '\0';
            *bar2++ = '\0';
            if ( ( s = dl_slot_named( bar1 ) ) < 0 || strlen( line ) > DL_NAME_MAX )
                continue;
            toc_strlcpy( dl_legend[dl_nlegend].name, line, sizeof(dl_legend[0].name) );
            toc_strlcpy( dl_legend[dl_nlegend].lore, bar2, sizeof(dl_legend[0].lore) );
            dl_legend[dl_nlegend].slot = s;
            dl_nlegend++;
        }
        free( text );
    }
    /* Never an empty pool. */
    if ( dl_junk.n == 0 ) dl_words_add( &dl_junk, "Battleworn" );
    if ( dl_common.n == 0 ) dl_words_add( &dl_common, "Sturdy" );
    if ( dl_rare_first.n == 0 ) dl_words_add( &dl_rare_first, "Grim" );
    if ( dl_epic_place.n == 0 ) dl_words_add( &dl_epic_place, "Dresden" );
    {
        int s;

        for ( s = 0; s < DS_N; s++ )
            if ( dl_rare_second[s].n == 0 )
                dl_words_add( &dl_rare_second[s], "ward" );
    }
}

static void dl_load( void )
{
    if ( dl_loaded )
        return;
    dl_loaded = true;
    dl_load_gems();
    dl_load_affixes();
    dl_load_names();
}

/* ------------------------------------------------------------- tuning */

static const DTUNE_ROW *dl_row( const char *key )
{
    const DTUNE_TABLE *t = dungeon_tuning_table();

    return t != NULL ? dtune_find( t, key ) : NULL;
}

/* The value `which` places after the word `name` in a row, or def. */
static double dl_field( const char *key, const char *name, int which, double def )
{
    const DTUNE_ROW *r = dl_row( key );
    int i;

    if ( r == NULL )
        return def;
    for ( i = 0; i + 1 + which < r->ntok; i++ )
        if ( !strcmp( r->tok[i], name ) )
        {
            char *end;
            double v = strtod( r->tok[i + 1 + which], &end );

            /* dtune_validate refuses a table with a non-finite or
               out-of-range number here; finite is checked again anyway,
               as a roll casts these to int. */
            return end != r->tok[i + 1 + which] && *end == '\0' && isfinite( v ) ? v : def;
        }
    return def;
}

static int dl_class_of( const CHAR_DATA *ch )
{
    if ( ch == NULL || ch->class < 0 || ch->class >= MAX_CLASS )
        return CLASS_WARRIOR;
    return ch->class;
}

static int dl_class_named( const char *name )
{
    int c;

    for ( c = 0; c < MAX_CLASS; c++ )
        if ( !str_cmp( name, dl_class_name[c] ) )
            return c;
    return -1;
}

/* The Gear Finder's weights for a class, from tuning.dat's weights rows. */
enum { W_STR, W_DEX, W_INT, W_WIS, W_CON, W_MANA, W_HP, W_HIT, W_DAM, W_SAVES, W_N };
static const char *const dl_weight_word[W_N] =
    { "str", "dex", "int", "wis", "con", "mana", "hp", "hitroll", "damroll", "saves" };

static double dl_weight( int cls, int w )
{
    char key[32];

    snprintf( key, sizeof(key), "weights.%s", dl_class_name[URANGE( 0, cls, MAX_CLASS - 1 )] );
    return dl_field( key, dl_weight_word[w], 0, 0.0 );
}

/* ------------------------------------------------------------- scoring */

/* One affect, as gear_item_score counts it. */
static double dl_affect_score( int cls, int location, int modifier )
{
    switch ( location )
    {
    case APPLY_STR:      return modifier * dl_weight( cls, W_STR );
    case APPLY_DEX:      return modifier * dl_weight( cls, W_DEX );
    case APPLY_INT:      return modifier * dl_weight( cls, W_INT );
    case APPLY_WIS:      return modifier * dl_weight( cls, W_WIS );
    case APPLY_CON:      return modifier * dl_weight( cls, W_CON );
    case APPLY_MANA:     return modifier * dl_weight( cls, W_MANA );
    case APPLY_HIT:      return modifier * dl_weight( cls, W_HP );
    case APPLY_HITROLL:  return modifier * dl_weight( cls, W_HIT );
    case APPLY_DAMROLL:  return modifier * dl_weight( cls, W_DAM );
    case APPLY_SAVING_PARA: case APPLY_SAVING_ROD: case APPLY_SAVING_PETRI:
    case APPLY_SAVING_BREATH: case APPLY_SAVING_SPELL:
        return -modifier * dl_weight( cls, W_SAVES );
    case APPLY_AC:       return -modifier * dl_field( "weights.all", "armour", 0, 1.0 );
    default:             return 0.0;
    }
}

static double dl_affects_score( const AFFECT_DATA *paf, int cls )
{
    double s = 0.0;

    for ( ; paf != NULL; paf = paf->next )
    {
        s += dl_affect_score( cls, paf->location, paf->modifier );
        /* An F record's bit: haste a third swing, sanctuary half of every
           blow (gear_item_score's figures). */
        if ( IS_SET( paf->bitvector, AFF_HASTE ) )
            s += dl_weight( cls, W_DAM ) * 10;
        if ( IS_SET( paf->bitvector, AFF_SANCTUARY ) )
            s += dl_weight( cls, W_HP ) * 200;
    }
    return s;
}

static double dl_dice_score( int number, int size, int cls )
{
    return number * ( size + 1 ) / 2.0 * dl_weight( cls, W_DAM ) * 0.5;
}

/* The slot a prototype would be worn in, as the black market sees it;
   -1 for none. A weapon's is the weapon slot, and only a weapon's. */
static int dl_slot_of( int wear_flags, int item_type )
{
    size_t i;

    for ( i = 0; i < sizeof(dl_slot_order) / sizeof(dl_slot_order[0]); i++ )
        if ( IS_SET( wear_flags, dl_slot[dl_slot_order[i]].wear ) )
        {
            int s = dl_slot_order[i];

            if ( ( s == DS_WEAPON ) != ( item_type == ITEM_WEAPON ) )
                return -1;
            return s;
        }
    return -1;
}

static double dl_parts_score( const AFFECT_DATA *proto, const AFFECT_DATA *own, int item_type,
                              const int *value, int slot, int cls )
{
    double s = dl_affects_score( proto, cls ) + dl_affects_score( own, cls );

    if ( item_type == ITEM_WEAPON )
        s += dl_dice_score( value[1], value[2], cls );
    else if ( item_type == ITEM_ARMOR && slot >= 0 )
        s += ( value[0] + value[1] + value[2] + value[3] ) / 4.0 * dl_slot[slot].ac_times;
    return s;
}

double dloot_score( const OBJ_DATA *obj, int cls )
{
    if ( obj == NULL || obj->pIndexData == NULL )
        return 0.0;
    dl_load();
    return dl_parts_score( obj->pIndexData->affected, obj->affected, obj->item_type,
                           obj->value, dl_slot_of( obj->wear_flags, obj->item_type ), cls );
}

/* ------------------------------------------------------------ ceilings */

static float dl_ceil[MAX_CLASS][DS_N][DL_LEVELS + 1];
static float dl_base_best[DS_N][DL_LEVELS + 1];   /* dice average or armour */
static bool  dl_ceil_built;

/* Fills the missing (negative) levels of a row by straight lines between
   the known ones, flat past the ends; fallback when none is known. */
static void dl_interpolate( float *row, float fallback )
{
    int l, prev = -1;

    for ( l = 1; l <= DL_LEVELS; l++ )
    {
        if ( row[l] < 0.0f )
            continue;
        if ( prev < 0 )
        {
            int j;

            for ( j = 1; j < l; j++ )
                row[j] = row[l];
        }
        else
        {
            int j;

            for ( j = prev + 1; j < l; j++ )
                row[j] = row[prev] + ( row[l] - row[prev] ) * (float) ( j - prev )
                                                            / (float) ( l - prev );
        }
        prev = l;
    }
    if ( prev < 0 )
    {
        for ( l = 1; l <= DL_LEVELS; l++ )
            row[l] = fallback * (float) l / (float) DL_LEVELS + 1.0f;
        return;
    }
    for ( l = prev + 1; l <= DL_LEVELS; l++ )
        row[l] = row[prev];
}

static void dl_build_ceilings( void )
{
    static float at[MAX_CLASS][DS_N][DL_LEVELS + 1];
    static float base_at[DS_N][DL_LEVELS + 1];
    int iHash, c, s, l;

    if ( dl_ceil_built )
        return;
    dl_ceil_built = true;
    dl_load();
    for ( s = 0; s < DS_N; s++ )
        for ( l = 0; l <= DL_LEVELS; l++ )
        {
            base_at[s][l] = -1.0f;
            for ( c = 0; c < MAX_CLASS; c++ )
                at[c][s][l] = -1.0f;
        }
    for ( iHash = 0; iHash < MAX_KEY_HASH; iHash++ )
    {
        OBJ_INDEX_DATA *p;

        for ( p = obj_index_hash[iHash]; p != NULL; p = p->next )
        {
            float base;

            /* Race-restricted pieces are left out: the ceiling is what
               anybody of the class could wear. */
            if ( p->level < 1 || p->level > DL_LEVELS
            ||   IS_SET( p->extra_flags, ITEM_RACE_RESTRICTED )
            ||   ( p->item_type != ITEM_ARMOR && p->item_type != ITEM_WEAPON
                && p->item_type != ITEM_CLOTHING && p->item_type != ITEM_TREASURE )
            ||   ( s = dl_slot_of( p->wear_flags, p->item_type ) ) < 0
            ||   !black_market_gear_candidate( p ) )
                continue;
            for ( c = 0; c < MAX_CLASS; c++ )
            {
                float score = (float) dl_parts_score( p->affected, NULL, p->item_type,
                                                      p->value, s, c );

                if ( score > 0.0f && score > at[c][s][p->level] )
                    at[c][s][p->level] = score;
            }
            base = p->item_type == ITEM_WEAPON
                 ? (float) ( p->value[1] * ( p->value[2] + 1 ) ) / 2.0f
                 : p->item_type == ITEM_ARMOR
                 ? (float) ( p->value[0] + p->value[1] + p->value[2] + p->value[3] ) / 4.0f
                 : 0.0f;
            if ( base > base_at[s][p->level] )
                base_at[s][p->level] = base;
        }
    }
    /* The best within five levels below, then ten. */
    for ( s = 0; s < DS_N; s++ )
    {
        for ( l = 1; l <= DL_LEVELS; l++ )
        {
            int width, j;

            for ( c = -1; c < MAX_CLASS; c++ )
            {
                float best = -1.0f;

                for ( width = 5; width <= 10 && best < 0.0f; width += 5 )
                    for ( j = UMAX( 1, l - width ); j <= l; j++ )
                    {
                        float v = c < 0 ? base_at[s][j] : at[c][s][j];

                        if ( v > best )
                            best = v;
                    }
                if ( c < 0 )
                    dl_base_best[s][l] = best;
                else
                    dl_ceil[c][s][l] = best;
            }
        }
        dl_interpolate( dl_base_best[s], s == DS_WEAPON ? 30.0f : 6.0f );
        for ( c = 0; c < MAX_CLASS; c++ )
            dl_interpolate( dl_ceil[c][s], 20.0f );
    }
}

static double dl_ceiling( int cls, int slot, int level )
{
    dl_build_ceilings();
    return dl_ceil[URANGE( 0, cls, MAX_CLASS - 1 )][URANGE( 0, slot, DS_N - 1 )]
                  [URANGE( 1, level, DL_LEVELS )];
}

static double dl_world_base( int slot, int level )
{
    dl_build_ceilings();
    return dl_base_best[URANGE( 0, slot, DS_N - 1 )][URANGE( 1, level, DL_LEVELS )];
}

/* A quality's share of the ceiling, gems included, in percent. */
static void dl_share( int quality, double *lo, double *hi )
{
    static const double dlo[6] = { 30, 55, 70, 82, 90, 96 };
    static const double dhi[6] = { 55, 72, 82, 90, 96, 104 };

    quality = URANGE( 0, quality, 5 );
    *lo = dl_field( "ceiling", dl_quality_name[quality], 0, dlo[quality] );
    *hi = dl_field( "ceiling", dl_quality_name[quality], 1, dhi[quality] );
    *hi = URANGE( 1.0, *hi, 110.0 );
    *lo = URANGE( 0.0, *lo, *hi );
}

double dloot_top_share( int quality )
{
    double lo, hi;

    dl_share( quality, &lo, &hi );
    return hi;
}

static int dl_provenance_nightmare_tier( const OBJ_DATA *obj )
{
    const EXTRA_DESCR_DATA *ed;
    const char *p;
    int tier = 0;

    if ( obj == NULL )
        return 0;
    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
    {
        if ( ed->keyword == NULL || ed->description == NULL )
            continue;
        if ( !is_name( "provenance", ed->keyword ) )
            continue;
        p = strstr( ed->description, "(Nightmare " );
        if ( p != NULL && sscanf( p + 11, "%d", &tier ) == 1 && tier > 0 )
            return tier;
    }
    return 0;
}

static double dl_nightmare_ceil_bonus( int tier )
{
    if ( tier <= 0 )
        return 0.0;
    return URANGE( 0.0, tier * dl_field( "loot.hard", "tier_ceil", 0, 1.5 ), 15.0 );
}

double dloot_top_share_for( const OBJ_DATA *obj, int quality )
{
    return dloot_top_share( quality )
         + dl_nightmare_ceil_bonus( dl_provenance_nightmare_tier( obj ) );
}

/* ---------------------------------------------------------------- gems */

static int dl_gem_place( int slot, bool fist )
{
    if ( fist )
        return GP_FIST;
    return dl_slot[URANGE( 0, slot, DS_N - 1 )].place;
}

/* A gem's bonuses in a place: applies and amounts, the count. */
static int dl_gem_bonus( int id, int place, sh_int apply[], int amount[], int max )
{
    int type = DGEM_TYPE( id ), grade = DGEM_GRADE( id ), row, i, n = 0;
    const DL_GEM_TYPE *g;

    dl_load();
    if ( type < 1 || type > dl_ntypes || grade < 0 || grade >= dl_ngrades )
        return 0;
    g = &dl_gem[type];
    row = place == GP_FIST && !g->has_fist ? GP_WEAPON : place;
    for ( i = 0; i < g->nterm[row] && n < max; i++ )
    {
        int v = dl_gem_term_value( &g->term[row][i], dl_grade[grade].k, dl_grade[grade].h );

        if ( v != 0 )
        {
            apply[n] = g->term[row][i].apply;
            amount[n] = v;
            n++;
        }
    }
    return n;
}

static int dl_gem_flag( int id, int place )
{
    int type = DGEM_TYPE( id ), grade = DGEM_GRADE( id );

    if ( place != GP_WEAPON || type < 1 || type > dl_ntypes || dl_gem[type].flag == 0
    ||   grade < dl_gem[type].flag_grade )
        return 0;
    return dl_gem[type].flag;
}

static double dl_gem_score( int id, int place, int cls )
{
    sh_int apply[4];
    int amount[4], n, i;
    double s = 0.0;

    n = dl_gem_bonus( id, place, apply, amount, 4 );
    for ( i = 0; i < n; i++ )
        s += dl_affect_score( cls, apply[i], amount[i] );
    return s;
}

int dgem_min_level( int id )
{
    int grade = DGEM_GRADE( id );

    dl_load();
    return grade >= 0 && grade < dl_ngrades ? dl_grade[grade].min : 1;
}

/* The best grade an item of this level takes. */
static int dl_best_grade( int level )
{
    int g, best = 0;

    dl_load();
    for ( g = 0; g < dl_ngrades; g++ )
        if ( dl_grade[g].min <= level )
            best = g;
    return best;
}

/* What one socket reserves: the most any stone of the best grade the level
   allows adds in this place, for this class (decided option (a)). */
static double dl_reserve( int cls, int place, int level )
{
    int t, grade = dl_best_grade( level );
    double best = 0.0;

    for ( t = 1; t <= dl_ntypes; t++ )
    {
        double s = dl_gem_score( DGEM_ID( t, grade ), place, cls );

        if ( s > best )
            best = s;
    }
    return best;
}

int dgem_id( const OBJ_DATA *gem )
{
    int v;

    if ( gem == NULL || gem->pIndexData == NULL )
        return 0;
    v = gem->pIndexData->vnum;
    if ( v < OBJ_VNUM_DUNGEON_GEM_LO || v > OBJ_VNUM_DUNGEON_GEM_HI )
        return 0;
    return DGEM_ID( ( v - OBJ_VNUM_DUNGEON_GEM_LO ) / 10 + 1, ( v - OBJ_VNUM_DUNGEON_GEM_LO ) % 10 );
}

bool dungeon_gem_object( const OBJ_DATA *obj )
{
    return dgem_id( obj ) != 0;
}

const char *dgem_name( int id, char *buf, size_t size )
{
    int type = DGEM_TYPE( id ), grade = DGEM_GRADE( id );

    dl_load();
    if ( type < 1 || type > dl_ntypes || grade < 0 || grade >= dl_ngrades )
        toc_strlcpy( buf, "a stone", size );
    else
        snprintf( buf, size, "%s %s %s",
                  strchr( "aeiouAEIOU", dl_grade[grade].name[0] ) != NULL ? "an" : "a",
                  dl_grade[grade].name, dl_gem[type].name );
    return buf;
}

long dloot_kill_value( int level )
{
    return black_market_kill_value( URANGE( 1, level, 60 ) );
}

OBJ_DATA *dgem_create( int id )
{
    OBJ_INDEX_DATA *p;
    OBJ_DATA *gem;
    int type = DGEM_TYPE( id ), grade = DGEM_GRADE( id );

    if ( type < 1 || type > DGEM_TYPES || grade < 0 || grade >= DGEM_GRADES
    ||   ( p = get_obj_index( OBJ_VNUM_DUNGEON_GEM_LO + 10 * ( type - 1 ) + grade ) ) == NULL )
        return NULL;
    gem = create_object( p, -UMAX( 1, p->level ) );
    /* One kill's worth a grade, at the grade's level. */
    gem->cost = ( grade + 1 ) * dloot_kill_value( dgem_min_level( id ) )
              * (long) URANGE( 0, dl_field( "cost.kills", "gem", 0, 1.0 ), 100 );
    return gem;
}

/* ------------------------------------------------------- the history */

static EXTRA_DESCR_DATA *dl_history( const OBJ_DATA *obj )
{
    EXTRA_DESCR_DATA *ed;

    if ( obj == NULL )
        return NULL;
    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
        if ( ed->keyword != NULL && is_name( "provenance", ed->keyword ) )
            return ed;
    return NULL;
}

bool dungeon_loot_item( const OBJ_DATA *obj )
{
    return obj != NULL && obj->pIndexData != NULL
        && obj->pIndexData->vnum >= OBJ_VNUM_DUNGEON_ITEM_LO
        && obj->pIndexData->vnum <= OBJ_VNUM_DUNGEON_ITEM_HI;
}

const char *dloot_quality_name( int quality )
{
    return quality >= 0 && quality < 6 ? dl_quality_name[quality] : "plain";
}

/* A piece's quality, through the one accessor (dungeon_compare.c), which
   alone knows how it is kept; -1 for anything that is not a piece. */
int dloot_quality( const OBJ_DATA *obj )
{
    return dungeon_loot_item( obj ) ? dungeon_item_quality( obj ) : -1;
}

int dloot_aim_class( const OBJ_DATA *obj, const CHAR_DATA *fallback )
{
    EXTRA_DESCR_DATA *ed;
    const char *m;

    if ( ( ed = dl_history( obj ) ) != NULL && ed->description != NULL
    &&   ( m = strstr( ed->description, "ade for a" ) ) != NULL )    /* [Mm]ade */
    {
        char word[32];
        int c;

        m += 9;
        if ( *m == 'n' )
            m++;
        while ( *m == ' ' )
            m++;
        for ( c = 0; c < 31 && isalpha( (unsigned char) m[c] ); c++ )
            word[c] = m[c];
        word[c] = '\0';
        if ( ( c = dl_class_named( word ) ) >= 0 )
            return c;
    }
    return dl_class_of( fallback );
}

static int dl_piece_slot( const OBJ_DATA *obj )
{
    return dl_slot_of( obj->wear_flags, obj->item_type );
}

static bool dl_is_fist( const OBJ_DATA *obj )
{
    return obj != NULL && obj->pIndexData != NULL && obj->pIndexData->vnum == DL_VNUM_FIST;
}

double dloot_ceiling_for( const OBJ_DATA *obj, int cls )
{
    int slot = dl_piece_slot( obj );

    if ( slot < 0 )
        return 0.0;
    return dl_ceiling( cls, slot, obj->level );
}

/* ------------------------------------------------------------- sockets */

static AFFECT_DATA *dl_affect_new( sh_int type, sh_int level, sh_int location, int modifier,
                                   int bitvector )
{
    AFFECT_DATA *paf = new_affect();

    paf->next = NULL;
    paf->type = type;
    paf->level = level;
    paf->duration = -1;
    paf->location = location;
    paf->modifier = modifier;
    paf->bitvector = bitvector;
    paf->bitvector2 = 0;
    paf->rounds = 0;
    return paf;
}

static void dl_affect_add( OBJ_DATA *obj, AFFECT_DATA *paf )
{
    paf->next = obj->affected;
    obj->affected = paf;
}

static bool dl_is_head( const AFFECT_DATA *paf )
{
    return paf->type == gsn_socket && gsn_socket > 0 && paf->level >= 0 && paf->level < 100;
}

/* The sockets, filled first (by gem id, highest first), then the empty
   ones: the same order whatever order the affects were read back in. */
int dloot_sockets( const OBJ_DATA *obj, int ids[], int max )
{
    AFFECT_DATA *paf;
    int n = 0, i, j;

    if ( obj == NULL )
        return 0;
    for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( dl_is_head( paf ) && n < max )
            ids[n++] = paf->level;
    for ( i = 1; i < n; i++ )
        for ( j = i; j > 0 && ids[j] > ids[j - 1]; j-- )
        {
            int t = ids[j];

            ids[j] = ids[j - 1];
            ids[j - 1] = t;
        }
    return n;
}

bool dungeon_has_gems( const OBJ_DATA *obj )
{
    int ids[DLOOT_MAX_SOCKETS + 4];

    return dungeon_loot_item( obj ) && dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 ) > 0
        && ids[0] > 0;
}

/* Takes one affect of the socket skill at this level out of the object. */
static bool dl_take_affect( OBJ_DATA *obj, int level )
{
    AFFECT_DATA *paf, *prev = NULL;

    for ( paf = obj->affected; paf != NULL; prev = paf, paf = paf->next )
        if ( paf->type == gsn_socket && paf->level == level )
        {
            if ( prev == NULL )
                obj->affected = paf->next;
            else
                prev->next = paf->next;
            paf->next = NULL;
            free_affect( paf );
            return true;
        }
    return false;
}

/* The weapon flags the gems in a weapon grant, set anew: the old records
   lifted with the flags they added, then one record for each flag a gem
   gives that the weapon did not have of its own. */
static void dl_refresh_gem_flags( OBJ_DATA *obj )
{
    AFFECT_DATA *paf;
    int ids[DLOOT_MAX_SOCKETS + 4], n, i, want = 0;
    bool again = true;

    while ( again )
    {
        again = false;
        for ( paf = obj->affected; paf != NULL; paf = paf->next )
            if ( paf->type == gsn_socket && paf->level == 200 )
            {
                if ( obj->item_type == ITEM_WEAPON )
                    obj->value[4] &= ~paf->modifier;
                dl_take_affect( obj, 200 );
                again = true;
                break;
            }
    }
    if ( obj->item_type != ITEM_WEAPON || dl_is_fist( obj ) )
        return;
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    for ( i = 0; i < n; i++ )
        if ( ids[i] > 0 )
            want |= dl_gem_flag( ids[i], GP_WEAPON );
    for ( i = 0; i < 31; i++ )
    {
        int bit = 1 << i;

        if ( ( want & bit ) && !( obj->value[4] & bit ) )
        {
            obj->value[4] |= bit;
            dl_affect_add( obj, dl_affect_new( gsn_socket, 200, APPLY_NONE, bit, 0 ) );
        }
    }
}

void dloot_socket_set( OBJ_DATA *obj, int index, int id )
{
    int ids[DLOOT_MAX_SOCKETS + 4], n, old, place, i, nb;
    sh_int apply[4];
    int amount[4];

    if ( obj == NULL || gsn_socket <= 0 )
        return;
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    if ( index < 0 || index >= n )
        return;
    old = ids[index];
    place = dl_gem_place( dl_piece_slot( obj ), dl_is_fist( obj ) );
    /* The old stone out: its socket and its further bonuses. */
    dl_take_affect( obj, old );
    if ( old > 0 )
    {
        nb = dl_gem_bonus( old, place, apply, amount, 4 );
        for ( i = 1; i < nb; i++ )
            dl_take_affect( obj, 100 + old );
    }
    /* The new one in. */
    nb = id > 0 ? dl_gem_bonus( id, place, apply, amount, 4 ) : 0;
    dl_affect_add( obj, dl_affect_new( gsn_socket, (sh_int) id,
                                       nb > 0 ? apply[0] : (sh_int) APPLY_NONE,
                                       nb > 0 ? amount[0] : 0, 0 ) );
    for ( i = 1; i < nb; i++ )
        dl_affect_add( obj, dl_affect_new( gsn_socket, (sh_int) ( 100 + id ), apply[i],
                                           amount[i], 0 ) );
    dl_refresh_gem_flags( obj );
}

bool dloot_socket_fits( OBJ_DATA *obj, int index, int id, const CHAR_DATA *ch, double *pct )
{
    int ids[DLOOT_MAX_SOCKETS + 4], n, cls, quality;
    double ceiling, score;

    *pct = 0.0;
    n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
    if ( index < 0 || index >= n )
        return false;
    cls = dloot_aim_class( obj, ch );
    quality = UMAX( 0, dloot_quality( obj ) );
    ceiling = dloot_ceiling_for( obj, cls );
    {
        int old = ids[index];

        dloot_socket_set( obj, index, id );
        score = dloot_score( obj, cls );
        /* Back as it was: the stone goes in only if the jeweler says so. */
        n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
        for ( index = 0; index < n && ids[index] != id; index++ )
            ;
        dloot_socket_set( obj, index, old );
    }
    *pct = ceiling > 0.0 ? 100.0 * score / ceiling : 0.0;
    /* Item sets: a set piece's share for its set's bonuses counts too. */
    *pct += dungeon_set_reserve_pct( obj );
    return *pct <= dloot_top_share_for( obj, quality ) + 1e-6;
}

long dloot_unsocket_fee( const OBJ_DATA *obj )
{
    return (long) dl_field( "jeweler", "unsocket", 0, 5.0 ) * dloot_kill_value( obj->level );
}

long dloot_identify_fee( const OBJ_DATA *obj )
{
    int level = obj != NULL ? URANGE( 1, obj->level, DL_LEVELS ) : 1;

    return (long) DLOOT_IDENTIFY_FEE_KILLS * dloot_kill_value( level );
}

static bool dl_is_hidden( const AFFECT_DATA *paf )
{
    int loc;

    if ( paf == NULL || gsn_socket <= 0 || paf->type != gsn_socket )
        return false;
    loc = paf->level - DLOOT_HIDDEN_LEVEL_BASE;
    return paf->location == APPLY_NONE && loc > APPLY_NONE && loc <= APPLY_LCK
        && paf->modifier != 0;
}

bool dloot_has_hidden( const OBJ_DATA *obj )
{
    const AFFECT_DATA *paf;

    if ( obj == NULL )
        return false;
    for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( dl_is_hidden( paf ) )
            return true;
    return false;
}

bool dloot_reveal_hidden( CHAR_DATA *ch, OBJ_DATA *obj )
{
    AFFECT_DATA *paf;
    char buf[MAX_STRING_LENGTH];

    if ( obj == NULL )
        return false;
    for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( dl_is_hidden( paf ) )
        {
            sh_int loc = (sh_int) ( paf->level - DLOOT_HIDDEN_LEVEL_BASE );

            paf->type = -1;
            paf->level = obj->level;
            paf->location = loc;
            if ( obj->wear_loc != WEAR_NONE && obj->carried_by != NULL )
                affect_modify( obj->carried_by, paf, true );
            if ( ch != NULL )
            {
                snprintf( buf, sizeof(buf),
                          "Identifying it awakens a hidden power: %+d %s.\n\r",
                          paf->modifier, affect_loc_name( paf->location ) );
                send_to_char( buf, ch );
            }
            return true;
        }
    return false;
}

/* ----------------------------------------------------------- the rolls */

static double dl_uniform( double lo, double hi )
{
    if ( hi <= lo )
        return lo;
    return lo + ( hi - lo ) * number_range( 0, 10000 ) / 10000.0;
}

/* One of n weights, or -1 when they are all nothing. */
static int dl_pick( const double *w, int n )
{
    double total = 0.0, r;
    int i;

    for ( i = 0; i < n; i++ )
        total += UMAX( 0.0, w[i] );
    if ( total <= 0.0 )
        return -1;
    r = dl_uniform( 0.0, total );
    for ( i = 0; i < n; i++ )
    {
        if ( w[i] <= 0.0 )
            continue;
        if ( r < w[i] )
            return i;
        r -= w[i];
    }
    for ( i = n - 1; i >= 0; i-- )
        if ( w[i] > 0.0 )
            return i;
    return -1;
}

static const char *dl_any( const DL_WORDS_LIST *list )
{
    return list->n > 0 ? list->w[number_range( 0, list->n - 1 )] : "";
}

/* A lucky receiver's find, a tier finer: LUCK_QUALITY_STEP in a hundred a
   point of luck above neutral (luck.c), and told. Nobody else's draws a
   number, so the dice run as they did for everyone else. */
static bool dl_lucky_tier( CHAR_DATA *receiver )
{
    int bonus = luck_bonus( receiver );

    if ( bonus <= 0 || number_percent() > LUCK_QUALITY_STEP * bonus )
        return false;
    luck_tell( receiver, "what you turn up is finer than it might have been." );
    return true;
}

/* Hard and Nightmare loot (owner, Dec 11, 2026: "when you get into hard
   and nightmare dungeons the gear scales more and is far more likely to
   drop"): tuning's loot.hard row, read only in a Hard run or a Nightmare
   tier. -1 outside one, else the tier (0 for Hard). */
static int dl_sim_tier = -2;   /* DUNGEON LOOT ODDS: the mode it rolls as */

static int dl_hard_tier( void )
{
    int tier;

    if ( dl_sim_tier != -2 )
        return dl_sim_tier;
    if ( dl_ctx_run <= 0 )
        return -1;
    tier = dungeon_run_tier( dl_ctx_run );
    if ( tier > 0 )
        return tier;
    return dungeon_run_hard( dl_ctx_run ) ? 0 : -1;
}

/* loot.hard's field plus `tier_<field>` a Nightmare tier, or `none`
   outside Hard. */
static double dl_hard_value( const char *field, double def, double tier_def, double none )
{
    char tier_field[32];
    int tier = dl_hard_tier();

    if ( tier < 0 )
        return none;
    snprintf( tier_field, sizeof(tier_field), "tier_%s", field );
    return dl_field( "loot.hard", field, 0, def )
         + tier * dl_field( "loot.hard", tier_field, 0, tier_def );
}

/* An ordinary creature's chance of gear: x1.8 in Hard, +0.15 a tier. */
static double dl_hard_drop( void )
{
    return UMAX( 1.0, dl_hard_value( "drop", 1.8, 0.15, 1.0 ) );
}

/* How far up its quality's band a piece's power starts: Hard's pieces
   roll in the top 60% (0.4), a tier 5% higher, never past 0.9. */
static double dl_hard_top( void )
{
    return URANGE( 0.0, dl_hard_value( "top", 0.4, 0.05, 0.0 ), 0.9 );
}

/* The chance, in a hundred, of a second piece from a guardian, vault or
   boss: 30 in Hard, 7 more a tier. */
static int dl_hard_extra( void )
{
    return URANGE( 0, (int) dl_hard_value( "extra", 30.0, 7.0, 0.0 ), 100 );
}

/* Extra share of the world-gear ceiling in Nightmare tiers (+1.5% a tier,
   capped at +15%): Normal and Hard stay at 0. */
static double dl_hard_ceil( void )
{
    return dl_nightmare_ceil_bonus( dl_hard_tier() );
}

/* A quality for a source: tuning's loot.trash and tier.* rows. */
static int dl_roll_quality( int source )
{
    const char *key = source == DLOOT_BOSS ? "tier.boss" : source == DLOOT_TRASH ? "loot.trash"
                    : "tier.mini";
    double w[6];
    int q;

    for ( q = 0; q < 6; q++ )
        w[q] = dl_field( key, dl_quality_name[q], 0, q == 0 ? 1.0 : 0.0 );
    /* Phase 2a: a Hard run's boss rolls its own epic and legendary rates
       (tier.boss hard_epic, hard_legendary; dungeon.c). */
    if ( source == DLOOT_BOSS && dungeon_run_hard( dl_ctx_run ) )
    {
        w[DQUALITY_EPIC] = dl_field( key, "hard_epic", 0, w[DQUALITY_EPIC] );
        w[DQUALITY_LEGENDARY] = dl_field( key, "hard_legendary", 0, w[DQUALITY_LEGENDARY] );
    }
    /* Everything else in Hard or a Nightmare: loot.hard's rare, epic and
       legendary multiply those weights (a boss has its own rows above). */
    else if ( dl_hard_tier() >= 0 )
    {
        w[DQUALITY_RARE] *= dl_field( "loot.hard", "rare", 0, 2.0 );
        w[DQUALITY_EPIC] *= dl_field( "loot.hard", "epic", 0, 3.0 );
        w[DQUALITY_LEGENDARY] *= dl_field( "loot.hard", "legendary", 0, 3.0 );
    }
    dungeon_tier_quality( dl_ctx_run, w );  /* nightmare tiers: rare/epic/legendary odds, capped */
    return UMAX( 0, dl_pick( w, 6 ) );
}

/* The class a piece is made for: the receiver's, or for a tradeable tier
   one time in ten (aim.offclass) one of the other five. */
static int dl_roll_aim( int cls, int quality )
{
    double off = dl_field( "aim.offclass", dl_quality_name[quality], 0,
                           quality >= DQUALITY_EPIC ? 0.0 : 10.0 );

    if ( quality >= DQUALITY_EPIC || off <= 0.0 || number_range( 1, 10000 ) > (int) ( off * 100 ) )
        return cls;
    {
        int other = number_range( 0, MAX_CLASS - 2 );

        return other >= cls ? other + 1 : other;
    }
}

/* A slot for a class: weapons half as often for the casters, shields half
   as often for a thief; a monk's weapon roll becomes fist wraps or arms. */
static int dl_roll_slot( int cls, bool *fist )
{
    double w[DS_N];
    int s;
    char key[32];

    *fist = false;
    snprintf( key, sizeof(key), "aim.base.%s", dl_class_name[cls] );
    for ( s = 0; s < DS_N; s++ )
        w[s] = 1.0;
    w[DS_WEAPON] = dl_field( key, "weapon", 0, 1.0 );
    w[DS_SHIELD] = dl_field( key, "shield", 0, 1.0 );
    if ( cls == CLASS_MONK )
        w[DS_WEAPON] = 1.0;
    s = dl_pick( w, DS_N );
    if ( s < 0 )
        s = DS_BODY;
    if ( cls == CLASS_MONK && s == DS_WEAPON )
    {
        double hands = dl_field( key, "hands", 0, 60.0 ), arms = dl_field( key, "arms", 0, 40.0 );

        if ( dl_uniform( 0.0, hands + arms ) < hands )
        {
            *fist = true;
            return DS_HANDS;
        }
        return DS_ARMS;
    }
    return s;
}

static int dl_roll_base( int cls )
{
    double w[DL_NBASES];
    char key[32];
    int b;

    snprintf( key, sizeof(key), "aim.base.%s", dl_class_name[cls] );
    for ( b = 0; b < DL_NBASES; b++ )
        w[b] = dl_field( key, dl_bases[b].name, 0, 0.0 );
    b = dl_pick( w, DL_NBASES );
    return b < 0 ? 0 : b;
}

/* One stat line of a piece while it is made. */
typedef struct dl_comp
{
    int    affix;
    sh_int apply;
    int    amount;          /* the modifier's size, its sign by the apply */
} DL_COMP;

static int dl_modifier( sh_int apply, int amount )
{
    return apply == APPLY_AC || apply == APPLY_SAVING_SPELL ? -amount : amount;
}

/* A component's standard amounts at levels 1 and 59, for the pairs. */
static void dl_standard( sh_int apply, int *lo, int *hi )
{
    switch ( apply )
    {
    case APPLY_HIT: case APPLY_MANA: *lo = 5; *hi = 60; break;
    case APPLY_AC:                   *lo = 2; *hi = 20; break;
    case APPLY_HITROLL: case APPLY_DAMROLL: case APPLY_SAVING_SPELL:
                                     *lo = 1; *hi = 6; break;
    default:                         *lo = 1; *hi = 3; break;
    }
}

static int dl_scaled( int lo, int hi, int level, double pct )
{
    double v = ( lo + ( hi - lo ) * ( level - 1 ) / (double) ( DL_LEVELS - 1 ) ) * pct;

    return UMAX( 1, (int) ( v + 0.5 ) );
}

/* Hidden affix tuning: scale factor by quality and per-class weighted
   applies (CLASS_ order: mage, cleric, thief, warrior, monk, necromancer). */
typedef struct dl_hidden_choice
{
    sh_int apply;
    int    weight;
} DL_HIDDEN_CHOICE;

static double dl_hidden_pct( int quality )
{
    switch ( quality )
    {
    case DQUALITY_RARE:      return DLOOT_HIDDEN_PCT_RARE;
    case DQUALITY_EPIC:      return DLOOT_HIDDEN_PCT_EPIC;
    case DQUALITY_LEGENDARY: return DLOOT_HIDDEN_PCT_LEGENDARY;
    default:                 return 0.0;
    }
}

static sh_int dl_hidden_pick_apply( int cls )
{
    static const DL_HIDDEN_CHOICE mage[] = {
        { APPLY_INT, 25 }, { APPLY_MANA, 25 }, { APPLY_SAVING_SPELL, 20 },
        { APPLY_WIS, 10 }, { APPLY_HIT, 10 }, { APPLY_AC, 10 },
        { APPLY_NONE, 0 }
    };
    static const DL_HIDDEN_CHOICE cleric[] = {
        { APPLY_WIS, 25 }, { APPLY_MANA, 20 }, { APPLY_SAVING_SPELL, 15 },
        { APPLY_HIT, 15 }, { APPLY_AC, 10 }, { APPLY_HITROLL, 8 },
        { APPLY_DAMROLL, 7 },
        { APPLY_NONE, 0 }
    };
    static const DL_HIDDEN_CHOICE thief[] = {
        { APPLY_HITROLL, 25 }, { APPLY_DEX, 25 }, { APPLY_DAMROLL, 20 },
        { APPLY_STR, 10 }, { APPLY_HIT, 10 }, { APPLY_AC, 5 },
        { APPLY_SAVING_SPELL, 5 },
        { APPLY_NONE, 0 }
    };
    static const DL_HIDDEN_CHOICE warrior[] = {
        { APPLY_DAMROLL, 25 }, { APPLY_HITROLL, 25 }, { APPLY_STR, 20 },
        { APPLY_CON, 10 }, { APPLY_HIT, 10 }, { APPLY_AC, 5 },
        { APPLY_SAVING_SPELL, 5 },
        { APPLY_NONE, 0 }
    };
    static const DL_HIDDEN_CHOICE monk[] = {
        { APPLY_HITROLL, 25 }, { APPLY_DAMROLL, 25 }, { APPLY_DEX, 15 },
        { APPLY_STR, 10 }, { APPLY_CON, 10 }, { APPLY_HIT, 5 },
        { APPLY_AC, 5 }, { APPLY_SAVING_SPELL, 5 },
        { APPLY_NONE, 0 }
    };
    static const DL_HIDDEN_CHOICE necro[] = {
        { APPLY_INT, 25 }, { APPLY_MANA, 25 }, { APPLY_SAVING_SPELL, 20 },
        { APPLY_HIT, 10 }, { APPLY_CON, 10 }, { APPLY_AC, 10 },
        { APPLY_NONE, 0 }
    };
    static const DL_HIDDEN_CHOICE *const by_class[MAX_CLASS] = {
        mage, cleric, thief, warrior, monk, necro
    };
    const DL_HIDDEN_CHOICE *pool = by_class[URANGE( 0, cls, MAX_CLASS - 1 )];
    int total = 0, roll, i;

    for ( i = 0; pool[i].apply != APPLY_NONE; i++ )
        total += pool[i].weight;
    if ( total <= 0 )
        return APPLY_HIT;
    roll = number_range( 1, total );
    for ( i = 0; pool[i].apply != APPLY_NONE; i++ )
    {
        roll -= pool[i].weight;
        if ( roll <= 0 )
            return pool[i].apply;
    }
    return pool[0].apply;
}

static void dl_add_hidden( OBJ_DATA *obj, int cls, int level, int quality )
{
    double pct = dl_hidden_pct( quality );
    sh_int apply;
    int lo, hi, amount, mod;

    if ( obj == NULL || gsn_socket <= 0 || pct <= 0.0 )
        return;
    apply = dl_hidden_pick_apply( cls );
    dl_standard( apply, &lo, &hi );
    amount = dl_scaled( lo, hi, level, pct );
    mod = dl_modifier( apply, amount );
    dl_affect_add( obj, dl_affect_new( gsn_socket,
                                       (sh_int) ( DLOOT_HIDDEN_LEVEL_BASE + apply ),
                                       APPLY_NONE, mod, 0 ) );
}

static bool dl_affix_fits( const DL_AFFIX *a, int slot, bool fist )
{
    bool weapon = slot == DS_WEAPON && !fist;
    bool jewel = slot == DS_FINGER || slot == DS_NECK || slot == DS_WRIST;

    switch ( a->slots )
    {
    case 1:  return !weapon;
    case 2:  return weapon;
    case 3:  return jewel;
    default: return true;
    }
}

static double dl_comp_score( const DL_COMP *c, int n, int cls )
{
    double s = 0.0;
    int i;

    for ( i = 0; i < n; i++ )
        s += dl_affect_score( cls, c[i].apply, dl_modifier( c[i].apply, c[i].amount ) );
    return s;
}

/* The per-point worth of a component, for the trim: the lowest first. */
static double dl_comp_worth( const DL_COMP *c, int cls )
{
    return dl_affect_score( cls, c->apply, dl_modifier( c->apply, 1 ) );
}

static const char *dl_noun_for( int slot, int base, bool fist, bool *plural )
{
    const char *noun;
    int n = 0;

    *plural = false;
    if ( fist )
    {
        *plural = true;
        return "fist wraps";
    }
    if ( slot == DS_WEAPON )
    {
        while ( n < 4 && dl_bases[base].nouns[n] != NULL )
            n++;
        return dl_bases[base].nouns[number_range( 0, n - 1 )];
    }
    while ( n < 4 && dl_nouns[slot][n] != NULL )
        n++;
    noun = dl_nouns[slot][number_range( 0, UMAX( 0, n - 1 ) )];
    if ( noun == NULL )
        return "piece";
    if ( noun[strlen( noun ) - 1] == '*' )
    {
        static char bare[32];

        toc_strlcpy( bare, noun, sizeof(bare) );
        bare[strlen( bare ) - 1] = '\0';
        *plural = true;
        return bare;
    }
    return noun;
}

static const char *dl_article( const char *word )
{
    return strchr( "aeiouAEIOU", word[0] ) != NULL ? "an" : "a";
}

/* Whether a space-separated list holds this word whole. */
static bool dl_has_word( const char *list, const char *word )
{
    size_t n = strlen( word );

    while ( *list != '\0' )
    {
        size_t len = strcspn( list, " " );

        if ( len == n && !strncmp( list, word, n ) )
            return true;
        list += len;
        while ( *list == ' ' )
            list++;
    }
    return false;
}

/* The keywords of a name: its words and the noun's lower-cased, without
   commas and apostrophes, small words or repeats, and the quality's. */
static void dl_keywords( char *out, size_t size, const char *name, const char *noun,
                         int quality )
{
    char buf[MAX_INPUT_LENGTH], word[MAX_INPUT_LENGTH];
    const char *p = buf;

    snprintf( buf, sizeof(buf), "%s %s %s", name, noun, dl_quality_name[quality] );
    out[0] = '\0';
    while ( *p != '\0' )
    {
        size_t n = 0;

        while ( *p == ' ' )
            p++;
        while ( *p != '\0' && *p != ' ' && n + 1 < sizeof(word) )
        {
            if ( *p != ',' && *p != '\'' )
                word[n++] = (char) tolower( (unsigned char) *p );
            p++;
        }
        word[n] = '\0';
        if ( n == 0 || !str_cmp( word, "a" ) || !str_cmp( word, "an" ) || !str_cmp( word, "of" )
        ||   !str_cmp( word, "the" ) || dl_has_word( out, word ) )
            continue;
        if ( out[0] != '\0' )
            toc_strlcat( out, " ", size );
        toc_strlcat( out, word, size );
    }
}

/* A name in WoW's style with ToC's words (section 4), at most 36. */
static void dl_name( char *out, size_t size, int quality, int slot, const char *noun,
                     bool plural, const char *prefix, const char *suffix, char *lore,
                     size_t lsize, int base )
{
    char rare[80], cand[256];
    int tries;

    lore[0] = '\0';
    for ( tries = 0; tries < 8; tries++ )
    {
        snprintf( rare, sizeof(rare), "%s%s", dl_any( &dl_rare_first ),
                  dl_any( &dl_rare_second[slot] ) );
        switch ( quality )
        {
        case DQUALITY_JUNK:
        case DQUALITY_COMMON:
        {
            const char *word = dl_any( quality == DQUALITY_JUNK ? &dl_junk : &dl_common );

            if ( plural )
                snprintf( cand, sizeof(cand), "%s %s", word, noun );
            else
                snprintf( cand, sizeof(cand), "%s %s %s", dl_article( word ), word, noun );
            break;
        }
        case DQUALITY_MAGIC:
        {
            char head[96];

            if ( prefix != NULL )
                snprintf( head, sizeof(head), "%s %s", prefix, noun );
            else
                toc_strlcpy( head, noun, sizeof(head) );
            if ( tries > 0 )
                suffix = NULL;      /* too long: the suffix goes first */
            if ( plural )
                snprintf( cand, sizeof(cand), "%s%s%s", head, suffix != NULL ? " " : "",
                          suffix != NULL ? suffix : "" );
            else
                snprintf( cand, sizeof(cand), "%s %s%s%s", dl_article( head ), head,
                          suffix != NULL ? " " : "", suffix != NULL ? suffix : "" );
            break;
        }
        case DQUALITY_RARE:
            if ( plural || tries > 2 )
                snprintf( cand, sizeof(cand), "%s %s", rare, noun );
            else
                snprintf( cand, sizeof(cand), "%s, %s %s", rare, dl_article( noun ), noun );
            break;
        case DQUALITY_EPIC:
            snprintf( cand, sizeof(cand), "%s of %s", rare, dl_any( &dl_epic_place ) );
            break;
        default:
        {
            int pick[DL_LEGENDS], n = 0, i;

            for ( i = 0; i < dl_nlegend; i++ )
            {
                if ( dl_legend[i].slot != slot )
                    continue;
                /* A weapon's lore names no other weapon than its own. */
                if ( slot == DS_WEAPON )
                {
                    int b;
                    bool other = false;

                    for ( b = 0; b < DL_NBASES; b++ )
                        if ( b != base && strstr( dl_legend[i].lore, dl_bases[b].name ) != NULL )
                            other = true;
                    if ( other )
                        continue;
                }
                pick[n++] = i;
            }
            if ( n > 0 && tries < 4 )
            {
                i = pick[number_range( 0, n - 1 )];
                toc_strlcpy( cand, dl_legend[i].name, sizeof(cand) );
                toc_strlcpy( lore, dl_legend[i].lore, lsize );
            }
            else
                snprintf( cand, sizeof(cand), "%s of %s", rare, dl_any( &dl_epic_place ) );
            break;
        }
        }
        if ( strlen( cand ) <= DL_NAME_MAX )
        {
            toc_strlcpy( out, cand, size );
            return;
        }
    }
    toc_strlcpy( out, noun, size );
}

/* The legendary powers by class (aim.power): two each, even odds. */
static int dl_roll_power( int cls )
{
    const DTUNE_ROW *r = dl_row( "aim.power" );
    const char *pick = NULL;
    int i;

    if ( r != NULL )
        for ( i = 0; i + 2 < r->ntok; i++ )
            if ( !str_cmp( r->tok[i], dl_class_name[cls] ) )
            {
                pick = r->tok[i + 1 + number_range( 0, 1 )];
                break;
            }
    if ( pick == NULL )
        pick = "infravision";
    if ( !str_cmp( pick, "fly" ) )           return AFF_FLYING;
    if ( !str_cmp( pick, "detect_hidden" ) ) return AFF_DETECT_HIDDEN;
    if ( !str_cmp( pick, "detect_invis" ) )  return AFF_DETECT_INVIS;
    return AFF_INFRARED;
}

/* What a piece is, for the self-check and the log. */
typedef struct dl_made
{
    int    cls, level, quality, slot, sockets;
    bool   fist;
    double ceiling, reserve, base_top;
} DL_MADE;

/* The history, keyed "<keywords> provenance". Its "Made for a <class>."
   line becomes "Quality: <q>; made for a <class>." when dl_make sets the
   quality through dungeon_item_set_quality (dungeon_compare.c), which
   alone knows how a quality is kept. */
static void dl_history_write( OBJ_DATA *obj, const char *finder, int cls,
                              const char *lore, const char *keywords )
{
    EXTRA_DESCR_DATA *ed;
    char text[MAX_STRING_LENGTH], when[32], line[MAX_STRING_LENGTH];
    struct tm *tm = localtime( &current_time );

    if ( tm == NULL || strftime( when, sizeof(when), "%Y-%m-%d", tm ) == 0 )
        toc_strlcpy( when, "an unknown day", sizeof(when) );
    snprintf( text, sizeof(text), "%s, item level %d.\n\r", obj->short_descr, obj->level );
    if ( lore != NULL && lore[0] != '\0' )
    {
        snprintf( line, sizeof(line), "  \"%s.\"\n\r", lore );
        toc_strlcat( text, line, sizeof(text) );
    }
    snprintf( line, sizeof(line), "Made for %s %s.\n\r",
              dl_article( dl_class_name[cls] ), dl_class_name[cls] );
    toc_strlcat( text, line, sizeof(text) );
    /* A serial: the time in thousandths, never repeated (a thousand a
       second before it runs ahead of the clock). */
    {
        long long serial = (long long) current_time * 1000;

        if ( serial <= dl_serial_n )
            serial = dl_serial_n + 1;
        dl_serial_n = serial;
    }
    if ( dl_ctx_run > 0 && finder != NULL )
    {
        int ntier = dl_hard_tier();

        if ( ntier > 0 )
            snprintf( line, sizeof(line), "Found by %s on floor %d of %s (Nightmare %d, run %d), %s; "
                      "serial %lld.\n\r", finder, dl_ctx_floor,
                      dl_ctx_where[0] != '\0' ? dl_ctx_where : "a dungeon", ntier, dl_ctx_run, when,
                      dl_serial_n );
        else
            snprintf( line, sizeof(line), "Found by %s on floor %d of %s (run %d), %s; "
                      "serial %lld.\n\r", finder, dl_ctx_floor,
                      dl_ctx_where[0] != '\0' ? dl_ctx_where : "a dungeon", dl_ctx_run, when,
                      dl_serial_n );
    }
    else
        snprintf( line, sizeof(line), "Made in the warden's hall, %s; serial %lld.\n\r", when,
                  dl_serial_n );
    toc_strlcat( text, line, sizeof(text) );
    ed = extra_descr_new();
    snprintf( line, sizeof(line), "%s provenance", keywords );
    ed->keyword = str_dup( line );
    ed->description = str_dup( text );
    ed->next = obj->extra_descr;
    obj->extra_descr = ed;
}

/* One piece: class cls, level, quality; slot -1 to roll one. NULL when the
   templates are missing. */
static OBJ_DATA *dl_make( int cls, int level, int quality, int slot, bool fist,
                          const char *finder, DL_MADE *made )
{
    OBJ_INDEX_DATA *p;
    OBJ_DATA *obj;
    DL_COMP comp[DL_COMPONENTS];
    int ncomp = 0, chosen[6], nchosen = 0, want = 0, base = 0, sockets, smin, smax;
    int dice_n = 0, dice_s = 0, flags = 0, i, place;
    bool two = false, plural, top_roll = false;
    double c, r, lo, hi, base_lo, base_hi, gap, shift, t, target, score;
    const char *prefix = NULL, *suffix = NULL, *noun;
    char name[64], keys[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], lore[96];
    static const double allowance[6] = { 0, 2, 4, 4, 5, 6 };

    dl_load();
    cls = URANGE( 0, cls, MAX_CLASS - 1 );
    quality = URANGE( 0, quality, 5 );
    level = URANGE( 1, level, DL_LEVELS );
    if ( slot < 0 )
        slot = dl_roll_slot( cls, &fist );
    if ( slot == DS_WEAPON )
    {
        base = dl_roll_base( cls );
        two = dl_bases[base].wclass == WEAPON_POLEARM;
    }
    p = get_obj_index( fist ? DL_VNUM_FIST : two ? DL_VNUM_GREAT : dl_slot[slot].vnum );
    if ( p == NULL )
        return NULL;
    place = dl_gem_place( slot, fist );

    /* The ceiling, what a socket reserves, and how many. */
    c = dl_ceiling( cls, slot, level );
    r = dl_reserve( cls, place, level );
    dl_share( quality, &lo, &hi );
    {
        double cbonus = dl_hard_ceil();

        lo += cbonus;
        hi += cbonus;
    }
    {
        static const char *const kinds[4] = { "weapon", "body", "other", "jewel" };
        int kind = fist ? SK_WEAPON : dl_slot[slot].sockets;

        smax = (int) dl_field( "sockets", kinds[kind], quality, 0.0 );
        smax = URANGE( 0, smax, DLOOT_MAX_SOCKETS - 1 );
        if ( two && quality == DQUALITY_EPIC )
            smax++;
        smin = quality >= DQUALITY_EPIC ? UMIN( 1, smax ) : 0;
        sockets = number_range( smin, UMAX( smin, smax ) );
    }
    /* A full set must still leave the base a real share (30%). A set
       piece keeps back its set's share as well (dl_set_pct, item sets). */
    while ( sockets > 0 && c > 0.0 && hi - sockets * 100.0 * r / c - dl_set_pct < 30.0 )
        sockets--;
    base_hi = hi - allowance[quality];
    base_lo = UMAX( 0.0, lo - allowance[quality] );
    gap = hi - base_hi;
    shift = c > 0.0 ? UMAX( 0.0, sockets * 100.0 * r / c + dl_set_pct - gap ) : 0.0;
    base_hi -= shift;
    base_lo = UMIN( UMAX( 25.0, base_lo - shift ), base_hi );
    /* Hard and Nightmare pieces roll in the top of their band. */
    base_lo += ( base_hi - base_lo ) * dl_hard_top();

    /* The affixes, by the class's column. */
    switch ( quality )
    {
    case DQUALITY_MAGIC: want = number_range( 1, 2 ); break;
    case DQUALITY_RARE:  want = number_range( 3, 4 ); break;
    case DQUALITY_EPIC:
    case DQUALITY_LEGENDARY: want = 4; break;
    default: want = 0; break;
    }
    /* Hard and Nightmare: the top of the range, and an epic or legendary
       may carry a fifth (loot.hard top is its chance). Normal draws no
       number here, so its dice run as before. */
    if ( dl_hard_tier() >= 0 )
    {
        if ( quality == DQUALITY_MAGIC )
            want = 2;
        else if ( quality == DQUALITY_RARE )
            want = 4;
        else if ( quality >= DQUALITY_EPIC && dl_uniform( 0.0, 1.0 ) < dl_hard_top() )
            want = 5;
    }
    while ( nchosen < want )
    {
        double w[DL_AFFIXES];
        int a;

        for ( a = 0; a < dl_naffix; a++ )
        {
            bool taken = false;

            for ( i = 0; i < nchosen; i++ )
                if ( chosen[i] == a )
                    taken = true;
            w[a] = taken || !dl_affix_fits( &dl_affix[a], slot, fist ) ? 0.0 : dl_affix[a].w[cls];
            /* A magic piece is named by one prefix and one suffix. */
            if ( quality == DQUALITY_MAGIC
            &&   ( ( dl_affix[a].prefix && prefix != NULL ) || ( !dl_affix[a].prefix && suffix != NULL ) ) )
                w[a] = 0.0;
        }
        if ( ( a = dl_pick( w, dl_naffix ) ) < 0 )
            break;
        chosen[nchosen++] = a;
        if ( dl_affix[a].prefix && prefix == NULL )
            prefix = dl_affix[a].word;
        else if ( !dl_affix[a].prefix && suffix == NULL )
            suffix = dl_affix[a].word;
    }
    {
        double amount_pct = quality == DQUALITY_MAGIC ? 0.60 : quality == DQUALITY_RARE ? 0.80
                          : quality == DQUALITY_EPIC ? 0.90 : dl_uniform( 0.95, 1.0 );

        /* Hard and Nightmare: the affixes come up toward their best by the
           same share the band's floor does (loot.hard top), so the higher
           target above is reached, not trimmed back to Normal's. */
        amount_pct = UMIN( 1.0, amount_pct + ( 1.0 - amount_pct ) * dl_hard_top() );

        for ( i = 0; i < nchosen; i++ )
        {
            const DL_AFFIX *a = &dl_affix[chosen[i]];
            int j;

            if ( a->kind == 1 )
                top_roll = true;
            else if ( a->kind == 2 )
                flags |= a->flag;
            else
                for ( j = 0; j < a->napply && ncomp < DL_COMPONENTS; j++ )
                {
                    int alo = a->min, ahi = a->max;
                    double pair = 1.0;

                    if ( a->napply > 1 )
                    {
                        dl_standard( a->apply[j], &alo, &ahi );
                        pair = 0.75;
                    }
                    comp[ncomp].affix = chosen[i];
                    comp[ncomp].apply = a->apply[j];
                    comp[ncomp].amount = dl_scaled( alo, ahi, level, amount_pct * pair );
                    ncomp++;
                }
        }
    }

    /* The base roll's share, and what it is of the ceiling. */
    t = top_roll ? base_hi : dl_uniform( base_lo, base_hi );
    target = t * c / 100.0;

    /* A weapon's dice: its share of the world's best at the level; a
       thief's dagger in the top third, the stab being the dice. */
    if ( slot == DS_WEAPON && !fist )
    {
        double avg = dl_world_base( DS_WEAPON, level ) * t / 100.0;

        if ( cls == CLASS_THIEF && dl_bases[base].wclass == WEAPON_DAGGER )
            avg = dl_world_base( DS_WEAPON, level )
                * dl_uniform( base_hi - ( base_hi - base_lo ) / 3.0, base_hi ) / 100.0;
        dice_n = URANGE( 1, 1 + level / 12, 6 );
        dice_s = UMAX( 2, (int) ( 2.0 * avg / dice_n - 1.0 ) );
    }

    /* The trim: what the class weighs least goes first, a point at a time
       (a thief's damroll before the dice); then the dice. */
    for ( ;; )
    {
        int worst = -1;
        double worth = 0.0;

        score = dl_comp_score( comp, ncomp, cls )
              + ( dice_n > 0 ? dl_dice_score( dice_n, dice_s, cls ) : 0.0 );
        if ( score <= target + 1e-9 )
            break;
        for ( i = 0; i < ncomp; i++ )
        {
            double w = dl_comp_worth( &comp[i], cls );

            if ( comp[i].amount > 0 && w > 0.0 && ( worst < 0 || w < worth ) )
            {
                worst = i;
                worth = w;
            }
        }
        if ( worst >= 0 )
            comp[worst].amount--;
        else if ( dice_s > 2 )
            dice_s--;
        else if ( dice_n > 1 )
            dice_n--;
        else
            break;
    }
    /* Components the trim emptied go, and with a magic piece's last
       prefix or suffix stat its word. */
    for ( i = 0; i < ncomp; )
        if ( comp[i].amount <= 0 )
        {
            comp[i] = comp[--ncomp];
        }
        else
            i++;
    if ( quality == DQUALITY_MAGIC )
    {
        bool has_prefix = false, has_suffix = false;

        for ( i = 0; i < nchosen; i++ )
        {
            const DL_AFFIX *a = &dl_affix[chosen[i]];
            bool kept = a->kind != 0;
            int j;

            for ( j = 0; j < ncomp; j++ )
                if ( comp[j].affix == chosen[i] )
                    kept = true;
            if ( kept && a->prefix ) has_prefix = true;
            if ( kept && !a->prefix ) has_suffix = true;
        }
        if ( !has_prefix ) prefix = NULL;
        if ( !has_suffix ) suffix = NULL;
    }

    /* Make it. */
    obj = create_object( p, -level );
    obj->level = (sh_int) level;
    noun = dl_noun_for( slot, base, fist, &plural );
    if ( slot == DS_WEAPON && !fist )
    {
        obj->value[0] = dl_bases[base].wclass;
        obj->value[1] = dice_n;
        obj->value[2] = dice_s;
        obj->value[3] = dl_bases[base].attack;
        obj->value[4] = ( two ? WEAPON_TWO_HANDS : 0 ) | flags;
    }
    for ( i = 0; i < ncomp; i++ )
        dl_affect_add( obj, dl_affect_new( -1, (sh_int) level, comp[i].apply,
                                           dl_modifier( comp[i].apply, comp[i].amount ), 0 ) );
    if ( quality == DQUALITY_LEGENDARY && level >= 20 )
        dl_affect_add( obj, dl_affect_new( -1, (sh_int) level, APPLY_NONE, 0,
                                           dl_roll_power( cls ) ) );
    /* Armour fills what is left with its own armour, no more than the
       world's best piece there has. */
    if ( obj->item_type == ITEM_ARMOR )
    {
        double left = target - dloot_score( obj, cls );
        int ac = (int) floor( left / dl_slot[slot].ac_times );

        ac = URANGE( 0, ac, (int) floor( dl_world_base( slot, level ) ) );
        for ( i = 0; i < 4; i++ )
            obj->value[i] = ac;
    }
    for ( i = 0; i < sockets && gsn_socket > 0; i++ )
        dl_affect_add( obj, dl_affect_new( gsn_socket, 0, APPLY_NONE, 0, 0 ) );
    if ( quality >= DQUALITY_RARE )
        dl_add_hidden( obj, cls, level, quality );
    if ( quality >= DQUALITY_MAGIC )
        SET_BIT( obj->extra_flags, ITEM_MAGIC );

    dl_name( name, sizeof(name), quality, slot, noun, plural, prefix, suffix, lore,
             sizeof(lore), base );
    dl_keywords( keys, sizeof(keys), name, noun, quality );
    obj->name = str_dup( keys );
    obj->short_descr = str_dup( name );
    snprintf( buf, sizeof(buf), "%s %s here.", name, plural ? "lie" : "lies" );
    buf[0] = UPPER( buf[0] );
    obj->description = str_dup( buf );
    obj->cost = (long) URANGE( 0, dl_field( "cost.kills", dl_quality_name[quality], 0, 1.0 ), 100 )
              * dloot_kill_value( level );
    dl_history_write( obj, finder, cls, lore, keys );
    dungeon_item_set_quality( obj, quality );

    if ( made != NULL )
    {
        made->cls = cls;
        made->level = level;
        made->quality = quality;
        made->slot = slot;
        made->fist = fist;
        made->sockets = sockets;
        made->ceiling = c;
        made->reserve = r;
        made->base_top = base_hi;
    }
    return obj;
}

/* The level a piece of this quality rolls at for a member of `level`:
   loot.level_offset lowers junk to rare, never epics or legendaries. */
static int dl_roll_level( int level, int quality )
{
    int offset = 0;

    if ( quality <= DQUALITY_RARE )
        offset = (int) dl_field( "loot.level_offset", dl_quality_name[quality], 0, 0.0 );
    offset = URANGE( 0, offset, 10 );
    return URANGE( 1, level - offset, DL_LEVELS );
}

/* The run's "loot" row (dungeonlog.c's dungeon_log_item_with): what the
   detail log keeps of every piece, with the roll's own fields. */
static void dl_log_loot( OBJ_DATA *obj, CHAR_DATA *receiver, int source, const DL_MADE *m )
{
    char fields[384];
    double score;

    if ( dl_ctx_run <= 0 || obj == NULL || m == NULL )
        return;
    score = dloot_score( obj, m->cls );
    snprintf( fields, sizeof(fields), "aim=%s offclass=%d slot=%s sockets=%d aim_score=%.1f "
              "ceiling=%.1f ratio=%.3f", dl_class_name[m->cls],
              receiver != NULL && m->cls != dl_class_of( receiver ),
              m->fist ? "fist" : dl_slot[m->slot].name, m->sockets, score, m->ceiling,
              m->ceiling > 0.0 ? score / m->ceiling : 0.0 );
    dungeon_log_item_with( dl_ctx_run, "loot", receiver, obj, source, fields );
}

OBJ_DATA *dungeon_roll_loot( CHAR_DATA *receiver, int level, int source, int quality )
{
    OBJ_DATA *obj;
    DL_MADE made;
    int cls = dl_class_of( receiver ), aim, set, slot = -1;
    const char *set_slot = NULL;

    dl_load();
    if ( quality < 0 )
    {
        /* Theme mastery: more finds in a theme the receiver has mastered. */
        /* And luck (luck.c): a lucky receiver's chance, a little more. */
        if ( source == DLOOT_TRASH
        &&   !luck_chance_roll( receiver,
                                (int) ( 100 * dl_field( "loot.trash", "chance", 0, 13.0 )
                                        * dl_hard_drop()
                                        * dungeon_mastery_loot_factor( receiver, dl_ctx_run ) ),
                                10000, NULL ) )
            return NULL;
        quality = dl_roll_quality( source );
        /* Luck, now and then, a tier finer -- never into legendary. */
        if ( quality < DQUALITY_EPIC && dl_lucky_tier( receiver ) )
            quality++;
        /* No legendary below level 10 (the tier tables' note). */
        if ( quality == DQUALITY_LEGENDARY && level < 10 )
            quality = DQUALITY_EPIC;
    }
    quality = URANGE( 0, quality, 5 );
    aim = dl_roll_aim( cls, quality );
    /* Item sets (dungeon_sets.c): an epic or legendary from a run may be a
       piece of a set of its theme for the finder's class, for a slot the
       set has, keeping back the set's share of its ceiling. */
    if ( ( set = dungeon_set_roll( receiver, aim, quality, dl_ctx_run, &set_slot,
                                   &dl_set_pct ) ) > 0
    &&   ( slot = dl_slot_named( set_slot ) ) < 0 )
        set = 0;
    if ( set <= 0 )
        dl_set_pct = 0.0;
    obj = dl_make( aim, dl_roll_level( level, quality ), quality, slot, false,
                   receiver != NULL ? receiver->name : NULL, &made );
    dl_set_pct = 0.0;
    if ( obj == NULL )
        return NULL;
    if ( set > 0 )
        dungeon_set_mark( obj, set, dl_ctx_run, receiver, source );
    /* Personal: a guardian's, a vault's or a boss's, and every bound tier. */
    if ( receiver != NULL && !IS_NPC(receiver)
    &&   ( source != DLOOT_TRASH || quality >= DQUALITY_EPIC ) )
        obj->owner = str_dup( receiver->name );
    dl_log_loot( obj, receiver, source, &made );
    return obj;
}

/* A gem's grade for a level: at most two below the highest the level
   allows, never exalted or Devotan, weighted toward the lowest. */
static int dl_roll_grade( int level )
{
    static const int band_lo[5] = { 0, 1, 2, 3, 4 };
    static const int band_hi[5] = { 1, 3, 5, 6, 7 };
    int b = level < 18 ? 0 : level < 30 ? 1 : level < 42 ? 2 : level < 54 ? 3 : 4;
    double w[DGEM_GRADES];
    int g;

    for ( g = 0; g < DGEM_GRADES; g++ )
        w[g] = g >= band_lo[b] && g <= band_hi[b] ? (double) ( band_hi[b] - g + 1 ) : 0.0;
    g = dl_pick( w, DGEM_GRADES );
    return g < 0 ? 0 : g;
}

static int dl_gem_type_named( const char *name )
{
    int t;

    for ( t = 1; t <= dl_ntypes; t++ )
        if ( !str_cmp( name, dl_gem[t].name ) )
            return t;
    return 0;
}

/* A gem's type for a class: class_pct (aim.gem's class share, or for a
   bound piece's salvage bound_salvage_class) from its table, the rest any
   type evenly; the boss's always the class's own (boss part). */
static int dl_roll_gem_type( int cls, bool boss, double class_pct, bool *aimed )
{
    char key[40];
    const DTUNE_ROW *r;
    double w[DGEM_TYPES + 1];
    int t, i;

    snprintf( key, sizeof(key), "aim.gem.%s", dl_class_name[cls] );
    r = dl_row( key );
    for ( t = 0; t <= DGEM_TYPES; t++ )
        w[t] = 0.0;
    *aimed = true;
    if ( r != NULL && boss )
    {
        for ( i = 0; i < r->ntok && strcmp( r->tok[i], "boss" ); i++ )
            ;
        for ( i++; i < r->ntok; i++ )
        {
            int type = dl_gem_type_named( r->tok[i] );

            if ( type == 0 )
                continue;
            w[type] = i + 1 < r->ntok && isdigit( (unsigned char) r->tok[i + 1][0] )
                    ? atof( r->tok[i + 1] ) : 100.0;
        }
        if ( ( t = dl_pick( w, DGEM_TYPES + 1 ) ) > 0 )
            return t;
    }
    if ( !boss && number_range( 1, 100 ) > (int) class_pct )
    {
        *aimed = false;
        return number_range( 1, UMAX( 1, dl_ntypes ) );
    }
    if ( r != NULL )
        for ( i = 0; i + 1 < r->ntok && strcmp( r->tok[i], "boss" ); i += 2 )
        {
            int type = dl_gem_type_named( r->tok[i] );

            if ( type > 0 )
                w[type] = atof( r->tok[i + 1] );
        }
    t = dl_pick( w, DGEM_TYPES + 1 );
    return t > 0 ? t : number_range( 1, UMAX( 1, dl_ntypes ) );
}

OBJ_DATA *dungeon_roll_gem( CHAR_DATA *receiver, int level, int source )
{
    const char *key = source == DLOOT_BOSS ? "tier.boss" : source == DLOOT_VAULT ? "tier.vault"
                    : source == DLOOT_MINI ? "tier.mini" : "loot.trash.extra";
    double chance = dl_field( key, "gem", 0, source == DLOOT_BOSS ? 100.0 : 0.0 );
    int cls = dl_class_of( receiver ), type;
    bool aimed;
    OBJ_DATA *gem;

    dl_load();
    if ( !luck_chance_roll( receiver, (int) ( chance * 100 ), 10000, NULL ) )
        return NULL;
    type = dl_roll_gem_type( cls, source == DLOOT_BOSS, dl_field( "aim.gem", "class", 0, 70.0 ),
                             &aimed );
    if ( ( gem = dgem_create( DGEM_ID( type, dl_roll_grade( level ) ) ) ) == NULL )
        return NULL;
    if ( receiver != NULL && !IS_NPC(receiver) && source != DLOOT_TRASH )
        gem->owner = str_dup( receiver->name );
    if ( dl_ctx_run > 0 )
    {
        char fields[128];

        snprintf( fields, sizeof(fields), "grade=%d gem=%s aimed=%d",
                  DGEM_GRADE( dgem_id( gem ) ), dl_gem[type].name, aimed ? 1 : 0 );
        dungeon_log_item_with( dl_ctx_run, "gem", receiver, gem, source, fields );
    }
    return gem;
}

/* An ordinary enemy's consumable: a healing draught by level, a draught
   of second wind, or a scroll of plain sight. */
static OBJ_DATA *dl_roll_consumable( int level )
{
    OBJ_INDEX_DATA *p;
    OBJ_DATA *obj;
    const char *spell, *name, *keys;
    int sn, kind = 0, roll = number_range( 1, 100 );
    bool scroll = false;

    if ( number_range( 1, 1000 ) > (int) ( 10 * dl_field( "loot.trash.extra", "consumable", 0, 10.0 ) ) )
        return NULL;
    /* Healing and mana draughts most of the time, as Diablo drops its
       potions (owner, Dec 6, 2026); plain sight & second wind trimmed to
       4% each (Dec 15, 2026) to cut inventory clutter. */
    if ( roll <= 4 )
    {
        spell = "identify";
        name = "a scroll of plain sight";
        keys = "scroll plain sight";
        scroll = true;
    }
    else if ( roll <= 8 )
    {
        spell = "refresh";
        name = "a draught of second wind";
        keys = "draught potion second wind";
    }
    else if ( roll <= 58 )
    {
        spell = level < 15 ? "cure light" : level < 30 ? "cure serious"
              : level < 45 ? "cure critical" : "heal";
        name = level < 15 ? "a pale healing draught" : level < 30 ? "a healing draught"
             : level < 45 ? "a strong healing draught" : "a draught of deep healing";
        keys = "draught potion healing";
        kind = DRAUGHT_HEAL;
    }
    else
    {
        spell = "restore mana";
        name = level < 15 ? "a pale mana draught" : level < 30 ? "a mana draught"
             : level < 45 ? "a strong mana draught" : "a draught of deep mana";
        keys = "draught potion mana";
        kind = DRAUGHT_MANA;
    }
    if ( ( sn = skill_lookup( spell ) ) <= 0
    ||   ( p = get_obj_index( scroll ? OBJ_VNUM_DUNGEON_SCROLL : OBJ_VNUM_DUNGEON_POTION ) ) == NULL )
        return NULL;
    obj = create_object( p, -UMAX( 1, level ) );
    obj->level = (sh_int) URANGE( 1, level, DL_LEVELS );
    obj->value[0] = URANGE( 1, level, DL_LEVELS );
    obj->value[1] = sn;
    obj->value[2] = -1;
    obj->value[3] = -1;
    obj->value[4] = kind;
    obj->name = str_dup( keys );
    obj->short_descr = str_dup( name );
    {
        char buf[128];

        snprintf( buf, sizeof(buf), "%s lies here.", name );
        buf[0] = UPPER( buf[0] );
        obj->description = str_dup( buf );
    }
    obj->cost = dloot_kill_value( level ) / 2;
    return obj;
}

/* A healing or mana draught drunk: a share of the most back on top of
   its spell (owner, Dec 6, 2026). */
void dungeon_draught_quaffed( CHAR_DATA *ch, int kind )
{
    int pct = (int) dl_field( "loot.draught", "restore", 0, 30.0 );
    int gain;

    if ( ch == NULL || ch->in_room == NULL || IS_NPC(ch) )
        return;
    if ( kind == DRAUGHT_HEAL && ch->hit < ch->max_hit )
    {
        gain = UMIN( ch->max_hit - ch->hit, UMAX( 1, ch->max_hit * pct / 100 ) );
        ch->hit += gain;
        update_pos( ch );
        send_to_char( "Warmth floods through you and your wounds close.\n\r", ch );
    }
    else if ( kind == DRAUGHT_MANA && ch->mana < ch->max_mana )
    {
        gain = UMIN( ch->max_mana - ch->mana, UMAX( 1, ch->max_mana * pct / 100 ) );
        ch->mana += gain;
        send_to_char( "Your mind clears as power wells back into you.\n\r", ch );
    }
}

void dungeon_loot_context( int run_id, int floor, const char *where )
{
    dl_ctx_run = run_id;
    dl_ctx_floor = floor;
    toc_strlcpy( dl_ctx_where, where != NULL ? where : "", sizeof(dl_ctx_where) );
}

static bool dl_personal( const OBJ_DATA *obj );

static void dl_place( OBJ_DATA *obj, CHAR_DATA *to_char, OBJ_DATA *to_obj )
{
    if ( obj == NULL )
        return;
    if ( to_char != NULL )
        obj_to_char( obj, to_char );
    else if ( to_obj != NULL )
        obj_to_obj( obj, to_obj );
    else
    {
        extract_obj( obj );
        return;
    }
    /* Loot on a creature or in a chest is nobody's until it is taken out
       (obj_from_obj, obj_from_room clear this): a floor's end takes it
       with the floor (dungeon_free_floor). */
    if ( to_char == NULL || IS_NPC(to_char) )
        obj->dungeon_spill = true;
}

void dungeon_drop( CHAR_DATA *receiver, int level, int gem_level, int source,
                   CHAR_DATA *to_char, OBJ_DATA *to_obj )
{
    OBJ_DATA *piece;
    int pieces;

    if ( receiver == NULL || IS_NPC(receiver) || ( to_char == NULL && to_obj == NULL ) )
        return;
    /* A guardian, vault or boss in Hard or a Nightmare may give a second
       piece (loot.hard extra). */
    pieces = source != DLOOT_TRASH && number_percent() <= dl_hard_extra() ? 2 : 1;
    while ( pieces-- > 0 )
    {
        piece = dungeon_roll_loot( receiver, level, source, -1 );
        dl_place( piece, to_char, to_obj );
        /* A piece found for them alone: named as it lands, and whether it
           is an upgrade (dungeon_compare.c, as on GET). */
        if ( piece != NULL && dl_personal( piece ) )
        {
            act( "Found for you: $p.", receiver, piece, NULL, TO_CHAR );
            dungeon_upgrade_line( receiver, piece );
        }
    }
    dl_place( dungeon_roll_gem( receiver, gem_level, source ), to_char, to_obj );
    if ( source == DLOOT_TRASH )
        dl_place( dl_roll_consumable( level ), to_char, to_obj );
}

/* -------------------------------------------------------------- the card */

/* A gem's bonuses in a place as words: "hitroll +2, sharp". */
static void dl_gem_words( int id, int place, char *out, size_t size )
{
    sh_int apply[4];
    int amount[4], n, i, flag;
    char part[64];

    out[0] = '\0';
    n = dl_gem_bonus( id, place, apply, amount, 4 );
    for ( i = 0; i < n; i++ )
    {
        snprintf( part, sizeof(part), "%s%s %+d", i > 0 ? ", " : "", affect_loc_name( apply[i] ),
                  amount[i] );
        toc_strlcat( out, part, size );
    }
    if ( ( flag = dl_gem_flag( id, place ) ) != 0 )
    {
        snprintf( part, sizeof(part), "%s%s", out[0] != '\0' ? ", " : "",
                  weapon_bit_name( flag ) );
        toc_strlcat( out, part, size );
    }
    if ( out[0] == '\0' )
        toc_strlcpy( out, "nothing", size );
}

static void dl_card_line( CHAR_DATA *ch, bool reader, const char *label, const char *text )
{
    char buf[512];

    if ( reader )
        snprintf( buf, sizeof(buf), "%.31s: %.400s.\n\r", label, text );
    else
        snprintf( buf, sizeof(buf), "  %-13.31s %.400s\n\r", label, text );
    send_to_char( buf, ch );
}

/* What dungeon_tooltip (dungeon_compare.c) shows of the loot's own: a
   piece's sockets, empty or filled and what each stone gives there, a
   legendary's power, whose it is and whether it binds; a gem's grade, the
   level it sets at and what it gives in each kind of piece. True for a
   gem, whose card is only this. */
bool dloot_card( CHAR_DATA *ch, OBJ_DATA *obj, bool reader )
{
    char text[320], label[32], name[64], words[160];
    int id, n, i, place;

    if ( ch == NULL || obj == NULL )
        return false;
    if ( ( id = dgem_id( obj ) ) != 0 )
    {
        static const char *const where[GP_N] = { "In a weapon", "In fist wraps", "In armour",
                                                  "In jewellery" };

        dl_load();
        snprintf( text, sizeof(text), "%s, set by the jeweler in any open socket",
                  dgem_name( id, name, sizeof(name) ) );
        dl_card_line( ch, reader, "Gem", text );
        for ( place = 0; place < GP_N; place++ )
        {
            if ( place == GP_FIST && ( DGEM_TYPE( id ) < 1 || DGEM_TYPE( id ) > dl_ntypes
                                    || !dl_gem[DGEM_TYPE( id )].has_fist ) )
                continue;
            dl_gem_words( id, place, words, sizeof(words) );
            dl_card_line( ch, reader, where[place], words );
        }
        return true;
    }
    if ( !dungeon_loot_item( obj ) )
        return false;
    {
        int ids[DLOOT_MAX_SOCKETS + 4];
        AFFECT_DATA *paf;

        place = dl_gem_place( dl_piece_slot( obj ), dl_is_fist( obj ) );
        n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
        for ( i = 0; i < n; i++ )
        {
            snprintf( label, sizeof(label), "Socket %d", i + 1 );
            if ( ids[i] <= 0 )
                toc_strlcpy( text, "empty", sizeof(text) );
            else
            {
                dl_gem_words( ids[i], place, words, sizeof(words) );
                snprintf( text, sizeof(text), "%s: %s", dgem_name( ids[i], name, sizeof(name) ),
                          words );
            }
            dl_card_line( ch, reader, label, text );
        }
        for ( paf = obj->affected; paf != NULL; paf = paf->next )
            if ( paf->type != gsn_socket && paf->location == APPLY_NONE && paf->bitvector != 0 )
                dl_card_line( ch, reader, "Legendary", affect_bit_name( paf->bitvector ) );
        if ( dloot_has_hidden( obj ) )
            send_to_char( reader ? "A hidden power waits to be identified.\n\r"
                                 : "  A hidden power waits to be identified.\n\r", ch );
    }
    if ( obj->owner != NULL && obj->owner[0] != '\0' )
    {
        snprintf( text, sizeof(text), "found for %.40s, theirs to take", obj->owner );
        dl_card_line( ch, reader, "Personal", text );
    }
    if ( dungeon_bound_object( obj ) )
        dl_card_line( ch, reader, "Bound", "to whoever took it; it never leaves them" );
    else if ( dloot_quality( obj ) >= DQUALITY_EPIC )
        dl_card_line( ch, reader, "Binds", "to whoever takes it" );
    /* Item sets: the set, the pieces worn and its bonuses (dungeon_sets.c). */
    dungeon_set_card( ch, obj, reader );
    return false;
}

/* ------------------------------------------------------ the game's rules */

bool dungeon_bound_object( const OBJ_DATA *obj )
{
    return dungeon_loot_item( obj ) && IS_SET( obj->extra_flags, ITEM_NODROP )
        && dloot_quality( obj ) >= DQUALITY_EPIC;
}

static bool dl_personal( const OBJ_DATA *obj )
{
    return obj != NULL && obj->owner != NULL && obj->owner[0] != '\0'
        && ( dungeon_loot_item( obj ) || dungeon_gem_object( obj )
          || dungeon_map_item_is( obj )      /* phase 3a: the tattered map */
          || ( obj->pIndexData != NULL
            && ( obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_POTION
              || obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_SCROLL ) ) );
}

/* A personal drop is its finder's until they take it. */
bool dungeon_loot_refused( CHAR_DATA *ch, OBJ_DATA *obj )
{
    if ( ch == NULL || !dl_personal( obj ) || is_staff( ch ) )
        return false;
    if ( !IS_NPC(ch) && ch->name != NULL && !str_cmp( ch->name, obj->owner ) )
        return false;
    act( "$p was found for someone else; it is theirs to take.", ch, obj, NULL, TO_CHAR );
    return true;
}

/* Whether a container holds, at any depth, a personal drop that is not
   this character's (staff excepted). */
bool dungeon_holds_personal( CHAR_DATA *ch, const OBJ_DATA *container )
{
    const OBJ_DATA *in;

    if ( container == NULL || is_staff( ch ) )
        return false;
    for ( in = container->contains; in != NULL; in = in->next_content )
    {
        if ( dl_personal( in ) && ( IS_NPC(ch) || str_cmp( ch->name, in->owner ) ) )
            return true;
        if ( dungeon_holds_personal( ch, in ) )
            return true;
    }
    return false;
}

/* Taken: it is the taker's now, and an epic or a legendary binds. The
   finds' achievements (phase 2b): a magic or rare piece whenever one is
   taken, an epic or a legendary as it binds -- once a piece, since it
   never leaves its finder -- and any gem. */
void dungeon_loot_taken( CHAR_DATA *ch, OBJ_DATA *obj )
{
    int quality;

    if ( ch == NULL || obj == NULL || IS_NPC(ch) )
        return;
    if ( dl_personal( obj ) )
    {
        free_string( obj->owner );
        obj->owner = NULL;
    }
    if ( dungeon_gem_object( obj ) )
        dloot_gem_gained( ch, dgem_id( obj ) );
    if ( !dungeon_loot_item( obj ) )
        return;
    quality = dloot_quality( obj );
    if ( quality == DQUALITY_MAGIC )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_LOOT_MAGIC, true );
    else if ( quality == DQUALITY_RARE )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_LOOT_RARE, true );
    if ( quality >= DQUALITY_EPIC && !IS_SET( obj->extra_flags, ITEM_NODROP ) )
    {
        SET_BIT( obj->extra_flags, ITEM_NODROP );
        act( "$p binds itself to you.", ch, obj, NULL, TO_CHAR );
        if ( quality == DQUALITY_EPIC )
        {
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_LOOT_EPIC, true );
            achievement_count( ch, ACH_CTR_DUNGEON_EPICS, 1 );
        }
        else
        {
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_LOOT_LEGENDARY, true );
            achievement_count( ch, ACH_CTR_DUNGEON_LEGENDARIES, 1 );
            if ( ch->level <= 20 )
                achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_EARLY_FORTUNE, true );
        }
    }
}

bool dungeon_enchant_refused( CHAR_DATA *ch, OBJ_DATA *obj )
{
    if ( !dungeon_loot_item( obj ) )
        return false;
    act( "$p was made whole in the deep; it takes no enchantment.", ch, obj, NULL, TO_CHAR );
    return true;
}

/* --------------------------------------- the history, as it is read */

/* Whether text at p is `word` followed by digits; their end in *end. */
static bool dl_id_at( const char *p, const char *word, const char **end )
{
    size_t n = strlen( word );

    if ( strncmp( p, word, n ) || !isdigit( (unsigned char) p[n] ) )
        return false;
    for ( p += n; isdigit( (unsigned char) *p ); p++ )
        ;
    *end = p;
    return true;
}

/* A piece's history as `ch` may read it (owner, 2026-12-02: "no need to
   show the unique ID to mortals ... but let immortals see it"). The text
   is kept whole -- the serial and the run number stay in the saved extra
   description, for staff and for the duplicate audit -- and a mortal is
   shown it without " (run N)" and "; serial N", so pieces saved before
   this read cleanly too: "Found by Ann on floor 2 of the Sunken Crypt,
   2026-12-02." Staff (is_staff) see it as written. */
const char *dungeon_history_shown( const CHAR_DATA *ch, const OBJ_DATA *obj, const char *text,
                                   char *buf, size_t size )
{
    const char *p, *end;
    size_t n = 0;

    if ( text == NULL )
        return "";
    if ( size == 0 || is_staff( ch ) || !dungeon_loot_item( obj )
    ||   ( strstr( text, "; serial " ) == NULL && strstr( text, " (run " ) == NULL ) )
        return text;
    for ( p = text; *p != '\0' && n + 1 < size; )
    {
        if ( dl_id_at( p, " (run ", &end ) && *end == ')' )
            p = end + 1;
        else if ( dl_id_at( p, "; serial ", &end ) )
            p = end;
        else
            buf[n++] = *p++;
    }
    buf[n] = '\0';
    return buf;
}

/* ------------------------------------- phase 2b: the jeweler's trade */
/* COMBINE's fees, ADD SOCKET, SALVAGE's yield and the gem shop's prices
   (wiki/dungeon-design.md, section 5); jeweler.c does the talking. Every
   price is kills' worth (black_market_kill_value) at a level, from
   tuning.dat's jeweler, salvage and gem.shop rows. */

static long dl_kills_worth( double kills, int level )
{
    double v = UMAX( 0.0, kills ) * (double) dloot_kill_value( level );

    return v >= (double) LONG_MAX / 2 ? LONG_MAX / 2 : (long) ( v + 0.5 );
}

int dgem_type_named( const char *word )
{
    static const char *const ending[3] = { "ies", "es", "s" };
    static const char *const becomes[3] = { "y", "", "" };
    char one[32];
    size_t n, e;
    int t, k;

    if ( word == NULL || word[0] == '\0' )
        return 0;
    dl_load();
    if ( ( t = dl_gem_type_named( word ) ) > 0 )
        return t;
    /* Plurals: rubies, topazes, emeralds. */
    n = strlen( word );
    for ( k = 0; k < 3; k++ )
    {
        e = strlen( ending[k] );
        if ( n <= e || n >= sizeof(one) || str_cmp( word + n - e, ending[k] ) )
            continue;
        memcpy( one, word, n - e );
        one[n - e] = '\0';
        toc_strlcat( one, becomes[k], sizeof(one) );
        if ( ( t = dl_gem_type_named( one ) ) > 0 )
            return t;
    }
    return 0;
}

int dgem_grade_named( const char *word )
{
    int g;

    if ( word == NULL || word[0] == '\0' )
        return -1;
    dl_load();
    for ( g = 0; g < dl_ngrades; g++ )
        if ( !str_cmp( word, dl_grade[g].name ) )
            return g;
    return -1;
}

const char *dgem_type_word( int type )
{
    dl_load();
    return type >= 1 && type <= dl_ntypes ? dl_gem[type].name : "stone";
}

const char *dgem_grade_word( int grade )
{
    dl_load();
    return grade >= 0 && grade < dl_ngrades ? dl_grade[grade].name : "plain";
}

/* "rubies", "topazes", "sapphires". */
const char *dgem_plural( int type, char *buf, size_t size )
{
    const char *w = dgem_type_word( type );
    size_t n = strlen( w );

    /* Bounded copies, not snprintf: gcc reads "%.*s" and "%ses" as
       possibly truncated under -Wformat-truncation=2. */
    if ( size == 0 )
        return "";
    toc_strlcpy( buf, w, size );
    if ( n > 1 && w[n - 1] == 'y' )
    {
        if ( n - 1 < size )
            buf[n - 1] = '\0';
        toc_strlcat( buf, "ies", size );
    }
    else
        toc_strlcat( buf, n > 1 && ( w[n - 1] == 'z' || w[n - 1] == 's' ) ? "es" : "s", size );
    return buf;
}

/* Three of `grade` into one of the next: the fee at the made stone's
   level (jeweler combine, one value a step), or -1 for the top grade,
   which nothing is finer than. Exalted and Devotan come only this way. */
long dloot_combine_fee( int grade )
{
    static const double def[DGEM_GRADES - 1] = { 2, 4, 7, 10, 15, 20, 30, 45, 60 };

    dl_load();
    if ( grade < 0 || grade >= dl_ngrades - 1 || grade >= DGEM_GRADES - 1 )
        return -1;
    return dl_kills_worth( dl_field( "jeweler", "combine", grade, def[grade] ),
                           dgem_min_level( DGEM_ID( 1, grade + 1 ) ) );
}

/* The most sockets a piece of its quality and slot may have: the sockets
   row (a two-handed epic one more, as dl_make rolls them); none for junk
   or common, which ADD SOCKET never touches. */
int dloot_socket_max( const OBJ_DATA *obj )
{
    static const char *const kinds[4] = { "weapon", "body", "other", "jewel" };
    int quality = dloot_quality( obj ), slot, kind, most;
    bool fist, two;

    if ( quality < 0 || ( slot = dl_piece_slot( obj ) ) < 0 )
        return 0;
    fist = dl_is_fist( obj );
    two = obj->pIndexData != NULL && obj->pIndexData->vnum == DL_VNUM_GREAT;
    kind = fist ? SK_WEAPON : dl_slot[slot].sockets;
    most = URANGE( 0, (int) dl_field( "sockets", kinds[kind], quality, 0.0 ),
                   DLOOT_MAX_SOCKETS - 1 );
    if ( two && quality == DQUALITY_EPIC )
        most++;
    return UMIN( most, DLOOT_MAX_SOCKETS );
}

long dloot_add_socket_fee( const OBJ_DATA *obj )
{
    return dl_kills_worth( dl_field( "jeweler", "add_socket", 0, 60.0 ), obj->level );
}

/* One more empty socket; false when the skill is missing. */
bool dloot_socket_add( OBJ_DATA *obj )
{
    if ( obj == NULL || gsn_socket <= 0 )
        return false;
    dl_affect_add( obj, dl_affect_new( gsn_socket, 0, APPLY_NONE, 0, 0 ) );
    return true;
}

/* What SALVAGE gives for a piece beyond the stones set in it (which come
   back whole first, jeweler.c): `salvage` row's gems and kills' worth of
   coin at the piece's level by its quality. A gem's grade is what a drop
   at the piece's level rolls (dl_roll_grade: never exalted or Devotan);
   a legendary's first legendary_up are a grade higher, still never past
   brilliant. Its type is that of a stone set in it, if any, or else the
   salvager's class table: aim.gem's class share, a bound piece's
   bound_salvage_class. The gem ids into ids[], the count returned. */
int dloot_salvage_roll( const OBJ_DATA *obj, const CHAR_DATA *ch, int ids[], int max,
                        long *coin )
{
    static const double def_gems[6] = { 0, 0, 0, 1, 2, 3 };
    static const double def_coin[6] = { 1, 1, 2, 3, 5, 8 };
    int quality = dloot_quality( obj ), set[DLOOT_MAX_SOCKETS + 4], nset, typed[DLOOT_MAX_SOCKETS + 4];
    int ntyped = 0, gems, up, i, top = DGEM_GRADES - 3, cls = dl_class_of( ch );
    double share;

    *coin = 0;
    if ( quality < 0 || quality > DQUALITY_LEGENDARY )
        return 0;
    dl_load();
    /* Cap salvage coin level at 45: black_market_kill_value() jumps ~25x in
       Hero levels (46-60), which caused Hero salvages to pay ~19p per piece. */
    *coin = dl_kills_worth( dl_field( "salvage", dl_quality_name[quality], 1, def_coin[quality] ),
                            UMIN( obj->level, 45 ) );
    gems = URANGE( 0, (int) dl_field( "salvage", dl_quality_name[quality], 0,
                                      def_gems[quality] ), UMIN( max, DTUNE_SALVAGE_GEMS_MAX ) );
    up = quality == DQUALITY_LEGENDARY
       ? URANGE( 0, (int) dl_field( "salvage", "legendary_up", 0, 1.0 ), gems ) : 0;
    nset = dloot_sockets( obj, set, DLOOT_MAX_SOCKETS + 4 );
    for ( i = 0; i < nset; i++ )
        if ( set[i] > 0 )
            typed[ntyped++] = DGEM_TYPE( set[i] );
    share = dungeon_bound_object( obj ) ? dl_field( "aim.gem", "bound_salvage_class", 0, 100.0 )
                                        : dl_field( "aim.gem", "class", 0, 70.0 );
    for ( i = 0; i < gems; i++ )
    {
        int grade = dl_roll_grade( obj->level ), type;
        bool aimed;

        if ( i < up )
            grade++;
        grade = URANGE( 0, grade, top );
        type = ntyped > 0 ? typed[number_range( 0, ntyped - 1 )]
                          : dl_roll_gem_type( cls, false, share, &aimed );
        ids[i] = DGEM_ID( URANGE( 1, type, DGEM_TYPES ), grade );
    }
    return gems;
}

/* The gem shop (Mirabel's LIST and BUY): chipped and flawed stones of
   every type, gem.shop's kills' worth at the stone's level; -1 for any
   other grade, which she does not sell. */
long dloot_shop_price( int id )
{
    static const char *const word[2] = { "chipped", "flawed" };
    static const double def[2] = { 5, 3 };
    int grade = DGEM_GRADE( id ), type = DGEM_TYPE( id );

    if ( grade < 0 || grade > 1 || type < 1 || type > DGEM_TYPES )
        return -1;
    return UMAX( 1, dl_kills_worth( dl_field( "gem.shop", word[grade], 0, def[grade] ),
                                    dgem_min_level( id ) ) );
}

/* A gem come by any way (taken, combined, salvaged, unsocketed, bought):
   the gem achievements. */
void dloot_gem_gained( CHAR_DATA *ch, int id )
{
    int grade = DGEM_GRADE( id );

    if ( ch == NULL || IS_NPC(ch) || id <= 0 )
        return;
    achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_GEM_FIRST, true );
    if ( grade >= 5 )           /* perfect, or finer */
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_GEM_PERFECT, true );
    if ( grade >= DGEM_GRADES - 1 )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_GEM_DEVOTAN, true );
}

/* After something is worn (equip_char): a rare or better dungeon piece in
   each of the eight armour places -- head, body, legs, feet, hands, arms,
   about and waist; not the shield, which a two-handed or dual-wielding
   character cannot wear -- is the Matched Set; an epic or legendary worn
   with every socket filled is Set in Stone. */
void dungeon_worn_check( CHAR_DATA *ch )
{
    static const int armour[] =
        { WEAR_HEAD, WEAR_BODY, WEAR_LEGS, WEAR_FEET, WEAR_HANDS, WEAR_ARMS, WEAR_ABOUT,
          WEAR_WAIST };
    OBJ_DATA *obj;
    size_t i;
    bool matched = true;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    for ( i = 0; i < sizeof(armour) / sizeof(armour[0]) && matched; i++ )
        if ( ( obj = get_eq_char( ch, armour[i] ) ) == NULL
        ||   dloot_quality( obj ) < DQUALITY_RARE )
            matched = false;
    if ( matched )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_MATCHED_SET, true );
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        int ids[DLOOT_MAX_SOCKETS + 4], n, k;
        bool full;

        if ( obj->wear_loc == WEAR_NONE || dloot_quality( obj ) < DQUALITY_EPIC )
            continue;
        n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
        for ( k = 0, full = n > 0; k < n; k++ )
            if ( ids[k] <= 0 )
                full = false;
        if ( full )
        {
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_FULL_SOCKETS, true );
            break;
        }
    }
}

/* ------------------------------------------------------- staff commands */

static int dl_quality_named( const char *word )
{
    int q;

    for ( q = 0; q < 6; q++ )
        if ( !str_prefix( word, dl_quality_name[q] ) )
            return q;
    return -1;
}

/* What the self-check reports for a run of rolls. */
typedef struct dl_check
{
    long   pieces, over, above, bound_off, monk_weapon, socket_short, offset_wrong;
    double worst[6], worst_base[6];
} DL_CHECK;

/* A full set of a class's signature stone (aim.gem's boss stone; the
   casters' first) and of the best stone for it, the score each reaches. */
static void dl_full_set( OBJ_DATA *obj, int cls, int level, int place, double *sig_pct,
                         double *best_pct, double ceiling )
{
    char key[40];
    const DTUNE_ROW *r;
    int ids[DLOOT_MAX_SOCKETS + 4], n, i, grade = dl_best_grade( level ), sig = 0, best = 0, t;
    double top = -1.0;

    snprintf( key, sizeof(key), "aim.gem.%s", dl_class_name[cls] );
    if ( ( r = dl_row( key ) ) != NULL )
        for ( i = 0; i + 1 < r->ntok; i++ )
            if ( !strcmp( r->tok[i], "boss" ) )
            {
                sig = dl_gem_type_named( r->tok[i + 1] );
                break;
            }
    for ( t = 1; t <= dl_ntypes; t++ )
    {
        double s = dl_gem_score( DGEM_ID( t, grade ), place, cls );

        if ( s > top )
        {
            top = s;
            best = t;
        }
    }
    for ( t = 0; t < 2; t++ )
    {
        int type = t == 0 ? sig : best, j;

        /* Every socket emptied, then each filled in turn (the order puts
           the filled ones first, so the first empty one is looked up). */
        for ( ;; )
        {
            n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
            for ( j = 0; j < n && ids[j] == 0; j++ )
                ;
            if ( j >= n )
                break;
            dloot_socket_set( obj, j, 0 );
        }
        for ( ;; )
        {
            n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 );
            for ( j = 0; j < n && ids[j] != 0; j++ )
                ;
            if ( j >= n || type <= 0 )
                break;
            dloot_socket_set( obj, j, DGEM_ID( type, grade ) );
        }
        if ( t == 0 )
            *sig_pct = ceiling > 0.0 ? 100.0 * dloot_score( obj, cls ) / ceiling : 0.0;
        else
            *best_pct = ceiling > 0.0 ? 100.0 * dloot_score( obj, cls ) / ceiling : 0.0;
    }
}

static void dl_check_one( DL_CHECK *k, int receiver_cls, int level, int quality )
{
    DL_MADE m;
    OBJ_DATA *obj;
    int aim = dl_roll_aim( receiver_cls, quality ), lvl = dl_roll_level( level, quality );
    double base_pct, sig_pct = 0.0, best_pct = 0.0, hi = dloot_top_share( quality );
    int ids[DLOOT_MAX_SOCKETS + 4];

    if ( ( obj = dl_make( aim, lvl, quality, -1, false, NULL, &m ) ) == NULL )
        return;
    k->pieces++;
    base_pct = m.ceiling > 0.0 ? 100.0 * dloot_score( obj, m.cls ) / m.ceiling : 0.0;
    if ( obj->level > level )
        k->above++;
    if ( quality >= DQUALITY_EPIC && ( m.cls != receiver_cls || obj->level != level ) )
        k->bound_off++;
    if ( quality <= DQUALITY_RARE
    &&   obj->level != URANGE( 1, level - URANGE( 0, (int) dl_field( "loot.level_offset",
                               dl_quality_name[quality], 0, 0.0 ), 10 ), DL_LEVELS ) )
        k->offset_wrong++;
    if ( m.cls == CLASS_MONK && obj->item_type == ITEM_WEAPON )
        k->monk_weapon++;
    if ( dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 ) != m.sockets )
        k->socket_short++;
    dl_full_set( obj, m.cls, obj->level, dl_gem_place( m.slot, m.fist ), &sig_pct, &best_pct,
                 m.ceiling );
    if ( base_pct > hi + 1e-6 || sig_pct > hi + 1e-6 || best_pct > hi + 1e-6 )
        k->over++;
    k->worst[quality] = UMAX( k->worst[quality], UMAX( sig_pct, best_pct ) );
    k->worst_base[quality] = UMAX( k->worst_base[quality], base_pct );
    extract_obj( obj );
}

static void dl_check( CHAR_DATA *ch, int per )
{
    static const int levels[3] = { 10, 30, 50 };
    DL_CHECK k;
    char buf[MAX_STRING_LENGTH];
    int cls, l, q, i;

    memset( &k, 0, sizeof(k) );
    for ( cls = 0; cls < MAX_CLASS; cls++ )
        for ( l = 0; l < 3; l++ )
            for ( q = 0; q < 6; q++ )
                for ( i = 0; i < per; i++ )
                    dl_check_one( &k, cls, levels[l], q );
    snprintf( buf, sizeof(buf),
              "Loot check: %ld pieces, %ld over their ceiling, %ld above their level, "
              "%ld bound aimed elsewhere, %ld monk weapons, %ld socket counts wrong, "
              "%ld levels off the offset.\n\r",
              k.pieces, k.over, k.above, k.bound_off, k.monk_weapon, k.socket_short,
              k.offset_wrong );
    send_to_char( buf, ch );
    for ( q = 0; q < 6; q++ )
    {
        snprintf( buf, sizeof(buf), "  %-9s top %5.1f%%: base at most %5.1f%%, with a full "
                  "set of gems at most %5.1f%%.\n\r", dl_quality_name[q], dloot_top_share( q ),
                  k.worst_base[q], k.worst[q] );
        send_to_char( buf, ch );
    }
}

/* DUNGEON LOOT <level> <quality> [slot|fist] [class]: a piece for staff.
   DUNGEON LOOT CHECK [n]: n rolls of every class, quality and level 10/30/50.
   DUNGEON LOOT CEILINGS <class> <level>: the ceiling of every slot.
   DUNGEON LOOT SCORE <item> [class]: its score, ceiling and share.
   DUNGEON GEM <type> <grade>: a gem. */
bool dungeon_loot_staff( CHAR_DATA *ch, const char *arg, char *argument )
{
    char a1[MAX_INPUT_LENGTH], a2[MAX_INPUT_LENGTH], a3[MAX_INPUT_LENGTH], a4[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];

    if ( str_cmp( arg, "loot" ) && str_cmp( arg, "gem" ) )
        return false;
    dl_load();
    argument = one_argument( argument, a1 );
    argument = one_argument( argument, a2 );
    argument = one_argument( argument, a3 );
    one_argument( argument, a4 );
    if ( !str_cmp( arg, "gem" ) )
    {
        int type = dl_gem_type_named( a1 ), g;
        OBJ_DATA *gem;

        for ( g = 0; g < dl_ngrades && str_cmp( a2, dl_grade[g].name ); g++ )
            ;
        if ( type == 0 || g >= dl_ngrades || ( gem = dgem_create( DGEM_ID( type, g ) ) ) == NULL )
        {
            send_to_char( "DUNGEON GEM <ruby|emerald|amethyst|topaz|sapphire|gloomstone|diamond> "
                          "<grade>.\n\r", ch );
            return true;
        }
        obj_to_char( gem, ch );
        act( "You make $p.", ch, gem, NULL, TO_CHAR );
        return true;
    }
    if ( !str_cmp( a1, "check" ) )
    {
        dl_check( ch, URANGE( 1, dl_int( a2, 20 ), 500 ) );
        return true;
    }
    if ( !str_cmp( a1, "ceilings" ) )
    {
        int cls = dl_class_named( a2 ), level = dl_int( a3, 0 ), slot;

        if ( cls < 0 || level < 1 || level > DL_LEVELS )
        {
            send_to_char( "DUNGEON LOOT CEILINGS <class> <level>.\n\r", ch );
            return true;
        }
        snprintf( buf, sizeof(buf), "Ceilings for a %s at level %d:", dl_class_name[cls], level );
        for ( slot = 0; slot < DS_N; slot++ )
        {
            char one[384];

            snprintf( one, sizeof(one), " %.20s=%.2f", dl_slot[slot].name,
                      dl_ceiling( cls, slot, level ) );
            toc_strlcat( buf, one, sizeof(buf) );
        }
        toc_strlcat( buf, "\n\r", sizeof(buf) );
        send_to_char( buf, ch );
        return true;
    }
    /* DUNGEON LOOT ODDS <normal|hard|nightmare <tier>> [n]: n ordinary
       kills and n rare pieces for you, rolled as that mode would (loot.hard;
       a tier's nightmare.loot is not in it), and nothing kept. */
    if ( !str_cmp( a1, "odds" ) )
    {
        int tier = !str_cmp( a2, "normal" ) ? -1 : !str_cmp( a2, "hard" ) ? 0
                 : !str_cmp( a2, "nightmare" ) ? URANGE( 1, dl_int( a3, 1 ), 25 ) : -3;
        int n = URANGE( 10, dl_int( tier > 0 ? a4 : a3, 2000 ), 20000 ), i, q, drops = 0;
        int count[6] = { 0 }, level = URANGE( 1, ch->level, DL_LEVELS );
        double power = 0.0;
        int powered = 0;

        if ( tier == -3 )
        {
            send_to_char( "DUNGEON LOOT ODDS <normal|hard|nightmare <tier>> [n].\n\r", ch );
            return true;
        }
        dl_sim_tier = tier;
        for ( i = 0; i < n; i++ )
        {
            OBJ_DATA *obj = dungeon_roll_loot( ch, level, DLOOT_TRASH, -1 );
            DL_MADE m;

            if ( obj != NULL )
            {
                drops++;
                if ( ( q = dloot_quality( obj ) ) >= 0 && q < 6 )
                    count[q]++;
                extract_obj( obj );
            }
            if ( ( obj = dl_make( dl_class_of( ch ), level, DQUALITY_RARE, -1, false, NULL,
                                  &m ) ) != NULL )
            {
                if ( m.ceiling > 0.0 )
                {
                    power += dloot_score( obj, m.cls ) / m.ceiling;
                    powered++;
                }
                extract_obj( obj );
            }
        }
        snprintf( buf, sizeof(buf), "Loot odds, %s%s, level %d, %d kills: gear on %.1f%% "
                  "(junk %d common %d magic %d rare %d epic %d legendary %d); a rare piece's "
                  "power %.1f%% of its ceiling; a second piece from a guardian, vault or boss "
                  "%d%%.\n\r", tier < 0 ? "normal" : tier == 0 ? "hard" : "nightmare ",
                  tier > 0 ? a3 : "", level, n, 100.0 * drops / n, count[0], count[1], count[2],
                  count[3], count[4], count[5], powered > 0 ? 100.0 * power / powered : 0.0,
                  dl_hard_extra() );
        dl_sim_tier = -2;
        send_to_char( buf, ch );
        return true;
    }
    if ( !str_cmp( a1, "score" ) )
    {
        OBJ_DATA *obj = get_obj_carry( ch, a2 );
        int cls, q;
        double score, ceiling;

        if ( obj == NULL || !dungeon_loot_item( obj ) )
        {
            send_to_char( "You carry no dungeon piece by that name.\n\r", ch );
            return true;
        }
        cls = a3[0] != '\0' && dl_class_named( a3 ) >= 0 ? dl_class_named( a3 )
            : dloot_aim_class( obj, ch );
        q = dloot_quality( obj );
        score = dloot_score( obj, cls );
        ceiling = dloot_ceiling_for( obj, cls );
        snprintf( buf, sizeof(buf), "%s: %s, level %d, for a %s: score %.2f, ceiling %.2f, "
                  "%.1f%% (top %.0f%%).\n\r", obj->short_descr, q >= 0 ? dl_quality_name[q] : "?",
                  obj->level, dl_class_name[cls], score, ceiling,
                  ceiling > 0.0 ? 100.0 * score / ceiling : 0.0, dloot_top_share( UMAX( 0, q ) ) );
        send_to_char( buf, ch );
        return true;
    }
    {
        int level = dl_int( a1, 0 ), quality = dl_quality_named( a2 ), slot = -1, cls = dl_class_of( ch );
        bool fist = false;
        OBJ_DATA *obj;
        DL_MADE m;

        if ( a3[0] != '\0' )
        {
            if ( !str_cmp( a3, "fist" ) )
            {
                slot = DS_HANDS;
                fist = true;
            }
            else if ( ( slot = dl_slot_named( a3 ) ) < 0 && dl_class_named( a3 ) >= 0 )
                cls = dl_class_named( a3 );
        }
        if ( a4[0] != '\0' && dl_class_named( a4 ) >= 0 )
            cls = dl_class_named( a4 );
        if ( !is_number( a1 ) || level < 1 || quality < 0 )
        {
            send_to_char( "DUNGEON LOOT <level> <junk|common|magic|rare|epic|legendary> "
                          "[slot|fist] [class], LOOT CHECK [n], LOOT SCORE <item>.\n\r", ch );
            return true;
        }
        if ( ( obj = dl_make( cls, level, quality, slot, fist, ch->name, &m ) ) == NULL )
        {
            send_to_char( "The dungeon's item templates are missing.\n\r", ch );
            return true;
        }
        obj_to_char( obj, ch );
        snprintf( buf, sizeof(buf), "You make $p (%s, level %d, for a %s, %d socket%s).",
                  dl_quality_name[m.quality], m.level, dl_class_name[m.cls], m.sockets,
                  m.sockets == 1 ? "" : "s" );
        act( buf, ch, obj, NULL, TO_CHAR );
    }
    return true;
}


/* ------------------------------------------- item sets (dungeon_sets.c) */

/* A set piece of a class, level and quality for a slot, keeping back
   reserve_pct of its ceiling for its set's bonuses; NULL for a slot that
   is no piece's or with the templates missing. dungeon_set_mark makes it
   the set's. */
OBJ_DATA *dloot_make_set_piece( int cls, int level, int quality, const char *slot,
                                double reserve_pct, const char *finder )
{
    int s = slot != NULL ? dl_slot_named( slot ) : -1;
    OBJ_DATA *obj;

    if ( s < 0 || s == DS_WEAPON )
        return NULL;
    dl_load();
    dl_set_pct = URANGE( 0.0, reserve_pct, 50.0 );
    obj = dl_make( URANGE( 0, cls, MAX_CLASS - 1 ), level, URANGE( 0, quality, 5 ), s, false,
                   finder, NULL );
    dl_set_pct = 0.0;
    return obj;
}

/* One affect's Gear Finder score for a class (a set bonus's). */
double dloot_affect_score( int cls, int location, int modifier )
{
    return dl_affect_score( URANGE( 0, cls, MAX_CLASS - 1 ), location, modifier );
}

/* The slot a piece is worn in, by this file's names ("head"), or "". */
const char *dloot_piece_slot_name( const OBJ_DATA *obj )
{
    int s = obj != NULL ? dl_piece_slot( obj ) : -1;

    return s >= 0 && !dl_is_fist( obj ) ? dl_slot[s].name : "";
}

double dloot_slot_ceiling( int cls, const char *slot, int level )
{
    int s = slot != NULL ? dl_slot_named( slot ) : -1;

    return s >= 0 ? dl_ceiling( cls, s, level ) : 0.0;
}

/* Every socket filled with the best stone of the best grade the piece's
   level takes for the class (as LOOT CHECK fills them); its score then. */
double dloot_fill_best_gems( OBJ_DATA *obj, int cls )
{
    double sig = 0.0, best = 0.0;

    if ( obj == NULL )
        return 0.0;
    cls = URANGE( 0, cls, MAX_CLASS - 1 );
    dl_full_set( obj, cls, obj->level, dl_gem_place( dl_piece_slot( obj ), dl_is_fist( obj ) ),
                 &sig, &best, dloot_ceiling_for( obj, cls ) );
    return dloot_score( obj, cls );
}

int dloot_class_named( const char *name )
{
    return name != NULL ? dl_class_named( name ) : -1;
}

const char *dloot_class_word( int cls )
{
    return dl_class_name[URANGE( 0, cls, MAX_CLASS - 1 )];
}
