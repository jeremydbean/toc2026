/***************************************************************************
 * abilities_round.c -- the new abilities, phase 1 (owner, 2026-12-01).
 *
 * Fifteen skills and spells (HELP NEW ABILITIES) and the machinery they
 * stand on, which phases 2 and 3 build on as well:
 *
 *  - Round effects: an affect that lasts N combat rounds rather than
 *    ticks. AFFECT_DATA's `rounds` counts them; affect_to_char_rounds() is
 *    the only way to set it. violence_update() calls round_effects_update()
 *    once a round for every character in a fight, which counts each down
 *    and ends it at 0. Out of a fight nothing counts rounds: the affect's
 *    ordinary tick duration takes over (char_update skips a round affect
 *    only while its bearer is fighting), so one with duration 0 ends at
 *    the next tick. Never saved.
 *  - Silence: is_silenced() refuses CAST and every mobile spell and breath
 *    routine (spec_cast_*, spec_breath_*). Throat Jab's, as a round effect
 *    of the affect-only skill "silence".
 *  - Cooldowns: pcdata->cooldown holds a skill and the wall-clock time it
 *    is ready, saved as `Cool <time> '<skill>'`, so a wait survives
 *    logging out; AFFECTS and COOLDOWNS show them.
 *  - The launch grant is in abilities.c (abilities_launch_login), beside
 *    the GAIN rules it reuses.
 *
 * Mobiles never use these abilities: every command here refuses an NPC.
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <time.h>
#include "merc.h"
#include "interp.h"
#include "magic.h"

/* Declared in fight.c only. */
void    set_fighting    ( CHAR_DATA *ch, CHAR_DATA *victim );
void    check_killer    ( CHAR_DATA *ch, CHAR_DATA *victim );

#define RENEWAL_ROUNDS      8
#define HAMSTRING_ROUNDS    3
static int hamstring_rounds( void );
#define BULWARK_ROUNDS      4
#define TUMBLE_ROUNDS       3
#define SWEEP_MOVE         30
#define STILL_MIND_MANA    40
#define WAR_CRY_TICKS       3
#define TUMBLE_DODGE_BASE  30       /* dodge chance a tumble adds, plus skill/5 */
#define CORPSE_BURST_MAX   32       /* foes one burst can reach */

/* How long each ability with a cooldown waits, in seconds. */
static const struct
{
    sh_int *pgsn;
    int     seconds;
} ability_cooldowns[] =
{
    { &gsn_bulwark,         90 },
    { &gsn_tumble,          60 },
    { &gsn_war_cry,        600 },
    { &gsn_guardian_angel, 900 },
    { &gsn_still_mind,     120 },
    /* Stage 3a (abilities_hero.c): each escape once in ten minutes. */
    { &gsn_frozen_tomb,        600 },
    { &gsn_vanish,             600 },
    { &gsn_divine_refuge,      600 },
    { &gsn_feign_death,        600 },
    { &gsn_soul_exchange,      600 },
    { &gsn_intimidating_roar,  600 },
    { &gsn_last_stand,         600 },
    { &gsn_spellsurge,        1200 },
    { &gsn_hymn_of_renewal,    300 },
    { &gsn_shadow_dance,       300 },
    { &gsn_bladestorm,         300 },
    { &gsn_touch_of_karma,     300 },
    { &gsn_seven_sided_strike, 120 },
    { &gsn_army_of_the_dead,   600 },
    { &gsn_heroism,            600 },
    /* Stage 3b (abilities_trick.c): a lure every so often, so a room is
       not pulled one by one; a disguise once in five minutes; and the
       prank items' own short wait. */
    { &gsn_lure,                15 },
    { &gsn_disguise,           300 },
    { &gsn_prank,               30 },
    /* Stage 4 (abilities_mind.c): the fifth remort's capstone, once in
       thirty minutes. */
    { &gsn_ascendance,        1800 },
    { NULL,                  0 }
};

/* Every ability above can be waiting at once without one being forgiven
   (cooldown_set_ready drops a wait that finds no slot). */
_Static_assert( MAX_COOLDOWNS >= sizeof( ability_cooldowns ) / sizeof( ability_cooldowns[0] ) - 1,
                "MAX_COOLDOWNS must hold every ability with a cooldown" );

int ability_cooldown_seconds( int sn )
{
    int i;

    for ( i = 0; ability_cooldowns[i].pgsn != NULL; i++ )
        if ( *ability_cooldowns[i].pgsn == sn )
            return ability_cooldowns[i].seconds;
    return 0;
}


/* ------------------------------------------------------------------ */
/* Round effects                                                       */
/* ------------------------------------------------------------------ */

void affect_to_char_rounds( CHAR_DATA *ch, AFFECT_DATA *paf, int rounds )
{
    AFFECT_DATA *before = ch->affected;

    affect_to_char( ch, paf );
    /* affect_to_char puts the new affect first, or refuses it. It now
       copies the level as well (review, Dec 4, 2026); set here still, so a
       round effect keeps its caster's whatever affect_to_char does
       (review, 2026-12-01). */
    if ( ch->affected != NULL && ch->affected != before )
    {
        ch->affected->rounds = sh_int_clamp( rounds < 1 ? 1 : rounds );
        ch->affected->level  = paf->level;
    }
}

/* char_update leaves a round affect alone while its bearer fights: the
   rounds are counting it. Stage 3a's run free, fighting or not
   (round_effects_pulse, abilities_hero.c), so the tick never ends them. */
bool round_affect_holds( CHAR_DATA *ch, const AFFECT_DATA *paf )
{
    return paf != NULL && paf->rounds > 0
        && ( ch->fighting != NULL || round_affect_free_running( paf ) );
}

static void renewal_mend( CHAR_DATA *ch, int base )
{
    int heal = UMAX( 1, base ) + dice( 1, 6 );
    char buf[MAX_INPUT_LENGTH];

    if ( ch->hit >= ch->max_hit )
        return;
    heal = UMIN( heal, ch->max_hit - ch->hit );
    ch->hit += heal;
    update_pos( ch );
    snprintf( buf, sizeof(buf), "Renewal mends your wounds (+%d).\n\r", heal );
    send_to_char( buf, ch );
}

/* Once a combat round, for a character in a fight (violence_update). */
void round_effects_update( CHAR_DATA *ch )
{
    AFFECT_DATA *paf, *paf_next;

    for ( paf = ch->affected; paf != NULL; paf = paf_next )
    {
        paf_next = paf->next;
        /* Stage 3a's count in round_effects_pulse, for everyone. */
        if ( paf->rounds <= 0 || round_affect_free_running( paf ) )
            continue;
        if ( paf->type == gsn_renewal )
            renewal_mend( ch, paf->modifier );
        paf->rounds = sh_int_clamp( paf->rounds - 1 );
        if ( paf->rounds > 0 )
            continue;
        if ( ( paf_next == NULL || paf_next->type != paf->type )
        &&   paf->type > 0 && paf->type < MAX_SKILL
        &&   skill_table[paf->type].msg_off != NULL
        &&   skill_table[paf->type].msg_off[0] != '!' )
        {
            send_to_char( skill_table[paf->type].msg_off, ch );
            send_to_char( "\n\r", ch );
        }
        affect_remove( ch, paf );
    }
}

/* Once a tick, before the affects count down (char_update): renewal goes
   on mending out of a fight. */
void round_effects_tick( CHAR_DATA *ch )
{
    AFFECT_DATA *paf;

    if ( ch->fighting != NULL )
        return;
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == gsn_renewal )
        {
            renewal_mend( ch, paf->modifier );
            return;
        }
}

bool is_silenced( CHAR_DATA *ch )
{
    return ch != NULL && is_affected( ch, gsn_silence );
}

/* Held only by a hamstring that is still on them: a bare AFF2_HOLD left
   by an old save is no hold (review, 2026-12-01). */
bool is_held( CHAR_DATA *ch )
{
    return ch != NULL && IS_AFFECTED2( ch, AFF2_HOLD ) && is_affected( ch, gsn_hamstring );
}

/* At a load (players and pets): a round affect is never saved, so a hold
   read from a file has no hamstring under it. Files written before the
   save left such bits out (affect_bits_for_save, handler.c) kept it, and
   the character never fled or wimpied again. */
void hold_repair_at_load( CHAR_DATA *ch )
{
    if ( ch == NULL || !IS_AFFECTED2( ch, AFF2_HOLD ) || is_affected( ch, gsn_hamstring ) )
        return;
    REMOVE_BIT( ch->affected_by2, AFF2_HOLD );
    if ( !IS_NPC(ch) && ( ch->desc == NULL || ch->desc->connected != CON_GET_NAME ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                  "Load: %s had a hold with no hamstring; cleared.", ch->name );
        log_string( log_buf );
    }
}


/* ------------------------------------------------------------------ */
/* Cooldowns                                                           */
/* ------------------------------------------------------------------ */

/*
 * A ready time held to what the ability's own cooldown allows: never past
 * now plus its length, and 0 (none) for an ability with no cooldown. A
 * file's `Cool` and a clock set back are read through this, so no wait
 * outlasts its ability and the seconds left always fit an int.
 */
time_t cooldown_ready_clamped( int sn, time_t ready )
{
    int length = ability_cooldown_seconds( sn );

    if ( length <= 0 || ready <= current_time )
        return 0;
    if ( ready - current_time > (time_t) length )
        return current_time + length;
    return ready;
}

/* Seconds left in a slot, 0 to the ability's length. */
static int cooldown_slot_left( CHAR_DATA *ch, int i )
{
    time_t ready = cooldown_ready_clamped( ch->pcdata->cooldown[i].sn,
                                           ch->pcdata->cooldown[i].ready );

    return ready > current_time ? (int) ( ready - current_time ) : 0;
}

int cooldown_left( CHAR_DATA *ch, int sn )
{
    int i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    for ( i = 0; i < MAX_COOLDOWNS; i++ )
        if ( ch->pcdata->cooldown[i].ready > current_time
        &&   ch->pcdata->cooldown[i].sn == sn )
            return cooldown_slot_left( ch, i );
    return 0;
}

void cooldown_set_ready( CHAR_DATA *ch, int sn, time_t ready )
{
    int i, slot = -1;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || sn <= 0 || sn >= MAX_SKILL )
        return;
    for ( i = 0; i < MAX_COOLDOWNS; i++ )
        if ( ch->pcdata->cooldown[i].ready != 0 && ch->pcdata->cooldown[i].sn == sn )
        {
            slot = i;
            break;
        }
    if ( slot < 0 )
        for ( i = 0; i < MAX_COOLDOWNS; i++ )
            if ( ch->pcdata->cooldown[i].ready <= current_time )
            {
                slot = i;
                break;
            }
    if ( slot < 0 )
        return;     /* more waits than slots: the newest is forgiven */
    ch->pcdata->cooldown[slot].sn = (sh_int) sn;
    ch->pcdata->cooldown[slot].ready = cooldown_ready_clamped( sn, ready );
}

void cooldown_start( CHAR_DATA *ch, int sn, int seconds )
{
    if ( seconds > 0 )
        cooldown_set_ready( ch, sn, current_time + seconds );
}

/* "1m 40s", "45s": plain minutes and seconds. */
static void cooldown_words( int seconds, char *buf, size_t size )
{
    if ( seconds >= 60 )
        snprintf( buf, size, "%dm %02ds", seconds / 60, seconds % 60 );
    else
        snprintf( buf, size, "%ds", seconds );
}

bool cooldown_refuses( CHAR_DATA *ch, int sn )
{
    char when[48];
    char buf[MAX_STRING_LENGTH];
    int left = cooldown_left( ch, sn );

    if ( left <= 0 )
        return false;
    cooldown_words( left, when, sizeof(when) );
    snprintf( buf, sizeof(buf), "You can use %s again in %s.\n\r",
              skill_table[sn].name, when );
    send_to_char( buf, ch );
    return true;
}

void cooldowns_show( CHAR_DATA *ch, bool heading )
{
    char buf[MAX_STRING_LENGTH];
    char when[48];
    char title[MAX_INPUT_LENGTH];
    bool any = false;
    int i;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    for ( i = 0; i < MAX_COOLDOWNS; i++ )
    {
        int sn = ch->pcdata->cooldown[i].sn;

        if ( ch->pcdata->cooldown[i].ready <= current_time
        ||   sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL
        ||   cooldown_slot_left( ch, i ) <= 0 )
            continue;
        if ( !any )
            send_to_char( heading ? "Cooling down:\n\r" : "\n\rCooling down:\n\r", ch );
        any = true;
        cooldown_words( cooldown_slot_left( ch, i ), when, sizeof(when) );
        ability_title( sn, title, sizeof(title) );
        snprintf( buf, sizeof(buf), "  %-18s ready in %s\n\r", title, when );
        send_to_char( buf, ch );
    }
    if ( !any && heading )
        send_to_char( "No abilities are cooling down.\n\r", ch );
}

void do_cooldowns( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    if ( IS_NPC(ch) )
        return;
    cooldowns_show( ch, true );
}


/* ------------------------------------------------------------------ */
/* Rules the abilities share                                           */
/* ------------------------------------------------------------------ */

/* Behind a bulwark, no offensive skill: the commands that attack with a
   skill rather than a swing of the round. */
bool bulwark_refuses( CHAR_DATA *ch, DO_FUN *fun )
{
    static DO_FUN *const offensive[] =
    {
        do_bash,         do_dirt,         do_trip,          do_kick,
        do_disarm,       do_backstab,     do_smite,         do_berserk,
        do_steel_fist,   do_crane_dance,  do_nerve_damage,  do_blinding_fists,
        do_fists_of_fury, do_stunning_blow, do_shoot,       do_hamstring,
        do_sweep,        do_headsman,     do_circle,        do_jab,
        do_despair,
        NULL
    };
    int i;

    if ( ch == NULL || fun == NULL || !is_affected( ch, gsn_bulwark ) )
        return false;
    for ( i = 0; offensive[i] != NULL; i++ )
        if ( offensive[i] == fun )
        {
            send_to_char( "You are braced behind your shield.  BULWARK lowers it.\n\r", ch );
            return true;
        }
    return false;
}

/* A bulwark wards only while a shield is still held. */
static bool bulwark_braced( CHAR_DATA *ch )
{
    OBJ_DATA *shield;

    if ( !is_affected( ch, gsn_bulwark ) )
        return false;
    shield = get_eq_char( ch, WEAR_SHIELD );
    return shield != NULL && shield->item_type != ITEM_WEAPON;
}

/* Bulwark in the wards step (blow_before_armor): raw is the blow before
   the wards, warded what they let through. */
int ability_bulwark_ward( CHAR_DATA *victim, int raw, int warded )
{
    if ( victim == NULL || !bulwark_braced( victim ) )
        return warded;
    return blow_bulwark_cut( raw, warded );
}

bool tumble_dodge_bonus( CHAR_DATA *victim, int *chance )
{
    if ( victim == NULL || IS_NPC(victim) || !is_affected( victim, gsn_tumble ) )
        return false;
    *chance += TUMBLE_DODGE_BASE + get_skill( victim, gsn_tumble ) / 5;
    return true;
}

static AFFECT_DATA *affect_of( CHAR_DATA *ch, int sn )
{
    AFFECT_DATA *paf;

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == sn )
            return paf;
    return NULL;
}

/* A mana ward with under 2 mana behind it (one hit point's worth) holds
   nothing: it collapses, whether a blow drained it or it was raised dry. */
static void mana_ward_dry( CHAR_DATA *victim )
{
    if ( victim->mana < 2 && is_affected( victim, gsn_mana_ward ) )
    {
        affect_strip( victim, gsn_mana_ward );
        send_to_char( "Your mana ward collapses as your mana runs dry.\n\r", victim );
    }
}

/*
 * CHAR_SET (merc.h): a growable list of characters, so an area power or a
 * round's walk reaches everyone it should however crowded the room (Soul
 * Exchange, Psychic Scream and Psionic Storm had lists of 32). Doubles as
 * it fills; false when memory runs out (a bug line), and the caller acts
 * on what it has.
 */
bool char_set_add( CHAR_SET *set, CHAR_DATA *ch )
{
    if ( set == NULL || ch == NULL )
        return false;
    if ( set->count >= set->cap )
    {
        int cap = set->cap > 0 ? set->cap * 2 : 32;
        CHAR_DATA **list;

        if ( set->cap > INT_MAX / 2 )
            return false;
        list = realloc( set->list, (size_t) cap * sizeof(*list) );
        if ( list == NULL )
        {
            bug( "Char_set_add: out of memory at %d characters.", set->count );
            return false;
        }
        set->list = list;
        set->cap  = cap;
    }
    set->list[set->count++] = ch;
    return true;
}

void char_set_free( CHAR_SET *set )
{
    if ( set == NULL )
        return;
    free( set->list );
    set->list  = NULL;
    set->count = 0;
    set->cap   = 0;
}

/*
 * Aegis, then Mana Ward, take what they can of a landed blow of dam, never
 * past blow_absorb_room(): with the wards before them, at least
 * WARD_FLOOR_PCT of the unwarded blow always lands. Returns what lands.
 */
int ability_absorb( CHAR_DATA *victim, int dam, int ward_permille )
{
    AFFECT_DATA *paf;
    int room, taken = 0;

    if ( victim == NULL )
        return dam;
    mana_ward_dry( victim );
    if ( dam <= 0 )
        return dam;
    room = blow_absorb_room( dam, ward_permille );
    if ( room <= 0 )
        return dam;

    if ( ( paf = affect_of( victim, gsn_aegis ) ) != NULL && paf->modifier > 0 )
    {
        int a = UMIN( paf->modifier, room );

        paf->modifier -= a;
        taken += a;
        room -= a;
        if ( paf->modifier <= 0 )
        {
            /* Spent: the marker stays until the next tick, and no aegis
               can be raised over this target until it goes. */
            paf->modifier = 0;
            paf->duration = 0;
            send_to_char( "{0BYour aegis shatters!{00\n\r", victim );
            act( "$n's aegis shatters.", victim, NULL, NULL, TO_ROOM );
        }
        else
            send_to_char( "Your aegis absorbs the blow.\n\r", victim );
    }

    if ( room > 0 && victim->mana > 1 && is_affected( victim, gsn_mana_ward ) )
    {
        int want = UMIN( ( dam - taken ) / 2, room );

        if ( want * 2 > victim->mana )
            want = victim->mana / 2;
        if ( want > 0 )
        {
            victim->mana -= want * 2;
            taken += want;
        }
    }
    mana_ward_dry( victim );
    return dam - taken;
}

/* Who an angel may watch over: a player, or a player's pet or charmed
   follower -- never any other mobile, and never Hyrule's own. On Ganon it
   undid the Silver Arrow: he came back from the finishing SHOOT at a
   quarter of his health (review, 2026-12-01). */
static bool angel_may_watch( CHAR_DATA *victim )
{
    if ( !IS_NPC(victim) )
        return true;
    if ( hyrule_native( victim ) )
        return false;
    return victim->master != NULL && !IS_NPC(victim->master)
        && ( IS_AFFECTED( victim, AFF_CHARM ) || IS_SET( victim->act, ACT_PET ) );
}

/* A blow that would kill a character watched over leaves them at a
   quarter of their health instead, once (damage(), before the death). */
bool guardian_angel_save( CHAR_DATA *victim )
{
    if ( victim == NULL || victim->hit >= 1 || !is_affected( victim, gsn_guardian_angel )
    ||   !angel_may_watch( victim ) )
        return false;
    affect_strip( victim, gsn_guardian_angel );
    victim->hit = UMAX( 1, victim->max_hit / 4 );
    send_to_char( "{0DA guardian angel spreads its wings over you, and the killing blow "
                  "turns aside!{00\n\r", victim );
    act( "A shining angel spreads its wings over $n, and the killing blow turns aside!",
         victim, NULL, NULL, TO_ROOM );
    return true;
}

/* A skill's name as a title: "throat jab" -> "Throat Jab". */
void ability_title( int sn, char *buf, size_t size )
{
    size_t i;
    bool up = true;

    toc_strlcpy( buf, sn > 0 && sn < MAX_SKILL && skill_table[sn].name != NULL
                      ? skill_table[sn].name : "?", size );
    for ( i = 0; buf[i] != '\0'; i++ )
    {
        if ( up )
            buf[i] = UPPER( buf[i] );
        up = buf[i] == ' ';
    }
}

/* What a round-length affect does, and the ability it is named for:
   silence is Throat Jab's. */
static const char *round_affect_what( const AFFECT_DATA *paf, int *named_sn,
                                      char *buf, size_t size )
{
    *named_sn = paf->type;
    if ( paf->type == gsn_silence )
    {
        *named_sn = gsn_throat_jab;
        return "silenced";
    }
    if ( paf->type == gsn_hamstring )
        return "cannot flee, DEX -2";
    if ( paf->type == gsn_bulwark )
        return "40% less damage taken, no offensive skills";
    if ( paf->type == gsn_tumble )
        return "far harder to hit";
    if ( paf->type == gsn_renewal )
    {
        snprintf( buf, size, "mending %d+d6 a round", paf->modifier );
        return buf;
    }
    /* Stage 3a (abilities_hero.c). */
    if ( paf->type == gsn_escape_grace )
        return "aggressive foes hold off";
    if ( paf->type == gsn_frozen_tomb )
        return "sealed in ice, untouchable, cannot act";
    if ( paf->type == gsn_divine_refuge )
        return "untouchable, harming nobody";
    if ( paf->type == gsn_cowering )
        return "cowering, starts no fight";
    if ( paf->type == gsn_last_stand )
    {
        snprintf( buf, size, "max hp %+d", paf->modifier );
        return buf;
    }
    if ( paf->type == gsn_spellsurge )
        return "spells 30% stronger at half the mana";
    if ( paf->type == gsn_hymn_of_renewal )
        return "mending your group each round";
    if ( paf->type == gsn_shadow_dance )
        return "BACKSTAB works mid-fight";
    if ( paf->type == gsn_bladestorm )
        return "sweeping every round, no bash, trip or stun, no fleeing";
    if ( paf->type == gsn_touch_of_karma )
        return "half of each blow struck back";
    if ( paf->type == gsn_army_of_the_dead )
        return "crumbles when it ends";
    if ( paf->type == gsn_heroism )
        return "hasted, 10% more damage";
    /* Stage 3b (abilities_trick.c). */
    if ( paf->type == gsn_smoke_cloud )
    {
        snprintf( buf, size, "hit roll %+d, fleeing always finds a way out", paf->modifier );
        return buf;
    }
    if ( paf->type == gsn_sneezing )
        return "sneezing";
    if ( paf->type == gsn_ascendance )
        return "an extra attack each round, 25% more damage, no stun or lag";
    if ( paf->type == gsn_psychic_scream )
        return "panicking";
    if ( paf->type == gsn_dominate_mind )
        return "dominated";
    if ( paf->location != APPLY_NONE && paf->modifier != 0 )
    {
        snprintf( buf, size, "%s %+d", affect_loc_name( paf->location ), paf->modifier );
        return buf;
    }
    return "in effect";
}

/* AFFECTS' line for a round-length affect: "Throat Jab: silenced, 2 more
   rounds." with no line end. False for an ordinary affect. */
bool ability_round_line( const AFFECT_DATA *paf, char *buf, size_t size )
{
    char title[MAX_INPUT_LENGTH];
    char what_buf[MAX_INPUT_LENGTH];
    const char *what;
    int named;

    if ( paf == NULL || paf->rounds <= 0 )
        return false;
    what = round_affect_what( paf, &named, what_buf, sizeof(what_buf) );
    ability_title( named, title, sizeof(title) );
    snprintf( buf, size, "%s: %s, %d more round%s.", title, what,
              paf->rounds, paf->rounds == 1 ? "" : "s" );
    return true;
}

/* The tail of AFFECTS' ordinary line for the new abilities' own tick
   affects, after "Spell: 'aegis'"; false for the rest. */
bool ability_affect_describe( const AFFECT_DATA *paf, const char *dur_str,
                              char *buf, size_t size )
{
    if ( paf->type == gsn_aegis )
    {
        if ( paf->modifier > 0 )
            snprintf( buf, size, " absorbs %d more damage, for %s", paf->modifier, dur_str );
        else
            snprintf( buf, size, " is spent; another may be raised after the next hour" );
        return true;
    }
    if ( paf->type == gsn_mana_ward )
    {
        snprintf( buf, size, " takes half of each blow from your mana until you lower it" );
        return true;
    }
    if ( paf->type == gsn_guardian_angel )
    {
        snprintf( buf, size, " turns one killing blow aside, for %s", dur_str );
        return true;
    }
    if ( paf->type == gsn_vanish )
    {
        snprintf( buf, size, " hides you in stealth, for %s", dur_str );
        return true;
    }
    if ( paf->type == gsn_heroism_spent )
    {
        snprintf( buf, size, " -- heroism does nothing for you, for %s", dur_str );
        return true;
    }
    return false;
}

/* Whom Renewal, Aegis and Guardian Angel refuse, said to the caster:
   Hyrule's own (a collapsed Ganon is never mended or shielded off his
   last hit point), and for the angel any mobile that is not a pet or
   charmed follower in the caster's group. Asked by CAST before the mana
   and by the spells themselves (a wand, a scroll). */
static bool ability_target_refused( CHAR_DATA *ch, int sn, CHAR_DATA *victim )
{
    if ( victim == NULL || !IS_NPC(victim) )
        return false;
    if ( sn != gsn_renewal && sn != gsn_aegis && sn != gsn_guardian_angel )
        return false;
    if ( hyrule_native( victim ) )
    {
        if ( ch != NULL )
            act( "$N answers to Hyrule; the spell will not take hold.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( sn == gsn_guardian_angel
    &&   ( ch == NULL || !is_same_group( ch, victim ) || !angel_may_watch( victim ) ) )
    {
        if ( ch != NULL )
            act( "No angel will watch over $N: only a player, or a pet or charmed\n\r"
                 "follower in your group.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    return false;
}

/* Refusals a spell of these makes before CAST spends the mana. */
static OBJ_DATA *burstable_corpse( CHAR_DATA *ch )
{
    OBJ_DATA *obj, *best = NULL;

    if ( ch->in_room == NULL )
        return NULL;
    for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
        if ( obj->item_type == ITEM_CORPSE_NPC && can_see_obj( ch, obj )
        &&   ( best == NULL || obj->level > best->level ) )
            best = obj;
    return best;
}

bool ability_spell_refuses( CHAR_DATA *ch, int sn, CHAR_DATA *victim )
{
    AFFECT_DATA *paf;

    if ( cooldown_refuses( ch, sn ) )
        return true;
    /* Ventriloquate, lure, disguise and smoke cloud (abilities_trick.c). */
    if ( trick_spell_refuses( ch, sn ) )
        return true;
    if ( sn == gsn_corpse_burst && burstable_corpse( ch ) == NULL )
    {
        send_to_char( "There is no corpse here to burst.\n\r", ch );
        return true;
    }
    if ( victim == NULL )
        return false;
    if ( ability_target_refused( ch, sn, victim ) )
        return true;
    if ( sn == gsn_renewal && is_affected( victim, gsn_renewal ) )
    {
        if ( victim == ch )
            send_to_char( "Renewal is already mending you.\n\r", ch );
        else
            act( "Renewal is already mending $N.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( sn == gsn_aegis && ( paf = affect_of( victim, gsn_aegis ) ) != NULL )
    {
        if ( paf->modifier > 0 )
            act( "An aegis already shields $N.", ch, NULL, victim, TO_CHAR );
        else
            act( "No aegis can be raised over $N again until the next hour.",
                 ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( sn == gsn_guardian_angel && is_affected( victim, gsn_guardian_angel ) )
    {
        act( "An angel already watches over $N.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    return false;
}


/* ------------------------------------------------------------------ */
/* The skills                                                          */
/* ------------------------------------------------------------------ */

/* Whether ch may use this skill at all: players only, known at their
   level, not a ghost. */
bool ability_ready( CHAR_DATA *ch, int sn )
{
    char buf[MAX_STRING_LENGTH];

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return false;
    if ( get_skill( ch, sn ) < 1 )
    {
        snprintf( buf, sizeof(buf), "You don't know how to use %s.\n\r", skill_table[sn].name );
        send_to_char( buf, ch );
        return false;
    }
    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
        send_to_char( "You cannot do that in this form.\n\r", ch );
        return false;
    }
    return true;
}

bool ability_roll( CHAR_DATA *ch, int sn )
{
    return skill_roll_landed( ch, number_percent( ) < get_skill( ch, sn ) );
}

/* The foe named, or the one being fought. */
static CHAR_DATA *ability_foe( CHAR_DATA *ch, char *argument, const char *what )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        if ( ( victim = ch->fighting ) == NULL || victim->in_room != ch->in_room )
        {
            snprintf( buf, sizeof(buf), "%s whom?\n\r", what );
            send_to_char( buf, ch );
            return NULL;
        }
        return victim;
    }
    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return NULL;
    }
    if ( victim == ch )
    {
        send_to_char( "Not on yourself.\n\r", ch );
        return NULL;
    }
    return victim;
}

/* The refusals every strike at a foe shares, before any lag. Between
   players is_safe is the whole rule: the ordinary PK window (both PK and
   within five levels, or WANTED), the arena, and a DUEL partner. The new
   abilities once added blindness's "more than five levels below you" on
   top, which no PK attack could ever meet (review, 2026-12-01); that rule
   stays blindness's, sleep's and plague's alone. */
static bool strike_refused( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
        act( "Your blow would pass right through $N.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( is_safe( ch, victim ) )
        return true;
    if ( victim->fighting != NULL && victim->fighting != ch
    &&   !is_same_group( ch, victim->fighting ) )
    {
        send_to_char( "Kill stealing is not permitted.\n\r", ch );
        return true;
    }
    return false;
}

static bool wields_weapon( CHAR_DATA *ch )
{
    OBJ_DATA *wield = get_eq_char( ch, WEAR_WIELD );

    return wield != NULL && wield->item_type == ITEM_WEAPON;
}

/* A mobile some other player owns -- a pet or charmed follower whose
   master is outside ch's group. */
static bool owned_by_another( CHAR_DATA *ch, CHAR_DATA *vch )
{
    return IS_NPC(vch) && vch->master != NULL && !IS_NPC(vch->master)
        && ( IS_AFFECTED( vch, AFF_CHARM ) || IS_SET( vch->act, ACT_PET ) )
        && !is_same_group( vch->master, ch );
}

/* A mobile in this room Provoke may turn: fighting someone of ch's group
   here, not the treasure goblin (goblin.c). */
static bool provokable( CHAR_DATA *ch, CHAR_DATA *vch )
{
    return IS_NPC(vch) && !is_treasure_goblin( vch )
        && vch->fighting != NULL && vch->fighting != ch
        && vch->fighting->in_room == ch->in_room
        && is_same_group( vch->fighting, ch );
}

void do_provoke( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *refused[CORPSE_BURST_MAX];
    CHAR_DATA *vch, *vch_next;
    int turned = 0, candidates = 0, nrefused = 0, i;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_provoke ) )
        return;
    for ( vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room )
    {
        if ( !provokable( ch, vch ) )
            continue;
        /* Another player's pet or charmie only where you could attack it
           yourself: the PK rules (is_safe), which say why not (review,
           2026-12-01: a pet in a PK fight was pulled past them). */
        if ( owned_by_another( ch, vch ) && is_safe( ch, vch ) )
        {
            if ( nrefused < CORPSE_BURST_MAX )
                refused[nrefused++] = vch;
            continue;
        }
        candidates++;
    }
    if ( candidates == 0 )
    {
        send_to_char( "Nothing here is fighting your group.\n\r", ch );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_provoke].beats );
    send_to_char( "You roar a challenge at your group's foes!\n\r", ch );
    act( "$n roars a challenge!", ch, NULL, NULL, TO_ROOM );
    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
        int chance;
        bool skip = false;

        vch_next = vch->next_in_room;
        /* Mobiles only: a player chooses their own foe. Nothing keeps the
           treasure goblin in a fight (goblin.c). */
        if ( !provokable( ch, vch ) )
            continue;
        /* The count above asked is_safe already (and said why). */
        for ( i = 0; i < nrefused; i++ )
            if ( refused[i] == vch )
                skip = true;
        if ( skip || ( nrefused >= CORPSE_BURST_MAX && owned_by_another( ch, vch ) ) )
            continue;
        chance = get_skill( ch, gsn_provoke ) * 3 / 4 + 2 * ( ch->level - vch->level );
        chance = URANGE( 5, chance, 95 );
        if ( !skill_roll_landed( ch, number_percent( ) < chance ) )
        {
            act( "$N ignores your challenge.", ch, NULL, vch, TO_CHAR );
            continue;
        }
        check_killer( ch, vch );
        stop_fighting( vch, false );
        set_fighting( vch, ch );
        if ( ch->fighting == NULL )
            set_fighting( ch, vch );
        act( "$N turns on you!", ch, NULL, vch, TO_CHAR );
        act( "$N turns on $n!", ch, NULL, vch, TO_NOTVICT );
        turned++;
    }
    check_improve( ch, gsn_provoke, turned > 0, 2 );
}

void do_hamstring( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    ROOM_INDEX_DATA *room;
    bool landed;

    if ( !ability_ready( ch, gsn_hamstring ) )
        return;
    if ( ( victim = ability_foe( ch, argument, "Hamstring" ) ) == NULL )
        return;
    /* Nothing holds the treasure goblin (goblin.c), and it costs nothing. */
    if ( treasure_goblin_refuses_hold( ch, victim ) )
        return;
    if ( strike_refused( ch, victim ) )
        return;
    if ( !wields_weapon( ch ) )
    {
        send_to_char( "You need a weapon to hamstring with.\n\r", ch );
        return;
    }
    if ( IS_NPC(victim) && hyrule_native( victim ) )
    {
        act( "$N stands on Hyrule's own ground; your blade finds no tendon to cut.",
             ch, NULL, victim, TO_CHAR );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_hamstring].beats );
    check_killer( ch, victim );
    if ( !ability_roll( ch, gsn_hamstring ) )
    {
        check_improve( ch, gsn_hamstring, false, 2 );
        damage( ch, victim, 0, gsn_hamstring, DAM_SLASH );
        return;
    }
    check_improve( ch, gsn_hamstring, true, 2 );
    room = victim->in_room;
    landed = damage( ch, victim, dice( 2, ch->level / 4 + 2 ), gsn_hamstring, DAM_SLASH );
    if ( !landed || gone_after_blow( victim, room ) )
        return;
    if ( !is_affected( victim, gsn_hamstring ) )
    {
        AFFECT_DATA af;

        af.type       = gsn_hamstring;
        af.level      = (sh_int) ch->level;
        af.duration   = 0;
        af.location   = APPLY_DEX;
        af.modifier   = -2;
        af.bitvector  = 0;
        af.bitvector2 = AFF2_HOLD;
        affect_to_char_rounds( victim, &af, hamstring_rounds( ) );
        act( "You cut $N's hamstring; $E will not run from you now.", ch, NULL, victim, TO_CHAR );
        act( "$n cuts your hamstring!  You cannot flee.", ch, NULL, victim, TO_VICT );
        act( "$n cuts $N's hamstring.", ch, NULL, victim, TO_NOTVICT );
    }
}

/*
 * DESPAIR <foe>, or the foe being fought (owner, 2026-12-01: "maybe just
 * typing despair and the mob makes them attempt to flee"). It was passive:
 * a FLEE of yours answered, at your skill, by your lone foe's flight. Now
 * the foe, on a landed roll, tries the ordinary FLEE -- which can fail,
 * every way out closed or barred to it. Hyrule's creatures hold their
 * ground; a sentinel holds its post (a shopkeeper or guild guard is never
 * driven from where it stands); the treasure goblin is not refused -- he
 * runs anyway. Between players, the ordinary PK window (strike_refused).
 */
void do_despair( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    ROOM_INDEX_DATA *room;

    if ( !ability_ready( ch, gsn_despair ) )
        return;
    if ( ( victim = ability_foe( ch, argument, "Despair" ) ) == NULL )
        return;
    if ( strike_refused( ch, victim ) )
        return;
    if ( IS_NPC(victim) && hyrule_native( victim ) )
    {
        act( "$N will not be driven from $S ground.", ch, NULL, victim, TO_CHAR );
        return;
    }
    if ( victim->fighting == NULL )
    {
        act( "$N is in no fight to flee from.", ch, NULL, victim, TO_CHAR );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_despair].beats );
    check_killer( ch, victim );
    if ( !ability_roll( ch, gsn_despair ) )
    {
        check_improve( ch, gsn_despair, false, 2 );
        act( "$N meets your gaze, unshaken.", ch, NULL, victim, TO_CHAR );
        act( "$n tries to break your spirit, and fails.", ch, NULL, victim, TO_VICT );
        return;
    }
    check_improve( ch, gsn_despair, true, 2 );
    act( "$N is overcome with a feeling of despair.", ch, NULL, victim, TO_CHAR );
    act( "You are overcome with a feeling of despair.", ch, NULL, victim, TO_VICT );
    act( "$N is overcome with a feeling of despair.", ch, NULL, victim, TO_NOTVICT );
    if ( IS_NPC(victim)
    &&   ( IS_SET(victim->act, ACT_SENTINEL) || is_training_dummy( victim ) ) )
    {
        act( "But $N holds $S post!", ch, NULL, victim, TO_CHAR );
        act( "But $N holds $S post!", ch, NULL, victim, TO_NOTVICT );
        return;
    }
    room = victim->in_room;
    do_flee( victim, "" );
    if ( gone_after_blow( victim, room ) || victim->in_room != room )
        return;
    act( "But $N finds no way out!", ch, NULL, victim, TO_CHAR );
    act( "But $N finds no way out!", ch, NULL, victim, TO_NOTVICT );
}

void do_sweep( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *targets[CORPSE_BURST_MAX];
    CHAR_DATA *vch;
    ROOM_INDEX_DATA *room;
    int n = 0, i;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_sweeping_strike ) )
        return;
    if ( !wields_weapon( ch ) )
    {
        send_to_char( "You need a weapon to sweep with.\n\r", ch );
        return;
    }
    if ( ch->move < SWEEP_MOVE )
    {
        send_to_char( "You are too tired to sweep your weapon round.\n\r", ch );
        return;
    }
    room = ch->in_room;
    for ( vch = room->people; vch != NULL && n < CORPSE_BURST_MAX; vch = vch->next_in_room )
        if ( IS_NPC(vch) && vch->fighting != NULL
        &&   ( vch->fighting == ch || is_same_group( vch->fighting, ch ) )
        &&   !is_safe_spell( ch, vch, true ) && !IS_AFFECTED2( vch, AFF2_GHOST ) )
            targets[n++] = vch;
    if ( n == 0 )
    {
        send_to_char( "Nothing here is fighting you or your group.\n\r", ch );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_sweeping_strike].beats );
    ch->move -= SWEEP_MOVE;
    if ( !ability_roll( ch, gsn_sweeping_strike ) )
    {
        send_to_char( "You overreach, and your sweep goes wide.\n\r", ch );
        check_improve( ch, gsn_sweeping_strike, false, 2 );
        return;
    }
    send_to_char( "You sweep your weapon round at every foe!\n\r", ch );
    act( "$n sweeps $s weapon round in a wide arc!", ch, NULL, NULL, TO_ROOM );
    check_improve( ch, gsn_sweeping_strike, true, 2 );
    for ( i = 0; i < n; i++ )
    {
        /* A mobile killed this pass is extracted, not yet freed. */
        if ( ch->in_room != room )
            break;
        if ( targets[i]->in_room != room || targets[i]->position == POS_DEAD )
            continue;
        one_hit( ch, targets[i], TYPE_UNDEFINED );
    }
}

void do_bulwark( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *shield;
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_bulwark ) )
        return;
    if ( is_affected( ch, gsn_bulwark ) )
    {
        affect_strip( ch, gsn_bulwark );
        send_to_char( "You lower your shield.\n\r", ch );
        return;
    }
    shield = get_eq_char( ch, WEAR_SHIELD );
    if ( shield == NULL || shield->item_type == ITEM_WEAPON )
    {
        send_to_char( "You need a shield to raise a bulwark.\n\r", ch );
        return;
    }
    if ( cooldown_refuses( ch, gsn_bulwark ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_bulwark].beats );
    if ( !ability_roll( ch, gsn_bulwark ) )
    {
        send_to_char( "You fumble your shield, and the moment passes.\n\r", ch );
        check_improve( ch, gsn_bulwark, false, 2 );
        return;
    }
    af.type       = gsn_bulwark;
    af.level      = (sh_int) ch->level;
    af.duration   = 0;
    af.location   = APPLY_NONE;
    af.modifier   = 0;
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char_rounds( ch, &af, BULWARK_ROUNDS );
    cooldown_start( ch, gsn_bulwark, ability_cooldown_seconds( gsn_bulwark ) );
    check_improve( ch, gsn_bulwark, true, 2 );
    act( "You set your feet and brace behind $p.", ch, shield, NULL, TO_CHAR );
    act( "$n sets $s feet and braces behind $p.", ch, shield, NULL, TO_ROOM );
}

/* Whether a blow just killed victim: a mobile extracted or lying dead, a
   player whose death count moved (raw_kill sends them on, alive). Only
   the extraction check reads nothing from a mobile already let go. */
static bool blow_killed( CHAR_DATA *victim, int deaths_before )
{
    if ( char_data_released( victim ) )
        return true;
    if ( victim->position == POS_DEAD )
        return true;
    return !IS_NPC(victim) && victim->pcdata != NULL
        && victim->pcdata->session_deaths != deaths_before;
}

void do_headsman( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    int deaths;

    if ( !ability_ready( ch, gsn_headsmans_blow ) )
        return;
    if ( ( victim = ability_foe( ch, argument, "Headsman's blow on" ) ) == NULL )
        return;
    if ( strike_refused( ch, victim ) )
        return;
    if ( !wields_weapon( ch ) )
    {
        send_to_char( "You need a weapon for the headsman's blow.\n\r", ch );
        return;
    }
    /* Only on a foe under a fifth of its health. */
    if ( victim->max_hit <= 0 || (long long) victim->hit * 5 >= victim->max_hit )
    {
        act( "$N is not weak enough yet for the headsman's blow.", ch, NULL, victim, TO_CHAR );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_headsmans_blow].beats );
    check_killer( ch, victim );
    if ( !ability_roll( ch, gsn_headsmans_blow ) )
    {
        check_improve( ch, gsn_headsmans_blow, false, 2 );
        damage( ch, victim, 0, gsn_headsmans_blow, DAM_SLASH );
        return;
    }
    check_improve( ch, gsn_headsmans_blow, true, 2 );
    act( "You raise your weapon high over $N...", ch, NULL, victim, TO_CHAR );
    act( "$n raises $s weapon high over you...", ch, NULL, victim, TO_VICT );
    act( "$n raises $s weapon high over $N...", ch, NULL, victim, TO_NOTVICT );
    deaths = IS_NPC(victim) ? 0 : victim->pcdata->session_deaths;
    one_hit( ch, victim, gsn_headsmans_blow );
    /* A kill gives half the time back, never all of it (owner,
       2026-12-01: nothing without its delay). A kill only: a foe that
       fled at the blow (wimpy, the treasure goblin bolting) left the room
       alive and gave nothing back (review, 2026-12-01). */
    if ( blow_killed( victim, deaths ) )
    {
        ch->wait = UMIN( ch->wait, skill_table[gsn_headsmans_blow].beats / 2 );
        send_to_char( "The kill leaves you ready sooner.\n\r", ch );
    }
}

void do_warcry( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *gch;
    int mod, lifted = 0;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_war_cry ) )
        return;
    if ( cooldown_refuses( ch, gsn_war_cry ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_war_cry].beats );
    if ( !ability_roll( ch, gsn_war_cry ) )
    {
        send_to_char( "Your war cry comes out as a croak.\n\r", ch );
        act( "$n croaks.", ch, NULL, NULL, TO_ROOM );
        check_improve( ch, gsn_war_cry, false, 2 );
        return;
    }
    send_to_char( "{0DYou loose a terrible war cry!{00\n\r", ch );
    act( "$n looses a terrible war cry!", ch, NULL, NULL, TO_ROOM );
    mod = UMAX( 1, ch->level / 8 );
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
        AFFECT_DATA af;

        if ( !is_same_group( gch, ch ) || is_affected( gch, gsn_war_cry ) )
            continue;
        af.type       = gsn_war_cry;
        af.level      = (sh_int) ch->level;
        af.duration   = WAR_CRY_TICKS;
        af.bitvector  = 0;
        af.bitvector2 = 0;
        af.location   = APPLY_HITROLL;
        af.modifier   = mod;
        affect_to_char( gch, &af );
        af.location   = APPLY_DAMROLL;
        affect_to_char( gch, &af );
        af.location   = APPLY_HIT;
        af.modifier   = URANGE( 1, gch->max_hit / 10, 3000 );
        affect_to_char( gch, &af );
        send_to_char( "Your blood rises with the war cry!\n\r", gch );
        lifted++;
    }
    cooldown_start( ch, gsn_war_cry, ability_cooldown_seconds( gsn_war_cry ) );
    check_improve( ch, gsn_war_cry, lifted > 0, 2 );
}

void do_circle( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;

    if ( !ability_ready( ch, gsn_circle ) )
        return;
    if ( ch->fighting == NULL )
    {
        send_to_char( "You circle in the middle of a fight; you are not in one.\n\r", ch );
        return;
    }
    if ( ( victim = ability_foe( ch, argument, "Circle" ) ) == NULL )
        return;
    if ( victim->fighting == NULL || victim->fighting == ch )
    {
        act( "$N is watching you; circle a foe busy with someone else.", ch, NULL, victim, TO_CHAR );
        return;
    }
    if ( strike_refused( ch, victim ) )
        return;
    if ( !wields_weapon( ch ) )
    {
        send_to_char( "You need to wield a weapon to circle.\n\r", ch );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_circle].beats );
    check_killer( ch, victim );
    if ( !ability_roll( ch, gsn_circle ) )
    {
        check_improve( ch, gsn_circle, false, 2 );
        damage( ch, victim, 0, gsn_circle, DAM_PIERCE );
        return;
    }
    check_improve( ch, gsn_circle, true, 2 );
    act( "You slip round behind $N.", ch, NULL, victim, TO_CHAR );
    one_hit( ch, victim, gsn_circle );
}

/* Tests only: TOC_HAMSTRING_ROUNDS holds a hamstring that many rounds, so
   a test on a loaded machine can read AFFECTS and save while it is still
   on (CI, 2026-12-01: three rounds ran out between the cut and the look).
   HAMSTRING_ROUNDS otherwise. */
static int hamstring_rounds( void )
{
    static int test_rounds = -1;

    if ( test_rounds < 0 )
    {
        const char *env = getenv( "TOC_HAMSTRING_ROUNDS" );

        if ( env == NULL || !parse_int( env, 1, 1000, &test_rounds ) )
            test_rounds = 0;
    }
    return test_rounds > 0 ? test_rounds : HAMSTRING_ROUNDS;
}

/* Tests only: TOC_SILENCE_ROUNDS holds a jab's silence that many rounds,
   so a test can watch a silenced caster long enough to mean something
   (tests/test_new_abilities_phase1.py). Two or three otherwise. */
static int silence_rounds( void )
{
    static int test_rounds = -1;

    if ( test_rounds < 0 )
    {
        const char *env = getenv( "TOC_SILENCE_ROUNDS" );

        if ( env == NULL || !parse_int( env, 1, 1000, &test_rounds ) )
            test_rounds = 0;
    }
    return test_rounds > 0 ? test_rounds : number_range( 2, 3 );
}

void do_jab( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    ROOM_INDEX_DATA *room;
    bool landed;

    if ( !ability_ready( ch, gsn_throat_jab ) )
        return;
    if ( ( victim = ability_foe( ch, argument, "Jab" ) ) == NULL )
        return;
    if ( strike_refused( ch, victim ) )
        return;
    if ( IS_NPC(victim) && hyrule_native( victim ) )
    {
        act( "$N answers to Hyrule; no jab will silence it.", ch, NULL, victim, TO_CHAR );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_throat_jab].beats );
    check_killer( ch, victim );
    if ( !ability_roll( ch, gsn_throat_jab ) )
    {
        check_improve( ch, gsn_throat_jab, false, 2 );
        damage( ch, victim, 0, gsn_throat_jab, DAM_BASH );
        return;
    }
    check_improve( ch, gsn_throat_jab, true, 2 );
    room = victim->in_room;
    landed = damage( ch, victim, dice( 1, ch->level / 2 + 2 ), gsn_throat_jab, DAM_BASH );
    if ( !landed || gone_after_blow( victim, room ) )
        return;
    if ( !is_silenced( victim ) )
    {
        AFFECT_DATA af;

        af.type       = gsn_silence;
        af.level      = (sh_int) ch->level;
        af.duration   = 0;
        af.location   = APPLY_NONE;
        af.modifier   = 0;
        af.bitvector  = 0;
        af.bitvector2 = 0;
        affect_to_char_rounds( victim, &af, silence_rounds( ) );
        act( "$N gags and cannot speak!", ch, NULL, victim, TO_CHAR );
        act( "$n's jab closes your throat; you cannot speak!", ch, NULL, victim, TO_VICT );
        act( "$N gags on $n's jab.", ch, NULL, victim, TO_NOTVICT );
    }
}

void do_tumble( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA af;

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_tumble ) )
        return;
    if ( is_affected( ch, gsn_tumble ) )
    {
        send_to_char( "You are already tumbling.\n\r", ch );
        return;
    }
    if ( cooldown_refuses( ch, gsn_tumble ) )
        return;

    WAIT_STATE( ch, skill_table[gsn_tumble].beats );
    if ( !ability_roll( ch, gsn_tumble ) )
    {
        send_to_char( "You stumble instead of tumbling.\n\r", ch );
        check_improve( ch, gsn_tumble, false, 2 );
        return;
    }
    af.type       = gsn_tumble;
    af.level      = (sh_int) ch->level;
    af.duration   = 0;
    af.location   = APPLY_NONE;
    af.modifier   = 0;
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char_rounds( ch, &af, TUMBLE_ROUNDS );
    cooldown_start( ch, gsn_tumble, ability_cooldown_seconds( gsn_tumble ) );
    check_improve( ch, gsn_tumble, true, 2 );
    send_to_char( "You drop into a rolling tumble, hard to hit.\n\r", ch );
    act( "$n drops into a rolling tumble.", ch, NULL, NULL, TO_ROOM );
}

void do_stillmind( CHAR_DATA *ch, char *argument )
{
    AFFECT_DATA *paf, *paf_next;
    int cleared = 0, heal;
    int slow = skill_lookup( "slow" );
    int weaken = skill_lookup( "weaken" );
    int confuse = skill_lookup( "confuse" );
    char buf[MAX_STRING_LENGTH];

    UNUSED_PARAM(argument);
    if ( !ability_ready( ch, gsn_still_mind ) )
        return;
    if ( cooldown_refuses( ch, gsn_still_mind ) )
        return;
    if ( ch->mana < STILL_MIND_MANA )
    {
        send_to_char( "You lack the mana to still your mind.\n\r", ch );
        return;
    }

    WAIT_STATE( ch, skill_table[gsn_still_mind].beats );
    if ( !ability_roll( ch, gsn_still_mind ) )
    {
        ch->mana -= STILL_MIND_MANA / 2;
        send_to_char( "Your mind will not quiet.\n\r", ch );
        check_improve( ch, gsn_still_mind, false, 2 );
        return;
    }
    ch->mana -= STILL_MIND_MANA;
    for ( paf = ch->affected; paf != NULL; paf = paf_next )
    {
        paf_next = paf->next;
        if ( paf->type == gsn_blindness || paf->type == gsn_poison
        ||   paf->type == gsn_curse || paf->type == gsn_stunning_blow
        ||   ( slow >= 0 && paf->type == slow )
        ||   ( weaken >= 0 && paf->type == weaken )
        ||   ( confuse >= 0 && paf->type == confuse )
        ||   IS_SET( paf->bitvector, AFF_BLIND | AFF_POISON | AFF_CURSE | AFF_WEAKEN )
        ||   IS_SET( paf->bitvector2, AFF2_STUNNED ) )
        {
            affect_remove( ch, paf );
            cleared++;
        }
    }
    heal = UMIN( ch->max_hit / 10, ch->max_hit - ch->hit );
    if ( heal > 0 )
        ch->hit += heal;
    update_pos( ch );
    cooldown_start( ch, gsn_still_mind, ability_cooldown_seconds( gsn_still_mind ) );
    check_improve( ch, gsn_still_mind, true, 2 );
    snprintf( buf, sizeof(buf), "Your mind goes still%s, and you mend (+%d).\n\r",
              cleared > 0 ? "; what ailed you falls away" : "", UMAX( 0, heal ) );
    send_to_char( buf, ch );
    act( "$n stands utterly still for a moment.", ch, NULL, NULL, TO_ROOM );
}


/* ------------------------------------------------------------------ */
/* The spells                                                          */
/* ------------------------------------------------------------------ */

void spell_renewal( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( ability_target_refused( ch, sn, victim ) )
        return;
    if ( is_affected( victim, sn ) )
    {
        if ( victim == ch )
            send_to_char( "Renewal is already mending you.\n\r", ch );
        else
            act( "Renewal is already mending $N.", ch, NULL, victim, TO_CHAR );
        return;
    }
    af.type       = (sh_int) sn;
    af.level      = (sh_int) level;
    af.duration   = 2;
    af.location   = APPLY_NONE;
    af.modifier   = UMAX( 1, level / 4 );
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char_rounds( victim, &af, RENEWAL_ROUNDS );
    send_to_char( "A renewing warmth settles over you.\n\r", victim );
    if ( ch != victim )
        act( "A renewing warmth settles over $N.", ch, NULL, victim, TO_CHAR );
}

void spell_aegis( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( ability_target_refused( ch, sn, victim ) )
        return;
    if ( is_affected( victim, sn ) )
    {
        if ( ch != NULL )
            act( "No new aegis will form over $N yet.", ch, NULL, victim, TO_CHAR );
        return;
    }
    af.type       = (sh_int) sn;
    af.level      = (sh_int) level;
    af.duration   = 4;
    af.location   = APPLY_NONE;
    af.modifier   = UMAX( 1, level * 3 );
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "A shimmering aegis forms around you.\n\r", victim );
    act( "A shimmering aegis forms around $n.", victim, NULL, NULL, TO_ROOM );
}

void spell_guardian_angel( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if ( ability_target_refused( ch, sn, victim ) )
        return;
    if ( is_affected( victim, sn ) )
    {
        act( "An angel already watches over $N.", ch, NULL, victim, TO_CHAR );
        return;
    }
    af.type       = (sh_int) sn;
    af.level      = (sh_int) level;
    af.duration   = 1;
    af.location   = APPLY_NONE;
    af.modifier   = 0;
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    if ( !IS_NPC(ch) )
        cooldown_start( ch, sn, ability_cooldown_seconds( sn ) );
    send_to_char( "{0DYou feel a guardian angel's wings fold around you.{00\n\r", victim );
    if ( ch != victim )
        act( "A guardian angel watches over $N.", ch, NULL, victim, TO_CHAR );
}

void spell_mana_ward( int sn, int level, CHAR_DATA *ch, void *vo )
{
    AFFECT_DATA af;

    UNUSED_PARAM(vo);
    if ( is_affected( ch, sn ) )
    {
        affect_strip( ch, sn );
        send_to_char( "You let your mana ward fall.\n\r", ch );
        return;
    }
    af.type       = (sh_int) sn;
    af.level      = (sh_int) level;
    af.duration   = -1;
    af.location   = APPLY_NONE;
    af.modifier   = 0;
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char( ch, &af );
    send_to_char( "Your mana wraps you in a humming ward.\n\r", ch );
    act( "A faint humming ward wraps $n.", ch, NULL, NULL, TO_ROOM );
}

void spell_corpse_burst( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *targets[CORPSE_BURST_MAX];
    CHAR_DATA *vch;
    OBJ_DATA *corpse, *obj, *obj_next;
    ROOM_INDEX_DATA *room = ch->in_room;
    int n = 0, i, corpse_level;

    UNUSED_PARAM(vo);
    UNUSED_PARAM(level);
    if ( ( corpse = burstable_corpse( ch ) ) == NULL )
    {
        send_to_char( "There is no corpse here to burst.\n\r", ch );
        return;
    }
    corpse_level = UMAX( 1, corpse->level );
    /* What it held falls to the floor; the corpse is spent. It is the
       kill's pay as a GET from the corpse would be (log/progress.tsv),
       and a potion or scroll is no longer the corpse's to time out. */
    for ( obj = corpse->contains; obj != NULL; obj = obj_next )
    {
        obj_next = obj->next_content;
        progress_loot_from( ch, corpse, obj );
        if ( obj->item_type == ITEM_POTION || obj->item_type == ITEM_SCROLL )
            obj->timer = 0;
        obj_from_obj( obj );
        obj_to_room( obj, room );
    }
    act( "$p swells, splits, and bursts in a spray of black rot!", ch, corpse, NULL, TO_CHAR );
    act( "$p swells, splits, and bursts in a spray of black rot!", ch, corpse, NULL, TO_ROOM );
    extract_obj( corpse );

    /* Mobiles fighting the caster or the group, as Sweeping Strike picks
       them; an idle bystander is left alone (review, 2026-12-01). */
    for ( vch = room->people; vch != NULL && n < CORPSE_BURST_MAX; vch = vch->next_in_room )
        if ( IS_NPC(vch) && vch->fighting != NULL
        &&   ( vch->fighting == ch || is_same_group( vch->fighting, ch ) )
        &&   !is_safe_spell( ch, vch, true ) && !IS_AFFECTED2( vch, AFF2_GHOST ) )
            targets[n++] = vch;
    for ( i = 0; i < n; i++ )
    {
        /* A mobile killed this pass is extracted, not yet freed. */
        if ( ch->in_room != room )
            break;
        if ( targets[i]->in_room != room || targets[i]->position == POS_DEAD )
            continue;
        damage( ch, targets[i], dice( UMAX( 2, corpse_level / 3 ), 10 ) + corpse_level,
                sn, DAM_NEGATIVE );
    }
}
