/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/

#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#endif
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "interp.h"
#include "magic.h"
#include "dungeon_loot.h"
#include "dungeon.h"

/* command procedures needed */
DECLARE_DO_FUN(do_look		);

bool saves_dispel( int dis_level, int spell_level, int duration);
bool check_dispel( int dis_level, CHAR_DATA *victim, int sn);

/*
 * Local functions.
 */
void	say_spell	args( ( CHAR_DATA *ch, int sn ) );



/*
 * Lookup a skill by name: the first skill (table order) the name is a
 * prefix of, case aside.
 */
static int skill_lookup_scan( const char *name )
{
    int sn;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
	if ( skill_table[sn].name == NULL )
	    break;
	if ( LOWER(name[0]) == LOWER(skill_table[sn].name[0])
	&&   !str_prefix( name, skill_table[sn].name ) )
	    return sn;
    }

    return -1;
}

/* Performance pass (Dec 4, 2026): combat and tick code asks skill_lookup
   for the same few names many times a second, and each ask was a scan of
   the whole table. skill_table is const, and the scan's answer depends
   only on the name with LOWER() applied to each letter (str_prefix and the
   first-letter check both compare LOWER'd letters), so the answer is
   remembered by that folded name. Prefix semantics are the scan's own: an
   ask the memo has not seen runs the scan. Player-typed names reach here
   too (CAST), so the memo is bounded: names longer than the key, and any
   ask once the memo is full, just scan; misses stop being remembered once
   it is half full, so junk cannot crowd out real names. */
#define SKILL_MEMO_SLOTS	4096	/* power of two */
#define SKILL_MEMO_MAX		3072
#define SKILL_MEMO_KEY		40

struct skill_memo
{
    char	key[SKILL_MEMO_KEY];
    int		sn;			/* SKILL_MEMO_EMPTY: unused slot */
};

#define SKILL_MEMO_EMPTY	(-2)

static struct skill_memo skill_memo_table[SKILL_MEMO_SLOTS];
static int skill_memo_used = -1;	/* -1: slots not yet marked empty */

int skill_lookup( const char *name )
{
    char key[SKILL_MEMO_KEY];
    unsigned long hash = 2166136261UL;
    size_t len, slot;
    int sn;

    for ( len = 0; name[len] != '\0'; len++ )
    {
	if ( len + 1 >= sizeof(key) )
	    return skill_lookup_scan( name );
	key[len] = LOWER(name[len]);
	hash = ( ( hash ^ (unsigned char) key[len] ) * 16777619UL ) & 0xffffffffUL;
    }
    key[len] = '\0';

    if ( skill_memo_used < 0 )
    {
	for ( slot = 0; slot < SKILL_MEMO_SLOTS; slot++ )
	    skill_memo_table[slot].sn = SKILL_MEMO_EMPTY;
	skill_memo_used = 0;
    }

    for ( slot = hash & ( SKILL_MEMO_SLOTS - 1 );
	  skill_memo_table[slot].sn != SKILL_MEMO_EMPTY;
	  slot = ( slot + 1 ) & ( SKILL_MEMO_SLOTS - 1 ) )
    {
	if ( !strcmp( skill_memo_table[slot].key, key ) )
	    return skill_memo_table[slot].sn;
    }

    sn = skill_lookup_scan( name );
    if ( skill_memo_used >= SKILL_MEMO_MAX
    ||   ( sn < 0 && skill_memo_used >= SKILL_MEMO_MAX / 2 ) )
	return sn;
    memcpy( skill_memo_table[slot].key, key, len + 1 );
    skill_memo_table[slot].sn = sn;
    skill_memo_used++;
    return sn;
}



/* Whether skill sn is a spell, something CAST can say, rather than a
   skill with a command of its own. */
bool skill_is_spell( int sn )
{
    return sn >= 0 && sn < MAX_SKILL && skill_table[sn].name != NULL
        && skill_table[sn].spell_fun != spell_null;
}

/* A spell this character can cast: one of theirs, at their level. */
bool spell_known( CHAR_DATA *ch, int sn )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL && skill_is_spell( sn )
        && skill_level_reached( ch, sn )
        && ch->pcdata->learned[sn] > 0;
}

/* The next word of s into word (at most size - 1 characters), past it. */
static const char *next_word( const char *s, char *word, size_t size )
{
    size_t n = 0;

    while ( *s == ' ' )
        s++;
    while ( *s != '\0' && *s != ' ' )
    {
        if ( n + 1 < size )
            word[n++] = *s;
        s++;
    }
    word[n] = '\0';
    return s;
}

static int count_words( const char *s )
{
    char word[MAX_INPUT_LENGTH];
    int n = 0;

    for ( s = next_word( s, word, sizeof(word) ); word[0] != '\0';
          s = next_word( s, word, sizeof(word) ) )
        n++;
    return n;
}

/* Two or more words, each the start of the matching word of `name`, in
   order: MAG MIS for magic missile, CU LI for cure light, MI LE for mind
   leech. Fewer words than the name is fine (CURE LI). */
bool words_abbreviate( const char *asked, const char *name )
{
    char a[MAX_INPUT_LENGTH], b[MAX_INPUT_LENGTH];
    int words = 0;

    for ( ; ; )
    {
        asked = next_word( asked, a, sizeof(a) );
        if ( a[0] == '\0' )
            break;
        name = next_word( name, b, sizeof(b) );
        if ( b[0] == '\0' || str_prefix( a, b ) )
            return FALSE;
        words++;
    }
    return words >= 2;
}

/*
 * How near a phrase is to a name, word by word: the summed typos when
 * both have the same number of words and each word is within a typo of
 * its match (two for a word of six letters or more) or begins it (two
 * letters at least), or -1. MAGCI MISILE is 3 from magic missile as a
 * whole string, past any limit for one word; word by word it is 1 + 1.
 */
int words_near( const char *asked, const char *name )
{
    char a[MAX_INPUT_LENGTH], b[MAX_INPUT_LENGTH];
    int total = 0;

    if ( count_words( asked ) != count_words( name ) || count_words( asked ) < 1 )
        return -1;
    for ( ; ; )
    {
        int limit, d;

        asked = next_word( asked, a, sizeof(a) );
        name = next_word( name, b, sizeof(b) );
        if ( a[0] == '\0' )
            break;
        if ( strlen( a ) >= 2 && !str_prefix( a, b ) )
            continue;
        limit = strlen( b ) >= 6 ? 2 : 1;
        d = text_edit_distance( a, b, limit );
        if ( d > limit )
            return -1;
        total += d;
    }
    return total;
}

/*
 * The spell a player means by `name`, leaning to their own (owner,
 * 2026-10-30: smarter about what players mean). skill_lookup takes the
 * first name in the table the word begins, known or not, so CAST C found
 * a spell the caster had never learned while CURE LIGHT sat in their
 * book. In order: an exact name; the first spell they know that the word
 * begins; the first spell they know whose words the words begin (MAG
 * MIS); then skill_lookup, so a name they do not know still finds its
 * spell and is refused as before. A mobile is skill_lookup's alone.
 */
int find_spell( CHAR_DATA *ch, const char *name )
{
    int sn;

    if ( name == NULL || name[0] == '\0' )
        return -1;
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return skill_lookup( name );
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( !str_cmp( name, skill_table[sn].name ) )
            return sn;
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( spell_known( ch, sn ) && !str_prefix( name, skill_table[sn].name ) )
            return sn;
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( spell_known( ch, sn ) && words_abbreviate( name, skill_table[sn].name ) )
            return sn;
    return skill_lookup( name );
}

/*
 * How near the start of `line` is to skill sn's name, or -1: the first n
 * words of the line for a name of n words, so a target after it does
 * not count against it -- as a whole within a typo or two (ARMR), or
 * word by word (MAGCI MISILE BOB). Quotes are not part of a name. An
 * exact name is 0.
 */
int name_nearness( const char *line, const char *name )
{
    char plain[MAX_INPUT_LENGTH];
    char head[MAX_INPUT_LENGTH];
    char word[MAX_INPUT_LENGTH];
    const char *p;
    int want, w, limit, d, i;

    toc_strlcpy( plain, line, sizeof(plain) );
    for ( i = 0; plain[i] != '\0'; i++ )
        if ( plain[i] == '\'' || plain[i] == '"' )
            plain[i] = ' ';
    head[0] = '\0';
    want = count_words( name );
    for ( w = 0, p = plain; w < want; w++ )
    {
        p = next_word( p, word, sizeof(word) );
        if ( word[0] == '\0' )
            break;
        if ( w > 0 )
            toc_strlcat( head, " ", sizeof(head) );
        toc_strlcat( head, word, sizeof(head) );
    }
    if ( strlen( head ) < 3 )
        return -1;
    if ( !str_cmp( head, name ) )
        return 0;
    limit = strlen( head ) >= 6 ? 2 : 1;
    d = text_edit_distance( head, name, limit );
    return d <= limit ? d : words_near( head, name );
}

/*
 * Up to three spells this character knows that `line` is nearest to,
 * nearest first, written "'magic missile', 'armor' or 'bless'" into
 * out; returns how many.
 */
int spell_suggest( CHAR_DATA *ch, const char *line, char *out, size_t size )
{
    int found[3], score[3];
    int nfound = 0, sn, i;

    if ( size > 0 )
        out[0] = '\0';
    if ( ch == NULL || IS_NPC(ch) )
        return 0;
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
    {
        int s;

        if ( !spell_known( ch, sn )
        ||   ( s = name_nearness( line, skill_table[sn].name ) ) <= 0 )
            continue;
        if ( nfound < 3 )
        {
            found[nfound] = sn;
            score[nfound++] = s;
        }
        else
        {
            int worst = 0;

            for ( i = 1; i < 3; i++ )
                if ( score[i] > score[worst] )
                    worst = i;
            if ( s >= score[worst] )
                continue;
            found[worst] = sn;
            score[worst] = s;
        }
    }
    for ( i = 1; i < nfound; i++ )
    {
        int j = i;

        while ( j > 0 && score[j - 1] > score[j] )
        {
            int x = score[j]; score[j] = score[j - 1]; score[j - 1] = x;
            x = found[j]; found[j] = found[j - 1]; found[j - 1] = x;
            j--;
        }
    }
    for ( i = 0; i < nfound; i++ )
    {
        char quoted[MAX_INPUT_LENGTH];

        if ( i > 0 )
            toc_strlcat( out, i == nfound - 1 ? " or " : ", ", size );
        snprintf( quoted, sizeof(quoted), "'%s'", skill_table[found[i]].name );
        toc_strlcat( out, quoted, size );
    }
    return nfound;
}

/*
 * Lookup a skill by slot number.
 * Used for object loading.
 */
int slot_lookup( int slot )
{
    extern bool fBootDb;
    int sn;

    if ( slot <= 0 )
	return -1;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
	if ( slot == skill_table[sn].slot )
	    return sn;
    }

    /* At boot a spell slot no spell has is a malformed area file, which
       stops the boot like every other (bug names the file and line) --
       cleanly, not by abort(), which took the whole loader down with a
       core dump (fuzzing, 2026-11-12). */
    if ( fBootDb )
    {
	bug( "Slot_lookup: bad slot %d.", slot );
	exit( 1 );
    }

    return -1;
}



/*
 * Utter mystical words for an sn.
 */
void say_spell( CHAR_DATA *ch, int sn )
{
    char buf  [MAX_STRING_LENGTH];
    char buf2 [MAX_STRING_LENGTH];
    CHAR_DATA *rch;
    char *pName;
    int iSyl;
    int length;

    struct syl_type
    {
	char *	old;
	char *	new;
    };

    static const struct syl_type syl_table[] =
    {
	{ " ",		" "		},
	{ "ar",		"abra"		},
	{ "au",		"kada"		},
	{ "bless",	"fido"		},
	{ "blind",	"nose"		},
	{ "bur",	"mosa"		},
	{ "cu",		"judi"		},
	{ "de",		"oculo"		},
	{ "en",		"unso"		},
	{ "light",	"dies"		},
	{ "lo",		"hi"		},
	{ "mor",	"zak"		},
	{ "move",	"sido"		},
	{ "ness",	"lacri"		},
	{ "ning",	"illa"		},
	{ "per",	"duda"		},
	{ "ra",		"gru"		},
	{ "fresh",	"ima"		},
	{ "re",		"candus"	},
	{ "son",	"sabru"		},
	{ "tect",	"infra"		},
	{ "tri",	"cula"		},
	{ "ven",	"nofo"		},
	{ "a", "a" }, { "b", "b" }, { "c", "q" }, { "d", "e" },
	{ "e", "z" }, { "f", "y" }, { "g", "o" }, { "h", "p" },
	{ "i", "u" }, { "j", "y" }, { "k", "t" }, { "l", "r" },
	{ "m", "w" }, { "n", "i" }, { "o", "a" }, { "p", "s" },
	{ "q", "d" }, { "r", "f" }, { "s", "g" }, { "t", "h" },
	{ "u", "j" }, { "v", "z" }, { "w", "x" }, { "x", "n" },
	{ "y", "l" }, { "z", "k" },
	{ "", "" }
    };

    buf[0]	= '\0';
    for ( pName = skill_table[sn].name; *pName != '\0'; pName += length )
    {
            for ( iSyl = 0; (length = (int)(strlen(syl_table[iSyl].old))) != 0; iSyl++ )
             {
                 if ( !str_prefix( syl_table[iSyl].old, pName ) )
                  {
                            toc_strlcat( buf, syl_table[iSyl].new, sizeof(buf) );
                            break;
                  }
             }

	     if ( length == 0 )
	       length = 1;
    }

    {
        const size_t say_spell_overhead = sizeof("$n utters the words, ''.") - 1;
        size_t max_spell_len = 0;
        size_t max_name_len = 0;

        if ( sizeof(buf2) > say_spell_overhead )
            max_spell_len = sizeof(buf2) - say_spell_overhead;

        if ( sizeof(buf) > say_spell_overhead )
            max_name_len = sizeof(buf) - say_spell_overhead;

        if ( max_spell_len == 0 )
        {
            buf[0] = '\0';
        }
        else if ( max_spell_len < sizeof(buf) )
        {
            buf[max_spell_len] = '\0';
        }

        toc_strlcpy( buf2, "$n utters the words, '", sizeof(buf2) );
        toc_strlcat( buf2, buf, sizeof(buf2) );
        toc_strlcat( buf2, "'.", sizeof(buf2) );

        {
            char truncated_name[MAX_STRING_LENGTH];
            size_t copy_len = max_name_len;

            if ( copy_len >= sizeof(truncated_name) )
                copy_len = sizeof(truncated_name) - 1;

            toc_strlcpy( truncated_name, skill_table[sn].name, copy_len + 1 );
            toc_strlcpy( buf, "$n utters the words, '", sizeof(buf) );
            toc_strlcat( buf, truncated_name, sizeof(buf) );
            toc_strlcat( buf, "'.", sizeof(buf) );
        }
    }

    /* TO_VICT, one listener at a time -- so act() delivers it even from a
       caster hidden from that listener, as "an immortal". It is the room
       hearing the caster, not a message aimed at them: anybody wizinvis
       hides the caster from hears nothing, as TO_ROOM would give them
       (found with test_notice_visibility, 2026-10-26). */
    for ( rch = ch->in_room->people; rch; rch = rch->next_in_room )
    {
	     if ( rch != ch && !wizinvis_hides( ch, rch ) )
	      act( ch->class==rch->class ? buf : buf2, ch, NULL, rch, TO_VICT );
    }

    return;
}

/*
 * Compute a saving throw.
 * Negative apply's make saving throw better.
 */
bool saves_spell( int level, CHAR_DATA *victim )
{
    int save;
    save = 50 + ( victim->level - level - victim->saving_throw ) * 5;
      if (IS_AFFECTED(victim,AFF_BERSERK))
	     save += victim->level/2;
       save = URANGE( 5, save, 95 );
       return number_percent( ) < save;
}

/* A saving throw against something that would harm a player -- a curse,
   poison, blindness, sleep, the plague, weakness -- with luck's second
   chance (luck.c), told as `what` when it is the luck that saves them. */
bool saves_spell_luck( int level, CHAR_DATA *victim, const char *what )
{
    return saves_spell( level, victim ) || luck_rescue( victim, what );
}

/* RT save for dispels */

bool saves_dispel( int dis_level, int spell_level, int duration)
{
    int save;

    if (duration == -1)
      spell_level += 5;
      /* very hard to dispel permanent effects */

    save = 50 + (spell_level - dis_level) * 5;
    save = URANGE( 5, save, 95 );
    return number_percent( ) < save;
}

/* co-routine for dispel magic and cancellation */

bool check_dispel( int dis_level, CHAR_DATA *victim, int sn)
{
    AFFECT_DATA *af;

    if (is_affected(victim, sn))
    {
        for ( af = victim->affected; af != NULL; af = af->next )
        {
            if ( af->type == sn )
            {
                if (!saves_dispel(dis_level,af->level,af->duration))
		{
                    affect_strip(victim,sn);
        	    if ( skill_table[sn].msg_off )
        	    {
            		send_to_char( skill_table[sn].msg_off, victim );
            		send_to_char( "\n\r", victim );
        	    }
		    return true;
		}
		else
		    af->level--;
            }
        }
    }
    return false;
}

/* for finding mana costs -- temporary version */
int mana_cost (CHAR_DATA *ch, int min_mana, int level)
{
    if (ch->level + 2 == level)
	return 1000;
    return UMAX(min_mana,(100/(2 + ch->level - level)));
}

/*
 * The mana CAST charges ch for spell sn, and so what SPELLS shows: the
 * further the caster's level is above their class's level for it (or a
 * LEGACY pick's, class_skill_level), the cheaper, down to the spell's
 * min_mana; Spellsurge halves it (hero_mana_cost). The full kit casts
 * another class's spell as at its own level -- above the caster's level
 * the sum would divide by zero. SPELLS lists a kit spell at the lowest
 * level any class learns it, and once figured the mana from that level:
 * a level-66 necromancer read 13 for magic missile and paid 16
 * (2026-12-02). Do not figure a spell's cost anywhere else.
 */
int spell_mana_cost( CHAR_DATA *ch, int sn )
{
    int spell_level, gap, mana;

    if ( ch == NULL || sn < 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
	return 0;
    spell_level = IS_NPC(ch) ? skill_table[sn].skill_level[ch->class]
                             : class_skill_level( ch, sn );
    if ( has_full_kit( ch ) && spell_level > ch->level )
	spell_level = ch->level;
    gap = 2 + ch->level - spell_level;
    if ( gap == 0 )
	mana = 50;
    else if ( gap < 0 )
	/* Not reached (do_cast refuses it first): the old sum's quotient
	   was negative, so the minimum. */
	mana = skill_table[sn].min_mana;
    else
	mana = UMAX( skill_table[sn].min_mana, 100 / gap );
    return hero_mana_cost( ch, mana );
}



/*
 * The kludgy global is for spells who want more stuff from command line.
 */
char *target_name;

/* Whether `word` names something spell `sn` could be cast at, here: a
   character for a spell aimed at one, an object for one aimed at an
   object. CAST 'CHILL' TORCH took Torch for a slip of "touch", ate it and
   cast at whoever the caster was fighting (review, 2026-10-30). */
static bool cast_word_is_target( CHAR_DATA *ch, int sn, const char *word )
{
    char arg[MAX_INPUT_LENGTH];

    if ( word[0] == '\0' || !skill_is_spell( sn ) )
        return FALSE;
    toc_strlcpy( arg, word, sizeof(arg) );
    switch ( skill_table[sn].target )
    {
    case TAR_CHAR_OFFENSIVE:
    case TAR_CHAR_DEFENSIVE:
    case TAR_CHAR_SELF:
        return get_char_room( ch, arg ) != NULL;
    case TAR_OBJ_INV:
        return get_obj_carry( ch, arg ) != NULL;
    case TAR_OBJ_HERE:
        return get_obj_here( ch, arg ) != NULL;
    default:
        return get_char_room( ch, arg ) != NULL || get_obj_here( ch, arg ) != NULL;
    }
}

/* Whether the n-th word (from 1) of `name` is exactly `word`. */
static bool name_word_is( const char *name, int n, const char *word )
{
    char w[MAX_INPUT_LENGTH];

    for ( ; n > 0; n-- )
        name = next_word( name, w, sizeof(w) );
    return w[0] != '\0' && !str_cmp( w, word );
}

void do_cast( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim, *vch = NULL, *vch_next = NULL;
    OBJ_DATA *obj;
    ROOM_INDEX_DATA *cast_room;
    void *vo;
    int mana;
    int sn;
    bool quoted;
    void check_killer args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
    LIST_ITERATOR iter;

    /*
     * Switched NPC's can cast spells, but others can't.
     */
/*    if ( IS_NPC(ch) && ch->desc == NULL)*/
      if(IS_SWITCHED(ch) && !IS_IMMORTAL(ch) )
	return;

    /*
     * Take the longest leading run of words that names a spell.
     *
     * one_argument stops at a space unless the argument is quoted, so
     * every multi-word spell needed `cast 'create wraith' corpse'.
     * Forgetting the quotes read as the spell not existing. Quoting
     * still works -- one_argument handles it and the loop below finds
     * the same spell on its first pass -- and so do abbreviations: the
     * spell is find_spell's, which leans to the caster's own.
     *
     * Greedy matters: `cast cure light dwarf' has to find cure light
     * and leave the dwarf, not stop at cure.
     */
    target_name = one_argument( argument, arg1 );

    /* A quoted name is exactly the spell's name: nothing after the
       closing quote is part of it, mended or not (review, 2026-10-30). */
    {
        const char *a = argument;

        while ( isspace( (unsigned char) *a ) )
            a++;
        quoted = *a == '\'' || *a == '"';
    }

    if ( !quoted )
    {
        char candidate[MAX_INPUT_LENGTH];
        char word[MAX_INPUT_LENGTH];
        char *rest = target_name;
        int longer;

        toc_strlcpy( candidate, arg1, sizeof(candidate) );

        while ( rest[0] != '\0' )
        {
            char *after = one_argument( rest, word );

            if ( word[0] == '\0' )
                break;

            toc_strlcat( candidate, " ", sizeof(candidate) );
            toc_strlcat( candidate, word, sizeof(candidate) );

            if ( ( longer = find_spell( ch, candidate ) ) < 0 )
                break;
            /* A word that only begins the next word of a name is a
               target if it names one here for the spell already read --
               whether or not the longer name is the same spell: CAST
               CHILL T is chill touch at Torch, and CAST CAUSE LI, with
               cause critical and cause light both known, is the first
               at Lightfoot, as CAST 'CAUSE' LI is (review, 2026-11-02).
               A word that is that word of the name whole still extends
               it. */
            {
                int shorter = find_spell( ch, arg1 );

                if ( shorter >= 0
                &&   !name_word_is( skill_table[longer].name, count_words( candidate ), word )
                &&   cast_word_is_target( ch, shorter, word ) )
                    break;
            }

            /* The lookup below re-resolves arg1, so only the
               text and the remaining target carry forward. */
            target_name = after;
            toc_strlcpy( arg1, candidate, sizeof(arg1) );
            rest        = after;
        }
    }

    /* A typo in the rest of a name of their own (CURE LGIHT, CURE POISN)
       is that spell: of the caster's spells that what was read begins
       and that have more words than it, the one the line is nearest to,
       word by word. A typo in the start (CUER LIGHT) is not guessed at:
       it is answered with the spells it is near. */
    if ( !IS_NPC(ch) && !quoted && arg1[0] != '\0' && target_name[0] != '\0' )
    {
        char line[MAX_INPUT_LENGTH];
        int sn2, best = -1, best_s = 0, have = 1;
        char *p;

        for ( p = arg1; *p != '\0'; p++ )
            if ( *p == ' ' )
                have++;
        toc_strlcpy( line, arg1, sizeof(line) );
        toc_strlcat( line, " ", sizeof(line) );
        toc_strlcat( line, target_name, sizeof(line) );
        for ( sn2 = 0; sn2 < MAX_SKILL && skill_table[sn2].name != NULL; sn2++ )
        {
            int words = 1, s;
            const char *q;

            if ( !spell_known( ch, sn2 ) )
                continue;
            for ( q = skill_table[sn2].name; *q != '\0'; q++ )
                if ( *q == ' ' )
                    words++;
            if ( words <= have
            ||   ( have == 1 ? str_prefix( arg1, skill_table[sn2].name )
                             : !words_abbreviate( arg1, skill_table[sn2].name ) )
            ||   ( s = name_nearness( line, skill_table[sn2].name ) ) <= 0 )
                continue;
            if ( best < 0 || s < best_s )
            {
                best = sn2;
                best_s = s;
            }
        }
        /* Never when the next word names a target of the spell already
           read: CAST CHILL TORCH is chill touch at Torch. */
        if ( best >= 0 )
        {
            char first[MAX_INPUT_LENGTH];
            int now = find_spell( ch, arg1 );

            next_word( target_name, first, sizeof(first) );
            if ( cast_word_is_target( ch, now >= 0 ? now : best, first ) )
                best = -1;
        }
        if ( best >= 0 )
        {
            const char *q;
            int words = 1;
            char skip[MAX_INPUT_LENGTH];

            for ( q = skill_table[best].name; *q != '\0'; q++ )
                if ( *q == ' ' )
                    words++;
            for ( ; have < words; have++ )
                target_name = one_argument( target_name, skip );
            toc_strlcpy( arg1, skill_table[best].name, sizeof(arg1) );
        }
    }

    one_argument( target_name, arg2 );

    if ( arg1[0] == '\0' )
    {
	send_to_char( "Cast which what where?\n\r", ch );
	return;
    }

    if ( ( sn = find_spell( ch, arg1 ) ) < 0
    || ( !IS_NPC(ch) && !skill_level_reached( ch, sn ) ) )
    {
	char near[MAX_INPUT_LENGTH];
	char buf[MAX_STRING_LENGTH];

	/* A typo of one of their own spells says which. */
	if ( spell_suggest( ch, argument, near, sizeof(near) ) > 0 )
	    snprintf( buf, sizeof(buf), "You don't know any spells of that name. "
	              "Did you mean %s?\n\r", near );
	else
	    toc_strlcpy( buf, "You don't know any spells of that name.\n\r", sizeof(buf) );
	send_to_char( buf, ch );
	return;
    }

    if(skill_table[sn].spell_fun == spell_null)
    {
      send_to_char("Cast a skill? What a novel idea!\n\r",ch);
      return;
    }

    if(get_skill(ch,sn) < 2)
    {
      send_to_char("Your not skilled enough yet, best go practice some more.\n\r",ch);
      return;
    }

    if ( ch->position < skill_table[sn].minimum_position )
    {
	send_to_char( "You can't concentrate enough.\n\r", ch );
	return;
    }

    if ( IS_AFFECTED2(ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot cast any spells in this form.\n\r",ch);
	return;
    }

    /* What it costs, Spellsurge included: the sum SPELLS shows too. */
    mana = spell_mana_cost( ch, sn );

   if( !str_cmp( arg2, "all" ) && ch->level >= 69)
   {

        FOR_EACH_CHARACTER( iter, vch )
        {

            if ( !IS_NPC(vch) && !IS_IMMORTAL(vch) && get_trust( vch ) < get_trust( ch ) )
               (*skill_table[sn].spell_fun) ( sn, ch->level, ch, vch );

	}
	return;

   }
    /*
     * Locate targets.
     */
    victim	= NULL;
    obj		= NULL;
    vo		= NULL;

    switch ( skill_table[sn].target )
    {
    default:
	bug( "Do_cast: bad target for sn %d.", sn );
	return;

    case TAR_IGNORE:
	/* Nor CALM, FAERIE FOG or SMOKE CLOUD from a Divine Refuge
	   (abilities_hero.c). */
	if ( hostile_room_spell( sn ) && hero_spell_refuses( ch, sn ) )
	    return;
	break;

    case TAR_CHAR_OFFENSIVE:
	/*
	 * Teleport is offensive when it is aimed at somebody else -- they
	 * get a save and a chance to hit back -- but casting it on
	 * yourself is what most people want it for, and spell_teleport
	 * has always handled that case. The "yourself" refusal below
	 * made the commonest use of the spell impossible.
	 */
	if ( arg2[0] == '\0' )
	{
	    if ( ( victim = ch->fighting ) == NULL )
	    {
		if ( skill_table[sn].spell_fun == spell_teleport )
		    victim = ch;
		else
		{
		    send_to_char( "Cast the spell on whom?\n\r", ch );
		    return;
		}
	    }
	}
	else
	{
	    if ( ( victim = get_char_room( ch, arg2 ) ) == NULL )
	    {
		send_to_char( "They aren't here.\n\r", ch );
		return;
	    }
	}

	if ( ch == victim && skill_table[sn].spell_fun != spell_teleport )
	{
	    send_to_char( "You can't do that to yourself.\n\r", ch );
	    return;
	}

	/* No harmful magic from a Divine Refuge (abilities_hero.c). */
	if ( ch != victim && hero_spell_refuses( ch, sn ) )
	    return;

	if ( !IS_NPC(ch) )
	{

	    if (is_safe_spell(ch,victim,false)  && victim != ch )
	    {
	      send_to_char("I don't think so...\n\r",ch);
	      return;
	    }
	}

	if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
	{
	    send_to_char("Your spell has no affect.\n\r",ch);
	    return;
	}

	if ( IS_AFFECTED(ch, AFF_CHARM) && ch->master == victim )
	{
	    send_to_char( "You can't do that on your own follower.\n\r",
		ch );
	    return;
	}

	vo = (void *) victim;
	break;

    case TAR_CHAR_DEFENSIVE:
	if ( arg2[0] == '\0' )
	{
	    victim = ch;
	}
	else
	{
	    if ( ( victim = get_char_room( ch, arg2 ) ) == NULL )
	    {
		send_to_char( "They aren't here.\n\r", ch );
		return;
	    }
	}

	vo = (void *) victim;
	break;

    case TAR_CHAR_SELF:
	if ( arg2[0] != '\0' && !is_name( arg2, ch->name ) )
	{
	    send_to_char( "You cannot cast this spell on another.\n\r", ch );
	    return;
	}

	vo = (void *) ch;
	break;

    case TAR_OBJ_INV:
	if ( arg2[0] == '\0' )
	{
	    send_to_char( "What should the spell be cast upon?\n\r", ch );
	    return;
	}

	if ( ( obj = get_obj_carry( ch, arg2 ) ) == NULL
	&&   ( skill_table[sn].spell_fun != spell_identify
	    || ( obj = get_obj_wear( ch, arg2 ) ) == NULL ) )
	{
	    send_to_char( "You are not carrying that.\n\r", ch );
	    return;
	}

	vo = (void *) obj;
	break;

    case TAR_OBJ_HERE:
       if( arg2[0] == '\0' )
       {
	 send_to_char( "What should the spell be cast upon?\n\r", ch );
	 return;
       }

       if( ( obj = get_obj_here(ch, arg2) ) == NULL)
       {
	 send_to_char( "You do not see that here.\n\r", ch );
	 return;
       }

	vo = (void *) obj;
	break;

    case TAR_EXIT:
       if(arg2[0] == '\0' )
	 vo = (void *) 10;
       else
       {
	  /* Any start of a direction's name, or ne/nw/se/sw, as the
	     movement commands take one (door_direction_word). No TAR_EXIT
	     spell reads vo yet; it carries the direction's index. */
	  int exit_dir = door_direction_word( arg2 );

	  if ( exit_dir < 0 )
	  {
	    send_to_char("That's not a valid direction.\n\r",ch);
	    return;
	  }
	  vo = (void *) (intptr_t) exit_dir;
       }
       break;

    }

    /* What Hyrule's creatures refuse -- a charm, a bottle -- is refused
       here, before the mana and before the creature is provoked: the
       spells themselves refuse too (for scrolls and wands), but a refused
       offensive cast still turned the guardian on the caster (review,
       2026-11-10). */
    if ( victim != NULL && victim != ch && IS_NPC(victim) && hyrule_native( victim ) )
    {
	if ( skill_table[sn].spell_fun == spell_charm_person )
	{
	    act( "$N's will belongs to Hyrule; your charm finds no hold on it.",
		 ch, NULL, victim, TO_CHAR );
	    return;
	}
	if ( skill_table[sn].spell_fun == spell_trap_the_soul_fixed )
	{
	    act( "$N's soul is bound to Hyrule; no bottle will hold it.",
		 ch, NULL, victim, TO_CHAR );
	    return;
	}
    }

    /* Nor a dungeon's creature (mob protection, Dec 2, 2026): a bottle or
       a charm takes it from its run without a kill. Refused before the
       mana and the provocation; the spells refuse too, for items. */
    if ( victim != NULL && victim != ch && dungeon_creature( victim ) )
    {
	if ( skill_table[sn].spell_fun == spell_charm_person
	&&   dungeon_creature_kept( ch, victim,
		 "$N's will belongs to the dungeon; your charm finds no hold on it." ) )
	    return;
	if ( skill_table[sn].spell_fun == spell_trap_the_soul_fixed
	&&   dungeon_creature_kept( ch, victim,
		 "$N's soul is bound to the dungeon; no bottle will hold it." ) )
	    return;
    }

    /* Nor a charm on a mobile somebody is in (a switched immortal, a
       projection): refused before the mana and the provocation, or the
       refused cast still started a fight with them (review, 2026-11-13). */
    if ( victim != NULL && victim != ch && IS_NPC(victim) && victim->desc != NULL
    &&   skill_table[sn].spell_fun == spell_charm_person )
    {
	act( "$N's mind is already occupied; your charm finds no hold on it.",
	     ch, NULL, victim, TO_CHAR );
	return;
    }

    /* Silenced (Throat Jab): no words, no spell (abilities_round.c). */
    if ( is_silenced( ch ) )
    {
	send_to_char( "Your throat will not shape the words of a spell!\n\r", ch );
	return;
    }

    /* A spell waiting out its cooldown, or one of the new abilities'
       refusals, before the mana (abilities_round.c). */
    if ( !IS_NPC(ch) && ability_spell_refuses( ch, sn, victim != NULL ? victim
                        : ( skill_table[sn].target == TAR_CHAR_SELF ? ch : NULL ) ) )
	return;

    if ( !IS_NPC(ch) && ch->mana < mana )
    {
	send_to_char( "You don't have enough mana.\n\r", ch );
	return;
    }

    /* Casting at someone ends a Vanish; casting harm at them ends the
       escape grace too, and so does a hostile room spell -- CALM, FAERIE
       FOG, SMOKE CLOUD -- that names nobody (abilities_hero.c). */
    if ( victim != NULL && victim != ch )
    {
	if ( skill_table[sn].target == TAR_CHAR_OFFENSIVE )
	    escape_grace_break( ch );
	else
	    vanish_break( ch );
    }
    else if ( victim == NULL && hostile_room_spell( sn ) )
	escape_grace_break( ch );

    if(IS_SET(ch->in_room->room_flags, ROOM_SILENT) && !IS_IMMORTAL(ch))
    {
    send_to_char("You try and utter your spell, but no sound comes out!\n\r",ch);
    return;
    }

    if ( str_cmp( skill_table[sn].name, "ventriloquate" ) )
	say_spell( ch, sn );

    if(!IS_IMMORTAL(ch) )
      WAIT_STATE( ch, skill_table[sn].beats );

    cast_room = ch->in_room;
    if ( !IS_NPC(ch)
    &&   skill_roll_missed( ch, number_percent( ) > ch->pcdata->learned[sn] ) )
    {
	send_to_char( "You lost your concentration.\n\r", ch );
	check_improve(ch,sn,false,1);
	ch->mana -= mana / 2;
    }
    else
    {
	ch->mana -= mana;
	(*skill_table[sn].spell_fun) ( sn, ch->level, ch, vo );
	/* A caster the spell killed or carried off (a reflection, a
	   teleport) is done here: ch->in_room may be gone, and the victim
	   with it (review, Dec 4, 2026). */
	if ( gone_after_blow( ch, cast_room ) )
	    return;
	check_improve(ch,sn,true,1);
    }

    /* The victim is looked for among those still here before anything of
       it is read: one the spell killed has been extracted, and its
       master was read from freed memory. */
    if ( skill_table[sn].target == TAR_CHAR_OFFENSIVE
    &&   victim != NULL
    &&   victim != ch )
    {
        for ( vch = ch->in_room->people; vch; vch = vch_next )
        {
            vch_next = vch->next_in_room;
	    /* The caster answers for it whether or not the target was
	       already fighting something else: with the check behind the
	       fighting test, a curse or a sleep thrown at a player busy
	       with a mobile flagged nobody, and that player's first blow
	       back at the caster flagged them instead. */
	    if ( victim == vch )
	    {
		if ( victim->master != ch && victim->position > POS_DEAD )
		{
		    check_killer( ch, victim );
		    if ( victim->fighting == NULL )
			multi_hit( victim, ch, TYPE_UNDEFINED );
		}
		break;
	    }
	}
    }

    return;
}



/*
 * Cast spells at targets using a magical object.
 */
void obj_cast_spell( int sn, int level, CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *obj )
{
    void *vo;
    void check_killer args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );

    if ( sn <= 0 )
	return;

    if ( sn >= MAX_SKILL || skill_table[sn].spell_fun == 0 )
    {
	bug( "Obj_cast_spell: bad sn %d.", sn );
	return;
    }

    switch ( skill_table[sn].target )
    {
    default:
	bug( "Obj_cast_spell: bad target for sn %d.", sn );
	return;

    case TAR_IGNORE:
	/* Nor CALM, FAERIE FOG or SMOKE CLOUD from an object in a Divine
	   Refuge: EAT, QUAFF, RECITE, ZAP and BRANDISH refuse the item before
	   it is used up (hero_item_spell_refuses); this holds for any other
	   caller. A mobile's is unchanged (abilities_hero.c). */
	if ( hostile_room_spell( sn ) && hero_spell_refuses( ch, sn ) )
	    return;
	if(sn == skill_lookup("vengence") )
	    vo = (void *) victim;
	else
	  vo = NULL;
	break;

    case TAR_CHAR_OFFENSIVE:
	if ( victim == NULL )
	    victim = ch->fighting;
	if ( victim == NULL )
	{
	    send_to_char( "You can't do that.\n\r", ch );
	    return;
	}
	if (is_safe_spell(ch,victim,false) && ch != victim)
	{
	    send_to_char("Something isn't right...\n\r",ch);
	    return;
	}
	vo = (void *) victim;
	break;

    case TAR_CHAR_DEFENSIVE:
	if ( victim == NULL )
	    victim = ch;
	vo = (void *) victim;
	break;

    case TAR_CHAR_SELF:
	vo = (void *) ch;
	break;

    case TAR_OBJ_INV:
	if ( obj == NULL )
	{
	    send_to_char( "You can't do that.\n\r", ch );
	    return;
	}
	vo = (void *) obj;
	break;
    }

    target_name = "";
    {
	ROOM_INDEX_DATA *cast_room = ch->in_room;

	(*skill_table[sn].spell_fun) ( sn, level, ch, vo );
	/* If ch died or was carried off during the spell, nothing more: the
	   victim, perhaps extracted, is never read (review, Dec 4, 2026:
	   victim->in_room was read from freed memory). */
	if ( gone_after_blow( ch, cast_room ) )
	    return;
    }

    if ( skill_table[sn].target == TAR_CHAR_OFFENSIVE
    &&   victim != ch )
    {
	CHAR_DATA *vch;
	CHAR_DATA *vch_next;

	for ( vch = ch->in_room->people; vch; vch = vch_next )
	{
	    vch_next = vch->next_in_room;
	    /* Still here (so not extracted) before anything of it is read. */
	    if ( victim == vch && ( victim->master == ch || victim->position <= POS_DEAD ) )
		break;
	    if ( victim == vch )
	    {
		/*
		 * The user of the wand, staff or scroll started this, so
		 * they answer for it -- the same order do_cast uses.
		 * Without it a spell that does no damage (curse, blindness,
		 * sleep) let the victim's first return blow reach
		 * check_killer first, and the player who was attacked was
		 * the one flagged WANTED. That holds when the victim is
		 * already fighting something else, too.
		 */
		check_killer( ch, victim );
		if ( victim->fighting == NULL )
		    multi_hit( victim, ch, TYPE_UNDEFINED );
		break;
	    }
	}
    }

    return;
}



/*
 * Spell functions.
 */
void spell_acid_blast( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    dam = dice( level, 12 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn,DAM_ACID );
    return;
}


void spell_aid(int sn, int level, CHAR_DATA *ch, void *vo)
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;
    int hitpts;

    if (is_affected(victim,sn) )
    {
	if (victim == ch)
	  send_to_char("You have already been aided by your god.\n\r",ch);
	else
	  act("$N has already been aided.",ch,NULL,victim,TO_CHAR);
	return;
    }

    hitpts = 20 + dice(1,level/2);

    af.type 	 = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration	 = (sh_int)(7 + level/4);
    af.bitvector = 0;
    af.bitvector2 = 0;
    af.modifier  = (level/10);
    af.location  = APPLY_HITROLL;
    affect_to_char(victim,&af);

    /* reduce chance of killing newbies & low level PCs */
    if(hitpts >= victim->max_hit)
	 af.modifier = (5 + dice(1,10));
    else
    af.modifier = (hitpts);
    af.location  = APPLY_HIT;
    affect_to_char(victim,&af);

    send_to_char("You have bestowed the aid of your god.\n\r",ch);
    act("$n has given you the aid of their god.",ch,NULL,victim,TO_VICT);
    return;
}

void spell_armor( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("You are already protected.\n\r",ch);
	else
	  act("$N is already armored.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if( is_affected(victim, skill_lookup("major globe") ) )
    {
      send_to_char("You can't combine this with a globe spell.\n\r",ch);
      return;
    }

    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = 24;
    af.modifier  = -20;
    af.location  = APPLY_AC;
    af.bitvector = 0;
    af.bitvector2= 0;
    affect_to_char( victim, &af );
    send_to_char( "You are clothed in mystical armor.\n\r", victim );
    if ( ch != victim )
	act("$N is protected by your magic.",ch,NULL,victim,TO_CHAR);
    return;
}



void spell_bless( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( victim->position == POS_FIGHTING || is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("You are already blessed.\n\r",ch);
	else
	  act("$N already has divine favor.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(6+level);
    af.location  = APPLY_HITROLL;
    af.modifier  = (level / 8);
    af.bitvector = 0;
    af.bitvector2= 0;
    affect_to_char( victim, &af );

    af.location  = APPLY_SAVING_SPELL;
    af.modifier  = (0 - level / 8);
    affect_to_char( victim, &af );
    send_to_char( "You feel righteous.\n\r", victim );
    if ( ch != victim )
	act("You grant $N the favor of your god.",ch,NULL,victim,TO_CHAR);
    return;
}



void spell_blindness( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

	if (!IS_NPC(ch) && !IS_NPC(victim)
	&& ( ch->pcdata->castle == 0 )
	&& ( victim->pcdata->castle == 0)
	&& ch->level -victim->level <=5 )
	{
	  send_to_char("You are unable to affect your victim.\n\r",ch);
	  return;
	}

    if ( IS_AFFECTED(victim, AFF_BLIND) || saves_spell_luck( level, victim, "the darkness slides off your eyes." ) )
	return;

    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.location  = APPLY_HITROLL;
    af.modifier  = -4;
    af.duration  = (sh_int)(1+level);
    af.bitvector = AFF_BLIND;
    af.bitvector2= 0;
    affect_to_char( victim, &af );
    send_to_char( "You are blinded!\n\r", victim );
    act("$n appears to be blinded.",victim,NULL,NULL,TO_ROOM);
    return;
}



void spell_burning_hands( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    static const sh_int dam_each[] =
    {
	 0,
	 0,  0,  0,  0,	14,	17, 20, 23, 26, 29,
	29, 29, 30, 30,	31,	31, 32, 32, 33, 33,
	34, 34, 35, 35,	36,	36, 37, 37, 38, 38,
	39, 39, 40, 40,	41,	41, 42, 42, 43, 43,
	44, 44, 45, 45,	46,	46, 47, 47, 48, 48
    };
    int dam;

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    dam		= number_range( dam_each[level] / 2, dam_each[level] * 2 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_FIRE );
    return;
}



void spell_call_lightning( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    ROOM_INDEX_DATA *room = ch->in_room;
    int dam;
    LIST_ITERATOR iter;

    if ( !IS_OUTSIDE(ch) )
    {
	send_to_char( "You must be out of doors.\n\r", ch );
	return;
    }

    if ( weather_info.sky < SKY_RAINING )
    {
	send_to_char( "You need bad weather.\n\r", ch );
	return;
    }

    dam = dice(level, 8);

    send_to_char( "Lightning from the Gods strikes your foes!\n\r", ch );
    act( "$n calls lightning from the Gods to strike $s foes!",
	ch, NULL, NULL, TO_ROOM );

    FOR_EACH_CHARACTER( iter, vch )
    {
	if ( vch->in_room == NULL )
	    continue;
	if ( vch->in_room == room )
	{
	    /* is_safe_spell too: a safe room, a pet or a protected mobile
	       was struck like any other (review, Dec 4, 2026). */
	    if ( vch != ch && ( IS_NPC(ch) ? !IS_NPC(vch) : IS_NPC(vch) )
	    &&   !is_safe_spell( ch, vch, true ) )
	    {
		damage( ch, vch, saves_spell( level,vch ) ? dam / 2 : dam, sn,
			DAM_LIGHTNING );
	/* The caster killed or moved by a blow (a reflection, a damage
	   shield) stops the storm: its room is gone (review, Dec 4, 2026). */
		if ( gone_after_blow( ch, room ) )
		    break;
	    }
	    continue;
	}

	if ( vch->in_room->area == room->area
	&&   IS_OUTSIDE(vch)
	&&   IS_AWAKE(vch) )
	    send_to_char( "Lightning flashes in the sky.\n\r", vch );
    }

    return;
}

/* RT calm spell stops all fighting in the room */

void spell_calm( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    int mlevel = 0;
    int count = 0;
    int high_level = 0;
    int chance;
    AFFECT_DATA af;

    /* A hostile act: the caster's escape grace and Vanish end, whether
       it was CAST, a wand, a scroll or a pill (abilities_hero.c). */
    escape_grace_break( ch );

    /* get sum of all mobile levels in the room */
    for (vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room)
    {
	if (vch->position == POS_FIGHTING)
	{
	    count++;
	    if (IS_NPC(vch))
	      mlevel += vch->level;
	    else
	      mlevel += vch->level/2;
	    high_level = UMAX(high_level,vch->level);
	}
    }

    /* compute chance of stopping combat */
    chance = 4 * level - high_level + 2 * count;

    if (IS_IMMORTAL(ch)) /* always works */
      mlevel = 0;

    if (number_range(0, chance) < mlevel)  /* hard to stop large fights */
    {
	send_to_char("The fighting is too fierce for your calm to take hold.\n\r",ch);
	return;
    }

    {
	int calmed = 0;
	bool caster_calmed = false;

	/* Each one the wave cannot reach is passed over, never the end of the
	   wave: these were returns, so one undead or magic-immune mobile, or
	   one character already calm (the caster, cast twice), stopped the
	   spell for everyone after it in the room (review, 2026-11-12). */
	for (vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room)
   	{
	    if (IS_NPC(vch) && (IS_SET(vch->imm_flags,IMM_MAGIC) ||
				IS_SET(vch->act,ACT_UNDEAD)))
	      continue;

	    /* Not into a Frozen Tomb or a Divine Refuge, nor from one,
	       nor at a player inside a dungeon (abilities_hero.c). */
	    if (vch != ch && hostile_room_spell_spares(ch, vch))
	      continue;

	    if (IS_AFFECTED(vch,AFF_CALM) || IS_AFFECTED(vch,AFF_BERSERK)
	    ||  is_affected(vch,skill_lookup("frenzy")))
	      continue;

	    send_to_char("A wave of calm passes over you.\n\r",vch);

	    if (vch->fighting || vch->position == POS_FIGHTING)
	      stop_fighting(vch,false);

	    if (IS_NPC(vch))
		remove_all_hates(vch);

	    af.type = (sh_int)(sn);
  	    af.level = (sh_int)(level);
	    af.duration = (sh_int)(level/4);
	    af.location = APPLY_HITROLL;
	    if (!IS_NPC(vch))
	      af.modifier = -5;
	    else
	      af.modifier = -2;
	    af.bitvector = AFF_CALM;
	    af.bitvector2 = 0;
	    affect_to_char(vch,&af);

	    af.location = APPLY_DAMROLL;
	    affect_to_char(vch,&af);

	    calmed++;
	    if (vch == ch)
		caster_calmed = true;
	}

	/* A caster the wave passed over (already calm) still hears what
	   their spell did. */
	if (!caster_calmed)
	    send_to_char(calmed > 0 ? "A wave of calm passes over the room.\n\r"
				    : "Nobody here is open to your calm.\n\r", ch);
    }
}

void spell_cancellation( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    bool found = false;

    level += 2;

    if ((!IS_NPC(ch) && IS_NPC(victim) &&
	 !(IS_AFFECTED(ch, AFF_CHARM) && ch->master == victim) ) ||
	(IS_NPC(ch) && !IS_NPC(victim)) )
    {
	send_to_char("You failed, try dispel magic.\n\r",ch);
	return;
    }

  /* NOSUMMON guards against others; anybody may cancel themselves. */
  if(!IS_IMMORTAL(ch) && victim != ch)
    {
   if(!IS_NPC(victim) && IS_SET(victim->act,PLR_NOSUMMON))
   {
     send_to_char("Your victim is immune to cancelation.\n\r",ch);
     return;
   }
    }

	/* begin running through the spells */

    if (check_dispel(level,victim,skill_lookup("armor")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("force sword")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("bless")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("power gloves")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("frenzy")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("frost shield")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("shield")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("divine protection")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("stone skin")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("blindness")))
    {
        found = true;
	act("$n is no longer blinded.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("calm")))
    {
	found = true;
	act("$n no longer looks so peaceful...",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("change sex")))
    {
        found = true;
        act("$n looks more like $mself again.",victim,NULL,NULL,TO_ROOM);
	send_to_char("You feel more like yourself again.\n\r",victim);
    }

    if (check_dispel(level,victim,skill_lookup("charm person")))
    {
	found = true;
	act("$n regains $s free will.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("chill touch")))
    {
        found = true;
        act("$n looks warmer.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("curse")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect evil")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect good")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("aid")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("fire shield")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("divine protection")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect hidden")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect invis")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect hidden")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect magic")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("faerie fire")))
    {
        act("$n's outline fades.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("fly")))
    {
	act("$n falls to the ground!",victim,NULL,NULL,TO_ROOM);
	found = true;
    }

    if (check_dispel(level,victim,skill_lookup("frenzy")))
    {
	act("$n no longer looks so wild.",victim,NULL,NULL,TO_ROOM);;
	found = true;
    }

    if (check_dispel(level,victim,skill_lookup("giant strength")))
    {
        act("$n no longer looks so mighty.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("haste")))
    {
	act("$n is no longer moving so quickly.",victim,NULL,NULL,TO_ROOM);
	found = true;
    }

    if (check_dispel(level,victim,skill_lookup("infravision")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("invis")))
    {
        act("$n fades into existence.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("mass invis")))
    {
        act("$n fades into existence.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("major globe")))
	found = true;

    if (check_dispel(level,victim,skill_lookup("pass door")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("protection")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("sanctuary")))
    {
        act("The white aura around $n's body vanishes.",
            victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("shield")))
    {
        act("The shield protecting $n vanishes.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("sleep")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("stone skin")))
    {
        act("$n's skin regains its normal texture.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("weaken")))
    {
        act("$n looks stronger.",victim,NULL,NULL,TO_ROOM);
	   found = true;
    }

    if (found)
	send_to_char("Ok.\n\r",ch);
    else
	send_to_char("Spell failed.\n\r",ch);
    return;
}

void spell_cause_light( int sn, int level, CHAR_DATA *ch, void *vo )
{
    damage( ch, (CHAR_DATA *) vo, dice(1, 8) + level / 3, sn, DAM_HARM );
    return;
}



void spell_cause_critical( int sn, int level, CHAR_DATA *ch, void *vo )
{
    damage( ch, (CHAR_DATA *) vo, dice(3, 8) + level - 6, sn, DAM_HARM );
    return;
}

void spell_cause_serious( int sn, int level, CHAR_DATA *ch, void *vo )
{
    damage( ch, (CHAR_DATA *) vo, dice(2, 8) + level / 2, sn, DAM_HARM );
    return;
}

void spell_chain_lightning(int sn, int level, CHAR_DATA *ch, void *vo)
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    CHAR_DATA *tmp_vict,*last_vict,*next_vict;
    bool found;
    int dam;
    ROOM_INDEX_DATA *room = ch->in_room;

    /* first strike */

    act("A lightning bolt leaps from $n's hand and arcs to $N.",
	ch,NULL,victim,TO_ROOM);
    act("A lightning bolt leaps from your hand and arcs to $N.",
	ch,NULL,victim,TO_CHAR);
    act("A lightning bolt leaps from $n's hand and hits you!",
	ch,NULL,victim,TO_VICT);

    dam = dice(level,6);
    if (saves_spell(level,victim))
	dam /= 3;
    damage(ch,victim,dam,sn,DAM_LIGHTNING);
    if ( gone_after_blow( ch, room ) )
	return;  /* the caster fell; a dead first target still chains */
    last_vict = victim;
    level -= 4;   /* decrement damage */

    /* new targets */
    while (level > 0)
    {
	found = false;
	for (tmp_vict = ch->in_room->people;
	     tmp_vict != NULL;
	     tmp_vict = next_vict)
	{
	  next_vict = tmp_vict->next_in_room;
	  if (!is_safe_spell(ch,tmp_vict,true) && tmp_vict != last_vict)
	  {
	    found = true;
	    last_vict = tmp_vict;
	    act("The bolt arcs to $n!",tmp_vict,NULL,NULL,TO_ROOM);
	    act("The bolt hits you!",tmp_vict,NULL,NULL,TO_CHAR);
	    dam = dice(level,6);
	    if (saves_spell(level,tmp_vict))
		dam /= 3;
	    damage(ch,tmp_vict,dam,sn,DAM_LIGHTNING);
	    if ( gone_after_blow( ch, room ) )
		return;  /* the caster fell */
	    level -= 4;  /* decrement damage */
	    if ( level <= 0 )
		break;
	  }
	}   /* end target searching loop */

	if (!found) /* no target found, hit the caster */
	{
	  if (last_vict == ch) /* no double hits */
	  {
	    act("The bolt seems to have fizzled out.",ch,NULL,NULL,TO_ROOM);
	    act("The bolt grounds out through your body.",
		ch,NULL,NULL,TO_CHAR);
	    return;
	  }

	  last_vict = ch;
	  act("The bolt arcs to $n...whoops!",ch,NULL,NULL,TO_ROOM);
	  send_to_char("You are struck by your own lightning!\n\r",ch);
	  dam = dice(level,6);
	  if (saves_spell(level,ch))
	    dam /= 3;
	  damage(ch,ch,dam,sn,DAM_LIGHTNING);
	  if ( gone_after_blow( ch, room ) )
	    return;  /* caster killed by reflected bolt */
	  level -= 4;  /* decrement damage */

	}
    /* now go back and find more targets */
    }
}


void spell_change_sex( int sn, int level, CHAR_DATA *ch, void *vo )
{

    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( is_affected( victim, sn ))
    {
	if (victim == ch)
	  send_to_char("You've already been changed.\n\r",ch);
	else
	  act("$N has already had $s(?) sex changed.",ch,NULL,victim,TO_CHAR);
	return;
    }
    if (saves_spell(level , victim))
	return;
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(2 * level);
    af.location  = APPLY_SEX;
    do
    {
	af.modifier  = (number_range( 0, 2 ) - victim->sex);
    }
    while ( af.modifier == 0 );
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You feel different.\n\r", victim );
    act("$n doesn't look like $mself anymore...",victim,NULL,NULL,TO_ROOM);
    return;
}



void spell_charm_person( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;
    char buf[MAX_STRING_LENGTH];

    if ( victim == ch )
    {
	send_to_char( "You like yourself even better!\n\r", ch );
	return;
    }


    /* Nothing of Hyrule's is charmed: a charmed guardian handed over its
       key, opened its shutters and walked out of its chamber (audit,
       2026-11-10). Said, not failed. */
    if ( hyrule_native( victim ) )
    {
	act( "$N's will belongs to Hyrule; your charm finds no hold on it.",
	     ch, NULL, victim, TO_CHAR );
	return;
    }

    /* Nor anything of a dungeon run's (mob protection, Dec 2, 2026): a
       charmed guardian was ORDERed to hand over its vault key. Wands,
       scrolls and staves reach here without do_cast's refusal. */
    if ( dungeon_creature_kept( ch, victim,
	     "$N's will belongs to the dungeon; your charm finds no hold on it." ) )
	return;

    /* Somebody is in it -- a switched immortal, a projection -- and a
       charm handed its master ORDERs run at their trust (review,
       2026-11-13). Said, not failed. A mobile only: every player in the
       game has a descriptor, and asking it of them made every connected
       player uncharmable. */
    if ( IS_NPC(victim) && victim->desc != NULL )
    {
	act( "$N's mind is already occupied; your charm finds no hold on it.",
	     ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( IS_AFFECTED(victim, AFF_CHARM)
    ||   IS_AFFECTED(ch, AFF_CHARM)
    ||   ch->level < victim->level
    ||   IS_SET(victim->imm_flags,IMM_CHARM)
    /* A mobile's flag: on a player the same bit is PLR_LOG, and every
       player staff were watching could not be charmed. */
    ||   ( IS_NPC(victim) && IS_SET(victim->act, ACT_MOUNTABLE) )
/*    ||   saves_spell( level, victim )) */
    ||   number_percent() < 50)
    {
      send_to_char("Spell failed.\n\r",ch);
      return;
    }


    if (IS_SET(victim->in_room->room_flags,ROOM_LAW))
    {
	send_to_char(
	    "The mayor does not allow charming in the city limits.\n\r",ch);
	return;
    }

    if ( victim->master )
  	stop_follower( victim );
    add_follower( victim, ch );
    SET_CHAR_REF( victim, leader, ch );
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(number_fuzzy( 5 + level / 20 ));
    af.location  = 0;
    af.modifier  = 0;
    af.bitvector = AFF_CHARM;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    act( "Isn't $n just so nice?", ch, NULL, victim, TO_VICT );
    /* A player's short_descr is "", never NULL: the line named nobody. */
    snprintf(buf, sizeof(buf), "%s has charmed %s. [Room: %d]",
         (!IS_NPC(ch) || ch->short_descr == NULL ? ch->name : ch->short_descr),
         (!IS_NPC(victim) || victim->short_descr == NULL ? victim->name : victim->short_descr),
          victim->in_room->vnum);
    log_string( buf );
      wizinfo(buf, 68);
    if ( ch != victim )
	act("$N looks at you with adoring eyes.",ch,NULL,victim,TO_CHAR);
    return;
}






void spell_chill_touch( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    static const sh_int dam_each[] =
    {
	 0,
	 0,  0,  6,  7,  8,	 9, 12, 13, 13, 13,
	14, 14, 14, 15, 15,	15, 16, 16, 16, 17,
	17, 17, 18, 18, 18,	19, 19, 19, 20, 20,
	20, 21, 21, 21, 22,	22, 22, 23, 23, 23,
	24, 24, 24, 25, 25,	25, 26, 26, 26, 27
    };
    AFFECT_DATA af;
    int dam;

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    dam		= number_range( dam_each[level] / 2, dam_each[level] * 2 );
    if ( !saves_spell( level, victim ) )
    {
	act("$n turns blue and shivers.",victim,NULL,NULL,TO_ROOM);
	af.type      = (sh_int)(sn);
	af.level     = (sh_int)(level);
	af.duration  = 6;
	af.location  = APPLY_STR;
	af.modifier  = -1;
	af.bitvector = 0;
	af.bitvector2 = 0;
	affect_join( victim, &af );
    }
    else
    {
	dam /= 2;
    }

    damage( ch, victim, dam, sn, DAM_COLD );
    return;
}



void spell_colour_spray( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    static const sh_int dam_each[] =
    {
	 0,
	 0,  0,  0,  0,  0,	 0,  0,  0,  0,  0,
	30, 35, 40, 45, 50,	55, 55, 55, 56, 57,
	58, 58, 59, 60, 61,	61, 62, 63, 64, 64,
	65, 66, 67, 67, 68,	69, 70, 70, 71, 72,
	73, 73, 74, 75, 76,	76, 77, 78, 79, 79
    };
    int dam;

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    dam		= number_range( dam_each[level] / 2,  dam_each[level] * 2 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    else
	spell_blindness(skill_lookup("blindness"),level/2,ch,(void *) victim);

    damage( ch, victim, dam, sn, DAM_LIGHT );
    return;
}



void spell_continual_light( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    OBJ_DATA *light;

    light = create_object( get_obj_index( OBJ_VNUM_LIGHT_BALL ), -1 );
    obj_to_room( light, ch->in_room );
    act( "$n twiddles $s thumbs and $p appears.",   ch, light, NULL, TO_ROOM );
    act( "You twiddle your thumbs and $p appears.", ch, light, NULL, TO_CHAR );
    return;
}



void spell_control_weather( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    if ( !str_cmp( target_name, "better" ) )
    {
       weather_info.change += dice( level / 3, 4 );
       send_to_char("The sky clears up a little.\n\r",ch);
    }
    else if ( !str_cmp( target_name, "worse" ) )
    {
	weather_info.change -= dice( level / 3, 4 );
	send_to_char("Clouds start to gather overhead.\n\r",ch);
    }
    else
    {
	send_to_char ("Do you want it to get better or worse?\n\r", ch );
	return;
    }
    return;

}



void spell_create_food( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    OBJ_DATA *mushroom;

    mushroom = create_object( get_obj_index( OBJ_VNUM_MUSHROOM ), -1 );
    mushroom->value[0] = 5 + level;
    obj_to_room( mushroom, ch->in_room );
    act( "$p suddenly appears.", ch, mushroom, NULL, TO_ROOM );
    act( "$p suddenly appears.", ch, mushroom, NULL, TO_CHAR );
    return;
}



void spell_create_spring( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    OBJ_DATA *spring;

    spring = create_object( get_obj_index( OBJ_VNUM_SPRING ), -1 );
    spring->timer = (sh_int)(level);
    obj_to_room( spring, ch->in_room );
    act( "$p flows from the ground.", ch, spring, NULL, TO_ROOM );
    act( "$p flows from the ground.", ch, spring, NULL, TO_CHAR );
    return;
}



void spell_create_water( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    OBJ_DATA *obj = (OBJ_DATA *) vo;
    int water;

    if ( obj->item_type != ITEM_DRINK_CON )
    {
	send_to_char( "It is unable to hold water.\n\r", ch );
	return;
    }

    if ( obj->value[2] != LIQ_WATER && obj->value[1] != 0 )
    {
	send_to_char( "It contains some other liquid.\n\r", ch );
	return;
    }

    water = UMIN(
		level * (weather_info.sky >= SKY_RAINING ? 4 : 2),
		obj->value[0] - obj->value[1]
		);

    if ( water > 0 )
    {
	obj->value[2] = LIQ_WATER;
	obj->value[1] += water;
	if ( !is_name( "water", obj->name ) )
	{
            char buf[MAX_STRING_LENGTH];

            snprintf( buf, sizeof(buf), "%s water", obj->name );
            free_string( obj->name );
            obj->name = str_dup( buf );
        }
	act( "$p is filled.", ch, obj, NULL, TO_CHAR );
    }

    return;
}


void spell_cure_blindness( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    if ( !is_affected( victim, gsn_blindness ) )
    {
	if (victim == ch)
	  send_to_char("You aren't blind.\n\r",ch);
	else
	  act("$N doesn't appear to be blinded.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if (check_dispel(level,victim,gsn_blindness))
    {
        achievement_record_cure( ch, victim );
	send_to_char( "Your vision returns!\n\r", victim );
	act("$n is no longer blinded.",victim,NULL,NULL,TO_ROOM);
    }
    else
	send_to_char("Spell failed.\n\r",ch);
}



void spell_cure_critical( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int heal;

    heal = dice(3, 8) + level - 6;

    if (ch->class != CLASS_CLERIC)
    {
    heal *=2;
    heal /=3;
    }

    {
	int before = victim->hit;

	victim->hit = (int)(UMIN( victim->hit + heal, victim->max_hit ));
	achievement_record_heal( ch, victim, before );
    }
    update_pos( victim );
    send_to_char( "You feel better!\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}

/* RT added to cure plague */
void spell_cure_disease( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    if ( !is_affected( victim, gsn_plague ) )
    {
        if (victim == ch)
          send_to_char("You aren't ill.\n\r",ch);
        else
          act("$N doesn't appear to be diseased.",ch,NULL,victim,TO_CHAR);
	   return;
    }

    if (check_dispel(level,victim,gsn_plague))
    {
        achievement_record_cure( ch, victim );
	send_to_char("Your sores vanish.\n\r",victim);
	act("$n looks relieved as $s sores vanish.",victim,NULL,NULL,TO_ROOM);
    }
    else
	send_to_char("Spell failed.\n\r",ch);
  return;
}





void spell_cure_light( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int heal;

    heal = dice(1, 8) + level / 3;
    {
	int before = victim->hit;

	victim->hit = (int)(UMIN( victim->hit + heal, victim->max_hit ));
	achievement_record_heal( ch, victim, before );
    }
    update_pos( victim );
    send_to_char( "You feel better!\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}



void spell_cure_poison( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    if ( !is_affected( victim, gsn_poison ) )
    {
        if (victim == ch)
          send_to_char("You aren't poisoned.\n\r",ch);
        else
          act("$N doesn't appear to be poisoned.",ch,NULL,victim,TO_CHAR);
        return;
    }

    if (check_dispel(level,victim,gsn_poison))
    {
        achievement_record_cure( ch, victim );
        send_to_char("A warm feeling runs through your body.\n\r",victim);
	act("$n looks much better.",victim,NULL,NULL,TO_ROOM);
    }
    else
        send_to_char("Spell failed.\n\r",ch);
}

void spell_cure_serious( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int heal;

    heal = dice(2, 8) + level /2 ;

    if (ch->class != CLASS_CLERIC)
    {
    heal *=4;
    heal /=5;
    }

    {
	int before = victim->hit;

	victim->hit = (int)(UMIN( victim->hit + heal, victim->max_hit ));
	achievement_record_heal( ch, victim, before );
    }
    update_pos( victim );
    send_to_char( "You feel better!\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}



void spell_curse( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

        if(is_safe_spell(ch,victim,false) )
        {
	  send_to_char("You are unable to affect your victim.\n\r",ch);
	  return;
	}

    if ( IS_AFFECTED(victim, AFF_CURSE) || saves_spell_luck( level, victim, "the curse finds no hold on you." ) )
	return;
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(2*level);
    af.location  = APPLY_HITROLL;
    af.modifier  = (-1 * (level / 8));
    af.bitvector = AFF_CURSE;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );

    af.location  = APPLY_SAVING_SPELL;
    af.modifier  = (level / 8);
    affect_to_char( victim, &af );

    send_to_char( "You feel unclean.\n\r", victim );
    if ( ch != victim )
	act("$N looks very uncomfortable.",ch,NULL,victim,TO_CHAR);
    return;
}

/* RT replacement demonfire spell */

void spell_demonfire(int sn, int level, CHAR_DATA *ch, void *vo)
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    if ( !IS_NPC(ch) && !IS_EVIL(ch) )
    {
	victim = ch;
	send_to_char("The demons turn upon you!\n\r",ch);
    }

    alignment_shift( ch, -50, true );

    if (victim != ch)
    {
	act("$n calls forth the demons of Hell upon $N!",
	    ch,NULL,victim,TO_ROOM);
	act("$n has assailed you with the demons of Hell!",
	    ch,NULL,victim,TO_VICT);
	send_to_char("You conjure forth the demons of hell!\n\r",ch);
    }
    dam = dice( level, 10 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_NEGATIVE );
}

void spell_detect_evil( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_DETECT_EVIL) )
    {
	if (victim == ch)
	  send_to_char("You can already sense evil.\n\r",ch);
	else
	  act("$N can already detect evil.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.modifier  = 0;
    af.location  = APPLY_NONE;
    af.bitvector = AFF_DETECT_EVIL;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your eyes tingle.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}

void spell_detect_good( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED2(victim, AFF2_DETECT_GOOD) )
    {
	if (victim == ch)
	  send_to_char("You can already sense the pure of heart.\n\r",ch);
	else
	  act("$N can already sense the pure of heart .",ch,
		  NULL,victim,TO_CHAR);
	return;
    }
    af.type       = (sh_int)(sn);
    af.level	  = (sh_int)(level);
    af.duration   = (sh_int)(level);
    af.modifier   = 0;
    af.location   = APPLY_NONE;
    af.bitvector  = 0;
    af.bitvector2 = AFF2_DETECT_GOOD;
    affect_to_char( victim, &af );
    send_to_char( "Your eyes tingle.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}


void spell_detect_hidden( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_DETECT_HIDDEN) )
    {
	if (victim == ch)
	  send_to_char("You are already as alert as you can be. \n\r",ch);
	else
	  act("$N can already sense hidden lifeforms.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_DETECT_HIDDEN;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your awareness improves.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}



void spell_detect_invis( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_DETECT_INVIS) )
    {
	if (victim == ch)
	  send_to_char("You can already see invisible.\n\r",ch);
	else
	  act("$N can already see invisible things.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.modifier  = 0;
    af.location  = APPLY_NONE;
    af.bitvector = AFF_DETECT_INVIS;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your eyes tingle.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}



void spell_detect_magic( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_DETECT_MAGIC) )
    {
	   if (victim == ch)
	  send_to_char("You can already sense magical auras.\n\r",ch);
	else
	  act("$N can already detect magic.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.modifier  = 0;
    af.location  = APPLY_NONE;
    af.bitvector = AFF_DETECT_MAGIC;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your eyes tingle.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}



void spell_detect_poison( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    OBJ_DATA *obj = (OBJ_DATA *) vo;

    if ( obj->item_type == ITEM_DRINK_CON || obj->item_type == ITEM_FOOD )
    {
	if ( obj->value[3] != 0 )
	    send_to_char( "You smell poisonous fumes.\n\r", ch );
	else
	    send_to_char( "It looks delicious.\n\r", ch );
    }
    else
    {
	send_to_char( "It doesn't look poisoned.\n\r", ch );
    }

    return;
}



void spell_dispel_evil( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    if ( !IS_NPC(ch) && IS_EVIL(ch) )
	victim = ch;

    if ( IS_GOOD(victim) )
    {
	act( "The Gods protect $N.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( IS_NEUTRAL(victim) )
    {
	act( "$N does not seem to be affected.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if (victim->hit > (ch->level * 4))
      dam = dice( level, 4 );
    else
      dam = UMAX(victim->hit, dice(level,4));
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_HOLY );
    return;
}

/* Added by Eclipse for DLL */
void spell_dispel_good( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    if ( !IS_NPC(ch) && IS_GOOD(ch) )
	victim = ch;

    if ( IS_EVIL(victim) )
    {
	act( "Satan protects $N.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( IS_NEUTRAL(victim) )
    {
	act( "$N does not seem to be affected.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if (victim->hit > (ch->level * 4))
	 dam = dice( level, 4 );
    else
	 dam = UMAX(victim->hit, dice(level,4));
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_UNHOLY );
    return;
}

/* modified for enhanced use */

void spell_dispel_magic( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    bool found = false;

    if (saves_spell(level, victim))
    {
	send_to_char( "You feel a brief tingling sensation.\n\r",victim);
	send_to_char( "You failed.\n\r", ch);
	return;
    }

    /* begin running through the spells */

    if (check_dispel(level,victim,skill_lookup("armor")))
	found = true;

    if (check_dispel(level,victim,skill_lookup("bless")))
	found = true;

    if (check_dispel(level,victim,skill_lookup("blindness")))
    {
	found = true;
	act("$n is no longer blinded.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("calm")))
    {
	   found = true;
	act("$n no longer looks so peaceful...",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("change sex")))
    {
	found = true;
	act("$n looks more like $mself again.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("charm person")))
    {
	found = true;
	act("$n regains $s free will.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("chill touch")))
    {
        found = true;
	   act("$n looks warmer.",victim,NULL,NULL,TO_ROOM);
    }

    if (check_dispel(level,victim,skill_lookup("curse")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect evil")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect hidden")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect invis")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect hidden")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("detect magic")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("faerie fire")))
    {
        act("$n's outline fades.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("fly")))
    {
        act("$n falls to the ground!",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("frenzy")))
    {
        act("$n no longer looks so wild.",victim,NULL,NULL,TO_ROOM);;
	   found = true;
    }

    if (check_dispel(level,victim,skill_lookup("giant strength")))
    {
        act("$n no longer looks so mighty.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("haste")))
    {
        act("$n is no longer moving so quickly.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("infravision")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("invis")))
    {
        act("$n fades into existence.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("mass invis")))
    {
        act("$n fades into existence.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("pass door")))
	found = true;

    if (check_dispel(level,victim,skill_lookup("protection")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("sanctuary")))
    {
	   act("The white aura around $n's body vanishes.",
            victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    /* A racial or innate aura can be dispelled; one that something the
       victim is wearing gives -- the Red Ring of Hyrule -- lasts as long
       as it is worn. */
    if (IS_AFFECTED(victim,AFF_SANCTUARY)
	&& !saves_dispel(level, victim->level,-1)
	&& !is_affected(victim,skill_lookup("sanctuary"))
	&& !equipment_grants_affect(victim, AFF_SANCTUARY))
    {
	REMOVE_BIT(victim->affected_by,AFF_SANCTUARY);
        act("The white aura around $n's body vanishes.",
	    victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("shield")))
    {
        act("The shield protecting $n vanishes.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("sleep")))
        found = true;

    if (check_dispel(level,victim,skill_lookup("stone skin")))
    {
        act("$n's skin regains its normal texture.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (check_dispel(level,victim,skill_lookup("weaken")))
    {
        act("$n looks stronger.",victim,NULL,NULL,TO_ROOM);
        found = true;
    }

    if (found)
        send_to_char("Ok.\n\r",ch);
    else
        send_to_char("Spell failed.\n\r",ch);
}

void spell_earthquake( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    ROOM_INDEX_DATA *room = ch->in_room;
    LIST_ITERATOR iter;

    send_to_char( "The earth trembles beneath your feet!\n\r", ch );
    act( "$n makes the earth tremble and shiver.", ch, NULL, NULL, TO_ROOM );

    FOR_EACH_CHARACTER( iter, vch )
    {
	if ( vch->in_room == NULL )
	    continue;
	if ( vch->in_room == room )
	{
	    if ( vch != ch && !is_safe_spell(ch,vch,true)) {
		if (IS_AFFECTED(vch,AFF_FLYING))
		    damage(ch,vch,0,sn,DAM_BASH);
		else
		    damage( ch, vch, level + dice(2, 8), sn, DAM_BASH );
	/* The caster killed or moved by a blow (a reflection, a damage
	   shield) stops the storm: its room is gone (review, Dec 4, 2026). */
		if ( gone_after_blow( ch, room ) )
		    break;
	    }

	    continue;
	}

	if ( vch->in_room->area == room->area )
	    send_to_char( "The earth trembles and shivers.\n\r", vch );
    }

    return;
}

void spell_enchant_item( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    OBJ_DATA *obj = (OBJ_DATA *) vo;
    AFFECT_DATA *paf, *del_paf;
    int result, fail, found, do_extract;
    int obj_apply, obj_modifier;
    int positive_result;

    if ((obj->item_type != ITEM_WEAPON) &&
        (obj->item_type != ITEM_LIGHT) &&
        (obj->item_type != ITEM_WAND) &&
        (obj->item_type != ITEM_STAFF) &&
        (obj->item_type != ITEM_ARMOR))
    {
        send_to_char("That is not something you can enchant.\n\r",ch);
        return;
    }

    if (obj->wear_loc != -1)
    {
        send_to_char("The item must be carried to be enchanted.\n\r",ch);
        return;
    }

    /* A dungeon piece is held under its ceiling (dungeon_loot.c). */
    if ( dungeon_enchant_refused( ch, obj ) )
        return;

    fail = 0;
    for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next ) fail += 20;
    /* A socket is not an enchantment, and is never touched below. */
    for ( paf = obj->affected;             paf != NULL; paf = paf->next )
        if ( paf->type != gsn_socket ) fail += 20;

    if (IS_OBJ_STAT(obj,ITEM_BLESS)) fail -= 15;
    if (IS_OBJ_STAT(obj,ITEM_GLOW))  fail -= 5;

    result = number_percent();

    /* the moment of truth */
    if (result < (fail / 4))  /* item destroyed */
    {
        act("$p flares blindingly... and evaporates!",ch,obj,NULL,TO_CHAR);
        act("$p flares blindingly... and evaporates!",ch,obj,NULL,TO_ROOM);
        obj_from_char(obj);
        extract_obj(obj);
        return;
    }
    if (result < (fail / 2)) /* item disenchanted */
    {
        act("$p glows brightly, then explodes...oops.",ch,obj,NULL,TO_CHAR);
        act("$p glows brightly, then explodes.",ch,obj,NULL,TO_ROOM);
        obj_from_char( obj );
        extract_obj( obj );
        return;
    }

    if ( result <= fail )  /* failed, no bad result */
    {
        send_to_char("Nothing seemed to happen.\n\r",ch);
        return;
    }

    obj_apply = calc_apply_stats();
    obj_modifier = calc_modifier(obj_apply, obj->item_type, 1 + number_bits(1));

    if ((obj_apply == APPLY_SAVING_PARA)   ||
        (obj_apply == APPLY_SAVING_ROD)    ||
        (obj_apply == APPLY_SAVING_PETRI)  ||
        (obj_apply == APPLY_SAVING_BREATH) ||
        (obj_apply == APPLY_SAVING_SPELL)  ||
        (obj_apply == APPLY_AC))
    { if (obj_modifier < 0)
        positive_result = 1;
      else
        positive_result = 0;
    }
    else
    { if (obj_modifier > 0)
        positive_result = 1;
      else
        positive_result = 0;
    }

    /* now add the enchantments -- and say so: SECONDARY refuses an
       enchanted weapon, and nothing set this flag (audit, 2026-10-22) */
    obj->enchanted = true;

    if (obj->level < LEVEL_HERO1)
        obj->level = sh_int_clamp( UMIN(LEVEL_HERO1 - 1,obj->level + 1) );

    found = 0;
    do_extract = 0;

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( paf->location == obj_apply && paf->type != gsn_socket )
        {   paf->modifier += obj_modifier;
            if (paf->modifier == 0) do_extract = 1;
            found = 1;
            break;
        }
    if (!found)
    { paf = new_affect();
      paf->type       = -1;
      paf->level      = (sh_int)(level);
      paf->duration   = -1;
      paf->location   = (sh_int)(obj_apply);
      paf->modifier   = (obj_modifier);
      paf->bitvector  = 0;
      paf->bitvector2 = 0;
      paf->next       = obj->affected;
      obj->affected   = paf;
    }
    if ((found) && (do_extract) && (obj->affected != NULL))
    { if (obj->affected->location == obj_apply && obj->affected->type != gsn_socket)
      { del_paf = obj->affected;
        obj->affected = obj->affected->next;
        del_paf->next = NULL;
        free_affect(del_paf);
      }
      else
      { for (paf = obj->affected; paf != NULL; paf = paf->next)
          if (paf -> next != NULL)
            if (paf->next->location == obj_apply && paf->next->type != gsn_socket)
            { del_paf = paf->next;
              paf->next = paf->next->next;
              del_paf->next = NULL;
              free_affect(del_paf);
              break;
            }
      }
    }
    if (positive_result)
    {
        act("$p shimmers with a gold aura.",ch,obj,NULL,TO_CHAR);
        act("$p shimmers with a gold aura.",ch,obj,NULL,TO_ROOM);
        SET_BIT(obj->extra_flags, ITEM_MAGIC);
    }
    else
    {
        act("$p shimmers with a black aura.",ch,obj,NULL,TO_CHAR);
        act("$p shimmers with a black aura.",ch,obj,NULL,TO_ROOM);
        SET_BIT(obj->extra_flags, ITEM_MAGIC);
    }
    return;

}


void spell_enchant_armor( int sn, int level, CHAR_DATA *ch, void *vo )
{
    OBJ_DATA *obj = (OBJ_DATA *) vo;
    AFFECT_DATA *paf;
    int result, fail;
    int ac_bonus, added;
    bool ac_found = false;

    if (obj->item_type != ITEM_ARMOR)
    {
	send_to_char("That isn't an armor.\n\r",ch);
	return;
    }

    if (obj->wear_loc != -1)
    {
	send_to_char("The item must be carried to be enchanted.\n\r",ch);
	return;
    }

    /* A dungeon piece is held under its ceiling (dungeon_loot.c). */
    if ( dungeon_enchant_refused( ch, obj ) )
	return;

    /* this means they have no bonus */
    ac_bonus = 0;
    fail = 0;
    /* find the bonuses */
    	for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
    	{
	    if ( paf->location == APPLY_AC )
            {
	    	ac_bonus += paf->modifier;
 	    }

	    else  /* things get a little harder */
	    	fail += 5;
    	}

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
    {
	/* A socket is not an enchantment, and is never touched below. */
	if ( paf->type == gsn_socket )
	    continue;
	if ( paf->location == APPLY_AC )
  	{
	    ac_bonus += paf->modifier;
	    ac_found = true;
	}

	else /* things get a little harder */
	    fail += 5;
    }

    /* apply other modifiers */
    fail += -10 * ac_bonus;

    if (IS_OBJ_STAT(obj,ITEM_BLESS))
	fail -= 15;
    if (IS_OBJ_STAT(obj,ITEM_GLOW))
	fail -= 5;

    fail = URANGE(5,fail,95);

    result = number_percent();

    /* the moment of truth */
    if (result < (fail / 4))  /* item destroyed */
    {
	act("$p glows blue, then fades...",ch,obj,NULL,TO_CHAR);
	act("$p glows blue, then fades...",ch,obj,NULL,TO_ROOM);
        /* Damaged, and still theirs. It was taken out of the inventory
           and put nowhere: lost to the player and left in object_list
           with no owner, room or container (audit lead, 2026-10-22). */
        obj->condition = 1;
        SET_BIT(obj->extra_flags, ITEM_DAMAGED);
	return;
    }

    if (result < (fail / 2)) /* item disenchanted */
    {
	act("$p glows brightly, then explodes...oops.",ch,obj,NULL,TO_CHAR);
	act("$p glows brightly, then explodes.",ch,obj,NULL,TO_ROOM);
        obj_from_char( obj );
        extract_obj( obj );
	return;
    }

    if ( result <= fail )  /* failed, no bad result */
    {
	send_to_char("Nothing seemed to happen.\n\r",ch);
	return;
    }

    /* A mobile -- or staff switched into one -- has no learned table
       (code review, 2026-12-01: this read ch->pcdata unguarded); it
       enchants as a well-practised hand. */
    if (result >= (100 - (IS_NPC(ch) ? 75 : ch->pcdata->learned[sn])/5*3))  /* success! */
    {
	act("$p shimmers with a gold aura.",ch,obj,NULL,TO_CHAR);
	act("$p shimmers with a gold aura.",ch,obj,NULL,TO_ROOM);
	SET_BIT(obj->extra_flags, ITEM_MAGIC);
	added = -1;
    }
    else  /* exceptional enchant */
    {
	act("$p glows a brillant gold!",ch,obj,NULL,TO_CHAR);
	act("$p glows a brillant gold!",ch,obj,NULL,TO_ROOM);
	SET_BIT(obj->extra_flags,ITEM_MAGIC);
	SET_BIT(obj->extra_flags,ITEM_GLOW);
	added = -2;
    }

    /* now add the enchantments -- and say so: SECONDARY refuses an
       enchanted weapon, and nothing set this flag (audit, 2026-10-22) */
    obj->enchanted = true;

    if (obj->level < LEVEL_HERO1)
	obj->level = sh_int_clamp( UMIN(LEVEL_HERO1 - 1,obj->level + 1) );

    if (!ac_found)
    { paf = new_affect();
      paf->type       = -1;
      paf->level      = (sh_int)(level);
      paf->duration   = -1;
      paf->location   = APPLY_AC;
      paf->modifier   = (added);
      paf->bitvector  = 0;
      paf->bitvector2 = 0;
      paf->next       = obj->affected;
      obj->affected   = paf;
    }
    else
    { for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( paf->location == APPLY_AC && paf->type != gsn_socket )
        {   paf->modifier += added;
            break;
        }
    }
}




void spell_enchant_weapon( int sn, int level, CHAR_DATA *ch, void *vo )
{
    OBJ_DATA *obj = (OBJ_DATA *) vo;
    AFFECT_DATA *paf;
    int result, fail;
    int hit_bonus, dam_bonus, added;
    bool hit_found = false, dam_found = false;

    if (obj->item_type != ITEM_WEAPON)
    {
	send_to_char("That isn't a weapon.\n\r",ch);
	return;
    }

    if (obj->wear_loc != -1)
    {
	send_to_char("The item must be carried to be enchanted.\n\r",ch);
	return;
    }

    /* A dungeon piece is held under its ceiling (dungeon_loot.c). */
    if ( dungeon_enchant_refused( ch, obj ) )
	return;

    /* this means they have no bonus */
    hit_bonus = 0;
    dam_bonus = 0;
    fail = 25;	/* base 25% chance of failure */

    /* find the bonuses */
	for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
	{
	    if ( paf->location == APPLY_HITROLL )
	    {
		hit_bonus += paf->modifier;
	    }

	    else if (paf->location == APPLY_DAMROLL )
	    {
		dam_bonus += paf->modifier;
	    }

	    else  /* things get a little harder */
		fail += 10;
	}

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
    {
	/* A socket is not an enchantment, and is never touched below. */
	if ( paf->type == gsn_socket )
	    continue;
	if ( paf->location == APPLY_HITROLL )
	{
	    hit_bonus += paf->modifier;
	    hit_found = true;
	}

	else if (paf->location == APPLY_DAMROLL )
	{
	    dam_bonus += paf->modifier;
	    dam_found = true;
	}

	else /* things get a little harder */
	    fail += 10;
    }

    fail += 5 * hit_bonus;
    fail += 5 * dam_bonus;
    /* apply other modifiers */

    if (IS_OBJ_STAT(obj,ITEM_BLESS))
	fail -= 15;
    if (IS_OBJ_STAT(obj,ITEM_GLOW))
	fail -= 5;

    fail = URANGE(5,fail,95);

    result = number_percent();

    /* the moment of truth */
    if (result < (fail / 2))  /* item destroyed */
    {
	act("$p shivers violently and explodes!",ch,obj,NULL,TO_CHAR);
	act("$p shivers violently and explodes!",ch,obj,NULL,TO_ROOM);
        obj_from_char(obj);
	extract_obj(obj);
	return;
    }

    if ( result <= fail )  /* failed, no bad result */
    {
	send_to_char("Nothing seemed to happen.\n\r",ch);
	return;
    }

    /* A mobile -- or staff switched into one -- has no learned table
       (code review, 2026-12-01: this read ch->pcdata unguarded); it
       enchants as a well-practised hand. */
    if (result >= (100 - (IS_NPC(ch) ? 75 : ch->pcdata->learned[sn])/5*3))  /* success! */
    {
	act("$p glows blue.",ch,obj,NULL,TO_CHAR);
	act("$p glows blue.",ch,obj,NULL,TO_ROOM);
	SET_BIT(obj->extra_flags, ITEM_MAGIC);
	added = 1;
    }

    else  /* exceptional enchant */
    {
	act("$p glows a brillant blue!",ch,obj,NULL,TO_CHAR);
	act("$p glows a brillant blue!",ch,obj,NULL,TO_ROOM);
	SET_BIT(obj->extra_flags,ITEM_MAGIC);
	SET_BIT(obj->extra_flags,ITEM_GLOW);
	added = 2;
    }

    /* now add the enchantments -- and say so: SECONDARY refuses an
       enchanted weapon, and nothing set this flag (audit, 2026-10-22) */
    obj->enchanted = true;

    if (obj->level < LEVEL_HERO1 - 1)
	obj->level = sh_int_clamp( UMIN(LEVEL_HERO1 - 1,obj->level + 1) );

    if (!dam_found)
    { paf = new_affect();
      paf->type	      = -1;
      paf->level      = (sh_int)(level);
      paf->duration   = -1;
      paf->location   = APPLY_DAMROLL;
      paf->modifier   =  (added);
      paf->bitvector  = 0;
      paf->bitvector2 = 0;
      paf->next	      = obj->affected;
      obj->affected   = paf;
    }
    else
    { for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( paf->location == APPLY_DAMROLL && paf->type != gsn_socket )
        {   paf->modifier += added;
            break;
        }
    }

    if (!hit_found)
    { paf = new_affect();
      paf->type       = -1;
      paf->level      = (sh_int)(level);
      paf->duration   = -1;
      paf->location   = APPLY_HITROLL;
      paf->modifier   =  (added);
      paf->bitvector  = 0;
      paf->bitvector2 = 0;
      paf->next       = obj->affected;
      obj->affected   = paf;
    }
    else
    { for ( paf = obj->affected; paf != NULL; paf = paf->next )
        if ( paf->location == APPLY_HITROLL && paf->type != gsn_socket )
        {   paf->modifier += added;
            break;
        }
    }


}



/*
 * Drain XP, MANA, HP.
 * Caster gains HP.
 */
void spell_energy_drain( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    if ( saves_spell( level, victim ) )
    {
	send_to_char("You feel a momentary chill.\n\r",victim);
	return;
    }

    alignment_shift( ch, -50, true );
    dam		 = dice(3, ch->level/3);
    /* A victim of level 2 or below took the caster's own hit points plus
       one -- old ROM's instant kill. They take the drain's damage now,
       and nothing more: no experience, mana or endurance drained, and
       nothing back to the caster (review, 2026-12-01). */
    if ( victim->level > 2 )
    {
	playlog_exp_as( "drained" );
	gain_exp( victim, 0 - 2 * number_range( level/3, level / 2 ) );
	victim->mana	= (int)(victim->mana - victim->mana * .15);
	victim->move	= (int)(victim->move - victim->move * .15);
	/* As vampiric touch: nothing back from what negative energy cannot
	   hurt, half from what resists it. */
	if ( check_immune( victim, DAM_NEGATIVE ) == IS_RESISTANT )
	    ch->hit = (int)UMIN( ch->max_hit, ch->hit + dam / 4 );
	else if ( check_immune( victim, DAM_NEGATIVE ) != IS_IMMUNE )
	    ch->hit = (int)UMIN( ch->max_hit, ch->hit + dam / 2 );
    }

    send_to_char("You feel your life slipping away!\n\r",victim);
    send_to_char("Wow....what a rush!\n\r",ch);
    damage( ch, victim, dam, sn, DAM_NEGATIVE );

    return;
}



/*
 * Fireball's damage roll, on its own so that anything priced as "the
 * same as a fireball" -- pyrotechnics is -- reads the same table and
 * cannot drift from it when fireball is retuned.
 */
int fireball_damage_roll( int level )
{
    static const sh_int dam_each[] =
    {
	  0,
	  0,   0,   0,   0,   0,	  0,   0,   0,   0,   0,
	  0,   0,   0,   0,  30,	 35,  40,  45,  50,  55,
	 60,  65,  70,  75,  80,	 82,  84,  86,  88,  90,
	 92,  94,  96,  98, 100,	102, 104, 106, 108, 110,
	112, 114, 116, 118, 120,	122, 124, 126, 128, 130
    };

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    return number_range( dam_each[level] / 2, dam_each[level] * 2 );
}


void spell_fireball( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    dam		= fireball_damage_roll( level );
    level	= URANGE( 0, level, 50 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_FIRE );
    return;
}



void spell_flamestrike( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    /* It was a flat 8d8 at every level, a scratch by 50 (class review,
       2026-10-27): it grows with the cleric now (flamestrike_dice). The
       scale-up was for player classes; a mobile casting it -- the 99 with
       spec_cast_cleric -- keeps the old 8d8, or a level 50 priest's
       flamestrike rose from 36 to 250 on average, past harm's cap of 100
       (review, 2026-10-27: PvE was not what the change was for). */
    if ( IS_NPC(ch) )
	dam = dice( 8, 8 );
    else
	dam = dice( flamestrike_dice( level, ch->class == CLASS_CLERIC ),
		    FLAMESTRIKE_SIDES );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_FIRE );
    return;
}



void spell_faerie_fire( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_FAERIE_FIRE) )
	return;
    if(is_safe_spell(ch,victim,false) )
	return;

    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(3 + level/8);
    af.location  = APPLY_AC;
    af.modifier  = (10 + level);
    af.bitvector = AFF_FAERIE_FIRE;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You are surrounded by a pink outline.\n\r", victim );
    act( "$n is surrounded by a pink outline.", victim, NULL, NULL, TO_ROOM );
    return;
}



void spell_faerie_fog( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    CHAR_DATA *ich;

    /* A hostile act: the caster's escape grace and Vanish end, whether
       it was CAST, a wand, a scroll or a pill (abilities_hero.c). */
    escape_grace_break( ch );

    act( "$n conjures a cloud of purple smoke.", ch, NULL, NULL, TO_ROOM );
    send_to_char( "You conjure a cloud of purple smoke.\n\r", ch );

    for ( ich = ch->in_room->people; ich != NULL; ich = ich->next_in_room )
    {
	if ( !IS_NPC(ich) && IS_SET(ich->act, PLR_WIZINVIS) )
	    continue;

	/* Not into a Frozen Tomb or a Divine Refuge, nor from one, nor at
	   a player inside a dungeon (abilities_hero.c). */
	if ( ich == ch || hostile_room_spell_spares( ch, ich ) || saves_spell( level, ich ) )
	    continue;

	affect_strip ( ich, gsn_invis			);
	affect_strip ( ich, gsn_mass_invis		);
	affect_strip ( ich, gsn_sneak			);
	affect_strip ( ich, gsn_stealth			);
	vanish_break ( ich );
	REMOVE_BIT   ( ich->affected_by, AFF_HIDE	);
	REMOVE_BIT   ( ich->affected_by, AFF_INVISIBLE	);
	REMOVE_BIT   ( ich->affected_by, AFF_SNEAK	);
	REMOVE_BIT   ( ich->affected_by2, AFF2_STEALTH	);
	REMOVE_BIT   ( ich->affected_by2, AFF2_SHADOWMELD );
	act( "$n is revealed!", ich, NULL, NULL, TO_ROOM );
	send_to_char( "You are revealed!\n\r", ich );
    }

    return;
}



void spell_fly( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_FLYING) )
    {
	if (victim == ch)
	  send_to_char("You are already airborne.\n\r",ch);
	else
	  act("$N doesn't need your help to fly.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(level + 3);
    af.location  = 0;
    af.modifier  = 0;
    af.bitvector = AFF_FLYING;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your feet rise off the ground.\n\r", victim );
    act( "$n's feet rise off the ground.", victim, NULL, NULL, TO_ROOM );
    return;
}

/* RT clerical berserking spell */

void spell_frenzy(int sn, int level, CHAR_DATA *ch, void *vo)
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if (is_affected(victim,sn) || IS_AFFECTED(victim,AFF_BERSERK))
    {
	if (victim == ch)
	  send_to_char("You are already in a frenzy.\n\r",ch);
	else
	  act("$N is already in a frenzy.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if (is_affected(victim,skill_lookup("calm")))
    {
	if (victim == ch)
	  send_to_char("Why don't you just relax for a while?\n\r",ch);
	else
	  act("$N doesn't look like $e wants to fight anymore.",
	      ch,NULL,victim,TO_CHAR);
	return;
    }
if(!IS_IMMORTAL(ch) )
  {
 if ((IS_GOOD(ch) && !IS_GOOD(victim)) ||
	(IS_NEUTRAL(ch) && !IS_NEUTRAL(victim)) ||
	(IS_EVIL(ch) && !IS_EVIL(victim)))
    {
	act("Your god doesn't seem to like $N",ch,NULL,victim,TO_CHAR);
	return;
    }
  }

    af.type 	 = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration	 = (sh_int)(level / 3);
    af.modifier  = (level / 6);
    af.bitvector = 0;
    af.bitvector2 = 0;

    af.location  = APPLY_HITROLL;
    affect_to_char(victim,&af);

    af.location  = APPLY_DAMROLL;
    affect_to_char(victim,&af);

    af.modifier  = (10 * (level / 6));
    af.location  = APPLY_AC;
    affect_to_char(victim,&af);

    send_to_char("You are filled with holy wrath!\n\r",victim);
    act("$n gets a wild look in $s eyes!",victim,NULL,NULL,TO_ROOM);
}

/* Whether a travel spell of this mode may not leave the caster's room. */
static bool travel_from_refuses( CHAR_DATA *ch, int mode )
{
    if ( ch->in_room == NULL || IS_SET(ch->in_room->room_flags, ROOM_JAIL) )
	return true;
    if ( mode == TRAVEL_GATE && IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL) )
	return true;
    if ( mode == TRAVEL_ASTRAL
    &&   psionic_remote_room_blocked( ch, ch->in_room, false, false ) )
	return true;
    return false;
}

/* Whether a travel spell may not arrive in room, whoever is there: the
   room's own rules, the same for a character's room and an area's
   entrance. */
static bool travel_room_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *room, int mode )
{
    if ( room == NULL || room == ch->in_room
    ||   IS_SET(room->room_flags, ROOM_NO_RECALL)
    ||   IS_SET(room->room_flags, ROOM_JAIL)
    ||   IS_SET(room->room_flags, ROOM_DT)
    ||   !can_see_room( ch, room )
    ||   !can_enter_private_room( ch, room )
    ||   ( !IS_NPC(ch) && newbie_room_refuses( ch, room ) )
    ||   travel_spell_refuses( ch, room ) )
	return true;
    if ( mode == TRAVEL_ASTRAL
    &&   psionic_remote_room_blocked( ch, room, true, true ) )
	return true;
    return false;
}


/* RT ROM-style gate */

/*
 * Who a travel spell takes you to: the first character by that name you
 * could actually reach, and with "2.name" the second such. get_char_world
 * took the first match in the world, reachable or not, so "kitten" found a
 * level 45 kitten and the spell failed while a reachable one sat in the
 * High Tower (Alaric, 2026-10-04).
 *
 * The owner's rules (2026-10-04):
 *   gate, earth travel, portal -- anyone not in a no-recall or jail room,
 *     not of immortal level, and not more than four levels above you.
 *   astral walk -- no level limit; it may leave a no-recall room but
 *     never enter one.
 * A mobile's summon immunity is not asked: it stops a mobile being pulled
 * to you, not you going to it, and nearly every mobile carries it. Nor is
 * its saving throw: a target that qualifies is reached. What walking in
 * would refuse is still refused -- staff and Mud School rooms, a private
 * room that is full, another class's guild hall, a guarded room,
 * Hyrule's order -- and so is a death trap. A player still needs
 * NOSUMMON off, and gate and earth travel still stop at hero level.
 * The portal spell never opens onto a fight or an aggressive mobile.
 */
CHAR_DATA *travel_target( CHAR_DATA *ch, char *argument, int level, int mode )
{
    char arg[MAX_INPUT_LENGTH];
    LIST_ITERATOR iter;
    CHAR_DATA *wch;
    int number;
    int count = 0;

    if ( travel_from_refuses( ch, mode ) )
	return NULL;

    number = number_argument( argument, arg );
    if ( arg[0] == '\0' )
	return NULL;

    FOR_EACH_CHARACTER( iter, wch )
    {
	ROOM_INDEX_DATA *room = wch->in_room;

	if ( wch == ch || room == NULL || room == ch->in_room
	||   !is_name( arg, wch->name ) || !can_see( ch, wch ) )
	    continue;

	/* A prisoner is reached by no travel spell, whatever the cell's
	   flags (jail.c: the sentence holds, never the room). A cell given
	   a door and no ROOM_JAIL let a gate take its caster in beside them,
	   and a portal open onto the cell, where summon already refused. */
	if ( IS_IMMORTAL(wch)
	||   is_jailed( wch )
	||   travel_room_refuses( ch, room, mode )
	||   ( !IS_NPC(wch) && IS_SET(wch->act, PLR_NOSUMMON) ) )
	    continue;

	if ( mode != TRAVEL_ASTRAL && wch->level > level + 4 )
	    continue;
	if ( mode == TRAVEL_GATE && !IS_NPC(wch) && wch->level >= LEVEL_HERO3 )
	    continue;
	if ( mode == TRAVEL_PORTAL
	&&   ( wch->fighting != NULL
	    || ( IS_NPC(wch) && IS_SET(wch->act, ACT_AGGRESSIVE) ) ) )
	    continue;

	if ( ++count == number )
	    return wch;
    }
    return NULL;
}

/*
 * Whether a player by this name is somewhere the caster can see, for
 * travel_destination: a player's name always wins over an area's
 * (owner, 2026-12-01), so GATE BOB with Bob out of reach fails rather
 * than going to an area that happens to be called Bob.
 */
static bool travel_player_named( CHAR_DATA *ch, const char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char copy[MAX_INPUT_LENGTH];
    DESCRIPTOR_DATA *d;

    toc_strlcpy( copy, argument, sizeof(copy) );
    number_argument( copy, arg );
    if ( arg[0] == '\0' )
	return false;
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	CHAR_DATA *wch = d->original != NULL ? d->original : d->character;

	if ( d->connected != CON_PLAYING || wch == NULL || wch == ch
	||   IS_NPC(wch) || !can_see( ch, wch ) )
	    continue;
	if ( is_name( arg, wch->name ) )
	    return true;
    }
    return false;
}

/*
 * Where GATE, PORTAL and EARTH TRAVEL go (owner, 2026-12-01): a
 * character's room (travel_target), or, when no character answers to
 * the name, the entrance of the area of that name as WALKTO finds it
 * (walkto_area_entrance). The entrance must pass every rule the spell
 * keeps for a character's room (travel_room_refuses) or the spell fails.
 * *victim is the character, or NULL for an area, whose name goes into
 * place.
 */
ROOM_INDEX_DATA *travel_destination( CHAR_DATA *ch, char *argument, int level,
                                     int mode, CHAR_DATA **victim,
                                     char *place, size_t place_size )
{
    ROOM_INDEX_DATA *room;

    if ( place_size > 0 )
	place[0] = '\0';
    if ( ( *victim = travel_target( ch, argument, level, mode ) ) != NULL )
	return (*victim)->in_room;
    if ( travel_from_refuses( ch, mode ) || travel_player_named( ch, argument ) )
	return NULL;
    if ( ( room = walkto_area_entrance( argument, place, place_size ) ) == NULL
    ||   travel_room_refuses( ch, room, mode ) )
	return NULL;
    return room;
}

void spell_gate( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    CHAR_DATA *victim;
    ROOM_INDEX_DATA *to;
    bool gate_pet;
    char buf[MAX_STRING_LENGTH];
    char place[96];


    /* A character, or an area's entrance (travel_destination). */
    if ( ( to = travel_destination( ch, target_name, level, TRAVEL_GATE,
                                    &victim, place, sizeof(place) ) ) == NULL )
    {
	send_to_char( "You failed.\n\r", ch );
	   return;
    }

    if (ch->pet != NULL && ch->in_room == ch->pet->in_room)
	gate_pet = true;
    else
	gate_pet = false;

    act("$n steps through a gate and vanishes.",ch,NULL,NULL,TO_ROOM);
    send_to_char("You step through a gate and vanish.\n\r",ch);
    char_from_room(ch);
    char_to_room(ch,to);

    act("$n has arrived through a gate.",ch,NULL,NULL,TO_ROOM);
    do_look(ch,"auto");

    if (gate_pet)
    {
	/* Out of its fight first, both sides, as RECALL does: char_from_room
	   ends none, so the pet arrived still fighting whoever it left and
	   set_fighting refused it any new fight (review, 2026-12-01). */
	stop_fighting( ch->pet, true );
	act("$n steps through a gate and vanishes.",ch->pet,NULL,NULL,TO_ROOM);
	send_to_char("You step through a gate and vanish.\n\r",ch->pet);
	char_from_room(ch->pet);
	char_to_room(ch->pet,to);
	act("$n has arrived through a gate.",ch->pet,NULL,NULL,TO_ROOM);
	do_look(ch->pet,"auto");
    }
    snprintf(buf, sizeof(buf), "%s has gated to %s. [Room: %d]",
         (ch->short_descr == NULL ? ch->name : ch->short_descr),
         victim == NULL ? place
         : (victim->short_descr == NULL ? victim->name : victim->short_descr),
          to->vnum);

    if (IS_SET(ch->act, PLR_WIZINVIS) )
      wizinfo(buf, ch->invis_level);
    else
      wizinfo(buf, 68);
}



void spell_giant_strength( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("You are already as strong as you can get!\n\r",ch);
	else
	  act("$N can't get any stronger.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.location  = APPLY_STR;
    af.modifier  = 1 + (level >= 18) + (level >= 25) + (level >= 32);
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your muscles surge with heightened power!\n\r", victim );
    act("$n's muscles surge with heightened power.",victim,NULL,NULL,TO_ROOM);
    return;
}



void spell_harm( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    dam = UMAX(  20, victim->hit - dice(1,4) );
    if ( saves_spell( level, victim ) )
	dam = UMIN( 50, dam / 2 );
    dam = UMIN( 100, dam );
    damage( ch, victim, dam, sn, DAM_HARM );
    return;
}

/* RT haste spell */

void spell_haste( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if (is_affected(victim,skill_lookup("slow") ) )
	 {
	  int sn1;
          sn1 = skill_lookup("slow");
	  affect_strip( victim, sn1);
	  send_to_char("You feel a little quicker.\n\r", victim);

	  if( victim != ch )
	  send_to_char("Ok.\n\r",ch);
	  return;
	 }

    if ( is_affected( victim, sn ) || IS_AFFECTED(victim,AFF_HASTE)
    ||   IS_SET(victim->off_flags,OFF_FAST))
    {
        if (victim == ch)
          send_to_char("You can't move any faster!\n\r",ch);
        else
          act("$N is already moving as fast as $e can.",
                 ch,NULL,victim,TO_CHAR);
           return;
    }

    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
	  af.duration  = (sh_int)(level/3);
    af.location  = APPLY_DEX;
    af.modifier  = 1 + (level >= 18) + (level >= 25) + (level >= 32);
    af.bitvector = AFF_HASTE;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You feel yourself moving more quickly.\n\r", victim );
    act("$n is moving more quickly.",victim,NULL,NULL,TO_ROOM);
    if ( ch != victim )
	   send_to_char( "Ok.\n\r", ch );
    return;
}

void spell_heat_metal( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    OBJ_DATA *obj_lose;
    OBJ_DATA *obj_next;
    int dam;
    int hit_it = 0;
    ROOM_INDEX_DATA *room = ch->in_room;

   if ( !saves_spell( level, victim) )
    {
	for ( obj_lose = victim->carrying; obj_lose != NULL; obj_lose = obj_next )
	{
	 obj_next = obj_lose->next_content;

	 if ( number_percent( ) > (obj_lose->level + 30) )
	   {
	    if ( number_bits( 2 ) != 0 )
		    continue;
        switch ( obj_lose->item_type )
                  {
                    case ITEM_ARMOR:
                        if ( obj_lose->value[0] > 0 )
                        {
                            if( IS_OBJ_STAT( obj_lose, ITEM_NOREMOVE) )
                            {
                                /* Filed down where it is worn: the bonus
                                   off at the old values and back at the new
                                   (the signs were once the other way round,
                                   and every heat left the wearer better
                                   armoured), the points into REPAIR's
                                   ledger, and wear REPAIR sees. */
                                gear_file_armor( victim, obj_lose );
                                /* Counted before the blow: an effect that
                                   landed is an effect, even if the blow
                                   kills (review, 2026-10-22 -- the cursed
                                   branches burned and said "no effect"). */
                                ++hit_it;
                                dam = GET_DAMROLL(ch) + dice(2, ch->level/2);
                                damage( ch, victim, dam, sn, DAM_FIRE );
                                if ( gone_after_blow( victim, room ) || gone_after_blow( ch, room ) )
                                    return;  /* victim killed */
                            }
                            else
                            {
                                act( "\n$n's $p warps and buckles from the heat, becoming unusable!",
                                     victim, obj_lose, NULL, TO_ROOM );
                                send_to_char("Your armor warps from the heat and falls into your pack -- take it to a repair shop.\n\r",
                                             victim);
                                /* Off first, at the values equip_char took
                                   away: unequip_char gives back exactly
                                   those. Filing it down first gave back
                                   less, and the extra subtraction this
                                   used to make kept a bonus for good. */
                                if ( obj_lose->wear_loc != WEAR_NONE )
                                    unequip_char(victim, obj_lose);
                                gear_file_armor( victim, obj_lose );
                                SET_BIT(obj_lose->extra_flags, ITEM_DAMAGED);
                                obj_lose->condition = 0;
                                dam = GET_DAMROLL(ch) + dice(1, ch->level/2);
                                if ( saves_spell( level, victim ) )
                                    dam /= 2;
                                damage( ch, victim, dam, sn, DAM_FIRE );
                                if ( gone_after_blow( victim, room ) || gone_after_blow( ch, room ) )
                                    return;  /* victim killed */
                                ++hit_it;
                            }
                        }
                        break;
                    case ITEM_WEAPON:
                        if ( obj_lose->value[0] > 0 )
                        {
                            if( IS_OBJ_STAT( obj_lose, ITEM_NOREMOVE) )
                            {
                                ++hit_it;       /* it burns where it is held */
                                dam = GET_DAMROLL(ch) + dice(2, ch->level/2);
                                damage( ch, victim, dam, sn, DAM_FIRE );
                                if ( gone_after_blow( victim, room ) || gone_after_blow( ch, room ) )
                                    return;  /* victim killed */
                            }
                            else
                            {
                                act( "\n$n's $p glows red-hot and warps, becoming unusable!",
                                     victim, obj_lose, NULL, TO_ROOM );
                                send_to_char("Your weapon warps from the heat and falls into your pack -- take it to a repair shop.\n\r",
                                             victim);
                                if ( obj_lose->wear_loc != WEAR_NONE )
                                    unequip_char(victim, obj_lose);
                                SET_BIT(obj_lose->extra_flags, ITEM_DAMAGED);
                                obj_lose->condition = 0;
                                dam = GET_DAMROLL(ch) + dice(1, ch->level/2);
                                if ( saves_spell( level, victim ) )
                                    dam /= 2;
                                damage( ch, victim, dam, sn, DAM_FIRE );
                                if ( gone_after_blow( victim, room ) || gone_after_blow( ch, room ) )
                                    return;  /* victim killed */
                                ++hit_it;
                            }
                        }
                        break;
                  }
	   }
	}
	if ( hit_it == 0)
	  send_to_char( "\nYour spell had no effect.\n", ch);
	return;
    }
    else
    {
	 act( "\n$N resists your spell.\n", ch, NULL, victim, TO_CHAR);
	 act( "\n$n uttered a syllable wrong.\n", ch, NULL, NULL, TO_NOTVICT );
	 return;
    }
}


/*
 * One casting of HEAL by this caster at this level, on this victim, with
 * no message: the spell and the pit healer's HEAL HEAL (misc.c), which
 * sells as many castings as a pool needs at once, share it.
 */
void heal_spell_apply( CHAR_DATA *ch, int level, CHAR_DATA *victim )
{
    int heal;
    int before = victim->hit;

    /* 100 at 25 and below, two more a level above it, stopping at 59:
       150 at 50, 168 at 59. A flat 100 fell from a third of a level 25's
       hit points to a sixth of a level 50's (class review, 2026-10-26). */
    heal = heal_spell_amount( level );

    if (ch->class != CLASS_CLERIC)
    {
    heal *=2;
    heal /=3;
    }

    victim->hit = (int)(UMIN( victim->hit + heal, victim->max_hit ));
    achievement_record_heal( ch, victim, before );
}

void spell_heal( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    heal_spell_apply( ch, level, victim );
    update_pos( victim );
    send_to_char( "A warm feeling fills your body.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}

/* RT really nasty high-level attack spell */
void spell_holy_word(int sn, int level, CHAR_DATA *ch, void *vo)
{
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    CHAR_DATA *vch_next;
    int dam;
    int bless_num, curse_num, frenzy_num;
    ROOM_INDEX_DATA *room = ch->in_room;

    bless_num = skill_lookup("bless");
    curse_num = skill_lookup("curse");
    frenzy_num = skill_lookup("frenzy");

    act("$n utters a word of divine power!",ch,NULL,NULL,TO_ROOM);
    send_to_char("You utter a word of divine power.\n\r",ch);

    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
	vch_next = vch->next_in_room;

	if ((IS_GOOD(ch) && IS_GOOD(vch)) ||
	    (IS_EVIL(ch) && IS_EVIL(vch)) ||
	    (IS_NEUTRAL(ch) && IS_NEUTRAL(vch)) )
	{
	  send_to_char("Your body surges with new power!\n\r",vch);
	  spell_frenzy(frenzy_num,level,ch,(void *) vch);
	  spell_bless(bless_num,level,ch,(void *) vch);
	}

	else if ((IS_GOOD(ch) && IS_EVIL(vch)) ||
		 (IS_EVIL(ch) && IS_GOOD(vch)) )
	{
	  if (!is_safe_spell(ch,vch,true))
	  {
	    spell_curse(curse_num,level,ch,(void *) vch);
	    send_to_char("You are struck down!\n\r",vch);
	    dam = dice(level,6);
	    damage(ch,vch,dam,sn,DAM_ENERGY);
	    /* The caster gone with a blow, or the next one in the room
	       with it: the word ends here (review, Dec 4, 2026). */
	    if ( gone_after_blow( ch, room ) )
		return;
	    if ( vch_next != NULL && !still_in_room( vch_next, room ) )
		break;
	  }
	}

	else if (IS_NEUTRAL(ch))
	{
	  if (!is_safe_spell(ch,vch,true))
	  {
	    spell_curse(curse_num,level/2,ch,(void *) vch);
	    send_to_char("You are struck down!\n\r",vch);
	    dam = dice(level,4);
	    damage(ch,vch,dam,sn,DAM_ENERGY);
	    if ( gone_after_blow( ch, room ) )
		return;
	    if ( vch_next != NULL && !still_in_room( vch_next, room ) )
		break;
	  }
	}
    }

    send_to_char("You feel drained.\n\r",ch);
    ch->move = 0;
    ch->hit /= 2;
}

void spell_identify( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    OBJ_DATA *obj = (OBJ_DATA *) vo;
    char buf[MAX_STRING_LENGTH];
    AFFECT_DATA *paf;

    if( IS_SET(obj->extra_flags, ITEM_NOIDENTIFY) )
       {
	 send_to_char("It appears to be magical.\n\r",ch);
	 return;
       }

    if(obj->item_type == ITEM_HERB)
    {
      send_to_char("It's an herb of some kind.\n\r",ch);
      return;
    }

    if(obj->item_type == ITEM_SPELL_COMPONENT)
    {
      send_to_char("It appears to be some kind of spell component.\n\r",ch);
      return;
    }


    {
        char price_buf[MAX_INPUT_LENGTH];

        format_price( obj->cost, price_buf, sizeof(price_buf) );
        snprintf( buf, sizeof(buf),
            "Object '%s' is type %s, extra flags %s.\n\r"
            "Weight is %d, worth %s, level is %d.\n\r",
            obj->name,
            item_type_name( obj ),
            extra_bit_name( obj->extra_flags ),
            obj->weight,
            price_buf,
            obj->level
            );
    }
    send_to_char( buf, ch );
    if ( alignment_obj_requirement( obj )[0] != '\0' )
    {
        snprintf( buf, sizeof(buf), "It may be worn only by %s.\n\r",
                  alignment_obj_requirement( obj ) );
        send_to_char( buf, ch );
    }

    switch ( obj->item_type )
    {
    case ITEM_SCROLL:
    case ITEM_POTION:
    case ITEM_PILL:
        snprintf( buf, sizeof(buf), "Level %d spells of:", obj->value[0] );
        send_to_char( buf, ch );

	if ( obj->value[1] >= 0 && obj->value[1] < MAX_SKILL )
	{
	    send_to_char( " '", ch );
	    send_to_char( skill_table[obj->value[1]].name, ch );
	    send_to_char( "'", ch );
	}

	if ( obj->value[2] >= 0 && obj->value[2] < MAX_SKILL )
	{
	    send_to_char( " '", ch );
	    send_to_char( skill_table[obj->value[2]].name, ch );
	    send_to_char( "'", ch );
	}

	if ( obj->value[3] >= 0 && obj->value[3] < MAX_SKILL )
	{
	    send_to_char( " '", ch );
	    send_to_char( skill_table[obj->value[3]].name, ch );
	    send_to_char( "'", ch );
	}

	send_to_char( ".\n\r", ch );
	break;

    case ITEM_WAND:
    case ITEM_STAFF:
        snprintf( buf, sizeof(buf), "Has %d(%d) charges of level %d",
            obj->value[1], obj->value[2], obj->value[0] );
        send_to_char( buf, ch );

	if ( obj->value[3] >= 0 && obj->value[3] < MAX_SKILL )
	{
	    send_to_char( " '", ch );
	    send_to_char( skill_table[obj->value[3]].name, ch );
	    send_to_char( "'", ch );
	}

	send_to_char( ".\n\r", ch );
	break;

    case ITEM_WEAPON:
 	send_to_char("Weapon type is ",ch);
	switch (obj->value[0])
	{
	    case(WEAPON_EXOTIC) : send_to_char("exotic.\n\r",ch);	break;
	    case(WEAPON_SWORD)  : send_to_char("sword.\n\r",ch);	break;
	    case(WEAPON_DAGGER) : send_to_char("dagger.\n\r",ch);	break;
	    case(WEAPON_SPEAR)	: send_to_char("spear/staff.\n\r",ch);	break;
	    case(WEAPON_MACE) 	: send_to_char("mace/club.\n\r",ch);	break;
	    case(WEAPON_AXE)	: send_to_char("axe.\n\r",ch);		break;
	    case(WEAPON_FLAIL)	: send_to_char("flail.\n\r",ch);	break;
	    case(WEAPON_WHIP)	: send_to_char("whip.\n\r",ch);		break;
	    case(WEAPON_POLEARM): send_to_char("polearm.\n\r",ch);	break;
	    case(WEAPON_BOW)    : send_to_char("bow.\n\r",ch);          break;
	    default		: send_to_char("unknown.\n\r",ch);	break;
 	}
        snprintf(buf, sizeof(buf), "Damage is %dd%d (average %d).\n\r",
                obj->value[1],obj->value[2],
                (1 + obj->value[2]) * obj->value[1] / 2);
        send_to_char( buf, ch );
        break;

    case ITEM_ARMOR:
        snprintf( buf, sizeof(buf),
        "Armor class is %d pierce, %d bash, %d slash, and %d vs. magic.\n\r",
            obj->value[0], obj->value[1], obj->value[2], obj->value[3] );
        send_to_char( buf, ch );
        break;
    }

    for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
    {
	if ( paf->location != APPLY_NONE && paf->modifier != 0 )
	{
            snprintf( buf, sizeof(buf), "Affects %s by %d.\n\r",
                affect_loc_name( paf->location ), paf->modifier );
            send_to_char( buf, ch );
        }
	/* An F record: a bit the object gives for as long as it is worn. */
	if ( paf->bitvector != 0 )
	{
            snprintf( buf, sizeof(buf), "Grants %s while worn.\n\r",
                affect_bit_name( paf->bitvector ) );
            send_to_char( buf, ch );
	}
    }

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
    {
	if ( paf->location != APPLY_NONE && paf->modifier != 0 )
	{
            snprintf( buf, sizeof(buf), "Affects %s by %d.\n\r",
                affect_loc_name( paf->location ), paf->modifier );
            send_to_char( buf, ch );
        }
    }

    dloot_reveal_hidden( ch, obj );

    return;
}



void spell_infravision( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_INFRARED) )
    {
	if (victim == ch)
	  send_to_char("You can already see in the dark.\n\r",ch);
	else
	  act("$N already has infravision.\n\r",ch,NULL,victim,TO_CHAR);
	return;
    }
    act( "$n's eyes glow red.", victim, NULL, NULL, TO_ROOM );
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = (sh_int)(2 * level);
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_INFRARED;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your eyes glow red.\n\r", victim );
    return;
}



void spell_invis( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(ch);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_INVISIBLE) )
	return;

    act( "$n fades out of existence.", victim, NULL, NULL, TO_ROOM );
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = 24;
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_INVISIBLE;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You fade out of existence.\n\r", victim );
    return;
}



void spell_know_alignment( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    char *msg;
    int ap;

    ap = victim->alignment;

    if ( !IS_NPC(victim) )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "$N is %s, %s.",
                  alignment_tier_name( ap ),
                  ap >= 300 ? "of the light" : ap <= -300 ? "of the dark"
                            : "between the light and the dark" );
        act( buf, ch, NULL, victim, TO_CHAR );
        return;
    }

         if ( ap >  700 ) msg = "$N has a pure and good aura.";
    else if ( ap >  350 ) msg = "$N is of excellent moral character.";
    else if ( ap >  100 ) msg = "$N is often kind and thoughtful.";
    else if ( ap > -100 ) msg = "$N doesn't have a firm moral commitment.";
    else if ( ap > -350 ) msg = "$N lies to $S friends.";
    else if ( ap > -700 ) msg = "$N is a black-hearted murderer.";
    else msg = "$N is the embodiment of pure evil!.";

    act( msg, ch, NULL, victim, TO_CHAR );
    return;
}



void spell_lightning_bolt( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    /* Every mage keeps lightning bolt in any guild, and its table stopped
       at 64 by level 50 (class review, 2026-10-27): it grows with the mage
       now (lightning_bolt_dice), below acid blast's level d12. A mobile
       keeps the old table: the scale-up was for player classes. */
    if ( IS_NPC(ch) )
    {
	static const sh_int dam_each[] =
	{
	     0,
	     0,  0,  0,  0,  0,	 0,  0,  0, 25, 28,
	    31, 34, 37, 40, 40,	41, 42, 42, 43, 44,
	    44, 45, 46, 46, 47,	48, 48, 49, 50, 50,
	    51, 52, 52, 53, 54,	54, 55, 56, 56, 57,
	    58, 58, 59, 60, 60,	61, 62, 62, 63, 64
	};
	int lv = URANGE( 0, level, (int)( sizeof(dam_each) / sizeof(dam_each[0]) ) - 1 );

	dam = number_range( dam_each[lv] / 2, dam_each[lv] * 2 );
    }
    else
	dam = dice( lightning_bolt_dice( level, ch->class == CLASS_MAGE ),
		    LIGHTNING_BOLT_SIDES );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_LIGHTNING );
    return;
}



void spell_locate_object( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    char buf[MAX_INPUT_LENGTH];
    char buffer[4*MAX_STRING_LENGTH];
    OBJ_DATA *obj;
    OBJ_DATA *in_obj;
    bool found;
    int number = 0, max_found;
    LIST_ITERATOR iter;

    if(!IS_NPC(ch) && ch->pcdata->on_quest)
    {
      send_to_char("You must prove that you know the game. This spell will not\n\r",ch);
      send_to_char("function while you are a Hero Quest.\n\r",ch);
      return;
    }

    found = false;
    number = 0;
    buffer[0] = '\0';
    max_found = IS_IMMORTAL(ch) ? 200 : 2 * level;

    FOR_EACH_OBJECT( iter, obj )
    {
	if ( !can_see_obj( ch, obj ) || !is_name( target_name, obj->name )
	||   (!IS_IMMORTAL(ch) && number_percent() > 2 * level)
	||   ch->level < obj->level
	||  (IS_SET(obj->extra_flags,ITEM_NOLOCATE) && !IS_IMMORTAL(ch) ) )
	    continue;

        if (obj->carried_by != NULL
        && IS_IMMORTAL(obj->carried_by)
        && !IS_NPC(obj->carried_by))
        continue;

	found = true;
	number++;

	for ( in_obj = obj; in_obj->in_obj != NULL; in_obj = in_obj->in_obj )
	    ;


	if ( in_obj->carried_by != NULL )
	{
	    snprintf( buf, sizeof(buf), "%s carried by %s\n\r",
		obj->short_descr, PERS(in_obj->carried_by, ch) );
	}
	else
	{
	    if (IS_IMMORTAL(ch) && in_obj->in_room != NULL )
		snprintf( buf, sizeof(buf), "%s in %s [Room %d]\n\r",
		    obj->short_descr,
		    in_obj->in_room->name, in_obj->in_room->vnum);
	    else
		snprintf( buf, sizeof(buf), "%s in %s\n\r",
		    obj->short_descr, in_obj->in_room == NULL
			? "somewhere" : in_obj->in_room->name );
	}

	buf[0] = UPPER(buf[0]);
	toc_strlcat(buffer, buf, sizeof(buffer));

	if (number >= max_found)
	    break;
    }

    if ( !found )
	send_to_char( "Nothing like that in heaven or earth.\n\r", ch );
    else if (ch->lines)
	page_to_char(buffer,ch);
    else
	send_to_char(buffer,ch);

    return;
}



void spell_magic_missile( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    static const sh_int dam_each[] =
    {
	 0,
	 4,  5,  5,  6,  6,	 6,  7,  7,  7,  7,
	 7,  8,  8,  8,  8,	 8,  9,  9,  9,  9,
	 9,  9, 10, 10, 10,	10,  10, 10, 11, 11,
	11, 11, 11, 12, 12,	12, 12, 12, 12, 12,
	13, 13, 13, 13, 13,	13, 13, 13, 13, 13
    };
    int dam;
    int missiles = 1 + level/10;
    int count;
    ROOM_INDEX_DATA *room = ch->in_room;

    if(number_percent() > 90)
	missiles += 1;

    for( count = 0; count < missiles; count++)
    {
      level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
      level	= UMAX(0, level);
      dam	= number_range( dam_each[level] / 2, dam_each[level] * 2 );
      if ( saves_spell( level, victim ) )
	dam /= 2;
      damage( ch, victim, dam, sn, DAM_ENERGY );
      if ( gone_after_blow( victim, room ) || gone_after_blow( ch, room ) )
	  return;  /* victim was killed */
    }
    return;
}

void spell_mana_convert( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    int vitalize;
    int counter;

    if( ch->mana + 15 >= ch->max_mana )
    {
      send_to_char("You are already at your peak power level.\n\r",ch);
      return;
    }

    counter = 0; /* Default the guy to cleric mana convert */

    if( ch->class != CLASS_CLERIC
    && ( !IS_NPC(ch) && ch->pcdata->guild != GUILD_CLERIC) )
       counter = 1;  /* Then the guy uses mage mana convert */

    /* Special case for the C/M, so they use the mage mana convert*/
    if (!IS_NPC(ch) && ch->class == CLASS_CLERIC
    &&  ch->pcdata->guild == GUILD_MAGE)
       counter = 1;

    if (counter == 1)
    {
	 if( class_table[ch->class].fMana )
	   vitalize = dice(10,5) + level/2;
	 else
	   vitalize = dice(5,10) + level/3;

	 if(ch->hit <= 60)
	 {
	   send_to_char("You don't have enough stamina to use this spell.\n\r",ch);
	   return;
	 }
	 else
	 {
	   if ( class_table[ch->class].fMana )
		   ch->hit -= dice( 10, 4 );
	   else
		  ch->hit -= dice(8, 5);

	   ch->mana = (int)(UMIN( ch->mana + vitalize, ch->max_mana));
	   send_to_char("Power flows into you.\n\r", ch);
	   return;
	 }
    }
    else  /* temp clause to avoid clerics from healing selves*/
    {

	 if(ch->move <= 25)
	 {
	   send_to_char("You don't have enough movement to use this spell.\n\r",ch);
	   return;
	 }
	 else
	 {
	  if( ch->move < 100)
	    vitalize = ch->move/3;
	  else if( ch->move < 200)
	    vitalize = ch->move/4;
	  else if( ch->move < 300 )
	    vitalize = ch->move/5;
	  else if( ch->move < 400)
		vitalize = ch->move/6;
	  else if( ch->move < 500)
		vitalize = ch->move/7;
	  else if( ch->move < 600)
		vitalize = ch->move/8;
	  else if( ch->move < 800)
		vitalize = ch->move/9;
	  else
		vitalize = ch->move/10;

	  vitalize = number_range( vitalize / 2, (vitalize + ch->level/4)*2 );

	   ch->mana = (int)(UMIN( ch->mana + vitalize, ch->max_mana));
	   ch->move = 0;
	   send_to_char("Power flows into you.\n\r", ch);
	   return;
	 }
    }
}

void spell_mass_healing(int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    CHAR_DATA *gch;
    int heal_num, refresh_num;

    heal_num = skill_lookup("heal");
    refresh_num = skill_lookup("refresh");

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ((IS_NPC(ch) && IS_NPC(gch)) ||
	    (!IS_NPC(ch) && !IS_NPC(gch)))
	{
	    spell_heal(heal_num,level,ch,(void *) gch);
	    spell_refresh(refresh_num,level,ch,(void *) gch);
	}
    }
}


void spell_mass_invis( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    AFFECT_DATA af;
    CHAR_DATA *gch;

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ( !is_same_group( gch, ch ) || IS_AFFECTED(gch, AFF_INVISIBLE) )
	    continue;
	act( "$n slowly fades out of existence.", gch, NULL, NULL, TO_ROOM );
	send_to_char( "You slowly fade out of existence.\n\r", gch );
	af.type      = (sh_int)(sn);
	af.level     = (sh_int)(level/2);
	af.duration  = 24;
	af.location  = APPLY_NONE;
	af.modifier  = 0;
	af.bitvector = AFF_INVISIBLE;
	af.bitvector2 = 0;
	affect_to_char( gch, &af );
    }
    send_to_char( "Ok.\n\r", ch );

    return;
}

/* added by Eclipse */
void spell_mass_sanctuary( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    AFFECT_DATA af;
    CHAR_DATA *gch;

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ( !is_same_group( gch, ch ) || IS_AFFECTED(gch, AFF_SANCTUARY) )
	    continue;
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(number_fuzzy( level / 4 ));
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_SANCTUARY;
    af.bitvector2 = 0;
    affect_to_char( gch, &af );
    act( "$n is surrounded by a white aura.", gch, NULL, NULL, TO_ROOM );
    send_to_char( "You are surrounded by a white aura.\n\r", gch );

    }
    send_to_char( "Ok.\n\r", ch );

    return;
}


void spell_null( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    send_to_char( "That's not a spell!\n\r", ch );
    return;
}



void spell_pass_door( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_PASS_DOOR) )
    {
	if (victim == ch)
	  send_to_char("You are already out of phase.\n\r",ch);
	else
	  act("$N is already shifted out of phase.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = (sh_int)(number_fuzzy( level / 2 ));
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_PASS_DOOR;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    act( "$n turns translucent.", victim, NULL, NULL, TO_ROOM );
    send_to_char( "You turn translucent.\n\r", victim );
    return;
}

/* RT plague spell, very nasty */

void spell_plague( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

	if (!IS_NPC(ch) && !IS_NPC(victim)
	&& ( ch->pcdata->castle == 0 )
	&& ( victim->pcdata->castle == 0)
	&& ch->level - victim->level <= 5 )
	{
	  send_to_char("You are unable to affect your victim.\n\r",ch);
	  return;
	}

    if (saves_spell_luck( level, victim, "the sickness passes you by." ) ||
        (IS_NPC(victim) && IS_SET(victim->act,ACT_UNDEAD)))
    {
	if (ch == victim)
	  send_to_char("You feel momentarily ill, but it passes.\n\r",ch);
	else
	  act("$N seems to be unaffected.",ch,NULL,victim,TO_CHAR);
	return;
    }

    af.type 	  = (sh_int)(sn);
    af.level	  = (sh_int)(level * 3/4);
    af.duration  = (sh_int)(level);
    af.location  = APPLY_STR;
    af.modifier  = -5;
    af.bitvector = AFF_PLAGUE;
    af.bitvector2 = 0;
    affect_join(victim,&af);

    send_to_char
      ("You scream in agony as plague sores erupt from your skin.\n\r",victim);
    act("$n screams in agony as plague sores erupt from $s skin.",
	victim,NULL,NULL,TO_ROOM);
}

void spell_poison( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

        if(is_safe_spell(ch,victim,false) )
	{
	  send_to_char("You are unable to affect your victim.\n\r",ch);
	  return;
	}

    if ( saves_spell_luck( level, victim, "the poison does not take." ) )
    {
	act("$n turns slightly green, but it passes.",victim,NULL,NULL,TO_ROOM);
	send_to_char("You feel momentarily ill, but it passes.\n\r",victim);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.location  = APPLY_STR;
    af.modifier  = -2;
    af.bitvector = AFF_POISON;
    af.bitvector2 = 0;
    affect_join( victim, &af );
    send_to_char( "You feel very sick.\n\r", victim );
    act("$n looks very ill.",victim,NULL,NULL,TO_ROOM);
    return;
}


void spell_power_gloves( int sn, int level, CHAR_DATA *ch, void *vo)
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("Your hands are already bursting with energy.\n\r",ch);
	else
	  act("$N's hands are already glowing .",ch,NULL,victim,TO_CHAR);
	return;
    }


    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = 12;
    af.location  = APPLY_DAMROLL;
    if(IS_IMMORTAL(ch) )
    af.modifier  = (level/2);
    else
    af.modifier  = (dice(1,6) * level/10);
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Mystical power envelopes your hands.\n\r", ch );
    act( "$n's hands begin to glow with a mystic light.", victim,
	   NULL, NULL, TO_ROOM );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}


void spell_protection( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_PROTECT) )
    {
	if (victim == ch)
	  send_to_char("You are already protected.\n\r",ch);
	else
	  act("$N is already protected.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = 24;
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_PROTECT;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You feel holy and pure.\n\r", victim );
    if ( ch != victim )
	act("$N is protected from harm.",ch,NULL,victim,TO_CHAR);
    return;
}

/* Divine protection added as bonus spell for using relic staff - Rico */
void spell_divine_protection( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if( IS_AFFECTED2( victim, AFF2_DIVINE_PROT ) )
    {
        if (victim == ch)
          send_to_char("You are already protected.\n\r",ch);
        else
          act("$N is already protected.",ch,NULL,victim,TO_CHAR);
        return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = 6;
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = AFF2_DIVINE_PROT;
    affect_to_char( victim, &af );
    send_to_char( "You feel surrounded by divine protection.\n\r", victim );
    if ( ch != victim )
        act("$N is surrounded by divine protection.",ch,NULL,victim,TO_CHAR);
    return;
}


void spell_refresh( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    victim->move = (int)(UMIN( victim->move + level, victim->max_move ));
    if (victim->max_move == victim->move)
	send_to_char("You feel fully refreshed!\n\r",victim);
    else
    	send_to_char( "You feel less tired.\n\r", victim );
    if ( ch != victim )
	send_to_char( "Ok.\n\r", ch );
    return;
}



/* Whether REMOVE CURSE could lift anything from this character: a curse
   on them, or a cursed item that is not bound on purpose. */
/* Whether anything carried or worn is cursed in a way the spell lifts. */
bool remove_curse_gear_cursed( CHAR_DATA *victim )
{
    OBJ_DATA *obj;

    for ( obj = victim->carrying; obj != NULL; obj = obj->next_content )
        if ( ( IS_OBJ_STAT(obj, ITEM_NODROP) || IS_OBJ_STAT(obj, ITEM_NOREMOVE) )
        &&   !hyrule_bound_object( obj ) )
            return true;
    return false;
}

bool remove_curse_has_work( CHAR_DATA *victim )
{
    if ( victim == NULL )
        return false;
    if ( is_affected( victim, gsn_curse ) )
        return true;
    /* NOSUMMON closes a player's gear to the spell (spell_remove_curse
       refuses it), so cursed gear is no work while it is on. */
    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_NOSUMMON) )
        return false;
    return remove_curse_gear_cursed( victim );
}

void spell_remove_curse( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    bool found = false;
    bool cursed = false;        /* anything cursed was seen at all */
    OBJ_DATA *obj;
    int iWear;

    if (check_dispel(level,victim,gsn_curse))
    {
	send_to_char("You feel better.\n\r",victim);
	act("$n looks more relaxed.",victim,NULL,NULL,TO_ROOM);
    }

    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_NOSUMMON) )
    {
	if ( ch == victim )
	    send_to_char( "Your gear is closed to remove curse while you shun "
			  "summoning.  Type NOSUMMON to open it.\n\r", ch );
	else
	    send_to_char("Your victim is immune to remove curse.\n\r",ch);
	return;
    }

    for ( iWear = 0; (iWear < MAX_WEAR && !found); iWear ++)
    {
	if ((obj = get_eq_char(victim,iWear)) == NULL)
	    continue;
	/* Bound on purpose, not cursed: a Triforce piece stays yours. */
	if ( hyrule_bound_object( obj ) )
	    continue;

        if (IS_OBJ_STAT(obj,ITEM_NODROP) || IS_OBJ_STAT(obj,ITEM_NOREMOVE))
        {   /* attempt to remove curse */
	    cursed = true;
	    if (!saves_dispel(level,obj->level,0))
	    {
		found = true;
		REMOVE_BIT(obj->extra_flags,ITEM_NODROP);
		REMOVE_BIT(obj->extra_flags,ITEM_NOREMOVE);
	    	act("$p glows blue.",victim,obj,NULL,TO_CHAR);
		act("$p glows blue.",victim,obj,NULL,TO_ROOM);
	    }
	 }
    }

   for (obj = victim->carrying; (obj != NULL && !found); obj = obj->next_content)
   {
        if ( hyrule_bound_object( obj ) )
            continue;
        if (IS_OBJ_STAT(obj,ITEM_NODROP) || IS_OBJ_STAT(obj,ITEM_NOREMOVE))
        {   /* attempt to remove curse */
	    cursed = true;
            if (!saves_dispel(level,obj->level,0))
            {
                found = true;
                REMOVE_BIT(obj->extra_flags,ITEM_NODROP);
                REMOVE_BIT(obj->extra_flags,ITEM_NOREMOVE);
                act("$p glows blue.",victim,obj,NULL,TO_CHAR);
                act("$p glows blue.",victim,obj,NULL,TO_ROOM);
	    }
         }
    }

    /*
     * Say what happened. This used to end here, silently: a player who
     * paid a healer 250 gold and whose curse saved was told nothing at
     * all, so they paid again, and again. One of them gave up after
     * three attempts and sacrificed the item.
     *
     * Only one item is freed per casting -- the loops stop at the first
     * that fails its save -- and that is worth saying too, or somebody
     * wearing two cursed things thinks the second one is a bug.
     */
    if ( !found )
    {
	if ( cursed )
	    send_to_char( "The curse holds fast.\n\r", victim );
	else
	    send_to_char( "Nothing you are carrying is cursed.\n\r", victim );
    }
}
void spell_restore_mana( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(ch);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
  int vitalize;

  vitalize = dice(5,10);

  victim->mana = (int)(UMIN( victim->mana + vitalize, victim->max_mana));
  send_to_char("A pulse of energy surges through your body.\n\r",victim);
  return;
}

void spell_sanctuary( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( IS_AFFECTED(victim, AFF_SANCTUARY) )
    {
	if (victim == ch)
	  send_to_char("You are already in sanctuary.\n\r",ch);
	else
	  act("$N is already in sanctuary.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = (sh_int)(number_fuzzy( level / 4 ));
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_SANCTUARY;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    act( "$n is surrounded by a white aura.", victim, NULL, NULL, TO_ROOM );
    send_to_char( "You are surrounded by a white aura.\n\r", victim );
    return;
}



void spell_shield( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("You are already shielded from harm.\n\r",ch);
	else
	  act("$N is already protected by a shield.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if( is_affected(victim, skill_lookup("major globe") ) )
    {
      send_to_char("You can't combine this with a globe spell.\n\r",ch);
      return;
    }

    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(8 + level);
    af.location  = APPLY_AC;
    af.modifier  = -20;
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    act( "$n is surrounded by a force shield.", victim, NULL, NULL, TO_ROOM );
    send_to_char( "You are surrounded by a force shield.\n\r", victim );
    return;
}



void spell_shocking_grasp( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    static const int dam_each[] =
    {
	 0,
	 0,  0,  0,  0,  0,	 0, 20, 25, 29, 33,
	36, 39, 39, 39, 40,	40, 41, 41, 42, 42,
	43, 43, 44, 44, 45,	45, 46, 46, 47, 47,
	48, 48, 49, 49, 50,	50, 51, 51, 52, 52,
	53, 53, 54, 54, 55,	55, 56, 56, 57, 57
    };
    int dam;

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    dam		= number_range( dam_each[level] / 2, dam_each[level] * 2 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_LIGHTNING );
    return;
}



void spell_sleep( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

	if (!IS_NPC(ch) && !IS_NPC(victim)
	&& ( ch->pcdata->castle == 0 )
	&& ( victim->pcdata->castle == 0)
	&& ch->level - victim->level <=5)
	{
	  send_to_char("You are unable to affect your victim.\n\r",ch);
	  return;
	}

    if ( IS_AFFECTED(victim, AFF_SLEEP)
    ||   (IS_NPC(victim) && IS_SET(victim->act,ACT_UNDEAD))
    ||   level < victim->level
    ||   saves_spell_luck( level, victim, "you shake off the drowsiness." ) )
	return;

    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(4 + level);
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = AFF_SLEEP;
    af.bitvector2 = 0;
    affect_join( victim, &af );

    if ( IS_AWAKE(victim) )
    {
	send_to_char( "You feel very sleepy ..... zzzzzz.\n\r", victim );
	act( "$n goes to sleep.", victim, NULL, NULL, TO_ROOM );
	victim->position = POS_SLEEPING;
    }
    /* Asleep, no Vanish (abilities_hero.c). */
    vanish_break( victim );

    return;
}

void spell_slow( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;
    int haste_sn = skill_lookup( "haste" );

    /* Your own haste or a groupmate's: is_safe_spell refuses both, so
       the friendly case is answered before it. */
    if ( ( victim == ch || is_same_group( ch, victim ) )
      && haste_sn > 0 && is_affected( victim, haste_sn ) )
         {
           affect_strip( victim, haste_sn );
           send_to_char("You feel yourself slow down.\n\r", victim);
           /* The spell goes; haste that a wielded Master Sword gives
              stays for as long as it is wielded. */
           if ( !equipment_grants_affect( victim, AFF_HASTE ) )
               REMOVE_BIT(victim->affected_by,AFF_HASTE);

           if( victim != ch )
           send_to_char("Ok.\n\r",ch);
           return;
         }

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
        send_to_char("Kill stealing is not permitted.\n\r",ch);
        return;
    }

    if( is_affected( victim, sn) )
	 {
	   if (victim == ch)
		send_to_char("You're already in slow motion.", ch);
	   else
		act("$N is already moving in slow motion.\n\r",ch,NULL,
		    victim,TO_CHAR);
	   return;
	 }

        if(is_safe_spell(ch,victim,false) )
        {
          send_to_char("You are unable to affect your victim.\n\r",ch);
          return;
        }

    /* A fast mobile's speed goes only once the checks above let the spell
       through: it went before is_safe_spell, so a protected fast mobile
       (a shopkeeper, a safe room's) lost it to a refused SLOW (review,
       2026-12-01). */
    if(IS_SET(victim->off_flags,OFF_FAST) )
	 {
		REMOVE_BIT(victim->off_flags,OFF_FAST);
		act("$N slows down.\n\r",ch,NULL, victim,TO_CHAR);
		return;
	 }

    /* Anybody else hasted loses the haste instead of being slowed, once
       the checks above have let the spell through (code review,
       2026-12-01: this branch asked is_affected() about AFF_HASTE, a
       bit, as if it were a skill number, and never ran).  Haste a worn
       item gives stays while it is worn. */
    if ( ( haste_sn > 0 && is_affected( victim, haste_sn ) )
      || ( IS_AFFECTED( victim, AFF_HASTE )
        && !equipment_grants_affect( victim, AFF_HASTE ) ) )
	 {
		if ( haste_sn > 0 )
		    affect_strip( victim, haste_sn );
		if ( !equipment_grants_affect( victim, AFF_HASTE ) )
		    REMOVE_BIT(victim->affected_by,AFF_HASTE);
		act("$N slows down.",ch,NULL, victim,TO_CHAR);
		send_to_char("You feel yourself slow down.\n\r",victim);
		return;
	 }


    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level/4);
    af.location  = APPLY_DEX;
    af.modifier  = -1 - (level >= 18) - (level >= 25) - (level >= 32);
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "Your moving like pond water now.\n\r", victim );
    act("$n is moving in slow motion.",victim,NULL,NULL,TO_ROOM);
    if ( ch != victim )
	   send_to_char( "Ok.\n\r", ch );
    return;
}


void spell_stone_skin( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    /* A refusal, not a miss: Alaric, newly a monk, ate eight guano pills
       in a row against "Spell failed." (2026-10-25). A monk or
       necromancer who kept it from a mage's or cleric's life casts it:
       LEGACY counts a kept ability as the present class's own (legacy.c;
       review, 2026-12-02). */
    if( ( ch->class == CLASS_MONK || ch->class == CLASS_NECRO )
    &&  !has_full_kit( ch ) && !legacy_kept( ch, sn ) )
    {
      send_to_char("Stone skin never takes on a monk or a necromancer.\n\r",ch);
      return;
    }

    if( victim == ch && is_affected(ch, skill_lookup("major globe") ) )
    {
      send_to_char("You can't combine this with a globe spell.\n\r",ch);
      return;
    }

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("Your skin is already as hard as a rock.\n\r",ch);
	else
	  act("$N is already as hard as can be.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.location  = APPLY_AC;
    af.modifier  = -40;
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    act( "$n's skin turns to stone.", victim, NULL, NULL, TO_ROOM );
    send_to_char( "Your skin turns to stone.\n\r", victim );
    return;
}



void spell_summon( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    OBJ_INDEX_DATA *pObjIndex;
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    char buf[MAX_INPUT_LENGTH];

    if (IS_IMMORTAL(ch))
    {
      if ( ( victim = get_char_world( ch, target_name ) ) == NULL
      ||   victim == ch
      ||   victim->in_room == NULL )
      {
  	send_to_char( "Target not found.\n\r", ch );
  	return;
      }

      pObjIndex = get_obj_index( 33 );
      obj = create_object( pObjIndex, 0 );
      obj_to_room( obj, victim->in_room );
      obj->timer = 3;
      obj->value[0] = 2;
      obj->value[1] = ch->in_room->vnum;

      act("A swirling portal of colors appears before you.",victim, NULL,
    NULL, TO_ROOM);
      send_to_char("A swirling portal of colors appears before you.\n\r",victim);
      send_to_char("Your target is aware of the summons.\n\r",ch);

      snprintf(buf, sizeof(buf), "%s has tried to summon %s. [Room %d]",
     (ch->short_descr == NULL ? ch->name : ch->short_descr),
     (victim->short_descr == NULL ? victim->name : victim->short_descr),
     victim->in_room->vnum);
      if(!IS_SET(ch->act, PLR_WIZINVIS) )
       wizinfo(buf, LEVEL_IMMORTAL);
      return;
  }
    else
    {
    if ( ( victim = get_char_world( ch, target_name ) ) == NULL
    ||   victim == ch
    ||   victim->in_room == NULL
    ||   IS_SET(ch->in_room->room_flags, ROOM_JAIL)
    ||   IS_SET(victim->in_room->room_flags, ROOM_SAFE)
    ||   IS_SET(victim->in_room->room_flags, ROOM_PRIVATE)
    ||   IS_SET(victim->in_room->room_flags, ROOM_SOLITARY)
    ||   IS_SET(victim->in_room->room_flags, ROOM_NO_RECALL)
    ||   IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL)
    ||   IS_SET(ch->in_room->room_flags, ROOM_JAIL)
    ||   IS_SET(victim->in_room->room_flags, ROOM_JAIL)
    ||   is_jailed( ch ) || is_jailed( victim )
    ||   (IS_NPC(victim) && IS_SET(victim->act,ACT_AGGRESSIVE))
    ||   victim->fighting != NULL
    ||   victim->level >= level + 5
    ||   (!IS_NPC(victim) && IS_SET(victim->act, PLR_NOSUMMON) )
    ||   (IS_NPC(victim) && IS_SET(victim->imm_flags,IMM_SUMMON))
    ||   (IS_NPC(victim) && saves_spell( level, victim ) ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    pObjIndex = get_obj_index( 33 );
    obj = create_object( pObjIndex, 0 );
    obj_to_room( obj, victim->in_room );
    obj->timer = 3;
    obj->value[0] = 2;
    obj->value[1] = ch->in_room->vnum;

    act("A swirling portal of colors appears before you.",victim, NULL,
	NULL, TO_ROOM);
    send_to_char("A swirling portal of colors appears before you.\n\r",victim);
    send_to_char("Your target is aware of the summons.\n\r",ch);

    snprintf(buf, sizeof(buf), "%s has tried to summon %s. [Room %d]",
	 (ch->short_descr == NULL ? ch->name : ch->short_descr),
	 (victim->short_descr == NULL ? victim->name : victim->short_descr),
	 victim->in_room->vnum);
    if(!IS_SET(ch->act, PLR_WIZINVIS) )
     wizinfo(buf, LEVEL_IMMORTAL);
    return;
  }
}



void spell_teleport( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    ROOM_INDEX_DATA *pRoomIndex;
    ROOM_INDEX_DATA *candidate;

    if ( victim->in_room == NULL
    ||   is_jailed( victim )
    ||   IS_SET(victim->in_room->room_flags, ROOM_NO_RECALL)
    ||   IS_SET(victim->in_room->room_flags, ROOM_JAIL)
    || ( !IS_NPC(ch) && victim->fighting != NULL )
    || ( victim != ch
    && ( saves_spell( level, victim ) || saves_spell( level, victim ) ) ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    /* A shopkeeper, a trainer, the dummy, a wanderer or the herald sent
       elsewhere left its post empty -- or, a unique one, carried it out
       of reach for good -- and a dungeon run's creature left its floor
       (review, Dec 4, 2026). */
    if ( victim != ch && IS_NPC(victim) && is_protected_npc( victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }
    if ( victim != ch && dungeon_creature_kept( ch, victim,
	   "$N is bound to the dungeon; the spell slides off." ) )
	return;

    {
	int attempts;
	pRoomIndex = NULL;
	for ( attempts = 0; attempts < 200; attempts++ )
	{
	    /* The one carried is the one asked: the caster's sight and
	       rules were asked instead, and nothing kept the victim out of
	       a sealed Hyrule cave (review, 2026-11-10). */
	    candidate = random_room_candidate( attempts );
	    if ( candidate != NULL
	    &&   can_see_room(victim,candidate)
	    &&   !travel_spell_refuses(victim,candidate)
	    &&   !IS_SET(candidate->room_flags, ROOM_PRIVATE)
	    &&   !IS_SET(candidate->room_flags, ROOM_NO_RECALL)
	    &&   !IS_SET(candidate->room_flags, ROOM_JAIL)
	    &&   !IS_SET(candidate->room_flags, ROOM_DT)
	    &&   !IS_SET(candidate->room_flags2, ROOM2_NO_TPORT)
	    &&   !IS_SET(candidate->room_flags, ROOM_SOLITARY) )
	    {
	        pRoomIndex = candidate;
	        break;
	    }
	}
	if ( pRoomIndex == NULL )
	{
	    send_to_char( "The teleport fizzles.\n\r", ch );
	    return;
	}
    }

    if (victim != ch)
	send_to_char("You have been teleported!\n\r",victim);

    act( "$n vanishes!", victim, NULL, NULL, TO_ROOM );
    char_from_room( victim );
    char_to_room( victim, pRoomIndex );
    act( "$n slowly fades into existence.", victim, NULL, NULL, TO_ROOM );
    do_look( victim, "auto" );
    return;
}



/* spell_ventriloquate is in abilities_trick.c (stage 3b, 2026-12-01). */



void spell_weaken( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

        if(is_safe_spell(ch,victim,false) )
	{
	  send_to_char("You are unable to affect your victim.\n\r",ch);
	  return;
	}

    if ( is_affected( victim, sn ) || saves_spell_luck( level, victim, "your strength holds." ) )
	return;
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level / 2);
    af.location  = APPLY_STR;
    af.modifier  = (-1 * (level / 5));
    af.bitvector = AFF_WEAKEN;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You feel weaker.\n\r", victim );
    act("$n looks tired and weak.",victim,NULL,NULL,TO_ROOM);
    return;
}



/* RT recall spell is back */

/*
 * Two wards that were declared and never written.
 *
 * "dshield" and "baura" have sat in the skill table since before the
 * repository's history, as spell_null with no caster and no member of any
 * class group, so nothing in the game could ever produce either one. The
 * only other mention of them was a pair of blocks in update.c that swept
 * up immunities the affect never granted -- and swept them while the ward
 * was still standing rather than after it fell, so they were wrong as
 * well as unreachable. Those are gone; the immunity rides on the affect
 * through APPLY_IMMUNITY the way iron skin's does, so it lifts exactly
 * when the ward does.
 *
 * Both are monster abilities. No class can reach them, and they are cast
 * by spec_dominion_ward.
 */
void spell_baura( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    UNUSED_PARAM(ch);
    if ( is_affected( victim, sn ) )
	return;

    af.type		= (sh_int)(sn);
    af.level		= (sh_int)(level);
    af.duration		= (sh_int)(dice(1,2));
    af.location		= APPLY_IMMUNITY;
    af.modifier		= (IMM_MAGIC);
    af.bitvector	= 0;
    af.bitvector2	= 0;
    affect_to_char( victim, &af );

    send_to_char( "A bloody aura closes over you.\n\r", victim );
    act( "A bloody aura closes over $n, and the air around $m goes still.",
	victim, NULL, NULL, TO_ROOM );
}

void spell_dshield( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    UNUSED_PARAM(ch);
    if ( is_affected( victim, sn ) )
	return;

    /* Two affects of the same type, so both immunities lift together. */
    af.type		= (sh_int)(sn);
    af.level		= (sh_int)(level);
    af.duration		= 1;
    af.location		= APPLY_IMMUNITY;
    af.modifier		= (IMM_WEAPON);
    af.bitvector	= 0;
    af.bitvector2	= 0;
    affect_to_char( victim, &af );

    af.modifier		= (IMM_MAGIC);
    affect_to_char( victim, &af );

    send_to_char( "A dominion shield seals you away from the world.\n\r",
	victim );
    act( "A dominion shield seals $n away -- nothing will touch $m now.",
	victim, NULL, NULL, TO_ROOM );
}

void spell_word_of_recall( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(ch);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    ROOM_INDEX_DATA *location;

    if (IS_NPC(victim))
      return;

    /* The Temple, whatever the victim has set their own recall to, and
       through a curse, which only silences a character's own prayer.
       Both are what make the spell and a scroll of it worth carrying
       beside the skill: a second way home that does not move, and one
       that still answers when the gods will not hear you. */
    if ((location = get_room_index( ROOM_VNUM_TEMPLE )) == NULL)
    {
	send_to_char("You are completely lost.\n\r",victim);
	return;
    }

    if (IS_SET(victim->in_room->room_flags,ROOM_NO_RECALL)
     ||   IS_SET(victim->in_room->room_flags, ROOM_JAIL)
     ||   is_jailed( victim ))
    {
	send_to_char("Spell failed.\n\r",victim);
	return;
    }

    if (victim->fighting != NULL)
	stop_fighting(victim,true);

    act("$n disappears.",victim,NULL,NULL,TO_ROOM);
    char_from_room(victim);
    char_to_room(victim,location);
    act("$n appears in the room.",victim,NULL,NULL,TO_ROOM);
    do_look(victim,"auto");
}

/*
 * NPC spells.
 */
void spell_acid_breath( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    OBJ_DATA *obj_lose;
    OBJ_DATA *obj_next;
    OBJ_DATA *t_obj,*n_obj;
    int dam;
    int hpch;

    if ( number_percent( ) < 2 * level && !saves_spell( level, victim ) )
    {
	for ( obj_lose = victim->carrying; obj_lose != NULL; obj_lose = obj_next )
	{
	    obj_next = obj_lose->next_content;

	    if ( number_bits( 2 ) != 0 )
		continue;

	    switch ( obj_lose->item_type )
	    {
	    case ITEM_ARMOR:
		if ( obj_lose->value[0] > 0 )
		{
		    act( "$p is pitted and etched!",
			victim, obj_lose, NULL, TO_CHAR );
		    /* Bonus off at the old values, back on at the new (the
		       reversed signs heat metal once had), and the points
		       into REPAIR's ledger. */
		    gear_file_armor( victim, obj_lose );
		}
		break;

	    case ITEM_CONTAINER:
		act( "$p fumes and dissolves, destroying some of the contents.",
		    victim, obj_lose, NULL, TO_CHAR );
           	/* save some of  the contents */

            	for (t_obj = obj_lose->contains; t_obj != NULL; t_obj = n_obj)
            	{
                    n_obj = t_obj->next_content;
                    obj_from_obj(t_obj);

		    if (number_bits(2) == 0 || victim->in_room == NULL)
			extract_obj(t_obj);
		    else
			obj_to_room(t_obj,victim->in_room);
		}

		extract_obj( obj_lose );
		break;

	    }
	}
    }

    hpch = UMAX( 10, ch->hit );
    dam  = number_range( hpch/16+1, hpch/8 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_ACID );
    return;
}

void spell_dispel_breath( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *vch;
    CHAR_DATA *vch_next;
    int dam, sn2;
    int hpch;
    ROOM_INDEX_DATA *room = ch->in_room;

    sn2 = skill_lookup("dispel magic");
    if ( sn2 < 0 )
        return;

    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
	vch_next = vch->next_in_room;
	if ( !is_safe_spell(ch,vch,true))
	{
	    hpch = UMAX( 10, ch->hit );
	    dam  = number_range( hpch/16+1, hpch/8 );
	    if ( saves_spell( level, vch ) )
		dam /= 2;
	    send_to_char("A strange glowing mist surrounds you, then fades away.\n\r",vch);
            vo = (void *)vch;
	    (*skill_table[sn2].spell_fun) ( sn2, ch->level, ch, vo );
	    damage( ch, vch, dam, sn, DAM_ENERGY );
	    /* The breather gone with a blow, or the next one in the room
	       with it: the breath ends here (review, Dec 4, 2026). */
	    if ( gone_after_blow( ch, room ) )
		return;
	    if ( vch_next != NULL && !still_in_room( vch_next, room ) )
		break;
	}
    }
    return;
}


/*
 * try_heat_gear: ~15% chance to superheat one worn armor/clothing item on
 * victim, forced off into inventory, can't re-wear for 3-8 ticks.
 */
void try_heat_gear( CHAR_DATA *ch, CHAR_DATA *victim )
{
    OBJ_DATA *candidates[MAX_WEAR];
    int count = 0;
    int slot;
    OBJ_DATA *obj;

    if ( victim == NULL || victim->in_room == NULL )
        return;

    if ( number_percent() > 15 )
        return;

    /* Collect equipped armor/clothing that can be removed */
    for ( slot = 0; slot < MAX_WEAR; slot++ )
    {
        obj = get_eq_char( victim, slot );
        if ( obj == NULL )
            continue;
        if ( obj->item_type != ITEM_ARMOR && obj->item_type != ITEM_CLOTHING )
            continue;
        if ( IS_OBJ_STAT(obj, ITEM_NOREMOVE) )
            continue;
        if ( IS_OBJ_STAT(obj, ITEM_HEATED) )
            continue;
        /* The heat is kept on the object's timer, and obj_update zeroes
           it on cooling -- so heating something already counting down
           (a decaying item, an ADD_AFFECT item's own timer) threw that
           countdown away (audit, 2026-10-22). Such pieces are left be. */
        if ( obj->timer > 0 )
            continue;
        candidates[count++] = obj;
    }

    if ( count == 0 )
        return;

    obj = candidates[number_range(0, count - 1)];

    act( "{0CA searing heat engulfs $p -- it's scorching hot!{00", victim, obj, NULL, TO_CHAR );
    act( "{0C$p bursts bright red as $n tears it off!{00", victim, obj, NULL, TO_ROOM );
    if ( ch != victim )
        act( "{0CYour fire superheats $N's $p!{00", ch, obj, victim, TO_CHAR );

    unequip_char( victim, obj );
    SET_BIT( obj->extra_flags, ITEM_HEATED );
    obj->timer = (sh_int)(number_range( 3, 8 ));
}


void spell_fire_breath( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    OBJ_DATA *obj_lose;
    OBJ_DATA *obj_next;
    OBJ_DATA *t_obj, *n_obj;
    int dam;
    int hpch;

    if ( number_percent( ) < 2 * level && !saves_spell( level, victim ) )
    {
	for ( obj_lose = victim->carrying; obj_lose != NULL;
	obj_lose = obj_next )
	{
	    char *msg;

	    obj_next = obj_lose->next_content;
	    if ( number_bits( 2 ) != 0 )
		continue;

	    switch ( obj_lose->item_type )
	    {
	    default:             continue;
	    case ITEM_CONTAINER: msg = "$p ignites and burns!";   break;
	    case ITEM_POTION:    msg = "$p bubbles and boils!";   break;
	    case ITEM_SCROLL:    msg = "$p crackles and burns!";  break;
	    case ITEM_STAFF:     msg = "$p smokes and chars!";    break;
	    case ITEM_WAND:      msg = "$p sparks and sputters!"; break;
	    case ITEM_FOOD:      msg = "$p blackens and crisps!"; break;
	    case ITEM_PILL:      msg = "$p melts and drips!";     break;
	    }

	    act( msg, victim, obj_lose, NULL, TO_CHAR );
	    if (obj_lose->item_type == ITEM_CONTAINER)
	    {
		/* save some of  the contents */

		for (t_obj = obj_lose->contains; t_obj != NULL; t_obj = n_obj)
		{
		    n_obj = t_obj->next_content;
		    obj_from_obj(t_obj);

		    if (number_bits(2) == 0 || ch->in_room == NULL)
			extract_obj(t_obj);
		    else
			obj_to_room(t_obj,ch->in_room);
		}
	    }

	    extract_obj( obj_lose );
	}
    }

    hpch = UMAX( 10, ch->hit );
    dam  = number_range( hpch/16+1, hpch/8 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    try_heat_gear( ch, victim );
    damage( ch, victim, dam, sn, DAM_FIRE );
    return;
}



void spell_frost_breath( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    OBJ_DATA *obj_lose;
    OBJ_DATA *obj_next;
    int dam;
    int hpch;

    if ( number_percent( ) < 2 * level && !saves_spell( level, victim ) )
    {
	for ( obj_lose = victim->carrying; obj_lose != NULL;
	obj_lose = obj_next )
	{
	    char *msg;

	    obj_next = obj_lose->next_content;
	    if ( number_bits( 2 ) != 0 )
		continue;

	    switch ( obj_lose->item_type )
	    {
	    default:            continue;
	    case ITEM_DRINK_CON:
	    case ITEM_POTION:   msg = "$p freezes and shatters!"; break;
	    }

	    act( msg, victim, obj_lose, NULL, TO_CHAR );
	    extract_obj( obj_lose );
	}
    }

    hpch = UMAX( 10, ch->hit );
    dam  = number_range( hpch/16+1, hpch/8 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_COLD );
    return;
}



void spell_gas_breath( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    CHAR_DATA *vch_next;
    int dam;
    int hpch;
    ROOM_INDEX_DATA *room = ch->in_room;

    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
	vch_next = vch->next_in_room;
	if ( !is_safe_spell(ch,vch,true))
	{
	    hpch = UMAX( 10, ch->hit );
	    dam  = number_range( hpch/16+1, hpch/8 );
	    if ( saves_spell( level, vch ) )
		dam /= 2;
	    damage( ch, vch, dam, sn, DAM_POISON );
	    /* As the dispel breath (review, Dec 4, 2026). */
	    if ( gone_after_blow( ch, room ) )
		return;
	    if ( vch_next != NULL && !still_in_room( vch_next, room ) )
		break;
	}
    }
    return;
}



void spell_lightning_breath( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;
    int hpch;

    hpch = UMAX( 10, ch->hit );
    dam = number_range( hpch/16+1, hpch/8 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_LIGHTNING );
    return;
}

/*
 * Spells for mega1.are from Glop/Erkenbrand.
 */
void spell_general_purpose( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    dam = number_range( 25, 100 );
    if ( saves_spell( level, victim ) )
        dam /= 2;
    damage( ch, victim, dam, sn, DAM_PIERCE );
    return;
}

void spell_high_explosive( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    dam = number_range( 30, 120 );
    if ( saves_spell( level, victim ) )
        dam /= 2;
    damage( ch, victim, dam, sn, DAM_PIERCE );
    return;
}

void spell_blizzard( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    LIST_ITERATOR iter;
    static const sh_int dam_each[] =
    {
	  0,
	  0,   0,   0,   0,   0,	  0,   0,   0,   0,   0,
	  0,   0,   0,   0,  30,	 35,  40,  45,  50,  55,
	 60,  65,  70,  75,  80,	 82,  84,  86,  88,  90,
	 92,  94,  96,  98, 100,	102, 104, 106, 108, 110,
	112, 114, 116, 118, 120,	122, 124, 126, 128, 130
    };
    int dam;
    ROOM_INDEX_DATA *room = ch->in_room;

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    dam		= number_range( dam_each[level] / 2, dam_each[level] * 2 );

    FOR_EACH_CHARACTER( iter, vch )
    {
	if ( vch->in_room == NULL )
	    continue;
	if ( vch->in_room == room )
	{
	    if ( vch != ch && !is_safe_spell(ch,vch,true)) {
		if ( saves_spell( level, vch ) )
		    damage(ch,vch,dam/2,sn,DAM_COLD);
		else
		    damage( ch, vch, dam, sn, DAM_COLD );
	/* The caster killed or moved by a blow (a reflection, a damage
	   shield) stops the storm: its room is gone (review, Dec 4, 2026). */
		if ( gone_after_blow( ch, room ) )
		    break;
	    }

	    continue;
	}

	if ( vch->in_room->area == room->area )
	  send_to_char( "A cold breeze blows by, dropping a snowflake on your nose.\n\r", vch );
    }

    return;
}

void spell_icicle( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    static const sh_int dam_each[] =
    {
	  0,
	  0,   0,   0,   0,   0,	  0,   0,   0,   0,   0,
	  0,   0,   0,   0,  30,	 35,  40,  45,  50,  55,
	 60,  65,  70,  75,  80,	 82,  84,  86,  88,  90,
	 92,  94,  96,  98, 100,	102, 104, 106, 108, 110,
	112, 114, 116, 118, 120,	122, 124, 126, 128, 130
    };
    int dam;

    level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
    level	= UMAX(0, level);
    dam		= number_range( dam_each[level] / 2, dam_each[level] * 2 );
    if ( saves_spell( level, victim ) )
	dam /= 2;
    damage( ch, victim, dam, sn, DAM_COLD );
    return;

}

void spell_waterfall( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);

    send_to_char("Nothing happens.\n\r",ch);
    return;
}

void spell_portal( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    char buf[MAX_STRING_LENGTH];
    char place[96];
    CHAR_DATA *victim = NULL;
    ROOM_INDEX_DATA *to;
    OBJ_INDEX_DATA *pObjIndex;
    OBJ_DATA  *obj;
    bool staff_portal = IS_IMMORTAL(ch);

    place[0] = '\0';
    if ( staff_portal )
    {
      /* Staff open onto anyone, or an area's entrance by name. */
      if ( ( victim = get_char_world( ch, target_name ) ) != NULL
      &&   victim != ch && victim->in_room != NULL )
	to = victim->in_room;
      else if ( victim == NULL
      &&        ( to = walkto_area_entrance( target_name, place, sizeof(place) ) ) != NULL
      &&        to != ch->in_room )
	;
      else
      {
  	send_to_char( "Target not found.\n\r", ch );
  	return;
      }
    }
    else
    {
    /*
     * Portal and astral walk may leave a no-recall room but never enter
     * one; jail stops both. So the target's room is refused for
     * ROOM_NO_RECALL and the caster's is deliberately not -- only for
     * ROOM_JAIL. Gate and summon keep no-recall on both sides. A
     * character, or an area's entrance (travel_destination).
     */
    if ( ( to = travel_destination( ch, target_name, level, TRAVEL_PORTAL,
                                    &victim, place, sizeof(place) ) ) == NULL )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }
    }

    pObjIndex = get_obj_index( 33 );
    obj = create_object( pObjIndex, 0 );
    obj_to_room( obj, ch->in_room );
    obj->timer = staff_portal ? 20 : 10;
    obj->value[0] = 3;
    obj->value[1] = to->vnum;
    obj->value[2] = 1 + ch->level/15;

    if ( victim != NULL )
    {
	act("A swirling portal of colors appears before you.",victim, NULL,
	    NULL, TO_ROOM);
	send_to_char("A swirling portal of colors appears before you.\n\r",victim);
    }
    else
	send_to_room( "A swirling portal of colors appears before you.\n\r", to->vnum );
    send_to_char("A portal has opened at your target.\n\r",ch);
    act("A swirling portal of colors appears before you.",ch,NULL,
	NULL,TO_ROOM);

    snprintf(buf, sizeof(buf), "%s has created a portal to %s. [Room %d]",
	 (ch->short_descr != NULL ? ch->short_descr : ch->name),
	 victim == NULL ? place
	 : (victim->short_descr != NULL ? victim->short_descr : victim->name),
	 to->vnum);

    if(!IS_SET(ch->act, PLR_WIZINVIS) )
      wizinfo(buf, LEVEL_IMMORTAL);
}

/*void spell_iportal( int sn, int level, CHAR_DATA *ch, void *vo )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    OBJ_INDEX_DATA *pObjIndex;
    OBJ_DATA  *obj;

    if ( ( victim = get_char_world( ch, target_name ) ) == NULL
    ||   victim == ch
    ||   victim->in_room == NULL )
    {
	send_to_char( "Target not found.\n\r", ch );
	return;
    }

    pObjIndex = get_obj_index( 33 );
    obj = create_object( pObjIndex, 0 );
    obj_to_room( obj, ch->in_room );
    obj->timer = 10;
    obj->value[0] = 3;
    obj->value[1] = victim->in_room->vnum;
    obj->value[2] = 1 + ch->level/15;

    act("A swirling portal of colors appears before you.",victim, NULL,
	NULL, TO_ROOM);
    send_to_char("A swirling portal of colors appears before you.\n\r",victim);
    send_to_char("A portal has opened at your target.\n\r",ch);
    act("A swirling portal of colors appears before you.",ch,NULL,
	NULL,TO_ROOM);

    snprintf(buf, sizeof(buf), "%s has created a portal to %s. [Room %d]",
	 (ch->short_descr == NULL ? ch->name : ch->short_descr),
	 (victim->short_descr == NULL ? victim->name : victim->short_descr),
	 victim->in_room->vnum);

    if(!IS_SET(ch->act, PLR_WIZINVIS) )
      wizinfo(buf, LEVEL_IMMORTAL);

    return;
}
*/
/*void spell_wormhole( int sn, int level, CHAR_DATA *ch, void *vo )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    OBJ_INDEX_DATA *pObjIndex;
    OBJ_DATA  *obj;

    if ( ( victim = get_char_world( ch, target_name ) ) == NULL
    ||   victim == ch
    ||   victim->in_room == NULL )
    {
	send_to_char( "Target not found.\n\r", ch );
	return;
    }

    pObjIndex = get_obj_index( 33 );
    obj = create_object( pObjIndex, 0 );
    obj_to_room( obj, ch->in_room );
    obj->timer = 10;
    obj->value[0] = 3;
    obj->value[1] = victim->in_room->vnum;
    obj->value[2] = 1 + ch->level/15;

    pObjIndex = get_obj_index( 33 );
    obj = create_object( pObjIndex, 0 );
    obj_to_room( obj, victim->in_room );
    obj->timer = 10;
    obj->value[0] = 3;
    obj->value[1] = ch->in_room->vnum;
    obj->value[2] = 1 + ch->level/15;

    act("A swirling portal of colors appears before you.",victim, NULL,
	NULL, TO_ROOM);
    send_to_char("A swirling portal of colors appears before you.\n\r",victim);
    send_to_char("A portal has opened at your target.\n\r",ch);
    act("A swirling portal of colors appears before you.",ch,NULL,
	NULL,TO_ROOM);

    snprintf(buf, sizeof(buf), "%s has created a portal to %s. [Room %d]",
	 (ch->short_descr == NULL ? ch->name : ch->short_descr),
	 (victim->short_descr == NULL ? victim->name : victim->short_descr),
	 victim->in_room->vnum);


    if(!IS_SET(ch->act, PLR_WIZINVIS) )
      wizinfo(buf, LEVEL_IMMORTAL);

    return;
}
*/
