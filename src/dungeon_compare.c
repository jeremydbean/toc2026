/*
 * dungeon_compare.c -- the dungeons' Diablo-style comparison and their
 * gear scaling (wiki/dungeon-design.md, sections 6 and 2; AGENTS.md,
 * "Dungeons: wave B compare, scaling, logging").
 *
 * Comparison. A dungeon item -- one dungeon_item_quality() gives a
 * quality -- shows a tooltip on LOOK and EXAMINE, a stat-by-stat COMPARE
 * against what is worn in its slot, and a one-line verdict when it is
 * picked up. Everything measured is gear_compare.c's (gear_compare_figures,
 * the same damage a round and toughness COMPARE weighs); this file only
 * lays it out. Three ways to read it:
 *   - colour: the name in its quality's colour, a gain in the player's
 *     BETTER colour and a loss in WORSE, an unchanged line dimmed;
 *   - colour off: the same table, the quality as a [Rare] tag and each
 *     change said "+2 better" or "-2 worse";
 *   - SCREENREADER: a sentence a stat ("Hitroll 5 against 3, better by
 *     2."), plain words, no table.
 * The quality's colour is put on when the line is drawn, never stored in
 * the item's name, so colour off and screen readers never see it.
 *
 * Gear scaling. A member's worn gear is scored with the Gear Finder's
 * model (webadmin/server.py gear_item_score, its CLASS_WEIGHTS read from
 * tuning.dat's weights rows) under their own class, and placed between
 * two marks for that class and level: the median world gear (the median
 * score, slot by slot, of the pieces mobiles carry by reset within five
 * levels below -- ten if five hold none) and the best (the top of the
 * same). g = (score - median) / (best - median), clamped to 0..1.
 * dungeon.c scales each floor's enemies by the party's mean g.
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
#include "hp_trial.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_loot.h"
#include "dungeon_sets.h"    /* item sets: green, [Set], (set); the set card */
#include "db.h"

#define DQ_EVEN         0.005   /* as COMPARE: under half a percent is a tie */
#define DQ_GOOD         "{11"   /* COL_BETTER */
#define DQ_BAD          "{12"   /* COL_WORSE */
#define DQ_HI           "{09"   /* COL_HIGHLIGHT */
#define DQ_OFF          "{00"

/* ================================================== the quality mark */

/*
 * How a quality is kept -- the only code that knows. It is a line of the
 * item's history, the extra description whose keywords include
 * "provenance" (dungeon_loot.c writes it for every piece: LOOK PROVENANCE):
 * "Quality: rare; made for a thief." The word after "Quality: " is the
 * quality. The history saves as any extra description does, so the mark
 * needs nothing of its own in the player file, and a player reads it as
 * plain words. dungeon_loot.c writes the rest of the history, with a line
 * "Made for a thief." that dungeon_item_set_quality turns into the
 * quality's line. A mark set on any other item (DUNGEON GEAR QUALITY, for
 * testing) is a history of its own keyed only "provenance", so LOOK
 * <item> still shows what it showed.
 */
#define DQ_MARK         "Quality: "
#define DQ_MADE_FOR     "Made for "

static const char *const dq_word[] =
    { "junk", "common", "magic", "rare", "epic", "legendary" };

static EXTRA_DESCR_DATA *dq_history( const OBJ_DATA *obj, EXTRA_DESCR_DATA **prev )
{
    EXTRA_DESCR_DATA *ed, *before = NULL;

    for ( ed = obj != NULL ? obj->extra_descr : NULL; ed != NULL; before = ed, ed = ed->next )
        if ( ed->keyword != NULL && is_name( "provenance", ed->keyword ) )
        {
            if ( prev != NULL )
                *prev = before;
            return ed;
        }
    return NULL;
}

/* The history up to `at`, into out. */
static void dq_head( char *out, size_t size, const char *d, const char *at )
{
    size_t n = (size_t) ( at - d );

    if ( n >= size )
        n = size - 1;
    memcpy( out, d, n );
    out[n] = '\0';
}

int dungeon_item_quality( const OBJ_DATA *obj )
{
    EXTRA_DESCR_DATA *ed = dq_history( obj, NULL );
    const char *q;
    int i;

    if ( ed == NULL || ed->description == NULL
    ||   ( q = strstr( ed->description, DQ_MARK ) ) == NULL )
        return -1;
    q += strlen( DQ_MARK );
    for ( i = DQUALITY_LEGENDARY; i >= DQUALITY_JUNK; i-- )
        if ( !strncmp( q, dq_word[i], strlen( dq_word[i] ) )
        &&   !isalpha( (unsigned char) q[strlen( dq_word[i] )] ) )
            return i;
    return -1;
}

void dungeon_item_set_quality( OBJ_DATA *obj, int quality )
{
    EXTRA_DESCR_DATA *ed, *prev = NULL;
    char text[MAX_STRING_LENGTH];
    const char *d, *at;
    bool valid = quality >= DQUALITY_JUNK && quality <= DQUALITY_LEGENDARY;

    if ( obj == NULL )
        return;
    if ( ( ed = dq_history( obj, &prev ) ) == NULL )
    {
        /* Nothing to take off, or a mark on an item that is not a piece. */
        if ( !valid || dungeon_loot_item( obj ) )
            return;
        ed = extra_descr_new();
        ed->keyword = str_dup( "provenance" );
        ed->description = str_dup( "" );
        ed->next = obj->extra_descr;
        obj->extra_descr = ed;
        prev = NULL;
    }
    d = ed->description != NULL ? ed->description : "";
    text[0] = '\0';
    if ( ( at = strstr( d, DQ_MARK ) ) != NULL )
    {
        /* "Quality: <old>" -- the word swapped, or the mark taken off:
           "Quality: rare; made for" back to "Made for", or a line of its
           own dropped. */
        const char *rest = at + strlen( DQ_MARK );

        while ( isalpha( (unsigned char) *rest ) )
            rest++;
        dq_head( text, sizeof(text), d, at );
        if ( valid )
        {
            toc_strlcat( text, DQ_MARK, sizeof(text) );
            toc_strlcat( text, dq_word[quality], sizeof(text) );
            toc_strlcat( text, rest, sizeof(text) );
        }
        else if ( !strncmp( rest, "; made for ", 11 ) )
        {
            toc_strlcat( text, DQ_MADE_FOR, sizeof(text) );
            toc_strlcat( text, rest + 11, sizeof(text) );
        }
        else
        {
            rest += strspn( rest, "." );
            rest += strspn( rest, "\n\r" );
            toc_strlcat( text, rest, sizeof(text) );
        }
    }
    else if ( !valid )
        return;
    else if ( ( at = strstr( d, DQ_MADE_FOR ) ) != NULL )
    {
        dq_head( text, sizeof(text), d, at );
        toc_strlcat( text, DQ_MARK, sizeof(text) );
        toc_strlcat( text, dq_word[quality], sizeof(text) );
        toc_strlcat( text, "; made for ", sizeof(text) );
        toc_strlcat( text, at + strlen( DQ_MADE_FOR ), sizeof(text) );
    }
    else
        snprintf( text, sizeof(text), "%s%s%s.\n\r", d, DQ_MARK, dq_word[quality] );
    if ( text[0] == '\0' && !dungeon_loot_item( obj ) )
    {
        /* A staff mark taken off: its history goes with it. */
        if ( prev == NULL )
            obj->extra_descr = ed->next;
        else
            prev->next = ed->next;
        extra_descr_release( ed );
        return;
    }
    free_string( ed->description );
    ed->description = str_dup( text );
}

const char *dungeon_quality_name( int quality )
{
    static const char *const names[] =
        { "Junk", "Common", "Magic", "Rare", "Epic", "Legendary" };

    return quality >= 0 && quality <= DQUALITY_LEGENDARY ? names[quality] : "Ordinary";
}

/* ======================================================== how it reads */

typedef enum { DQ_MODE_COLOUR, DQ_MODE_PLAIN, DQ_MODE_READER } DQ_MODE;

static DQ_MODE dq_mode( CHAR_DATA *ch )
{
    if ( ch->pcdata != NULL && ch->pcdata->screenreader )
        return DQ_MODE_READER;
    if ( !color_is_enabled( ch ) || ( ch->desc != NULL && !ch->desc->color ) )
        return DQ_MODE_PLAIN;
    return DQ_MODE_COLOUR;
}

/* The quality's colour, as a raw escape (no category holds it), only for
   a player who sees colour: grey, light grey, cyan, gold, violet, orange.
   Soft shades on purpose (Dec 3, 2026): the bright blue, yellow and
   magenta read harshly on a black background. A client that said it has
   no 256 colours gets the nearest of the sixteen. */
static bool dq_basic_client( CHAR_DATA *ch )
{
    const DESCRIPTOR_DATA *d = ch->desc;

    return d != NULL && d->client_mtts_known && ( d->client_mtts & ( 8 | 256 ) ) == 0;
}

static const char *dq_colour( CHAR_DATA *ch, int quality )
{
    static const char *const escape[] =
        { "\x1b[90m", "\x1b[37m", "\x1b[36m",
          "\x1b[38;5;178m", "\x1b[38;5;135m", "\x1b[38;5;208m" };
    static const char *const basic[] =
        { "\x1b[90m", "\x1b[37m", "\x1b[36m", "\x1b[93m", "\x1b[35m", "\x1b[33m" };

    if ( dq_mode( ch ) != DQ_MODE_COLOUR || quality < 0 || quality > DQUALITY_LEGENDARY )
        return "";
    return dq_basic_client( ch ) ? basic[quality] : escape[quality];
}

/* For the champion and elite tags (dungeon_events.c), which wear the
   magic and rare colours. */
const char *dungeon_quality_colour( CHAR_DATA *ch, int quality )
{
    return ch != NULL ? dq_colour( ch, quality ) : "";
}

static const char *dq_reset( CHAR_DATA *ch, int quality )
{
    return *dq_colour( ch, quality ) != '\0' ? color_reset_code() : "";
}

static const char *dq_dim( CHAR_DATA *ch )
{
    return dq_mode( ch ) == DQ_MODE_COLOUR ? "\x1b[90m" : "";
}

/* Item sets (dungeon_sets.c): a set piece reads green, "[Set]" with
   colour off and "(set)" to a screen reader, in place of its quality's. */
static const char *dq_set_colour( CHAR_DATA *ch )
{
    return dq_basic_client( ch ) ? "\x1b[32m" : "\x1b[38;5;71m";      /* soft green */
}

/* A piece's name as it should be read: in its colour, or with its tag. */
static void dq_name( CHAR_DATA *ch, OBJ_DATA *obj, char *out, size_t size )
{
    int q = dungeon_item_quality( obj );
    const char *name = obj->short_descr != NULL ? obj->short_descr : "something";
    bool set = q >= 0 && dungeon_set_piece( obj );

    if ( q < 0 )
        snprintf( out, size, "%s", name );
    else if ( dq_mode( ch ) == DQ_MODE_COLOUR )
        snprintf( out, size, "%s%s%s", set ? dq_set_colour( ch ) : dq_colour( ch, q ), name,
                  set ? color_reset_code() : dq_reset( ch, q ) );
    else if ( dq_mode( ch ) == DQ_MODE_PLAIN )
        snprintf( out, size, "%s [%s]", name, set ? "Set" : dungeon_quality_name( q ) );
    else
        snprintf( out, size, "%s", name );
}

/*
 * A name in a list (format_obj_to_char, act_info.c; a shop's LIST). As
 * Diablo: every quality in its colour, junk grey and common white. In
 * words, junk is said ("[Junk]", "(junk)": SALVAGE ALL fodder) and common
 * is not -- Diablo's white is the plain text, and a tag on a third of the
 * drops would bury the ones worth reading. The colour goes on here, at
 * display time; nothing is stored. A screen reader hears the word after
 * the name, inside a closing full stop: "A sword lies here (rare)."
 */
const char *dungeon_item_list_name( CHAR_DATA *ch, const OBJ_DATA *obj,
                                    const char *plain, char *out, size_t size )
{
    const char *colour, *tag, *word;
    size_t len;
    int q;
    DQ_MODE mode;
    bool set;

    if ( ch == NULL || obj == NULL || plain == NULL || *plain == '\0' || out == NULL
    ||   size == 0 || ( q = dungeon_item_quality( obj ) ) < 0 )
        return plain;
    mode = dq_mode( ch );
    len = strlen( plain );
    out[0] = '\0';
    /* Item sets: green, [Set], (set). */
    set = dungeon_set_piece( obj );
    tag = set ? "Set" : dungeon_quality_name( q );
    word = set ? "set" : dq_word[q];
    if ( mode == DQ_MODE_COLOUR )
    {
        colour = set ? dq_set_colour( ch ) : dq_colour( ch, q );
        if ( strlen( colour ) + len + strlen( color_reset_code() ) >= size )
            return plain;
        toc_strlcpy( out, colour, size );
        toc_strlcat( out, plain, size );
        toc_strlcat( out, color_reset_code(), size );
        return out;
    }
    if ( q == DQUALITY_COMMON && !set )
        return plain;
    if ( mode == DQ_MODE_PLAIN )
    {
        if ( strlen( tag ) + 3 + len >= size )
            return plain;
        toc_strlcpy( out, "[", size );
        toc_strlcat( out, tag, size );
        toc_strlcat( out, "] ", size );
        toc_strlcat( out, plain, size );
        return out;
    }
    /* A screen reader: "a sword (rare)", "A sword lies here (rare)." */
    if ( len + strlen( word ) + 4 >= size )
        return plain;
    if ( plain[len - 1] == '.' )
        len--;
    memcpy( out, plain, len );
    out[len] = '\0';
    toc_strlcat( out, " (", size );
    toc_strlcat( out, word, size );
    toc_strlcat( out, ")", size );
    if ( plain[len] == '.' )
        toc_strlcat( out, ".", size );
    return out;
}

/* A number with a fixed count of decimals, printed through integers so
   no double can run past the buffer. */
static const char *dq_fix( char *buf, size_t size, double v, int places )
{
    long long n;
    long long whole, part;
    const char *sign;

    if ( v != v )
        v = 0.0;
    v = URANGE( -1e12, v, 1e12 );
    places = URANGE( 0, places, 3 );
    n = llround( v * ( places == 0 ? 1.0 : places == 1 ? 10.0 : places == 2 ? 100.0 : 1000.0 ) );
    sign = n < 0 ? "-" : "";
    if ( n < 0 )
        n = -n;
    switch ( places )
    {
    case 0:
        snprintf( buf, size, "%s%lld", sign, n );
        break;
    case 1:
        whole = n / 10;
        part = n % 10;
        snprintf( buf, size, "%s%lld.%01lld", sign, whole, part );
        break;
    case 2:
        whole = n / 100;
        part = n % 100;
        snprintf( buf, size, "%s%lld.%02lld", sign, whole, part );
        break;
    default:
        whole = n / 1000;
        part = n % 1000;
        snprintf( buf, size, "%s%lld.%03lld", sign, whole, part );
        break;
    }
    return buf;
}

/* =================================================== a piece's numbers */

enum
{
    DS_DICE,            /* weapon: average damage, in tenths */
    DS_HITROLL, DS_DAMROLL, DS_ARMOUR, DS_HP, DS_MANA, DS_MOVE,
    DS_STR, DS_INT, DS_WIS, DS_DEX, DS_CON, DS_SAVES,
    DS_MAX
};

static const char *const ds_label[DS_MAX] =
{
    "Damage", "Hitroll", "Damroll", "Armour", "Hit points", "Mana", "Moves",
    "Strength", "Intelligence", "Wisdom", "Dexterity", "Constitution", "Saves"
};

typedef struct dq_sheet
{
    int  v[DS_MAX];
    int  dice_n, dice_s;
    bool weapon;
} DQ_SHEET;

static void dq_sheet_add( DQ_SHEET *s, const AFFECT_DATA *paf )
{
    for ( ; paf != NULL; paf = paf->next )
        switch ( paf->location )
        {
        case APPLY_HITROLL:  s->v[DS_HITROLL] += paf->modifier; break;
        case APPLY_DAMROLL:  s->v[DS_DAMROLL] += paf->modifier; break;
        case APPLY_AC:       s->v[DS_ARMOUR] -= paf->modifier; break;
        case APPLY_HIT:      s->v[DS_HP] += paf->modifier; break;
        case APPLY_MANA:     s->v[DS_MANA] += paf->modifier; break;
        case APPLY_MOVE:     s->v[DS_MOVE] += paf->modifier; break;
        case APPLY_STR:      s->v[DS_STR] += paf->modifier; break;
        case APPLY_INT:      s->v[DS_INT] += paf->modifier; break;
        case APPLY_WIS:      s->v[DS_WIS] += paf->modifier; break;
        case APPLY_DEX:      s->v[DS_DEX] += paf->modifier; break;
        case APPLY_CON:      s->v[DS_CON] += paf->modifier; break;
        case APPLY_SAVING_PARA: case APPLY_SAVING_ROD: case APPLY_SAVING_PETRI:
        case APPLY_SAVING_BREATH: case APPLY_SAVING_SPELL:
                             s->v[DS_SAVES] += paf->modifier; break;
        default: break;
        }
}

static void dq_sheet( OBJ_DATA *obj, DQ_SHEET *s )
{
    memset( s, 0, sizeof(*s) );
    if ( obj == NULL )
        return;
    dq_sheet_add( s, obj->affected );
    if ( !obj->enchanted && obj->pIndexData != NULL )
        dq_sheet_add( s, obj->pIndexData->affected );
    if ( obj->item_type == ITEM_WEAPON )
    {
        s->weapon = true;
        s->dice_n = obj->value[1];
        s->dice_s = obj->value[2];
        s->v[DS_DICE] = obj->value[1] * ( obj->value[2] + 1 ) * 10 / 2;
    }
    if ( obj->item_type == ITEM_ARMOR )
        s->v[DS_ARMOUR] += ( obj->value[0] + obj->value[1] + obj->value[2]
                           + obj->value[3] ) / 4;
}

/* Saves are better lower; everything else higher. */
static int dq_gain( int stat, int a, int b )
{
    return stat == DS_SAVES ? b - a : a - b;
}

static void dq_value_text( int stat, const DQ_SHEET *s, char *out, size_t size )
{
    if ( stat == DS_DICE )
    {
        if ( !s->weapon )
            snprintf( out, size, "-" );
        else
            snprintf( out, size, "%dd%d %d.%d", s->dice_n, s->dice_s, s->v[DS_DICE] / 10,
                      s->v[DS_DICE] % 10 );
    }
    else
        snprintf( out, size, "%d", s->v[stat] );
}

/* "2" or "2.5": a change, without its sign. */
static void dq_change_text( int stat, int gain, char *out, size_t size )
{
    int g = abs( gain );

    if ( stat == DS_DICE )
        snprintf( out, size, "%d.%d", g / 10, g % 10 );
    else
        snprintf( out, size, "%d", g );
}

/* ============================================================ tooltip */

void dungeon_tooltip( CHAR_DATA *ch, OBJ_DATA *obj )
{
    char buf[MAX_STRING_LENGTH], name[MAX_INPUT_LENGTH], val[64];
    DQ_SHEET s;
    EXTRA_DESCR_DATA *ed;
    int q = dungeon_item_quality( obj ), i;
    DQ_MODE mode;

    if ( ch == NULL || IS_NPC(ch) || obj == NULL || ( q < 0 && !dungeon_gem_object( obj ) ) )
        return;
    mode = dq_mode( ch );
    if ( q < 0 )
    {
        /* A gem: its name, then dungeon_loot.c's lines. */
        dq_name( ch, obj, name, sizeof(name) );
        snprintf( buf, sizeof(buf), mode == DQ_MODE_READER ? "%s.\n\r" : "%s\n\r",
                  mode == DQ_MODE_READER ? obj->short_descr : name );
        send_to_char( buf, ch );
        dloot_card( ch, obj, mode == DQ_MODE_READER );
        return;
    }
    dq_sheet( obj, &s );
    dq_name( ch, obj, name, sizeof(name) );
    if ( mode == DQ_MODE_READER )
        snprintf( buf, sizeof(buf), "%s: a %s %s of item level %d.\n\r", obj->short_descr,
                  dungeon_quality_name( q ), item_type_name( obj ), obj->level );
    else
        snprintf( buf, sizeof(buf), "%s\n\r%s %s, item level %d\n\r", name,
                  dungeon_quality_name( q ), item_type_name( obj ), obj->level );
    send_to_char( buf, ch );
    for ( i = 0; i < DS_MAX; i++ )
    {
        if ( i == DS_DICE )
        {
            if ( !s.weapon )
                continue;
            snprintf( buf, sizeof(buf), mode == DQ_MODE_READER
                      ? "Damage %dd%d, %d.%d on average.\n\r" : "  Damage        %dd%d (average %d.%d)\n\r",
                      s.dice_n, s.dice_s, s.v[DS_DICE] / 10, s.v[DS_DICE] % 10 );
        }
        else if ( s.v[i] == 0 )
            continue;
        else if ( mode == DQ_MODE_READER )
            snprintf( buf, sizeof(buf), "%s %+d.\n\r", ds_label[i], s.v[i] );
        else
        {
            snprintf( val, sizeof(val), "%+d", s.v[i] );
            snprintf( buf, sizeof(buf), "  %-13s %s\n\r", ds_label[i], val );
        }
        send_to_char( buf, ch );
    }
    if ( obj->item_type == ITEM_WEAPON && obj->value[4] != 0 )
    {
        snprintf( buf, sizeof(buf), mode == DQ_MODE_READER ? "Weapon flags: %s.\n\r"
                  : "  Weapon flags  %s\n\r", weapon_bit_name( obj->value[4] ) );
        send_to_char( buf, ch );
    }
    /* Sockets and the stones in them, the legendary power and binding:
       dungeon_loot.c's lines. Then the history, when it is a mark of its
       own (a piece's, keyed with its keywords, LOOK has just shown). */
    dloot_card( ch, obj, mode == DQ_MODE_READER );
    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
        if ( ed->keyword != NULL && !str_cmp( ed->keyword, "provenance" )
        &&   ed->description != NULL )
        {
            snprintf( buf, sizeof(buf), "%s%.400s%s", dq_dim( ch ), ed->description,
                      *dq_dim( ch ) != '\0' ? color_reset_code() : "" );
            send_to_char( buf, ch );
            if ( strchr( ed->description, '\n' ) == NULL )
                send_to_char( "\n\r", ch );
        }
}

/* ============================================================ COMPARE */

static void dq_overall( CHAR_DATA *ch, const GEAR_FIGURES *a, const GEAR_FIGURES *b,
                        double score, double damage, double tough, char *out, size_t size )
{
    char part[160], num[32];
    int armour = b->average_ac - a->average_ac;     /* lower AC is more armour */
    bool reader = dq_mode( ch ) == DQ_MODE_READER, any = false;

    snprintf( out, size, "Overall: " );
    if ( fabs( damage ) >= DQ_EVEN )
    {
        dq_fix( num, sizeof(num), fabs( damage ) * 100.0, 0 );
        if ( reader )
            snprintf( part, sizeof(part), "%s percent %s damage per round", num,
                      damage > 0 ? "more" : "less" );
        else
            snprintf( part, sizeof(part), "%c%s%% damage per round", damage > 0 ? '+' : '-', num );
        toc_strlcat( out, part, size );
        any = true;
    }
    if ( armour != 0 )
    {
        if ( reader )
            snprintf( part, sizeof(part), "%s%d %s armour", any ? ", " : "", abs( armour ),
                      armour > 0 ? "more" : "less" );
        else
            snprintf( part, sizeof(part), "%s%+d armour", any ? ", " : "", armour );
        toc_strlcat( out, part, size );
        any = true;
    }
    if ( fabs( tough ) >= DQ_EVEN )
    {
        dq_fix( num, sizeof(num), fabs( tough ) * 100.0, 0 );
        snprintf( part, sizeof(part), "%s%s%s %s", any ? ", " : "", num,
                  reader ? " percent" : "%", tough > 0 ? "tougher" : "less tough" );
        toc_strlcat( out, part, size );
        any = true;
    }
    if ( !any )
        toc_strlcat( out, "nothing that counts changes", size );
    if ( score > DQ_EVEN )
        snprintf( part, sizeof(part), ": %san upgrade%s.\n\r", reader ? "" : DQ_GOOD,
                  reader ? "" : DQ_OFF );
    else if ( score < -DQ_EVEN )
        snprintf( part, sizeof(part), ": %snot an upgrade%s.\n\r", reader ? "" : DQ_BAD,
                  reader ? "" : DQ_OFF );
    else
        snprintf( part, sizeof(part), ": no real difference.\n\r" );
    toc_strlcat( out, part, size );
}

bool dungeon_compare_show( CHAR_DATA *ch, OBJ_DATA *obj1, OBJ_DATA *obj2,
                           const GEAR_FIGURES *a, const GEAR_FIGURES *b,
                           double score, double damage, double tough,
                           bool usable1, const char *why1 )
{
    char buf[MAX_STRING_LENGTH], name[MAX_INPUT_LENGTH], va[64], vb[64], change[64];
    DQ_SHEET sa, sb;
    DQ_MODE mode;
    int i, q1, q2;

    if ( ch == NULL || IS_NPC(ch) || obj1 == NULL )
        return false;
    mode = dq_mode( ch );
    q1 = dungeon_item_quality( obj1 );
    q2 = obj2 != NULL ? dungeon_item_quality( obj2 ) : -1;
    dq_sheet( obj1, &sa );
    dq_sheet( obj2, &sb );

    /* Who is who. */
    {
        const char *h1 = dloot_has_hidden( obj1 ) ? " (+1 hidden)" : "";
        const char *h2 = obj2 != NULL && dloot_has_hidden( obj2 ) ? " (+1 hidden)" : "";

        dq_name( ch, obj1, name, sizeof(name) );
        if ( mode == DQ_MODE_READER )
            snprintf( buf, sizeof(buf), "A: %s, %s%sitem level %d%s.\n\r", obj1->short_descr,
                      q1 >= 0 ? dungeon_quality_name( q1 ) : "", q1 >= 0 ? ", " : "",
                      obj1->level, h1 );
        else
            snprintf( buf, sizeof(buf), DQ_HI "A)" DQ_OFF " %s%s%s, item level %d%s\n\r", name,
                      mode == DQ_MODE_COLOUR && q1 >= 0 ? " -- " : "",
                      mode == DQ_MODE_COLOUR && q1 >= 0 ? dungeon_quality_name( q1 ) : "",
                      obj1->level, h1 );
        send_to_char( buf, ch );
        if ( obj2 == NULL )
            snprintf( buf, sizeof(buf), mode == DQ_MODE_READER
                      ? "B: nothing; the slot is empty.\n\r"
                      : DQ_HI "B)" DQ_OFF " nothing -- the slot is empty\n\r" );
        else
        {
            dq_name( ch, obj2, name, sizeof(name) );
            if ( mode == DQ_MODE_READER )
                snprintf( buf, sizeof(buf), "B: %s, %s%s%s%s.\n\r", obj2->short_descr,
                          q2 >= 0 ? dungeon_quality_name( q2 ) : "", q2 >= 0 ? ", " : "",
                          obj2->wear_loc != WEAR_NONE ? "which you wear now" : "which you carry",
                          h2 );
            else
                snprintf( buf, sizeof(buf), DQ_HI "B)" DQ_OFF " %s%s%s, item level %d%s%s\n\r",
                          name,
                          mode == DQ_MODE_COLOUR && q2 >= 0 ? " -- " : "",
                          mode == DQ_MODE_COLOUR && q2 >= 0 ? dungeon_quality_name( q2 ) : "",
                          obj2->level, obj2->wear_loc != WEAR_NONE ? " (worn)" : "", h2 );
        }
        send_to_char( buf, ch );
    }
    if ( mode != DQ_MODE_READER )
        send_to_char( "                       " DQ_HI "A" DQ_OFF "            " DQ_HI "B" DQ_OFF
                      "\n\r", ch );

    /* A line a stat either of them has. */
    for ( i = 0; i < DS_MAX; i++ )
    {
        int gain;

        if ( i == DS_DICE ? !sa.weapon && !sb.weapon : sa.v[i] == 0 && sb.v[i] == 0 )
            continue;
        gain = dq_gain( i, sa.v[i], sb.v[i] );
        dq_value_text( i, &sa, va, sizeof(va) );
        dq_value_text( i, &sb, vb, sizeof(vb) );
        dq_change_text( i, gain, change, sizeof(change) );
        if ( mode == DQ_MODE_READER )
        {
            if ( i == DS_DICE )
                snprintf( buf, sizeof(buf), "Average damage %s against %s", va, vb );
            else
                snprintf( buf, sizeof(buf), "%s %s against %s", ds_label[i], va, vb );
            toc_strlcat( buf, gain > 0 ? ", better by " : gain < 0 ? ", worse by " : ", the same",
                         sizeof(buf) );
            if ( gain != 0 )
                toc_strlcat( buf, change, sizeof(buf) );
            toc_strlcat( buf, ".\n\r", sizeof(buf) );
        }
        else if ( gain == 0 )
            snprintf( buf, sizeof(buf), "%s  %-13s %12s %12s   same%s\n\r", dq_dim( ch ),
                      ds_label[i], va, vb, *dq_dim( ch ) != '\0' ? DQ_OFF : "" );
        else if ( mode == DQ_MODE_COLOUR )
            snprintf( buf, sizeof(buf), "  %-13s %12s %12s   %s%c%s" DQ_OFF "\n\r", ds_label[i],
                      va, vb, gain > 0 ? DQ_GOOD : DQ_BAD, gain > 0 ? '+' : '-', change );
        else
            snprintf( buf, sizeof(buf), "  %-13s %12s %12s   %c%s %s\n\r", ds_label[i], va, vb,
                      gain > 0 ? '+' : '-', change, gain > 0 ? "better" : "worse" );
        send_to_char( buf, ch );
    }

    /* Item sets: A's set, and B's when it is another's (dungeon_sets.c). */
    dungeon_set_card( ch, obj1, mode == DQ_MODE_READER );
    if ( obj2 != NULL && dungeon_set_of( obj2 ) != dungeon_set_of( obj1 ) )
        dungeon_set_card( ch, obj2, mode == DQ_MODE_READER );
    dq_overall( ch, a, b, score, damage, tough, buf, sizeof(buf) );
    send_to_char( buf, ch );
    if ( !usable1 )
    {
        snprintf( buf, sizeof(buf), "%sYou cannot wear A yet%s (%s).\n\r",
                  mode == DQ_MODE_READER ? "" : DQ_BAD, mode == DQ_MODE_READER ? "" : DQ_OFF,
                  why1 != NULL && why1[0] != '\0' ? why1 : "not now" );
        send_to_char( buf, ch );
    }
    return true;
}

/* The verdict line: for a dungeon piece (any false) as it lands or is
   picked up; for any wearable carried item on the identify card. */
static void dq_verdict( CHAR_DATA *ch, OBJ_DATA *obj, bool any )
{
    GEAR_FIGURES a, b;
    OBJ_DATA *worn = NULL;
    double score, damage, tough, measure;
    char buf[MAX_STRING_LENGTH], name[MAX_INPUT_LENGTH], num[32];
    const char *what;
    bool usable, reader;

    /* Carried, or a personal drop found for them that has just landed
       (dungeon_loot.c's dungeon_drop). */
    if ( ch == NULL || IS_NPC(ch) || obj == NULL
    ||   ( !any && dungeon_item_quality( obj ) < 0 )
    ||   ( any && obj->wear_loc != WEAR_NONE )
    ||   ( !any && obj->carried_by != ch
        && ( obj->owner == NULL || ch->name == NULL || str_cmp( obj->owner, ch->name ) ) )
    ||   !gear_compare_figures( ch, obj, &worn, &a, &b, &score, &damage, &tough, &usable )
    ||   !usable )
        return;
    reader = dq_mode( ch ) == DQ_MODE_READER;
    /* The measure that moved most says it. */
    if ( fabs( damage ) >= DQ_EVEN && ( fabs( damage ) >= fabs( tough ) || fabs( tough ) < DQ_EVEN ) )
    {
        measure = damage;
        what = "damage per round";
    }
    else
    {
        measure = tough;
        what = "toughness";
    }
    dq_fix( num, sizeof(num), fabs( measure ) * 100.0, 0 );
    if ( worn != NULL )
        dq_name( ch, worn, name, sizeof(name) );
    else
        snprintf( name, sizeof(name), "an empty slot" );
    {
        const char *hid = dloot_has_hidden( obj ) ? " (+1 hidden)" : "";

        if ( score > DQ_EVEN )
            snprintf( buf, sizeof(buf), "%sUpgrade:%s %c%s%s %s over %s%s.\n\r",
                      reader ? "" : DQ_GOOD, reader ? "" : DQ_OFF, measure >= 0 ? '+' : '-', num,
                      reader ? " percent" : "%", what, name, hid );
        else if ( score < -DQ_EVEN )
            snprintf( buf, sizeof(buf), "%sNot an upgrade:%s %c%s%s %s over %s%s.\n\r",
                      reader ? "" : DQ_BAD, reader ? "" : DQ_OFF, measure >= 0 ? '+' : '-', num,
                      reader ? " percent" : "%", what, name, hid );
        else
            snprintf( buf, sizeof(buf), "About the same as %s%s.\n\r", name, hid );
    }
    send_to_char( buf, ch );
}

void dungeon_upgrade_line( CHAR_DATA *ch, OBJ_DATA *obj )
{
    dq_verdict( ch, obj, false );
}

/* ====================================================== the identify card */

/*
 * Foresight (owner, Dec 8, 2026: "when you know identify as a spell you
 * will see upgrades before picking them up or looting them"): a character
 * who knows IDENTIFY sees "(Upgrade)" on an item in a list -- the floor, a
 * corpse, a container, their pack -- that COMPARE would call an upgrade
 * they can use now. Only items that go in a slot are measured.
 */
/* Gear to measure: armour, weapons, lights, clothing and jewellery, or
   anything else worn in a slot of its own (a scroll held is not). */
static bool ic_gear( const OBJ_DATA *obj )
{
    switch ( obj->item_type )
    {
    case ITEM_ARMOR: case ITEM_WEAPON: case ITEM_LIGHT: case ITEM_CLOTHING: case ITEM_TREASURE:
        return true;
    default:
        return ( obj->wear_flags & ~( ITEM_TAKE | ITEM_HOLD ) ) != 0;
    }
}

bool identify_upgrade( CHAR_DATA *ch, OBJ_DATA *obj )
{
    static int sn = -2;
    GEAR_FIGURES a, b;
    OBJ_DATA *worn = NULL;
    double score, damage, tough;
    bool usable = false;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || obj == NULL
    ||   obj->wear_loc != WEAR_NONE
    ||   !ic_gear( obj ) )
        return false;
    if ( sn == -2 )
        sn = skill_lookup( "identify" );
    if ( sn < 0 || get_skill( ch, sn ) <= 0 )
        return false;
    return gear_compare_figures( ch, obj, &worn, &a, &b, &score, &damage, &tough, &usable )
        && usable && score > DQ_EVEN;
}

bool gear_item_is_upgrade( CHAR_DATA *ch, OBJ_DATA *obj, double *score_out )
{
    GEAR_FIGURES a, b;
    OBJ_DATA *worn = NULL;
    double score, damage, tough;
    bool usable = false;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || obj == NULL
    ||   obj->wear_loc != WEAR_NONE
    ||   !ic_gear( obj ) )
        return false;
    if ( !gear_compare_figures( ch, obj, &worn, &a, &b, &score, &damage, &tough, &usable )
    ||   !usable )
        return false;
    if ( score > DQ_EVEN )
    {
        if ( score_out != NULL )
            *score_out = score;
        return true;
    }
    if ( fabs( score ) <= DQ_EVEN )
    {
        int q_new  = dungeon_item_quality( obj );
        int q_worn = worn != NULL ? dungeon_item_quality( worn ) : -1;
        if ( q_new > q_worn )
        {
            if ( score_out != NULL )
                *score_out = score + 1e-4 * ( q_new - q_worn );
            return true;
        }
    }
    return false;
}

/*
 * IDENTIFY's card (Dec 8, 2026; owner: "display like a World of Warcraft or
 * Diablo identify"): any item as a tooltip -- its name in its quality's
 * colour (a world item with bonuses in the magic colour), what it is and
 * where it goes, its numbers, its bonuses summed a stat a line (gains in
 * BETTER, losses in WORSE), what it does when used, what it asks of the
 * wearer (unmet in WORSE), then weight, worth and flags dimmed, the
 * verdict against what is worn, and a piece's history. Colour off: the
 * same card, the quality as a tag. SCREENREADER: no rules, plain lines.
 */
#define IC_WIDTH    44
#define IC_LOCS     ( APPLY_LCK + 1 )

static void ic_rule( CHAR_DATA *ch )
{
    char buf[128];
    int i;

    if ( dq_mode( ch ) == DQ_MODE_READER )
        return;
    for ( i = 0; i < IC_WIDTH && i < (int) sizeof(buf) - 1; i++ )
        buf[i] = '-';
    buf[i] = '\0';
    if ( dq_mode( ch ) == DQ_MODE_COLOUR )
    {
        char line[192];

        snprintf( line, sizeof(line), "%s%s%s\n\r", dq_dim( ch ), buf, color_reset_code() );
        send_to_char( line, ch );
    }
    else
    {
        toc_strlcat( buf, "\n\r", sizeof(buf) );
        send_to_char( buf, ch );
    }
}

/* A line in the dim of weight and worth (plain text without colour).
   Sent in pieces: text may be a whole MAX_STRING_LENGTH line. */
static void ic_dim_line( CHAR_DATA *ch, const char *text )
{
    send_to_char( dq_dim( ch ), ch );
    send_to_char( text, ch );
    if ( *dq_dim( ch ) != '\0' )
        send_to_char( color_reset_code(), ch );
    send_to_char( "\n\r", ch );
}

/* good: true a gain (BETTER), false a loss (WORSE); a screen reader hears
   the words alone. */
static void ic_mark_line( CHAR_DATA *ch, bool good, const char *text )
{
    bool reader = dq_mode( ch ) == DQ_MODE_READER;

    send_to_char( reader ? "" : good ? DQ_GOOD : DQ_BAD, ch );
    send_to_char( text, ch );
    send_to_char( reader ? ".\n\r" : DQ_OFF "\n\r", ch );
}

static void ic_line( CHAR_DATA *ch, const char *text )
{
    send_to_char( text, ch );
    send_to_char( dq_mode( ch ) == DQ_MODE_READER ? ".\n\r" : "\n\r", ch );
}

static const char *ic_slot( const OBJ_DATA *obj )
{
    static const struct { long bit; const char *word; } slot[] =
    {
        { ITEM_WIELD, "Main hand" }, { ITEM_WEAR_SHIELD, "Off hand" }, { ITEM_HOLD, "Held" },
        { ITEM_WEAR_HEAD, "Head" }, { ITEM_WEAR_NECK, "Neck" }, { ITEM_WEAR_ABOUT, "About body" },
        { ITEM_WEAR_BODY, "Body" }, { ITEM_WEAR_ARMS, "Arms" }, { ITEM_WEAR_WRIST, "Wrist" },
        { ITEM_WEAR_HANDS, "Hands" }, { ITEM_WEAR_FINGER, "Finger" },
        { ITEM_WEAR_WAIST, "Waist" }, { ITEM_WEAR_LEGS, "Legs" }, { ITEM_WEAR_FEET, "Feet" },
    };
    size_t i;

    if ( obj->item_type == ITEM_LIGHT )
        return "Light";
    for ( i = 0; i < sizeof(slot) / sizeof(slot[0]); i++ )
        if ( IS_SET( obj->wear_flags, slot[i].bit ) )
            return slot[i].word;
    return "";
}

static const char *ic_weapon_word( int kind )
{
    switch ( kind )
    {
    case WEAPON_SWORD:   return "Sword";
    case WEAPON_DAGGER:  return "Dagger";
    case WEAPON_SPEAR:   return "Spear";
    case WEAPON_MACE:    return "Mace";
    case WEAPON_AXE:     return "Axe";
    case WEAPON_FLAIL:   return "Flail";
    case WEAPON_WHIP:    return "Whip";
    case WEAPON_POLEARM: return "Polearm";
    case WEAPON_BOW:     return "Bow";
    default:             return "Exotic weapon";
    }
}

/* What a bonus is called, in the card's order. */
static const struct { int loc; const char *label; } ic_order[] =
{
    { APPLY_STR, "Strength" }, { APPLY_DEX, "Dexterity" }, { APPLY_CON, "Constitution" },
    { APPLY_INT, "Intelligence" }, { APPLY_WIS, "Wisdom" }, { APPLY_LCK, "Luck" },
    { APPLY_HIT, "Hit points" }, { APPLY_MANA, "Mana" }, { APPLY_MOVE, "Moves" },
    { APPLY_HITROLL, "Hitroll" }, { APPLY_DAMROLL, "Damroll" }, { APPLY_AC, "Armour" },
    { APPLY_SAVING_SPELL, "Saves vs spells" }, { APPLY_SAVING_BREATH, "Saves vs breath" },
    { APPLY_SAVING_PETRI, "Saves vs petrification" }, { APPLY_SAVING_ROD, "Saves vs rods" },
    { APPLY_SAVING_PARA, "Saves vs paralysis" },
};

typedef struct ic_sums
{
    long sum[IC_LOCS];
    long other_loc[16];
    long other_mod[16];
    int  others;
    long grants, immune;
} IC_SUMS;

static void ic_add( IC_SUMS *t, const AFFECT_DATA *paf )
{
    for ( ; paf != NULL; paf = paf->next )
    {
        if ( paf->bitvector != 0 )
            t->grants |= (long) paf->bitvector;
        if ( paf->location == APPLY_NONE || paf->modifier == 0 )
            continue;
        if ( paf->location == APPLY_IMMUNITY )
            t->immune |= (long) paf->modifier;
        else if ( paf->location > 0 && paf->location < IC_LOCS )
            t->sum[paf->location] += paf->modifier;
        else if ( t->others < 16 )
        {
            t->other_loc[t->others] = paf->location;
            t->other_mod[t->others++] = paf->modifier;
        }
    }
}

static void ic_bonus( CHAR_DATA *ch, const char *label, int loc, long mod )
{
    char buf[MAX_INPUT_LENGTH];
    bool lower_better = loc == APPLY_AC || ( loc >= APPLY_SAVING_PARA && loc <= APPLY_SAVING_SPELL );
    /* Armour reads as a gain: AC -10 is "+10 Armour". */
    long shown = loc == APPLY_AC ? -mod : mod;
    bool good = lower_better && loc != APPLY_AC ? mod < 0 : shown > 0;

    snprintf( buf, sizeof(buf), "%+ld %s", shown, label );
    ic_mark_line( ch, good, buf );
}

void identify_card( CHAR_DATA *ch, OBJ_DATA *obj )
{
    char buf[MAX_STRING_LENGTH], name[MAX_INPUT_LENGTH], left[MAX_INPUT_LENGTH];
    char type[64], price[MAX_INPUT_LENGTH];
    const char *slot;
    IC_SUMS t;
    EXTRA_DESCR_DATA *ed;
    int q, i;
    bool reader, bonuses;
    DQ_MODE mode;

    if ( ch == NULL || obj == NULL )
        return;
    mode = dq_mode( ch );
    reader = mode == DQ_MODE_READER;
    q = dungeon_item_quality( obj );

    memset( &t, 0, sizeof(t) );
    if ( !obj->enchanted && obj->pIndexData != NULL )
        ic_add( &t, obj->pIndexData->affected );
    ic_add( &t, obj->affected );
    bonuses = t.others > 0 || t.grants != 0 || t.immune != 0;
    for ( i = 1; i < IC_LOCS; i++ )
        if ( t.sum[i] != 0 )
            bonuses = true;

    /* The name. */
    ic_rule( ch );
    if ( q >= 0 )
        dq_name( ch, obj, name, sizeof(name) );
    else if ( mode == DQ_MODE_COLOUR )
        snprintf( name, sizeof(name), "%s%s%s", dq_colour( ch, bonuses ? 2 : 1 ),
                  obj->short_descr, color_reset_code() );
    else
        snprintf( name, sizeof(name), "%s", obj->short_descr );
    snprintf( buf, sizeof(buf), "%s%s\n\r", reader ? obj->short_descr : name, reader ? "." : "" );
    send_to_char( buf, ch );

    /* What it is, and where it goes. */
    if ( obj->item_type == ITEM_WEAPON )
        snprintf( type, sizeof(type), "%s", ic_weapon_word( obj->value[0] ) );
    else
    {
        snprintf( type, sizeof(type), "%s", item_type_name( obj ) );
        type[0] = (char) UPPER( type[0] );
    }
    if ( q >= 0 )
        snprintf( left, sizeof(left), "%s %s", dungeon_quality_name( q ), type );
    else
        snprintf( left, sizeof(left), "%s", type );
    slot = ic_slot( obj );
    if ( reader )
    {
        char where[64];

        snprintf( where, sizeof(where), "%s", slot );
        where[0] = (char) LOWER( where[0] );
        snprintf( buf, sizeof(buf), "%s%s%s, item level %d.\n\r", left,
                  *slot ? ", worn on the " : "", where, obj->level );
    }
    else
    {
        int pad = IC_WIDTH - (int) strlen( left ) - (int) strlen( slot );

        pad = URANGE( 1, pad, IC_WIDTH );
        snprintf( buf, sizeof(buf), "%s%*s%s\n\rItem level %d\n\r", left, pad, "",
                  slot, obj->level );
    }
    send_to_char( buf, ch );

    /* Its numbers. */
    switch ( obj->item_type )
    {
    case ITEM_WEAPON:
    {
        int dt = obj->value[3];

        snprintf( buf, sizeof(buf), "%dd%d damage (%d.%d average), %s", obj->value[1],
                  obj->value[2], obj->value[1] * ( obj->value[2] + 1 ) / 2,
                  obj->value[1] * ( obj->value[2] + 1 ) % 2 ? 5 : 0,
                  dt >= 0 && dt < MAX_DAMAGE_MESSAGE ? attack_table[dt].name : "hit" );
        ic_line( ch, buf );
        if ( obj->value[4] != 0 )
        {
            snprintf( buf, sizeof(buf), "Weapon: %s", weapon_bit_name( obj->value[4] ) );
            ic_mark_line( ch, true, buf );
        }
        break;
    }
    case ITEM_ARMOR:
        snprintf( buf, sizeof(buf), "Armour %d pierce, %d bash, %d slash, %d magic",
                  obj->value[0], obj->value[1], obj->value[2], obj->value[3] );
        ic_line( ch, buf );
        break;
    default:
        break;
    }

    /* Its bonuses, a stat a line. */
    for ( i = 0; i < (int) ( sizeof(ic_order) / sizeof(ic_order[0]) ); i++ )
        if ( t.sum[ic_order[i].loc] != 0 )
            ic_bonus( ch, ic_order[i].label, ic_order[i].loc, t.sum[ic_order[i].loc] );
    for ( i = 1; i < IC_LOCS; i++ )
    {
        int k;
        bool listed = false;

        for ( k = 0; k < (int) ( sizeof(ic_order) / sizeof(ic_order[0]) ); k++ )
            if ( ic_order[k].loc == i )
                listed = true;
        if ( !listed && t.sum[i] != 0 )
            ic_bonus( ch, affect_loc_name( i ), i, t.sum[i] );
    }
    for ( i = 0; i < t.others; i++ )
        ic_bonus( ch, affect_loc_name( (int) t.other_loc[i] ), (int) t.other_loc[i],
                  t.other_mod[i] );
    if ( t.grants != 0 )
    {
        snprintf( buf, sizeof(buf), "Equip: %s", affect_bit_name( t.grants ) );
        ic_mark_line( ch, true, buf );
    }
    if ( t.immune != 0 )
    {
        snprintf( buf, sizeof(buf), "Equip: immune to %s", imm_bit_name( t.immune ) );
        ic_mark_line( ch, true, buf );
    }

    /* Sockets, the legendary power, binding, a hidden power: the piece's. */
    if ( q >= 0 || dungeon_gem_object( obj ) )
        dloot_card( ch, obj, reader );

    /* What it does when used. */
    switch ( obj->item_type )
    {
    case ITEM_SCROLL:
    case ITEM_POTION:
    case ITEM_PILL:
    {
        char spells[MAX_INPUT_LENGTH];

        spells[0] = '\0';
        for ( i = 1; i <= 3; i++ )
            if ( obj->value[i] > 0 && obj->value[i] < MAX_SKILL
            &&   skill_table[obj->value[i]].name != NULL )
            {
                if ( spells[0] != '\0' )
                    toc_strlcat( spells, ", ", sizeof(spells) );
                toc_strlcat( spells, skill_table[obj->value[i]].name, sizeof(spells) );
            }
        snprintf( buf, sizeof(buf), "Use: %s %s at level %d",
                  obj->item_type == ITEM_SCROLL ? "recite for" : obj->item_type == ITEM_POTION
                  ? "quaff for" : "eat for", spells[0] ? spells : "nothing", obj->value[0] );
        ic_mark_line( ch, true, buf );
        break;
    }
    case ITEM_WAND:
    case ITEM_STAFF:
        if ( hp_wand_is_prize( obj ) )
        {
            int wand_left = hp_wand_cooldown_left( obj );

            if ( wand_left > 0 )
                snprintf( buf, sizeof(buf), "Never runs dry; ready again in %d minute%s",
                          ( wand_left + 59 ) / 60, ( wand_left + 59 ) / 60 == 1 ? "" : "s" );
            else
                snprintf( buf, sizeof(buf), "Never runs dry; ready to use" );
            ic_mark_line( ch, true, buf );
            break;
        }
        snprintf( buf, sizeof(buf), "Use: %s at level %d, %d of %d charges",
                  obj->value[3] > 0 && obj->value[3] < MAX_SKILL && skill_table[obj->value[3]].name
                  ? skill_table[obj->value[3]].name : "nothing", obj->value[0], obj->value[2],
                  obj->value[1] );
        ic_mark_line( ch, true, buf );
        break;
    case ITEM_LIGHT:
        if ( obj->value[2] < 0 || obj->value[2] >= 999 )
            snprintf( buf, sizeof(buf), "Burns for ever" );
        else
            snprintf( buf, sizeof(buf), "Burns for %d more hour%s", obj->value[2],
                      obj->value[2] == 1 ? "" : "s" );
        ic_line( ch, buf );
        break;
    case ITEM_CONTAINER:
        if ( obj_is_extension_bag( obj ) )
            snprintf( buf, sizeof(buf),
                "Undetectable Extension Charm: weightless contents, holds up to %d items (%d inside)",
                EXTENSION_BAG_MAX_ITEMS, obj_contained_count( obj ) );
        else
            snprintf( buf, sizeof(buf), "Holds %d pounds, %d at most a piece", obj->value[0],
                      obj->value[3] );
        ic_line( ch, buf );
        break;
    case ITEM_DRINK_CON:
        snprintf( buf, sizeof(buf), "Holds %d of %d drinks of %s", obj->value[1], obj->value[0],
                  obj->value[2] >= 0 && obj->value[2] < LIQ_MAX
                  ? liq_table[obj->value[2]].liq_name : "something" );
        ic_line( ch, buf );
        break;
    case ITEM_FOOD:
        snprintf( buf, sizeof(buf), "Fills you for %d hour%s%s", obj->value[0],
                  obj->value[0] == 1 ? "" : "s", obj->value[3] != 0 ? ", but it is poisoned" : "" );
        ic_line( ch, buf );
        break;
    default:
        break;
    }

    /* What it asks of its wearer. */
    if ( obj->level > 0 )
    {
        snprintf( buf, sizeof(buf), "Requires level %d", obj->level );
        if ( !IS_IMMORTAL( ch ) && ch->level < obj->level )
            ic_mark_line( ch, false, buf );
        else
            ic_line( ch, buf );
    }
    if ( alignment_obj_requirement( obj )[0] != '\0' )
    {
        snprintf( buf, sizeof(buf), "Worn only by %s", alignment_obj_requirement( obj ) );
        ic_line( ch, buf );
    }

    /* Weight, worth, flags. */
    format_price( obj->cost, price, sizeof(price) );
    snprintf( buf, sizeof(buf), "Weight %d, worth %s%s", obj->weight, price, reader ? "." : "" );
    ic_dim_line( ch, buf );
    if ( obj->extra_flags != 0 )
    {
        const char *flags = extra_bit_name( obj->extra_flags );

        while ( *flags == ' ' )
            flags++;
        snprintf( buf, sizeof(buf), "Flags: %s%s", flags, reader ? "." : "" );
        ic_dim_line( ch, buf );
    }

    /* Against what is worn, and the piece's history. */
    if ( ic_gear( obj ) )
        dq_verdict( ch, obj, true );
    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
        if ( ed->keyword != NULL && !str_cmp( ed->keyword, "provenance" )
        &&   ed->description != NULL )
        {
            snprintf( buf, sizeof(buf), "%s%.400s%s", dq_dim( ch ), ed->description,
                      *dq_dim( ch ) != '\0' ? color_reset_code() : "" );
            send_to_char( buf, ch );
            if ( strchr( ed->description, '\n' ) == NULL )
                send_to_char( "\n\r", ch );
        }
    ic_rule( ch );
}

/* ====================================================== gear scaling */

/* The Gear Finder's slots, by the order WEAR puts a piece (server.py,
   GEAR_WEAR_ORDER); the light by type. */
enum
{
    DG_LIGHT, DG_FINGER, DG_NECK, DG_BODY, DG_HEAD, DG_LEGS, DG_FEET, DG_HANDS,
    DG_ARMS, DG_ABOUT, DG_WAIST, DG_WRIST, DG_SHIELD, DG_WIELD, DG_HOLD,
    DG_MAX
};

static const char *const dg_name[DG_MAX] =
{
    "light", "finger", "neck", "body", "head", "legs", "feet", "hands", "arms", "about",
    "waist", "wrist", "shield", "wield", "hold"
};

#define DG_LEVELS   ( LEVEL_HERO + 9 )       /* 0..59 */

typedef struct dg_weights
{
    double hitroll, damroll, str, dex, con, intel, wis, hp, mana, saves;
    double armour, dice;        /* weights.all: armour 1, weapon_dice 0.5x_damroll */
    bool   known;
} DG_WEIGHTS;

static DG_WEIGHTS dg_weights[MAX_CLASS];
static double dg_median[MAX_CLASS][DG_MAX][DG_LEVELS];
static double dg_best[MAX_CLASS][DG_MAX][DG_LEVELS];
static int    dg_median_vnum[MAX_CLASS][DG_MAX][DG_LEVELS];
static int    dg_best_vnum[MAX_CLASS][DG_MAX][DG_LEVELS];
static uint32_t dg_built_hash;
static bool   dg_built;

static void dg_ready( void );

/* The slot a piece goes in, as the Gear Finder counts it, or -1. */
static int dg_group_of( int item_type, int wear_flags )
{
    static const struct { int flag; int group; } order[] =
    {
        { ITEM_WEAR_FINGER, DG_FINGER }, { ITEM_WEAR_NECK, DG_NECK },
        { ITEM_WEAR_BODY, DG_BODY }, { ITEM_WEAR_HEAD, DG_HEAD },
        { ITEM_WEAR_LEGS, DG_LEGS }, { ITEM_WEAR_FEET, DG_FEET },
        { ITEM_WEAR_HANDS, DG_HANDS }, { ITEM_WEAR_ARMS, DG_ARMS },
        { ITEM_WEAR_ABOUT, DG_ABOUT }, { ITEM_WEAR_WAIST, DG_WAIST },
        { ITEM_WEAR_WRIST, DG_WRIST }, { ITEM_WEAR_SHIELD, DG_SHIELD },
        { ITEM_WIELD, DG_WIELD }, { ITEM_HOLD, DG_HOLD },
    };
    size_t i;

    if ( item_type == ITEM_LIGHT )
        return DG_LIGHT;
    for ( i = 0; i < sizeof(order) / sizeof(order[0]); i++ )
        if ( IS_SET( wear_flags, order[i].flag ) )
        {
            /* Only weapons are wielded, and a weapon goes nowhere else. */
            if ( ( order[i].group == DG_WIELD ) != ( item_type == ITEM_WEAPON ) )
                return -1;
            return order[i].group;
        }
    return -1;
}

static int dg_group_of_wear( int wear_loc, const OBJ_DATA *obj )
{
    switch ( wear_loc )
    {
    case WEAR_LIGHT:    return DG_LIGHT;
    case WEAR_FINGER_L: case WEAR_FINGER_R: return DG_FINGER;
    case WEAR_NECK_1:   case WEAR_NECK_2:   return DG_NECK;
    case WEAR_BODY:     return DG_BODY;
    case WEAR_HEAD:     return DG_HEAD;
    case WEAR_LEGS:     return DG_LEGS;
    case WEAR_FEET:     return DG_FEET;
    case WEAR_HANDS:    return DG_HANDS;
    case WEAR_ARMS:     return DG_ARMS;
    /* A second weapon held there (SECONDARY) is weighed as a weapon. */
    case WEAR_SHIELD:   return obj != NULL && obj->item_type == ITEM_WEAPON ? DG_WIELD : DG_SHIELD;
    case WEAR_ABOUT:    return DG_ABOUT;
    case WEAR_WAIST:    return DG_WAIST;
    case WEAR_WRIST_L:  case WEAR_WRIST_R:  return DG_WRIST;
    case WEAR_WIELD:    return DG_WIELD;
    case WEAR_HOLD:     return DG_HOLD;
    default:            return -1;
    }
}

/* How many of a group one wears. */
static int dg_count( int group )
{
    return group == DG_FINGER || group == DG_NECK || group == DG_WRIST ? 2 : 1;
}

/* Monks fight with their fists: no weapon in their marks or their score
   (section 5: never a weapon for a monk). */
static bool dg_skipped( int cls, int group )
{
    return cls == CLASS_MONK && group == DG_WIELD;
}

/* The weights rows of the tuning in force (tuning.dat mirrors
   CLASS_WEIGHTS; a test holds them equal). */
static void dg_read_weights( void )
{
    const DTUNE_TABLE *t = dungeon_tuning_table();
    const DTUNE_ROW *all;
    double armour = 1.0, dice = 0.5;
    int c, k;

    memset( dg_weights, 0, sizeof(dg_weights) );
    if ( t == NULL )
        return;
    if ( ( all = dtune_find( t, "weights.all" ) ) != NULL )
        for ( k = 0; k + 1 < all->ntok; k += 2 )
        {
            if ( !strcmp( all->tok[k], "armour" ) )
                armour = atof( all->tok[k + 1] );
            else if ( !strcmp( all->tok[k], "weapon_dice" ) )
                dice = atof( all->tok[k + 1] );       /* "0.5x_damroll" */
        }
    for ( c = 0; c < MAX_CLASS; c++ )
    {
        char key[DTUNE_TOKEN];
        const DTUNE_ROW *r;
        DG_WEIGHTS *w = &dg_weights[c];

        snprintf( key, sizeof(key), "weights.%.20s", class_table[c].name );
        if ( ( r = dtune_find( t, key ) ) == NULL )
            continue;
        w->known = true;
        w->armour = armour;
        w->dice = dice;
        for ( k = 0; k + 1 < r->ntok; k += 2 )
        {
            double v = atof( r->tok[k + 1] );
            const char *n = r->tok[k];

            if ( !strcmp( n, "hitroll" ) )      w->hitroll = v;
            else if ( !strcmp( n, "damroll" ) ) w->damroll = v;
            else if ( !strcmp( n, "str" ) )     w->str = v;
            else if ( !strcmp( n, "dex" ) )     w->dex = v;
            else if ( !strcmp( n, "con" ) )     w->con = v;
            else if ( !strcmp( n, "int" ) )     w->intel = v;
            else if ( !strcmp( n, "wis" ) )     w->wis = v;
            else if ( !strcmp( n, "hp" ) )      w->hp = v;
            else if ( !strcmp( n, "mana" ) )    w->mana = v;
            else if ( !strcmp( n, "saves" ) )   w->saves = v;
        }
    }
}

static double dg_affects( const AFFECT_DATA *paf, const DG_WEIGHTS *w )
{
    double score = 0.0;

    for ( ; paf != NULL; paf = paf->next )
    {
        switch ( paf->location )
        {
        case APPLY_HITROLL: score += paf->modifier * w->hitroll; break;
        case APPLY_DAMROLL: score += paf->modifier * w->damroll; break;
        case APPLY_STR:     score += paf->modifier * w->str; break;
        case APPLY_DEX:     score += paf->modifier * w->dex; break;
        case APPLY_CON:     score += paf->modifier * w->con; break;
        case APPLY_INT:     score += paf->modifier * w->intel; break;
        case APPLY_WIS:     score += paf->modifier * w->wis; break;
        case APPLY_HIT:     score += paf->modifier * w->hp; break;
        case APPLY_MANA:    score += paf->modifier * w->mana; break;
        /* A save is better the lower it goes. */
        case APPLY_SAVING_PARA: case APPLY_SAVING_ROD: case APPLY_SAVING_PETRI:
        case APPLY_SAVING_BREATH: case APPLY_SAVING_SPELL:
                            score -= paf->modifier * w->saves; break;
        case APPLY_AC:      score -= paf->modifier * w->armour; break;
        default: break;
        }
        /* What the piece grants while worn: haste is a swing a round,
           sanctuary half of every blow (gear_item_score). */
        if ( IS_SET( paf->bitvector, AFF_HASTE ) )
            score += w->damroll * 10.0;
        if ( IS_SET( paf->bitvector, AFF_SANCTUARY ) )
            score += w->hp * 200.0;
    }
    return score;
}

/* gear_item_score (webadmin/server.py), in C. */
static double dg_score( int item_type, const int *value, const AFFECT_DATA *own,
                        const AFFECT_DATA *proto, int group, const DG_WEIGHTS *w )
{
    double score = dg_affects( own, w ) + dg_affects( proto, w );

    if ( item_type == ITEM_WEAPON )
        score += value[1] * ( value[2] + 1 ) / 2.0 * w->damroll * w->dice;
    if ( item_type == ITEM_ARMOR )
    {
        int times = group == DG_BODY ? 3 : group == DG_HEAD || group == DG_LEGS
                  || group == DG_ABOUT ? 2 : 1;

        score += ( value[0] + value[1] + value[2] + value[3] ) / 4.0 * times;
    }
    return score;
}

double dungeon_item_score( OBJ_DATA *obj, int cls )
{
    int group;

    if ( obj == NULL || cls < 0 || cls >= MAX_CLASS )
        return 0.0;
    dg_ready();
    if ( !dg_weights[cls].known )
        return 0.0;
    group = obj->wear_loc != WEAR_NONE ? dg_group_of_wear( obj->wear_loc, obj )
          : dg_group_of( obj->item_type, obj->wear_flags );
    return dg_score( obj->item_type, obj->value, obj->affected,
                     obj->enchanted || obj->pIndexData == NULL ? NULL : obj->pIndexData->affected,
                     group, &dg_weights[cls] );
}

static double dg_index_score( OBJ_INDEX_DATA *p, int cls )
{
    return dg_score( p->item_type, p->value, p->affected, NULL,
                     dg_group_of( p->item_type, p->wear_flags ), &dg_weights[cls] );
}

typedef struct dg_piece
{
    int    level, vnum;
    double score;
} DG_PIECE;

static int dg_piece_cmp( const void *x, const void *y )
{
    const DG_PIECE *a = x, *b = y;

    if ( a->score != b->score )
        return a->score < b->score ? -1 : 1;
    return a->vnum - b->vnum;
}

/* The marks' tables back to empty: what a failed build leaves. */
static void dg_clear_marks( void )
{
    memset( dg_median, 0, sizeof(dg_median) );
    memset( dg_best, 0, sizeof(dg_best) );
    memset( dg_median_vnum, 0, sizeof(dg_median_vnum) );
    memset( dg_best_vnum, 0, sizeof(dg_best_vnum) );
}

/* Every allocation the build makes, so a test can refuse one:
   TOC_DUNGEON_ALLOC_FAIL=N (tests only -- tests/test_dungeon_marks_alloc.py
   holds that nothing that starts the game sets it) refuses the Nth since
   boot, once. Read the first time. */
static void *dg_alloc( void *old, size_t size, int had )
{
    static int fail_at = -1, count;

    if ( fail_at < 0 )
    {
        const char *knob = getenv( "TOC_DUNGEON_ALLOC_FAIL" );

        if ( knob == NULL || !parse_int( knob, 1, INT_MAX, &fail_at ) )
            fail_at = 0;
        else
            bug( "dg_alloc: WARNING: TOC_DUNGEON_ALLOC_FAIL is set (tests only): "
                 "the gear marks' allocation %d will be refused", fail_at );
    }
    if ( count < INT_MAX && ++count == fail_at )
    {
        if ( had < 0 )
            bug( "dg_alloc: refused (TOC_DUNGEON_ALLOC_FAIL): the window", 0 );
        else
            bug( "dg_alloc: refused (TOC_DUNGEON_ALLOC_FAIL), growing from %d pieces", had );
        return NULL;
    }
    return realloc( old, size );
}

/* The marks for every class, slot and level, from the world's gear. A
   failed allocation leaves no marks and the cache unbuilt, so the next
   use builds again (gear scaling reads 0 meanwhile: no scaling). */
static void dg_build( void )
{
    DG_PIECE *pieces[DG_MAX], *window;
    int npieces[DG_MAX], cap[DG_MAX];
    int c, g, level, iHash;
    const DTUNE_TABLE *t = dungeon_tuning_table();

    dg_read_weights();
    dg_clear_marks();
    dg_built = false;
    for ( g = 0; g < DG_MAX; g++ )
    {
        pieces[g] = NULL;
        npieces[g] = cap[g] = 0;
    }
    window = dg_alloc( NULL, sizeof(DG_PIECE) * 4096, -1 );
    if ( window == NULL )
    {
        bug( "dg_build: out of memory for the window; no gear marks until the next use", 0 );
        return;
    }
    for ( c = 0; c < MAX_CLASS; c++ )
    {
        if ( !dg_weights[c].known )
            continue;
        for ( g = 0; g < DG_MAX; g++ )
        {
            pieces[g] = NULL;
            npieces[g] = cap[g] = 0;
        }
        /* Every piece a mobile carries or wears by reset that a player
           can take and keep: the goblin's sack's rule (blackmarket.c). */
        for ( iHash = 0; iHash < MAX_KEY_HASH; iHash++ )
        {
            OBJ_INDEX_DATA *p;

            for ( p = obj_index_hash[iHash]; p != NULL; p = p->next )
            {
                if ( p->item_type != ITEM_ARMOR && p->item_type != ITEM_WEAPON
                &&   p->item_type != ITEM_CLOTHING && p->item_type != ITEM_TREASURE
                &&   p->item_type != ITEM_LIGHT )
                    continue;
                if ( ( g = dg_group_of( p->item_type, p->wear_flags ) ) < 0
                ||   dg_skipped( c, g ) || p->level < 0 || p->level >= DG_LEVELS
                ||   !black_market_gear_candidate( p ) )
                    continue;
                if ( npieces[g] == cap[g] )
                {
                    /* The room grows only once the memory is there: a
                       refused realloc leaves the old block, and cap[g]
                       still its size. */
                    int want = cap[g] <= ( INT_MAX - 64 ) / 2 ? cap[g] * 2 + 64 : -1;
                    DG_PIECE *more = want < 0 ? NULL
                                   : dg_alloc( pieces[g], sizeof(DG_PIECE) * (size_t) want, cap[g] );

                    if ( more == NULL )
                    {
                        int k;

                        for ( k = 0; k < DG_MAX; k++ )
                            free( pieces[k] );
                        free( window );
                        dg_clear_marks();
                        bug( "dg_build: out of memory for the pieces; no gear marks until the next use", 0 );
                        return;
                    }
                    pieces[g] = more;
                    cap[g] = want;
                }
                pieces[g][npieces[g]].level = p->level;
                pieces[g][npieces[g]].vnum = p->vnum;
                pieces[g][npieces[g]].score = dg_index_score( p, c );
                npieces[g]++;
            }
        }
        for ( g = 0; g < DG_MAX; g++ )
        {
            for ( level = 1; level < DG_LEVELS; level++ )
            {
                int width, n = 0, i;

                for ( width = 5; width <= 10 && n == 0; width += 5 )
                    for ( i = 0; i < npieces[g] && n < 4096; i++ )
                        if ( pieces[g][i].level <= level && pieces[g][i].level >= level - width )
                            window[n++] = pieces[g][i];
                if ( n == 0 )
                {
                    /* Nothing near this level: the level below's marks. */
                    dg_median[c][g][level] = dg_median[c][g][level - 1];
                    dg_best[c][g][level] = dg_best[c][g][level - 1];
                    dg_median_vnum[c][g][level] = dg_median_vnum[c][g][level - 1];
                    dg_best_vnum[c][g][level] = dg_best_vnum[c][g][level - 1];
                    continue;
                }
                qsort( window, (size_t) n, sizeof(DG_PIECE), dg_piece_cmp );
                /* The lower middle: a real piece, so median gear exists. */
                dg_median[c][g][level] = window[( n - 1 ) / 2].score;
                dg_median_vnum[c][g][level] = window[( n - 1 ) / 2].vnum;
                dg_best[c][g][level] = window[n - 1].score;
                dg_best_vnum[c][g][level] = window[n - 1].vnum;
            }
            free( pieces[g] );
            pieces[g] = NULL;
        }
    }
    free( window );
    dg_built = true;
    dg_built_hash = t != NULL ? dtune_hash( t ) : 0;
}

/* Built the first time they are asked for (the world's resets are all in
   by then), and again if the tuning's weights changed. */
static void dg_ready( void )
{
    const DTUNE_TABLE *t = dungeon_tuning_table();

    if ( !dg_built || ( t != NULL && dtune_hash( t ) != dg_built_hash ) )
        dg_build();
}

void dungeon_gear_marks( int cls, int level, double *median, double *best )
{
    int g;

    *median = *best = 0.0;
    if ( cls < 0 || cls >= MAX_CLASS )
        return;
    dg_ready();
    level = URANGE( 1, level, DG_LEVELS - 1 );
    for ( g = 0; g < DG_MAX; g++ )
        if ( !dg_skipped( cls, g ) )
        {
            *median += dg_median[cls][g][level] * dg_count( g );
            *best += dg_best[cls][g][level] * dg_count( g );
        }
}

double dungeon_gear_score( CHAR_DATA *ch, double *dungeon_part )
{
    OBJ_DATA *obj;
    double sum = 0.0, part = 0.0;

    if ( dungeon_part != NULL )
        *dungeon_part = 0.0;
    if ( ch == NULL || IS_NPC(ch) || ch->class < 0 || ch->class >= MAX_CLASS )
        return 0.0;
    dg_ready();
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        int g;
        double s;

        if ( obj->wear_loc == WEAR_NONE
        ||   ( g = dg_group_of_wear( obj->wear_loc, obj ) ) < 0 || dg_skipped( ch->class, g ) )
            continue;
        s = dg_score( obj->item_type, obj->value, obj->affected,
                      obj->enchanted || obj->pIndexData == NULL ? NULL
                      : obj->pIndexData->affected, g, &dg_weights[ch->class] );
        sum += s;
        if ( dungeon_item_quality( obj ) >= 0 )
            part += s;
    }
    /* Item sets: the bonuses of the sets worn are part of the gear. */
    {
        double sets = dungeon_set_worn_score( ch );

        sum += sets;
        part += sets;
    }
    if ( dungeon_part != NULL )
        *dungeon_part = part;
    return sum;
}

double dungeon_gear_factor( CHAR_DATA *ch )
{
    double score, median, best;

    if ( ch == NULL || IS_NPC(ch) || ch->class < 0 || ch->class >= MAX_CLASS )
        return 0.0;
    score = dungeon_gear_score( ch, NULL );
    dungeon_gear_marks( ch->class, ch->level, &median, &best );
    if ( best - median <= 0.01 )
        return 0.0;
    return URANGE( 0.0, ( score - median ) / ( best - median ), 1.0 );
}

void dungeon_gear_fields( CHAR_DATA *ch, char *buf, size_t size )
{
    char dpr[32], tough[32], score[32], median[32], best[32], g[32];
    double melee, toughness, s, m, b;

    if ( ch == NULL || IS_NPC(ch) )
    {
        snprintf( buf, size, "-" );
        return;
    }
    gear_char_figures( ch, &melee, &toughness );
    s = dungeon_gear_score( ch, NULL );
    dungeon_gear_marks( ch->class, ch->level, &m, &b );
    snprintf( buf, size, "%d:%d:%s:%d:%s:%s:%s:%s:%s:%s",
              ch->pcdata != NULL ? ch->pcdata->serial : 0, ch->level,
              ch->class >= 0 && ch->class < MAX_CLASS ? class_table[ch->class].name : "?",
              ch->pcdata != NULL ? ch->pcdata->num_remorts : 0,
              dq_fix( dpr, sizeof(dpr), melee, 1 ), dq_fix( tough, sizeof(tough), toughness, 0 ),
              dq_fix( score, sizeof(score), s, 1 ), dq_fix( median, sizeof(median), m, 1 ),
              dq_fix( best, sizeof(best), b, 1 ),
              dq_fix( g, sizeof(g), dungeon_gear_factor( ch ), 3 ) );
}

/* ========================================================= staff */

static void dg_show_char( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH], s[32], m[32], b[32], g[32], part[32];
    double score, dpart, median, best;

    score = dungeon_gear_score( victim, &dpart );
    dungeon_gear_marks( victim->class, victim->level, &median, &best );
    snprintf( buf, sizeof(buf), "%s (level %d %s): gear %s, median %s, best %s, g %s; "
              "dungeon items %s of it.\n\r", victim->name, victim->level,
              class_table[victim->class].name, dq_fix( s, sizeof(s), score, 1 ),
              dq_fix( m, sizeof(m), median, 1 ), dq_fix( b, sizeof(b), best, 1 ),
              dq_fix( g, sizeof(g), dungeon_gear_factor( victim ), 3 ),
              dq_fix( part, sizeof(part), dpart, 1 ) );
    send_to_char( buf, ch );
}

void dungeon_gear_staff( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], a2[MAX_INPUT_LENGTH], a3[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH], m[32], b[32];
    CHAR_DATA *victim;
    int cls, level, g, vnum, slot;

    argument = one_argument( argument, arg );
    argument = one_argument( argument, a2 );
    one_argument( argument, a3 );
    if ( !str_cmp( arg, "marks" ) )
    {
        double median, best;

        if ( ( cls = class_lookup( a2 ) ) < 0 || !parse_int( a3, 1, DG_LEVELS - 1, &level ) )
        {
            send_to_char( "DUNGEON GEAR MARKS <class> <level>.\n\r", ch );
            return;
        }
        dg_ready();
        snprintf( buf, sizeof(buf), "Marks for a level %d %s (slot: median [vnum], best [vnum]):\n\r",
                  level, class_table[cls].name );
        send_to_char( buf, ch );
        for ( g = 0; g < DG_MAX; g++ )
        {
            if ( dg_skipped( cls, g ) )
                continue;
            snprintf( buf, sizeof(buf), "  %-7s x%d %8s [%d] %8s [%d]\n\r", dg_name[g], dg_count( g ),
                      dq_fix( m, sizeof(m), dg_median[cls][g][level], 1 ),
                      dg_median_vnum[cls][g][level],
                      dq_fix( b, sizeof(b), dg_best[cls][g][level], 1 ),
                      dg_best_vnum[cls][g][level] );
            send_to_char( buf, ch );
        }
        dungeon_gear_marks( cls, level, &median, &best );
        snprintf( buf, sizeof(buf), "Median %s, best %s.\n\r", dq_fix( m, sizeof(m), median, 1 ),
                  dq_fix( b, sizeof(b), best, 1 ) );
        send_to_char( buf, ch );
        return;
    }
    if ( !str_cmp( arg, "score" ) )
    {
        OBJ_INDEX_DATA *p;

        if ( !parse_int( a2, 1, INT_MAX, &vnum ) || ( p = get_obj_index( vnum ) ) == NULL
        ||   ( cls = class_lookup( a3 ) ) < 0 )
        {
            send_to_char( "DUNGEON GEAR SCORE <vnum> <class>.\n\r", ch );
            return;
        }
        dg_ready();
        /* Read once: gcc could not tell the two calls agree, and warned
           of a -1 subscript (-Warray-bounds, CI 2026-12-02). */
        slot = dg_group_of( p->item_type, p->wear_flags );
        snprintf( buf, sizeof(buf), "Object %d for a %s: %s (slot %s).\n\r", vnum,
                  class_table[cls].name, dq_fix( m, sizeof(m), dg_index_score( p, cls ), 2 ),
                  slot >= 0 && slot < DG_MAX ? dg_name[slot] : "none" );
        send_to_char( buf, ch );
        return;
    }
    if ( !str_cmp( arg, "quality" ) )
    {
        /* Marks a carried piece with a quality, as dungeon_loot.c will:
           for testing the layout on any item (0 junk .. 5 legendary, -1
           takes the mark off). */
        OBJ_DATA *obj;
        int q;

        if ( ( obj = get_obj_carry( ch, a2 ) ) == NULL || !parse_int( a3, -1, 5, &q ) )
        {
            send_to_char( "DUNGEON GEAR QUALITY <item> <-1..5>.\n\r", ch );
            return;
        }
        dungeon_item_set_quality( obj, q );
        snprintf( buf, sizeof(buf), "%s is now %s.\n\r", obj->short_descr,
                  q < 0 ? "ordinary" : dungeon_quality_name( q ) );
        send_to_char( buf, ch );
        return;
    }
    if ( arg[0] == '\0' )
        victim = ch;
    else if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC(victim) )
    {
        send_to_char( "DUNGEON GEAR [player], GEAR MARKS <class> <level>, GEAR SCORE <vnum> "
                      "<class>, GEAR QUALITY <item> <n>.\n\r", ch );
        return;
    }
    dg_show_char( ch, victim );
}
