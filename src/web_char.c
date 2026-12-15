/*
 * Website character creation, options, prompt, and password helpers.
 */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "magic.h"
#include "password.h"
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
    /* Start caught up on existing notes so brand-new characters don't face
       a backlog of old notes; notes posted afterward (even in the same
       second) still arrive as unread. */
    for ( NOTE_DATA *pnote = note_list; pnote != NULL; pnote = pnote->next )
        note_mark_read( ch, pnote );
}

void char_create_send_welcome( CHAR_DATA *ch )
{
    char topic[32];
    int save_lines;

    send_to_char( "\n\r", ch );
    save_lines = ch->lines;
    ch->lines = 0; /* bypass pager -- player can't press Enter yet */
    toc_strlcpy( topic, "NEWBIE INFO", sizeof(topic) );
    do_help( ch, topic );
    ch->lines = save_lines;
    /* Mudlet's listing asks that a game's interface be named at
       character creation with the way to turn it off (2026-11-07). */
    send_to_char( "\n\r{0E[Mudlet]{00 Playing in Mudlet? The Times of Chaos interface -- map,\n\r"
                  "gauges and chat -- installs itself. Type {0FTOCGUI OFF{00 to hide it and\n\r"
                  "{0FTOCGUI ON{00 to bring it back. HELP MUDLET says more.\n\r", ch );
    send_to_char( "\n\r", ch );
}

/* ------------------------------------------------------------------ */
/* Web queue payload decoding, result JSON, and validation helpers.    */
/* ------------------------------------------------------------------ */

static void json_escape_into( char *dst, size_t dst_size, const char *src )
{
    size_t pos = 0;
    const unsigned char *p;

    if ( dst == NULL || dst_size == 0 )
        return;
    if ( src == NULL )
    {
        dst[0] = '\0';
        return;
    }

    for ( p = (const unsigned char *) src; *p != '\0' && pos + 2 < dst_size; p++ )
    {
        if ( *p == '"' || *p == '\\' )
        {
            if ( pos + 3 >= dst_size )
                break;
            dst[pos++] = '\\';
            dst[pos++] = (char) *p;
        }
        else if ( *p == '\n' || *p == '\r' || *p == '\t' )
        {
            dst[pos++] = ' ';
        }
        else if ( *p >= 0x20 && *p < 0x7f )
        {
            dst[pos++] = (char) *p;
        }
    }
    dst[pos] = '\0';
}

void web_result_ok( const char *id )
{
    web_result_write( id, "{\"ok\":true}\n" );
}

void web_result_error( const char *id, const char *message )
{
    char escaped[512];
    char body[640];

    json_escape_into( escaped, sizeof(escaped),
                      message != NULL && message[0] != '\0' ? message : "Request failed." );
    snprintf( body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}\n", escaped );
    web_result_write( id, body );
}

static int hex_nibble( char c )
{
    if ( c >= '0' && c <= '9' ) return c - '0';
    if ( c >= 'a' && c <= 'f' ) return 10 + ( c - 'a' );
    if ( c >= 'A' && c <= 'F' ) return 10 + ( c - 'A' );
    return -1;
}

bool web_hex_decode( const char *hex, char *out, size_t out_size )
{
    size_t len, i, pos = 0;

    if ( hex == NULL || out == NULL || out_size == 0 )
        return false;

    len = strlen( hex );
    if ( ( len & 1u ) != 0 || ( len / 2u ) >= out_size )
        return false;

    for ( i = 0; i < len; i += 2u )
    {
        int hi = hex_nibble( hex[i] );
        int lo = hex_nibble( hex[i + 1u] );
        unsigned char byte;

        if ( hi < 0 || lo < 0 )
            return false;
        byte = (unsigned char) ( ( hi << 4 ) | lo );
        if ( byte == '\0' )
            return false;
        out[pos++] = (char) byte;
    }
    out[pos] = '\0';
    return true;
}

bool web_kv_get( const char *payload, const char *key, char *out, size_t out_size )
{
    size_t klen;
    const char *p;

    if ( out != NULL && out_size > 0 )
        out[0] = '\0';
    if ( payload == NULL || key == NULL || key[0] == '\0' || out == NULL || out_size == 0 )
        return false;

    klen = strlen( key );
    p = payload;
    while ( *p != '\0' )
    {
        const char *eol = strchr( p, '\n' );
        size_t line_len = eol != NULL ? (size_t) ( eol - p ) : strlen( p );

        if ( line_len > klen && p[klen] == '=' && strncmp( p, key, klen ) == 0 )
        {
            const char *val = p + klen + 1u;
            size_t vlen = line_len - klen - 1u;

            if ( vlen > 0 && val[vlen - 1u] == '\r' )
                vlen--;
            if ( vlen >= out_size )
                return false;
            memcpy( out, val, vlen );
            out[vlen] = '\0';
            return true;
        }

        if ( eol == NULL )
            break;
        p = eol + 1;
    }
    return false;
}

static bool is_itoa64_char( char c )
{
    return ( c >= '0' && c <= '9' )
        || ( c >= 'A' && c <= 'Z' )
        || ( c >= 'a' && c <= 'z' )
        || c == '.' || c == '/';
}

/*
 * Strict SHA-512 crypt hash check: "$6$[rounds=N$]<salt>$<86-char digest>".
 * Refuses plaintext, DES, legacy ".8" salts, bad characters, and tildes.
 */
bool web_pwdhash_valid( const char *hash )
{
    const char *p;
    size_t total_len, salt_len = 0, digest_len = 0;

    if ( hash == NULL )
        return false;
    total_len = strlen( hash );
    /* Minimum: "$6$" (3) + 1-char salt (1) + "$" (1) + 86-char digest (86) = 91. */
    if ( total_len < 91 || total_len >= PASSWORD_HASH_MAX )
        return false;
    if ( strchr( hash, '~' ) != NULL )
        return false;
    if ( strncmp( hash, "$6$", 3 ) != 0 )
        return false;

    p = hash + 3;
    if ( strncmp( p, "rounds=", 7 ) == 0 )
    {
        char *end = NULL;
        unsigned long rounds;

        if ( !isdigit( (unsigned char) p[7] ) )
            return false;
        errno = 0;
        rounds = strtoul( p + 7, &end, 10 );
        if ( errno != 0 || end == NULL || *end != '$'
          || rounds < 1000UL || rounds > 999999999UL )
            return false;
        p = end + 1;
    }

    /* Salt: 1..16 itoa64 chars, never starting with '.' (reserved for legacy DES). */
    if ( *p == '.' || *p == '$' || *p == '\0' )
        return false;
    while ( *p != '\0' && *p != '$' )
    {
        if ( !is_itoa64_char( *p ) )
            return false;
        salt_len++;
        p++;
    }
    if ( salt_len < 1 || salt_len > 16 || *p != '$' )
        return false;
    p++;

    /* Digest: exactly 86 itoa64 chars. */
    while ( *p != '\0' )
    {
        if ( !is_itoa64_char( *p ) )
            return false;
        digest_len++;
        p++;
    }
    return digest_len == 86;
}

static bool web_prompt_validate( const char *format, char *err, size_t err_size )
{
    const unsigned char *p;

    if ( format == NULL )
    {
        if ( err != NULL && err_size > 0 )
            toc_strlcpy( err, "Invalid prompt.", err_size );
        return false;
    }

    if ( strlen( format ) > PROMPT_MAX_LENGTH )
    {
        if ( err != NULL && err_size > 0 )
        {
            char msg[128];
            snprintf( msg, sizeof(msg), "Prompt cannot exceed %d characters.", PROMPT_MAX_LENGTH );
            toc_strlcpy( err, msg, err_size );
        }
        return false;
    }

    for ( p = (const unsigned char *) format; *p != '\0'; p++ )
    {
        if ( *p < 0x20 || *p >= 0x7f )
        {
            if ( err != NULL && err_size > 0 )
                toc_strlcpy( err, "Prompt may only contain printable ASCII characters.", err_size );
            return false;
        }
    }

    return true;
}

bool web_prompt_apply( CHAR_DATA *ch, const char *format, char *err, size_t err_size )
{
    if ( ch == NULL || !web_prompt_validate( format, err, err_size ) )
        return false;

    prompt_store( ch, format );
    return true;
}

static bool web_payload_expired( const char *payload, char *err, size_t err_size )
{
    char val[32];
    char *end = NULL;
    long exp;

    if ( !web_kv_get( payload, "expires", val, sizeof(val) ) || val[0] == '\0' )
        return false;

    errno = 0;
    exp = strtol( val, &end, 10 );
    if ( errno != 0 || end == val || *end != '\0' || exp <= 0 )
    {
        toc_strlcpy( err, "Invalid request expiry.", err_size );
        return true;
    }
    if ( (long) current_time > exp )
    {
        toc_strlcpy( err, "That website request expired before the game could run it. Please try again.", err_size );
        return true;
    }
    return false;
}

static bool parse_bool_flag( const char *val, bool *out )
{
    if ( !strcmp( val, "1" ) || !str_cmp( val, "true" ) || !str_cmp( val, "on" ) )
    {
        *out = true;
        return true;
    }
    if ( !strcmp( val, "0" ) || !str_cmp( val, "false" ) || !str_cmp( val, "off" ) )
    {
        *out = false;
        return true;
    }
    return false;
}

static bool apply_act_option( CHAR_DATA *ch, const char *payload, const char *key,
                              long bit, bool invert, bool commit, char *err, size_t err_size )
{
    char val[32];
    bool on;

    if ( !web_kv_get( payload, key, val, sizeof(val) ) )
        return true;
    if ( !parse_bool_flag( val, &on ) )
    {
        char msg[128];
        snprintf( msg, sizeof(msg), "Invalid value for option %.32s.", key );
        toc_strlcpy( err, msg, err_size );
        return false;
    }
    if ( !commit )
        return true;
    if ( invert )
        on = !on;
    if ( on )
        SET_BIT( ch->act, bit );
    else
        REMOVE_BIT( ch->act, bit );
    return true;
}

static bool apply_comm_option( CHAR_DATA *ch, const char *payload, const char *key,
                               long bit, bool commit, char *err, size_t err_size )
{
    char val[32];
    bool on;

    if ( !web_kv_get( payload, key, val, sizeof(val) ) )
        return true;
    if ( !parse_bool_flag( val, &on ) )
    {
        char msg[128];
        snprintf( msg, sizeof(msg), "Invalid value for option %.32s.", key );
        toc_strlcpy( err, msg, err_size );
        return false;
    }
    if ( !commit )
        return true;
    if ( on )
        SET_BIT( ch->comm, bit );
    else
        REMOVE_BIT( ch->comm, bit );
    return true;
}

static bool process_options_kv( CHAR_DATA *ch, const char *payload, bool commit,
                                char *err, size_t err_size )
{
    char val[MAX_INPUT_LENGTH];
    bool on;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || payload == NULL )
        return false;

    if ( !apply_act_option( ch, payload, "autoassist",    PLR_AUTOASSIST,     false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "autoexit",      PLR_AUTOEXIT,       false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "autogold",      PLR_AUTOGOLD,       false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "autoloot",      PLR_AUTOLOOT,       false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "autosac",       PLR_AUTOSAC,        false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "autosplit",     PLR_AUTOSPLIT,      false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "nosummon",      PLR_NOSUMMON,       false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "nofollow",      PLR_NOFOLLOW,       false, commit, err, err_size ) ) return false;
    if ( !apply_act_option( ch, payload, "damagenumbers", PLR_DAMAGE_NUMBERS, false, commit, err, err_size ) ) return false;
    /* noloot ON means PLR_CANLOOT is cleared (corpse protected). */
    if ( !apply_act_option( ch, payload, "noloot",        PLR_CANLOOT,        true,  commit, err, err_size ) ) return false;

    if ( !apply_comm_option( ch, payload, "brief",     COMM_BRIEF,   commit, err, err_size ) ) return false;
    if ( !apply_comm_option( ch, payload, "compact",   COMM_COMPACT, commit, err, err_size ) ) return false;
    if ( !apply_comm_option( ch, payload, "combine",   COMM_COMBINE, commit, err, err_size ) ) return false;
    if ( !apply_comm_option( ch, payload, "prompt_on", COMM_PROMPT,  commit, err, err_size ) ) return false;

    if ( web_kv_get( payload, "color", val, sizeof(val) ) )
    {
        if ( !parse_bool_flag( val, &on ) )
        {
            toc_strlcpy( err, "Invalid value for option color.", err_size );
            return false;
        }
        if ( commit )
        {
            ch->pcdata->color = on;
            if ( on )
                color_update_defaults( ch, false );
        }
    }

    if ( web_kv_get( payload, "color_defaults", val, sizeof(val) ) )
    {
        if ( !parse_bool_flag( val, &on ) )
        {
            toc_strlcpy( err, "Invalid value for option color_defaults.", err_size );
            return false;
        }
        if ( commit && on )
        {
            ch->pcdata->color = true;
            color_update_defaults( ch, true );
        }
    }

    if ( web_kv_get( payload, "screenreader", val, sizeof(val) ) )
    {
        if ( !parse_bool_flag( val, &on ) )
        {
            toc_strlcpy( err, "Invalid value for option screenreader.", err_size );
            return false;
        }
        if ( commit )
            ch->pcdata->screenreader = on;
    }

    if ( web_kv_get( payload, "combat", val, sizeof(val) ) )
    {
        int level;
        if ( !str_cmp( val, "full" ) )
            level = 0;
        else if ( !str_cmp( val, "brief" ) )
            level = 1;
        else if ( !str_cmp( val, "quiet" ) )
            level = 2;
        else
        {
            toc_strlcpy( err, "Combat verbosity must be full, brief, or quiet.", err_size );
            return false;
        }
        if ( commit )
            ch->pcdata->combat_verbosity = level;
    }

    if ( web_kv_get( payload, "scroll", val, sizeof(val) ) )
    {
        int lines = 0;
        if ( !parse_int( val, 0, 100, &lines ) || ( lines != 0 && lines < 10 ) )
        {
            toc_strlcpy( err, "Scroll lines must be 0 (off) or between 10 and 100.", err_size );
            return false;
        }
        if ( commit )
            ch->lines = ( lines == 0 ) ? 0 : ( lines - 2 );
    }

    if ( web_kv_get( payload, "wimpy", val, sizeof(val) ) )
    {
        int wimpy = 0;
        int max_wimpy = ch->max_hit / 2;
        if ( !parse_int( val, 0, 100000, &wimpy ) || wimpy > max_wimpy )
        {
            char msg[128];
            snprintf( msg, sizeof(msg), "Wimpy must be between 0 and %d.", max_wimpy );
            toc_strlcpy( err, msg, err_size );
            return false;
        }
        if ( commit )
            ch->wimpy = wimpy;
    }

    if ( web_kv_get( payload, "tutorial", val, sizeof(val) ) )
    {
        if ( !parse_bool_flag( val, &on ) )
        {
            toc_strlcpy( err, "Invalid value for option tutorial.", err_size );
            return false;
        }
        if ( commit )
            ch->pcdata->tutorial_on = on;
    }

    if ( web_kv_get( payload, "prompt", val, sizeof(val) ) )
    {
        if ( commit )
        {
            if ( !web_prompt_apply( ch, val, err, err_size ) )
                return false;
        }
        else if ( !web_prompt_validate( val, err, err_size ) )
        {
            return false;
        }
    }

    return true;
}

/* Two-pass atomic application: validate every option before mutating ch. */
bool web_apply_options_kv( CHAR_DATA *ch, const char *payload, char *err, size_t err_size )
{
    if ( !process_options_kv( ch, payload, false, err, err_size ) )
        return false;
    return process_options_kv( ch, payload, true, err, err_size );
}

static void sanitize_log_label( const char *src, char *dst, size_t dst_size )
{
    size_t pos = 0;
    const char *p;

    if ( src == NULL || src[0] == '\0' )
    {
        toc_strlcpy( dst, "website", dst_size );
        return;
    }
    for ( p = src; *p != '\0' && pos + 1 < dst_size; p++ )
    {
        if ( isalnum( (unsigned char) *p ) || *p == '_' || *p == '-' || *p == '.' )
            dst[pos++] = *p;
    }
    dst[pos] = '\0';
    if ( dst[0] == '\0' )
        toc_strlcpy( dst, "website", dst_size );
}

void web_action_create( const char *id, const char *hex_payload )
{
    extern bool newlock;
    char payload[2048];
    char raw_name[64];
    char pwdhash[PASSWORD_HASH_MAX + 8];
    char race_str[32];
    char sex_str[16];
    char class_str[32];
    char align_str[16];
    char actor_raw[64];
    char actor[64];
    char host[128];
    char renamed_to[MAX_INPUT_LENGTH];
    char err[256];
    char logline[MAX_STRING_LENGTH];
    int race, iClass, sex, alignment;
    int presence;
    const char *refusal;
    DESCRIPTOR_DATA standin;
    CHAR_DATA *ch;
    ROOM_INDEX_DATA *school;
    bool found;

    if ( !web_hex_decode( hex_payload, payload, sizeof(payload) ) )
    {
        web_result_error( id, "Malformed character creation request." );
        return;
    }

    err[0] = '\0';
    if ( web_payload_expired( payload, err, sizeof(err) ) )
    {
        memset( payload, 0, sizeof(payload) );
        web_result_error( id, err );
        return;
    }

    if ( !web_kv_get( payload, "name",    raw_name,  sizeof(raw_name) )
      || !web_kv_get( payload, "pwdhash", pwdhash,   sizeof(pwdhash) )
      || !web_kv_get( payload, "race",    race_str,  sizeof(race_str) )
      || !web_kv_get( payload, "sex",     sex_str,   sizeof(sex_str) )
      || !web_kv_get( payload, "class",   class_str, sizeof(class_str) )
      || !web_kv_get( payload, "align",   align_str, sizeof(align_str) ) )
    {
        web_result_error( id, "Missing required character creation field." );
        return;
    }

    web_kv_get( payload, "actor", actor_raw, sizeof(actor_raw) );
    sanitize_log_label( actor_raw, actor, sizeof(actor) );
    web_kv_get( payload, "host", host, sizeof(host) );

    /* Password hash must be a valid SHA-512 crypt string (never plaintext). */
    if ( !web_pwdhash_valid( pwdhash ) )
    {
        web_result_error( id, "Invalid password hash format." );
        return;
    }

    /* Name validation: exact same checks as nanny() CON_GET_NAME + new_name_still_free. */
    if ( raw_name[0] == '\0' )
    {
        web_result_error( id, "Name is required." );
        return;
    }
    raw_name[0] = (char) UPPER( (unsigned char) raw_name[0] );
    if ( !check_parse_name( raw_name ) )
    {
        web_result_error( id, "Illegal character name. Use 2-12 letters, no reserved words or adjacent capitals." );
        return;
    }
    if ( !rename_ledger_known() )
    {
        web_result_error( id, "Names cannot be checked right now; please try again shortly." );
        return;
    }
    if ( rename_retired( raw_name )
      || rename_current_name( raw_name, renamed_to, sizeof(renamed_to) ) )
    {
        web_result_error( id, "That name is not available; choose another." );
        return;
    }
    presence = player_file_presence( raw_name );
    if ( presence == PLAYER_FILE_PRESENT )
    {
        web_result_error( id, "That name is already taken." );
        return;
    }
    if ( presence != PLAYER_FILE_ABSENT )
    {
        web_result_error( id, "Could not verify that name right now; try again." );
        return;
    }
    if ( char_create_name_is_npc( raw_name ) )
    {
        web_result_error( id, "That name belongs to an NPC; choose another." );
        return;
    }
    if ( web_name_held_elsewhere( raw_name ) )
    {
        web_result_error( id, "That name is currently in use; choose another." );
        return;
    }
    if ( newlock )
    {
        web_result_error( id, "The game is currently newlocked; new characters cannot be created right now." );
        return;
    }
    if ( host[0] != '\0' && web_host_banned_newbies( host ) )
    {
        web_result_error( id, "New characters are not allowed from your address." );
        return;
    }

    /* Race, sex, class, race x class refusal, alignment. */
    race = race_lookup( race_str );
    if ( race <= 0 || race >= MAX_PC_RACE || !race_table[race].pc_race )
    {
        web_result_error( id, "Invalid race." );
        return;
    }

    if ( !str_cmp( sex_str, "m" ) || !str_cmp( sex_str, "male" ) )
        sex = SEX_MALE;
    else if ( !str_cmp( sex_str, "f" ) || !str_cmp( sex_str, "female" ) )
        sex = SEX_FEMALE;
    else if ( !str_cmp( sex_str, "n" ) || !str_cmp( sex_str, "neutral" ) )
        sex = SEX_NEUTRAL;
    else
    {
        web_result_error( id, "Invalid sex." );
        return;
    }

    iClass = class_lookup( class_str );
    if ( iClass < 0 || iClass >= MAX_CLASS )
    {
        web_result_error( id, "Invalid class." );
        return;
    }

    refusal = class_race_refusal( iClass, race );
    if ( refusal != NULL )
    {
        web_result_error( id, refusal );
        return;
    }

    if ( !str_cmp( align_str, "g" ) || !str_cmp( align_str, "good" ) )
        alignment = 750;
    else if ( !str_cmp( align_str, "n" ) || !str_cmp( align_str, "neutral" ) )
        alignment = 0;
    else if ( !str_cmp( align_str, "e" ) || !str_cmp( align_str, "evil" ) )
        alignment = -750;
    else
    {
        web_result_error( id, "Invalid alignment." );
        return;
    }

    /* Allocate fresh character through load_char_obj with a registered stand-in desc. */
    memset( &standin, 0, sizeof(standin) );
    mem_standin_begin( &standin, MEMTRACK_KIND_DESC );
    found = load_char_obj( &standin, raw_name );
    ch = standin.character;
    if ( found || ch == NULL || ch->pcdata == NULL )
    {
        if ( ch != NULL )
        {
            SET_DESC_REF( ch, desc, NULL );
            free_char( ch );
        }
        SET_CHAR_REF( (&standin), character, NULL );
        mem_standin_end( &standin );
        web_result_error( id, found ? "That name is already taken." : "Could not allocate character." );
        return;
    }

    /* Store the pre-hashed SHA-512 password; wipe stack copy after duplicating. */
    free_string( ch->pcdata->pwd );
    ch->pcdata->pwd = str_dup( pwdhash );
    memset( pwdhash, 0, sizeof(pwdhash) );

    char_create_apply_race( ch, race );
    char_create_apply_sex( ch, sex );
    char_create_apply_class_skills( ch, iClass, alignment );
    char_create_finalize_level1( ch );
    /* Show NEWBIE INFO and the Mudlet notice on their first real login. */
    ch->pcdata->web_welcome = true;

    school = get_room_index( ROOM_VNUM_SCHOOL );
    ch->in_room = school != NULL ? school : get_room_index( ROOM_VNUM_TEMPLE );

    err[0] = '\0';
    if ( !web_apply_options_kv( ch, payload, err, sizeof(err) ) )
    {
        memset( payload, 0, sizeof(payload) );
        ch->in_room = NULL;
        SET_DESC_REF( ch, desc, NULL );
        SET_CHAR_REF( (&standin), character, NULL );
        mem_standin_end( &standin );
        free_char( ch );
        web_result_error( id, err[0] != '\0' ? err : "Invalid character option." );
        return;
    }
    memset( payload, 0, sizeof(payload) );

    SET_DESC_REF( ch, desc, NULL );
    SET_CHAR_REF( (&standin), character, NULL );
    mem_standin_end( &standin );

    /* Final race check right before saving, matching new_name_still_free(). */
    if ( web_name_held_elsewhere( ch->name )
      || rename_retired( ch->name )
      || player_file_presence( ch->name ) != PLAYER_FILE_ABSENT )
    {
        ch->in_room = NULL;
        free_char( ch );
        web_result_error( id, "That name was taken while creating your character." );
        return;
    }

    /* New-character identity & release markers (matches CON_READ_MOTD). */
    recovery_player_login( ch, true );
    player_identity_login( ch, true );
    player_fixes_login( ch, true );
    abilities_launch_login( ch, true );
    bestiary_login( ch, true );
    update_alert_login( ch, true );
    full_kit_login( ch, true );

    if ( !save_char_obj( ch ) )
    {
        ch->in_room = NULL;
        free_char( ch );
        web_result_error( id, "Could not save the new character; please try again." );
        return;
    }

    snprintf( logline, sizeof(logline),
              "Web character created: %s (%s %s) by account %s.",
              ch->name, pc_race_table[ch->race].name,
              class_table[ch->class].name, actor );
    log_string( logline );
    wizinfo( logline, LEVEL_IMMORTAL );
    record_login( ch->name, host[0] != '\0' ? host : "website", "new" );

    ch->in_room = NULL;
    free_char( ch );
    web_result_ok( id );
}

static bool web_valid_player_name( const char *name )
{
    size_t i, len;

    if ( name == NULL )
        return false;
    len = strlen( name );
    if ( len < 2 || len > 12 )
        return false;
    for ( i = 0; i < len; i++ )
    {
        unsigned char c = (unsigned char) name[i];
        if ( !( ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' ) ) )
            return false;
    }
    return true;
}

void web_action_options( const char *id, const char *hex_payload )
{
    char payload[2048];
    char raw_name[64];
    char cap_name[64];
    char actor_raw[64];
    char actor[64];
    char err[256];
    char logline[MAX_STRING_LENGTH];
    CHAR_DATA *target;
    DESCRIPTOR_DATA offline_desc;
    const char *why = NULL;
    bool logging_in = false;
    bool offline = false;

    if ( !web_hex_decode( hex_payload, payload, sizeof(payload) ) )
    {
        web_result_error( id, "Malformed options request." );
        return;
    }

    err[0] = '\0';
    if ( web_payload_expired( payload, err, sizeof(err) ) )
    {
        web_result_error( id, err );
        return;
    }

    if ( !web_kv_get( payload, "name", raw_name, sizeof(raw_name) )
      || !web_valid_player_name( raw_name ) )
    {
        web_result_error( id, "Invalid character name." );
        return;
    }
    toc_strlcpy( cap_name, capitalize( raw_name ), sizeof(cap_name) );

    web_kv_get( payload, "actor", actor_raw, sizeof(actor_raw) );
    sanitize_log_label( actor_raw, actor, sizeof(actor) );

    target = player_in_game( cap_name, &logging_in );
    if ( logging_in )
    {
        web_result_error( id, "That character is logging in right now; try again in a moment." );
        return;
    }
    if ( target == NULL )
    {
        player_unarchive( cap_name );
        target = offline_player_load( &offline_desc, cap_name, &why );
        if ( target == NULL )
        {
            web_result_error( id, why != NULL ? why : "Character not found." );
            return;
        }
        offline = true;
    }

    if ( IS_NPC(target) || target->pcdata == NULL )
    {
        if ( offline )
            extract_char( target, true );
        web_result_error( id, "Character cannot be updated." );
        return;
    }

    err[0] = '\0';
    if ( !web_apply_options_kv( target, payload, err, sizeof(err) ) )
    {
        if ( offline )
            extract_char( target, true );
        web_result_error( id, err[0] != '\0' ? err : "Invalid option value." );
        return;
    }

    if ( !save_char_obj( target ) )
    {
        if ( offline )
            extract_char( target, true );
        web_result_error( id, "Could not save character options right now." );
        return;
    }

    if ( !offline && target->desc != NULL )
        send_to_char( "Your game options were updated from the website.\n\r", target );

    snprintf( logline, sizeof(logline),
              "Web options updated for %s (%s) by account %s.",
              target->name, offline ? "offline" : "online", actor );
    log_string( logline );
    wizinfo( logline, LEVEL_IMMORTAL );

    if ( offline )
        extract_char( target, true );
    web_result_ok( id );
}

void web_action_prompt( const char *id, const char *hex_payload )
{
    char payload[2048];
    char raw_name[64];
    char cap_name[64];
    char prompt_str[MAX_INPUT_LENGTH];
    char actor_raw[64];
    char actor[64];
    char err[256];
    char logline[MAX_STRING_LENGTH];
    CHAR_DATA *target;
    DESCRIPTOR_DATA offline_desc;
    const char *why = NULL;
    bool logging_in = false;
    bool offline = false;

    if ( !web_hex_decode( hex_payload, payload, sizeof(payload) ) )
    {
        web_result_error( id, "Malformed prompt request." );
        return;
    }

    err[0] = '\0';
    if ( web_payload_expired( payload, err, sizeof(err) ) )
    {
        web_result_error( id, err );
        return;
    }

    if ( !web_kv_get( payload, "name", raw_name, sizeof(raw_name) )
      || !web_valid_player_name( raw_name ) )
    {
        web_result_error( id, "Invalid character name." );
        return;
    }
    if ( !web_kv_get( payload, "prompt", prompt_str, sizeof(prompt_str) ) )
    {
        web_result_error( id, "Missing prompt field." );
        return;
    }
    toc_strlcpy( cap_name, capitalize( raw_name ), sizeof(cap_name) );

    web_kv_get( payload, "actor", actor_raw, sizeof(actor_raw) );
    sanitize_log_label( actor_raw, actor, sizeof(actor) );

    target = player_in_game( cap_name, &logging_in );
    if ( logging_in )
    {
        web_result_error( id, "That character is logging in right now; try again in a moment." );
        return;
    }
    if ( target == NULL )
    {
        player_unarchive( cap_name );
        target = offline_player_load( &offline_desc, cap_name, &why );
        if ( target == NULL )
        {
            web_result_error( id, why != NULL ? why : "Character not found." );
            return;
        }
        offline = true;
    }

    if ( IS_NPC(target) || target->pcdata == NULL )
    {
        if ( offline )
            extract_char( target, true );
        web_result_error( id, "Character prompt cannot be updated." );
        return;
    }

    err[0] = '\0';
    if ( !web_prompt_apply( target, prompt_str, err, sizeof(err) ) )
    {
        if ( offline )
            extract_char( target, true );
        web_result_error( id, err[0] != '\0' ? err : "Invalid prompt." );
        return;
    }

    if ( !save_char_obj( target ) )
    {
        if ( offline )
            extract_char( target, true );
        web_result_error( id, "Could not save prompt right now." );
        return;
    }

    if ( !offline && target->desc != NULL )
        send_to_char( "Your prompt was updated from the website.\n\r", target );

    snprintf( logline, sizeof(logline),
              "Web prompt updated for %s (%s) by account %s.",
              target->name, offline ? "offline" : "online", actor );
    log_string( logline );
    wizinfo( logline, LEVEL_IMMORTAL );

    if ( offline )
        extract_char( target, true );
    web_result_ok( id );
}

void web_action_password( const char *id, const char *hex_payload )
{
    char payload[2048];
    char raw_name[64];
    char cap_name[64];
    char pwdhash[PASSWORD_HASH_MAX + 8];
    char actor_raw[64];
    char actor[64];
    char fname[MAX_INPUT_LENGTH];
    char tmpname[MAX_INPUT_LENGTH];
    char linebuf[4096];
    char err[256];
    char logline[MAX_STRING_LENGTH];
    FILE *fpin;
    FILE *fpout;
    bool logging_in = false;
    bool found_pass = false;
    bool pass_written = false;
    bool read_ok;
    bool write_ok;

    if ( !web_hex_decode( hex_payload, payload, sizeof(payload) ) )
    {
        web_result_error( id, "Malformed password reset request." );
        return;
    }

    err[0] = '\0';
    if ( web_payload_expired( payload, err, sizeof(err) ) )
    {
        memset( payload, 0, sizeof(payload) );
        web_result_error( id, err );
        return;
    }

    if ( !web_kv_get( payload, "name", raw_name, sizeof(raw_name) )
      || !web_valid_player_name( raw_name ) )
    {
        memset( payload, 0, sizeof(payload) );
        web_result_error( id, "Invalid character name." );
        return;
    }

    if ( !web_kv_get( payload, "pwdhash", pwdhash, sizeof(pwdhash) )
      || !web_pwdhash_valid( pwdhash ) )
    {
        memset( pwdhash, 0, sizeof(pwdhash) );
        memset( payload, 0, sizeof(payload) );
        web_result_error( id, "Invalid password hash format." );
        return;
    }

    web_kv_get( payload, "actor", actor_raw, sizeof(actor_raw) );
    sanitize_log_label( actor_raw, actor, sizeof(actor) );
    memset( payload, 0, sizeof(payload) );

    toc_strlcpy( cap_name, capitalize( raw_name ), sizeof(cap_name) );

    /* Must be offline, matching do_resetpwd(). */
    if ( player_in_game( cap_name, &logging_in ) != NULL )
    {
        memset( pwdhash, 0, sizeof(pwdhash) );
        web_result_error( id, logging_in
            ? "That character is logging in right now. Try again in a moment."
            : "That character is currently online. Log out in game first before resetting the password." );
        return;
    }

    player_unarchive( cap_name );
    snprintf( fname, sizeof(fname), "%s%s", PLAYER_DIR, cap_name );

    /* Verify the file loads cleanly before rewriting (same guard as do_resetpwd). */
    {
        DESCRIPTOR_DATA offline_desc;
        CHAR_DATA *loaded = offline_player_load( &offline_desc, cap_name, NULL );

        if ( loaded == NULL )
        {
            memset( pwdhash, 0, sizeof(pwdhash) );
            web_result_error( id, "That character could not be read; nothing was changed." );
            return;
        }
        extract_char( loaded, true );
    }

    if ( ( fpin = fopen( fname, "r" ) ) == NULL )
    {
        memset( pwdhash, 0, sizeof(pwdhash) );
        web_result_error( id, "No player by that name found." );
        return;
    }

    snprintf( tmpname, sizeof(tmpname), "%s%s.tmp", PLAYER_DIR, cap_name );
    if ( ( fpout = fopen( tmpname, "w" ) ) == NULL )
    {
        fclose( fpin );
        memset( pwdhash, 0, sizeof(pwdhash) );
        bug( "web_action_password: could not open temp file.", 0 );
        web_result_error( id, "Could not update password file; try again later." );
        return;
    }

    while ( fgets( linebuf, (int) sizeof(linebuf), fpin ) != NULL )
    {
        if ( !pass_written
          && ( strncmp( linebuf, "Pass ", 5 ) == 0
            || strncmp( linebuf, "Password ", 9 ) == 0 ) )
        {
            fprintf( fpout, "Pass %s~\n", pwdhash );
            found_pass = true;
            pass_written = true;
        }
        else
        {
            fputs( linebuf, fpout );
        }
    }

    memset( pwdhash, 0, sizeof(pwdhash) );
    read_ok = !ferror( fpin );
    fclose( fpin );
    write_ok = file_write_finished( fpout );
    if ( !read_ok || !write_ok )
    {
        remove( tmpname );
        bug( "web_action_password: failed to write updated player file.", 0 );
        web_result_error( id, "Could not save the new password; the old password is unchanged." );
        return;
    }

    if ( !found_pass )
    {
        remove( tmpname );
        web_result_error( id, "Player save file had no password entry; nothing was changed." );
        return;
    }

    if ( rename( tmpname, fname ) != 0 )
    {
        remove( tmpname );
        bug( "web_action_password: rename failed.", 0 );
        web_result_error( id, "Failed to replace the password file; try again later." );
        return;
    }

    snprintf( logline, sizeof(logline),
              "Web password reset for offline character %s by account %s.",
              cap_name, actor );
    log_string( logline );
    wizinfo( logline, LEVEL_IMMORTAL );
    web_result_ok( id );
}
