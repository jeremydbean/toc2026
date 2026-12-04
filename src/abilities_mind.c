/***************************************************************************
 * abilities_mind.c -- the new abilities, stage 4 (owner, 2026-12-01): the
 * three mastery psionics and Ascendance.
 *
 *  - Psychic Scream (level 40): every mobile in the room panics and flees,
 *    and flees again each of the next two rounds; while it panics it
 *    starts no fight of its own (is_cowering).
 *  - Dominate Mind (level 48): one mobile becomes a charmed ally for a few
 *    rounds, then is let go (dominate_lapse). Never a player, never one of
 *    Hyrule's own, never the treasure goblin.
 *  - Psionic Storm (level 49): mental damage to everyone here the caster
 *    could attack, through damage(), past the armour (blow_ignores_armour).
 *  - Ascendance: the fifth remort's capstone. Once in thirty minutes, five
 *    rounds of an extra blow each round, 25% more damage and no stun or
 *    lag from a foe (bash, trip, stunning blow, confuse).
 *
 * The psionics are given by remorts (stubs.c: the third, fourth and fifth)
 * and practised with Salir, like the seventeen before them; Ascendance at
 * the fifth remort, at 20%, practised with Salir too. Every blow goes
 * through one_hit or damage(), so Ganon's share a round and every defence
 * hold. Mobiles never use these: every command refuses an NPC
 * (ability_ready).
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "merc.h"
#include "interp.h"
#include "dungeon.h"

/* Declared in fight.c only. */
void    set_fighting    ( CHAR_DATA *ch, CHAR_DATA *victim );
void    check_killer    ( CHAR_DATA *ch, CHAR_DATA *victim );

#define PANIC_DIRS            ( DIR_SOUTHWEST + 1 )   /* the exits a room has */
#define SCREAM_ROUNDS          2     /* it flees again each of these */
#define SCREAM_MANA           60
#define DOMINATE_ROUNDS        4
#define DOMINATE_MANA         80
#define STORM_MANA           100
#define ASCENDANCE_ROUNDS      5
#define ASCENDANCE_PCT        25     /* more damage */
#define ASCENDANCE_GRANT      20     /* what the fifth remort gives */

/* A resistant mind's chance to throw off a domination, as magic2.c's
   psionic ward reads it. */
#define DOMINATE_RESIST_BASE  25
#define DOMINATE_RESIST_MIN    5
#define DOMINATE_RESIST_MAX   50


static void mind_affect_init( AFFECT_DATA *af, int sn, int level )
{
    af->type       = (sh_int) sn;
    af->level      = sh_int_clamp( level );
    af->duration   = 0;
    af->location   = APPLY_NONE;
    af->modifier   = 0;
    af->bitvector  = 0;
    af->bitvector2 = 0;
}

static bool mind_cannot_pay( CHAR_DATA *ch, int mana )
{
    if ( ch->mana >= mana )
        return false;
    send_to_char( "You don't have enough mana.\n\r", ch );
    return true;
}

static void mind_pay( CHAR_DATA *ch, int mana )
{
    ch->mana = UMAX( 0, ch->mana - mana );
}

/* Somebody's follower: a pet, a charmed mobile, a servant. */
static bool someones_follower( CHAR_DATA *vch )
{
    return IS_AFFECTED( vch, AFF_CHARM ) || IS_SET( vch->act, ACT_PET )
        || ( vch->master != NULL && !IS_NPC( vch->master ) );
}


/* ------------------------------------------------------------------ */
/* What the rest of the game asks                                      */
/* ------------------------------------------------------------------ */

bool ascendance_holds( CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && gsn_ascendance > 0
        && is_affected( ch, gsn_ascendance );
}

/* Bash, trip, a stunning blow or a confusion on someone ascendant: it
   does not land (bladestorm_shrugs asks this). */
bool ascendance_shrugs( CHAR_DATA *ch, CHAR_DATA *victim, const char *what )
{
    char buf[MAX_INPUT_LENGTH];

    if ( !ascendance_holds( victim ) )
        return false;
    snprintf( buf, sizeof(buf), "$N is ascendant; your %s finds nothing to hold.", what );
    act( buf, ch, NULL, victim, TO_CHAR );
    act( "You are ascendant; $n cannot bring you down.", ch, NULL, victim, TO_VICT );
    return true;
}

/* Ascendance's extra blow a round (violence_update), through one_hit. */
void ascendance_round_strike( CHAR_DATA *ch )
{
    CHAR_DATA *victim;

    /* Awake, as multi_hit asks, and never in a safe room (review, Dec 4,
       2026: a sleeping or stunned-awake ascendant struck on). */
    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL || !ascendance_holds( ch )
    ||   ( victim = ch->fighting ) == NULL || victim->in_room != ch->in_room
    ||   !IS_AWAKE(ch) || victim->position == POS_DEAD
    ||   IS_SET(ch->in_room->room_flags, ROOM_SAFE) )
        return;
    one_hit( ch, victim, TYPE_UNDEFINED );
}

/* Ascendance's 25% more, added by hero_damage_bonus before the armour
   and Ganon's share. */
int ascendance_damage_bonus( CHAR_DATA *ch, int dam )
{
    long long more;

    if ( dam <= 0 || !ascendance_holds( ch ) )
        return 0;
    more = (long long) dam * ASCENDANCE_PCT / 100;
    return more > INT_MAX / 4 ? INT_MAX / 4 : (int) more;
}

/* Psionic Storm goes through armour (damage()). */
bool blow_ignores_armour( int dt )
{
    return dt > 0 && dt == gsn_psionic_storm;
}

bool is_panicked( CHAR_DATA *ch )
{
    return ch != NULL && gsn_psychic_scream > 0 && is_affected( ch, gsn_psychic_scream );
}

/* A domination's rounds are over (round_effects_pulse, after its walk):
   the charm goes, the mobile stops following and stops fighting. */
void dominate_lapse( CHAR_DATA *ch )
{
    CHAR_DATA *master;

    if ( ch == NULL || ch->in_room == NULL )
        return;
    master = ch->master;
    affect_strip( ch, gsn_dominate_mind );
    if ( master != NULL && !IS_NPC(master) )
    {
        act( "$n shakes off your hold on $s mind.", ch, NULL, master, TO_VICT );
        stop_follower( ch );
    }
    act( "$n blinks and looks about, its mind its own again.", ch, NULL, NULL, TO_ROOM );
    if ( ch->fighting != NULL )
        stop_fighting( ch, true );
}

/* The fifth remort's capstone, at 20%: from do_remort, and from the
   launch grant for those who had five remorts already. */
void ascendance_grant( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || gsn_ascendance <= 0
    ||   ch->pcdata->num_remorts < REMORTS_FOR_ASCENDANCE
    ||   ch->pcdata->learned[gsn_ascendance] >= ASCENDANCE_GRANT )
        return;
    ch->pcdata->learned[gsn_ascendance] = ASCENDANCE_GRANT;
    send_to_char( "{0FAscendance is yours, at 20%: five rounds above every mortal limit, "
                  "once in thirty minutes.{00  HELP ASCENDANCE.\n\r", ch );
}


/* ------------------------------------------------------------------ */
/* Psychic Scream                                                      */
/* ------------------------------------------------------------------ */

/* Whom a scream frightens: the mobiles here the caster could harm, not
   anybody's follower, not one panicking already. Hyrule's own and the
   treasure goblin are counted apart (scream_spared). */
static bool scream_reaches( CHAR_DATA *ch, CHAR_DATA *vch )
{
    return IS_NPC(vch) && vch != ch && vch->in_room == ch->in_room
        && vch->desc == NULL && !someones_follower( vch )
        && !is_same_group( ch, vch ) && !IS_AFFECTED2( vch, AFF2_GHOST )
        && !is_safe_spell( ch, vch, true ) && !is_panicked( vch );
}

static bool scream_spared( CHAR_DATA *vch )
{
    return hyrule_native( vch ) || is_treasure_goblin( vch );
}

/*
 * A mobile a scream frightens but never moves (owner, 2026-12-01): a
 * sentinel, and anyone with a part to play where they stand -- a special
 * (a banker, a clerk, a caster), a shop, training, practice, healing, GAIN
 * or quests. It panics in place: it starts no fight, but it stays.
 */
bool panic_rooted( CHAR_DATA *vch )
{
    return vch != NULL && IS_NPC(vch)
        && ( IS_SET( vch->act, ACT_SENTINEL ) || IS_SET( vch->act, ACT_TRAIN )
          || IS_SET( vch->act, ACT_PRACTICE ) || IS_SET( vch->act, ACT_IS_HEALER )
          || IS_SET( vch->act, ACT_GAIN ) || IS_SET( vch->act, ACT_QUESTM )
          || vch->spec_fun != NULL
          || ( vch->pIndexData != NULL && vch->pIndexData->pShop != NULL ) );
}

/* A frightened mobile runs: from its fight as FLEE does, or out of the
   room by any open way a mobile may take -- unless it is rooted. */
static void panic_flee( CHAR_DATA *vch )
{
    ROOM_INDEX_DATA *was_in = vch->in_room;
    int ways[PANIC_DIRS];
    int door, n = 0;

    if ( panic_rooted( vch ) )
    {
        act( "$n trembles in panic, but holds its ground.", vch, NULL, NULL, TO_ROOM );
        return;
    }
    if ( vch->fighting != NULL )
    {
        do_flee( vch, "" );
        return;
    }
    for ( door = 0; door < PANIC_DIRS; door++ )
    {
        EXIT_DATA *pexit = was_in->exit[door];

        if ( pexit != NULL && pexit->u1.to_room != NULL
        &&   !IS_SET( pexit->exit_info, EX_CLOSED )
        &&   !IS_SET( pexit->u1.to_room->room_flags, ROOM_NO_MOB ) )
            ways[n++] = door;
    }
    if ( n == 0 )
    {
        act( "$n cowers in panic, finding no way out.", vch, NULL, NULL, TO_ROOM );
        return;
    }
    act( "$n flees in panic!", vch, NULL, NULL, TO_ROOM );
    move_char( vch, ways[number_range( 0, n - 1 )], false );
}

void do_psychicscream( CHAR_DATA *ch, char *argument )
{
    CHAR_SET targets = { NULL, 0, 0 };
    CHAR_DATA *vch;
    ROOM_INDEX_DATA *room;
    int spared = 0, i;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_psychic_scream ) )
        return;
    room = ch->in_room;
    /* Every mobile it reaches, however many (a list of 32 left the rest
       calm: review, 2026-12-02). */
    for ( vch = room->people; vch != NULL; vch = vch->next_in_room )
    {
        if ( !scream_reaches( ch, vch ) )
            continue;
        if ( scream_spared( vch ) )
        {
            spared++;
            act( hyrule_native( vch )
                 ? "$N answers to Hyrule; your scream will not shake it."
                 : "$N is far too greedy to be frightened off.",
                 ch, NULL, vch, TO_CHAR );
            continue;
        }
        if ( !char_set_add( &targets, vch ) )
            break;
    }
    if ( targets.count == 0 )
    {
        if ( spared == 0 )
            send_to_char( "Nothing here would be frightened by your scream.\n\r", ch );
        char_set_free( &targets );
        return;
    }
    if ( mind_cannot_pay( ch, SCREAM_MANA ) )
    {
        char_set_free( &targets );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_psychic_scream].beats );
    if ( !ability_roll( ch, gsn_psychic_scream ) )
    {
        mind_pay( ch, SCREAM_MANA / 10 );
        send_to_char( "Your scream catches in your mind and dies there.\n\r", ch );
        check_improve( ch, gsn_psychic_scream, false, 4 );
        char_set_free( &targets );
        return;
    }
    mind_pay( ch, SCREAM_MANA );
    send_to_char( "{0DYou loose a psychic scream into every mind around you!{00\n\r", ch );
    act( "$n's silent scream tears through your mind!", ch, NULL, NULL, TO_ROOM );
    for ( i = 0; i < targets.count; i++ )
    {
        AFFECT_DATA af;

        vch = targets.list[i];
        /* A mobile killed or gone meanwhile (another's flight into a death
           trap, an aggressive mobile next door): released, not freed, so
           asking is safe; then the room. */
        if ( char_data_released( vch ) || vch->in_room != room || vch->position == POS_DEAD )
            continue;
        /* The caster gone or down meanwhile: the scream is over. */
        if ( char_data_released( ch ) || ch->in_room != room )
            break;
        mind_affect_init( &af, gsn_psychic_scream, ch->level );
        affect_to_char_rounds( vch, &af, SCREAM_ROUNDS );
        act( "$N panics!", ch, NULL, vch, TO_CHAR );
        panic_flee( vch );
    }
    char_set_free( &targets );
    if ( !char_data_released( ch ) )
        check_improve( ch, gsn_psychic_scream, true, 4 );
}


/* ------------------------------------------------------------------ */
/* Dominate Mind                                                       */
/* ------------------------------------------------------------------ */

/* The mobile ch holds already, if any: one at a time. */
static CHAR_DATA *dominated_by( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    FOR_EACH_CHARACTER( iter, wch )
        if ( IS_NPC(wch) && wch->master == ch && is_affected( wch, gsn_dominate_mind ) )
            return wch;
    return NULL;
}

/* Every refusal, said, before anything is spent. */
static bool dominate_refused( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( victim == ch )
    {
        send_to_char( "Your mind is already your own.\n\r", ch );
        return true;
    }
    if ( !IS_NPC(victim) )
    {
        send_to_char( "Only a mobile's mind can be dominated, never a player's.\n\r", ch );
        return true;
    }
    if ( victim->desc != NULL )
    {
        act( "$N's mind is already occupied.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( hyrule_native( victim ) )
    {
        act( "$N answers to Hyrule; its mind will not bend to yours.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    /* Nor a dungeon run's creature (mob protection, Dec 2, 2026). */
    if ( dungeon_creature_kept( ch, victim,
             "$N answers to the dungeon; its mind will not bend to yours." ) )
        return true;
    if ( is_treasure_goblin( victim ) )
    {
        act( "$N thinks only of treasure; there is no room in its mind for you.",
             ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( someones_follower( victim ) || victim->master != NULL )
    {
        act( "$N already follows another.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    /* Never a circle: one who follows it, or is charmed, cannot hold it.
       Its master would be its follower, and check_killer's walk up the
       charmed masters would go round for ever (review, 2026-12-01).
       charm person refuses a charmed caster the same way. */
    if ( IS_AFFECTED( ch, AFF_CHARM ) || ch->master == victim || ch->leader == victim )
    {
        act( "You cannot bend the mind of $N while you follow it.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( is_safe( ch, victim ) )
        return true;
    if ( IS_SET( victim->imm_flags, IMM_CHARM ) || IS_SET( victim->act, ACT_MOUNTABLE ) )
    {
        act( "$N's mind is beyond your reach.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( victim->level > ch->level )
    {
        act( "$N's will is stronger than yours.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( IS_SET( victim->in_room->room_flags, ROOM_LAW ) )
    {
        send_to_char( "The mayor does not allow minds to be bent in the city limits.\n\r", ch );
        return true;
    }
    if ( victim->fighting != NULL && !is_same_group( ch, victim->fighting ) )
    {
        send_to_char( "Kill stealing is not permitted.\n\r", ch );
        return true;
    }
    if ( dominated_by( ch ) != NULL )
    {
        send_to_char( "You already hold one mind; let it go before you take another.\n\r", ch );
        return true;
    }
    return false;
}

void do_dominate( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    AFFECT_DATA af;
    char buf[MAX_STRING_LENGTH];
    int verdict;

    if ( !ability_ready( ch, gsn_dominate_mind ) )
        return;
    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        if ( ( victim = ch->fighting ) == NULL || victim->in_room != ch->in_room )
        {
            send_to_char( "Dominate whose mind?\n\r", ch );
            return;
        }
    }
    else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }
    if ( dominate_refused( ch, victim ) || mind_cannot_pay( ch, DOMINATE_MANA ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_dominate_mind].beats );
    if ( !ability_roll( ch, gsn_dominate_mind ) )
    {
        mind_pay( ch, DOMINATE_MANA / 10 );
        send_to_char( "You lose your concentration.\n\r", ch );
        check_improve( ch, gsn_dominate_mind, false, 4 );
        return;
    }
    mind_pay( ch, DOMINATE_MANA );

    /* The psionic ward (magic2.c): an immune mind stops it, a resistant
       one may throw it off -- and knows who tried. */
    verdict = check_immune( victim, DAM_MENTAL );
    if ( verdict == IS_IMMUNE
    ||   ( verdict == IS_RESISTANT
        && number_percent( ) <= URANGE( DOMINATE_RESIST_MIN,
               DOMINATE_RESIST_BASE + ( victim->level - ch->level ), DOMINATE_RESIST_MAX ) ) )
    {
        act( "$N's mind throws off your grasp!", ch, NULL, victim, TO_CHAR );
        check_killer( ch, victim );
        if ( victim->fighting == NULL && victim->position > POS_STUNNED )
            set_fighting( victim, ch );
        check_improve( ch, gsn_dominate_mind, false, 4 );
        return;
    }

    /* Its fight is over -- with ch's group or anyone -- and it is ch's. */
    if ( victim->fighting != NULL || ch->fighting == victim )
        stop_fighting( victim, true );
    add_follower( victim, ch );
    SET_CHAR_REF( victim, leader, ch );
    mind_affect_init( &af, gsn_dominate_mind, ch->level );
    af.bitvector = AFF_CHARM;
    affect_to_char_rounds( victim, &af, DOMINATE_ROUNDS );
    act( "{0DYou seize $N's mind: it fights for you now.{00", ch, NULL, victim, TO_CHAR );
    act( "$n stares at $N, and $N's eyes go blank.", ch, NULL, victim, TO_NOTVICT );
    snprintf( buf, sizeof(buf), "%s dominated %s. [Room: %d]", ch->name,
              victim->short_descr != NULL ? victim->short_descr : "a mobile",
              victim->in_room != NULL ? victim->in_room->vnum : 0 );
    log_string( buf );
    check_improve( ch, gsn_dominate_mind, true, 4 );
}


/* ------------------------------------------------------------------ */
/* Psionic Storm                                                       */
/* ------------------------------------------------------------------ */

void do_psionicstorm( CHAR_DATA *ch, char *argument )
{
    CHAR_SET targets = { NULL, 0, 0 };
    CHAR_DATA *vch;
    ROOM_INDEX_DATA *room;
    int i;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_psionic_storm ) )
        return;
    room = ch->in_room;
    /* Everyone it may strike, however many (a list of 32 spared the rest:
       review, 2026-12-02). */
    for ( vch = room->people; vch != NULL; vch = vch->next_in_room )
        if ( vch != ch && !IS_AFFECTED2( vch, AFF2_GHOST ) && !is_safe_spell( ch, vch, true )
        &&   !char_set_add( &targets, vch ) )
            break;
    if ( targets.count == 0 )
    {
        send_to_char( "There is nobody here your storm could strike.\n\r", ch );
        char_set_free( &targets );
        return;
    }
    if ( mind_cannot_pay( ch, STORM_MANA ) )
    {
        char_set_free( &targets );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_psionic_storm].beats );
    if ( !ability_roll( ch, gsn_psionic_storm ) )
    {
        mind_pay( ch, STORM_MANA / 10 );
        send_to_char( "The storm gathers in your mind and scatters.\n\r", ch );
        check_improve( ch, gsn_psionic_storm, false, 4 );
        char_set_free( &targets );
        return;
    }
    mind_pay( ch, STORM_MANA );
    send_to_char( "{0DA psionic storm breaks from your mind!{00\n\r", ch );
    act( "A psionic storm breaks from $n's mind!", ch, NULL, NULL, TO_ROOM );
    for ( i = 0; i < targets.count; i++ )
    {
        int dam;

        /* The caster gone or down (a karma's blow back, a death), or this
           one dead or away meanwhile: released, not freed, so asking is
           safe; then the room. Each blow is damage()'s, so Ganon's share a
           round and every shelter hold for the 33rd as for the first. */
        if ( char_data_released( ch ) || ch->in_room != room || ch->position <= POS_STUNNED )
            break;
        vch = targets.list[i];
        if ( char_data_released( vch ) || vch->in_room != room || vch->position == POS_DEAD )
            continue;
        dam = number_range( ch->level * 3 / 2, ch->level * 3 );
        if ( saves_spell( ch->level, vch ) )
            dam /= 2;
        damage( ch, vch, dam, gsn_psionic_storm, DAM_MENTAL );
    }
    char_set_free( &targets );
    if ( !char_data_released( ch ) )
        check_improve( ch, gsn_psionic_storm, true, 4 );
}


/* ------------------------------------------------------------------ */
/* Ascendance                                                          */
/* ------------------------------------------------------------------ */

void do_ascendance( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;
    AFFECT_DATA *paf, *paf_next;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_ascendance ) )
        return;
    if ( ch->pcdata->num_remorts < REMORTS_FOR_ASCENDANCE && !has_full_kit( ch ) )
    {
        send_to_char( "Only one who has lived five lives beyond the first can ascend.\n\r", ch );
        return;
    }
    if ( cooldown_refuses( ch, gsn_ascendance ) )
        return;
    if ( ascendance_holds( ch ) )
    {
        send_to_char( "You are already ascendant.\n\r", ch );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_ascendance].beats );
    if ( !ability_roll( ch, gsn_ascendance ) )
    {
        send_to_char( "You reach for something higher, and it slips away.\n\r", ch );
        check_improve( ch, gsn_ascendance, false, 2 );
        return;
    }
    /* Above a daze already on them, too. */
    for ( paf = ch->affected; paf != NULL; paf = paf_next )
    {
        paf_next = paf->next;
        if ( IS_SET( paf->bitvector2, AFF2_STUNNED ) )
            affect_remove( ch, paf );
    }
    mind_affect_init( &af, gsn_ascendance, ch->level );
    affect_to_char_rounds( ch, &af, ASCENDANCE_ROUNDS );
    send_to_char( "{0FYou ascend!{00  For five rounds you strike again each round, harder, "
                  "and nothing brings you down.\n\r", ch );
    act( "$n ascends, blazing with a light beyond mortal limits!", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_ascendance, ability_cooldown_seconds( gsn_ascendance ) );
    check_improve( ch, gsn_ascendance, true, 2 );
}
