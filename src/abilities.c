/***************************************************************************
 * abilities.c -- what a character can learn, what they have, and who
 * teaches the rest.
 *
 * Owner, 2026-10-04: a player can level for weeks without knowing a whole
 * group of spells is theirs for the asking -- Alaric reached 28 as a
 * necromancer without the life & undeath group that raises his servants.
 * GAINLIST (ABILITIES is the same command) lists every skill and spell this
 * character's class and guild can learn, ticked or crossed, and for each
 * purchase still missing says what to GAIN, from whom, where, and how to
 * WALKTO them; the Oracle is handed the same list when asked. GAINLIST
 * TRAINERS is the old list of what each trainer sells. Nothing is announced
 * at a level gain: a player may know full well what they have not bought,
 * and does not need telling every level (owner).
 *
 * What counts as learnable is what the game's own GAIN would give this
 * character, read from guildmaster_table with do_gain's rules: a group a
 * trainer who serves them sells (rated above 0 for their class), or a
 * single skill sold on its own. Psionics, which are granted rather than
 * bought, are summarised on their own line.
 ***************************************************************************/

#include <string.h>
#include "merc.h"
#include "interp.h"
#include "combat_rules.h"
#include "magic.h"

#define ABILITY_NONE (-1)

/* Where one ability can be had: the guildmaster_table row that sells it,
   the group it comes in (or -1 sold on its own), and what it costs. */
typedef struct ability_source
{
    int gm;
    int group;
    int cost;
} ABILITY_SOURCE;

/* One thing to GAIN that would bring missing abilities: a group, or a
   single skill (sn set, group -1). */
typedef struct ability_buy
{
    int gm;
    int group;
    int sn;
    int cost;
    int lowest;     /* the lowest level among what it brings that is missing */
} ABILITY_BUY;

/* do_gain's test: whether this trainer row will deal with a character of
   this class and guild. */
static bool gm_serves_build( const struct guildmaster_type *gm, int cls, int guild )
{
    if ( gm->class == CLASS_OTHER && cls == gm->guild )
        return FALSE;
    if ( gm->class != CLASS_ANY && gm->class != CLASS_OTHER
    &&   cls != gm->class )
        return FALSE;
    if ( gm->guild != GUILD_ANY && guild != gm->guild )
        return FALSE;
    return TRUE;
}

/* Every skill a group gives, through nested groups ("necro default"
   names "necromancy"), exactly as gn_add hands them out: group_add reads
   a member as a skill first and only then as a group. Asking the group
   first took "harm" for the "harmful" group, both prefix matches, and
   listed cause serious and cause critical for builds that never get them
   (class review, 2026-10-26). */
static void group_skills_depth( int gn, bool *out, int depth )
{
    int i;

    for ( i = 0; i < MAX_IN_GROUP && group_table[gn].spells[i] != NULL; i++ )
    {
        int sn = skill_lookup( group_table[gn].spells[i] );
        int inner;

        if ( sn >= 0 )
        {
            out[sn] = TRUE;
            continue;
        }
        inner = group_lookup( group_table[gn].spells[i] );
        if ( inner >= 0 && inner != gn && depth < 4 )
            group_skills_depth( inner, out, depth + 1 );
    }
}

static void group_skills( int gn, bool *out )
{
    group_skills_depth( gn, out, 0 );
}

/* The cheapest place to GAIN each skill a class and guild can buy. */
static void ability_sources_build( int cls, int guild, ABILITY_SOURCE *src )
{
    int sn, row, i;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        src[sn].gm = ABILITY_NONE;
        src[sn].group = ABILITY_NONE;
        src[sn].cost = 0;
    }

    for ( row = 0; guildmaster_table[row].vnum != 0; row++ )
    {
        const struct guildmaster_type *gm = &guildmaster_table[row];

        if ( !gm_serves_build( gm, cls, guild ) || get_mob_index( gm->vnum ) == NULL )
            continue;

        for ( i = 0; i < MAX_GAIN && gm->can_gain[i] != NULL; i++ )
        {
            int gn = group_lookup( gm->can_gain[i] );

            if ( gn > 0 )
            {
                bool in_group[MAX_SKILL];
                int cost = group_table[gn].rating[cls];

                if ( cost <= 0 )
                    continue;
                memset( in_group, 0, sizeof(in_group) );
                group_skills( gn, in_group );
                for ( sn = 0; sn < MAX_SKILL; sn++ )
                    if ( in_group[sn]
                    &&   ( src[sn].gm == ABILITY_NONE || cost < src[sn].cost ) )
                    {
                        src[sn].gm = row;
                        src[sn].group = gn;
                        src[sn].cost = cost;
                    }
                continue;
            }

            /* A single skill. GAIN refuses a spell outside a group. */
            if ( ( sn = skill_lookup( gm->can_gain[i] ) ) >= 0
            &&   skill_table[sn].spell_fun == spell_null
            &&   skill_table[sn].rating[cls] > 0
            &&   ( src[sn].gm == ABILITY_NONE
                || skill_table[sn].rating[cls] < src[sn].cost ) )
            {
                src[sn].gm = row;
                src[sn].group = ABILITY_NONE;
                src[sn].cost = skill_table[sn].rating[cls];
            }
        }
    }
}

/* The same for this character's own class and guild. */
static void ability_sources( CHAR_DATA *ch, ABILITY_SOURCE *src )
{
    ability_sources_build( ch->class, ch->pcdata->guild, src );
}

/* Whether this skill belongs in the list at all for this character. */
static bool ability_listed( CHAR_DATA *ch, int sn, const ABILITY_SOURCE *src )
{
    int level;

    if ( skill_table[sn].name == NULL || is_psionic_sn( sn ) )
        return FALSE;
    level = skill_table[sn].skill_level[ch->class];
    if ( level < 0 || level >= LEVEL_IMMORTAL )
        return FALSE;
    /* Held already (a class's own basics, a remort gift), or for sale. */
    return ch->pcdata->learned[sn] > 0 || src[sn].gm != ABILITY_NONE;
}

static bool ability_missing( CHAR_DATA *ch, int sn, const ABILITY_SOURCE *src )
{
    return ability_listed( ch, sn, src ) && ch->pcdata->learned[sn] <= 0;
}

/* Gather the purchases that would bring what is missing, one per group or
   single skill, ordered by the lowest level among what each brings. */
static int ability_buys( CHAR_DATA *ch, const ABILITY_SOURCE *src, ABILITY_BUY *buys )
{
    int sn, n = 0, i, j;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        int level;

        if ( !ability_missing( ch, sn, src ) )
            continue;
        level = skill_table[sn].skill_level[ch->class];
        for ( i = 0; i < n; i++ )
            if ( buys[i].gm == src[sn].gm
            &&   ( src[sn].group != ABILITY_NONE
                   ? buys[i].group == src[sn].group : buys[i].sn == sn ) )
                break;
        if ( i == n )
        {
            if ( n >= MAX_SKILL )
                continue;
            buys[n].gm = src[sn].gm;
            buys[n].group = src[sn].group;
            buys[n].sn = src[sn].group == ABILITY_NONE ? sn : ABILITY_NONE;
            buys[n].cost = src[sn].cost;
            buys[n].lowest = level;
            n++;
        }
        else if ( level < buys[i].lowest )
            buys[i].lowest = level;
    }

    for ( i = 1; i < n; i++ )
        for ( j = i; j > 0 && buys[j].lowest < buys[j - 1].lowest; j-- )
        {
            ABILITY_BUY t = buys[j];

            buys[j] = buys[j - 1];
            buys[j - 1] = t;
        }
    return n;
}

/* A trainer's name without its article, where to find them, and what to
   type after WALKTO -- from the WALKTO destinations, which name every
   trainer's home; failing that, from wherever one stands right now. */
static void trainer_where( int row, char *name, size_t name_size,
                           char *place, size_t place_size,
                           char *walk, size_t walk_size )
{
    MOB_INDEX_DATA *idx = get_mob_index( guildmaster_table[row].vnum );
    const char *s = idx != NULL ? idx->short_descr : "a trainer";
    size_t len;

    if ( !str_prefix( "the ", s ) )
        s += 4;
    else if ( !str_prefix( "a ", s ) )
        s += 2;
    toc_strlcpy( name, s, name_size );
    len = strlen( name );
    while ( len > 0 && ( name[len - 1] == '.' || name[len - 1] == ' ' ) )
        name[--len] = '\0';

    if ( walkto_trainer_place( name, place, place_size, walk, walk_size ) )
        return;

    toc_strlcpy( walk, "", walk_size );
    toc_strlcpy( place, "not in the world right now", place_size );
    if ( idx != NULL )
    {
        LIST_ITERATOR iter;
        CHAR_DATA *wch;

        FOR_EACH_CHARACTER( iter, wch )
            if ( IS_NPC(wch) && wch->pIndexData == idx && wch->in_room != NULL )
            {
                toc_strlcpy( place, wch->in_room->name, place_size );
                break;
            }
    }
}

/* What a purchase brings that is missing: "create skeleton 15, ...". */
static void buy_contents( CHAR_DATA *ch, const ABILITY_SOURCE *src,
                          const ABILITY_BUY *b, char *out, size_t size )
{
    char item[MAX_INPUT_LENGTH];
    int sn;
    bool first = TRUE;

    out[0] = '\0';
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        if ( !ability_missing( ch, sn, src ) || src[sn].gm != b->gm )
            continue;
        if ( b->group != ABILITY_NONE ? src[sn].group != b->group : sn != b->sn )
            continue;
        snprintf( item, sizeof(item), "%s%s %d", first ? "" : ", ",
                  skill_table[sn].name, skill_table[sn].skill_level[ch->class] );
        toc_strlcat( out, item, size );
        first = FALSE;
    }
}

/* Append text to out, breaking lines before 78 columns under a 5-space
   indent; *col is the current column. */
static void ability_wrap( DString *out, size_t *col, const char *text )
{
    const char *p = text;

    while ( *p != '\0' )
    {
        const char *end = strchr( p, ' ' );
        size_t word = end != NULL ? (size_t)( end - p ) : strlen( p );
        char piece[MAX_INPUT_LENGTH];

        if ( *col > 5 && *col + 1 + word > 77 )
        {
            dstring_append_cstr( out, "\n\r     " );
            *col = 5;
        }
        else if ( *col > 5 )
        {
            dstring_append_cstr( out, " " );
            (*col)++;
        }
        if ( word >= sizeof(piece) )
            word = sizeof(piece) - 1;
        memcpy( piece, p, word );
        piece[word] = '\0';
        dstring_append_cstr( out, piece );
        *col += word;
        p += word;
        while ( *p == ' ' )
            p++;
    }
}

static int psionics_held( CHAR_DATA *ch )
{
    int sn, held = 0;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
        if ( skill_table[sn].name != NULL && is_psionic_sn( sn )
        &&   ch->pcdata->learned[sn] > 0 )
            held++;
    return held;
}

static void show_abilities( CHAR_DATA *ch )
{
    static ABILITY_SOURCE src[MAX_SKILL];
    static ABILITY_BUY buys[MAX_SKILL];
    DString out;        /* grown as it is written (2026-11-12) */
    char buf[2 * MAX_STRING_LENGTH];
    char what[MAX_STRING_LENGTH];
    char name[MAX_INPUT_LENGTH];
    char place[MAX_INPUT_LENGTH];
    char walk[MAX_INPUT_LENGTH];
    int sn, i, nbuys, col = 0;
    int learned = 0, missing = 0;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
    {
        send_to_char( "Only players have abilities to learn.\n\r", ch );
        return;
    }

    ability_sources( ch, src );
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        if ( !ability_listed( ch, sn, src ) )
            continue;
        if ( ch->pcdata->learned[sn] > 0 )
            learned++;
        else
            missing++;
    }
    nbuys = ability_buys( ch, src, buys );

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    snprintf( buf, sizeof(buf),
              "{0BAbilities for a level %d %s%s%s%s:{00 %d learned, %s%d not yet{00.\n\r\n\r",
              ch->level, class_table[ch->class].name,
              ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS ? " of the " : "",
              ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS
                  ? get_guildname( ch->pcdata->guild ) : "",
              ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS ? " guild" : "",
              learned, missing > 0 ? "{0C" : "", missing );
    dstring_append_cstr( &out, buf );

    if ( nbuys > 0 )
    {
        dstring_append_cstr( &out, "{0BNot yet learned{00 ({0CX{00 usable now, - at a later level), "
                          "and what to GAIN:\n\r" );
        for ( i = 0; i < nbuys; i++ )
        {
            size_t wcol;
            bool now = buys[i].lowest <= ch->level;

            trainer_where( buys[i].gm, name, sizeof(name), place, sizeof(place),
                           walk, sizeof(walk) );
            buy_contents( ch, src, &buys[i], what, sizeof(what) );
            if ( buys[i].group != ABILITY_NONE )
                snprintf( buf, sizeof(buf), " %s %s (group, %d train%s):",
                          now ? "{0CX{00" : "-", group_table[buys[i].group].name,
                          buys[i].cost, buys[i].cost == 1 ? "" : "s" );
            else
                snprintf( buf, sizeof(buf), " %s %s (%d train%s):",
                          now ? "{0CX{00" : "-", skill_table[buys[i].sn].name,
                          buys[i].cost, buys[i].cost == 1 ? "" : "s" );
            dstring_append_cstr( &out, buf );
            /* the visible width of what was just written */
            wcol = strlen( buf ) - ( now ? 6 : 0 );
            if ( buys[i].group != ABILITY_NONE )
                ability_wrap( &out, &wcol, what );
            snprintf( buf, sizeof(buf), "\n\r     %s, %s%s%s\n\r", name, place,
                      walk[0] != '\0' ? " -- walkto " : "", walk );
            dstring_append_cstr( &out, buf );
        }
        dstring_append_cstr( &out, "\n\r" );
    }

    if ( learned > 0 )
    {
        dstring_append_cstr( &out, "{0BLearned{00 ({0A+{00):\n\r" );
        for ( sn = 0; sn < MAX_SKILL; sn++ )
        {
            if ( !ability_listed( ch, sn, src ) || ch->pcdata->learned[sn] <= 0 )
                continue;
            snprintf( buf, sizeof(buf), " {0A+{00 %-18s %3d%%",
                      skill_table[sn].name, ch->pcdata->learned[sn] );
            dstring_append_cstr( &out, buf );
            if ( ++col % 3 == 0 )
                dstring_append_cstr( &out, "\n\r" );
        }
        if ( col % 3 != 0 )
            dstring_append_cstr( &out, "\n\r" );
        dstring_append_cstr( &out, "\n\r" );
    }

    snprintf( buf, sizeof(buf),
              "Psionic powers: %d of 17 held. They awaken between levels 18 and 21\n\r"
              "for those owed them (a second remort, or a gift); Salir the Monk\n\r"
              "trains them -- walkto salir.\n\r", psionics_held( ch ) );
    dstring_append_cstr( &out, buf );
    dstring_append_cstr( &out, "GAINLIST TRAINERS lists what each of your trainers sells.\n\r" );

    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

/*
 * The same list, on one line, for the Oracle: handed to her with every
 * question so "what am I missing" is answered from the game, with the
 * trainer and the WALKTO to reach them. No tab or line break may appear in
 * it -- it rides in the question spool's last field.
 */
void abilities_oracle_summary( CHAR_DATA *ch, char *out, size_t size )
{
    static ABILITY_SOURCE src[MAX_SKILL];
    static ABILITY_BUY buys[MAX_SKILL];
    char what[MAX_STRING_LENGTH];
    char item[2 * MAX_STRING_LENGTH];
    char name[MAX_INPUT_LENGTH];
    char place[MAX_INPUT_LENGTH];
    char walk[MAX_INPUT_LENGTH];
    int sn, i, nbuys, learned = 0;

    out[0] = '\0';
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    ability_sources( ch, src );
    for ( sn = 0; sn < MAX_SKILL; sn++ )
        if ( ability_listed( ch, sn, src ) && ch->pcdata->learned[sn] > 0 )
            learned++;
    nbuys = ability_buys( ch, src, buys );

    snprintf( out, size, "level %d %s%s%s; %d skills and spells learned; psionics %d"
              " of 17; not yet learned (each: what to GAIN, the trains, the abilities"
              " it brings with the level each is usable at, the trainer, where, and"
              " the WALKTO):",
              ch->level, class_table[ch->class].name,
              ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS ? ", guild " : "",
              ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS
                  ? get_guildname( ch->pcdata->guild ) : "",
              learned, psionics_held( ch ) );
    for ( i = 0; i < nbuys; i++ )
    {
        trainer_where( buys[i].gm, name, sizeof(name), place, sizeof(place),
                       walk, sizeof(walk) );
        buy_contents( ch, src, &buys[i], what, sizeof(what) );
        snprintf( item, sizeof(item), " %s%s (%d trains; %s) from %s, %s%s%s;",
                  buys[i].group != ABILITY_NONE ? "group " : "",
                  buys[i].group != ABILITY_NONE ? group_table[buys[i].group].name
                                                : skill_table[buys[i].sn].name,
                  buys[i].cost, what, name, place,
                  walk[0] != '\0' ? ", walkto " : "", walk );
        if ( strlen( out ) + strlen( item ) + 1 >= size )
            break;
        toc_strlcat( out, item, size );
    }
    if ( nbuys == 0 )
        toc_strlcat( out, " nothing -- everything their class and guild can buy is learned.",
                     size );
}

/*
 * GAINLIST PREVIEW <class> <guild>: what any build would learn, level by
 * level, before anybody commits a life to it (class review, 2026-10-26).
 * Read from the same tables and GAIN rules as the list above: what the
 * class and guild are given, and what a trainer serving them sells, at the
 * level the class's column opens it. Monks and necromancers have their own
 * paths and take no guild.
 */
static int preview_class( const char *arg )
{
    int i;

    for ( i = 0; i < MAX_CLASS; i++ )
        if ( arg[0] != '\0' && !str_prefix( arg, class_table[i].name ) )
            return i;
    return -1;
}

static void preview_given( int cls, int guild, bool *given )
{
    const char *groups[4];
    int i, gn;

    groups[0] = "rom basics";
    groups[1] = class_table[cls].base_group;
    groups[2] = class_table[cls].default_group;
    groups[3] = guild_group_name( guild );
    memset( given, 0, sizeof(bool) * MAX_SKILL );
    for ( i = 0; i < 4; i++ )
        if ( groups[i] != NULL && ( gn = group_lookup( groups[i] ) ) >= 0 )
            group_skills( gn, given );
}

/* Whether a build of this class can hold sn at all, and how. */
static bool preview_holds( int cls, int sn, const bool *given, const ABILITY_SOURCE *src )
{
    int level;

    if ( skill_table[sn].name == NULL || is_psionic_sn( sn ) )
        return FALSE;
    level = skill_table[sn].skill_level[cls];
    if ( level < 1 || level >= LEVEL_IMMORTAL )
        return FALSE;
    return given[sn] || src[sn].gm != ABILITY_NONE;
}

static void build_preview( CHAR_DATA *ch, int cls, int guild )
{
    static ABILITY_SOURCE src[MAX_SKILL], own_src[MAX_SKILL];
    static bool given[MAX_SKILL], own_given[MAX_SKILL];
    static int order[MAX_SKILL];
    DString out;        /* grown as it is written (2026-11-12) */
    char buf[MAX_STRING_LENGTH];
    int seen_gm[MAX_SKILL], seen_key[MAX_SKILL];
    int sn, i, j, n = 0, bought = 0, trains = 0, nseen = 0, col = 0;
    static const int marks[4] = { 10, 25, 40, 50 };

    ability_sources_build( cls, guild, src );
    preview_given( cls, guild, given );

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        int key;

        if ( !preview_holds( cls, sn, given, src ) )
            continue;
        order[n++] = sn;
        if ( given[sn] )
            continue;
        bought++;
        /* A group is paid for once, however many of its spells it brings. */
        key = src[sn].group != ABILITY_NONE ? -1 - src[sn].group : sn;
        for ( i = 0; i < nseen; i++ )
            if ( seen_gm[i] == src[sn].gm && seen_key[i] == key )
                break;
        if ( i == nseen && nseen < MAX_SKILL )
        {
            seen_gm[nseen] = src[sn].gm;
            seen_key[nseen++] = key;
            trains += src[sn].cost;
        }
    }
    for ( i = 1; i < n; i++ )
        for ( j = i; j > 0
              && skill_table[order[j]].skill_level[cls] < skill_table[order[j - 1]].skill_level[cls];
              j-- )
        {
            int tmp = order[j];

            order[j] = order[j - 1];
            order[j - 1] = tmp;
        }

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    if ( cls == CLASS_MONK || cls == CLASS_NECRO )
        snprintf( buf, sizeof(buf), "{0BA %s, level by level:{00\n\r", class_table[cls].name );
    else
        snprintf( buf, sizeof(buf), "{0BA %s of the %s guild, level by level:{00\n\r",
                  class_table[cls].name, get_guildname( guild ) );
    dstring_append_cstr( &out, buf );
    snprintf( buf, sizeof(buf),
              "%d abilities: %d given, %d more to GAIN (* below) for %d trains in all.\n\r\n\r",
              n, n - bought, bought, trains );
    dstring_append_cstr( &out, buf );

    for ( i = 0; i < n; i++ )
    {
        sn = order[i];
        snprintf( buf, sizeof(buf), " %2d %s%-19.19s",
                  skill_table[sn].skill_level[cls], given[sn] ? " " : "*",
                  skill_table[sn].name );
        dstring_append_cstr( &out, buf );
        if ( ++col % 3 == 0 )
            dstring_append_cstr( &out, "\n\r" );
    }
    if ( col % 3 != 0 )
        dstring_append_cstr( &out, "\n\r" );

    /* Swings a round before haste, as multi_hit rolls them: two sure, and
       each extra swing a chance, not a sure blow (review, 2026-10-27: this
       printed four for a warrior, who expects 2.73 at full skill). Shown
       at full skill; dual wield apart, since it needs a weapon in the
       off hand. */
    {
        int dual_from = -1, x;

        snprintf( buf, sizeof(buf), "\n\rSwings a round at full skill, before haste: two "
                  "sure, then second attack %d%%, third attack %d%%.\n\r",
                  swing_chance_percent( 100 / 2 ), swing_chance_percent( 100 / 4 ) );
        dstring_append_cstr( &out, buf );
        for ( i = 0; i < 4; i++ )
        {
            int second = preview_holds( cls, gsn_second_attack, given, src )
                      && skill_table[gsn_second_attack].skill_level[cls] <= marks[i] ? 100 : 0;
            int third = preview_holds( cls, gsn_third_attack, given, src )
                     && skill_table[gsn_third_attack].skill_level[cls] <= marks[i] ? 100 : 0;

            x = expected_swings_x100( second, third, 0, 0 );
            snprintf( buf, sizeof(buf), "  level %d: %d.%02d", marks[i], x / 100, x % 100 );
            dstring_append_cstr( &out, buf );
        }
        dstring_append_cstr( &out, "\n\r" );
        if ( preview_holds( cls, gsn_dual_wield, given, src ) )
            dual_from = skill_table[gsn_dual_wield].skill_level[cls];
        if ( dual_from >= 0 && dual_from < LEVEL_IMMORTAL )
        {
            x = swing_chance_percent( ( 100 + 100 ) / 5 );
            snprintf( buf, sizeof(buf), "  Dual wield, with a weapon in the off hand: "
                      "+0.%02d a round from level %d.\n\r", x, dual_from );
            dstring_append_cstr( &out, buf );
        }
    }

    /* What this guild costs or gives against the class's own. */
    if ( cls < CLASS_MONK && guild != cls )
    {
        char gains[MAX_STRING_LENGTH], loses[MAX_STRING_LENGTH];
        size_t gcol = 0, lcol = 0;

        ability_sources_build( cls, cls, own_src );
        preview_given( cls, cls, own_given );
        gains[0] = loses[0] = '\0';
        for ( sn = 0; sn < MAX_SKILL; sn++ )
        {
            bool here = preview_holds( cls, sn, given, src );
            bool own = preview_holds( cls, sn, own_given, own_src );

            if ( here && !own )
            {
                snprintf( buf, sizeof(buf), "%s%s", gcol++ ? ", " : "", skill_table[sn].name );
                toc_strlcat( gains, buf, sizeof(gains) );
            }
            else if ( own && !here )
            {
                snprintf( buf, sizeof(buf), "%s%s", lcol++ ? ", " : "", skill_table[sn].name );
                toc_strlcat( loses, buf, sizeof(loses) );
            }
        }
        snprintf( buf, sizeof(buf), "Against a %s in the %s guild, this adds:",
                  class_table[cls].name, get_guildname( cls ) );
        dstring_append_cstr( &out, "\n\r" );
        dstring_append_cstr( &out, buf );
        gcol = strlen( buf );
        ability_wrap( &out, &gcol, gains[0] != '\0' ? gains : "nothing" );
        dstring_append_cstr( &out, "\n\rand gives up:" );
        lcol = 13;
        ability_wrap( &out, &lcol, loses[0] != '\0' ? loses : "nothing" );
        dstring_append_cstr( &out, "\n\r" );
    }
    dstring_append_cstr( &out, "\n\rA level is the earliest the class can use it. GAINLIST shows your own.\n\r" );
    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

static void gainlist_preview( CHAR_DATA *ch, char *argument )
{
    char carg[MAX_INPUT_LENGTH], garg[MAX_INPUT_LENGTH];
    int cls, guild;

    argument = one_argument( argument, carg );
    one_argument( argument, garg );
    if ( ( cls = preview_class( carg ) ) < 0 )
    {
        send_to_char( "Syntax: gainlist preview <class> <guild>\n\r"
                      "  class: mage, cleric, thief, warrior, monk or necromancer\n\r"
                      "  guild: mage, cleric, thief or warrior (monks and necromancers have none)\n\r", ch );
        return;
    }
    if ( cls == CLASS_MONK || cls == CLASS_NECRO )
        guild = cls;
    else if ( ( guild = preview_class( garg ) ) < 0 || guild >= CLASS_MONK )
    {
        send_to_char( "Which guild? gainlist preview <class> <mage|cleric|thief|warrior>\n\r", ch );
        return;
    }
    build_preview( ch, cls, guild );
}

/* GAINLIST and ABILITIES: the list above; GAINLIST TRAINERS the old one. */
void do_gainlist( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    one_argument( argument, arg );
    feature_used( ch, FEAT_GAINLIST );
    if ( arg[0] != '\0' && !str_prefix( arg, "trainers" ) )
    {
        gainlist_by_trainer( ch, "" );
        return;
    }
    if ( arg[0] != '\0' && !str_prefix( arg, "preview" ) )
    {
        gainlist_preview( ch, one_argument( argument, arg ) );
        return;
    }
    show_abilities( ch );
}

/*
 * JOIN SWITCH <guild> CONFIRM at the guild clerk (2026-11-15): one change
 * of guild in a first life, at level 15 or below, for a mage, cleric,
 * thief or warrior already in one of those four guilds.
 *
 * Taken back is what the old guild alone gave: its own group (free), and
 * every group or single skill held that a trainer sells to this class in
 * the old guild and no trainer sells it in the new one -- what GAIN would
 * not have let them buy as the new guild. Each of those is refunded in full:
 * the trains GAIN took for it (its rating for the class) and the practices
 * spent past 1% (at today's intelligence, rounded the player's way, as the
 * stray-mage-groups fix refunds). Then the new guild's group is given free,
 * everything the class, race and new guild owe is given back by the same
 * repair a login runs (apply_class_and_guild_skills), and anything owed
 * either way keeps the percentage it had. A warrior who leaves the
 * warriors' guild loses Hero's Grip, which that guild alone gives.
 *
 * Without CONFIRM it runs exactly that on the character and puts every
 * field it touched back, so the preview is the change. With CONFIRM it is
 * done once a milestone snapshot is on the disk ("guildswitch"), marked
 * (GuildSwitched, case 'G') and saved.
 */
#define GUILD_SWITCH_MAX_LEVEL 15

static bool four_guild( int guild )
{
    return guild == GUILD_MAGE || guild == GUILD_CLERIC || guild == GUILD_THIEF
        || guild == GUILD_WARRIOR;
}

/* Whether some trainer that deals with this class and guild sells the group
   (gn) or, with gn -1, the single skill sn. */
static bool sold_to( int cls, int guild, int gn, int sn )
{
    int row, i;

    for ( row = 0; guildmaster_table[row].vnum != 0; row++ )
    {
        const struct guildmaster_type *gm = &guildmaster_table[row];

        if ( !gm_serves_build( gm, cls, guild ) || get_mob_index( gm->vnum ) == NULL )
            continue;
        for ( i = 0; i < MAX_GAIN && gm->can_gain[i] != NULL; i++ )
        {
            if ( gn > 0 && group_lookup( gm->can_gain[i] ) == gn )
                return TRUE;
            if ( gn <= 0 && sn >= 0 && group_lookup( gm->can_gain[i] ) <= 0
            &&   skill_lookup( gm->can_gain[i] ) == sn )
                return TRUE;
        }
    }
    return FALSE;
}

/* The switch itself, on the character as it is. Fills the report and the
   refunds; returns whether anything at all changed hands. */
static void guild_switch_apply( CHAR_DATA *ch, int new_guild, DString *report,
                                int *trains_back, int *pracs_back )
{
    static sh_int old[MAX_SKILL];
    static bool kept_member[MAX_SKILL];
    static bool removed_member[MAX_SKILL];
    int old_guild = ch->pcdata->guild, cls = ch->class;
    int gg_old = guild_group_name( old_guild ) != NULL
                 ? group_lookup( guild_group_name( old_guild ) ) : -1;
    int gn, sn, shown = 0;

    *trains_back = 0;
    *pracs_back = 0;
    memcpy( old, ch->pcdata->learned, sizeof(old) );
    memset( removed_member, 0, sizeof(removed_member) );

    /* Groups: the old guild's own, and any sold to the old guild alone. */
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
    {
        if ( !ch->pcdata->group_known[gn] )
            continue;
        if ( gn == gg_old )
        {
            ch->pcdata->group_known[gn] = FALSE;
            group_skills( gn, removed_member );
            continue;
        }
        if ( sold_to( cls, old_guild, gn, -1 ) && !sold_to( cls, new_guild, gn, -1 )
        &&   group_table[gn].rating[cls] > 0 )
        {
            ch->pcdata->group_known[gn] = FALSE;
            group_skills( gn, removed_member );
            *trains_back += group_table[gn].rating[cls];
            dstring_printf( report, "%s%s (group, %d train%s)", shown++ ? ", " : "  ",
                            group_table[gn].name, group_table[gn].rating[cls],
                            group_table[gn].rating[cls] == 1 ? "" : "s" );
        }
    }

    /* Skills of the groups still held are theirs whatever else happens. */
    memset( kept_member, 0, sizeof(kept_member) );
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
        if ( ch->pcdata->group_known[gn] )
            group_skills( gn, kept_member );

    /* Single skills sold to the old guild alone. */
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        if ( old[sn] <= 0 || kept_member[sn] || skill_table[sn].name == NULL )
            continue;
        if ( sold_to( cls, old_guild, -1, sn ) && !sold_to( cls, new_guild, -1, sn )
        &&   skill_table[sn].rating[cls] > 0 )
        {
            *trains_back += skill_table[sn].rating[cls];
            dstring_printf( report, "%s%s (skill, %d train%s)", shown++ ? ", " : "  ",
                            skill_table[sn].name, skill_table[sn].rating[cls],
                            skill_table[sn].rating[cls] == 1 ? "" : "s" );
        }
    }

    /* Everything off; the new guild in; what is owed and held, back. */
    for ( sn = 0; sn < MAX_SKILL; sn++ )
        ch->pcdata->learned[sn] = 0;
    full_kit_forget( ch );      /* the kit's snapshot went with them */
    skill_grants_forget( ch );  /* and staff grants */
    ch->pcdata->guild = (sh_int) new_guild;
    apply_class_and_guild_skills( ch );
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
        if ( ch->pcdata->group_known[gn] )
            gn_add( ch, gn );
    grant_heros_grip( ch );
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        bool single_kept = old[sn] > 0 && !kept_member[sn] && !removed_member[sn]
            && !( sold_to( cls, old_guild, -1, sn ) && !sold_to( cls, new_guild, -1, sn ) )
            && sn != gsn_heros_grip;

        /* Anything held some other way -- chosen at creation, bought where
           the new guild may still buy it, given by staff -- stays as it
           was. Only what the old guild gave or sold alone goes. */
        if ( single_kept && ch->pcdata->learned[sn] <= 0 )
            ch->pcdata->learned[sn] = old[sn];
        if ( ch->pcdata->learned[sn] > 0 )
        {
            if ( old[sn] > ch->pcdata->learned[sn] )
                ch->pcdata->learned[sn] = old[sn];
            continue;
        }
        if ( old[sn] > 1 )
        {
            int gain = UMAX( 1, int_app[get_curr_stat( ch, STAT_INT )].learn
                                / UMAX( 1, skill_table[sn].rating[cls] ) );

            *pracs_back += ( old[sn] - 1 + gain - 1 ) / gain;
        }
    }
    if ( shown > 0 )
        dstring_append_cstr( report, "\n\r" );
}

void guild_switch( CHAR_DATA *clerk, CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], confirm[MAX_INPUT_LENGTH];
    static sh_int keep_learned[MAX_SKILL];
    static bool keep_known[MAX_GROUP];
    int new_guild, trains = 0, pracs = 0, keep_guild, keep_train, keep_prac;
    DString report;

    argument = one_argument( argument, arg );
    one_argument( argument, confirm );
    if ( ch->pcdata->guild_switched )
    {
        act( "$n tells you 'You have changed guild once already.  That is the only time.'",
             clerk, NULL, ch, TO_VICT );
        return;
    }
    if ( ch->pcdata->num_remorts > 0 || ch->level > GUILD_SWITCH_MAX_LEVEL
    ||   ch->class < CLASS_MAGE || ch->class > CLASS_WARRIOR
    ||   !four_guild( ch->pcdata->guild ) )
    {
        act( "$n tells you 'A change of guild is for a first life, at level 15 or below, in\n\r"
             "the mages', clerics', thieves' or warriors' guild.'", clerk, NULL, ch, TO_VICT );
        return;
    }
    new_guild = guild_lookup( arg );
    if ( arg[0] == '\0' || !four_guild( new_guild ) || new_guild == ch->pcdata->guild )
    {
        act( "$n tells you 'JOIN SWITCH <mage|cleric|thief|warrior>: I will tell you what\n\r"
             "it costs and gives back before anything changes.'", clerk, NULL, ch, TO_VICT );
        return;
    }

    /* Run it, then put everything back unless confirmed. */
    memcpy( keep_learned, ch->pcdata->learned, sizeof(keep_learned) );
    memcpy( keep_known, ch->pcdata->group_known, sizeof(keep_known) );
    keep_guild = ch->pcdata->guild;
    keep_train = ch->train;
    keep_prac = ch->practice;
    dstring_init_limit( &report, DSTRING_OUTPUT_MAX );
    guild_switch_apply( ch, new_guild, &report, &trains, &pracs );

    if ( str_cmp( confirm, "confirm" ) )
    {
        char buf[MAX_STRING_LENGTH];

        memcpy( ch->pcdata->learned, keep_learned, sizeof(keep_learned) );
        memcpy( ch->pcdata->group_known, keep_known, sizeof(keep_known) );
        ch->pcdata->guild = (sh_int) keep_guild;
        ch->train = (sh_int) keep_train;
        ch->practice = (sh_int) keep_prac;
        snprintf( buf, sizeof(buf), "Leaving the %s guild for the %s guild, once, for good:\n\r",
                  get_guildname( keep_guild ), get_guildname( new_guild ) );
        send_to_char( buf, ch );
        if ( dstring_cstr( &report )[0] != '\0' )
        {
            send_to_char( "  Taken back, with what you paid for it:\n\r", ch );
            send_to_char( dstring_cstr( &report ), ch );
        }
        snprintf( buf, sizeof(buf), "  The %s guild's own training goes; the %s guild's comes free.\n\r"
                  "  Returned to you: %d train%s and %d practice%s.\n\r"
                  "JOIN SWITCH %s CONFIRM does it.  You can change guild only once.\n\r",
                  get_guildname( keep_guild ), get_guildname( new_guild ),
                  trains, trains == 1 ? "" : "s", pracs, pracs == 1 ? "" : "s",
                  get_guildname( new_guild ) );
        send_to_char( buf, ch );
        dstring_free( &report );
        return;
    }

    /* Confirmed: the old character is copied whole before anything holds. */
    memcpy( ch->pcdata->learned, keep_learned, sizeof(keep_learned) );
    memcpy( ch->pcdata->group_known, keep_known, sizeof(keep_known) );
    ch->pcdata->guild = (sh_int) keep_guild;
    ch->train = (sh_int) keep_train;
    ch->practice = (sh_int) keep_prac;
    if ( !player_milestone_required( ch, ch, "guildswitch" ) )
    {
        dstring_free( &report );
        return;
    }
    dstring_free( &report );
    dstring_init_limit( &report, DSTRING_OUTPUT_MAX );
    guild_switch_apply( ch, new_guild, &report, &trains, &pracs );
    ch->train = sh_int_clamp( (long long) ch->train + trains );
    ch->practice = sh_int_clamp( (long long) ch->practice + pracs );
    ch->pcdata->guild_switched = TRUE;
    save_char_obj( ch );
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Guild switch: %s left the %s guild for the %s guild; "
                  "%d trains and %d practices returned.", ch->name,
                  get_guildname( keep_guild ), get_guildname( new_guild ), trains, pracs );
        log_string( buf );
        act( "$n tells you 'You are now a member of the $t guild.'",
             clerk, get_guildname( new_guild ), ch, TO_VICT );
        snprintf( buf, sizeof(buf), "%d train%s and %d practice%s are yours again.  GAINLIST shows "
                  "what the %s guild\n\rteaches.\n\r", trains, trains == 1 ? "" : "s",
                  pracs, pracs == 1 ? "" : "s", get_guildname( new_guild ) );
        send_to_char( buf, ch );
    }
    playlog_outcome( ch, "guild-switch", "success", get_guildname( new_guild ), NULL, NULL );
    dstring_free( &report );
}


/*
 * Monks and necromancers belong to their class's own guild, which takes
 * them in at level 6 (update.c). The clerk used to let one of level 3 to 5
 * JOIN the mages, clerics, thieves or warriors instead (review,
 * 2026-12-01), and then their own guildmaster refused them -- Provoke,
 * Still Mind and Corpse Burst out of reach. The clerk refuses them now
 * (spec_guild_clerk); one already placed wrongly is moved at login, from
 * level 6 (below it, update.c's own grant does it). What the other guild
 * gave is left as it is.
 */
void own_guild_login( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int own, was;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ( ch->class != CLASS_MONK && ch->class != CLASS_NECRO )
    ||   ch->level < 6 || ch->level >= LEVEL_IMMORTAL )
        return;
    own = ch->class == CLASS_MONK ? GUILD_MONK : GUILD_NECRO;
    if ( ch->pcdata->guild == own )
        return;
    was = ch->pcdata->guild;
    ch->pcdata->guild = (sh_int) own;
    snprintf( buf, sizeof(buf), "Guild: %s, a level %d %s, moved from the %s guild to the %s guild.",
              ch->name, ch->level, class_table[ch->class].name,
              was == GUILD_NONE ? "none" : get_guildname( was ), get_guildname( own ) );
    log_string( buf );
    snprintf( buf, sizeof(buf), "You belong to the %s guild, as every %s does; you are its member "
              "again,\n\rand its guildmaster will train you.\n\r",
              get_guildname( own ), class_table[ch->class].name );
    send_to_char( buf, ch );
    save_char_obj( ch );
}

/***************************************************************************
 * The new abilities' launch grant (owner, 2026-12-01).
 *
 * Every ability a release adds is a row of new_ability_table with the
 * release (NEW_ABILITIES_VERSION, merc.h) it came in. A character's file
 * keeps the last release it has had (`AbilVer`, case 'A'). At its first
 * login after a release, a character older than that release is given
 * each of that release's abilities its class and guild could GAIN (the
 * rules above: a trainer who serves them sells it) and whose level for its
 * class it has reached -- at 20%, free -- and is told so, with the rest and
 * who teaches them. A new character is only marked: it learns normally.
 * The mark is never reset, so a remort does not run it again. Which
 * releases it has had is kept exactly too (`AbilRel`, a bit each), and
 * every release with rows here that a character lacks is given -- so
 * releases may ship in any order (stage 3b went live before stage 4,
 * which brought the mask). A release
 * appends its rows here with its own number and raises
 * NEW_ABILITIES_VERSION to at least that number.
 ***************************************************************************/

#define LAUNCH_GRANT_PERCENT 20

static const struct
{
    const char *name;
    int         version;
} new_ability_table[] =
{
    /* Phase 1, 2026-12-01 */
    { "provoke",          1 },
    { "hamstring",        1 },
    { "sweeping strike",  1 },
    { "bulwark",          1 },
    { "headsman's blow",  1 },
    { "war cry",          1 },
    { "circle",           1 },
    { "throat jab",       1 },
    { "tumble",           1 },
    { "renewal",          1 },
    { "aegis",            1 },
    { "guardian angel",   1 },
    { "still mind",       1 },
    { "mana ward",        1 },
    { "corpse burst",     1 },
    /* Stage 3a, 2026-12-01: the heroes' escapes and powers, and Heroism
       (abilities_hero.c), all from Freddy the training guru. */
    { "frozen tomb",        2 },
    { "vanish",             2 },
    { "divine refuge",      2 },
    { "feign death",        2 },
    { "soul exchange",      2 },
    { "intimidating roar",  2 },
    { "last stand",         2 },
    { "spellsurge",         2 },
    { "hymn of renewal",    2 },
    { "shadow dance",       2 },
    { "bladestorm",         2 },
    { "touch of karma",     2 },
    { "seven-sided strike", 2 },
    { "army of the dead",   2 },
    { "heroism",            2 },
    /* Stage 3b, 2026-12-01: the trickery spells beside ventriloquate
       (abilities_trick.c), from Vesper the illusionist; a thief's smoke
       cloud from the thieves' guildmaster too. */
    { "lure",               3 },
    { "disguise",           3 },
    { "smoke cloud",        3 },
    /* Release 3 is stage 3b's. Stage 4, 2026-12-01 (abilities_mind.c):
       the mastery psionics and Ascendance. Nobody sells them, so the
       grant asks new_ability_qualifies, not GAIN's rules: a psionic power
       the remorts have given (psionic_known), Ascendance from the fifth
       remort. */
    { "psychic scream",     4 },
    { "dominate mind",      4 },
    { "psionic storm",      4 },
    { "ascendance",         4 },
    { NULL,               0 }
};

/* The skill a table row names, by its whole name. */
static int new_ability_sn( int row )
{
    int sn = skill_lookup( new_ability_table[row].name );

    return sn > 0 && !str_cmp( skill_table[sn].name, new_ability_table[row].name ) ? sn : -1;
}

/*
 * The releases a character has had, one bit each (AbilRel): bit r for
 * release r. A single number (AbilVer) could not say "4 but not 3", so a
 * release shipped after a higher one (stage 3b after stage 4) was skipped
 * by everybody already marked with the higher (review, 2026-12-01). Each
 * release missing from the mask is given, whatever order they came in:
 * a file at AbilVer 3 (stage 3b's grant had) is given release 4's rows,
 * one at AbilVer 2 releases 3 and 4.
 */
#define ABILITY_RELEASE_MAX  30

int new_ability_release_bit( int release )
{
    return release >= 1 && release <= ABILITY_RELEASE_MAX ? 1 << release : 0;
}

/* Every release from 1 to version: what a file marked AbilVer version,
   with no AbilRel, had. */
int abilities_release_upto( int version )
{
    int r, mask = 0;

    for ( r = 1; r <= version && r <= ABILITY_RELEASE_MAX; r++ )
        mask |= new_ability_release_bit( r );
    return mask;
}

/* The releases that have rows in this build, up to NEW_ABILITIES_VERSION. */
static int new_ability_releases( void )
{
    int row, mask = 0;

    for ( row = 0; new_ability_table[row].name != NULL; row++ )
        if ( new_ability_table[row].version <= NEW_ABILITIES_VERSION )
            mask |= new_ability_release_bit( new_ability_table[row].version );
    return mask;
}

/*
 * After a load: the mask squared with AbilVer. A file from before AbilRel
 * had every release up to its AbilVer; a mask never holds a release above
 * its AbilVer (the version is the newest release a grant ran for), and a
 * file with no AbilVer has had none. Silent.
 */
void abilities_release_load( CHAR_DATA *ch )
{
    int upto;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    if ( ch->pcdata->abilities_version <= 0 )
    {
        ch->pcdata->abilities_released = 0;
        return;
    }
    upto = abilities_release_upto( ch->pcdata->abilities_version );
    if ( ch->pcdata->abilities_released == 0 )
        ch->pcdata->abilities_released = upto;
    else
        ch->pcdata->abilities_released &= upto;
}

/* The release an ability came in (new_ability_table), or 0 for one the
   game always had. LEGACY gives one newer than a past life's record 20%. */
int new_ability_release( int sn )
{
    int row;

    if ( sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
        return 0;
    for ( row = 0; new_ability_table[row].name != NULL; row++ )
        if ( !str_cmp( new_ability_table[row].name, skill_table[sn].name ) )
            return new_ability_table[row].version;
    return 0;
}

/*
 * Whether the launch grant gives this character a row nobody sells
 * (stage 4): a psionic power is theirs once the remorts have given it --
 * psionic_login, just before, tops a remorted character up -- and
 * Ascendance from the fifth remort. Sold ones go by GAIN's rules.
 */
static bool new_ability_unsold( int sn )
{
    return is_psionic_sn( sn ) || sn == gsn_ascendance;
}

static bool new_ability_qualifies( CHAR_DATA *ch, int sn, const ABILITY_SOURCE *src )
{
    if ( sn == gsn_ascendance )
        return ch->pcdata->num_remorts >= REMORTS_FOR_ASCENDANCE;
    if ( is_psionic_sn( sn ) )
        return ch->pcdata->learned[sn] > 0;
    return src[sn].gm != ABILITY_NONE;
}

/* The trainer row that teaches sn (PRACTICE), for a grant's notice of an
   ability nobody sells; ABILITY_NONE if there is none. */
static int ability_teacher_row( int sn )
{
    int row, i;

    for ( row = 0; guildmaster_table[row].vnum != 0; row++ )
        for ( i = 0; i < MAX_TEACH && guildmaster_table[row].can_teach[i] != NULL; i++ )
            if ( !str_cmp( guildmaster_table[row].can_teach[i], skill_table[sn].name ) )
                return row;
    return ABILITY_NONE;
}

bool ability_gainable( int cls, int guild, int sn )
{
    static ABILITY_SOURCE src[MAX_SKILL];

    if ( sn <= 0 || sn >= MAX_SKILL || cls < 0 || cls >= MAX_CLASS )
        return FALSE;
    ability_sources_build( cls, guild, src );
    return src[sn].gm != ABILITY_NONE;
}

/***************************************************************************
 * What LEGACY asks (legacy.c, stage 4): a class's own abilities, and what
 * a character can learn in the life they are living.
 ***************************************************************************/

/* Groups sold to classes that are not their own: Dawn's arcane studies
   holds other classes' spells for the mage, thief and warrior. What a
   class bought there is not what that class was. */
static bool cross_class_group( int gn )
{
    return gn > 0 && group_table[gn].name != NULL
        && !str_cmp( group_table[gn].name, "arcane studies" );
}

/* The guild a class belongs to when it is nobody else's: its own. */
static int class_own_guild( int cls )
{
    switch ( cls )
    {
    case CLASS_MONK:  return GUILD_MONK;
    case CLASS_NECRO: return GUILD_NECRO;
    default:          return cls;   /* mage, cleric, thief, warrior */
    }
}

static void group_named( const char *name, bool *out )
{
    int gn;

    if ( name != NULL && ( gn = group_lookup( name ) ) >= 0 )
        group_skills( gn, out );
}

/*
 * A class's own abilities: what a character of that class in its own
 * guild is given (its basics, its default and guild groups, its weapons)
 * or could GAIN by GAIN's own rules -- a trainer who serves it selling a
 * group rated for it, or the skill alone -- leaving out groups sold
 * across classes (arcane studies). Only what the class has a level for
 * below immortal. Built once a class, after the world is loaded.
 */
bool ability_class_own( int cls, int sn )
{
    static bool own[MAX_CLASS][MAX_SKILL];
    static bool built[MAX_CLASS];

    if ( cls < 0 || cls >= MAX_CLASS || sn <= 0 || sn >= MAX_SKILL
    ||   skill_table[sn].name == NULL )
        return FALSE;
    if ( !built[cls] )
    {
        bool given[MAX_SKILL];
        int row, i, k;
        int guild = class_own_guild( cls );

        memset( given, 0, sizeof(given) );
        group_named( class_table[cls].base_group, given );
        group_named( class_table[cls].default_group, given );
        group_named( guild_group_name( guild ), given );
        for ( row = 0; guildmaster_table[row].vnum != 0; row++ )
        {
            const struct guildmaster_type *gm = &guildmaster_table[row];

            if ( !gm_serves_build( gm, cls, guild ) || get_mob_index( gm->vnum ) == NULL )
                continue;
            for ( i = 0; i < MAX_GAIN && gm->can_gain[i] != NULL; i++ )
            {
                int gn = group_lookup( gm->can_gain[i] );
                int one;

                if ( gn > 0 )
                {
                    if ( group_table[gn].rating[cls] > 0 && !cross_class_group( gn ) )
                        group_skills( gn, given );
                    continue;
                }
                if ( ( one = skill_lookup( gm->can_gain[i] ) ) > 0
                &&   skill_table[one].spell_fun == spell_null
                &&   skill_table[one].rating[cls] > 0 )
                    given[one] = TRUE;
            }
        }
        {
            sh_int *const prof_gsn[8] =
            {
                &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
                &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
            };

            for ( k = 0; k < 8; k++ )
                if ( class_table[cls].weapon_prof[k] > 0 && *prof_gsn[k] > 0 )
                    given[*prof_gsn[k]] = TRUE;
        }
        for ( k = 1; k < MAX_SKILL; k++ )
            own[cls][k] = given[k] && skill_table[k].name != NULL
                && skill_table[k].skill_level[cls] >= 0
                && skill_table[k].skill_level[cls] < LEVEL_IMMORTAL;
        built[cls] = TRUE;
    }
    return own[cls][sn];
}

/*
 * What this character can have in the life they are living, the way
 * anyone of their class, guild and race does -- given by their basics,
 * default, guild or race groups or their weapons, or theirs to GAIN --
 * and only what their class has a level for below immortal: out[sn] for
 * every skill at once (LEGACY asks of every ability).
 */
void ability_learnable_map( CHAR_DATA *ch, bool *out )
{
    static ABILITY_SOURCE src[MAX_SKILL];
    int i, sn, cls;

    memset( out, 0, sizeof(bool) * MAX_SKILL );
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    cls = ch->class;
    if ( cls < 0 || cls >= MAX_CLASS )
        return;
    ability_sources_build( cls, ch->pcdata->guild, src );
    group_named( "rom basics", out );
    group_named( class_table[cls].base_group, out );
    group_named( class_table[cls].default_group, out );
    group_named( guild_group_name( ch->pcdata->guild ), out );
    if ( ch->race >= 0 && ch->race < MAX_PC_RACE )
        for ( i = 0; i < 5 && pc_race_table[ch->race].skills[i] != NULL; i++ )
            group_named( pc_race_table[ch->race].skills[i], out );
    {
        sh_int *const prof_gsn[8] =
        {
            &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
            &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
        };

        for ( i = 0; i < 8; i++ )
            if ( *prof_gsn[i] > 0 && class_table[cls].weapon_prof[i] > 0 )
                out[*prof_gsn[i]] = TRUE;
    }
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        if ( src[sn].gm != ABILITY_NONE )
            out[sn] = TRUE;
        if ( skill_table[sn].name == NULL || skill_table[sn].skill_level[cls] < 0
        ||   skill_table[sn].skill_level[cls] >= LEVEL_IMMORTAL )
            out[sn] = FALSE;
    }
}

/*
 * Whether ch holds sn by right in this life, not only as a LEGACY pick:
 * given by their basics, default, guild or race groups or their weapons,
 * or in a group they know (GAINed). A pick that reopens because the class
 * can now have it keeps what was learned only then; otherwise it was the
 * pick alone, and a reopened pick with the ability kept as well would be
 * two picks for one life (review, 2026-12-01).
 */
bool ability_held_by_right( CHAR_DATA *ch, int sn )
{
    bool map[MAX_SKILL];
    int i, gn, cls;

    if ( IS_NPC(ch) || ch->pcdata == NULL || sn <= 0 || sn >= MAX_SKILL )
        return FALSE;
    if ( skill_granted( ch, sn ) )
        return TRUE;            /* staff gave it (legacy.c) */
    cls = ch->class;
    if ( cls < 0 || cls >= MAX_CLASS )
        return FALSE;
    memset( map, 0, sizeof(map) );
    group_named( "rom basics", map );
    group_named( class_table[cls].base_group, map );
    group_named( class_table[cls].default_group, map );
    group_named( guild_group_name( ch->pcdata->guild ), map );
    if ( ch->race >= 0 && ch->race < MAX_PC_RACE )
        for ( i = 0; i < 5 && pc_race_table[ch->race].skills[i] != NULL; i++ )
            group_named( pc_race_table[ch->race].skills[i], map );
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
        if ( ch->pcdata->group_known[gn] )
            group_skills( gn, map );
    {
        sh_int *const prof_gsn[8] =
        {
            &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
            &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
        };

        for ( i = 0; i < 8; i++ )
            if ( *prof_gsn[i] > 0 && class_table[cls].weapon_prof[i] > 0 )
                map[*prof_gsn[i]] = TRUE;
    }
    return map[sn];
}

bool ability_learnable_now( CHAR_DATA *ch, int sn )
{
    bool map[MAX_SKILL];

    if ( sn <= 0 || sn >= MAX_SKILL )
        return FALSE;
    ability_learnable_map( ch, map );
    return map[sn];
}

/* A group the grant completed is known, so GAIN does not sell it again. */
static void launch_mark_group( CHAR_DATA *ch, int gn )
{
    bool in_group[MAX_SKILL];
    int sn;

    if ( gn < 0 || gn >= MAX_GROUP || group_table[gn].name == NULL )
        return;
    memset( in_group, 0, sizeof(in_group) );
    group_skills( gn, in_group );
    for ( sn = 0; sn < MAX_SKILL; sn++ )
        if ( in_group[sn] && ch->pcdata->learned[sn] <= 0 )
            return;
    ch->pcdata->group_known[gn] = TRUE;
}

void abilities_launch_login( CHAR_DATA *ch, bool new_character )
{
    static ABILITY_SOURCE src[MAX_SKILL];
    char given[MAX_STRING_LENGTH];
    char buf[2 * MAX_STRING_LENGTH];
    char name[MAX_INPUT_LENGTH];
    char place[MAX_INPUT_LENGTH];
    char walk[MAX_INPUT_LENGTH];
    DString later;
    int was, missing, row, ngiven = 0, nlater = 0;
    int later_sn[64];

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    was = ch->pcdata->abilities_released;
    if ( was == 0 && ch->pcdata->abilities_version > 0 )
        was = abilities_release_upto( ch->pcdata->abilities_version );
    missing = new_ability_releases( ) & ~was;
    if ( missing == 0 )
        return;
    ch->pcdata->abilities_released = was | missing;
    if ( ch->pcdata->abilities_version < NEW_ABILITIES_VERSION )
        ch->pcdata->abilities_version = NEW_ABILITIES_VERSION;
    /* Born after it, or staff: marked, nothing given -- and the mark
       saved at once. A new character's first save came before it, so a
       crash before the next one left a file with no mark, and the next
       login showed the notice with nothing in it (review, 2026-12-01). */
    if ( new_character || ch->level >= LEVEL_IMMORTAL )
    {
        save_char_obj( ch );
        return;
    }

    ability_sources( ch, src );
    given[0] = '\0';
    dstring_init_limit( &later, DSTRING_OUTPUT_MAX );
    for ( row = 0; new_ability_table[row].name != NULL; row++ )
    {
        int sn = new_ability_sn( row );
        int level;

        if ( !( missing & new_ability_release_bit( new_ability_table[row].version ) )
        ||   new_ability_table[row].version > NEW_ABILITIES_VERSION
        ||   sn < 0 || !new_ability_qualifies( ch, sn, src ) )
            continue;
        level = skill_table[sn].skill_level[ch->class];
        if ( level < 0 || level >= LEVEL_IMMORTAL )
            continue;
        if ( level <= ch->level )
        {
            if ( ch->pcdata->learned[sn] < LAUNCH_GRANT_PERCENT )
                ch->pcdata->learned[sn] = LAUNCH_GRANT_PERCENT;
            if ( !new_ability_unsold( sn ) && src[sn].group != ABILITY_NONE )
                launch_mark_group( ch, src[sn].group );
            snprintf( buf, sizeof(buf), "%s{0C%s{00", ngiven > 0 ? ", " : "",
                      skill_table[sn].name );
            toc_strlcat( given, buf, sizeof(given) );
            ngiven++;
        }
        else if ( nlater < (int) ( sizeof(later_sn) / sizeof(later_sn[0]) ) )
        {
            /* In level order, below. */
            int k = nlater++;

            while ( k > 0 && skill_table[later_sn[k - 1]].skill_level[ch->class] > level )
            {
                later_sn[k] = later_sn[k - 1];
                k--;
            }
            later_sn[k] = sn;
        }
    }
    for ( row = 0; row < nlater; row++ )
    {
        int sn = later_sn[row];
        bool unsold = new_ability_unsold( sn );
        int teacher = unsold ? ability_teacher_row( sn ) : src[sn].gm;
        bool grouped = !unsold && src[sn].group != ABILITY_NONE;

        if ( teacher != ABILITY_NONE )
            trainer_where( teacher, name, sizeof(name), place, sizeof(place),
                           walk, sizeof(walk) );
        else
        {
            toc_strlcpy( name, "nobody", sizeof(name) );
            walk[0] = '\0';
        }
        /* One nobody sells is held already and opens at its level. */
        if ( unsold )
            snprintf( buf, sizeof(buf), "   {0C%s{00 at level %d (yours; practise it) -- %s%s%s\n\r",
                      skill_table[sn].name, skill_table[sn].skill_level[ch->class],
                      name, walk[0] != '\0' ? ", WALKTO " : "", walk );
        else
            snprintf( buf, sizeof(buf), "   {0C%s{00 at level %d%s%s%s -- %s%s%s\n\r",
                      skill_table[sn].name, skill_table[sn].skill_level[ch->class],
                      grouped ? " (GAIN " : "",
                      grouped ? group_table[src[sn].group].name : "",
                      grouped ? ")" : "",
                      name, walk[0] != '\0' ? ", WALKTO " : "", walk );
        dstring_append_cstr( &later, buf );
    }

    /* A character who had an earlier release's grant is told in a few
       lines: the banner is for the first. */
    if ( was != 0 )
    {
        if ( ngiven > 0 )
        {
            snprintf( buf, sizeof(buf),
                      "\n\r{0FNew abilities are yours, at %d%%, free:{00 %s.\n\r",
                      LAUNCH_GRANT_PERCENT, given );
            send_to_char( buf, ch );
        }
        if ( nlater > 0 )
        {
            snprintf( buf, sizeof(buf), "%s{0F%d more new abilit%s yours to GAIN as you level.{00\n\r",
                      ngiven > 0 ? "" : "\n\r", nlater, nlater == 1 ? "y is" : "ies are" );
            send_to_char( buf, ch );
        }
        if ( ngiven > 0 || nlater > 0 )
            send_to_char( "HELP NEW ABILITIES lists them, with their trainers.\n\r\n\r", ch );
        dstring_free( &later );
        snprintf( buf, sizeof(buf), "Launch grant (abilities v%d) to %s: %d given, %d later.",
                  NEW_ABILITIES_VERSION, ch->name, ngiven, nlater );
        log_string( buf );
        save_char_obj( ch );
        return;
    }

    send_to_char( "\n\r{0D*=============================================================*{00\n\r"
                  "{0D|{00  {0F         NEW ABILITIES HAVE ARRIVED IN TIMES OF CHAOS{00     {0D|{00\n\r"
                  "{0D*=============================================================*{00\n\r", ch );
    if ( ngiven > 0 )
    {
        snprintf( buf, sizeof(buf),
                  "{0FYours now, at %d%%, free -- no trains, practices or gold:{00\n\r"
                  "   %s\n\r"
                  "   PRACTICE them further at their trainers like any other.\n\r",
                  LAUNCH_GRANT_PERCENT, given );
        send_to_char( buf, ch );
    }
    else
        send_to_char( "{0FNone of them is yours yet at your level.{00\n\r", ch );
    if ( nlater > 0 )
    {
        send_to_char( "{0FStill to come as you level -- GAIN them from:{00\n\r", ch );
        send_to_char( dstring_cstr( &later ), ch );
    }
    send_to_char( "{0FHELP NEW ABILITIES{00 lists every one, with its class, level and "
                  "trainer.\n\r", ch );
    send_to_char( "New with them: the {0FBESTIARY{00, every kind of creature in each "
                  "area (HELP BESTIARY).\n\r\n\r", ch );
    dstring_free( &later );

    snprintf( buf, sizeof(buf), "Launch grant (abilities v%d) to %s: %d given, %d later.",
              NEW_ABILITIES_VERSION, ch->name, ngiven, nlater );
    log_string( buf );
    save_char_obj( ch );
}

/*
 * The immortal full kit, undone (review, 2026-12-01). grant_full_kit
 * (handler.c) raises every skill to 100 from level 66 and remembers what
 * each one it raised was; below 66 full_kit_revoke puts each back. Before
 * there were snapshots a demotion kept the lot: at 65 skill_level_reached
 * lets through every other-class skill whose table level is 62, so a
 * demoted necromancer bashed and cast fireball at 100% for good.
 */

/* Every skill ch could hold without staff: what GAIN sells their class
   and guild, the groups a character of theirs is given (rom basics, the
   class's base and default, the guild's, the race's), the groups they
   know, their class's weapons, recall, and what any class may be given
   (psionics, shadowmeld, a warrior/warrior's hero's grip). */
static void kit_legit_skills( CHAR_DATA *ch, bool *legit )
{
    static ABILITY_SOURCE src[MAX_SKILL];
    const char *given[4 + 5];
    sh_int *const weapon_gsn[8] =
    {
        &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
        &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
    };
    int ngiven = 0, i, sn, gn;

    memset( legit, 0, sizeof(bool) * MAX_SKILL );
    if ( ch->class < 0 || ch->class >= MAX_CLASS )
        return;
    ability_sources_build( ch->class, ch->pcdata->guild, src );
    for ( sn = 0; sn < MAX_SKILL; sn++ )
        if ( src[sn].gm != ABILITY_NONE || is_psionic_sn( sn ) || skill_granted( ch, sn ) )
            legit[sn] = TRUE;

    given[ngiven++] = "rom basics";
    given[ngiven++] = class_table[ch->class].base_group;
    given[ngiven++] = class_table[ch->class].default_group;
    if ( ( given[ngiven] = guild_group_name( ch->pcdata->guild ) ) != NULL )
        ngiven++;
    if ( ch->race >= 0 && ch->race < MAX_PC_RACE )
        for ( i = 0; i < 5 && pc_race_table[ch->race].skills[i] != NULL; i++ )
            given[ngiven++] = pc_race_table[ch->race].skills[i];
    for ( i = 0; i < ngiven; i++ )
    {
        if ( given[i] == NULL )
            continue;
        if ( ( sn = skill_lookup( given[i] ) ) >= 0 )
            legit[sn] = TRUE;
        else if ( ( gn = group_lookup( given[i] ) ) >= 0 )
            group_skills( gn, legit );
    }
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
        if ( ch->pcdata->group_known[gn] )
            group_skills( gn, legit );
    for ( i = 0; i < 8; i++ )
        if ( class_table[ch->class].weapon_prof[i] > 0 && *weapon_gsn[i] > 0 )
            legit[*weapon_gsn[i]] = TRUE;
    if ( gsn_recall > 0 )
        legit[gsn_recall] = TRUE;
    if ( gsn_shadowmeld > 0 )
        legit[gsn_shadowmeld] = TRUE;
    if ( gsn_heros_grip > 0 && is_warrior_warrior( ch ) )
        legit[gsn_heros_grip] = TRUE;
}

/* Below 66: each skill the kit raised back to what it was, and the marks
   cleared. A group GAINed while the kit held its skills at 100 shows only
   in group_known; what GAIN gives (1%) is kept for its skills. Returns how
   many were put back. */
int full_kit_revoke( CHAR_DATA *ch )
{
    bool in_known[MAX_SKILL];
    int sn, gn, n = 0;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    memset( in_known, 0, sizeof(in_known) );
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
        if ( ch->pcdata->group_known[gn] )
            group_skills( gn, in_known );
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        int was;

        if ( !ch->pcdata->kit_raised[sn] )
            continue;
        was = ch->pcdata->kit_prior[sn];
        if ( was <= 0 && in_known[sn] )
            was = 1;
        ch->pcdata->learned[sn] = (sh_int) URANGE( 0, was, 100 );
        ch->pcdata->kit_raised[sn] = false;
        ch->pcdata->kit_prior[sn] = 0;
        n++;
    }
    return n;
}

/* A file from before snapshots (no KitVer). At 66 or more it held the kit
   with nothing remembered: each kit skill at 100 that nothing of theirs
   gives (kit_legit_skills) is marked the kit's, from 0; one something
   does give is kept as it stands -- what they had before is not known,
   and taking it would strip what they could have learned. Below 66 it
   may have been demoted with the kit: KIT_REPAIR_MIN or more such skills
   at 100 is the kit's mark, and those are taken, logged by name. Fewer
   are left as they are and logged for staff (SET SKILL gives one too). */
static void full_kit_legacy( CHAR_DATA *ch )
{
    static bool legit[MAX_SKILL];
    char names[MAX_STRING_LENGTH];
    char buf[MAX_STRING_LENGTH + 200];
    int sn, n = 0;

    kit_legit_skills( ch, legit );
    names[0] = '\0';
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( full_kit_skill( sn ) && !legit[sn] && ch->pcdata->learned[sn] >= 100 )
        {
            n++;
            if ( names[0] != '\0' )
                toc_strlcat( names, ", ", sizeof(names) );
            toc_strlcat( names, skill_table[sn].name, sizeof(names) );
        }
    if ( n == 0 )
        return;

    if ( has_full_kit( ch ) )
    {
        for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
            if ( full_kit_skill( sn ) && !legit[sn] && ch->pcdata->learned[sn] >= 100 )
            {
                ch->pcdata->kit_raised[sn] = true;
                ch->pcdata->kit_prior[sn] = 0;
            }
        snprintf( buf, sizeof(buf), "Kit snapshot: %s (level %d) held the kit before "
                  "snapshots; %d skills no source of theirs gives are marked the kit's.",
                  ch->name, ch->level, n );
        log_string( buf );
        return;
    }

    if ( n < KIT_REPAIR_MIN )
    {
        snprintf( buf, sizeof(buf), "Kit check: %s (level %d) holds %d skills at 100 that "
                  "no source of theirs gives, too few to be the kit; left as they are: %s",
                  ch->name, ch->level, n, names );
        log_string( buf );
        return;
    }
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( full_kit_skill( sn ) && !legit[sn] && ch->pcdata->learned[sn] >= 100 )
            ch->pcdata->learned[sn] = 0;
    snprintf( buf, sizeof(buf), "Kit repair: %s (level %d) kept the immortal kit below %d; "
              "%d skills no source of theirs gives were taken: %s",
              ch->name, ch->level, LEVEL_FULL_KIT, n, names );
    log_string( buf );
    wizinfo( "Kit repair: a character kept the immortal kit below its level; see the log.",
             LEVEL_IMMORTAL );
    send_to_char( "The skills and spells the immortal kit gave you are gone with it.\n\r", ch );
}

/* At login, after the launch grant: a file without a snapshot gets one
   (or its repair), then the kit is granted from 66 and undone below. */
void full_kit_login( CHAR_DATA *ch, bool new_character )
{
    bool changed = false;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    if ( ch->pcdata->kit_version < KIT_SNAPSHOT_VERSION )
    {
        if ( !new_character )
            full_kit_legacy( ch );
        ch->pcdata->kit_version = KIT_SNAPSHOT_VERSION;
        changed = true;
    }
    if ( has_full_kit( ch ) )
        grant_full_kit( ch );
    else if ( full_kit_revoke( ch ) > 0 )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Kit: %s logged in at level %d with the kit's "
                  "skills; each put back.", ch->name, ch->level );
        log_string( buf );
        changed = true;
    }
    if ( changed )
        save_char_obj( ch );
}

/* Whether sn is a real player-usable skill or spell (skipping slot 0,
   internal -1/rating-0 engine skills like socket/petrify/set bonus,
   monster/affect-only >= LEVEL_IMMORTAL entries, and dead gsn_phase). */
static bool sset_playable_skill( int sn )
{
    int cls;

    if ( sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
        return false;
    if ( gsn_phase > 0 && sn == gsn_phase )
        return false;
    for ( cls = 0; cls < MAX_CLASS; cls++ )
        if ( skill_table[sn].skill_level[cls] >= 1
        &&   skill_table[sn].skill_level[cls] < LEVEL_IMMORTAL
        &&   skill_table[sn].rating[cls] > 0 )
            return true;
    return false;
}

/* Populate out[MAX_SKILL] for SET SKILL <name> all|class|regular|psionics.
   Returns the number of skills marked true. */
int abilities_sset_mask( CHAR_DATA *ch, int mode, bool *out )
{
    int sn, count = 0;

    memset( out, 0, sizeof(bool) * MAX_SKILL );
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;

    if ( mode == SSET_MODE_ALL )
    {
        for ( sn = 0; sn < MAX_SKILL; sn++ )
            if ( sset_playable_skill( sn ) )
            {
                out[sn] = true;
                count++;
            }
        return count;
    }

    if ( mode == SSET_MODE_PSIONICS )
    {
        for ( sn = 0; sn < MAX_SKILL; sn++ )
            if ( sset_playable_skill( sn ) && is_psionic_sn( sn ) )
            {
                out[sn] = true;
                count++;
            }
        return count;
    }

    if ( mode == SSET_MODE_CLASS || mode == SSET_MODE_REGULAR )
    {
        static ABILITY_SOURCE src[MAX_SKILL];
        static bool candidate[MAX_SKILL];
        const char *given[4 + 5];
        sh_int *const weapon_gsn[8] =
        {
            &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
            &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
        };
        int cls = ch->class;
        int ngiven = 0, i, gn;

        if ( cls < 0 || cls >= MAX_CLASS )
            return 0;
        memset( candidate, 0, sizeof(candidate) );
        ability_sources_build( cls, ch->pcdata->guild, src );
        for ( sn = 0; sn < MAX_SKILL; sn++ )
            if ( src[sn].gm != ABILITY_NONE )
                candidate[sn] = true;

        given[ngiven++] = "rom basics";
        given[ngiven++] = class_table[cls].base_group;
        given[ngiven++] = class_table[cls].default_group;
        if ( ( given[ngiven] = guild_group_name( ch->pcdata->guild ) ) != NULL )
            ngiven++;
        if ( ch->race >= 0 && ch->race < MAX_PC_RACE )
            for ( i = 0; i < 5 && pc_race_table[ch->race].skills[i] != NULL; i++ )
                given[ngiven++] = pc_race_table[ch->race].skills[i];
        for ( i = 0; i < ngiven; i++ )
        {
            if ( given[i] == NULL )
                continue;
            if ( ( sn = skill_lookup( given[i] ) ) >= 0 )
                candidate[sn] = true;
            else if ( ( gn = group_lookup( given[i] ) ) >= 0 )
                group_skills( gn, candidate );
        }
        for ( i = 0; i < 8; i++ )
            if ( class_table[cls].weapon_prof[i] > 0 && *weapon_gsn[i] > 0 )
                candidate[*weapon_gsn[i]] = true;
        if ( gsn_recall > 0 )
            candidate[gsn_recall] = true;
        if ( gsn_heros_grip > 0 && is_warrior_warrior( ch ) )
            candidate[gsn_heros_grip] = true;

        for ( sn = 0; sn < MAX_SKILL; sn++ )
        {
            int lvl;

            if ( !candidate[sn] || !sset_playable_skill( sn ) || is_psionic_sn( sn ) )
                continue;
            if ( ( gsn_shadowmeld > 0 && sn == gsn_shadowmeld )
            ||   ( gsn_ascendance > 0 && sn == gsn_ascendance ) )
                continue;
            lvl = skill_table[sn].skill_level[cls];
            if ( lvl < 1 || lvl >= LEVEL_IMMORTAL )
                continue;
            if ( mode == SSET_MODE_REGULAR )
            {
                if ( lvl >= LEVEL_HERO )
                    continue;
                if ( src[sn].gm != ABILITY_NONE
                &&   guildmaster_table[src[sn].gm].vnum == MOB_VNUM_TRAINING_GURU )
                    continue;
            }
            out[sn] = true;
            count++;
        }
        return count;
    }

    return 0;
}
