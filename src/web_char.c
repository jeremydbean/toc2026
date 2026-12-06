/*
 * Website character creation, options, prompt, and password helpers.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "magic.h"
#include "web_char.h"

static const char *const stat_keys[MAX_STATS] =
{
    "str", "int", "wis", "dex", "con", "lck"
};

static const char *const weapon_keys[8] =
{
    "sword", "dagger", "spear", "mace", "axe", "flail", "whip", "polearm"
};

static const char *size_name( int size )
{
    switch ( size )
    {
    case SIZE_TINY:   return "tiny";
    case SIZE_SMALL:  return "small";
    case SIZE_MEDIUM: return "medium";
    case SIZE_LARGE:  return "large";
    case SIZE_HUGE:   return "huge";
    case SIZE_GIANT:  return "giant";
    default:          return "medium";
    }
}

static const char *stat_key_name( int stat_idx )
{
    if ( stat_idx >= 0 && stat_idx < MAX_STATS )
        return stat_keys[stat_idx];
    return "str";
}

static void json_str( FILE *out, const char *s )
{
    const unsigned char *p;

    fputc( '"', out );
    if ( s != NULL )
    {
        for ( p = (const unsigned char *) s; *p != '\0'; p++ )
        {
            switch ( *p )
            {
            case '"':  fputs( "\\\"", out ); break;
            case '\\': fputs( "\\\\", out ); break;
            case '\b': fputs( "\\b",  out ); break;
            case '\f': fputs( "\\f",  out ); break;
            case '\n': fputs( "\\n",  out ); break;
            case '\r': fputs( "\\r",  out ); break;
            case '\t': fputs( "\\t",  out ); break;
            default:
                if ( *p < 0x20 )
                    fprintf( out, "\\u%04x", (unsigned int) *p );
                else
                    fputc( (int) *p, out );
                break;
            }
        }
    }
    fputc( '"', out );
}

static void json_trimmed_str( FILE *out, const char *s )
{
    char buf[128];
    size_t len;

    toc_strlcpy( buf, s != NULL ? s : "", sizeof(buf) );
    len = strlen( buf );
    while ( len > 0 && isspace( (unsigned char) buf[len - 1] ) )
        buf[--len] = '\0';
    json_str( out, buf );
}

static void json_bit_words( FILE *out, const char *words )
{
    const char *p = words;
    bool first = true;

    fputc( '[', out );
    if ( p != NULL && strcmp( p, "none" ) != 0 )
    {
        while ( *p != '\0' )
        {
            char tok[64];
            size_t n = 0;

            while ( *p == ' ' )
                p++;
            if ( *p == '\0' )
                break;
            while ( *p != '\0' && *p != ' ' && n + 1 < sizeof(tok) )
                tok[n++] = *p++;
            tok[n] = '\0';
            if ( !first )
                fputs( ", ", out );
            json_str( out, tok );
            first = false;
        }
    }
    fputc( ']', out );
}

static void json_race_affects( FILE *out, long aff )
{
    static const struct
    {
        long bit;
        const char *name;
    } aff_names[] =
    {
        { AFF_INFRARED,      "infrared"      },
        { AFF_DETECT_INVIS,  "detect invis"  },
        { AFF_DETECT_HIDDEN, "detect hidden" },
        { AFF_DETECT_MAGIC,  "detect magic"  },
        { AFF_DETECT_EVIL,   "detect evil"   },
        { AFF_FLYING,        "flying"        },
        { AFF_SNEAK,         "sneak"         },
        { AFF_HIDE,          "hide"          },
        { AFF_REGENERATION,  "regeneration"  },
        { AFF_SANCTUARY,     "sanctuary"     },
        { AFF_HASTE,         "haste"         },
        { AFF_PASS_DOOR,     "pass door"     },
        { 0,                 NULL            }
    };
    int i;
    bool first = true;

    fputc( '[', out );
    for ( i = 0; aff_names[i].name != NULL; i++ )
    {
        if ( ( aff & aff_names[i].bit ) != 0 )
        {
            if ( !first )
                fputs( ", ", out );
            json_str( out, aff_names[i].name );
            first = false;
        }
    }
    fputc( ']', out );
}

static bool group_contains_skill( int gn, const char *skill_name, int depth )
{
    int i;

    if ( gn < 0 || gn >= MAX_GROUP || group_table[gn].name == NULL || depth > 4 )
        return false;

    for ( i = 0; i < MAX_IN_GROUP; i++ )
    {
        const char *member = group_table[gn].spells[i];
        int sub_gn;

        if ( member == NULL || member[0] == '\0' )
            break;
        if ( !str_cmp( member, skill_name ) )
            return true;
        sub_gn = group_lookup( member );
        if ( sub_gn >= 0 && group_contains_skill( sub_gn, skill_name, depth + 1 ) )
            return true;
    }
    return false;
}

static bool class_starts_with_skill( int cls, const char *skill_name )
{
    const char *starts[3];
    int i;

    starts[0] = "rom basics";
    starts[1] = class_table[cls].base_group;
    starts[2] = class_table[cls].default_group;

    for ( i = 0; i < 3; i++ )
    {
        int gn = group_lookup( starts[i] );

        if ( gn >= 0 && group_contains_skill( gn, skill_name, 0 ) )
            return true;
    }
    return false;
}

struct class_skill_entry
{
    int sn;
    int level;
    int rating;
};

static int compare_class_skill_entry( const void *a, const void *b )
{
    const struct class_skill_entry *sa = (const struct class_skill_entry *) a;
    const struct class_skill_entry *sb = (const struct class_skill_entry *) b;

    if ( sa->level != sb->level )
        return sa->level - sb->level;
    return strcmp( skill_table[sa->sn].name, skill_table[sb->sn].name );
}

bool web_dump_creation_data( FILE *out )
{
    int r, c, i, w, sn, gn;
    bool first_outer;

    if ( out == NULL )
        return false;

    fputs( "{\n", out );

    /* stats */
    fputs( "  \"stats\": [", out );
    for ( i = 0; i < MAX_STATS; i++ )
    {
        if ( i > 0 )
            fputs( ", ", out );
        json_str( out, stat_keys[i] );
    }
    fputs( "],\n", out );

    /* luck_roll */
    fprintf( out, "  \"luck_roll\": {\"min\": %d, \"max\": %d},\n",
             LUCK_ROLL_MIN, LUCK_ROLL_MAX );

    /* weapons */
    fputs( "  \"weapons\": [", out );
    for ( w = 0; w < 8; w++ )
    {
        if ( w > 0 )
            fputs( ", ", out );
        json_str( out, weapon_keys[w] );
    }
    fputs( "],\n", out );

    /* races */
    fputs( "  \"races\": [\n", out );
    first_outer = true;
    for ( r = 1; r < MAX_PC_RACE && pc_race_table[r].name != NULL; r++ )
    {
        int race_idx = race_lookup( pc_race_table[r].name );
        bool first;

        if ( race_idx <= 0 || !race_table[race_idx].pc_race )
            continue;

        if ( !first_outer )
            fputs( ",\n", out );
        first_outer = false;

        fputs( "    {\n", out );
        fputs( "      \"name\": ", out );
        json_str( out, pc_race_table[r].name );
        fputs( ",\n      \"who_name\": ", out );
        json_trimmed_str( out, pc_race_table[r].who_name );
        fprintf( out, ",\n      \"points\": %d,\n", (int) pc_race_table[r].points );
        fputs( "      \"size\": ", out );
        json_str( out, size_name( pc_race_table[r].size ) );

        fputs( ",\n      \"stats\": {", out );
        for ( i = 0; i < MAX_STATS; i++ )
        {
            if ( i > 0 )
                fputs( ", ", out );
            json_str( out, stat_keys[i] );
            fprintf( out, ": %d", (int) pc_race_table[r].stats[i] );
        }
        fputs( "},\n      \"max_stats\": {", out );
        for ( i = 0; i < MAX_STATS; i++ )
        {
            if ( i > 0 )
                fputs( ", ", out );
            json_str( out, stat_keys[i] );
            fprintf( out, ": %d", (int) pc_race_table[r].max_stats[i] );
        }
        fputs( "},\n      \"bonus_skills\": [", out );
        first = true;
        for ( i = 0; i < 5; i++ )
        {
            const char *sk = pc_race_table[r].skills[i];
            if ( sk == NULL || sk[0] == '\0' )
                break;
            if ( !first )
                fputs( ", ", out );
            json_str( out, sk );
            first = false;
        }
        fputs( "],\n      \"affects\": ", out );
        json_race_affects( out, race_table[race_idx].aff );
        fputs( ",\n      \"imm\": ", out );
        json_bit_words( out, imm_bit_name( race_table[race_idx].imm ) );
        fputs( ",\n      \"res\": ", out );
        json_bit_words( out, res_bit_name( race_table[race_idx].res ) );
        fputs( ",\n      \"vuln\": ", out );
        json_bit_words( out, vuln_bit_name( race_table[race_idx].vuln ) );

        fputs( ",\n      \"class_mult\": {", out );
        for ( c = 0; c < MAX_CLASS; c++ )
        {
            if ( c > 0 )
                fputs( ", ", out );
            json_str( out, class_table[c].name );
            fprintf( out, ": %d", (int) pc_race_table[r].class_mult[c] );
        }
        fputs( "},\n      \"refused_classes\": {", out );
        first = true;
        for ( c = 0; c < MAX_CLASS; c++ )
        {
            const char *why = class_race_refusal( c, race_idx );
            if ( why != NULL )
            {
                if ( !first )
                    fputs( ", ", out );
                json_str( out, class_table[c].name );
                fputs( ": ", out );
                json_str( out, why );
                first = false;
            }
        }
        fputs( "}\n    }", out );
    }
    fputs( "\n  ],\n", out );

    /* classes */
    fputs( "  \"classes\": [\n", out );
    for ( c = 0; c < MAX_CLASS; c++ )
    {
        struct class_skill_entry skills[MAX_SKILL];
        size_t nskills = 0;
        bool first;

        if ( c > 0 )
            fputs( ",\n", out );

        fputs( "    {\n", out );
        fputs( "      \"name\": ", out );
        json_str( out, class_table[c].name );
        fputs( ",\n      \"who_name\": ", out );
        json_trimmed_str( out, class_table[c].who_name );
        fputs( ",\n      \"prime_stat\": ", out );
        json_str( out, stat_key_name( class_table[c].attr_prime ) );
        fprintf( out, ",\n      \"skill_adept\": %d,\n", (int) class_table[c].skill_adept );
        fprintf( out, "      \"thac0_00\": %d,\n", (int) class_table[c].thac0_00 );
        fprintf( out, "      \"thac0_32\": %d,\n", (int) class_table[c].thac0_32 );
        fprintf( out, "      \"hp_min\": %d,\n", (int) class_table[c].hp_min );
        fprintf( out, "      \"hp_max\": %d,\n", (int) class_table[c].hp_max );
        fprintf( out, "      \"fmana\": %s,\n", class_table[c].fMana ? "true" : "false" );
        fputs( "      \"base_group\": ", out );
        json_str( out, class_table[c].base_group );
        fputs( ",\n      \"default_group\": ", out );
        json_str( out, class_table[c].default_group );

        fputs( ",\n      \"weapon_prof\": {", out );
        for ( w = 0; w < 8; w++ )
        {
            if ( w > 0 )
                fputs( ", ", out );
            json_str( out, weapon_keys[w] );
            fprintf( out, ": %d", (int) class_table[c].weapon_prof[w] );
        }
        fputs( "},\n      \"allowed_races\": [", out );
        first = true;
        for ( r = 1; r < MAX_PC_RACE && pc_race_table[r].name != NULL; r++ )
        {
            int race_idx = race_lookup( pc_race_table[r].name );
            if ( race_idx <= 0 || !race_table[race_idx].pc_race )
                continue;
            if ( class_race_refusal( c, race_idx ) == NULL )
            {
                if ( !first )
                    fputs( ", ", out );
                json_str( out, pc_race_table[r].name );
                first = false;
            }
        }
        fputs( "],\n      \"refused_races\": {", out );
        first = true;
        for ( r = 1; r < MAX_PC_RACE && pc_race_table[r].name != NULL; r++ )
        {
            int race_idx = race_lookup( pc_race_table[r].name );
            const char *why;
            if ( race_idx <= 0 || !race_table[race_idx].pc_race )
                continue;
            why = class_race_refusal( c, race_idx );
            if ( why != NULL )
            {
                if ( !first )
                    fputs( ", ", out );
                json_str( out, pc_race_table[r].name );
                fputs( ": ", out );
                json_str( out, why );
                first = false;
            }
        }
        fputs( "},\n      \"skills\": [\n", out );

        for ( sn = 1; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        {
            int lvl = skill_table[sn].skill_level[c];

            if ( lvl >= 1 && lvl < LEVEL_IMMORTAL )
            {
                skills[nskills].sn     = sn;
                skills[nskills].level  = lvl;
                skills[nskills].rating = skill_table[sn].rating[c];
                nskills++;
            }
        }
        qsort( skills, nskills, sizeof(skills[0]), compare_class_skill_entry );

        for ( i = 0; i < (int) nskills; i++ )
        {
            const struct skill_type *sk = &skill_table[skills[i].sn];
            bool first_g = true;

            if ( i > 0 )
                fputs( ",\n", out );
            fputs( "        {\"name\": ", out );
            json_str( out, sk->name );
            fprintf( out, ", \"level\": %d, \"rating\": %d, \"is_spell\": %s, \"min_mana\": %d, \"starting\": %s, \"groups\": [",
                     skills[i].level,
                     skills[i].rating,
                     sk->spell_fun != spell_null ? "true" : "false",
                     (int) sk->min_mana,
                     class_starts_with_skill( c, sk->name ) ? "true" : "false" );
            for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
            {
                if ( group_contains_skill( gn, sk->name, 0 ) )
                {
                    if ( !first_g )
                        fputs( ", ", out );
                    json_str( out, group_table[gn].name );
                    first_g = false;
                }
            }
            fputs( "]}", out );
        }
        fputs( "\n      ]\n    }", out );
    }
    fputs( "\n  ],\n", out );

    /* refusals */
    fputs( "  \"refusals\": [\n", out );
    first_outer = true;
    for ( r = 1; r < MAX_PC_RACE && pc_race_table[r].name != NULL; r++ )
    {
        int race_idx = race_lookup( pc_race_table[r].name );
        if ( race_idx <= 0 || !race_table[race_idx].pc_race )
            continue;
        for ( c = 0; c < MAX_CLASS; c++ )
        {
            const char *why = class_race_refusal( c, race_idx );
            if ( why != NULL )
            {
                if ( !first_outer )
                    fputs( ",\n", out );
                first_outer = false;
                fputs( "    {\"race\": ", out );
                json_str( out, pc_race_table[r].name );
                fputs( ", \"class\": ", out );
                json_str( out, class_table[c].name );
                fputs( ", \"reason\": ", out );
                json_str( out, why );
                fputc( '}', out );
            }
        }
    }
    fputs( "\n  ],\n", out );

    /* sexes */
    fputs( "  \"sexes\": [\n", out );
    fputs( "    {\"code\": \"m\", \"name\": \"Male\"},\n", out );
    fputs( "    {\"code\": \"f\", \"name\": \"Female\"},\n", out );
    fputs( "    {\"code\": \"n\", \"name\": \"Neutral\"}\n", out );
    fputs( "  ],\n", out );

    /* alignments */
    fputs( "  \"alignments\": [\n", out );
    fputs( "    {\"code\": \"g\", \"name\": \"Good\", \"value\": 750, \"summary\": \"faster healing, stronger holy damage\"},\n", out );
    fputs( "    {\"code\": \"n\", \"name\": \"Neutral\", \"value\": 0, \"summary\": \"balanced: holy and negative damage hurt you less\"},\n", out );
    fputs( "    {\"code\": \"e\", \"name\": \"Evil\", \"value\": -750, \"summary\": \"your weapon blows drain life, stronger negative damage\"}\n", out );
    fputs( "  ],\n", out );

    /* groups */
    fputs( "  \"groups\": [\n", out );
    first_outer = true;
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
    {
        bool first_m = true;

        if ( !first_outer )
            fputs( ",\n", out );
        first_outer = false;

        fputs( "    {\"name\": ", out );
        json_str( out, group_table[gn].name );
        fputs( ", \"ratings\": {", out );
        for ( c = 0; c < MAX_CLASS; c++ )
        {
            if ( c > 0 )
                fputs( ", ", out );
            json_str( out, class_table[c].name );
            fprintf( out, ": %d", (int) group_table[gn].rating[c] );
        }
        fputs( "}, \"members\": [", out );
        for ( i = 0; i < MAX_IN_GROUP; i++ )
        {
            const char *member = group_table[gn].spells[i];
            if ( member == NULL || member[0] == '\0' )
                break;
            if ( !first_m )
                fputs( ", ", out );
            json_str( out, member );
            first_m = false;
        }
        fputs( "]}", out );
    }
    fputs( "\n  ],\n", out );

    /* prompt metadata (single source of truth from prompt_codes + col_table) */
    fputs( "  \"prompt\": {\n", out );
    fputs( "    \"default\": ", out );
    json_str( out, default_prompt_text() );
    fprintf( out, ",\n    \"max_length\": %d,\n", PROMPT_MAX_LENGTH );
    fputs( "    \"codes\": [\n", out );
    for ( i = 0; prompt_codes[i].code != NULL; i++ )
    {
        if ( i > 0 )
            fputs( ",\n", out );
        fputs( "      {\"code\": ", out );
        json_str( out, prompt_codes[i].code );
        fputs( ", \"description\": ", out );
        json_str( out, prompt_codes[i].what );
        fputc( '}', out );
    }
    fputs( "\n    ],\n    \"color_codes\": [\n", out );
    fputs( "      {\"code\": \"{00\", \"name\": \"reset\", \"default_color\": \"plain\", \"immortal\": false}", out );
    for ( i = 0; col_table[i].name != NULL; i++ )
    {
        char hex_code[8];
        int def_idx = col_table[i].def;
        const char *def_name = ( def_idx >= 0 && def_idx < color_display_count() )
            ? col_disp_table[def_idx].type
            : "plain";

        snprintf( hex_code, sizeof(hex_code), "{%02X", (unsigned int) ( col_table[i].num & 0xff ) );
        fputs( ",\n      {\"code\": ", out );
        json_str( out, hex_code );
        fputs( ", \"name\": ", out );
        json_str( out, col_table[i].name );
        fputs( ", \"default_color\": ", out );
        json_str( out, def_name );
        fprintf( out, ", \"immortal\": %s}", col_table[i].imm_only ? "true" : "false" );
    }
    fputs( "\n    ]\n  },\n", out );

    /* defaults (matches load_char_obj in save.c & clear_char in db.c) */
    fputs( "  \"defaults\": {\n", out );
    fputs( "    \"act\": [\"nosummon\", \"autoassist\", \"autoexit\", \"autoloot\", \"autosac\", \"autogold\", \"autosplit\"],\n", out );
    fputs( "    \"comm\": [\"combine\", \"prompt\"],\n", out );
    fputs( "    \"color\": true,\n", out );
    fprintf( out, "    \"lines\": %d,\n", PAGELEN );
    fputs( "    \"wimpy\": 0,\n", out );
    fputs( "    \"screenreader\": false,\n", out );
    fputs( "    \"combat_verbosity\": \"full\",\n", out );
    fputs( "    \"tutorial\": true\n", out );
    fputs( "  }\n", out );

    fputs( "}\n", out );
    return ferror( out ) == 0;
}

/*
 * Shared character-creation helpers (used by both nanny() and web_create).
 */

bool char_create_name_is_npc( const char *name )
{
    extern MOB_INDEX_DATA *mob_index_hash[MAX_KEY_HASH];
    MOB_INDEX_DATA *pMobIndex;
    int iHash;

    if ( name == NULL || name[0] == '\0' )
        return false;

    for ( iHash = 0; iHash < MAX_KEY_HASH; iHash++ )
    {
        for ( pMobIndex = mob_index_hash[iHash];
              pMobIndex != NULL;
              pMobIndex = pMobIndex->next )
        {
            if ( is_name( name, pMobIndex->player_name ) )
                return true;
        }
    }
    return false;
}

void char_create_apply_race( CHAR_DATA *ch, int race )
{
    int i;

    ch->race = (sh_int) race;
    for ( i = 0; i < MAX_STATS; i++ )
        ch->perm_stat[i] = pc_race_table[race].stats[i];
    /* Luck is no race's: low, and nothing but chance (owner, 2026-12-03). */
    ch->perm_stat[STAT_LCK] = (sh_int) luck_creation_roll();
    ch->affected_by |= (int) race_table[race].aff;
    ch->imm_flags   = ch->imm_flags | race_table[race].imm;
    ch->res_flags   = ch->res_flags | race_table[race].res;
    ch->vuln_flags  = ch->vuln_flags | race_table[race].vuln;
    ch->form        = race_table[race].form;
    ch->parts       = race_table[race].parts;

    for ( i = 0; i < 5; i++ )
    {
        if ( pc_race_table[race].skills[i] == NULL )
            break;
        group_add( ch, pc_race_table[race].skills[i], FALSE );
    }
    ch->pcdata->points = pc_race_table[race].points;
    ch->size = pc_race_table[race].size;
}

void char_create_apply_sex( CHAR_DATA *ch, int sex )
{
    ch->sex = (sh_int) sex;
    ch->pcdata->true_sex = (sh_int) sex;
}

void char_create_apply_class_skills( CHAR_DATA *ch, int iClass, int alignment )
{
    ch->class     = (sh_int) iClass;
    ch->alignment = (sh_int) alignment;

    group_add( ch, "rom basics", FALSE );
    group_add( ch, class_table[ch->class].base_group, FALSE );
    group_add( ch, class_table[ch->class].default_group, FALSE );
    apply_class_and_guild_skills( ch );
}

void char_create_finalize_level1( CHAR_DATA *ch )
{
    char empty_arg[1] = "";

    color_update_defaults( ch, false );
    reset_char( ch );

    ch->level    = 1;
    ch->exp      = 0;
    ch->hit      = ch->max_hit;
    ch->mana     = ch->max_mana;
    ch->move     = ch->max_move;
    ch->train    = 3;
    ch->practice = 5;
    set_class_title( ch, true );
    do_outfit( ch, empty_arg );
    /* On for every character made from now (tutorial.c); after
       the outfit, so the starting kit is no "first thing". */
    tutorial_new_character( ch );
}
