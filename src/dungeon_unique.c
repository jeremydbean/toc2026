/*
 * dungeon_unique.c -- the random dungeons' named uniques (five more themes;
 * dungeon_unique.h says what they are, AGENTS.md "Dungeons: five more
 * themes" how they fit).
 *
 * The signatures borrow what the game already has: a spell from the
 * unique list (dunique_spell_ok) cast through its own spell function, as a
 * spec_cast_* mobile casts; a burst or a drain as the boss affixes Fire
 * Enchanted and Vampiric deal them (affix.fire's burst, affix.vampiric's
 * drain and heal, of an average blow); a frenzy of two more blows. None
 * touches staff or the dungeon's own creatures, and every blow is followed
 * by a check that the unique is still there to go on.
 */
#include <sys/types.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "magic.h"     /* spell_null */
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_unique.h"

bool dungeon_unique_mob( const CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->pIndexData != NULL
        && ch->pIndexData->vnum == MOB_VNUM_DUNGEON_UNIQUE;
}

void dungeon_unique_dress( CHAR_DATA *mob, const DUNIQUE *u )
{
    char buf[MAX_STRING_LENGTH];

    if ( mob == NULL || u == NULL )
        return;
    free_string( mob->name );
    free_string( mob->short_descr );
    free_string( mob->long_descr );
    /* Every dungeon enemy answers to FOE; a unique to UNIQUE as well. */
    snprintf( buf, sizeof(buf), "%s unique foe", u->words );
    mob->name = str_dup( buf );
    mob->short_descr = str_dup( u->shortd );
    snprintf( buf, sizeof(buf), "%s\n\r", u->longd );
    mob->long_descr = str_dup( buf );
}

int dungeon_unique_check( const char *key, const DTHEME_TEXT *t )
{
    int i;

    for ( i = 0; t != NULL && i < t->uniques.n; i++ )
    {
        DUNIQUE u;
        char err[160], buf[400];
        int sn;

        if ( !dunique_split( t->uniques.s[i], &u, err, sizeof(err) ) || u.kind != DUNIQUE_SPELL )
            continue;
        if ( ( sn = skill_lookup( u.arg ) ) <= 0 || skill_table[sn].spell_fun == NULL
        ||   skill_table[sn].spell_fun == spell_null )
        {
            snprintf( buf, sizeof(buf), "dungeon: the %.15s theme's %.60s casts %.30s, which is "
                      "no spell; it will not act.", key, u.shortd, u.arg );
            bug( buf, 0 );
        }
    }
    return t != NULL ? t->uniques.n : 0;
}

/* An average blow of the unique's, for its burst and its drain. */
static int dungeon_unique_blow( const CHAR_DATA *ch )
{
    return (int) ( ch->damage[DICE_NUMBER] * ( ch->damage[DICE_TYPE] + 1 ) / 2.0
                 + ch->damage[DICE_BONUS] );
}

/* Gone, or out of its room, since the last blow. */
static bool dungeon_unique_gone( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    return char_data_released( ch ) || ch->in_room != room || ch->position == POS_DEAD;
}

/* Never staff, never the dungeon's own (an add, the guardian). */
static bool dungeon_unique_spares( const CHAR_DATA *ch, const CHAR_DATA *vch )
{
    return vch == ch || ( IS_NPC(vch) && vch->dungeon_tag != 0 )
        || ( !IS_NPC(vch) && is_staff( vch ) );
}

bool dungeon_unique_use( CHAR_DATA *ch, const DUNIQUE *u, const DUNGEON_TUNING *tu,
                         int *n, int *amount )
{
    ROOM_INDEX_DATA *room;
    CHAR_DATA *victim;

    *n = 0;
    *amount = 0;
    if ( ch == NULL || u == NULL || tu == NULL || ( room = ch->in_room ) == NULL
    ||   ( victim = ch->fighting ) == NULL || victim->in_room != room
    ||   ch->position <= POS_STUNNED || dungeon_unique_spares( ch, victim ) )
        return false;

    switch ( u->kind )
    {
    case DUNIQUE_SPELL:
    {
        int sn = skill_lookup( u->arg );
        bool self = dunique_spell_self( u->arg );

        /* Silenced (Throat Jab): no spell, as for any caster. */
        if ( sn <= 0 || skill_table[sn].spell_fun == NULL || skill_table[sn].spell_fun == spell_null
        ||   is_silenced( ch ) )
            return false;
        act( u->line, ch, NULL, victim, TO_ROOM );
        ( *skill_table[sn].spell_fun )( sn, ch->level, ch, self ? (void *) ch : (void *) victim );
        *n = 1;
        return true;
    }
    case DUNIQUE_BURST:
    {
        static const struct { const char *kind, *noun; int dam_type; } bursts[] =
        {
            { "fire", "fire breath", DAM_FIRE }, { "frost", "frost breath", DAM_COLD },
            { "acid", "acid breath", DAM_ACID }, { "gas", "gas breath", DAM_POISON },
            { "lightning", "lightning breath", DAM_LIGHTNING },
        };
        CHAR_DATA *vch, *vnext;
        size_t b;
        int sn, dam = (int) UMAX( 1.0, dungeon_unique_blow( ch ) * tu->affix_fire_burst );

        if ( tu->affix_fire_burst <= 0.0 )
            return false;
        for ( b = 0; b + 1 < sizeof(bursts) / sizeof(bursts[0]); b++ )
            if ( !strcmp( u->arg, bursts[b].kind ) )
                break;
        sn = skill_lookup( bursts[b].noun );
        act( u->line, ch, NULL, victim, TO_ROOM );
        *amount = dam;
        for ( vch = room->people; vch != NULL; vch = vnext )
        {
            vnext = vch->next_in_room;
            /* Not is_safe_spell: its level rule spared a party's lowest
               member (dungeon_area_spares). */
            if ( dungeon_unique_spares( ch, vch ) || dungeon_area_spares( ch, vch ) )
                continue;
            damage( ch, vch, dam, sn > 0 ? sn : TYPE_UNDEFINED, bursts[b].dam_type );
            ( *n )++;
            if ( dungeon_unique_gone( ch, room ) )
                return true;
            /* The next in the room may have gone with the last blow. */
            if ( vnext != NULL && ( char_data_released( vnext ) || vnext->in_room != room ) )
                break;
        }
        return true;
    }
    case DUNIQUE_DRAIN:
    {
        static int sn = -2;
        int dam = (int) UMAX( 1.0, dungeon_unique_blow( ch ) * tu->affix_vamp_drain );
        int before = victim->hit, took, healed;

        if ( tu->affix_vamp_drain <= 0.0 )
            return false;
        if ( sn == -2 )
            sn = skill_lookup( "energy drain" );    /* the blow's name only */
        act( u->line, ch, NULL, victim, TO_ROOM );
        damage( ch, victim, dam, sn > 0 ? sn : TYPE_UNDEFINED, DAM_NEGATIVE );
        *n = 1;
        if ( dungeon_unique_gone( ch, room ) )
            return true;
        took = char_data_released( victim ) || victim->in_room != room
             ? UMIN( before, dam ) : URANGE( 0, before - victim->hit, dam );
        healed = (int) UMIN( (double) ( ch->max_hit - ch->hit ), took * tu->affix_vamp_heal );
        if ( healed > 0 )
            ch->hit += healed;
        *amount = took;
        return true;
    }
    case DUNIQUE_FRENZY:
    {
        int i;

        act( u->line, ch, NULL, victim, TO_ROOM );
        for ( i = 0; i < 2; i++ )
        {
            if ( ( victim = ch->fighting ) == NULL || victim->in_room != room
            ||   victim->position == POS_DEAD )
                break;
            one_hit( ch, victim, TYPE_UNDEFINED );
            ( *amount )++;
            if ( dungeon_unique_gone( ch, room ) )
                break;
        }
        *n = 1;
        return true;
    }
    default:
        return false;
    }
}
