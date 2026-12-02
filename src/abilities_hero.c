/***************************************************************************
 * abilities_hero.c -- the new abilities, stage 3a (owner, 2026-12-01).
 *
 * The heroes' escapes and powers, and Heroism, all taught by Freddy the
 * training guru (WALKTO GURU) to heroes only (HELP NEW ABILITIES):
 *
 *  - Escapes (Frozen Tomb, Vanish, Divine Refuge, Feign Death, Soul
 *    Exchange, Intimidating Roar) end the fight, name the aggressive
 *    mobiles that were in it, and leave an escape grace: for a few rounds
 *    no aggressive mobile attacks the one who escaped of its own accord
 *    (aggr_update, hate_update, hunting and check_assist ask
 *    escape_grace_holds), so they can move on or recall.
 *  - Powers: Last Stand, Spellsurge, Hymn of Renewal, Shadow Dance,
 *    Bladestorm, Touch of Karma, Seven-Sided Strike, Army of the Dead.
 *  - Heroism, for every class from 51.
 *
 * Their round effects run free: they count every combat round whether
 * the bearer fights or not (round_effects_pulse, at the top of
 * violence_update), since an escape's whole point is that the fight is
 * over. Every blow goes through one_hit or damage(), so Ganon's share a
 * round and every defence hold. Hyrule's own are never pinned, turned or
 * let go of by these, and nothing holds the treasure goblin. Mobiles never
 * use them: every command refuses an NPC (ability_ready).
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "interp.h"
#include "magic.h"
#include "dungeon.h"

/* Declared in fight.c only. */
void    set_fighting    ( CHAR_DATA *ch, CHAR_DATA *victim );

#define ESCAPE_GRACE_ROUNDS   2     /* the grace after an escape */
#define TOMB_ROUNDS           2
#define REFUGE_ROUNDS         3
#define VANISH_TICKS          2
#define COWER_ROUNDS          2     /* then the grace's two more */
#define LAST_STAND_ROUNDS     4
#define LAST_STAND_PCT       30
#define SPELLSURGE_ROUNDS     4
#define SPELLSURGE_PCT       30     /* more spell damage */
#define SPELLSURGE_DRAIN_PCT 20     /* of maximum mana, at its end */
#define HYMN_ROUNDS           3
#define HYMN_BREAK_PCT       25     /* a landed blow's chance to break it */
#define SHADOW_DANCE_ROUNDS   3
#define BLADESTORM_ROUNDS     3
#define KARMA_ROUNDS          4
#define SEVEN_SIDED_MAX       7
#define ARMY_SIZE             3
#define ARMY_ROUNDS           5
#define HEROISM_ROUNDS        4
#define HEROISM_PCT          10     /* more damage */
#define HEROISM_SPENT_TICKS  10     /* ten minutes */
#define FOES_MAX             32

#define TOMB_MANA            60
#define REFUGE_MANA          60
#define SOUL_MANA            50
#define HYMN_MANA            80
#define KARMA_MANA           50
#define ARMY_MANA           100
#define VANISH_MOVE          50
#define FEIGN_MOVE           30
#define ROAR_MOVE            40
#define LAST_STAND_MOVE      50
#define SHADOW_MOVE          60
#define BLADESTORM_MOVE      80
#define SEVEN_MOVE           60
#define HEROISM_MOVE         50


/* ------------------------------------------------------------------ */
/* Round effects that run in a fight or out of one                     */
/* ------------------------------------------------------------------ */

bool round_affect_free_running( const AFFECT_DATA *paf )
{
    static sh_int *const free_running[] =
    {
        &gsn_escape_grace,      &gsn_frozen_tomb,       &gsn_divine_refuge,
        &gsn_cowering,          &gsn_last_stand,        &gsn_spellsurge,
        &gsn_hymn_of_renewal,   &gsn_shadow_dance,      &gsn_bladestorm,
        &gsn_touch_of_karma,    &gsn_army_of_the_dead,  &gsn_heroism,
        /* Stage 3b (abilities_trick.c): the smoke cloud's hit roll penalty
           and the sneezing powder's sneezes. */
        &gsn_smoke_cloud,       &gsn_sneezing,
        /* Stage 4 (abilities_mind.c). */
        &gsn_psychic_scream,    &gsn_dominate_mind,     &gsn_ascendance,
        NULL
    };
    int i;

    if ( paf == NULL || paf->rounds <= 0 || paf->type <= 0 )
        return false;
    for ( i = 0; free_running[i] != NULL; i++ )
        if ( *free_running[i] == paf->type )
            return true;
    return false;
}

static AFFECT_DATA *hero_affect( CHAR_DATA *ch, int sn )
{
    AFFECT_DATA *paf;

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == sn )
            return paf;
    return NULL;
}

static void hero_affect_init( AFFECT_DATA *af, int sn, int level )
{
    af->type       = (sh_int) sn;
    af->level      = sh_int_clamp( level );
    af->duration   = 0;
    af->location   = APPLY_NONE;
    af->modifier   = 0;
    af->bitvector  = 0;
    af->bitvector2 = 0;
}

/* What a karma reflects in one round at most. */
static int karma_round_cap( int level )
{
    return UMAX( 20, level * 4 );
}

/* Hymn of Renewal: the group in the room, a round's mending. The dice
   are the singer's level's: paf->level was 0 once affect_to_char had
   copied the affect (review, 2026-12-01). */
static void hymn_round( CHAR_DATA *ch, const AFFECT_DATA *paf )
{
    CHAR_DATA *gch;
    char buf[MAX_INPUT_LENGTH];

    if ( ch->in_room == NULL || ch->position <= POS_STUNNED )
        return;
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
        int heal;

        if ( !is_same_group( gch, ch ) || gch->hit >= gch->max_hit
        ||   gch->position == POS_DEAD )
            continue;
        heal = paf->modifier + dice( UMAX( 1, ch->level / 5 ), 8 );
        heal = UMIN( heal, gch->max_hit - gch->hit );
        gch->hit += heal;
        update_pos( gch );
        snprintf( buf, sizeof(buf), "The hymn of renewal mends you (+%d).\n\r", heal );
        send_to_char( buf, gch );
    }
}

/* Once a round, before it is counted down. */
static void hero_each_round( CHAR_DATA *ch, AFFECT_DATA *paf )
{
    if ( paf->type == gsn_hymn_of_renewal )
        hymn_round( ch, paf );
    else if ( paf->type == gsn_touch_of_karma )
        paf->modifier = karma_round_cap( ch->level );   /* the bearer's */
}

/* An army's skeleton, gone to dust: as dismiss_undead_servants does. */
static void army_crumble( CHAR_DATA *skel )
{
    if ( char_data_released( skel ) || skel->in_room == NULL )
        return;
    act( "$n crumbles into dust.", skel, NULL, NULL, TO_ROOM );
    REMOVE_BIT( skel->affected_by, AFF_CHARM );
    SET_CHAR_REF( skel, master, NULL );
    SET_CHAR_REF( skel, leader, NULL );
    extract_char( skel, true );
}

/*
 * Once a combat round, for everyone (top of violence_update): counts down
 * the free-running round effects, fighting or not, and ends those at 0.
 * Skeletons whose time is up are extracted after the walk, never inside it.
 */
void round_effects_pulse( void )
{
    CHAR_DATA *crumble[FOES_MAX];
    CHAR_SET panic = { NULL, 0, 0 };
    CHAR_DATA *lapse[FOES_MAX];
    CHAR_DATA *ch;
    LIST_ITERATOR iter;
    int ncrumble = 0, nlapse = 0, i;

    FOR_EACH_CHARACTER( iter, ch )
    {
        AFFECT_DATA *paf, *paf_next;

        for ( paf = ch->affected; paf != NULL; paf = paf_next )
        {
            int type;

            paf_next = paf->next;
            if ( !round_affect_free_running( paf ) )
                continue;
            hero_each_round( ch, paf );
            trick_each_round( ch, paf );     /* sneezes: abilities_trick.c */
            /* A panicked mobile still in a fight flees again, after the
               walk (abilities_mind.c) -- every one: a list of 32 left the
               rest of a crowded scream fighting (review, 2026-12-02). */
            if ( paf->type == gsn_psychic_scream && ch->fighting != NULL )
                char_set_add( &panic, ch );
            paf->rounds = sh_int_clamp( paf->rounds - 1 );
            if ( paf->rounds > 0 )
                continue;
            type = paf->type;
            /* A dominated mobile is let go after the walk too. */
            if ( type == gsn_dominate_mind )
            {
                if ( nlapse < FOES_MAX )
                    lapse[nlapse++] = ch;
                else
                    paf->rounds = 1;
                continue;
            }
            if ( type == gsn_army_of_the_dead )
            {
                if ( ncrumble < FOES_MAX )
                    crumble[ncrumble++] = ch;
                else
                    paf->rounds = 1;    /* the next round, then */
                continue;
            }
            if ( type == gsn_spellsurge )
                ch->mana = (int) UMAX( 0LL, (long long) ch->mana
                    - (long long) UMAX( 0, ch->max_mana ) * SPELLSURGE_DRAIN_PCT / 100 );
            if ( ( paf_next == NULL || paf_next->type != type )
            &&   skill_table[type].msg_off != NULL
            &&   skill_table[type].msg_off[0] != '!' )
            {
                send_to_char( skill_table[type].msg_off, ch );
                send_to_char( "\n\r", ch );
            }
            affect_remove( ch, paf );
            /* Last Stand's maximum is gone again; so is what is above it. */
            if ( type == gsn_last_stand && ch->hit > ch->max_hit )
                ch->hit = ch->max_hit;
        }
    }
    for ( i = 0; i < ncrumble; i++ )
        army_crumble( crumble[i] );
    for ( i = 0; i < nlapse; i++ )
        if ( !char_data_released( lapse[i] ) )
            dominate_lapse( lapse[i] );
    for ( i = 0; i < panic.count; i++ )
    {
        CHAR_DATA *vch = panic.list[i];

        if ( !char_data_released( vch ) && vch->in_room != NULL
        &&   vch->fighting != NULL && vch->position > POS_STUNNED
        &&   !panic_rooted( vch ) )
            do_flee( vch, "" );
    }
    char_set_free( &panic );
}


/* ------------------------------------------------------------------ */
/* What the rest of the game asks                                      */
/* ------------------------------------------------------------------ */

/* What the round effects add to a pool's maximum (Last Stand's APPLY_HIT):
   round effects are never saved. */
static long long round_pool_bonus( CHAR_DATA *ch, int location )
{
    AFFECT_DATA *paf;
    long long sum = 0;

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->rounds > 0 && paf->location == location )
            sum += paf->modifier;
    return sum;
}

/* Spellsurge's drain at its end: 20% of the maximum mana. */
static long long spellsurge_drain( CHAR_DATA *ch )
{
    return is_affected( ch, gsn_spellsurge )
        ? (long long) UMAX( 0, ch->max_mana ) * SPELLSURGE_DRAIN_PCT / 100 : 0;
}

static int pool_store( long long wide, long long *carry )
{
    long long stored = wide > POOL_MAX ? POOL_MAX : wide < POOL_FLOOR ? POOL_FLOOR : wide;

    *carry = wide - stored;
    return (int) stored;
}

/*
 * The hit points and mana as a save writes them (save_char_obj): as if
 * every round effect had just ended -- no Last Stand on the maximum and
 * nothing above it, Spellsurge's drain taken. Round effects are never
 * saved, so a QUIT, a save or a crash kept the bonus and skipped the
 * drain (review, 2026-12-01).
 */
void hero_saved_pools( CHAR_DATA *ch, int *hit, int *max_hit, long long *carry_hit,
                       int *mana, int *max_mana, long long *carry_mana )
{
    long long wide;

    wide = (long long) ch->max_hit + ch->pool_carry[POOL_CARRY_HIT]
         - round_pool_bonus( ch, APPLY_HIT );
    *max_hit = pool_store( wide, carry_hit );
    *hit = UMIN( ch->hit, *max_hit );
    wide = (long long) ch->max_mana + ch->pool_carry[POOL_CARRY_MANA]
         - round_pool_bonus( ch, APPLY_MANA );
    *max_mana = pool_store( wide, carry_mana );
    wide = (long long) ch->mana - spellsurge_drain( ch );
    *mana = (int) URANGE( 0LL, wide, (long long) UMAX( 0, *max_mana ) );
    if ( ch->mana < 0 )
        *mana = ch->mana;
}

/* A hero leaving the game (extract_char): Spellsurge's drain is paid and
   Last Stand's hit points go with it, as their ends would. */
void hero_effects_settle( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) )
        return;
    if ( is_affected( ch, gsn_spellsurge ) )
    {
        ch->mana = (int) UMAX( 0LL, (long long) ch->mana - spellsurge_drain( ch ) );
        affect_strip( ch, gsn_spellsurge );
    }
    if ( is_affected( ch, gsn_last_stand ) )
    {
        affect_strip( ch, gsn_last_stand );
        if ( ch->hit > ch->max_hit )
            ch->hit = ch->max_hit;
    }
}

bool escape_grace_holds( CHAR_DATA *victim )
{
    return victim != NULL && !IS_NPC(victim) && is_affected( victim, gsn_escape_grace );
}

/* Roar's cowering, and Psychic Scream's panic (abilities_mind.c): the
   mobile starts no fight of its own meanwhile. */
bool is_cowering( CHAR_DATA *ch )
{
    return ch != NULL && ( is_affected( ch, gsn_cowering ) || is_panicked( ch ) );
}

static bool hero_sheltered( CHAR_DATA *ch )
{
    return is_affected( ch, gsn_frozen_tomb ) || is_affected( ch, gsn_divine_refuge );
}

/*
 * Frozen Tomb and Divine Refuge: nothing harms the one inside -- not even
 * their own poison -- and the one inside harms nobody else. Asked by
 * damage() (quiet), is_safe and is_safe_spell.
 */
bool hero_untouchable( CHAR_DATA *ch, CHAR_DATA *victim, bool quiet )
{
    if ( ch == NULL || victim == NULL )
        return false;
    if ( hero_sheltered( victim ) )
    {
        if ( !quiet && ch != victim )
            act( is_affected( victim, gsn_frozen_tomb )
                 ? "$N is sealed in ice; nothing can touch $M."
                 : "$N is held in a divine refuge; nothing can touch $M.",
                 ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( ch != victim && hero_sheltered( ch ) )
    {
        if ( !quiet )
            send_to_char( "Not from within your refuge: you can harm nobody while it lasts.\n\r", ch );
        return true;
    }
    return false;
}

/* Sealed in a Frozen Tomb: only what any position allows (AFFECTS, SCORE,
   COOLDOWNS...). Asked by interpret. */
bool tomb_refuses( CHAR_DATA *ch, int position )
{
    if ( IS_NPC(ch) || position <= POS_DEAD || !is_affected( ch, gsn_frozen_tomb ) )
        return false;
    send_to_char( "You are sealed in ice and cannot act until it cracks.\n\r", ch );
    return true;
}

/* Vanish ends on attacking or casting at someone, VISIBLE, faerie fog
   and sleep. */
void vanish_break( CHAR_DATA *ch )
{
    if ( ch == NULL || !is_affected( ch, gsn_vanish ) )
        return;
    affect_strip( ch, gsn_vanish );
    send_to_char( "You step out of the shadows you vanished into.\n\r", ch );
}

/* Striking or casting harm at anyone ends a Vanish and the escape grace:
   the grace is for getting away, not a head start (damage(), do_cast). */
void escape_grace_break( CHAR_DATA *ch )
{
    vanish_break( ch );
    if ( ch == NULL || !is_affected( ch, gsn_escape_grace ) )
        return;
    affect_strip( ch, gsn_escape_grace );
    send_to_char( "You strike, and your moment of grace is over.\n\r", ch );
}

/* Spellsurge's 30% more to a spell, Heroism's 10% more to anything, before
   the armour and before Ganon's share (damage()). */
int hero_damage_bonus( CHAR_DATA *ch, int dt, int dam )
{
    long long more = dam;

    if ( ch == NULL || dam <= 0 )
        return dam;
    if ( dt > 0 && dt < MAX_SKILL && skill_table[dt].spell_fun != NULL
    &&   skill_table[dt].spell_fun != spell_null && is_affected( ch, gsn_spellsurge ) )
        more += (long long) dam * SPELLSURGE_PCT / 100;
    if ( is_affected( ch, gsn_heroism ) )
        more += (long long) dam * HEROISM_PCT / 100;
    /* Ascendance's 25% more to everything (abilities_mind.c). */
    more += ascendance_damage_bonus( ch, dam );
    return more > INT_MAX / 2 ? INT_MAX / 2 : (int) more;
}

/* Spellsurge halves what a spell costs (do_cast). */
int hero_mana_cost( CHAR_DATA *ch, int mana )
{
    if ( ch == NULL || IS_NPC(ch) || !is_affected( ch, gsn_spellsurge ) )
        return mana;
    return UMAX( 1, mana / 2 );
}

/*
 * The room spells that hinder whoever they reach with no target named
 * (TAR_IGNORE): CALM (a hit and damage penalty, and the fight taken away),
 * FAERIE FOG (stealth stripped) and SMOKE CLOUD (a hit penalty). Hostile
 * acts like a spell at someone (review, 2026-12-02): Divine Refuge forbids
 * them, casting one ends the caster's escape grace and Vanish, and they
 * pass over whom hostile_room_spell_spares names.
 */
bool hostile_room_spell( int sn )
{
    SPELL_FUN *fun;

    if ( sn <= 0 || sn >= MAX_SKILL )
        return false;
    fun = skill_table[sn].spell_fun;
    return fun == spell_calm || fun == spell_faerie_fog || fun == spell_smoke_cloud;
}

/* One a hostile room spell of ch's passes over: anyone in a Frozen Tomb
   or a Divine Refuge -- and everyone, while ch is in one -- and, from a
   player, a player (or a player's pet or charmie) inside a dungeon, where
   players never fight each other (dungeon_pk_refused). The caster and
   their own followers are never spared by the dungeon rule. */
bool hostile_room_spell_spares( CHAR_DATA *ch, CHAR_DATA *vch )
{
    if ( ch == NULL || vch == NULL )
        return true;
    return hero_untouchable( ch, vch, true ) || dungeon_pk_refused( ch, vch );
}

/* Divine Refuge forbids harmful magic at anyone else, and the hostile room
   spells (do_cast). */
bool hero_spell_refuses( CHAR_DATA *ch, int sn )
{
    if ( IS_NPC(ch) || !is_affected( ch, gsn_divine_refuge )
    ||   sn <= 0 || sn >= MAX_SKILL
    ||   ( skill_table[sn].target != TAR_CHAR_OFFENSIVE && !hostile_room_spell( sn ) ) )
        return false;
    send_to_char( "Your divine refuge forbids harmful magic while it lasts.\n\r", ch );
    return true;
}

/*
 * The same from an object (review, 2026-12-02: a sheltered cleric ate a
 * smoke pellet and smoked a guard): a player in a Divine Refuge is refused
 * a pill, potion, scroll, wand or staff that holds a hostile room spell.
 * EAT, QUAFF, RECITE, ZAP and BRANDISH (and USE, which hands the line to
 * them) ask before anything is used up -- the item, a charge, the lag --
 * so a refused item is kept, as CAST refuses before the mana. Mobiles and
 * items without a hostile room spell pass as before. obj_cast_spell asks
 * hero_spell_refuses again for any other caller.
 */
bool hero_item_spell_refuses( CHAR_DATA *ch, OBJ_DATA *obj )
{
    int slot, first;

    if ( ch == NULL || obj == NULL || IS_NPC(ch) )
        return false;
    switch ( obj->item_type )
    {
    case ITEM_PILL:
    case ITEM_POTION:
    case ITEM_SCROLL:
        first = 1;
        break;
    case ITEM_WAND:
    case ITEM_STAFF:
        first = 3;
        break;
    default:
        return false;
    }
    for ( slot = first; slot <= 3; slot++ )
        if ( hostile_room_spell( obj->value[slot] ) && hero_spell_refuses( ch, obj->value[slot] ) )
            return true;
    return false;
}

/*
 * A blow of dam landed on victim (damage(), after the hit points come
 * off): it may break a hymn, and Touch of Karma returns half of it, within
 * the round's cap. Returns what karma will send back at the end of the
 * blow (karma_reflect).
 */
static bool karma_busy = false;

int hero_blow_landed( CHAR_DATA *ch, CHAR_DATA *victim, int dam )
{
    AFFECT_DATA *paf;
    int back;

    if ( ch == NULL || victim == NULL || ch == victim || dam <= 0 )
        return 0;
    if ( is_affected( victim, gsn_hymn_of_renewal ) && number_percent( ) <= HYMN_BREAK_PCT )
    {
        affect_strip( victim, gsn_hymn_of_renewal );
        send_to_char( "The blow breaks your hymn of renewal!\n\r", victim );
        act( "$n's hymn breaks off.", victim, NULL, NULL, TO_ROOM );
    }
    if ( karma_busy || ( paf = hero_affect( victim, gsn_touch_of_karma ) ) == NULL
    ||   paf->modifier <= 0 )
        return 0;
    back = UMIN( dam / 2, paf->modifier );
    if ( back <= 0 )
        return 0;
    paf->modifier -= back;
    return back;
}

/* Karma's share of a blow back on the one who struck it: through damage()
   as an exact blow (karma_exact_blow: no Heroism, ward, vulnerability or
   alignment on it, clamped to the striker's hit points less one right
   before they come off), so never a killing blow, never on a player
   outside the ordinary PK window, never on the treasure goblin. */
void karma_reflect( CHAR_DATA *victim, CHAR_DATA *ch, int amount )
{
    if ( amount <= 0 || karma_busy || ch == NULL || victim == NULL || ch == victim
    ||   char_data_released( ch ) || ch->in_room == NULL || ch->in_room != victim->in_room
    ||   ch->position <= POS_STUNNED || victim->position <= POS_STUNNED
    ||   is_treasure_goblin( ch ) )
        return;
    /* Between players, the ordinary PK window (silent: is_safe_spell). */
    if ( !IS_NPC(ch) && !IS_NPC(victim) && is_safe_spell( victim, ch, true ) )
        return;
    amount = UMIN( amount, ch->hit - 1 );
    if ( amount <= 0 )
        return;
    karma_busy = true;
    karma_exact_blow = true;
    damage( victim, ch, amount, gsn_touch_of_karma, DAM_ENERGY );
    karma_exact_blow = false;
    karma_busy = false;
}

bool bladestorm_holds( CHAR_DATA *ch )
{
    return ch != NULL && is_affected( ch, gsn_bladestorm );
}

/* Bash, trip and a stun do nothing to someone inside a bladestorm. */
bool bladestorm_shrugs( CHAR_DATA *ch, CHAR_DATA *victim, const char *what )
{
    char buf[MAX_INPUT_LENGTH];

    /* Ascendance shrugs off the same (abilities_mind.c). */
    if ( !bladestorm_holds( victim ) )
        return ascendance_shrugs( ch, victim, what );
    snprintf( buf, sizeof(buf), "$N's whirling blades keep your %s from landing.", what );
    act( buf, ch, NULL, victim, TO_CHAR );
    return true;
}

bool shadow_dancing( CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && is_affected( ch, gsn_shadow_dance );
}

/* Freddy teaches heroes only (GAIN and PRACTICE). */
bool hero_trainer_refuses( CHAR_DATA *ch, CHAR_DATA *trainer, int vnum )
{
    if ( vnum != MOB_VNUM_TRAINING_GURU || IS_NPC(ch) || ch->level >= LEVEL_HERO )
        return false;
    act( "$N tells you 'I teach heroes only.  Come back at level 51.'",
         ch, NULL, trainer, TO_CHAR );
    return true;
}


/* ------------------------------------------------------------------ */
/* Shared by the commands                                              */
/* ------------------------------------------------------------------ */

/* Mana and movement, said before anything is spent. */
static bool hero_cannot_pay( CHAR_DATA *ch, int mana, int move )
{
    if ( ch->mana < mana )
    {
        send_to_char( "You lack the mana.\n\r", ch );
        return true;
    }
    if ( ch->move < move )
    {
        send_to_char( "You are too tired.\n\r", ch );
        return true;
    }
    return false;
}

static void hero_pay( CHAR_DATA *ch, int mana, int move )
{
    ch->mana = UMAX( 0, ch->mana - mana );
    ch->move = UMAX( 0, ch->move - move );
}

/* A caster's ability is a word of power: none while silenced. */
static bool hero_silenced( CHAR_DATA *ch )
{
    if ( !is_silenced( ch ) )
        return false;
    send_to_char( "Your throat will not shape the words!\n\r", ch );
    return true;
}

static bool already( CHAR_DATA *ch, int sn, const char *msg )
{
    if ( !is_affected( ch, sn ) )
        return false;
    send_to_char( msg, ch );
    return true;
}

/* In the fight of ch: ch fights it or it fights ch. */
static bool in_fight_with( CHAR_DATA *ch, CHAR_DATA *rch )
{
    return rch != ch && ( rch->fighting == ch || ch->fighting == rch );
}

/* A player's side of a fight: a player, or a player's charmed pet or
   servant (not ch's own). */
static bool players_side( CHAR_DATA *ch, CHAR_DATA *rch )
{
    if ( !IS_NPC(rch) )
        return true;
    return IS_AFFECTED( rch, AFF_CHARM ) && rch->master != NULL
        && !IS_NPC(rch->master) && rch->master != ch;
}

/* Whether a player (or a player's pet or servant) is in ch's fight. */
static bool escape_against_players( CHAR_DATA *ch )
{
    CHAR_DATA *rch;

    if ( ch->in_room == NULL )
        return false;
    if ( ch->fighting != NULL && players_side( ch, ch->fighting ) )
        return true;
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( in_fight_with( ch, rch ) && players_side( ch, rch ) )
            return true;
    return false;
}

/*
 * Escapes against players (owner, 2026-12-01): allowed, but each works
 * only ESCAPE_PVP_PCT of the time; never in a DUEL or the arena.
 * TOC_ESCAPE_PVP_PCT (tests only) sets the chance, 0 to 100.
 */
#define ESCAPE_PVP_PCT  75

int escape_pvp_pct( void )
{
    static int pct = -1;

    if ( pct < 0 )
    {
        const char *env = getenv( "TOC_ESCAPE_PVP_PCT" );

        if ( env == NULL || !parse_int( env, 0, 100, &pct ) )
            pct = ESCAPE_PVP_PCT;
    }
    return pct;
}

/* In a DUEL or the arena: fight it out. Before anything is spent. */
static bool escape_duel_arena_refuses( CHAR_DATA *ch, int sn )
{
    char buf[MAX_INPUT_LENGTH];
    const char *where = NULL;

    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->duel_with[0] != '\0' )
        where = "in a duel";
    else if ( ch->in_room != NULL && IS_SET( ch->in_room->room_flags, ROOM_ARENA ) )
        where = "in the arena";
    if ( where == NULL )
        return false;
    snprintf( buf, sizeof(buf), "No %s %s: fight it out.\n\r", skill_table[sn].name, where );
    send_to_char( buf, ch );
    return true;
}

/*
 * After the ability's own roll: against a player the escape works
 * ESCAPE_PVP_PCT of the time. A failed try is a try -- the whole cost,
 * the cooldown and the lag are spent, and the fight goes on -- so it
 * cannot be spammed.
 */
static bool escape_falters( CHAR_DATA *ch, int sn, int mana, int move )
{
    char buf[MAX_INPUT_LENGTH];

    if ( !escape_against_players( ch ) || number_percent( ) <= escape_pvp_pct( ) )
        return false;
    hero_pay( ch, mana, move );
    snprintf( buf, sizeof(buf), "{0BYour %s falters against a determined foe!{00\n\r",
              skill_table[sn].name );
    send_to_char( buf, ch );
    act( "$n tries to break away, and fails.", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, sn, ability_cooldown_seconds( sn ) );
    check_improve( ch, sn, false, 2 );
    return true;
}

/* A fight with a player ends as PvP: both keep the after-battle wait
   (battleticks, the PRAY wait) -- an escape never cuts it short. */
static void pvp_mark( CHAR_DATA *ch )
{
    if ( IS_NPC(ch) || ( ch->in_room != NULL && IS_SET( ch->in_room->room_flags, ROOM_ARENA ) ) )
        return;
    ch->battleticks = (sh_int) UMAX( ch->battleticks, BATTLE_TICKS );
    oracle_note_pk_fight( ch );
}

/*
 * An escape's refusals, before anything is spent: a DUEL or the arena, no
 * fight to escape, or one of Hyrule's own in it (its guardians and bosses
 * are never let go of by these), or -- for Vanish -- a guardian's chamber.
 */
static bool escape_refused( CHAR_DATA *ch, int sn, bool chamber )
{
    CHAR_DATA *rch;
    bool fighting = ch->fighting != NULL;

    if ( escape_duel_arena_refuses( ch, sn ) )
        return true;
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
    {
        if ( rch->fighting == ch )
            fighting = true;
        if ( IS_NPC(rch) && hyrule_native( rch ) && in_fight_with( ch, rch ) )
        {
            act( "$N answers to Hyrule; it will not let you slip away like that.",
                 ch, NULL, rch, TO_CHAR );
            return true;
        }
        if ( chamber && hyrule_foe( rch ) )
        {
            send_to_char( "No shadow will hide you in a Hyrule guardian's chamber.\n\r", ch );
            return true;
        }
    }
    if ( !fighting )
    {
        send_to_char( "You are not in a fight to escape.\n\r", ch );
        return true;
    }
    return false;
}

/* Who in this fight will come back for more. */
static void escape_warn_one( CHAR_DATA *ch, CHAR_DATA *rch )
{
    if ( IS_NPC(rch) && IS_SET( rch->act, ACT_AGGRESSIVE ) )
        act( "$N is aggressive: it will attack again if you stay.", ch, NULL, rch, TO_CHAR );
}

static void escape_warn( CHAR_DATA *ch )
{
    CHAR_DATA *rch;

    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( in_fight_with( ch, rch ) )
            escape_warn_one( ch, rch );
}

static void grace_give( CHAR_DATA *ch, int rounds )
{
    AFFECT_DATA af;

    affect_strip( ch, gsn_escape_grace );
    hero_affect_init( &af, gsn_escape_grace, ch->level );
    affect_to_char_rounds( ch, &af, rounds );
}

/* The players (and players' pets' masters) in ch's fight, as PvP:
   their after-battle wait is kept when the fight ends. */
static void escape_mark_players( CHAR_DATA *ch )
{
    CHAR_DATA *rch;

    if ( !escape_against_players( ch ) )
        return;
    pvp_mark( ch );
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( in_fight_with( ch, rch ) && players_side( ch, rch ) )
            pvp_mark( IS_NPC(rch) ? rch->master : rch );
}

/* The fight over -- ch's and everyone's fighting ch -- then the grace
   for after `held` rounds of the escape's own. The grace holds off
   monsters only; a player may attack again at once. */
static void escape_finish( CHAR_DATA *ch, int held )
{
    escape_mark_players( ch );
    stop_fighting( ch, true );
    grace_give( ch, held + ESCAPE_GRACE_ROUNDS );
    send_to_char( "For a moment no aggressive monster will attack you: move on or RECALL.\n\r", ch );
}

/* What an ability that wants a fight says without one. */
static bool not_fighting( CHAR_DATA *ch )
{
    if ( ch->fighting != NULL )
        return false;
    send_to_char( "You are not fighting anyone.\n\r", ch );
    return true;
}

static bool wields_a_weapon( CHAR_DATA *ch )
{
    OBJ_DATA *wield = get_eq_char( ch, WEAR_WIELD );

    return wield != NULL && wield->item_type == ITEM_WEAPON;
}

/* The mobiles here fighting ch or ch's group that a sweep reaches. */
static int sweep_targets( CHAR_DATA *ch, CHAR_DATA **targets, int max )
{
    CHAR_DATA *vch;
    int n = 0;

    for ( vch = ch->in_room->people; vch != NULL && n < max; vch = vch->next_in_room )
        if ( IS_NPC(vch) && vch->fighting != NULL
        &&   ( vch->fighting == ch || is_same_group( vch->fighting, ch ) )
        &&   !is_safe_spell( ch, vch, true ) && !IS_AFFECTED2( vch, AFF2_GHOST ) )
            targets[n++] = vch;
    return n;
}

/* One ordinary blow at each target, through one_hit and damage(). */
static void strike_each( CHAR_DATA *ch, CHAR_DATA **targets, int n )
{
    ROOM_INDEX_DATA *room = ch->in_room;
    int i;

    for ( i = 0; i < n; i++ )
    {
        /* A mobile killed this pass is extracted, not yet freed. */
        if ( ch->in_room != room || ch->position <= POS_STUNNED )
            break;
        if ( targets[i]->in_room != room || targets[i]->position == POS_DEAD )
            continue;
        one_hit( ch, targets[i], TYPE_UNDEFINED );
    }
}

/* Bladestorm's sweep, once a round in a fight (violence_update): awake,
   and never in a safe room -- it swept while its bearer slept. */
void hero_round_strikes( CHAR_DATA *ch )
{
    CHAR_DATA *targets[FOES_MAX];
    int n;

    if ( IS_NPC(ch) || ch->in_room == NULL || !IS_AWAKE(ch)
    ||   IS_SET( ch->in_room->room_flags, ROOM_SAFE )
    ||   !bladestorm_holds( ch ) || !wields_a_weapon( ch ) )
        return;
    if ( ( n = sweep_targets( ch, targets, FOES_MAX ) ) == 0 )
        return;
    send_to_char( "Your bladestorm whirls through your foes!\n\r", ch );
    strike_each( ch, targets, n );
}


/* ------------------------------------------------------------------ */
/* The escapes                                                         */
/* ------------------------------------------------------------------ */

/* Tests only: TOC_SHELTER_ROUNDS holds a Frozen Tomb or a Divine Refuge
   that many rounds, so a test on a loaded machine can look at it while it
   is still on (tests/test_new_abilities_stage3a.py). `normal` otherwise. */
static int shelter_rounds( int normal )
{
    static int test_rounds = -1;

    if ( test_rounds < 0 )
    {
        const char *env = getenv( "TOC_SHELTER_ROUNDS" );

        if ( env == NULL || !parse_int( env, 1, 1000, &test_rounds ) )
            test_rounds = 0;
    }
    return test_rounds > 0 ? test_rounds : normal;
}

void do_tomb( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_frozen_tomb ) )
        return;
    if ( cooldown_refuses( ch, gsn_frozen_tomb ) || hero_silenced( ch )
    ||   escape_refused( ch, gsn_frozen_tomb, false ) || hero_cannot_pay( ch, TOMB_MANA, 0 ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_frozen_tomb].beats );
    if ( !ability_roll( ch, gsn_frozen_tomb ) )
    {
        hero_pay( ch, TOMB_MANA / 2, 0 );
        send_to_char( "Frost creeps over you and melts away.\n\r", ch );
        check_improve( ch, gsn_frozen_tomb, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_frozen_tomb, TOMB_MANA, 0 ) )
        return;
    hero_pay( ch, TOMB_MANA, 0 );
    escape_warn( ch );
    hero_affect_init( &af, gsn_frozen_tomb, ch->level );
    affect_to_char_rounds( ch, &af, shelter_rounds( TOMB_ROUNDS ) );
    send_to_char( "{0CIce closes over you: you are sealed in a frozen tomb.{00\n\r", ch );
    act( "Ice closes over $n, sealing $m in a frozen tomb.", ch, NULL, NULL, TO_ROOM );
    escape_finish( ch, shelter_rounds( TOMB_ROUNDS ) );
    cooldown_start( ch, gsn_frozen_tomb, ability_cooldown_seconds( gsn_frozen_tomb ) );
    check_improve( ch, gsn_frozen_tomb, true, 2 );
}

void do_vanish( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_vanish ) )
        return;
    if ( cooldown_refuses( ch, gsn_vanish ) || escape_refused( ch, gsn_vanish, true )
    ||   hero_cannot_pay( ch, 0, VANISH_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_vanish].beats );
    if ( !ability_roll( ch, gsn_vanish ) )
    {
        hero_pay( ch, 0, VANISH_MOVE / 2 );
        send_to_char( "You try to vanish, but every eye is still on you.\n\r", ch );
        check_improve( ch, gsn_vanish, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_vanish, 0, VANISH_MOVE ) )
        return;
    hero_pay( ch, 0, VANISH_MOVE );
    escape_warn( ch );
    act( "$n is suddenly not there.", ch, NULL, NULL, TO_ROOM );
    send_to_char( "{0CYou vanish into the shadows.{00\n\r", ch );
    escape_finish( ch, 0 );
    /* Stealth of its own: no STEALTH skill needed. But not after a fight
       with a player: STEALTH's after-battle wait (battleticks, set only
       by PvP) holds for Vanish too -- out of the fight, still seen. */
    affect_strip( ch, gsn_vanish );
    if ( ch->battleticks > 0 )
        send_to_char( "The eyes of the player you fought are still on you: the shadows will not hide you yet.\n\r", ch );
    else
    {
        hero_affect_init( &af, gsn_vanish, ch->level );
        af.duration   = VANISH_TICKS;
        af.bitvector2 = AFF2_STEALTH;
        affect_to_char( ch, &af );
    }
    cooldown_start( ch, gsn_vanish, ability_cooldown_seconds( gsn_vanish ) );
    check_improve( ch, gsn_vanish, true, 2 );
}

void do_refuge( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_divine_refuge ) )
        return;
    if ( cooldown_refuses( ch, gsn_divine_refuge ) || hero_silenced( ch )
    ||   escape_refused( ch, gsn_divine_refuge, false ) || hero_cannot_pay( ch, REFUGE_MANA, 0 ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_divine_refuge].beats );
    if ( !ability_roll( ch, gsn_divine_refuge ) )
    {
        hero_pay( ch, REFUGE_MANA / 2, 0 );
        send_to_char( "Your prayer for refuge goes unanswered.\n\r", ch );
        check_improve( ch, gsn_divine_refuge, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_divine_refuge, REFUGE_MANA, 0 ) )
        return;
    hero_pay( ch, REFUGE_MANA, 0 );
    escape_warn( ch );
    hero_affect_init( &af, gsn_divine_refuge, ch->level );
    affect_to_char_rounds( ch, &af, shelter_rounds( REFUGE_ROUNDS ) );
    send_to_char( "{0DA divine light folds around you; nothing can touch you.{00\n\r", ch );
    act( "A divine light folds around $n.", ch, NULL, NULL, TO_ROOM );
    escape_finish( ch, shelter_rounds( REFUGE_ROUNDS ) );
    cooldown_start( ch, gsn_divine_refuge, ability_cooldown_seconds( gsn_divine_refuge ) );
    check_improve( ch, gsn_divine_refuge, true, 2 );
}

void do_feign( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *rch;
    char why[] = "its prey played dead";

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_feign_death ) )
        return;
    if ( cooldown_refuses( ch, gsn_feign_death ) || escape_refused( ch, gsn_feign_death, false )
    ||   hero_cannot_pay( ch, 0, FEIGN_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_feign_death].beats );
    if ( !ability_roll( ch, gsn_feign_death ) )
    {
        hero_pay( ch, 0, FEIGN_MOVE / 2 );
        send_to_char( "You fall down, but nobody believes it.\n\r", ch );
        check_improve( ch, gsn_feign_death, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_feign_death, 0, FEIGN_MOVE ) )
        return;
    hero_pay( ch, 0, FEIGN_MOVE );
    escape_warn( ch );
    /* Its foes lose interest: no grudge, no hunt. */
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( IS_NPC(rch) && in_fight_with( ch, rch ) )
        {
            remove_hate( rch, ch );
            if ( rch->hunting == ch )
                do_stop_hunting( rch, why );
        }
    send_to_char( "{0CYou drop as if dead, and your foes lose interest.{00\n\r", ch );
    act( "$n drops to the ground, apparently dead.", ch, NULL, NULL, TO_ROOM );
    escape_finish( ch, 0 );
    cooldown_start( ch, gsn_feign_death, ability_cooldown_seconds( gsn_feign_death ) );
    check_improve( ch, gsn_feign_death, true, 2 );
}

/* An undead servant of ch's here, able to fight. */
static CHAR_DATA *soul_servant( CHAR_DATA *ch )
{
    CHAR_DATA *rch;

    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( IS_NPC(rch) && rch->master == ch && IS_AFFECTED( rch, AFF_CHARM )
        &&   rch->pIndexData != NULL && rch->pIndexData->vnum == MOB_VNUM_ANIMATE
        &&   rch->position > POS_STUNNED )
            return rch;
    return NULL;
}

void do_soulexchange( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *servant, *rch, *rch_next, *first = NULL;
    int n = 0;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_soul_exchange ) )
        return;
    if ( cooldown_refuses( ch, gsn_soul_exchange ) || hero_silenced( ch )
    ||   escape_refused( ch, gsn_soul_exchange, false ) )
        return;
    if ( ( servant = soul_servant( ch ) ) == NULL )
    {
        send_to_char( "You have no undead servant here to take your place.\n\r", ch );
        return;
    }
    if ( hero_cannot_pay( ch, SOUL_MANA, 0 ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_soul_exchange].beats );
    if ( !ability_roll( ch, gsn_soul_exchange ) )
    {
        hero_pay( ch, SOUL_MANA / 2, 0 );
        act( "Your soul slips back before it can trade places with $N.", ch, NULL, servant, TO_CHAR );
        check_improve( ch, gsn_soul_exchange, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_soul_exchange, SOUL_MANA, 0 ) )
        return;
    hero_pay( ch, SOUL_MANA, 0 );
    escape_warn( ch );
    escape_mark_players( ch );
    /* The mobiles turn on the servant -- every one of them: a list of 32
       left the 33rd still on the caster (review, 2026-12-02) -- and a
       player (or a player's pet) is let go of and chooses their own foe.
       Turning a mobile kills nobody and moves nobody (set_fighting only
       names the foe), so the room's list is walked as it stands; its next
       is read first all the same. */
    for ( rch = ch->in_room->people; rch != NULL; rch = rch_next )
    {
        rch_next = rch->next_in_room;
        if ( !IS_NPC(rch) || players_side( ch, rch ) || rch == servant || rch->fighting != ch )
            continue;
        stop_fighting( rch, false );
        set_fighting( rch, servant );
        if ( first == NULL )
            first = rch;
        n++;
    }
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( rch->fighting == ch && players_side( ch, rch ) )
            stop_fighting( rch, false );
    if ( servant->fighting == NULL && ( n > 0 || ( ch->fighting != NULL && IS_NPC(ch->fighting)
                                                   && !players_side( ch, ch->fighting ) ) ) )
        set_fighting( servant, n > 0 ? first : ch->fighting );
    stop_fighting( ch, false );
    grace_give( ch, ESCAPE_GRACE_ROUNDS );
    act( "{0CYour soul trades places with $N's, and $E takes up your fight.{00", ch, NULL, servant, TO_CHAR );
    act( "$n steps back, and $N takes up $s fight.", ch, NULL, servant, TO_ROOM );
    send_to_char( "For a moment no aggressive monster will attack you: move on or RECALL.\n\r", ch );
    cooldown_start( ch, gsn_soul_exchange, ability_cooldown_seconds( gsn_soul_exchange ) );
    check_improve( ch, gsn_soul_exchange, true, 2 );
}

/* A mobile a roar may cow: fighting ch, not ch's target, not Hyrule's,
   not the treasure goblin, not another player's pet or charmie. */
static bool roar_cows( CHAR_DATA *ch, CHAR_DATA *vch )
{
    return IS_NPC(vch) && vch->fighting == ch && vch != ch->fighting
        && !hyrule_native( vch ) && !is_treasure_goblin( vch )
        && !( vch->master != NULL && !IS_NPC(vch->master) && vch->master != ch );
}

/* A player, or a player's pet or servant, a roar may peel off: fighting
   ch, not ch's own target. Only on the escape's PvP roll. */
static bool roar_peels( CHAR_DATA *ch, CHAR_DATA *vch )
{
    return vch->fighting == ch && vch != ch->fighting && players_side( ch, vch );
}

void do_roar( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *cowed[FOES_MAX];
    CHAR_DATA *peeled[FOES_MAX];
    CHAR_DATA *vch;
    int n = 0, np = 0, i;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_intimidating_roar ) )
        return;
    if ( cooldown_refuses( ch, gsn_intimidating_roar )
    ||   escape_duel_arena_refuses( ch, gsn_intimidating_roar ) || not_fighting( ch ) )
        return;
    for ( vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room )
    {
        if ( n < FOES_MAX && roar_cows( ch, vch ) )
            cowed[n++] = vch;
        else if ( np < FOES_MAX && roar_peels( ch, vch ) )
            peeled[np++] = vch;
    }
    if ( n == 0 && np == 0 )
    {
        act( "Only $N is fighting you; there is nothing to cow.", ch, NULL, ch->fighting, TO_CHAR );
        return;
    }
    if ( hero_cannot_pay( ch, 0, ROAR_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_intimidating_roar].beats );
    if ( !ability_roll( ch, gsn_intimidating_roar ) )
    {
        hero_pay( ch, 0, ROAR_MOVE / 2 );
        send_to_char( "Your roar cracks into a cough.\n\r", ch );
        check_improve( ch, gsn_intimidating_roar, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_intimidating_roar, 0, ROAR_MOVE ) )
        return;
    hero_pay( ch, 0, ROAR_MOVE );
    send_to_char( "{0DYou loose an intimidating roar!{00\n\r", ch );
    act( "$n looses an intimidating roar!", ch, NULL, NULL, TO_ROOM );
    /* The players it peels off keep their after-battle wait, and may
       come straight back: no grace from them. */
    for ( i = 0; i < np; i++ )
    {
        vch = peeled[i];
        pvp_mark( ch );
        pvp_mark( IS_NPC(vch) ? vch->master : vch );
        stop_fighting( vch, false );
        act( "$N falls back before your roar.", ch, NULL, vch, TO_CHAR );
        act( "You fall back before $n's roar.", ch, NULL, vch, TO_VICT );
        act( "$N falls back before $n's roar.", ch, NULL, vch, TO_NOTVICT );
    }
    for ( i = 0; i < n; i++ )
    {
        AFFECT_DATA af;

        vch = cowed[i];
        escape_warn_one( ch, vch );
        stop_fighting( vch, false );
        /* Two rounds cowering, then the grace's two: it starts no fight
           of its own meanwhile (aggr_update, check_assist, hunting). */
        affect_strip( vch, gsn_cowering );
        hero_affect_init( &af, gsn_cowering, ch->level );
        affect_to_char_rounds( vch, &af, COWER_ROUNDS + ESCAPE_GRACE_ROUNDS );
        act( "$N breaks off and cowers before you.", ch, NULL, vch, TO_CHAR );
        act( "$N breaks off and cowers before $n.", ch, NULL, vch, TO_NOTVICT );
    }
    cooldown_start( ch, gsn_intimidating_roar, ability_cooldown_seconds( gsn_intimidating_roar ) );
    check_improve( ch, gsn_intimidating_roar, true, 2 );
}


/* ------------------------------------------------------------------ */
/* The powers                                                          */
/* ------------------------------------------------------------------ */

void do_laststand( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;
    long long more;
    char buf[MAX_INPUT_LENGTH];

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_last_stand ) )
        return;
    if ( cooldown_refuses( ch, gsn_last_stand )
    ||   escape_duel_arena_refuses( ch, gsn_last_stand )
    ||   already( ch, gsn_last_stand, "You are already making your last stand.\n\r" )
    ||   hero_cannot_pay( ch, 0, LAST_STAND_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_last_stand].beats );
    if ( !ability_roll( ch, gsn_last_stand ) )
    {
        hero_pay( ch, 0, LAST_STAND_MOVE / 2 );
        send_to_char( "You set your feet, but your nerve fails you.\n\r", ch );
        check_improve( ch, gsn_last_stand, false, 2 );
        return;
    }
    if ( escape_falters( ch, gsn_last_stand, 0, LAST_STAND_MOVE ) )
        return;
    hero_pay( ch, 0, LAST_STAND_MOVE );
    more = (long long) UMAX( 1, ch->max_hit ) * LAST_STAND_PCT / 100;
    more = URANGE( 1, more, 1000000 );
    hero_affect_init( &af, gsn_last_stand, ch->level );
    af.location = APPLY_HIT;
    af.modifier = (int) more;
    affect_to_char_rounds( ch, &af, LAST_STAND_ROUNDS );
    ch->hit = (int) UMIN( (long long) ch->max_hit, (long long) ch->hit + more );
    update_pos( ch );
    snprintf( buf, sizeof(buf), "{0DYou make your last stand!{00 (+%d hit points)\n\r", (int) more );
    send_to_char( buf, ch );
    act( "$n makes a last stand!", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_last_stand, ability_cooldown_seconds( gsn_last_stand ) );
    check_improve( ch, gsn_last_stand, true, 2 );
}

void do_spellsurge( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_spellsurge ) )
        return;
    if ( cooldown_refuses( ch, gsn_spellsurge ) || hero_silenced( ch )
    ||   already( ch, gsn_spellsurge, "Power already surges through you.\n\r" ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_spellsurge].beats );
    if ( !ability_roll( ch, gsn_spellsurge ) )
    {
        send_to_char( "The power flickers and will not surge.\n\r", ch );
        check_improve( ch, gsn_spellsurge, false, 2 );
        return;
    }
    hero_affect_init( &af, gsn_spellsurge, ch->level );
    affect_to_char_rounds( ch, &af, SPELLSURGE_ROUNDS );
    send_to_char( "{0CPower surges through you: your spells strike harder and cost half.{00\n\r", ch );
    act( "Raw power crackles around $n.", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_spellsurge, ability_cooldown_seconds( gsn_spellsurge ) );
    check_improve( ch, gsn_spellsurge, true, 2 );
}

void do_hymn( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_hymn_of_renewal ) )
        return;
    if ( cooldown_refuses( ch, gsn_hymn_of_renewal ) || hero_silenced( ch )
    ||   already( ch, gsn_hymn_of_renewal, "You are already singing the hymn.\n\r" )
    ||   hero_cannot_pay( ch, HYMN_MANA, 0 ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_hymn_of_renewal].beats );
    if ( !ability_roll( ch, gsn_hymn_of_renewal ) )
    {
        hero_pay( ch, HYMN_MANA / 2, 0 );
        send_to_char( "Your voice falters on the first note.\n\r", ch );
        check_improve( ch, gsn_hymn_of_renewal, false, 2 );
        return;
    }
    hero_pay( ch, HYMN_MANA, 0 );
    hero_affect_init( &af, gsn_hymn_of_renewal, ch->level );
    af.modifier = UMAX( 1, ch->level );
    affect_to_char_rounds( ch, &af, HYMN_ROUNDS );
    send_to_char( "{0DYou begin the hymn of renewal.{00\n\r", ch );
    act( "$n begins to sing a hymn of renewal.", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_hymn_of_renewal, ability_cooldown_seconds( gsn_hymn_of_renewal ) );
    check_improve( ch, gsn_hymn_of_renewal, true, 2 );
}

void do_shadowdance( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_shadow_dance ) )
        return;
    /* A dance in a fight: outside one it lifted BACKSTAB's "hurt and
       suspicious" rule for the opening stab (review, 2026-12-01). */
    if ( cooldown_refuses( ch, gsn_shadow_dance ) || not_fighting( ch )
    ||   already( ch, gsn_shadow_dance, "You are already dancing in the shadows.\n\r" )
    ||   hero_cannot_pay( ch, 0, SHADOW_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_shadow_dance].beats );
    if ( !ability_roll( ch, gsn_shadow_dance ) )
    {
        hero_pay( ch, 0, SHADOW_MOVE / 2 );
        send_to_char( "You stumble out of step.\n\r", ch );
        check_improve( ch, gsn_shadow_dance, false, 2 );
        return;
    }
    hero_pay( ch, 0, SHADOW_MOVE );
    hero_affect_init( &af, gsn_shadow_dance, ch->level );
    affect_to_char_rounds( ch, &af, SHADOW_DANCE_ROUNDS );
    send_to_char( "{0CYou begin a dance among the shadows: BACKSTAB works mid-fight.{00\n\r", ch );
    act( "$n flickers between the shadows.", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_shadow_dance, ability_cooldown_seconds( gsn_shadow_dance ) );
    check_improve( ch, gsn_shadow_dance, true, 2 );
}

void do_bladestorm( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_bladestorm ) )
        return;
    if ( cooldown_refuses( ch, gsn_bladestorm ) || not_fighting( ch )
    ||   already( ch, gsn_bladestorm, "Your bladestorm is already whirling.\n\r" ) )
        return;
    if ( !wields_a_weapon( ch ) )
    {
        send_to_char( "You need a weapon for a bladestorm.\n\r", ch );
        return;
    }
    if ( hero_cannot_pay( ch, 0, BLADESTORM_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_bladestorm].beats );
    if ( !ability_roll( ch, gsn_bladestorm ) )
    {
        hero_pay( ch, 0, BLADESTORM_MOVE / 2 );
        send_to_char( "You spin, lose your footing, and stop.\n\r", ch );
        check_improve( ch, gsn_bladestorm, false, 2 );
        return;
    }
    hero_pay( ch, 0, BLADESTORM_MOVE );
    hero_affect_init( &af, gsn_bladestorm, ch->level );
    affect_to_char_rounds( ch, &af, BLADESTORM_ROUNDS );
    send_to_char( "{0DYou become a storm of blades!{00\n\r", ch );
    act( "$n becomes a whirling storm of blades!", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_bladestorm, ability_cooldown_seconds( gsn_bladestorm ) );
    check_improve( ch, gsn_bladestorm, true, 2 );
}

void do_karma( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_touch_of_karma ) )
        return;
    if ( cooldown_refuses( ch, gsn_touch_of_karma )
    ||   already( ch, gsn_touch_of_karma, "Karma already watches over you.\n\r" )
    ||   hero_cannot_pay( ch, KARMA_MANA, 0 ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_touch_of_karma].beats );
    if ( !ability_roll( ch, gsn_touch_of_karma ) )
    {
        hero_pay( ch, KARMA_MANA / 2, 0 );
        send_to_char( "Your focus slips; karma does not answer.\n\r", ch );
        check_improve( ch, gsn_touch_of_karma, false, 2 );
        return;
    }
    hero_pay( ch, KARMA_MANA, 0 );
    hero_affect_init( &af, gsn_touch_of_karma, ch->level );
    af.modifier = karma_round_cap( ch->level );
    affect_to_char_rounds( ch, &af, KARMA_ROUNDS );
    send_to_char( "{0CKarma settles over you: what strikes you is struck back.{00\n\r", ch );
    act( "A stillness settles over $n.", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_touch_of_karma, ability_cooldown_seconds( gsn_touch_of_karma ) );
    check_improve( ch, gsn_touch_of_karma, true, 2 );
}

void do_sevenstrike( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *targets[SEVEN_SIDED_MAX];
    int n;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_seven_sided_strike ) )
        return;
    if ( cooldown_refuses( ch, gsn_seven_sided_strike ) || not_fighting( ch ) )
        return;
    if ( ( n = sweep_targets( ch, targets, SEVEN_SIDED_MAX ) ) == 0 )
    {
        send_to_char( "Nothing here is fighting you or your group.\n\r", ch );
        return;
    }
    if ( hero_cannot_pay( ch, 0, SEVEN_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_seven_sided_strike].beats );
    if ( !ability_roll( ch, gsn_seven_sided_strike ) )
    {
        hero_pay( ch, 0, SEVEN_MOVE / 2 );
        send_to_char( "You blur forward, and lose the line of your strikes.\n\r", ch );
        check_improve( ch, gsn_seven_sided_strike, false, 2 );
        return;
    }
    hero_pay( ch, 0, SEVEN_MOVE );
    send_to_char( "{0DYou blur from foe to foe in a seven-sided strike!{00\n\r", ch );
    act( "$n blurs from foe to foe!", ch, NULL, NULL, TO_ROOM );
    cooldown_start( ch, gsn_seven_sided_strike, ability_cooldown_seconds( gsn_seven_sided_strike ) );
    check_improve( ch, gsn_seven_sided_strike, true, 2 );
    strike_each( ch, targets, n );
}

/* One skeletal warrior, bound to ch for a few rounds. */
static CHAR_DATA *army_raise_one( CHAR_DATA *ch )
{
    MOB_INDEX_DATA *idx = get_mob_index( MOB_VNUM_ANIMATE );
    CHAR_DATA *skel;
    AFFECT_DATA af;
    char buf[MAX_STRING_LENGTH];
    int level;

    if ( idx == NULL || ( skel = create_mobile( idx ) ) == NULL )
        return NULL;
    char_to_room( skel, ch->in_room );
    level = URANGE( 1, ch->level * 2 / 3, ch->level );
    skel->level = sh_int_clamp( level );
    skel->max_hit = UMAX( 1, level * 30 );
    skel->hit = skel->max_hit;
    skel->armor[AC_PIERCE] = sh_int_clamp( 100 - level * 2 );
    skel->armor[AC_BASH]   = skel->armor[AC_PIERCE];
    skel->armor[AC_SLASH]  = skel->armor[AC_PIERCE];
    skel->armor[AC_EXOTIC] = skel->armor[AC_PIERCE];
    skel->hitroll = sh_int_clamp( level / 3 );
    skel->damroll = sh_int_clamp( level / 3 );
    skel->damage[DICE_NUMBER] = sh_int_clamp( 2 + level / 8 );
    skel->damage[DICE_TYPE]   = sh_int_clamp( 4 + level / 6 );
    free_string( skel->name );
    skel->name = str_dup( "skeletal warrior" );
    free_string( skel->short_descr );
    skel->short_descr = str_dup( "a skeletal warrior" );
    snprintf( buf, sizeof(buf), "A skeletal warrior is here, fighting for %s.\n\r", ch->name );
    free_string( skel->long_descr );
    skel->long_descr = str_dup( buf );
    add_follower( skel, ch );
    SET_CHAR_REF( skel, leader, ch );
    hero_affect_init( &af, skill_lookup( "charm person" ), ch->level );
    af.duration  = 1;
    af.bitvector = AFF_CHARM;
    affect_to_char( skel, &af );
    hero_affect_init( &af, gsn_army_of_the_dead, ch->level );
    affect_to_char_rounds( skel, &af, ARMY_ROUNDS );
    return skel;
}

void do_army( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *foe, *skel;
    int i, raised = 0;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_army_of_the_dead ) )
        return;
    if ( cooldown_refuses( ch, gsn_army_of_the_dead ) || hero_silenced( ch ) || not_fighting( ch )
    ||   hero_cannot_pay( ch, ARMY_MANA, 0 ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_army_of_the_dead].beats );
    if ( !ability_roll( ch, gsn_army_of_the_dead ) )
    {
        hero_pay( ch, ARMY_MANA / 2, 0 );
        send_to_char( "The dead stir, and lie still again.\n\r", ch );
        check_improve( ch, gsn_army_of_the_dead, false, 2 );
        return;
    }
    hero_pay( ch, ARMY_MANA, 0 );
    foe = ch->fighting;
    send_to_char( "{0DYou call up an army of the dead!{00\n\r", ch );
    act( "$n calls up an army of the dead!", ch, NULL, NULL, TO_ROOM );
    for ( i = 0; i < ARMY_SIZE; i++ )
    {
        if ( ( skel = army_raise_one( ch ) ) == NULL )
            break;
        raised++;
        act( "$n claws its way out of the ground.", skel, NULL, NULL, TO_ROOM );
        /* A mobile foe at once; a player only as ch's assist would. */
        if ( foe != NULL && IS_NPC(foe) && foe->in_room == ch->in_room )
            set_fighting( skel, foe );
    }
    cooldown_start( ch, gsn_army_of_the_dead, ability_cooldown_seconds( gsn_army_of_the_dead ) );
    check_improve( ch, gsn_army_of_the_dead, raised > 0, 2 );
}

void do_heroism( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *gch;
    int lifted = 0, ready = 0;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_heroism ) )
        return;
    if ( cooldown_refuses( ch, gsn_heroism ) )
        return;
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
        if ( is_same_group( gch, ch ) && !is_affected( gch, gsn_heroism_spent ) )
            ready++;
    if ( ready == 0 )
    {
        send_to_char( "You and your group here are still spent from your last heroism.\n\r", ch );
        return;
    }
    if ( hero_cannot_pay( ch, 0, HEROISM_MOVE ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_heroism].beats );
    if ( !ability_roll( ch, gsn_heroism ) )
    {
        hero_pay( ch, 0, HEROISM_MOVE / 2 );
        send_to_char( "Your call to arms rings hollow.\n\r", ch );
        check_improve( ch, gsn_heroism, false, 2 );
        return;
    }
    hero_pay( ch, 0, HEROISM_MOVE );
    send_to_char( "{0DYou call your companions to heroism!{00\n\r", ch );
    act( "$n calls $s companions to heroism!", ch, NULL, NULL, TO_ROOM );
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
        AFFECT_DATA af;

        if ( !is_same_group( gch, ch ) )
            continue;
        if ( is_affected( gch, gsn_heroism_spent ) )
        {
            send_to_char( "You are still spent from your last heroism; it does nothing for you.\n\r", gch );
            continue;
        }
        affect_strip( gch, gsn_heroism );
        hero_affect_init( &af, gsn_heroism, ch->level );
        af.bitvector = AFF_HASTE;
        affect_to_char_rounds( gch, &af, HEROISM_ROUNDS );
        /* Spent for ten minutes from now: heroism does nothing to them
           again until it goes. */
        hero_affect_init( &af, gsn_heroism_spent, ch->level );
        af.duration = HEROISM_SPENT_TICKS;
        affect_to_char( gch, &af );
        send_to_char( "Heroism fills you: you move faster and strike harder!\n\r", gch );
        lifted++;
    }
    cooldown_start( ch, gsn_heroism, ability_cooldown_seconds( gsn_heroism ) );
    check_improve( ch, gsn_heroism, lifted > 0, 2 );
}
