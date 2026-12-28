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
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_events.h"     /* the runner and the merchant never strike */
#include "dungeon_sets.h"       /* item sets: a full set's spell a round */
#include "dungeon_mastery.h"    /* theme mastery: more damage in a mastered theme */

#define HYRULE_GOHMA_VNUM       30223
#define HYRULE_GANON_VNUM       30225
/* Level 8's guardian, a fight for two: an instant kill takes a tenth of
   its health (owner, 2026-10-28). */
#define HYRULE_ASHEN_GLEEOK_VNUM 30316
/* Level 7's: no instant kill on the last three dungeons' guardians
   either (owner, 2026-11-10). */
#define HYRULE_ANCIENT_AQUAMENTUS_VNUM 30314
#define HYRULE_BOW_VNUM         30222
#define HYRULE_SILVER_ARROW_GANON_SKILL 100
/* An instant kill on Ganon -- a fatality, Farslay, a death ray -- takes a
   thirty-fifth of his health instead; the other guardians that defy one
   lose a tenth (HYRULE_INSTANT_KILL_DIVISOR). Until 2026-11-24 every
   landed Silver Arrow blow took a thirty-fifth too (a tenth until 11-18).
   Owner, 2026-11-24: the arrow only kills him at the end -- it hits as the
   weapon it is during the fight, with full mastery so it lands, and only
   its SHOOT at the stunned Ganon is special. */
#define HYRULE_GANON_INSTANT_KILL_DIVISOR 35
#define HYRULE_INSTANT_KILL_DIVISOR 10
#define HYRULE_LIKE_LIKE_VNUM   30215
#define HYRULE_BLUE_LIKE_LIKE_VNUM 30332
#define HYRULE_BUBBLE_VNUM      30304
#define HYRULE_WALLMASTER_VNUM  30301
/*
 * Hyrule's enemies are generated once per level band by
 * scripts/build_hyrule_area.py, at TIER_FIRST + kind * 10 + (band - 1),
 * where kind is the offset of the single record that kind used to be
 * (30215 -> 15 for the like like). The three vnums above are those old
 * records: they no longer exist as mobiles, and name the kind instead.
 */
#define HYRULE_FAIRY_VNUM       30216
#define HYRULE_OLD_MAN_VNUM     30228
#define HYRULE_REPAIR_MAN_VNUM  30344
#define HYRULE_GAMBLER_VNUM     30345
#define HYRULE_TIER_FIRST       31000
#define HYRULE_TIER_LAST        32459
#define HYRULE_KIND_BASE        30200
/* Kinds that leave nothing behind: a blade trap and a falling boulder. */
#define HYRULE_BLADE_TRAP_KIND  30337
#define HYRULE_BOULDER_KIND     30226
#define HYRULE_BANDS            9

/*
 * One of these, at random, in Ganon's corpse beside his crown, trident and
 * Golden Key (the Master Sword is in his great chest, 30648).
 * The Red Ring of Hyrule is not here: it lies in Death Mountain's cellar,
 * where the NES keeps it, so it is found rather than rolled for. Nor is
 * the Blue Ring of Hyrule: it is the one the ring shop sells, and by
 * Ganon the Red Ring is the better ward.
 */
static const int hyrule_ganon_loot_vnums[] =
{
    OBJ_VNUM_HYRULE_HEROS_TUNIC,
    OBJ_VNUM_HYRULE_MIRROR_SHIELD,
    OBJ_VNUM_HYRULE_PEGASUS_BOOTS
};

/* The nth of them, or 0 past the last: COMPARE UPGRADES lists them. */
int hyrule_ganon_loot_vnum( int n )
{
    return n >= 0 && n < (int)( sizeof(hyrule_ganon_loot_vnums)
                                / sizeof(hyrule_ganon_loot_vnums[0]) )
        ? hyrule_ganon_loot_vnums[n] : 0;
}

/*
 * A Hyrule enemy's rupee drop by band, in rupees -- gold coins. The NES
 * drops a single rupee or a blue five; these start there and climb with
 * the band so a drop stays worth stooping for, while staying well under
 * what an ordinary mobile of that level carries (load_mobiles).
 */
static const int hyrule_rupee_drop[HYRULE_BANDS] =
    { 1, 1, 2, 3, 5, 8, 12, 20, 30 };

/* command procedures needed */
DECLARE_DO_FUN(do_emote         );
DECLARE_DO_FUN(do_berserk       );
DECLARE_DO_FUN(do_bash          );
DECLARE_DO_FUN(do_trip          );
DECLARE_DO_FUN(do_dirt          );
DECLARE_DO_FUN(do_flee          );
DECLARE_DO_FUN(do_kick          );
DECLARE_DO_FUN(do_disarm        );
DECLARE_DO_FUN(do_get           );
DECLARE_DO_FUN(do_recall        );
DECLARE_DO_FUN(do_yell          );
DECLARE_DO_FUN(do_sacrifice     );
DECLARE_DO_FUN(do_backstab      );
DECLARE_DO_FUN(do_smite         );
DECLARE_DO_FUN(do_look          );

/*
 * Local functions.
 */
bool    check_ducking   args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void    check_assist    args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
bool    check_dodge     args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void    check_killer    args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
bool    check_parry     args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
bool    check_shield_block      args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
/* Set by one_hit for a vampiric weapon's swing and taken by the next
   damage() call, which drinks from what that blow really takes. */
static bool vampiric_blow;
/* Set by a draining spell (VAMPIRIC TOUCH) for the one blow that follows:
   the caster drinks 1/divisor of what that blow really takes from the
   victim's hit points -- after sanctuary, resistance, immunity and every
   other rule in damage(), never the overkill, never the dummy or the
   treasure goblin (review, 2026-11-04: the spell healed before the blow,
   so an invulnerable target fed its caster while losing nothing). Taken
   at damage()'s entry, so it can never carry to another blow. */
static int drain_next_divisor;

void damage_drain_next( int divisor )
{
    drain_next_divisor = divisor > 0 ? divisor : 0;
}
/* Set by a caller for the one blow that follows: a blow whose size the
   NES fixes -- an arrow that bursts a pols voice, a boomerang that kills a
   keese or a gel, the bomb a Dodongo swallows for a quarter of its health.
   damage() takes it at entry, and no armour roll, sanctuary or resistance
   shaves the blow below what it was asked to be. Passing "hit + 10" alone
   killed a level 31 pols voice one shot in six. */
bool hyrule_exact_blow;
/* Touch of Karma's reflection (karma_reflect, abilities_hero.c): the next
   damage() lands exactly what was given, no bonus, ward, relic,
   Aegis, Mana Ward, vulnerability or alignment on it, and never past the
   striker's last hit point. */
bool karma_exact_blow;

static void raw_kill_internal   args( ( CHAR_DATA *ch, CHAR_DATA *victim,
                                        bool bypass_hyrule_ganon ) );
void    dam_message     args( ( CHAR_DATA *ch, CHAR_DATA *victim, int dam,
			    int dt, bool immune ) );
void    death_cry       args( ( CHAR_DATA *ch ) );
void    group_gain      args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
int     xp_compute      args( ( CHAR_DATA *gch, CHAR_DATA *victim,
			    int total_levels, int total_in_group ) );
bool    is_safe         args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
OBJ_DATA *make_corpse   args( ( CHAR_DATA *ch ) );
void    mob_hit         args( ( CHAR_DATA *ch, CHAR_DATA *victim, int dt ) );
void    set_fighting    args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void    disarm          args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void    add_hate        args( ( CHAR_DATA *ch, CHAR_DATA *vict ) );
void    remove_hate     args( ( CHAR_DATA *ch, CHAR_DATA *vict ) );
void    remove_all_hates args( ( CHAR_DATA *ch ) );
void    fatality         args( (CHAR_DATA *ch, CHAR_DATA *victim) );
bool    destroy          args( (CHAR_DATA *ch, CHAR_DATA *victim) );
bool    check_recover    args( (CHAR_DATA *ch ) );
void    btick_update    args( ( void ) );
void	damage_eq	args( (CHAR_DATA *victim, int damage));

/* defined in handler.c for use with dual wield skill */
extern int get_dual_sn     args( (CHAR_DATA *ch) );
extern const WERE_FORM were_types[];

extern const    int16_t  rev_dir[];
extern const    char *  dir_name[];
extern char * const     arrive_dir_name[];
extern void     do_start_hunting args( ( CHAR_DATA *hunter, CHAR_DATA *target, int ANNOY ) );
extern void     do_stop_hunting  args( ( CHAR_DATA *ch, char *args) );

static bool wields_object_vnum( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *weapon;

    weapon = get_eq_char( ch, WEAR_WIELD );
    return weapon != NULL && weapon->pIndexData != NULL
        && weapon->pIndexData->vnum == vnum;
}

static bool wears_object_vnum( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;
    int wear;

    if ( ch == NULL )
        return false;

    for ( wear = 0; wear < MAX_WEAR; wear++ )
    {
        obj = get_eq_char( ch, wear );
        if ( obj != NULL && obj->pIndexData != NULL
            && obj->pIndexData->vnum == vnum )
            return true;
    }
    return false;
}

static int apply_hyrule_relic_damage_reduction( CHAR_DATA *victim, int dam,
                                                  int dam_type )
{
    int original_damage;

    if ( victim == NULL || IS_NPC(victim) || dam <= 0 )
        return dam;

    /* The Red Ring takes a fifth and the Blue a tenth, and worn together
       they stack -- 28 percent in all. Only one of each can be worn
       (unique_ring_twin), so neither ever counts twice. */
    original_damage = dam;
    if ( wears_object_vnum(victim, OBJ_VNUM_HYRULE_RED_RING) )
        dam = dam * 80 / 100;
    if ( wears_object_vnum(victim, OBJ_VNUM_HYRULE_BLUE_RING) )
        dam = dam * 90 / 100;

    /* The Mirror Shield and the shops' Magical Shield both turn magic and
       fire; one shield slot, so the two never add together. */
    if ( dam_type != DAM_NONE && dam_type != DAM_BASH
        && dam_type != DAM_PIERCE && dam_type != DAM_SLASH )
    {
        OBJ_DATA *shield = get_eq_char( victim, WEAR_SHIELD );

        if ( wears_object_vnum(victim, OBJ_VNUM_HYRULE_MIRROR_SHIELD) )
            dam = dam * 85 / 100;
        else if ( shield != NULL && shield->pIndexData != NULL
             &&   IS_HYRULE_MAGICAL_SHIELD(shield->pIndexData->vnum) )
            dam = dam * 90 / 100;
    }

    return original_damage > 0 ? UMAX(1, dam) : dam;
}

static void reward_hyrule_hero_tunic( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];
    int healing;

    if ( ch == NULL || victim == NULL || IS_NPC(ch) || !IS_NPC(victim)
        || ch == victim || ch->hit <= 0 || ch->hit >= ch->max_hit
        || !wears_object_vnum(ch, OBJ_VNUM_HYRULE_HEROS_TUNIC) )
        return;

    healing = UMAX( 1, UMIN(ch->max_hit / 20, victim->level * 2) );
    healing = UMIN( healing, ch->max_hit - ch->hit );
    ch->hit += healing;
    snprintf( buf, sizeof(buf),
              "The Hero's Tunic glows, restoring %d of your vitality.\n\r",
              healing );
    send_to_char( buf, ch );
}

static bool character_is_active( CHAR_DATA *target )
{
    CHAR_DATA *candidate;
    LIST_ITERATOR iter;

    if ( target == NULL )
        return false;

    FOR_EACH_CHARACTER( iter, candidate )
        if ( candidate == target )
            return true;

    return false;
}

static void handle_automatic_corpse_commands( CHAR_DATA *ch )
{
    OBJ_DATA *coin;
    OBJ_DATA *coin_next;
    OBJ_DATA *corpse;

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL )
        return;

    corpse = get_obj_list( ch, "corpse", ch->in_room->contents );
    if ( corpse == NULL )
        return;

    if ( IS_SET(ch->act, PLR_AUTOLOOT) && corpse->contains != NULL )
    {
        const char *was = playlog_reason( "autoloot" );

        do_get( ch, "all corpse" );
        playlog_reason( was );
    }

    if ( IS_SET(ch->act, PLR_AUTOGOLD)
    &&  !IS_SET(ch->act, PLR_AUTOLOOT)
    &&   corpse->contains != NULL )
    {
        for ( coin = corpse->contains; coin != NULL; coin = coin_next )
        {
            coin_next = coin->next_content;
            if ( coin->item_type == ITEM_MONEY )
            {
                const char *was = playlog_reason( "autogold" );

                get_obj( ch, coin, corpse );
                playlog_reason( was );
            }
        }
    }

    if ( !IS_SET(ch->act, PLR_AUTOSAC) )
        return;

    if ( corpse->contains != NULL )
    {
        send_to_char(
            "Autosac leaves the corpse because it still contains loot.\n\r",
            ch );
        return;
    }

    do_sacrifice( ch, "corpse" );
}

static bool is_hyrule_ganon( CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim) && victim->pIndexData != NULL
        && victim->pIndexData->vnum == HYRULE_GANON_VNUM;
}

/*
 * No one fighter overwhelms Ganon (owner, 2026-11-24: "Misery is really
 * destroying ganon now ... we need to strengthen ganon"). His 12,000 hit
 * points were measured against median level 59 warriors, Hermie-buffed,
 * who take about a hundred off him a round each; one of the best-geared
 * mortals takes several times that, and alone finished him. So in one
 * round of combat each player -- their pets and servants counted with
 * them -- takes at most a fiftieth of his maximum (300 of 15,000, never
 * under 100); the
 * rest of that round's blows do nothing, silently (owner, 2026-11-25: no
 * line about it in the fight). A median group
 * is under the line and fights exactly as measured; three or four of
 * the best win quickly, two at a cost, and one alone is outlasted by the
 * fireballs. The Silver Arrow's finishing SHOOT is never held back.
 * Players are told by serial, never by pointer; the table is small
 * because a fight with Ganon is a party, and a player squeezed out of
 * it gets a fresh round's share, nothing worse.
 */
#define HYRULE_GANON_ROUND_SHARE  50
#define HYRULE_GANON_ROUND_FLOOR  100   /* a Ganon SET to a few hit points still dies */
#define GANON_SHARE_SLOTS         16

static long violence_round;

static struct
{
    int    serial;
    long   round;
    int    dealt;
} ganon_share[GANON_SHARE_SLOTS];

int hyrule_ganon_round_cap( CHAR_DATA *victim )
{
    if ( !is_hyrule_ganon( victim ) )
        return 0;
    return UMAX( HYRULE_GANON_ROUND_FLOOR,
                 victim->max_hit / HYRULE_GANON_ROUND_SHARE );
}

static int ganon_round_share( CHAR_DATA *ch, CHAR_DATA *victim, int dam )
{
    CHAR_DATA *who = ch;
    int serial, cap, left, i, slot = -1, oldest = 0;

    if ( IS_NPC( who ) && who->master != NULL && !IS_NPC( who->master ) )
        who = who->master;
    if ( IS_NPC( who ) || dam <= 0 )
        return dam;
    serial = player_serial( who );
    cap = hyrule_ganon_round_cap( victim );
    for ( i = 0; i < GANON_SHARE_SLOTS; i++ )
    {
        if ( ganon_share[i].serial == serial )
        {
            slot = i;
            break;
        }
        if ( ganon_share[i].round < ganon_share[oldest].round )
            oldest = i;
    }
    if ( slot < 0 )
    {
        slot = oldest;
        ganon_share[slot].serial = serial;
        ganon_share[slot].round = -1;
    }
    if ( ganon_share[slot].round != violence_round )
    {
        ganon_share[slot].round = violence_round;
        ganon_share[slot].dealt = 0;
    }
    left = UMAX( 0, cap - ganon_share[slot].dealt );
    if ( dam > left )
        dam = left;
    ganon_share[slot].dealt += dam;
    return dam;
}

/*
 * Hyrule's people who are not enemies: every old man and old woman, the
 * moblins of the money caves, the merchants, the potion sellers, the
 * door-repair men and gamblers, Princess Zelda and the fountain fairies --
 * each a record of their own in HYRULE_NPC_FIRST-LAST. They are level 50
 * or more so nothing in their band can hurt them, which also made them the
 * best experience in Hyrule for anyone who could. The old single records
 * (the old man, the repair man, the gambler, the fairy) are kept in the
 * test in case a reset of an older area file still loads one.
 */
bool is_hyrule_bystander( CHAR_DATA *victim )
{
    int vnum;

    if ( victim == NULL || !IS_NPC(victim) || victim->pIndexData == NULL )
        return false;
    vnum = victim->pIndexData->vnum;
    return ( vnum >= HYRULE_NPC_FIRST && vnum <= HYRULE_NPC_LAST )
        || vnum == HYRULE_OLD_MAN_VNUM
        || vnum == HYRULE_REPAIR_MAN_VNUM
        || vnum == HYRULE_GAMBLER_VNUM
        || vnum == HYRULE_ZELDA_VNUM
        || vnum == HYRULE_FAIRY_VNUM;
}

static bool is_silver_arrow_weapon( OBJ_DATA *weapon )
{
    return weapon != NULL && weapon->pIndexData != NULL
        && weapon->item_type == ITEM_WEAPON
        && weapon->pIndexData->vnum == OBJ_VNUM_HYRULE_SILVER_ARROW;
}

static bool is_silver_arrow_attack( CHAR_DATA *ch, int dt )
{
    OBJ_DATA *weapon;

    if ( ch == NULL )
        return false;

    weapon = get_eq_char( ch, WEAR_WIELD );
    return is_silver_arrow_weapon( weapon )
        && ( dt == gsn_archery || dt == TYPE_HIT + weapon->value[3] );
}

static bool is_silver_arrow_finishing_hit( CHAR_DATA *ch, int dt )
{
    OBJ_DATA *weapon;

    if ( ch == NULL )
        return false;

    weapon = get_eq_char( ch, WEAR_WIELD );
    return is_silver_arrow_weapon( weapon ) && dt == gsn_archery;
}

static bool is_stunned_hyrule_ganon( CHAR_DATA *victim )
{
    return is_hyrule_ganon(victim) && victim->hit == 1
        && victim->hyrule_state == HYRULE_GANON_STUNNED;
}

static void reform_hyrule_ganon( CHAR_DATA *ch, CHAR_DATA *victim )
{
    bool already_stunned;

    already_stunned = is_stunned_hyrule_ganon( victim )
        && victim->position == POS_STUNNED;
    victim->hit = 1;
    /* The phase is this marker, which nothing else sets; the bit keeps the
       tick from healing him meanwhile, as it always did. */
    victim->hyrule_state = HYRULE_GANON_STUNNED;
    SET_BIT( victim->affected_by2, AFF2_NO_RECOVER );
    victim->position = POS_STUNNED;

    stop_fighting( victim, true );
    victim->position = POS_STUNNED;

    if ( already_stunned )
        return;

    if ( ch != NULL && ch != victim )
    {
        act( "{0C$N flashes bright red as the darkness around $M shatters!{00 The fight breaks off at one hit point. Other attacks can wound $M, but now you must wield the Silver Arrow and type SHOOT GANON!",
             ch, NULL, victim, TO_CHAR );
        act( "{0C$N flashes bright red as the darkness around $M shatters!{00 The fight breaks off. Only SHOOT GANON with the wielded Silver Arrow can finish $M.",
             ch, NULL, victim, TO_NOTVICT );
    }
    else
    {
        act( "{0C$n flashes bright red as the darkness around $m shatters!{00 The fight breaks off at one hit point. Wield the Silver Arrow and type SHOOT GANON to finish $m.",
             victim, NULL, NULL, TO_ROOM );
    }
}

/*
 * An instant kill -- a fatality, Farslay, a death ray -- is one hard blow
 * to Ganon or Gohma, never their death: to Ganon a thirty-fifth of his
 * health, to the others a tenth. Ganon
 * brought to one hit point by it is stunned as any blow leaves him, and
 * still wants the Silver Arrow; Gohma still wants an arrow at her eye.
 * Farslay read from anywhere in the world used to stun Ganon outright at
 * full health, and a thief's backstab fatality killed Gohma with no arrow
 * at all. Staff SLAY is the override
 * (raw_kill_internal's bypass), and a death damage() has already judged
 * by these same rules arrives with the bypass too.
 */
bool hyrule_defies_instant_death( CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim) && victim->pIndexData != NULL
        && ( is_hyrule_ganon(victim)
          || victim->pIndexData->vnum == HYRULE_GOHMA_VNUM
          || victim->pIndexData->vnum == HYRULE_ANCIENT_AQUAMENTUS_VNUM
          || victim->pIndexData->vnum == HYRULE_ASHEN_GLEEOK_VNUM
          /* And whatever nothing can harm just now -- an unshrunk
             digdogger, a patra inside its ring, a bubble or blade trap
             (review, 2026-11-13): a backstab fatality or Farslay killed
             one the poison tick was already refused (audit, 2026-11-10). */
          || hyrule_shrugs_off(victim) );
}

static bool hyrule_instant_kill_resisted( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int share;

    if ( !hyrule_defies_instant_death(victim) )
        return false;

    /* Not even the hard blow: nothing harms it yet. */
    if ( hyrule_shrugs_off(victim) )
    {
        act( "$n is untouched: nothing can harm $m as $e is.", victim, NULL, NULL, TO_ROOM );
        return true;
    }

    share = UMAX( 1, victim->max_hit / ( is_hyrule_ganon(victim)
                                         ? HYRULE_GANON_INSTANT_KILL_DIVISOR
                                         : HYRULE_INSTANT_KILL_DIVISOR ) );
    if ( is_hyrule_ganon(victim) )
    {
        if ( !is_stunned_hyrule_ganon(victim) )
            victim->hit = UMAX( 1, victim->hit - share );
        if ( victim->hit <= 1 )
            reform_hyrule_ganon( ch, victim );
        else
            act( "$n reels from the blow, but the darkness binds $m to life!",
                 victim, NULL, NULL, TO_ROOM );
        return true;
    }

    victim->hit = UMAX( 1, victim->hit - share );
    if ( victim->position <= POS_STUNNED )
        victim->position = victim->fighting != NULL ? POS_FIGHTING : POS_STANDING;
    if ( victim->pIndexData->vnum == HYRULE_GOHMA_VNUM )
        act( "$n reels, and $s armored eye snaps shut: only an arrow can finish $m.",
             victim, NULL, NULL, TO_ROOM );
    else if ( victim->pIndexData->vnum == HYRULE_ASHEN_GLEEOK_VNUM )
        act( "$n reels from the blow, but its heads hold it to life: it must be worn down.",
             victim, NULL, NULL, TO_ROOM );
    else
        act( "$n reels from the blow, but will not fall to it: $e must be worn down.",
             victim, NULL, NULL, TO_ROOM );
    return true;
}

static int hyrule_dungeon_entrance( int room_vnum )
{
    static const int first_rooms[] =
        { 30400, 30418, 30436, 30455, 30476, 30500, 30526, 30560, 30587 };
    static const int last_rooms[] =
        { 30417, 30435, 30454, 30475, 30499, 30525, 30559, 30586, 30645 };
    static const int entrances[] =
        { 30401, 30418, 30437, 30456, 30476, 30501, 30527, 30562, 30590 };
    int index;

    for ( index = 0; index < 9; index++ )
        if ( room_vnum >= first_rooms[index] && room_vnum <= last_rooms[index] )
            return entrances[index];
    return 0;
}

/* Which Hyrule enemy a mobile is, whatever band it was generated for. */
static int hyrule_enemy_kind( int vnum )
{
    if ( vnum >= HYRULE_TIER_FIRST && vnum <= HYRULE_TIER_LAST )
        return HYRULE_KIND_BASE + ( vnum - HYRULE_TIER_FIRST ) / 10;
    return vnum;
}

static void apply_hyrule_contact_effect( CHAR_DATA *ch, CHAR_DATA *victim )
{
    OBJ_DATA *equipment;
    ROOM_INDEX_DATA *destination;
    int attacker_vnum;
    int entrance_vnum;

    if ( !IS_NPC(ch) || IS_NPC(victim) || ch->pIndexData == NULL
    ||   victim->in_room == NULL || victim->hit < 1 )
        return;

    attacker_vnum = hyrule_enemy_kind( ch->pIndexData->vnum );
    /* A like like eats the Magical Shield and nothing else, as on the NES
       (UpdateLikeLike, Z_04.asm ~6886, clears InvMagicShield). It used to
       dissolve whatever shield was worn -- a guardian's, the Mirror Shield,
       a rare piece from outside Hyrule -- with no way back. The Magical
       Shield is a shop's, sold again for 90 to 160 gold. */
    if ( ( attacker_vnum == HYRULE_LIKE_LIKE_VNUM
        || attacker_vnum == HYRULE_BLUE_LIKE_LIKE_VNUM )
    &&   number_percent() <= 8
    &&   ( equipment = get_eq_char(victim, WEAR_SHIELD) ) != NULL )
    {
        if ( equipment->pIndexData != NULL
        &&   IS_HYRULE_MAGICAL_SHIELD(equipment->pIndexData->vnum) )
        {
            act( "$n engulfs $p and dissolves it!", ch, equipment, victim, TO_NOTVICT );
            act( "$n engulfs and dissolves your $p!", ch, equipment, victim, TO_VICT );
            extract_obj( equipment );
        }
        else
        {
            act( "$n's maw closes on $p, then lets it go: it is not what a "
                 "like like eats.", ch, equipment, victim, TO_VICT );
        }
        return;
    }

    if ( attacker_vnum == HYRULE_BUBBLE_VNUM && number_percent() <= 12
    &&   ( equipment = get_eq_char(victim, WEAR_WIELD) ) != NULL )
    {
        /* This knocks a weapon out of a hand, which is a disarm whatever
           it is called, so a warrior's grip gets its say. */
        if ( heros_grip_holds( victim ) )
        {
            act( "$n's touch numbs your hands, but you keep your grip on "
                 "$p!", ch, equipment, victim, TO_VICT );
            act( "$n's touch numbs $N's hands, but $N does not let go.",
                 ch, equipment, victim, TO_NOTVICT );
            return;
        }

        /* A weapon that cannot be taken off stays where it is. */
        if ( IS_OBJ_STAT( equipment, ITEM_NOREMOVE ) )
        {
            act( "$n's touch numbs your hands, but $p will not leave them.",
                 ch, equipment, victim, TO_VICT );
            return;
        }
        unequip_char( victim, equipment );
        act( "$n's touch numbs your hands, knocking $p out of use!",
             ch, equipment, victim, TO_VICT );
        act( "$n's touch knocks $N's $p out of use!",
             ch, equipment, victim, TO_NOTVICT );
        return;
    }

    if ( attacker_vnum != HYRULE_WALLMASTER_VNUM || number_percent() > 10 )
        return;

    entrance_vnum = hyrule_dungeon_entrance( victim->in_room->vnum );
    destination = get_room_index( entrance_vnum );
    if ( destination == NULL )
        return;

    act( "$n seizes $N and drags $M into the ceiling!", ch, NULL, victim, TO_NOTVICT );
    act( "$n seizes you and drags you back through the labyrinth!", ch, NULL, victim, TO_VICT );
    stop_fighting( victim, true );
    char_from_room( victim );
    char_to_room( victim, destination );
    do_look( victim, "auto" );
}
/*
 * Control the fights going on.
 * Called periodically by update_handler.
 */
void violence_update( void )
{
    CHAR_DATA *ch;
/*    CHAR_DATA *ch_next;*/
    CHAR_DATA *victim;
    LIST_ITERATOR iter;

    violence_round++;   /* each player's share of Ganon a round */

    /* Stage 3a's round effects count for everyone, in a fight or out of
       one: an escape's whole point is that the fight is over
       (abilities_hero.c). */
    round_effects_pulse( );
    /* A smoke cloud fills its room for rounds (abilities_trick.c). */
    smoke_rooms_pulse( );

    FOR_EACH_CHARACTER( iter, ch )
    {
        /*ch_next = ch->next;*/

	/* An opponent already freed is caught, logged and let go, never
	   swung at (memguard.c). */
	if ( !memguard_fighting_ok( ch ) )
	    continue;
	if ( ( victim = ch->fighting ) == NULL || ch->in_room == NULL )
	    continue;

	/* Round-length affects count down a round (abilities_round.c):
	   only for a character in a fight, which this is. */
	round_effects_update( ch );

	/* A player's fight ledger looks at their hit points every round, so
	   a heal and a direct loss inside one round are not taken as one
	   net change (playlog.c, log/progress.tsv). */
	fight_ledger_observe( ch );

	/* A benchmark run in the training yard ends itself after the
	   number of rounds it was given.  Asked before any blow of the
	   round -- the round's own strikes below included (review, Dec 4,
	   2026) -- so the run is exactly that many rounds long and two
	   readings are comparable. */
	if ( dummy_round_limit( ch, victim ) )
	    continue;

	/* Carried into a safe room together -- a river, a flood -- two
	   fighters went on fighting for ever, every blow refused. Before
	   the round's strikes too: Ascendance and a set's spell landed in a
	   safe room before this stopped the fight. */
	if ( IS_SET(ch->in_room->room_flags, ROOM_SAFE) )
	{
	    stop_fighting( ch, false );
	    continue;
	}

	/* Bladestorm sweeps once a round; what it kills ends the fight. */
	hero_round_strikes( ch );
	/* Ascendance's extra blow, through one_hit (abilities_mind.c). */
	ascendance_round_strike( ch );
	/* A dungeon boss's affixes: fire, drain, summons, frenzy (dungeon.c). */
	dungeon_boss_round( ch );
	/* A full item set's spell, now and then (dungeon_sets.c). */
	dungeon_set_round( ch );
	if ( ( victim = ch->fighting ) == NULL || ch->in_room == NULL )
	    continue;

	/* A training dummy told not to fight back stands and takes it:
	   it stays in the fight, so the player's blows keep landing, but
	   it never swings. */
	if ( dummy_holds_fire( ch ) )
	    continue;

	if ( IS_AWAKE(ch) && ch->in_room == victim->in_room )
	{
	    /* A mobile's rounds in its encounter (log/progress.tsv), to hold
	       a prediction in rounds to the fight it was about. */
	    if ( IS_NPC(ch) && ch->encounter_seq > 0 )
		ch->enc_rounds++;
	    /* One of these is a round to the fight meter, as it is to the
	       training dummy's report, so the two figures agree. */
	    if ( !IS_NPC(ch) && ch->pcdata != NULL
	    &&   ch->pcdata->meter_active )
		ch->pcdata->meter_rounds++;
	    multi_hit( ch, victim, TYPE_UNDEFINED );
	    /* A vampiric weapon moves its wielder quietly, mid-swing, where
	       nothing can be taken off; the round's end is where gear that
	       will not follow them across a line comes off (alignment.c). */
	    if ( !IS_NPC(ch) && ch->in_room != NULL )
		alignment_check_gear( ch );
	}
	else
	    stop_fighting( ch, false );

	if ( ( victim = ch->fighting ) == NULL )
	    continue;

	/*
	 * See if any others join the fray.
	 */
	check_assist(ch,victim);
    }

    return;
}

void btick_update(void)
{
    CHAR_DATA *ch;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, ch )
    {
        if (IS_NPC(ch)) continue;

        if (ch->battleticks > 0) {
            ch->battleticks--;

            if (ch->battleticks <= 0) {
                send_to_char("You feel safer.\n\r",ch);
                ch->battleticks = 0;
            }
        }
    }
    return;
}


/* added by Eclipse */
bool check_aggrostab( CHAR_DATA *ch, CHAR_DATA *victim)
{
   int chance = 0;

    if (IS_NPC(ch) )
	return false;

    if(ch->pcdata->learned[gsn_aggrostab] < 1)
	return false;

    chance = ch->pcdata->learned[gsn_aggrostab] / 2;

    if ( number_percent( ) >= chance + victim->level - ch->level )
	return false;

    act( "$n rushes up to $N and attacks!", ch, NULL, victim, TO_ROOM );
    act( "You rush up to $N and attack!", ch, NULL, victim, TO_CHAR);
    check_improve(ch,gsn_aggrostab,true,6);
    return true;
}

/* added by Eclipse */
void aggrostab( CHAR_DATA *ch, CHAR_DATA *victim )
{
  if ( victim->fighting != NULL )
        {
         multi_hit( ch, victim, TYPE_UNDEFINED);
         return;
        }

  if(ch->class == 2 || ch->pcdata->guild == GUILD_THIEF)
	{
	  if(ch->pcdata->learned[gsn_backstab] > 1)
	    { /* better chance if full thief */
		 if( ch->pcdata->guild == GUILD_THIEF
		    &&  ch->class == 2)
		   {   /* can't BS if fighting */
			if(ch->position != POS_FIGHTING)
			  {
			   if( number_percent () > 40)
				 do_backstab( ch, victim->name );
			   else
				multi_hit( ch, victim, TYPE_UNDEFINED);
			   return;
			  }
			 else
			   multi_hit( ch, victim, TYPE_UNDEFINED);
			return;
		   }
		 else
		   {
			multi_hit( ch, victim, TYPE_UNDEFINED);
			return;
		   }
	    }
	  else /* for multi thief */
	    {
		 if( number_percent () > 60)
		   {
			if(ch->position != POS_FIGHTING)
			   do_backstab( ch, victim->name );
			else
			  multi_hit( ch, victim, TYPE_UNDEFINED);
			return;
		   }
		 else
		   multi_hit( ch, victim, TYPE_UNDEFINED);
		 return;
	    }
	}

   /* for all classes with skill */
   multi_hit( ch, victim, TYPE_UNDEFINED);
   return;
}

/* for auto assisting */
void check_assist(CHAR_DATA *ch,CHAR_DATA *victim)
{
    CHAR_DATA *rch, *rch_next;

    for (rch = ch->in_room->people; rch != NULL; rch = rch_next)
    {
	rch_next = rch->next_in_room;

	if ( victim->in_room == NULL ) return;  /* victim died in a prior iteration */

	/* A cowering mobile joins nothing (Intimidating Roar,
	   abilities_hero.c). */
	if (IS_AWAKE(rch) && rch->fighting == NULL && !is_cowering(rch))
	{

	    /* quick check for ASSIST_PLAYER */
	    if (!IS_NPC(ch) && IS_NPC(rch)
	    && IS_SET(rch->off_flags,ASSIST_PLAYERS)
	    &&  rch->level + 6 > victim->level)
	    {
		do_emote(rch,"screams and attacks!");
		multi_hit(rch,victim,TYPE_UNDEFINED);
		if ( victim->in_room == NULL ) return;  /* victim killed */
		continue;
	    }

	    /* PCs next */
	    if (!IS_NPC(ch) || IS_AFFECTED(ch,AFF_CHARM))
	    {
		/* Not one who has just escaped the fight (abilities_hero.c). */
		if ( ( (!IS_NPC(rch) && IS_SET(rch->act,PLR_AUTOASSIST)
		        && !escape_grace_holds(rch))
		||     IS_AFFECTED(rch,AFF_CHARM))
		&&   is_same_group(ch,rch) )
		{
		    multi_hit (rch,victim,TYPE_UNDEFINED);
		    if ( victim->in_room == NULL ) return;  /* victim killed */
		}

		continue;
	    }

	    /* now check the NPC cases */

	    if (IS_NPC(ch) && !IS_AFFECTED(ch,AFF_CHARM))
	    {
		if ( (IS_NPC(rch) && IS_SET(rch->off_flags,ASSIST_ALL))

		||   (IS_NPC(rch) && rch->race == ch->race
		   && IS_SET(rch->off_flags,ASSIST_RACE))

		||   (IS_NPC(rch) && IS_SET(rch->off_flags,ASSIST_ALIGN)
		   &&   ((IS_GOOD(rch)    && IS_GOOD(ch))
		     ||  (IS_EVIL(rch)    && IS_EVIL(ch))
		     ||  (IS_NEUTRAL(rch) && IS_NEUTRAL(ch))))

		||   (rch->pIndexData == ch->pIndexData
		   && IS_SET(rch->off_flags,ASSIST_VNUM)))

		{
		    CHAR_DATA *vch;
		    CHAR_DATA *target;
		    int number;

		    if (number_bits(1) == 0)
			continue;

		    target = NULL;
		    number = 0;
                    for (vch = ch->in_room->people; vch; vch = vch->next_in_room)
                    {
                        if (can_see(rch,vch)
			&&  is_same_group(vch,victim)
			&&  !escape_grace_holds(vch)
			&&  number_range(0,number) == 0)
			{
			    target = vch;
			    number++;
			}
		    }

		    if (target != NULL)
		    {
			do_emote(rch,"screams and attacks!");
			multi_hit(rch,target,TYPE_UNDEFINED);
		    }
		}
	    }
	}
    }
}


/*
 * Do one group of attacks.
 */
void multi_hit( CHAR_DATA *ch, CHAR_DATA *victim, int dt )
{
    int     chance, sn, dual;
    char buf[MAX_STRING_LENGTH];

    /* Every swing funnels through here, so it is the one place that
       needs to know a melded character has just given themselves
       away. */
    shadowmeld_on_attack( ch );

    /* decrement the wait */
    if (ch->desc == NULL)
	ch->wait = UMAX(0,ch->wait - PULSE_VIOLENCE);


    /* no attacks for stunnies -- just a check */
    if (ch->position < POS_RESTING)
	return;

    /* The treasure goblin never strikes back, nor a dungeon's treasure
       runner or merchant (dungeon_events.c). */
    if ( is_treasure_goblin( ch ) || dungeon_event_harmless( ch ) )
	return;

    /* A Normal dungeon's member alone on floors 1-3 is struck by one
       creature at a time; the rest wait their turn (dungeon.c). */
    if ( dungeon_waits_turn( ch, victim ) )
	return;

    if( IS_AFFECTED2(ch, AFF2_STUNNED) )
    {
	 if( !check_recover(ch) )
	   return;
    }

    /* WIMPY AFK: before the round's swings, so a blow that is parried,
       blocked or dodged -- which never reaches damage() -- is still an
       attack the AFK player gets out of. */
    if ( afk_escape_attack( victim, ch ) && victim->in_room != ch->in_room )
	return;

    if (IS_NPC(ch))
    {
	mob_hit(ch,victim,dt);
	return;
    }

    one_hit( ch, victim, dt );

    if (ch->fighting != victim)
	return;

    if (IS_AFFECTED(ch,AFF_HASTE))
    {
	  one_hit(ch,victim,dt);
	  if (ch->fighting != victim)
	      return;
    }

	 /* F3: divine protection counter-attacks the attacker -- with the
	    victim's own blow, and only from a victim awake and in reach.
	    It passed on the attacker's dt, so the counter to a backstab or
	    a smite was itself a backstab or a smite, multiplier and all,
	    and it came from a stunned or sleeping victim alike (audit,
	    2026-10-22). */
	 if( IS_AFFECTED2( victim, AFF2_DIVINE_PROT )
	 &&  victim->position > POS_SLEEPING
	 &&  victim->in_room == ch->in_room
	 &&  number_percent () > 5)
	 {
		one_hit(victim,ch,TYPE_UNDEFINED);
	 	if (ch->fighting != victim)
	 	    return;
	 }
  	one_hit(ch,victim,dt);

	if (ch->fighting != victim)
	    return;

	if (IS_IMMORTAL(ch))
	{
	    one_hit(ch,victim,dt);
	    if (ch->fighting != victim) return;
	    one_hit(ch,victim,dt);
	    if (ch->fighting != victim) return;
	    one_hit(ch,victim,dt);
	    if (ch->fighting != victim) return;
	}

    if ( IS_AFFECTED2(ch,AFF2_FORCE_SWORD) && number_percent () > 70)
	damage(ch,victim,dice(ch->level/2,8),skill_lookup("force sword"), DAM_ENERGY);

    if ( ch->fighting != victim || dt == gsn_backstab )
	return;

    chance = get_skill(ch,gsn_second_attack)/2;
    if ( number_percent( ) < chance )
    {
	one_hit( ch, victim, dt );
	check_improve(ch,gsn_second_attack,true,5);
	if ( ch->fighting != victim )
	    return;
    }

    if( (dual = get_skill(ch,gsn_dual_wield) ) > 0  )
    {
      sn = get_dual_sn(ch);

/*      if(sn != NULL)*/

/* The above line commented out because it gives a pointer error
   so I replaced it with the if statement shown below - Rico */

        if (sn)
	chance = (dual + get_weapon_skill(ch,sn) ) / 5;
      else
	chance = -1;

      if (get_eq_char(ch,WEAR_SHIELD) == NULL
      || get_eq_char(ch,WEAR_SHIELD)->item_type != ITEM_WEAPON)
      chance = 0;

      if( number_percent() < chance)
      {
       send_to_char("You find an opening and bring your second weapon in!\n\r",ch);
       act("$n tries to hit you with $s second weapon!",ch,
		   NULL,victim,TO_VICT);
       act("$n swings at $N with $s second weapon!",ch,NULL,victim,TO_NOTVICT);
       one_hit(ch,victim,gsn_dual_wield);
       check_improve(ch,gsn_dual_wield,true,5);
       if(ch->fighting != victim)
	 return;
       }

    }


    /* Tail attack for saurians, coded on 12/28/97 by Ricochet */

    if(ch->race == 5 && number_percent() > 86)
    {
       if (!IS_NPC(victim))
       snprintf(buf, sizeof(buf),"You slam into %s with your tail!\n\r",victim->name);
       else
       snprintf(buf, sizeof(buf),"You slam into %s with your tail!\n\r",victim->short_descr);
       send_to_char(buf,ch);
       act("$n tries to hit you with $s tail!",ch,NULL,victim,TO_VICT);
       act("$n tries to hit $N with $s tail!",ch,NULL,victim,TO_NOTVICT);
       one_hit(ch,victim,TYPE_HIT);
       if (ch->fighting != victim)
	   return;
    }


    chance = get_skill(ch,gsn_third_attack)/4;
    if ( number_percent( ) < chance )
    {
      /* A destruction attempt replaces the third blow only when it
         shatters the victim's weapon. When the check passed and the
         quarter roll did not, the blow used to be lost outright -- three
         times in four -- so learning destruction cost a warrior most of
         their third attacks (review, 2026-10-26). */
      bool destroyed = false;

      if( ( (chance = 1 + ch->pcdata->learned[gsn_destruction]/10
	    - victim->level/10 ) > 0)
	 && number_percent () - get_curr_stat(ch,STAT_STR)/5 < chance
	 && dice(1,100) < 25 )
	destroyed = destroy( ch, victim );

      if ( !destroyed )
      {
	one_hit( ch, victim, dt );
	check_improve(ch,gsn_third_attack,true,6);
      }
	if ( ch->fighting != victim )
	  return;
    }

    return;
}

/* procedure for all mobile attacks */
void mob_hit (CHAR_DATA *ch, CHAR_DATA *victim, int dt)
{
    int chance,number;
    int keep_track = 0;
    CHAR_DATA *vch, *vch_next, *help;
    MOB_INDEX_DATA *pMobIndex = NULL;
    OBJ_DATA *second = NULL;
    LIST_ITERATOR iter;

    one_hit(ch,victim,dt);

    if (ch->fighting != victim)
	return;

    /* Area attack -- BALLS nasty! */

    if (IS_SET(ch->off_flags,OFF_AREA_ATTACK))
    {
        for (vch = ch->in_room->people; vch != NULL; vch = vch_next)
        {
            vch_next = vch->next_in_room;
	    if ((vch != victim && vch->fighting == ch))
		one_hit(ch,vch,dt);
	}
    }

    if (IS_AFFECTED(ch,AFF_HASTE) || IS_SET(ch->off_flags,OFF_FAST))
	one_hit(ch,victim,dt);

    if (ch->fighting != victim || dt == gsn_backstab )
	return;

    chance = get_skill(ch,gsn_second_attack)/2;
    if (number_percent() < chance)
    {
	one_hit(ch,victim,dt);
	if (ch->fighting != victim)
	    return;
    }

    chance = get_skill(ch,gsn_third_attack)/4;
    if (number_percent() < chance)
    {
	  one_hit(ch,victim,dt);
	if (ch->fighting != victim)
	    return;
    }

    if(( second = get_eq_char(ch,WEAR_SHIELD) ) != NULL)
    {
    if(second->item_type == ITEM_WEAPON)
    {
    chance = get_skill(ch,gsn_dual_wield)/5;
    if( number_percent() < chance)
    {
      send_to_char("You find an opening and bring your second weapon in!\n\r",ch);
      act("$n tries to hit you with $s second weapon!",ch,
	  NULL,victim,TO_VICT);
      act("$n tries to hit $N with $s second weapon!",ch,NULL,victim,TO_NOTVICT);
     one_hit(ch,victim, gsn_dual_wield);
      if(ch->fighting != victim)
	 return;
    }
    }
    }

    /* oh boy!  Fun stuff! */

    if (ch->wait > 0)
	return;

    number = number_range(0,2);
    /* now for the skills */

    number = number_range(0,8);

    switch(number)
    {
    case (0) :
	if (IS_SET(ch->off_flags,OFF_BASH))
	    do_bash(ch,"");
	break;

    case (1) :
	if (IS_SET(ch->off_flags,OFF_BERSERK) && !IS_AFFECTED(ch,AFF_BERSERK))
	    do_berserk(ch,"");
	break;


    case (2) :
	if (IS_SET(ch->off_flags,OFF_DISARM)
	|| (get_weapon_sn(ch) != gsn_hand_to_hand
	&& (IS_SET(ch->act,ACT_WARRIOR)
	||  IS_SET(ch->act,ACT_THIEF))))
	{
	  if( ( (chance = get_skill(ch,gsn_destruction)
	       - victim->level/10 ) > 0)
	      && number_percent () < chance)
		destroy(ch,victim);
	  else
	    do_disarm(ch,"");
	}
	break;

    case (3) :
	if (IS_SET(ch->off_flags,OFF_KICK))
	    do_kick(ch,"");
	break;

    case (4) :
	if (IS_SET(ch->off_flags,OFF_KICK_DIRT))
	    do_dirt(ch,"");
	break;

    case (5) :
	if (IS_SET(ch->off_flags,OFF_TAIL))
	    one_hit(ch,victim,dt);
	break;

    case (6) :
	if (IS_SET(ch->off_flags,OFF_TRIP))
	    do_trip(ch,"");
	break;

    case (7) :
	if (IS_SET(ch->off_flags,OFF_CRUSH))
	    one_hit(ch,victim,dt);
	    /* do_crush(ch,"") */ ;
	break;
    case (8):
	if (IS_SET(ch->off_flags, OFF_SUMMONER) )
	{
	  int pick_one;

          FOR_EACH_CHARACTER( iter, vch )
          {

            if ( vch->in_room == NULL )
              continue;

	    if ( vch->in_room == ch->in_room )
	    {
	      if( IS_SET(vch->off_flags, NEEDS_MASTER) )
		keep_track += 1;
	    }
	    continue;
	  }
	  if(keep_track < 4)
	  {

	    pick_one = number_range(1,4);
	    switch ( pick_one )
	    {
	     case 1: pMobIndex = get_mob_index( 71 );
		     break;
	     case 2: pMobIndex = get_mob_index( 72 );
		     break;
	     case 3: pMobIndex = get_mob_index( 73 );
		     break;
	     case 4: pMobIndex = get_mob_index( 74 );
		     break;
	    }

	    if ( pMobIndex == NULL ) break;
	    help = create_mobile ( pMobIndex );
	    if ( help == NULL ) break;  /* F2: guard against missing mob vnum */
	    char_to_room( help, ch->in_room );
	    help->level = sh_int_clamp( victim->level - 5 );
	    if(victim->level < 51 )
	     {
	       help->max_hit = pool_scale( victim->max_hit, 3, 2, POOL_MAX );
	       help->hit = help->max_hit;
	     }
	    else
	     {
	       help->max_hit = pool_scale( victim->max_hit, 3, 1, POOL_MAX );
	       help->hit = help->max_hit;
	     }
	     help->timer = 350;
	    if(pick_one <=2)
   act("<< $n cry's out and something materializes from the ABYSS! >>",
		  ch, NULL, victim, TO_ROOM );
	    else
act( "<< A portal opens beside $n and a creature of HORROR comes out! >>",
		  ch, NULL, victim, TO_ROOM );
	    one_hit(help,victim,dt);

	  }
	}
	break;

    }
}


/*
 * Hit one guy once.
 */
void one_hit( CHAR_DATA *ch, CHAR_DATA *victim, int dt )
{
    OBJ_DATA *wield;
    int victim_ac;
    int thac0;
    int thac0_00;
    int thac0_32;
    int dam;
    int diceroll;
    int sn,skill;
    int dam_type;
    ROOM_INDEX_DATA *struck_in;
    bool landed;

    sn = -1;


    /* F1: NULL checks before any dereference */
    if ( ch == NULL || victim == NULL || victim == ch )
	return;

    /*
     * Can't beat a dead char!
     * Guard against weird room-leavings.
     */
    if ( victim->position == POS_DEAD || ch->in_room != victim->in_room )
	return;

    /*
     * Figure out the type of damage message.
     */

      if(dt == gsn_dual_wield )
	 wield = get_eq_char(ch, WEAR_SHIELD);
      else
	 wield = get_eq_char( ch, WEAR_WIELD );

    if ( dt == TYPE_UNDEFINED )
    {
	dt = TYPE_HIT;
	if ( wield != NULL && wield->item_type == ITEM_WEAPON )
	    dt += wield->value[3];
	else
	    dt += ch->dam_type;
    }

    if (dt < TYPE_HIT)
	if (wield != NULL)
	    dam_type = attack_table[wield->value[3]].damage;
	else
	    dam_type = attack_table[ch->dam_type].damage;
    else
	dam_type = attack_table[dt - TYPE_HIT].damage;

    if (dam_type == -1)
	dam_type = DAM_BASH;

    /* get the weapon skill */
    sn = dt == gsn_dual_wield ? get_dual_sn(ch) : get_weapon_sn(ch);
    skill = get_weapon_skill(ch,sn);
    if ( is_hyrule_ganon(victim)
    &&   is_silver_arrow_attack(ch, dt) )
        skill = UMAX(skill, HYRULE_SILVER_ARROW_GANON_SKILL);

    /*
     * Calculate to-hit-armor-class-0 versus armor.
     */
    if ( IS_NPC(ch) )
    {
	thac0_00 = 20;
	thac0_32 = -4;   /* as good as a thief */
	if (IS_SET(ch->act,ACT_WARRIOR))
	    thac0_32 = -10;
	else if (IS_SET(ch->act,ACT_THIEF))
	    thac0_32 = -4;
	else if (IS_SET(ch->act,ACT_CLERIC))
	    thac0_32 = 2;
	else if (IS_SET(ch->act,ACT_MAGE))
	    thac0_32 = 6;
    }
    else
    {
	thac0_00 = class_table[ch->class].thac0_00;
	thac0_32 = class_table[ch->class].thac0_32;
    }

    thac0  = interpolate( ch->level, thac0_00, thac0_32 );

    thac0 -= GET_HITROLL(ch) * skill/100;
    thac0 += 5 * (100 - skill) / 100;

    /* A backstab or smite is aimed: the better known, the surer
       (strike_thac0_bonus; the stock line rewarded knowing it less). */
    if (dt == gsn_backstab)
	thac0 -= strike_thac0_bonus( get_skill(ch,gsn_backstab) );
    if (dt == gsn_smite)
        thac0 -= strike_thac0_bonus( get_skill(ch,gsn_smite) );
    if (dt == gsn_circle)
        thac0 -= strike_thac0_bonus( get_skill(ch,gsn_circle) );

    switch(dam_type)
    {
	case(DAM_PIERCE):victim_ac = GET_AC(victim,AC_PIERCE)/10;       break;
	case(DAM_BASH):  victim_ac = GET_AC(victim,AC_BASH)/10;         break;
	case(DAM_SLASH): victim_ac = GET_AC(victim,AC_SLASH)/10;        break;
	default:         victim_ac = GET_AC(victim,AC_EXOTIC)/10;       break;
    };

    if (victim_ac < -17)
	victim_ac = (victim_ac + 17) / 5 - 17;

    if ( !can_see( ch, victim ) )
	victim_ac -= 4;

    if ( victim->position < POS_FIGHTING)
	victim_ac += 4;

    if (victim->position < POS_RESTING)
	victim_ac += 6;

    if ((ch->level < 5) && IS_NPC(victim))
        victim_ac += 1;

    if ((ch->level < 10) && IS_NPC(victim))
        victim_ac += 1;

    /*
     * The moment of excitement!
     */
    while ( ( diceroll = number_bits( 5 ) ) >= 20 )
	;

    if ( ( diceroll == 0 || ( diceroll != 19 && diceroll < thac0 - victim_ac ) )
      && dt != gsn_dual_wield )
    {
	/* Miss. */
	damage( ch, victim, 0, dt, dam_type );
	tail_chain( );
	return;
    }

    /*
     * Hit.
     * Calc damage.
     */
    if ( IS_NPC(ch) && (!ch->pIndexData->new_format || wield == NULL))
	if (!ch->pIndexData->new_format)
	{
	    dam = number_range( ch->level / 2, ch->level * 3 / 2 );
	    if ( wield != NULL )
		dam += dam / 2;
	}
	else
	    dam = dice(ch->damage[DICE_NUMBER],ch->damage[DICE_TYPE]);

    else
    {
	if (sn != -1)
	    check_improve(ch,sn,true,5);
	if ( wield != NULL )
	{
	    dam = dice(wield->value[1],wield->value[2]) * skill/100;

	    if (get_eq_char(ch,WEAR_SHIELD) == NULL)  /* no shield = more */
		dam = dam * 21/20;
	}
	else
	{
	    if(ch->class == CLASS_MONK)
	      dam = number_range( 1 + ch->level + 4 * skill/100, 2 * ch->level * skill/100);
	    else
	      dam = number_range( 1 + 4 * skill/100, 2 * ch->level/3 * skill/100);

	}
    }

    /*
     * Bonuses.
     */

    if ( !IS_AWAKE(victim) )
	dam *= 2;
    else if (victim->position < POS_FIGHTING)
	dam = dam * 3 / 2;

    if ( dt == gsn_backstab && wield != NULL) {
	if ( wield->value[0] != 2 )
	    dam *= 2 + ch->level / 15;
	else
	    dam *= 2 + ch->level / 10;
    }

    /* Circle: a backstab mid-fight, at half the multiplier; the
       headsman's blow grows with what the foe has lost (combat_rules.c). */
    if ( dt == gsn_circle && wield != NULL )
	dam *= circle_multiplier( ch->level, wield->value[0] == 2 );
    if ( dt == gsn_headsmans_blow )
	dam = (int) ( (long long) dam * headsman_percent( victim->hit, victim->max_hit ) / 100 );

    if ( (dt != gsn_backstab) && (dt != gsn_circle)
    &&   (get_skill(ch,gsn_enhanced_damage) > 0) )
    {
        diceroll = number_percent();
        if (diceroll <= get_skill(ch,gsn_enhanced_damage))
        {
            check_improve(ch,gsn_enhanced_damage,true,6);
            dam += dam * diceroll/200;
        }
    }

    if ( dt == gsn_smite && wield != NULL )
    { switch(wield->value[0])
      { case WEAPON_SWORD: dam += dice(wield->value[1],wield->value[2]) * skill/125;
                           if (ch->level > 30) dam += dice(wield->value[1],wield->value[2]) * skill/125;
                           if (ch->level > 50) dam += dice(wield->value[1],wield->value[2]) * skill/125;
                           break;
        case WEAPON_AXE:   ;
        case WEAPON_FLAIL: ;
        case WEAPON_MACE:  dam += dice(wield->value[1],wield->value[2]) * skill/150;
                           if (ch->level > 30) dam += dice(wield->value[1],wield->value[2]) * skill/150;
                           if (ch->level > 50) dam += dice(wield->value[1],wield->value[2]) * skill/150;
                           break;
        default:           break;
      }
    }

    /*
     * Weapon type flags (value[4]).  These are folded into dam here rather
     * than applied as a second damage() call the way stock ROM does it:
     * damage() has no clean "victim survived" return value, and raw_kill may
     * free the victim struct, so a follow-up call is a use-after-free waiting
     * to happen.  One damage() call also means check_immune still gets the
     * final damage type for free.
     *
     * Applied before damroll so an enchantment scales with the weapon's own
     * dice rather than with the wielder's damroll gear.
     */
    if ( wield != NULL && wield->item_type == ITEM_WEAPON )
    {
	/*
	 * Both elemental flags add damage, but only one can own the damage
	 * school.  Each converts a physical school only, so on a weapon
	 * flagged both ways (25022, 29250) flaming wins and frost still
	 * contributes its damage.
	 */
	if ( IS_WEAPON_STAT(wield,WEAPON_FLAMING) )
	{
	    dam += dam/10;
	    if ( dam_type == DAM_BASH || dam_type == DAM_PIERCE
	      || dam_type == DAM_SLASH )
		dam_type = DAM_FIRE;
	}

	if ( IS_WEAPON_STAT(wield,WEAPON_FROST) )
	{
	    dam += dam/10;
	    if ( dam_type == DAM_BASH || dam_type == DAM_PIERCE
	      || dam_type == DAM_SLASH )
		dam_type = DAM_COLD;
	}

	/*
	 * Vampiric drains rather than changing the damage school, so a
	 * vampiric weapon is not defeated by negative-energy immunity. The
	 * drink itself happens in damage(), from what the blow really takes
	 * (owner, 2026-10-22): it healed here, before parry, dodge, shield
	 * block or immunity, so a blow that did nothing still fed.
	 */
	if ( IS_WEAPON_STAT(wield,WEAPON_VAMPIRIC) )
	{
	    dam += dam/10;
	    vampiric_blow = true;
	}

	/* Sharp: frequent, modest.  Vorpal: rare, spiky. Neither boasts of
	   biting into a foe nothing can hurt -- an unshrunk digdogger, a
	   patra in its ring of eyes (owner, 2026-11-10: "bites deep" between
	   bounces off a digdogger read as damage done). */
	if ( IS_WEAPON_STAT(wield,WEAPON_SHARP)
	&&   !hyrule_shrugs_off( victim )
	&&   number_percent() <= skill/8 )
	{
	    dam += dam;
	    act( "$p bites deep into $N!", ch, wield, victim, TO_CHAR );
	    act( "$p bites deep into $N!", ch, wield, victim, TO_NOTVICT );
	    act( "$p bites deep into you!", ch, wield, victim, TO_VICT );
	}

	if ( IS_WEAPON_STAT(wield,WEAPON_VORPAL)
	&&   !hyrule_shrugs_off( victim )
	&&   number_percent() <= skill/20 )
	{
	    dam += 2 * dam;
	    act( "$p shears through $N with terrible force!",
		 ch, wield, victim, TO_CHAR );
	    act( "$p shears through $N with terrible force!",
		 ch, wield, victim, TO_NOTVICT );
	    act( "$p shears through you with terrible force!",
		 ch, wield, victim, TO_VICT );
	}
    }

    /* Weapon mastery: a warrior's or thief's own weapon damage grows with
       the level, more in the class's own guild (weapon_mastery_percent).
       Not a backstab, which multiplies itself above, and not damroll,
       added after, so gear does not run away with it. */
    if ( !IS_NPC(ch) && wield != NULL && dt != gsn_backstab && dt != gsn_circle
    &&   ( ch->class == CLASS_WARRIOR || ch->class == CLASS_THIEF ) )
	dam += dam * weapon_mastery_percent( ch->level,
	                                     ch->pcdata->guild == ch->class ) / 100;

    dam += GET_DAMROLL(ch) * UMIN(100,skill) /100;

    if ( dam <= 0 )
	dam = 1;

    /* A bite that landed on someone still standing; this read !damage(),
       which is true only of a blow that did not land. */
    struck_in = victim->in_room;
    landed = damage( ch, victim, dam, dt, dam_type );
    if ( landed && !gone_after_blow( victim, struck_in )
    &&  LYCANTHROPY_ENABLED
    &&  IS_NPC(ch) && IS_SET(ch->act2,ACT2_LYCANTH)
	&&  victim->were_shape.name == NULL)
    {
      int value;

      send_to_char("A wave of vertigo overwhelms your senses.\n\r",victim);
      value = dice(1,6);
      victim->were_shape.were_type      = value;
      victim->were_shape.name           = were_types[value].name;
      victim->were_shape.str            = were_types[value].str;
      victim->were_shape.dex	        = were_types[value].dex;
      victim->were_shape.con            = were_types[value].con;
      victim->were_shape.intel          = were_types[value].intel;
      victim->were_shape.wis	        = were_types[value].wis;
      victim->were_shape.hp	        = were_types[value].hp;
      victim->were_shape.can_carry      = were_types[value].can_carry;
      victim->were_shape.factor         = were_types[value].factor;
      victim->were_shape.mob_vnum       = were_types[value].mob_vnum;
    }
    tail_chain( );
    return;
}



/*
 * Inflict damage from a hit.
 */
/*
 * A landed blow's arithmetic, shared by damage() and CONSIDER
 * (blow_landed_expected) so the estimate cannot drift from the fight
 * (review, 2026-11-12: CONSIDER cut the armour first and the wards after,
 * and armour is a fixed cut, so a sanctuaried foe's blows read harder
 * than they land). The steps are combat_rules.h's; these add game state.
 */
_Static_assert( BLOW_NORMAL == IS_NORMAL && BLOW_IMMUNE == IS_IMMUNE
                && BLOW_RESISTANT == IS_RESISTANT && BLOW_VULNERABLE == IS_VULNERABLE,
                "combat_rules.h's immunity verdicts are check_immune's" );

/* The defender's armour against a blow of this type. */
static int blow_armor_ac( CHAR_DATA *victim, int dam_type )
{
    switch ( dam_type )
    {
    case DAM_PIERCE: return GET_AC( victim, AC_PIERCE );
    case DAM_BASH:   return GET_AC( victim, AC_BASH );
    case DAM_SLASH:  return GET_AC( victim, AC_SLASH );
    case DAM_NONE:   return 0;
    default:         return GET_AC( victim, AC_EXOTIC );
    }
}

/* The element a fire or frost shield on victim burns with, or -1. A
   character's own harm (poison, a brew) meets no shield of their own. */
static int blow_shield_element( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( ch == victim )
	return -1;
    if ( IS_AFFECTED2( victim, AFF2_FLAMING_HOT ) )
	return DAM_FIRE;
    if ( IS_AFFECTED2( victim, AFF2_FLAMING_COLD ) )
	return DAM_COLD;
    return -1;
}

/* Steps 1-4 of combat_rules.h: the wards (or a mental blow's psionic
   defences), the shield's own element, alignment, immunity. *immune is
   set when the victim is immune; it is never cleared here. */
static int blow_before_armor( CHAR_DATA *ch, CHAR_DATA *victim, int dam,
                              int dam_type, bool *immune, int *ward_permille )
{
    int verdict;

    if ( ward_permille != NULL )
	*ward_permille = 1000;
    if ( dam_type != DAM_MENTAL )
    {
	int wards = 0;
	int raw = dam;

	if ( IS_AFFECTED( victim, AFF_SANCTUARY ) )
	    wards |= BLOW_WARD_SANCTUARY;
	if ( IS_AFFECTED( victim, AFF_PROTECT ) )
	    wards |= BLOW_WARD_PROTECT;
	if ( IS_AFFECTED2( victim, AFF2_DIVINE_PROT ) )
	    wards |= BLOW_WARD_DIVINE;
	if ( IS_EVIL( ch ) )
	    wards |= BLOW_WARD_EVIL_FOE;
	dam = blow_ward_cut( dam, wards );
	/* A bulwark, never below WARD_FLOOR_PCT of the blow with the wards
	   (abilities_round.c); what they let through, for the absorbs. */
	dam = ability_bulwark_ward( victim, raw, dam );
	if ( ward_permille != NULL )
	    *ward_permille = blow_ward_permille( raw, dam );
    }
    else
	/* The same rule the mana and movement drains use, by gsn: the
	   names "psionic_armor" and "psychic_shield" matched no skill, so
	   only mindbar ever turned a mental blow (review, 2026-10-26). */
	dam = psionic_mental_reduce( victim, dam );

    dam = blow_element_shield( dam, dam_type == blow_shield_element( ch, victim ) );
    /* Holy and negative power by alignment tier (alignment.c). */
    dam = alignment_damage_mod( ch, victim, dam, dam_type );
    verdict = check_immune( victim, dam_type );
    if ( verdict == IS_IMMUNE )
	*immune = true;
    return blow_immunity_cut( dam, verdict );
}

/* What a fire or frost shield burns the striker ch for, of a blow of dam
   that landed: 60%, at ch's own immunity to the element and its Hyrule
   rings, and nothing on a Hyrule creature nothing can hurt yet. */
static int shield_burn( CHAR_DATA *ch, int dam, int dam_type1, bool *immune )
{
    int dam1 = blow_reflection( dam );
    int verdict = check_immune( ch, dam_type1 );

    if ( verdict == IS_IMMUNE )
	*immune = true;
    dam1 = blow_immunity_cut( dam1, verdict );
    dam1 = apply_hyrule_relic_damage_reduction( ch, dam1, dam_type1 );
    if ( hyrule_shrugs_off( ch ) )
	dam1 = 0;
    return dam1;
}

/*
 * The expected outcome of one landed blow of exactly dam, by damage()'s
 * own steps: what the victim loses (*landed) and what a shield on the
 * victim burns ch for (*burn). The armour roll is number_range(floor,
 * dam), every value equally likely, so it is averaged over that range
 * (past BLOW_SPAN_MAX values, sampled evenly across it). Not counted: the
 * special blows (Ganon's Silver Arrow, Hyrule's exact blows, the treasure
 * goblin's shares), staff invulnerability and the training dummy.
 */
#define BLOW_SPAN_MAX 4096
static void blow_outcome( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dam_type,
                          double *landed, double *burn )
{
    bool immune = false;
    int element = blow_shield_element( ch, victim );
    int ac = blow_armor_ac( victim, dam_type );
    int low, high, step, r, n = 0;
    double sum_landed = 0.0, sum_burn = 0.0;

    *landed = *burn = 0.0;
    if ( dam <= 0 )
	return;
    dam = blow_before_armor( ch, victim, dam, dam_type, &immune, NULL );
    if ( IS_NPC(victim) && element < 0 )
    {
	/* Nothing after the roll: its mean is the answer. */
	*landed = UMAX( 0.0, blow_armor_mean( dam, ac, true ) );
	return;
    }
    /* number_range( floor, dam ) for a blow over 1, as damage() rolls it;
       a floor at or above the blow is the floor. */
    high = dam;
    low = dam > 1 ? blow_armor_floor( dam, ac, IS_NPC(victim) ) : dam;
    if ( low >= high )
	high = low;
    if ( high < 0 )
	low = high = 0;
    step = high - low + 1 > BLOW_SPAN_MAX
	 ? ( high - low + BLOW_SPAN_MAX ) / BLOW_SPAN_MAX : 1;
    for ( r = low; r <= high; r += step, n++ )
    {
	int got = apply_hyrule_relic_damage_reduction( victim, r, dam_type );

	sum_landed += got;
	if ( element >= 0 && got > 0 )
	    sum_burn += shield_burn( ch, got, element, &immune );
    }
    *landed = sum_landed / n;
    *burn = sum_burn / n;
}

/*
 * CONSIDER's blow: the expected loss from a blow of `blow` (a mean, so not
 * always a whole number) that got past the defences, and in *burn what a
 * fire or frost shield on the victim burns ch for meanwhile. Between whole
 * blows it is the straight line between them.
 */
double blow_landed_expected( CHAR_DATA *ch, CHAR_DATA *victim, double blow,
                             int dam_type, double *burn )
{
    double landed, burned, landed_hi, burned_hi, frac;
    int low;

    if ( burn != NULL )
	*burn = 0.0;
    if ( !( blow > 0.0 ) )
	return 0.0;
    if ( blow > INT_MAX / 4 )
	blow = INT_MAX / 4;
    low = (int) blow;
    frac = blow - low;
    blow_outcome( ch, victim, low, dam_type, &landed, &burned );
    if ( frac > 0.0 )
    {
	blow_outcome( ch, victim, low + 1, dam_type, &landed_hi, &burned_hi );
	landed += ( landed_hi - landed ) * frac;
	burned += ( burned_hi - burned ) * frac;
    }
    if ( burn != NULL )
	*burn = burned;
    return landed;
}

bool damage( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dt, int dam_type )
{
    CHAR_DATA *vch;
    bool immune;
    bool count_swing;
    bool hyrule_silver_arrow_finish;
    int shield = 0;
    int ward_permille = 1000;
    int karma = 0;
    LIST_ITERATOR iter;
    /* This blow's, taken at once so it can never carry to another. */
    bool vampiric = vampiric_blow;
    int drain = drain_next_divisor;
    int exact = hyrule_exact_blow ? dam : 0;
    int karma_exact = karma_exact_blow ? dam : 0;

    vampiric_blow = false;
    drain_next_divisor = 0;
    hyrule_exact_blow = false;
    karma_exact_blow = false;

    if ( victim->position == POS_DEAD )
	return false;

    /* Frozen Tomb and Divine Refuge: nothing harms the one inside, and
       the one inside harms nobody (abilities_hero.c). */
    if ( hero_untouchable( ch, victim, true ) )
	return false;

    /* A player's melee swing at a mobile, landed or not (a miss comes here
       with nothing), for log/progress.tsv: CONSIDER assumes every blow
       lands, and this is how many did. Counted below, once set_fighting
       has given the encounter its id -- the first blow's swing was lost
       when it was counted here (live, 2026-11-11: one landed of none). */
    count_swing = ch != victim && !IS_NPC(ch) && IS_NPC(victim) && dt >= TYPE_HIT;
    /* Who fought a Hyrule guardian, for its keys (hyrule.c). */
    if ( ch != victim )
	hyrule_note_striker( ch, victim );

    /* The dragon remembers whether the one it carried off fought it. */
    if ( is_disaster_dragon( victim ) )
	disaster_dragon_struck( ch, victim );

    /* The treasure goblin is worn down by blows, never by his own poison
       or plague: only a chase kills him (goblin.c). */
    if ( ch == victim && is_treasure_goblin( victim ) )
	return false;

    /* The Silver Arrow's SHOOT at the collapsed Ganon: the one blow that
       ends him, so nothing below may turn it to nothing. */
    hyrule_silver_arrow_finish = is_stunned_hyrule_ganon(victim)
        && is_silver_arrow_finishing_hit(ch, dt);

    /* An aura burns whoever strikes its wearer -- never the wearer. Poison,
       plague, drowning and a brew gone wrong are damage you deal yourself,
       and the aura answered each with 60% more, a second hit from your own
       shield (2026-10-04). */
    if ( ch != victim )
    {
      if(IS_AFFECTED2(victim,AFF2_FLAMING_HOT) )
        shield = 1;
      else if(IS_AFFECTED2(victim,AFF2_FLAMING_COLD) )
        shield = 2;
    }

/* Remove Bugged Weapon */

    /*
     * Stop up any residual loopholes.
     */
    /* damage reduction */


    if ( victim != ch )
    {
	/*
	 * Certain attacks are forbidden.
	 * Most other attacks are returned.
	 */
	if ( is_safe( ch, victim ) )
	    return false;
	check_killer( ch, victim );
	/* Striking at someone ends a Vanish and the escape grace
	   (abilities_hero.c). */
	escape_grace_break( ch );

	if ( victim->position > POS_STUNNED )
	{
	    if ( victim->fighting == NULL )
		set_fighting( victim, ch );
	    if (victim->timer <= 4)
		victim->position = POS_FIGHTING;
	}

	if ( victim->position > POS_STUNNED )
	{
	    if ( ch->fighting == NULL )
		set_fighting( ch, victim );

	    /*
	     * If victim is charmed, ch might attack victim's master.
	     */
	    if ( IS_NPC(ch)
	    &&   IS_NPC(victim)
	    &&   IS_AFFECTED(victim, AFF_CHARM)
	    &&   victim->master != NULL
	    &&   victim->master->in_room == ch->in_room
	    &&   !escape_grace_holds( victim->master )   /* abilities_hero.c */
	    &&   number_bits( 3 ) == 0 )
	    {
		stop_fighting( ch, false );
		multi_hit( ch, victim->master, TYPE_UNDEFINED );
		return false;
	    }
	}

	if ( count_swing && victim->encounter_seq > 0 )
	    victim->enc_swings++;

	/*
	 * More charm stuff.
	 */
	if ( victim->master == ch )
	    stop_follower( victim );
    }

    /*
     * Inviso attacks ... not.
     * Get rid of AFF2_GHOST for necros for area attacks.
     */
    if ( IS_AFFECTED(ch, AFF_INVISIBLE) )
    {
	affect_strip( ch, gsn_invis );
	affect_strip( ch, gsn_mass_invis );
	REMOVE_BIT( ch->affected_by, AFF_INVISIBLE );
	act( "$n fades into existence.", ch, NULL, NULL, TO_ROOM );
    }

    if ( IS_AFFECTED2(ch, AFF2_GHOST) )
    {
	affect_strip( ch, gsn_ghostly_presence );
	REMOVE_BIT( ch->affected_by2, AFF2_GHOST );
	act( "ACK! a SPOOK!.", ch, NULL, NULL, TO_ROOM );
	act( "$n fades into vision.",ch, NULL,NULL,TO_ROOM );
    }

    immune = false;

    /* Spellsurge's spells and Heroism's blows strike harder, before the
       armour, Ganon's share and every ward (abilities_hero.c); never a
       blow whose size Hyrule fixes, nor the Silver Arrow's. */
    if ( ch != victim && exact == 0 && karma_exact == 0 && !hyrule_silver_arrow_finish )
    {
	dam = hero_damage_bonus( ch, dt, dam );
	/* Theme mastery: more against a mastered theme's creatures, inside
	   its runs (dungeon_mastery.c). */
	dam = dungeon_mastery_damage( ch, victim, dam );
    }

    /*
     * Check for parry, and dodge.
     */
    if ( dt >= TYPE_HIT && ch != victim
    &&   !dummy_skips_defence( victim ) )
    {
        /* The yard counts these: a blow turned aside never
           reaches the subtraction below, so without a hook here the
           report cannot tell a parry from a swing that was never
           taken. */
        if ( check_ducking( ch, victim ) )
        {
            dummy_defended( ch, victim, dt, DUMMY_AVOID_DUCK );
            return false;
        }
	if ( check_parry( ch, victim ) )
	{
	    dummy_defended( ch, victim, dt, DUMMY_AVOID_PARRY );
	    return false;
	}
	if ( check_dodge( ch, victim ) )
	{
	    dummy_defended( ch, victim, dt, DUMMY_AVOID_DODGE );
	    return false;
	}
	if ( check_shield_block( ch, victim ) )
	{
	    dummy_defended( ch, victim, dt, DUMMY_AVOID_SHIELD );
	    return false;
	}
    }

    /* The wards, a shield's own element, alignment and immunity, then
       the armour's cut last (blow_before_armor, combat_rules.h), as
       CONSIDER counts them too (blow_landed_expected). The wards came
       before the defences above until 2026-11-12; nothing there reads
       the blow, so moving them here changes nothing. */
    if ( karma_exact > 0 )
	dam = karma_exact;      /* karma's share is the share, nothing on it */
    else
    {
	dam = blow_before_armor( ch, victim, dam, dam_type, &immune, &ward_permille );
	/* Psionic Storm goes straight through armour (abilities_mind.c). */
	if ( dam > 1 && !blow_ignores_armour( dt ) )
	    dam = number_range( blow_armor_floor( dam, blow_armor_ac( victim, dam_type ),
	                                          IS_NPC(victim) ), dam );
    }

    if (dam < 0) dam = 0;

    /* Karma's share is exact: the striker's own relics (the rings, the
       shields) take nothing off it, as no ward does (review, 2026-12-02). */
    if ( karma_exact == 0 )
	dam = apply_hyrule_relic_damage_reduction( victim, dam, dam_type );
    if ( hyrule_silver_arrow_finish )
        dam = UMAX( dam, victim->hit );
    if ( exact > 0 && !immune && ch != victim )
        dam = UMAX( dam, exact );

    /* Staff invulnerability, absorbing. Borrowing the immunity the game
       already has a voice for -- "$N is unaffected by your slash!" --
       rather than inventing a second wording for the same idea, and it
       names the attack that failed. dam of zero then stops everything
       below, so nothing else has to know about it. The other mode leaves
       both alone and is stopped where the hit points come off, so a fight
       an immortal is watching still looks like a fight. */
    if ( dam > 0 && victim != ch && is_invulnerable( victim )
    &&   IS_SET(victim->act, PLR_INVULN_ABSORB) )
    {
	immune = true;
	dam = 0;
    }

    /* A landed blow takes a share of the treasure goblin's health set by
       how hard it hit: anyone patient enough kills him, the hardest
       hitter in thirteen blows and the gentlest in eighteen. */
    if ( dam > 0 && is_treasure_goblin( victim ) )
	dam = treasure_goblin_blow( victim, dam );

    /* One fighter's share of Ganon a round (ganon_round_share, above):
       a blow past it lands on nothing and says nothing more. */
    if ( dam > 0 && victim != ch && is_hyrule_ganon( victim )
    &&   !hyrule_silver_arrow_finish
    &&   ( dam = ganon_round_share( ch, victim, dam ) ) == 0 )
	return false;

    /* A patra's ring of eyes and an unshrunk digdogger take a landed blow
       on something else, and hyrule.c says what. */
    if ( dam > 0 && victim != ch && hyrule_blow_turned_aside( ch, victim ) )
	return false;

    /* Aegis and Mana Ward take their share, never past the floor the
       wards share with them (abilities_round.c, combat_rules.h). Not a
       blow whose size Hyrule fixes, nor the Silver Arrow's, nor karma's
       exact share: it neither shrinks nor spends the striker's aegis or
       mana (review, 2026-12-02). */
    if ( dam > 0 && victim != ch && exact == 0 && karma_exact == 0
    &&   !hyrule_silver_arrow_finish )
	dam = ability_absorb( victim, dam, ward_permille );

    /* Karma never kills: at most to the striker's last hit point, said
       as what lands (karma_reflect). */
    if ( karma_exact > 0 )
	dam = URANGE( 0, dam, victim->hit - 1 );

    dam_message( ch, victim, dam, dt, immune );

    if (dam == 0)
	return false;

    if(number_percent() < 10 && victim != ch && !is_invulnerable( victim ))
	damage_eq(victim,dam);

    /*
     * Hurt the victim.
     * Inform the victim of his new state.
     */
    /*
     * The training yard. Nothing there dies: the dummy absorbs every
     * blow, the player is floored at one hit point, and both halves
     * are counted on the way past so DUMMY REPORT has numbers to read
     * back. It sits on the subtraction for the same reason
     * invulnerability does -- everything above this line, dam_message
     * included, still runs, so a practice blow reads exactly like a
     * real one.
     */
    /* Every blow a player lands counts on the fight meter -- on the
       dummy too -- before anything below decides whether hit points
       actually move. */
    if ( dam > 0 && ch != victim && !IS_NPC(ch) && ch->pcdata != NULL
    &&   ch->pcdata->meter_active )
	ch->pcdata->meter_damage += dam;

    /* What moved the victim's hit points since the ledger last looked,
       before this blow (playlog.c). Above the guard: the guard is the
       statement on the subtraction (tests/test_training_dummy.py). */
    fight_ledger_observe( victim );
    if ( !dummy_absorb( ch, victim, dam, dt )
    &&   !is_invulnerable( victim ) )
    {
	victim->hit -= dam;
	/* A blow landed on a dungeon boss: whatever Farslay noted before
	   it is stale (dungeon_boss_cheats_death reads the boss's own hit
	   points, which this blow just set). */
	if ( IS_NPC(victim) && victim->dungeon_tag != 0 )
	    dungeon_boss_struck( victim );
	/* Each side of a mobile's encounter (log/progress.tsv): the hit
	   points that came off it -- never the overkill -- and of them a
	   pet's or servant's, and what it took off a player. Kept on the
	   mobile, so a melee of several foes is never one ledger for all. */
	if ( dam > 0 && victim != ch )
	{
	    int taken = victim->hit < 0 ? dam + victim->hit : dam;

	    if ( taken > 0 && IS_NPC(victim) )
	    {
		victim->enc_taken += taken;
		if ( IS_NPC(ch) )
		    victim->enc_by_pets += taken;
		/* A player's swing that took hit points; or a spell's or a
		   skill's -- which CONSIDER learns from fights alone
		   (consider_learn_fight in act_info.c). */
		else if ( dt >= TYPE_HIT )
		    victim->enc_landed++;
		else
		    victim->enc_by_skills += taken;
	    }
	    if ( taken > 0 && IS_NPC(ch) && !IS_NPC(victim) )
		ch->enc_dealt += taken;
	}
	/* The last and the biggest blow a player took, for the play
	   journal's death row (playlog_blow, which adds the blow back for
	   the hit points before it). */
	playlog_blow( ch, victim, dam, dt );
	if ( dam > 0 && victim != ch && !IS_NPC(victim) && victim->pcdata != NULL )
	    victim->pcdata->fight_taken += dam;
	/* Harm one deals oneself (poison, a brew gone wrong) is no foe's
	   blow, but it is a loss: the ledger's direct column. */
	else if ( dam > 0 && !IS_NPC(victim) && victim->pcdata != NULL )
	    victim->pcdata->fight_direct += dam;
	if ( !IS_NPC(victim) && victim->pcdata != NULL )
	    victim->pcdata->fight_hp_seen = victim->hit;
	/* A wound ends a Hyrule kill streak (hyrule_note_kill). */
	if ( dam > 0 && victim != ch )
	    hyrule_note_wound( victim );
	/* The dark's weapon blows drink a share of what they take. */
	alignment_drain( ch, victim, dam, dt );
	/* So does a vampiric weapon: a twentieth of what was taken, never
	   the overkill, and a point toward the dark when used against another
	   player (pkill). */
	if ( vampiric && dam > 0 && ch != victim )
	{
	    int taken = victim->hit < 0 ? dam + victim->hit : dam;

	    if ( taken > 0 && !is_treasure_goblin( victim ) )
		ch->hit = UMIN( ch->max_hit, ch->hit + taken / 20 );
	    if ( !IS_NPC(ch) && !IS_NPC(victim) )
		alignment_shift( ch, -1, false );   /* quietly: pkill hits only */
	}
	/* A draining spell's share, from the same place and by the same
	   rules: what came off, never past what the victim had. */
	if ( drain > 0 && dam > 0 && ch != victim )
	{
	    int taken = victim->hit < 0 ? dam + victim->hit : dam;

	    if ( taken > 0 && !is_treasure_goblin( victim ) )
		ch->hit = UMIN( ch->max_hit, ch->hit + taken / drain );
	}
    }
    /* A landed blow may break a hymn, and Touch of Karma sends half of it
       back at the end of the blow (abilities_hero.c). */
    if ( dam > 0 && victim != ch )
	karma = hero_blow_landed( ch, victim, dam );
    if ( IS_NPC(victim) && victim->pIndexData != NULL )
    {
        /* Only an arrow at the open eye finishes her (Gohma_HandleWeapon-
           Collision, Z_04.asm:8466): SHOOT with Hyrule's short bow wielded.
           Asking only what was wielded let a sword round, a spell or a bomb
           finish her for anyone holding a bow. The Silver Arrow is Ganon's:
           SHOOT refuses it at anything else, and its blows are never
           archery, so it is not asked here (review, 2026-11-20). */
        if ( victim->hit < 1
        &&   victim->pIndexData->vnum == HYRULE_GOHMA_VNUM
        &&   !( dt == gsn_archery && wields_object_vnum(ch, HYRULE_BOW_VNUM) ) )
        {
            victim->hit = 1;
            /* Name the bow (players' logs, 2026-11-18): a monk carrying an
               Eagle archer's bow -- a drop that wants ARCHERY -- and
               Hyrule's short bow wielded the wrong one for twenty-five
               minutes and four retreats, being told only "the bow". */
            if ( wields_object_vnum( ch, HYRULE_BOW_VNUM ) )
                act( "$N's armored eye closes; only an arrow can finish the blow.  SHOOT GOHMA.",
                     ch, NULL, victim, TO_CHAR );
            else if ( hyrule_carries( ch, HYRULE_BOW_VNUM ) )
                act( "$N's armored eye closes; only an arrow from Hyrule's short bow can finish the blow.  WIELD SHORT BOW and SHOOT GOHMA.",
                     ch, NULL, victim, TO_CHAR );
            else
                act( "$N's armored eye closes; only an arrow from Hyrule's short bow, from Level 1's cellar, can finish the blow.",
                     ch, NULL, victim, TO_CHAR );
            act( "$N's armored eye closes against $n's finishing blow.",
                 ch, NULL, victim, TO_ROOM );
        }
        if ( victim->pIndexData->vnum == HYRULE_GANON_VNUM
        &&   victim->hit <= 1
        && ( victim->hit == 1 || !is_silver_arrow_finishing_hit(ch, dt) ) )
        {
            reform_hyrule_ganon( ch, victim );
        }
    }
    if ( dam > 0 )
        apply_hyrule_contact_effect( ch, victim );
    /* A guardian angel turns a killing blow aside once
       (abilities_round.c). */
    if ( victim->hit < 1 )
	guardian_angel_save( victim );
    /* Immortals, and the creator at any level, are held at one hit
       point: a blow never reaches the death below, so it records no kill,
       pays no killer and costs no experience (owner, 2026-10-22).
       Instant kills take raw_kill's own guard. */
    if ( !IS_NPC(victim)
    &&   ( victim->level >= LEVEL_IMMORTAL || is_creator_in_person( victim ) )
    &&   victim->hit < 1 )
	victim->hit = 1;
    update_pos( victim );

    switch( victim->position )
    {
    case POS_MORTAL:
	act( "$n is mortally wounded, and will die soon, if not aided.",
	    victim, NULL, NULL, TO_ROOM );
	send_to_char(
	    "You are mortally wounded, and will die soon, if not aided.\n\r",
	    victim );
	break;

    case POS_INCAP:
	act( "$n is incapacitated and will slowly die, if not aided.",
	    victim, NULL, NULL, TO_ROOM );
	send_to_char(
	    "You are incapacitated and will slowly die, if not aided.\n\r",
	    victim );
	break;

    case POS_STUNNED:
	if ( is_stunned_hyrule_ganon(victim) )
	    break;
	act( "$n is stunned, but will probably recover.",
	    victim, NULL, NULL, TO_ROOM );
	send_to_char("You are stunned, but will probably recover.\n\r",
	    victim );
	break;

    case POS_DEAD:
	act( "$n is DEAD!!", victim, 0, 0, TO_ROOM );
	send_to_char( "You have been KILLED!!\n\r\n\r", victim );
	break;

    default:
	if ( dam > victim->max_hit / 4 )
	    send_to_char( "That really did HURT!\n\r", victim );
	if ( victim->hit < victim->max_hit / 4 )
	    send_to_char( "You sure are BLEEDING!\n\r", victim );
	break;
    }

    if( shield > 0 )
    {
     int dt1, dam_type1;
     int dam1;

     if(shield == 1 )
     {
	dt1 = skill_lookup("fire shield");
	dam_type1 = DAM_FIRE;
     }
     else
     {
	dt1 = skill_lookup("frost shield");
	dam_type1 = DAM_COLD;
     }

      /* 60% back, at the striker's immunity and rings, and nothing on a
         Hyrule creature nothing can hurt yet (shield_burn: CONSIDER
         counts it the same way). */
      dam1 = shield_burn( ch, dam, dam_type1, &immune );

      /* Staff invulnerability holds against a shield's reflection as it
         does against a blow (review, 2026-11-04: the reflection took hit
         points straight off an invulnerable attacker). ABSORB reads as
         the immunity it is; DAMAGE reads as a blow and takes nothing. The
         predicate is the shared one: trust, never a switched mobile. */
      if ( dam1 > 0 && is_invulnerable( ch ) && IS_SET(ch->act, PLR_INVULN_ABSORB) )
      {
       dam1 = 0;
       dam_message(victim, ch, 0, dt1, true);
      }

      if(dam1 > 0)
      {
       int before;

       fight_ledger_observe( ch );
       before = ch->hit;
       if ( !is_invulnerable( ch ) )
       {
         ch->hit -= dam1;
         if(ch->hit <= 0)
           ch->hit = 1;
       }
       /* A shield's reflection is a loss outside damage(): counted where
          it happens, as it really came off (review, 2026-10-27: it read as
          negative healing). */
       if ( !IS_NPC(ch) && ch->pcdata != NULL )
       {
	   ch->pcdata->fight_direct += before - ch->hit;
	   ch->pcdata->fight_hp_seen = ch->hit;
       }
       dam_message(victim, ch, dam1, dt1, immune);
       update_pos(ch);        /* F5: update position after reflective damage */
       if ( dam1 > ch->max_hit / 4 )
	    send_to_char( "That really did HURT!\n\r", ch );
       if ( ch->hit < ch->max_hit / 4 )
	    send_to_char( "You sure are BLEEDING!\n\r", ch );
       }
    }

    /*
     * Sleep spells and extremely wounded folks.
     */
    if ( !IS_AWAKE(victim) )
	stop_fighting( victim, false );

    /*
     * Payoff for killing things.
     */
    if(( victim->position == POS_DEAD &&
	IS_SET(ch->in_room->room_flags, ROOM_ARENA) &&
	!IS_NPC(victim) && !IS_NPC(ch) )
	|| (victim->position == POS_DEAD &&
	IS_SET(victim->act, PLR_QFLAG) && !IS_NPC(victim) ))
    {
	 stop_fighting( victim, true );

	 if(IS_SET(victim->act, PLR_QFLAG))
	 snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s killed while on a quest by %s at %d",
                victim->name,
                (IS_NPC(ch) ? ch->short_descr : ch->name),
                victim->in_room->vnum );
	 else
	 snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s killed in arena by %s at %d",
		victim->name,
		(IS_NPC(ch) ? ch->short_descr : ch->name),
		victim->in_room->vnum );
	 wizinfo(log_buf, LEVEL_IMMORTAL);

	 if(ch->hunting && ch->hunting == victim)
	    do_stop_hunting(ch, "the prey is slain");

	 if(victim->hunting)
	    do_stop_hunting(victim, "the hunter is slain");

	 act( "$N vanishes in a puff of purple smoke.", ch, NULL, victim, TO_CHAR    );
	 send_to_char("!<POOF>!\n\r",victim);

	 char_from_room(victim);
	 /* F4: ALTAR may not exist; fall back to LIMBO */
	 {
	     ROOM_INDEX_DATA *dest = get_room_index(ROOM_VNUM_ALTAR);
	     if (dest == NULL) dest = get_room_index(ROOM_VNUM_LIMBO);
	     char_to_room(victim, dest);
	 }

	 while ( victim->affected )
	   affect_remove( victim, victim->affected );
	 victim->affected_by = 0;

/* OUCH BLACKBIRD.
	 while ( victim->affected_by2 )
	   affect_remove( victim, victim->affected );
*/

	 victim->affected_by2 = 0;
	 reapply_innate_affects( victim );
	 release_mount( victim );

	 victim->position = POS_RESTING;
	 victim->hit         = UMAX( 1, victim->hit  );
	 victim->mana        = UMAX( 1, victim->mana );
	 victim->move        = UMAX( 1, victim->move );

	 return true;

    }
    else if ( victim->position == POS_DEAD )
    {
			if( IS_AFFECTED2( victim, AFF2_DIVINE_PROT ) )
			{

				 stop_fighting( victim, true );
				 victim->position = POS_STANDING;


				victim->hit    = pool_scale( victim->max_hit, 3, 4, INT_MAX );
				victim->mana   = pool_scale( victim->max_mana, 3, 4, INT_MAX );
				victim->move   = pool_scale( victim->max_move, 3, 4, INT_MAX );

				REMOVE_BIT(victim->affected_by2, AFF2_DIVINE_PROT);
				affect_strip(victim,skill_lookup("divine protection") );

				send_to_char("or...?\n\r\n\r",victim);
			  send_to_char("A bright flash of light fills the room and envelops you...\n\r",victim);
				send_to_char("            You have been spared from death by the Gods.\n\r",victim);
				send_to_char("                        ...your divine protection fades.\n\r\n\r",victim);
				achievement_record_event( victim, ACHIEVEMENT_EVENT_DIVINE_SAVE, true );

				remove_hate( ch, victim );
				  snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s has been spared by the gods divine protection from certain death at the hands of %s!", victim->name,
					ch->name);
		    log_string( log_buf );
		    wizinfo(log_buf,LEVEL_IMMORTAL);


		    if(ch->hunting && ch->hunting == victim)
			do_stop_hunting(ch, "the prey is slain");

		    if(victim->hunting)
			do_stop_hunting(victim, "the hunter is slain");



    return false;
                        }
        group_gain( ch, victim );

	record_player_kill( ch, victim );

	if ( !IS_NPC(victim) )
	{
	    snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s killed by %s at %d",
		victim->name,
		(IS_NPC(ch) ? ch->short_descr : ch->name),
		victim->in_room->vnum );
	    log_string( log_buf );
	    wizinfo(log_buf, LEVEL_IMMORTAL);

	    /*
	     * Dying penalty:
	     * 1/2 way back to previous level.
	     */
	    remove_hate( ch, victim );

	    if(ch->hunting && ch->hunting == victim)
		do_stop_hunting(ch, "the prey is slain");

	    if(victim->hunting)
		do_stop_hunting(victim, "the hunter is slain");



	    /* Killed by a mobile, or by yourself -- your own poison, plague,
	       drowning or trap. Only a mobile's kill used to cost anything. */
	    if(IS_NPC(ch) || ch == victim) {
              long curr_exp;
              long base_exp;
              base_exp = exp_per_level(victim,victim->pcdata->points) * victim->level;
              curr_exp = victim->exp;
              if (curr_exp > base_exp) {
                /* The death snapshot (raw_kill) is taken after this, so it
                   already carries the penalty: a copy from before it, for
                   a death that was a bug (handoff review, 2026-10-23). */
                if ( !is_creator_in_person( victim ) )
                    player_snapshot_milestone( victim, "prepenalty", true );
                playlog_exp_as( "death" );
                gain_exp(victim, (int)UMIN(-1L * ((curr_exp - base_exp)/16),-1L));
              } else if (curr_exp < base_exp) {
                { snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "[GAMEDRIVER] %s has %ld exp at level %d. Minimum for level is %ld.",
                                  victim->name, curr_exp, victim->level, base_exp);
                log_string(log_buf);
                wizinfo(log_buf,LEVEL_IMMORTAL);
                }
	      }
            }
	} else
	{
	    remove_all_hates(victim);
	}

	/* pre-save before raw_kill may free the victim struct */
	{
	  bool victim_was_npc = IS_NPC(victim);

	  if(IS_NPC(victim) && IS_SET(victim->off_flags,OFF_SUMMONER) )
	  {
	    raw_kill_internal( ch, victim, true );

            FOR_EACH_CHARACTER( iter, vch )
            {

              if ( vch->in_room == NULL )
                continue;

	      if ( vch->in_room == ch->in_room )
	      {

	        if( IS_SET(vch->off_flags, NEEDS_MASTER) )
	        {
		  act("$N screams as it is pulled back into the abyss!",ch,
		     NULL,vch,TO_ROOM);
		  act("$N screams as it is pulled back into the abyss!",ch,
		     NULL,vch,TO_CHAR);
		  extract_char(vch, true);
	        }

	      }
	      continue;
	    }
	  }
	  else
	    raw_kill_internal( ch, victim, true );

	  if ( victim_was_npc )
	    handle_automatic_corpse_commands( ch );
	}

	return true;
    }

    if ( victim == ch )
	return true;

    /*
     * Take care of link dead people.
     */
    if ( !IS_NPC(victim) && victim->desc == NULL )
    {
	if ( number_range( 0, victim->wait ) == 0 )
	{
	    recall_char_to_temple( victim );
	    return true;
	}
    }

    /*
     * Wimp out?
     */
    if ( IS_NPC(victim) && dam > 0 && victim->wait < PULSE_VIOLENCE / 2)
    {
	if ( ( IS_SET(victim->act, ACT_WIMPY) && number_bits( 2 ) == 0
	&&   victim->hit < victim->max_hit / 5)
	||   ( IS_AFFECTED(victim, AFF_CHARM) && victim->master != NULL
	&&     victim->master->in_room != victim->in_room ) )
	    do_flee( victim, "" );
    }

    /* WIMPY AFK: an AFK player who chose it is gone the moment anything
       attacks them, without the wait an ordinary wimpy keeps. */
    /* Not out of a bladestorm, by either (abilities_hero.c): no flight
       tried, so no refusal said, at every blow. */
    if ( bladestorm_holds( victim ) )
	;
    else if ( afk_escape_attack( victim, ch ) )
	;
    else if ( !IS_NPC(victim)
    &&   victim->hit > 0
    &&   victim->hit <= victim->wimpy
    &&   victim->wait < PULSE_VIOLENCE / 2 )
	do_flee( victim, "" );

    /* The treasure goblin spills coin and runs from every blow. He may
       be in another room when this returns; callers ask gone_after_blow. */
    if ( dam > 0 && is_treasure_goblin( victim ) )
	treasure_goblin_struck( ch, victim );

    if ( IS_AFFECTED2(ch, AFF2_STEALTH) )
    {
	affect_strip( ch, gsn_stealth );
	REMOVE_BIT( ch->affected_by2, AFF2_STEALTH );
	send_to_char("You are no longer stealthful.\n\r",ch);
    }

    /* multi_hit covers melee; this covers everything else that deals
       damage, a spell included. Both are idempotent. */
    shadowmeld_break( ch, "You break from the shadows to strike." );

    /* Karma's share, through damage() again: never a killing blow, never
       past the round's cap (abilities_hero.c). */
    if ( karma > 0 )
	karma_reflect( victim, ch, karma );

    tail_chain( );
    return true;
}

bool is_safe(CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( ch->in_room == NULL || victim->in_room == NULL )
	return true;

    /* Frozen Tomb and Divine Refuge (abilities_hero.c). */
    if ( hero_untouchable( ch, victim, false ) )
	return true;

    /* no killing in shops hack */
    if (IS_NPC(victim) && victim->pIndexData->pShop != NULL)
    {
	send_to_char("The shopkeeper wouldn't like that.\n\r",ch);
	return true;
    }

    if (IS_SET(ch->in_room->room_flags, ROOM_ARENA) )
        return false;


    /* no killing healers, adepts, etc */
    if (IS_NPC(victim)
    && (IS_SET(victim->act,ACT_TRAIN)
    ||  IS_SET(victim->act,ACT_PRACTICE)
    ||  IS_SET(victim->act,ACT_IS_HEALER)))
    {
	send_to_char("I don't think the gods would approve.\n\r",ch);
	return true;
    }

    if ( is_hyrule_bystander(victim) )
    {
	act("$N is no enemy of yours.",ch,NULL,victim,TO_CHAR);
	return true;
    }

    /* A bubble or a blade trap: nothing harms it on the NES, so a fight
       with it would never end. Said before anything is spent. */
    if ( hyrule_enemy_is_invincible(victim) )
    {
	act("Nothing harms $N. Go round it.",ch,NULL,victim,TO_CHAR);
	return true;
    }

    /* The Oracle is beyond violence. */
    if ( is_oracle_mob(victim) )
    {
	send_to_char("The Oracle is beyond your reach.\n\r",ch);
	return true;
    }

    /* Nor the dungeon herald, who walks unsafe streets (dungeon_herald.c):
       no fight, no experience, no reset to farm. */
    if ( dungeon_herald_mob(victim) )
    {
	act("$N is under the Dungeon Warden's protection.",ch,NULL,victim,TO_CHAR);
	return true;
    }

    /* No player killing in a dungeon, a DUEL's pair included (dungeon.c). */
    if ( dungeon_pk_refused( ch, victim ) )
    {
	send_to_char("Not down here: the dungeon's creatures are enough.\n\r",ch);
	return true;
    }


    if ((ch->in_room->vnum == ROOM_VNUM_TEMPLE) ||
	(victim->in_room->vnum == ROOM_VNUM_TEMPLE) ||
        (ch->in_room->vnum == ROOM_VNUM_ALTAR) ||
	(victim->in_room->vnum == ROOM_VNUM_ALTAR)) {
        send_to_char( "Not in the temple my dear.\n\r",ch);
        return true;
    }


    if (IS_SET(ch->in_room->room_flags,ROOM_SAFE)
     || IS_SET(victim->in_room->room_flags, ROOM_SAFE) )
    {
	send_to_char("You are unable to affect your victim.\n\r",ch);
	return true;
    }

    if (victim->fighting == ch)
	return false;

    if (IS_NPC(ch))
    {
	/* A charmed mob or a pet fights a player only where its master
	   could: the stock rule (never) was commented out, so ORDER sent a
	   charmie at any player at all -- past the PK range, the death count
	   and every PK rule -- and the victim died to "a mob". */
	if (!IS_NPC(victim) && (IS_AFFECTED(ch,AFF_CHARM)
			    ||  IS_SET(ch->act,ACT_PET)))
	    return ch->master == NULL || IS_NPC(ch->master)
		|| is_safe( ch->master, victim );

	return false;
     }

     else /* Not NPC */
     {

	if (!IS_NPC(ch) && IS_SET(ch->in_room->room_flags, ROOM_ARENA) )
	    return false;

	/* A DUEL: these two may fight each other whatever their PK and
	   levels, and nobody else gains anything by it (act_wiz.c). */
	if ( duel_pair( ch, victim ) )
	    return false;

	if ( !IS_NPC(victim) && !IS_SET(victim->act,PLR_WANTED) &&
	((ch->level - victim->level > 5) || (victim->level - ch->level > 5)))
	{
	    send_to_char("Pick on someone your own size!!\n\r", ch);
	    return true;
	}

	/* no pets */
	if (IS_NPC(victim) && IS_SET(victim->act,ACT_PET))
	{
	    act("But $N looks so cute and cuddly...",ch,NULL,victim,TO_CHAR);
	    return true;
	}

	/* no charmed mobs unless char is the the owner */
	if (IS_AFFECTED(victim,AFF_CHARM) && ch != victim->master)
	{
	    send_to_char("You don't own that monster.\n\r",ch);
	    return true;
	}

	if(!IS_NPC(ch) && !IS_NPC(victim)
	&&( ch->pcdata->pk_state == 0 ) )
	{
	    send_to_char("You are not a pkiller, type pkill to turn on.\n\r",ch);
	    return true;
	}

	if(!IS_NPC(ch) && !IS_NPC(victim)
	&&( victim->pcdata->pk_state == 0 ) )
	{
	    send_to_char("They are not a pkiller, use con to find someone to pick on.\n\r",ch);
	    return true;
	}

	return false;
    }
}

/*
 * The mobiles nothing may remove from the world: shopkeepers, trainers,
 * healers, the quest master, no-kill mobiles, the Oracle, Hyrule's
 * people, the training dummy and anyone divinely warded. Spells that take
 * a mobile out by some route other than a kill -- trap the soul, Farslay
 * -- ask this; is_safe_spell lets an arena room skip half of it.
 */
bool is_protected_npc( CHAR_DATA *victim )
{
    if ( victim == NULL || !IS_NPC(victim) || victim->pIndexData == NULL )
	return false;
    return victim->pIndexData->pShop != NULL
        || IS_SET(victim->act, ACT_TRAIN)
        || IS_SET(victim->act, ACT_PRACTICE)
        || IS_SET(victim->act, ACT_IS_HEALER)
        || IS_SET(victim->act, ACT_GAIN)
        || IS_SET(victim->act, ACT_QUESTM)
        || IS_SET(victim->act, ACT_NOKILL)
        || is_oracle_mob(victim)
        || is_hyrule_bystander(victim)
        || is_training_dummy(victim)
        || is_divinely_warded(victim)
        /* The wanderers -- the dealer, the goblin, the cartographer --
           and the dungeon's herald: each one of a kind, bottled or struck
           from across the world they were gone (review, Dec 4, 2026). */
        || is_unfindable_mob(victim)
        || dungeon_herald_mob(victim);
}

/*
 * Empty a corpse onto the floor of the room it lies in, before a spell
 * consumes it. Raising or butchering a corpse used to extract it with its
 * loot inside -- a Hyrule guardian's key and Heart Container among it.
 */
void spill_corpse( OBJ_DATA *corpse )
{
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    ROOM_INDEX_DATA *room;

    if ( corpse == NULL )
	return;
    room = corpse->in_room;
    if ( room == NULL && corpse->carried_by != NULL )
	room = corpse->carried_by->in_room;
    if ( room == NULL )
	return;
    for ( obj = corpse->contains; obj != NULL; obj = obj_next )
    {
	obj_next = obj->next_content;
	obj_from_obj( obj );
	obj_to_room( obj, room );
    }
}

/*
 * Whether a blow just dealt has ended things for this character here.
 *
 * damage() answers whether a blow landed, not whether it killed: it is
 * true for nearly every blow that connects and for every blow a character
 * deals themselves. A 2025 pass read it as "the victim died" and cut every
 * multi-hit spell, trap and flood off at its first landed blow -- one magic
 * missile, one skeletal hand, one tentacle a target, a chain lightning that
 * never chained, heat metal on one item, dirt that never blinded, a stun
 * trap that never stunned, and a poisoned or drowning character skipping
 * the rest of their tick (2026-10-04).
 *
 * A character killed has left the room it was struck in: a mobile is
 * extracted, which clears in_room -- an extracted character is freed only
 * at the top of the next pass of the game loop (recycle.c), so reading one
 * afterwards in the same pass is safe -- and a player is carried to the
 * death room. Note the room before the blow and ask this after it.
 */
/*
 * A player killed by a player: the death count that backstab's limit
 * reads, and the PK board -- which counts only a victim wearing more than
 * ten pieces, so a stripped alt is no trophy. damage() and fatality()
 * both, so the two ways to kill cannot keep different books.
 */
void record_player_kill( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int i;
    int num = 0;

    if ( IS_NPC(ch) || IS_NPC(victim) )
	return;

    send_to_char("Your deathcount is increased by 1.\n\r",victim);
    victim->pcdata->dcount += 1;
    if ( IS_IMMORTAL(ch) || victim == ch )
	return;

    for ( i = 0; i < MAX_WEAR; i++ )
	if ( get_eq_char(victim,i) != NULL )
	    num++;

    if ( num > 10 )
    {
	ch->pcdata->pkills_given += 1;
	victim->pcdata->pkills_received += 1;
	update_pkills(ch);
	update_pkills(victim);
	achievement_check_state(ch, true);
    }
}

bool gone_after_blow( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    return ch->in_room == NULL || ch->in_room != room
        || ch->position == POS_DEAD;
}

/* Whether who is still among room's people. Only the pointer is
   compared, so a saved next-in-room an area blow may have extracted can
   be checked before it is followed (review, Dec 4, 2026). */
bool still_in_room( const CHAR_DATA *who, const ROOM_INDEX_DATA *room )
{
    const CHAR_DATA *here;

    if ( who == NULL || room == NULL )
        return false;
    for ( here = room->people; here != NULL; here = here->next_in_room )
        if ( here == who )
            return true;
    return false;
}

bool is_safe_spell(CHAR_DATA *ch, CHAR_DATA *victim, bool area )
{
    if ( ch->in_room == NULL || victim->in_room == NULL )
	return true;

    /* can't zap self (crash bug) */
    if (ch == victim)
	return true;

    /* Frozen Tomb and Divine Refuge (abilities_hero.c). */
    if ( hero_untouchable( ch, victim, true ) )
	return true;

    /* immortals not hurt in area attacks */
    if (IS_IMMORTAL(victim) &&  area)
	return true;

    /* no killing in shops hack */
    if (IS_NPC(victim) && victim->pIndexData->pShop != NULL)
	return true;

    /* So area affects don't affect group members */
    if ( is_same_group(ch,victim) )
        return true;

    if (IS_SET(ch->in_room->room_flags, ROOM_ARENA) )
        return false;

    /* no killing healers, adepts, etc */
    if (IS_NPC(victim)
    && (IS_SET(victim->act,ACT_TRAIN)
    ||  IS_SET(victim->act,ACT_PRACTICE)
    ||  IS_SET(victim->act,ACT_IS_HEALER)))
	return true;

    /* The Oracle is beyond spells too. */
    if ( is_oracle_mob(victim) || is_hyrule_bystander(victim)
    ||   dungeon_herald_mob(victim) )
	return true;

    /* No player killing in a dungeon (dungeon.c). */
    if ( dungeon_pk_refused( ch, victim ) )
	return true;

    /* The Temple, the altar and safe rooms refuse a spell exactly as
       is_safe refuses a blow. Both tests sat commented out here, so a
       poison or a curse landed where MURDER was refused and the poison
       then ticked the victim's hit points away (audit, 2026-10-21).
       Callers print their own refusal. */
    if ( ch->in_room->vnum == ROOM_VNUM_TEMPLE
    ||   victim->in_room->vnum == ROOM_VNUM_TEMPLE
    ||   ch->in_room->vnum == ROOM_VNUM_ALTAR
    ||   victim->in_room->vnum == ROOM_VNUM_ALTAR )
	return true;

    if ( IS_SET(ch->in_room->room_flags, ROOM_SAFE)
    ||   IS_SET(victim->in_room->room_flags, ROOM_SAFE) )
	return true;

    if (victim->fighting == ch)
	return false;
    if (IS_NPC(ch))
    {
	/* charmed mobs and pets cannot attack players */
	if (!IS_NPC(victim) && (IS_AFFECTED(ch,AFF_CHARM)
			    ||  IS_SET(ch->act,ACT_PET)))
	    return true;

	/* area affects don't hit other mobiles */
	if (IS_NPC(victim) && area)
	    return true;

	if (IS_SET(victim->act, PLR_WANTED) )
	    return false;

	if ( !IS_NPC(victim) && !IS_SET(victim->act,PLR_WANTED) &&
	((ch->level - victim->level > 5) || (victim->level - ch->level > 5)))
	    return true;


	return false;
    }

    else /* Not NPC */
    {
	if (IS_IMMORTAL(ch) && !area)
	    return false;

	/* A DUEL: the two duellists, and only they (is_safe). */
	if ( duel_pair( ch, victim ) )
	    return false;

	/* no pets */
	if (IS_NPC(victim) && IS_SET(victim->act,ACT_PET))
	    return true;

	/* no charmed mobs unless char is the the owner */
	if (IS_AFFECTED(victim,AFF_CHARM) && ch != victim->master)
	    return true;

	if ( !IS_NPC(ch) && !IS_NPC(victim) && !IS_IMMORTAL(ch) &&
	((ch->level - victim->level > 5) || (victim->level - ch->level > 5)))
	    return true;

	if ( !IS_NPC(ch) && !IS_NPC(victim) && !IS_IMMORTAL(ch)
	&& (ch->pcdata->pk_state == 0) )
	    return true;

	if ( !IS_NPC(ch) && !IS_NPC(victim) && !IS_IMMORTAL(ch)
	&& (victim->pcdata->pk_state == 0) )
	    return true;

	/* PKilling allowed for members of castles */
	if (!IS_NPC(victim))
	    return false;

	/* cannot use spells if not in same group */
	if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	    return true;

	return false;
    }
}

/*
 * See if an attack justifies a KILLER flag.
 */
void check_killer( CHAR_DATA *ch, CHAR_DATA *victim )
{
    /*
     * Follow charm thread to responsible character.
     * Attacking someone's charmed char is hostile!
     */
    while ( IS_AFFECTED(victim, AFF_CHARM) && victim->master != NULL )
	victim = victim->master;

    if (victim == ch)
	return;

    /*
     * Check to see if it makes NPC hate PC
     */
    if (IS_NPC(victim) && !IS_NPC(ch))
    {
	add_hate(ch, victim);
	return;
    }

    /*
     * NPC's are fair game.
     */
    if ( IS_NPC(victim) )
	return;

    /*
     * Arenas are kewl
     */
    if ( IS_SET(ch->in_room->room_flags, ROOM_ARENA) )
	return;

    /* Nor is a DUEL staff forced: neither duellist is made WANTED for
       it, which would set the city guards on them and lift the level
       limit for every PK player (act_wiz.c). A duellist's charmie or
       pet joining in on the other duellist is the duel too: asked here,
       before the charm branch below makes its master WANTED. */
    if ( duel_pair( ch, victim ) )
	return;
    if ( IS_NPC(ch) && ch->master != NULL
    &&   ( IS_AFFECTED(ch, AFF_CHARM) || IS_SET(ch->act, ACT_PET) )
    &&   duel_pair( ch->master, victim ) )
	return;

    /*
     * Charm-o-rama.
     */
    if ( IS_SET(ch->affected_by, AFF_CHARM) )
    {
	if ( ch->master == NULL )
	{
	    char buf[MAX_STRING_LENGTH];

	    snprintf(buf, sizeof(buf), "Check_killer: %s bad AFF_CHARM",
		IS_NPC(ch) ? ch->short_descr : ch->name );
	    bug( buf, 0 );
	    affect_strip( ch, gsn_charm_person );
	    REMOVE_BIT( ch->affected_by, AFF_CHARM );
	    return;
	}

	if (ch->master == victim)
	    return;

	if (!IS_NPC(ch->master) && !IS_NPC(victim) )
	{
	    if ( !IS_SET(victim->act, PLR_WANTED)
	    &&   !IS_SET(ch->act, PLR_WANTED) )
	    {
		send_to_char("*** You are now WANTED!! ***\n\r", ch->master );
		SET_BIT(ch->master->act, PLR_WANTED);
	    }
	}

	stop_follower( ch );
	return;
    }

    /*
     * NPC's are cool of course (as long as not charmed).
     * Hitting yourself is cool too (bleeding).
     * And current killers stay as they are.
     */
    if ( IS_NPC(ch) ||   ch == victim )
			return;

	if ( !IS_SET(victim->act, PLR_WANTED)
	&&   !IS_SET(ch->act, PLR_WANTED) )
	{
	    send_to_char( "*** You are now WANTED!! ***\n\r", ch );
	    SET_BIT(ch->act, PLR_WANTED);
	    save_char_obj( ch );
	}
	return;

}



/*
 * Check for parry.
 */
bool check_parry( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int chance;

    if ( !IS_AWAKE(victim) )
			return false;

    if ( IS_NPC(victim) )
    {
	chance  = UMIN( 30, victim->level );
    }
    else
    {
      if(victim->class != CLASS_MONK)
		if ( get_eq_char( victim, WEAR_WIELD ) == NULL)
	    return false;
	chance  = victim->pcdata->learned[gsn_parry] / 2;
    }

    if ( number_percent( ) >= chance + victim->level - ch->level )
			return false;
    	act( "You\x02\x0B parry\x02\x01 $n's attack.",  ch, NULL, victim, TO_VICT    );
    	act( "$N\x02\x0B parries\x02\x01 your attack.", ch, NULL, victim, TO_CHAR    );
    	check_improve(victim,gsn_parry,true,6);
    	return true;
}



/*
 * Check for dodge.
 */
bool check_dodge( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int chance;

    if ( !IS_AWAKE(victim) )
	return false;

    if ( IS_NPC(victim) )
	chance  = UMIN( 30, victim->level );
    else
	chance  = victim->pcdata->learned[gsn_dodge] / 2;

    /* A tumble makes a player far harder to hit (abilities_round.c). */
    tumble_dodge_bonus( victim, &chance );

    if ( number_percent( ) >= chance + victim->level - ch->level )
	return false;

    act( "You\x02\x0B dodge\x02\x01 $n's attack.", ch, NULL, victim, TO_VICT    );
    act( "$N\x02\x0B dodges\x02\x01 your attack.", ch, NULL, victim, TO_CHAR    );
    check_improve(victim,gsn_dodge,true,6);
    return true;
}

/* Check for hobbit ducking skill
   Coded by Ricochet on 1/22/98 */

bool check_ducking(CHAR_DATA *ch, CHAR_DATA *victim)
{

    if ( !IS_AWAKE(victim) )
        return false;

    if(victim->race != 4)
        return false;

    if (IS_NPC(victim))
        return false;

    if (number_percent() < 88)
        return false;

    act( "You\x02\x0B duck under\x02\x01 $n's attack.", ch, NULL, victim, TO_VICT );
    act( "$N\x02\x0B ducks under\x02\x01 your attack.", ch, NULL, victim, TO_CHAR );
    return true;
}

/*
 * Check for shield block.
 */
bool check_shield_block( CHAR_DATA *ch, CHAR_DATA *victim )
{
  int chance;
  int i;
  OBJ_DATA *obj;
  bool damaged = false;

    if ( !IS_AWAKE(victim) )
	return false;

    if ( (obj = get_eq_char( victim, WEAR_SHIELD )) == NULL )
       return false;

    if ( IS_NPC(victim) )
    {
	chance  = UMIN( 30, victim->level );
    }
    else
    {

	chance  = victim->pcdata->learned[gsn_shield_block] / 2;
    }

    if ( number_percent( ) >= chance + victim->level - ch->level )
	return false;

    /* A lucky blocker's shield takes it without harm (luck.c). */
    if(obj->item_type != ITEM_WEAPON && number_range (1,200) == 1
    && !luck_rescue( victim, "your shield takes the blow without a mark." ) )
    {
      if(number_percent () == 1)
      {
	act( "\x02\x0BYour shield BUCKLES under $n's onslaught.\x02\x01", ch,
	      NULL, victim, TO_VICT );
	act( "\x02\x0BYou shatter $N's shield!\x02\x01", ch, NULL, victim, TO_CHAR );
	send_to_char("Your shield cracks and falls into your pack -- take it to a repair shop.\n\r", victim);
	unequip_char(victim, obj);
	SET_BIT(obj->extra_flags, ITEM_DAMAGED);
	obj->condition = 0;
	return false;
      }
      else if(obj->level > 5)
      {
	 /* gear_file_armor does the bookkeeping: the bonus off at the old
	    values and back at the new (this once subtracted twice and never
	    re-applied, leaving a duplicate bonus that outlived the shield),
	    the points into the ledger REPAIR restores, and the dent as wear
	    REPAIR can see. It used to cut the
	    shield's worth to a third and leave condition at 100, so REPAIR
	    called a dented shield perfect -- and repair raising the worth
	    back undid the price cap a purchase sets (audit, 2026-10-21).
	    Worth is no longer how damage is recorded; a shop pays less for a
	    broken piece in get_cost. */
	 gear_file_armor( victim, obj );
	 damaged = true;
	 for (i = 0; i < 4; i++)
	 {
	   if(obj->value[i] <= 0)
	   {
	     act( "\x02\x0BYour shield buckles under $n's onslaught.\x02\x01", ch,
		NULL, victim, TO_VICT );
	     act( "\x02\x0BYou shatter $N's shield!\x02\x01", ch, NULL, victim, TO_CHAR );
	     send_to_char("Your shield falls into your pack -- take it to a repair shop.\n\r", victim);
	     unequip_char(victim, obj);
	     SET_BIT(obj->extra_flags, ITEM_DAMAGED);
	     obj->condition = 0;
	     return false;
	   }
	 }
      }
    }

    if(obj->item_type == ITEM_WEAPON)
    {
     act( "You\x02\x0B block\x02\x01 $n's attack with your $p.", ch, obj, victim, TO_VICT );
     act( "$N\x02\x0B blocks\x02\x01 your attack with $S $p.", ch, obj, victim, TO_CHAR );
    }
    else
    {
     act( "You\x02\x0B block\x02\x01 $n's attack with your shield.", ch, NULL, victim, TO_VICT );
     act( "$N\x02\x0B blocks\x02\x01 your attack with $S shield.", ch, NULL, victim, TO_CHAR );
    }
    check_improve(victim,gsn_shield_block,true,6);

    if(damaged)
      send_to_char("\x02\x0BYour shield has sustained some damage.\x02\x01\n\r",victim);

    return true;
}




/*
 * Set position of a victim.
 */
void update_pos( CHAR_DATA *victim )
		{

    if ( is_stunned_hyrule_ganon(victim) )
    {
       victim->position = POS_STUNNED;
       return;
    }

    if ( victim->hit > 0 )
    {
       if( victim->position <= POS_STUNNED )
	  victim->position = POS_STANDING;
       return;
    }

    if ( IS_NPC(victim) && victim->hit < 1 )
    {

	victim->position = POS_DEAD;
	return;
    }

    if ( victim->hit <= -11 )
    {
	victim->position = POS_DEAD;
	return;
    }

	 if ( victim->hit <= -6 ) victim->position = POS_MORTAL;
    else if ( victim->hit <= -3 ) victim->position = POS_INCAP;
    else                          victim->position = POS_STUNNED;

    return;
}



/*
 * Start fights.
 */
/*
 * Lag counts down every pulse for a player in a fight who has nothing
 * typed (owner, 2026-10-22). The input loop counts it only while a command
 * waits, so a player who typed KILL and then watched kept a whole round of
 * lag for the rest of the fight, damage()'s wimpy test (wait under half a
 * round) never passed, and WIMPY never fired. Stock ROM counted lag down
 * every pulse. A typed command is left to the input loop, and a walker to
 * walkto_update, so nothing is counted twice; bash and trip lag still hold
 * wimpy off until they wear away, as they hold off a typed FLEE.
 */
void fight_lag_update( void )
{
    DESCRIPTOR_DATA *d;
    CHAR_DATA *ch;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        if ( d->connected != CON_PLAYING || ( ch = d->character ) == NULL
        ||   ch->fighting == NULL || ch->wait <= 0 || IS_IMMORTAL(ch)
        ||   d->incomm[0] != '\0' )
            continue;
        if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->walkto_vnum != 0 )
            continue;
        --ch->wait;
    }
}


void set_fighting( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( ch->fighting != NULL )
    {
	bug( "Set_fighting: already fighting", 0 );
	return;
    }

    if ( IS_AFFECTED(ch, AFF_SLEEP) )
	affect_strip( ch, gsn_sleep );

    SET_CHAR_REF( ch, fighting, victim );
    ch->position = POS_FIGHTING;
    /* A fight ends a disguise on either side (abilities_trick.c). */
    trick_fight_started( ch );
    if ( victim != NULL )
	trick_fight_started( victim );
    encounter_fight( ch, victim );      /* seen against fought: encounter.c */
    bestiary_note_seen( ch, victim );   /* a foe fought is seen: bestiary.c */
    bestiary_note_seen( victim, ch );
    tutorial_fight( ch, victim );       /* a hint for after it: tutorial.c */
    /* An encounter's start, for log/progress.tsv: a mobile entering a
       fight (set_fighting is only ever for one not already in one), or
       struck by a player while in none, since a blow that kills never puts
       the mobile into the fight at all. Never cleared: damage() stops a
       dead victim's fight before group_gain reads this. */
    if ( IS_NPC(ch) )
    {
	if ( !progress_resume( ch, victim ) )     /* a chase carries on */
	{
	    ch->fight_began_ms = playlog_now_ms();
	    ch->encounter_seq = 0;      /* a new encounter: log/progress.tsv */
	    progress_engage( ch, victim );
	}
	hylog_engage( ch, victim );     /* a guardian's fight: log/hyrule.tsv */
    }
    else if ( victim != NULL && IS_NPC(victim) && victim->fighting == NULL
    &&        !progress_resume( victim, ch ) )
    {
	victim->fight_began_ms = playlog_now_ms();
	victim->encounter_seq = 0;
	progress_engage( victim, ch );
    }

    /* A new fight starts the meter from nothing. The last fight's
       numbers are kept right up to this moment, so the client can show
       them in between. */
    if ( !IS_NPC(ch) && ch->pcdata != NULL )
    {
	ch->pcdata->meter_damage = 0;
	ch->pcdata->meter_rounds = 0;
	ch->pcdata->meter_active = true;
	ch->pcdata->fight_taken = 0;
	ch->pcdata->fight_healed = 0;
	ch->pcdata->fight_direct = 0;
	ch->pcdata->fight_hp_seen = ch->hit;
	ch->pcdata->fight_hp_start = ch->hit;
	ch->pcdata->fight_mana_start = ch->mana;
    }

    return;
}



/*
 * Stop fights.
 */
void stop_fighting( CHAR_DATA *ch, bool fBoth )
{
    CHAR_DATA *fch;
    LIST_ITERATOR iter;

    if (ch->fighting != NULL) {
        CHAR_DATA *victim = ch->fighting;

        /* F6: guard against ch or victim not being in a room */
        if ( !IS_NPC(ch) && !IS_NPC(victim)
        &&   ch->in_room != NULL && victim->in_room != NULL ) {
	    if( IS_SET(ch->in_room->room_flags, ROOM_ARENA) && IS_SET(victim->in_room->room_flags, ROOM_ARENA) ) {
		ch->battleticks = 0;
	 	victim->battleticks = 0;
	    } else {
	       ch->battleticks     = BATTLE_TICKS;
               victim->battleticks = BATTLE_TICKS;
	       /* And no PRAY for a while after (oracle.c). */
	       oracle_note_pk_fight( ch );
	       oracle_note_pk_fight( victim );
	    }
	}
    }

    FOR_EACH_CHARACTER( iter, fch )
    {
        if ( fch == ch || ( fBoth && fch->fighting == ch ) )
        {
	    /* The fight is over; its numbers stay as "the last fight". */
	    if ( !IS_NPC(fch) && fch->pcdata != NULL )
	    {
		fch->pcdata->meter_active = false;
		fch->pcdata->fight_stopped_ms = playlog_now_ms();
	    }
	    /* The mobile's encounter, for log/progress.tsv: closed as
	       "parted" if nothing else closed it, kept for a chase. */
	    if ( IS_NPC(fch) && fch->fighting != NULL )
		progress_fight_stopped( fch, fch->fighting, "stopped" );
	    SET_CHAR_REF( fch, fighting, NULL );
	    fch->position = IS_NPC(fch) ? fch->default_pos : POS_STANDING;
	    update_pos( fch );
	}
    }

    /* A DUEL is over once neither is fighting the other (act_wiz.c). */
    duel_check( ch );
    return;
}



/*
 * Make a corpse out of a character.
 */
static bool add_loot_to_corpse( OBJ_DATA *corpse, int object_vnum )
{
    OBJ_INDEX_DATA *index;
    OBJ_DATA *drop;

    if ( corpse == NULL || ( index = get_obj_index(object_vnum) ) == NULL )
        return false;

    drop = create_object( index, 0 );
    obj_to_obj( drop, corpse );
    return true;
}

static void add_coin_piles_to_corpse( OBJ_DATA *corpse, long amount,
                                      int coin_type )
{
    while ( corpse != NULL && amount > 0 )
    {
        int pile = amount > INT_MAX ? INT_MAX : (int)amount;

        obj_to_obj( create_money(pile, coin_type), corpse );
        amount -= pile;
    }
}

/*
 * What a Hyrule enemy leaves behind, in the NES's spirit: most leave
 * nothing, some a rupee or a blue five, a heart now and then, more
 * rarely a fairy, and once in a long while a clock. The heart, fairy and
 * clock are one object per band (OBJ_VNUM_HYRULE_*_FIRST + band - 1),
 * written by scripts/build_hyrule_area.py and levelled to that band.
 *
 *   rupees 15%   five rupees 5%   heart 12%   fairy 3%   clock 1%
 */
static void hyrule_enemy_drop( OBJ_DATA *corpse, int vnum )
{
    int band;
    int kind;
    int roll;
    long rupees;

    if ( corpse == NULL || vnum < HYRULE_TIER_FIRST || vnum > HYRULE_TIER_LAST )
        return;

    kind = hyrule_enemy_kind( vnum );
    if ( kind == HYRULE_BLADE_TRAP_KIND || kind == HYRULE_BOULDER_KIND )
        return;

    band = ( vnum - HYRULE_TIER_FIRST ) % 10 + 1;
    if ( band < 1 || band > HYRULE_BANDS )
        return;

    roll = number_percent();
    rupees = hyrule_rupee_drop[band - 1];
    if ( roll <= 15 )
        add_coin_piles_to_corpse( corpse, rupees, TYPE_GOLD );
    else if ( roll <= 20 )
        add_coin_piles_to_corpse( corpse, rupees * 5, TYPE_GOLD );
    else if ( roll <= 32 )
        add_loot_to_corpse( corpse, OBJ_VNUM_HYRULE_HEART_FIRST + band - 1 );
    else if ( roll <= 35 )
        add_loot_to_corpse( corpse, OBJ_VNUM_HYRULE_FAIRY_FIRST + band - 1 );
    else if ( roll == 36 )
        add_loot_to_corpse( corpse, OBJ_VNUM_HYRULE_CLOCK_FIRST + band - 1 );
}

/* Marks what make_corpse's last producer put in the corpse, for the
   balance feed's drop and loot rows: anything at the top level not yet
   marked. Coin is left unmarked; nothing counts it as gear. */
static void corpse_tag_source( OBJ_DATA *corpse, const char *source )
{
    OBJ_DATA *obj;

    for ( obj = corpse->contains; obj != NULL; obj = obj->next_content )
        if ( obj->drop_source == NULL && obj->item_type != ITEM_MONEY )
            obj->drop_source = source;
}

OBJ_DATA *make_corpse( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *corpse;
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    char *name;

    if ( IS_NPC(ch) )
    {
	name            = ch->short_descr;
	corpse          = create_object(get_obj_index(OBJ_VNUM_CORPSE_NPC), 0);
	corpse->timer   = (sh_int)(number_range( 5, 7 ));
	if ( ch->new_gold > 0 )
	{
	    add_coin_piles_to_corpse( corpse, ch->new_gold, TYPE_GOLD );
	    ch->new_gold = 0;
	}
        if ( ch->new_copper > 0 )
        {
            add_coin_piles_to_corpse( corpse, ch->new_copper, TYPE_COPPER );
            ch->new_copper= 0;
        }
        if ( ch->new_silver > 0 )
        {
            add_coin_piles_to_corpse( corpse, ch->new_silver, TYPE_SILVER );
            ch->new_silver = 0;
        }
        if ( ch->new_platinum > 0 )
        {
            add_coin_piles_to_corpse( corpse, ch->new_platinum,
                                      TYPE_PLATINUM );
            ch->new_platinum = 0;
        }
	corpse->cost = 0;
    }
    else
    {
	name            = ch->name;
	corpse          = create_object(get_obj_index(OBJ_VNUM_CORPSE_PC), 0);
	/* A week, not half an hour (owner, 2026-10-23): Alaric's rotted while
	   he was away and a restart took the gear off the floor. */
	corpse->timer   = (sh_int) PC_CORPSE_TICKS;
	/* A death takes back any leave to loot NOLOOT gave (stock ROM, kept
	   on purpose, 2026-11-12): the protection is what comes back, never
	   what goes -- a leave given for one corpse is not left standing over
	   every later one. NOLOOT again after the death gives it. */
	REMOVE_BIT(ch->act,PLR_CANLOOT);
	if (!IS_SET(ch->act,PLR_WANTED))
	    corpse->owner = str_dup(ch->name);
	else
	    corpse->owner = NULL;
	corpse->cost = 0;

	snprintf(buf, sizeof(buf), "%s corpse", name);
	free_string( corpse->name);
	corpse->name = str_dup( buf );
    }

    corpse->level = ch->level;

    snprintf(buf, sizeof(buf), corpse->short_descr, name );
    free_string( corpse->short_descr );
    corpse->short_descr = str_dup( buf );

    snprintf(buf, sizeof(buf), corpse->description, name );
    free_string( corpse->description );
    corpse->description = str_dup( buf );

    for ( obj = ch->carrying; obj != NULL; obj = obj_next )
    {
	obj_next = obj->next_content;

	obj_from_char( obj );
	/* A mobile's potions, scrolls and air go off if nobody loots them.
	   A player's are their own: the timer stayed on whatever they took
	   back out of their corpse, so a Scroll of Farslay a death had passed
	   through crumbled two days later in the pack. */
	if ( IS_NPC(ch) )
	{
	if (obj->item_type == ITEM_POTION)
	    obj->timer = (sh_int)(number_range(100,300));
	if (obj->item_type == ITEM_SCROLL)
	    obj->timer = (sh_int)(number_range(200,500));
	if (obj->item_type == ITEM_SCUBA_GEAR)
	    {
		if(obj->value[0] == 0)
		  obj->timer = 2;
		else
		  obj->timer = (sh_int)(dice(5,obj->value[0]));
	    }
	}
	if (IS_SET(obj->extra_flags,ITEM_ROT_DEATH))
	    obj->timer = (sh_int)(number_range(5,10));
	/* A Hyrule guardian's key opens the treasure room and the chest
	   behind it, so it does not crumble away like an ordinary key; nor
	   does a dungeon's small key, kept as on the NES and kept at quit
	   (save.c) -- one won from a kill crumbled within the hour while its
	   finder went to town to heal (play journal, 2026-11-08). */
	if (obj->item_type == ITEM_KEY
	&&  !IS_HYRULE_BOSS_KEY(obj->pIndexData->vnum)
	&&  obj->pIndexData->vnum != HYRULE_SMALL_KEY
	&&  obj->pIndexData->vnum != OBJ_VNUM_HYRULE_SHOP_KEY
	&&  obj->pIndexData->vnum != OBJ_VNUM_HYRULE_SHOP_KEY_CHEAP)
	    obj->timer = (sh_int)(number_range(40,80));
	REMOVE_BIT(obj->extra_flags,ITEM_VIS_DEATH);
	REMOVE_BIT(obj->extra_flags,ITEM_ROT_DEATH);

	if ( IS_SET( obj->extra_flags, ITEM_INVENTORY ) )
	    extract_obj( obj );
	else
	{
	    obj->drop_source = "carried";
	    obj_to_obj( obj, corpse );
	}
    }

    /* A mobile is never the keeper of a bound Hyrule prize or tool --
       nothing places one on a mobile, and a creature may not take one
       (get_obj) -- so one it dies holding came by a hole, and goes with
       it rather than lie in a corpse anybody may loot (review,
       2026-11-10). Logged, since it means a way in was found. */
    if ( IS_NPC(ch) && hyrule_holds_bound( corpse ) )
    {
        snprintf( buf, sizeof(buf),
                  "Hyrule: mob %d died holding a bound object; destroyed.",
                  ch->pIndexData != NULL ? ch->pIndexData->vnum : 0 );
        log_string( buf );
        hyrule_destroy_bound_within( corpse );
    }

    corpse_registry_making( true );
    obj_to_room( corpse, ch->in_room );
    corpse_registry_making( false );
    /* Written down, to be made again from the death snapshot if a restart
       comes before it is fetched (corpses.c). */
    if ( !IS_NPC(ch) )
        corpse_registry_died( ch, corpse, player_snapshot_last_milestone() );

    if ( is_hyrule_ganon(ch) )
    {
        int loot_index;
        int loot_vnum;

        loot_index = number_range( 0,
            (int)(sizeof(hyrule_ganon_loot_vnums)
                / sizeof(hyrule_ganon_loot_vnums[0])) - 1 );
        loot_vnum = hyrule_ganon_loot_vnums[loot_index];
        if ( !add_loot_to_corpse(corpse, loot_vnum) )
            bug( "Make_corpse: missing Hyrule Ganon loot vnum %d.",
                 loot_vnum );
        corpse_tag_source( corpse, "ganon" );
    }

    if ( IS_NPC(ch) && ch->pIndexData != NULL )
    {
        hyrule_enemy_drop( corpse, ch->pIndexData->vnum );
        corpse_tag_source( corpse, "enemy" );
    }

    /* A Hyrule guardian leaves two pieces of its drop table (hyrule.c). */
    if ( IS_NPC(ch) )
    {
        hyrule_boss_drops( ch, corpse );
        corpse_tag_source( corpse, "guardian" );
    }

    /* The holiday's treat, now and then (holiday.c's table). */
    if ( IS_NPC(ch) )
    {
        holiday_corpse_drop( corpse, ch );
        corpse_tag_source( corpse, "holiday" );
    }

    /* Now and then, the map of the area it fell in (maps.c). */
    if ( IS_NPC(ch) )
    {
        map_corpse_drop( corpse, ch );
        corpse_tag_source( corpse, "map" );
    }

    /* Event boss drops: the table in season.c, which LOOK shows players,
       so what they were told and what falls cannot differ. */
    if ( IS_NPC(ch) && ch->pIndexData != NULL )
    {
        const EVENT_DROP *table = event_boss_drops( ch->pIndexData->vnum );

        if ( table != NULL )
        {
            bool fell = false;
            int fallback = 0;
            int i;

            for ( i = 0; table[i].vnum != 0; i++ )
            {
                if ( table[i].role == EVENT_DROP_FALLBACK )
                    fallback = table[i].vnum;
                if ( number_percent() <= table[i].chance
                &&   add_loot_to_corpse( corpse, table[i].vnum )
                &&   table[i].role != EVENT_DROP_RARE )
                    fell = true;
            }

            /* A two-day event boss never leaves an empty rare table. */
            if ( !fell && fallback != 0 )
                add_loot_to_corpse( corpse, fallback );
            corpse_tag_source( corpse, "event" );

            record_event_boss_defeat( ch );
        }
    }

    return corpse;
}



/*
 * Improved Death_cry contributed by Diavolo.
 */
void death_cry( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *was_in_room;
    char *msg;
    int door;
    int vnum;

    vnum = 0;
    msg = "You hear $n's death cry.";

    switch ( number_bits(4))
    {
    case  0: msg  = "$n hits the ground ... DEAD.";                     break;
    case  1:
        if (ch->material == 0)
        {
            msg  = "$n splatters blood on your armor.";
            break;
        }
        /* fall through */
    case  2:
        if (IS_SET(ch->parts,PART_GUTS))
        {
            msg = "$n spills $s guts all over the floor.";
            vnum = OBJ_VNUM_GUTS;
	}
	break;
    case  3:
	if (IS_SET(ch->parts,PART_HEAD))
	{
	    msg  = "$n's severed head plops on the ground.";
	    vnum = OBJ_VNUM_SEVERED_HEAD;
	}
	break;
    case  4:
	if (IS_SET(ch->parts,PART_HEART))
	{
	    msg  = "$n's heart is torn from $s chest.";
	    vnum = OBJ_VNUM_TORN_HEART;
	}
	break;
    case  5:
	if (IS_SET(ch->parts,PART_ARMS))
	{
	    msg  = "$n's arm is sliced from $s dead body.";
	    vnum = OBJ_VNUM_SLICED_ARM;
	}
	break;
    case  6:
	if (IS_SET(ch->parts,PART_LEGS))
	{
	    msg  = "$n's leg is sliced from $s dead body.";
	    vnum = OBJ_VNUM_SLICED_LEG;
	}
	break;
    case 7:
	if (IS_SET(ch->parts,PART_BRAINS))
	{
	    msg = "$n's head is shattered, and $s brains splash all over you.";
	    vnum = OBJ_VNUM_BRAINS;
	}
    }

    act( msg, ch, NULL, NULL, TO_ROOM );

    if ( vnum != 0 )
    {
	char buf[MAX_STRING_LENGTH];
	OBJ_DATA *obj;
	char *name;

	name            = IS_NPC(ch) ? ch->short_descr : ch->name;
	obj             = create_object( get_obj_index( vnum ), 0 );
	obj->timer      = (sh_int)(number_range( 4, 7 ));

	snprintf(buf, sizeof(buf), obj->short_descr, name );
	free_string( obj->short_descr );
	obj->short_descr = str_dup( buf );

	snprintf(buf, sizeof(buf), obj->description, name );
	free_string( obj->description );
	obj->description = str_dup( buf );

	if (obj->item_type == ITEM_FOOD)
	{
	    if (IS_SET(ch->form,FORM_POISON))
		obj->value[3] = 1;
	    else if (!IS_SET(ch->form,FORM_EDIBLE))
		obj->item_type = ITEM_TRASH;
	}

	obj_to_room( obj, ch->in_room );
    }

    if ( IS_NPC(ch) )
	msg = "You hear something's death cry.";
    else
	msg = "You hear someone's death cry.";

    was_in_room = ch->in_room;
    for ( door = 0; door <= 9; door++ )
    {
	EXIT_DATA *pexit;

	if ( ( pexit = was_in_room->exit[door] ) != NULL
	&&   pexit->u1.to_room != NULL
	&&   pexit->u1.to_room != was_in_room )
	{
	    ch->in_room = pexit->u1.to_room;
	    act( msg, ch, NULL, NULL, TO_ROOM );
	}
    }
    ch->in_room = was_in_room;

    return;
}



/* Swinging at somebody is the other way out of a meld. */
void shadowmeld_on_attack( CHAR_DATA *ch )
{
    if ( ch != NULL && !IS_NPC(ch) && IS_AFFECTED2(ch, AFF2_SHADOWMELD) )
        shadowmeld_break( ch, "You break from the shadows to strike." );
}

void raw_kill( CHAR_DATA *ch, CHAR_DATA *victim )
{
    raw_kill_internal( ch, victim, false );
}

static void raw_kill_internal( CHAR_DATA *ch, CHAR_DATA *victim,
                               bool bypass_hyrule_ganon )
{
    int i;
    int kill_luck = 0;
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;

    if ( !bypass_hyrule_ganon && hyrule_instant_kill_resisted( ch, victim ) )
        return;

    /* The black market dealer never dies, and the treasure goblin is only
       ever worn down: an instant kill is a hard blow to him (goblin.c,
       blackmarket.c). */
    if ( black_market_cheats_death( ch, victim )
    ||   cartographer_cheats_death( ch, victim )
    ||   treasure_goblin_cheats_death( ch, victim ) )
        return;
    /* An instant kill is one hard blow to a dungeon boss (dungeon.c). */
    if ( !bypass_hyrule_ganon && dungeon_boss_cheats_death( ch, victim ) )
        return;

    /* Every instant kill -- a fatality, a death ray, a slay -- arrives
       here without passing the yard's guard in damage(), so this is the
       one place that can promise the training dummy never dies. It
       stands back up whole; whatever fight it was in is over. */
    if ( is_training_dummy( victim ) )
    {
        stop_fighting( victim, true );
        victim->hit = victim->max_hit;
        victim->position = POS_STANDING;
        act( "$n wobbles on its post and rights itself, unharmed.",
             victim, NULL, NULL, TO_ROOM );
        return;
    }

    /* A dungeon counts its dead: a floor's creatures, its guardian and its
       boss, and a member's death (dungeon.c). */
    dungeon_death( victim, ch );

    /* A player's death moves everything they carry into a corpse and
       costs experience: keep a copy of them as they were, in case the
       death was a bug. */
    if ( !IS_NPC(victim) && !is_creator_in_person( victim ) )
    {
        player_snapshot_milestone( victim, "death", true );
        if ( ch != NULL && ch != victim && IS_NPC(ch) )
            progress_event( victim, "death", ch );  /* log/progress.tsv */
        playlog_death( ch, victim );                /* log/play.tsv */
        diary_death( victim, ch );                  /* diary.c */
        tutorial_death( victim );                   /* tutorial.c */
        if ( victim->wimpy == 0 )
            feature_hint( victim, FEAT_WIMPY, true );
        hylog_death( ch, victim );                  /* log/hyrule.tsv */
        gmcp_play_sound( victim, "death" );         /* Client.Media */
    }

    /* The creator cannot be killed by any route -- a death trap, a death
       ray, a slay, a fatality, a killing blow all arrive here, and all leave
       him at a single hit point, shielded, rather than dead. */
    if ( is_creator_in_person( victim ) )
    {
        stop_fighting( victim, true );
        victim->hit = 1;
        victim->position = POS_STANDING;
        act( "A bright and holy light wraps around $n -- $e cannot die.",
             victim, NULL, NULL, TO_ROOM );
        send_to_char(
            "A bright and holy light wraps around you -- you cannot die.\n\r",
            victim );
        return;
    }

    /* Both sides of a death, for whoever is watching either. This sat in
       raw_kill, which damage() never calls -- an ordinary death in combat
       comes straight here -- so in three weeks of watched play not one
       combat death or kill reached the log (2026-10-08). Below the
       deaths that are not deaths: Ganon re-forming, the dummy, the
       character who cannot die. */
    watch_log( victim, "died to %s",
        ch == NULL ? "nothing" :
        ( IS_NPC(ch) ? ch->short_descr : ch->name ) );
    if ( ch != NULL )
        watch_log( ch, "killed %s",
            IS_NPC(victim) ? victim->short_descr : victim->name );

    stop_fighting( victim, true );

    if(IS_SET(victim->act2,ACT2_LYCANTH) && IS_SWITCHED(victim) )
    {
	for ( obj = victim->carrying; obj != NULL; obj = obj_next )
	{
	   obj_next = obj->next_content;
	   obj_from_char( obj );
	   obj_to_room( obj, victim->in_room );
	}

	char_from_room(victim);
	char_to_room(victim,get_room_index(ROOM_VNUM_DEATH) );
	victim->hit         = UMAX( 1, victim->hit  );
	victim->mana        = UMAX( 1, victim->mana );
	victim->move        = UMAX( 1, victim->move );
	victim->position    = POS_RESTING;
	while ( victim->affected )
	  affect_remove( victim, victim->affected );
	victim->affected_by = 0;

/* OUCH BLACKBIRD
	while ( victim->affected_by2 )
	  affect_remove( victim, victim->affected );
*/

	victim->affected_by2 = 0;

	if(!is_affected( victim, skill_lookup("stunning blow") ) )
	{
	  AFFECT_DATA af;

	  af.type         = gsn_stunning_blow;
	  af.level        = victim->level;
	  af.duration     = (sh_int)(dice(1,3) + 1);
	  af.location     = APPLY_DEX;
	  af.modifier     = +1;
	  af.bitvector    = 0;
	  af.bitvector2   = AFF2_STUNNED;
	  affect_to_char( victim, &af );
	}
	return;
    }
    else
    {
      if ( !IS_NPC(victim) )
        achievement_record_death( victim );
      death_cry( victim );
      if ( is_treasure_goblin( victim ) )
        treasure_goblin_slain( ch, victim );
      /* The map of where he fell, into his pack and so the corpse. */
      if ( is_cartographer( victim ) )
        cartographer_slain( ch, victim );
      if ( is_disaster_dragon( victim ) )
        disaster_dragon_slain( ch, victim );
      /* The killer's luck (a pet's master's), for the rare drops below. */
      kill_luck = clover_luck( ch );
      /* A four-leaf clover's pot of gold, into the purse the corpse
         takes its coin from. */
      holiday_kill( ch, victim );
      /* And now and then a lucky killer's extra coin (luck.c). */
      luck_kill_find( ch, victim );
      if ( IS_NPC(victim) )
      {
        hylog_guardian_down( ch, victim );          /* log/hyrule.tsv */
        /* A guardian's key for each player the kill credits (hyrule.c). */
        hyrule_guardian_slain( ch, victim );
      }
      {
        OBJ_DATA *corpse = make_corpse( victim );

        if ( IS_NPC(victim) )
        {
          /* The creator's FATE MAP, and a clover's luck at a map (fate.c,
             holiday.c). */
          fate_kill_map( ch, victim, corpse );
          map_corpse_drop_lucky( corpse, victim, kill_luck );
          reward_hyrule_hero_tunic( ch, victim );
          /* "10th enemy has the bomb" (hyrule.c). */
          hyrule_note_kill( ch, victim );
          /* What the kill left to take, for balance (log/progress.tsv). */
          progress_drop( ch, victim, corpse );
          /* On a dungeon floor: untouched until taken out (dungeon.c). */
          dungeon_corpse_untouched( corpse );
        }
      }
    }

    victim->battleticks = 0;

    if ( IS_NPC(victim) )
    {
      if(victim->ridden && victim->master != NULL && !IS_NPC(victim->master) )
	 victim->master->pcdata->mounted = false;

      /* You lose your pet when it is killed - Rico 8/2/98. Only when it is
         the pet: any charmed follower or raised undead dying used to clear
         the pointer too, stranding the real pet or mount -- unsaved,
         unkillable, and still pointing at its owner after they quit. */
      if (victim->master != NULL && victim->master->pet == victim)
         SET_CHAR_REF( victim->master, pet, NULL );

	victim->pIndexData->killed++;
	kill_table[URANGE(0, victim->level, MAX_LEVEL-1)].killed++;
	/* Track mob kill for session stats */
	if (!IS_NPC(ch))
	    ch->pcdata->session_kills++;
	achievement_record_kill(ch, victim);
	{
	  /* The last foe of a Hyrule room: its hidden items appear. Whether
	     this was a foe is read now; the mobile is gone after extraction,
	     and any other death must not clear the room again. */
	  ROOM_INDEX_DATA *death_room = victim->in_room;
	  bool foe_died = hyrule_foe( victim );

	  extract_char( victim, true );
	  hyrule_room_cleared( death_room, foe_died );
	  hylog_room_cleared( ch, death_room, foe_died );
	}
	return;
    }

    /* Every player's death is a whole one. This used to be skipped in a
       ROOM_JAIL room, which kept a prisoner in the cell only while the
       cell was flagged and dropped the rest of the death; the sentence
       itself now keeps them there (char_to_room, jail.c), so the death
       room a death sends them to is the cell. */
    {
        /* Track PK kill and death for session stats */
        if (!IS_NPC(ch) && ch != victim)
            ch->pcdata->session_pk_kills++;
        victim->pcdata->session_deaths++;

        /* Death log */
        {
            FILE *dfp = fopen( "../log/deaths.log", "a" );
            if ( dfp != NULL )
            {
                char *ts = ctime( &current_time );
                ts[strlen(ts)-1] = '\0';   /* strip trailing newline */
                fprintf( dfp, "[%s] DEATH: %s (level %d) killed by %s in %s [vnum %d]\n",
                    ts,
                    victim->name, victim->level,
                    ( ch == victim ) ? "themselves"
                        : IS_NPC(ch) ? ch->short_descr : ch->name,
                    victim->in_room ? victim->in_room->name : "unknown",
                    victim->in_room ? victim->in_room->vnum : 0 );
                fclose( dfp );
            }
        }
       {
	   /* The move to the death room is the death's, whatever was running. */
	   const char *was = playlog_reason( "death" );

	   extract_char( victim, false );
	   playlog_reason( was );
       }
    }

    while ( victim->affected )
	affect_remove( victim, victim->affected );
    victim->affected_by = 0;

/* OUCH BLACKBIRD
    while ( victim->affected_by2 )
	affect_remove( victim, victim->affected );
*/

    victim->affected_by2 = 0;
    /* What the race gives (an elf's infravision) and the gear still worn
       go on; a death used to take them until the next login. */
    reapply_innate_affects( victim );

    for (i = 0; i < 4; i++)
	victim->armor[i]= 100;

    if ( victim->pcdata->mounted)
      victim->pcdata->mounted = false;

    victim->position = POS_RESTING;

    victim->hit         = UMAX( 1, victim->hit  );
    victim->mana        = UMAX( 1, victim->mana );
    victim->move        = UMAX( 1, victim->move );

    REMOVE_BIT(victim->act, PLR_BOUGHT_PET);
    /* The post-death file, on the disk: it is what settles the death's
       transfer to the corpse (corpses.c). Until it lands, the corpse may
       not be looted and a crash undoes the death from the old file. */
    corpse_registry_death_settle( victim );

    /* Not easy to get rid of those pesky flags! */
    if (!IS_NPC(ch) && !IS_NPC(victim))
    {
  	if(!IS_SET(ch->act, PLR_WANTED) && IS_SET(victim->act, PLR_WANTED))
	    REMOVE_BIT(victim->act, PLR_WANTED);
    }
    return;
}



/*
 * The fight ledger's hit points (log/progress.tsv): losses through
 * damage() are counted there, and reflection where it happens; anything
 * else that moved hit points between two looks is seen here -- a rise is
 * healing (spells, potions, regeneration, a drain), a drop is a direct
 * loss (a trap, a disaster, a special's bite). Healing was inferred as
 * now - start + taken, which went negative after any loss damage() never
 * saw (review, 2026-10-27).
 */
void fight_ledger_observe( CHAR_DATA *ch )
{
    int delta;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    delta = ch->hit - ch->pcdata->fight_hp_seen;
    if ( delta > 0 )
        ch->pcdata->fight_healed += delta;
    else if ( delta < 0 )
        ch->pcdata->fight_direct -= delta;
    ch->pcdata->fight_hp_seen = ch->hit;
}

void group_gain( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *gch;
  /*  CHAR_DATA *lch;*/
    int xp;
    int members;
    int group_levels;

    /*
     * Monsters don't get kill xp's or alignment changes.
     * P-killing doesn't help either.
     * Dying of mortal wounds or poison doesn't give xp to anyone!
     */
    if ( !IS_NPC(victim) )
	return;

    /* Dying of poison, plague or a wound gives no experience, as ever --
       but a quest that wanted it dead is done. The credit goes to whoever
       it was fighting (or their master); it used to go to nobody, and the
       target was gone. */
    if ( victim == ch )
    {
	if ( victim->fighting != NULL && victim->fighting != victim )
	    quest_record_kill( victim->fighting, victim );
	return;
    }

    /* A charmed servant is no kill: a necromancer raised a vampire for 75
       mana and killed it for its experience, over and over. */
    if ( IS_AFFECTED(victim, AFF_CHARM) && victim->master != NULL
    &&   !IS_NPC(victim->master) )
	return;

    /* Nor is raised undead, charmed or not. Striking your own servant
       breaks its charm on the first blow (stop_follower in damage()), so
       the test above never saw a vampire its necromancer MURDERed: full
       experience for 75 mana, as often as the mana lasted. */
    if ( victim->pIndexData != NULL
    &&   victim->pIndexData->vnum == MOB_VNUM_ANIMATE )
	return;

    quest_record_kill(ch, victim);

    /* A close call: the killing blow struck on a twentieth of your hit
       points or less (achievements.c). */
    if ( !IS_NPC(ch) && ch->hit > 0 && ch->max_hit > 0 && pool_at_most( ch->hit, ch->max_hit, 1, 20 ) )
    {
	achievement_record_event( ch, ACHIEVEMENT_EVENT_KILL_LOW_HP, true );
	diary_close_call( ch, "won a fight near death" );      /* diary.c */
    }

    members = 0;
    group_levels = 0;
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ( is_same_group( gch, ch ) )
	{
	    members++;
	    group_levels += gch->level;
	}
    }

    if ( members == 0 )
    {
	bug( "Group_gain: members.", members );
	members = 1;
	group_levels = ch->level ;
    }

    /* The mobile's death, once, before what it pays each player
       (log/progress.tsv: one slain row, a reward row per player). */
    {
	int players = 0, pets = 0;

	for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
	    if ( is_same_group( gch, ch ) )
	    {
		if ( IS_NPC(gch) )
		    pets++;
		else
		    players++;
	    }
	progress_slain( ch, victim, players, pets );
    }

  /*  lch = (ch->leader != NULL) ? ch->leader : ch;*/

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ( !is_same_group( gch, ch ) || IS_NPC(gch))
	    continue;

	/* A dungeon's creature pays a share of the member's own level, by
	   the run's rules and its cap (dungeon.c), or nothing. */
	if ( dungeon_award_kill( gch, victim, members ) )
	{
	    alignment_check_gear( gch );
	    continue;
	}

	xp = xp_compute( gch, victim, group_levels, members );
	{
	    /* Rested: as much again from the pool while it lasts. */
	    int rested = rest_xp_bonus( gch, xp );

	    if ( rested > 0 )
		snprintf(buf, sizeof(buf),
		    "You receive %d experience points (%d of them rested).\n\r",
		    xp + rested, rested );
	    else
		snprintf(buf, sizeof(buf), "You receive %d experience points.\n\r", xp );
	    send_to_char( buf, gch );
	    if ( rested > 0 && gch->pcdata != NULL && gch->pcdata->rest_xp <= 0 )
		send_to_char( "You no longer feel rested.\n\r", gch );
	    {
		long before = gch->exp;

		playlog_exp_as( "kills" );
		gain_exp( gch, xp + rested );
		/* What gain_exp accepted, not what was offered: the level 50
		   stop and the remort cap take some or all of it. */
		progress_kill( gch, victim, xp, rested, gch->exp - before, members,
		               coins_to_copper( victim ) );
		diary_kill( gch, victim );              /* diary.c */
		tutorial_kill( gch );                   /* tutorial.c */
		errand_kill( gch, victim );             /* errand.c */
	    }
	}

	/* The kill may have carried them across a line (alignment.c). */
	alignment_check_gear( gch );
    }

    return;
}



/*
 * Compute xp for a kill.
 * Also adjust alignment of killer.
 * Edit this function to change xp computations.
 */
int xp_compute( CHAR_DATA *gch, CHAR_DATA *victim, int total_levels,
	       int number_in_group )
{
    int xp,base_exp;
    float group_bonus;
    int level_range;

    level_range = victim->level - gch->level + 3;

    /* compute the base exp */
    switch (level_range)
    {

default :       base_exp =   0;         break;
case -9 :       base_exp =   1;         break;
case -8 :       base_exp =   2;         break;
case -7 :       base_exp =   5;         break;
case -6 :       base_exp =  10;         break;
case -5 :       base_exp =  15;         break;
case -4 :       base_exp =  25;         break;
case -3 :       base_exp =  35;         break;
case -2 :       base_exp =  45;         break;
case -1 :       base_exp =  60;         break;
case  0 :       base_exp = 100;         break;
case  1 :       base_exp = 125;         break;
case  2 :       base_exp = 150;         break;
case  3 :       base_exp = 175;         break;
case  4 :       base_exp = 200;         break;
	}

	if (level_range > 4)
base_exp = 200 + 50 * (level_range - 4);

    /* Group bonus */
    switch (number_in_group)
    {
	default :       group_bonus = 1;        break;
	case  2 :       group_bonus = (float)(1.15);     break;
	case  3 :       group_bonus = 1.25;     break;
	case  4 :       group_bonus = (float)(1.3);      break;
	case  5 :       group_bonus = 1.25;     break;
	case  6 :       group_bonus = 1.25;     break;
    }

    /* do alignment computations */

    /* You are what you slay (alignment.c): the evil move you toward the
       light, the good toward the dark, the neutral not at all. The old
       rule pushed you away from every victim, so the ends were one-way
       doors, and the table below it paid as little as a quarter of a kill
       for choosing the wrong victim. Now the other side pays more and
       nothing pays less. */
    /* calculate exp multiplier -- from the alignment the slayer had when
       they struck, before this kill moves it */
    xp = base_exp * alignment_xp_percent( gch, victim ) / 100;

    alignment_kill( gch, victim );

    /* more exp at the low levels. Raised from 10 to 25. EC */
    if (gch->level < 6)
	xp = 25 * xp / (gch->level + 4);

    /* little bonus to get em started */
    if (gch->level > 5 && gch->level < 10)
	 xp = 15 * xp / (gch->level + 4);

    /* Got em hooked now, so make it a little harder */
    if (gch->level > 35 )
	xp =  15 * xp / (gch->level - 10 );

/* Increased level XP due to lack of mobs - Killum. */


    if (gch->level > 35 && gch->level < 54)
		xp +=  (int)(1.5 * xp);

	if (gch->level == 55)
		xp +=  (int)(1.5 * xp);

	if (gch->level == 56)
	  xp +=  (int)(1.75 * xp);

	if (gch->level == 57)
	  xp +=  (int)(1.75 * xp);

	if (gch->level == 58)
	  xp +=  (int)(1.5 * xp);


  /* TOok out the time exp shit GR */

    /* add bonus xp if mob has special abilities. add as see fit */
    /* OFF_SUMMONER is an offensive flag: read from act, its bit is
       ACT_NOPURGE, and every no-purge mobile was paid the bonus while no
       summoner ever was (2026-11-15). */
    if(IS_NPC(victim) && xp > 0 &&
    (   IS_SET(victim->off_flags, OFF_SUMMONER)
     || IS_SET(victim->affected_by, AFF_SANCTUARY)
     || IS_SET(victim->imm_flags, IMM_MAGIC)
     || victim->spec_fun != 0) )
      xp += (int)(xp * .15);

    /* randomize the rewards */
    xp = number_range (xp * 3/4, xp * 5/4);

    /* adjust for grouping */
    xp = (int)((double)xp * gch->level/total_levels * group_bonus);

    /* 20% slower mortal levelling (1-50) across the board; Hero (51+) unchanged. */
    if ( gch->level < LEVEL_HERO && xp > 0 )
        xp = UMAX( 1, ( xp * 4 ) / 5 );

    return xp;
}


/* FISTS OF FURY strikes with a different element each blow (the blow's
   count is its damage type), and the message names it (owner,
   2026-11-22): "unaffected by your fists of fury" on a creature immune to
   fire read as a bug (Trentlin's report, 2026-11-21). Set by
   do_fists_of_fury around its damage() call only. */
static const char *fists_noun = NULL;

static const char *fists_element_noun( int dam_type )
{
    switch ( dam_type )
    {
    case DAM_PIERCE:    return "needle-sharp fists of fury";
    case DAM_SLASH:     return "knife-edged fists of fury";
    case DAM_FIRE:      return "blazing fists of fury";
    case DAM_COLD:      return "frost-wreathed fists of fury";
    case DAM_LIGHTNING: return "crackling fists of fury";
    case DAM_ACID:      return "acid-slick fists of fury";
    default:            return "fists of fury";
    }
}

void dam_message( CHAR_DATA *ch, CHAR_DATA *victim,int dam,int dt,bool immune )
{
    char buf1[256], buf2[256], buf3[256];
    const char *vs;
    const char *vp;
    const char *attack;
    char punct;
    int old_dam;
    old_dam = dam;

    /* Resolve TYPE_UNDEFINED: treat as plain hit (no named attack) */
    if ( dt == TYPE_UNDEFINED )
	dt = TYPE_HIT;

/*
    if (!IS_NPC(ch) && (dam > 40)) dam = 40 + (dam - 40) * 2;
*/

	 if ( dam ==   0 ) { vs = "miss";       vp = "misses";          }
    else if ( dam <=   4 ) { vs = "scratch";    vp = "scratches";       }
    else if ( dam <=   8 ) { vs = "graze";      vp = "grazes";          }
    else if ( dam <=  12 ) { vs = "hit";        vp = "hits";            }
    else if ( dam <=  16 ) { vs = "injure";     vp = "injures";         }
    else if ( dam <=  20 ) { vs = "wound";      vp = "wounds";          }
    else if ( dam <=  24 ) { vs = "maul";       vp = "mauls";           }
    else if ( dam <=  28 ) { vs = "decimate";   vp = "decimates";       }
    else if ( dam <=  32 ) { vs = "devastate";  vp = "devastates";      }
    else if ( dam <=  36 ) { vs = "maim";       vp = "maims";           }
    else if ( dam <=  40 ) { vs = "MUTILATE";   vp = "MUTILATES";       }
    else if ( dam <=  44 ) { vs = "DISEMBOWEL"; vp = "DISEMBOWELS";     }
    else if ( dam <=  48 ) { vs = "DISMEMBER";  vp = "DISMEMBERS";      }
    else if ( dam <=  52 ) { vs = "MASSACRE";   vp = "MASSACRES";       }
    else if ( dam <=  56 ) { vs = "MANGLE";     vp = "MANGLES";         }
    else if ( dam <=  60 ) { vs = "*** DEMOLISH ***";
			     vp = "*** DEMOLISHES ***";                 }
    else if ( dam <=  80 ) { vs = "*** DEVASTATE ***";
			     vp = "*** DEVASTATES ***";                 }
    else if ( dam <= 120)  { vs = "^^^ DESTROY ^^^";
			     vp = "^^^ DESTROYS ^^^";                  }
    else if ( dam <= 150)  { vs = "=== OBLITERATE ===";
			     vp = "=== OBLITERATES ===";                }
    else if ( dam <= 200)  { vs = "<<< ERADICATE >>>";
			     vp = "<<< ERADICATES >>>";                 }
    else if ( dam <= 250)  { vs = ">>> ANNIHILATE <<<";
			     vp = ">>> ANNIHILATES <<<";                }
    else                   { vs = "do UNSPEAKABLE things to";
			     vp = "does UNSPEAKABLE things to";         }

	 punct   = (dam <= 24) ? '.' : '!';

				    if ( dt == TYPE_HIT )
				    {
					/*
					 * A weapon whose attack type is 0 lands
					 * here rather than in the named-attack
					 * branch below, and so did bare hands.
					 * That branch grew damage numbers and
					 * this one did not, so DAMAGENUMBERS
					 * worked for every weapon in the world
					 * except the fifteen odd ones.  Same
					 * rule as below: you see your own
					 * numbers, the victim sees theirs, and
					 * bystanders never see any.
					 */
					if (ch  == victim)
					{
					  if (!IS_NPC(ch) && IS_SET(ch->act, PLR_DAMAGE_NUMBERS))
					  {
					    snprintf(buf1, sizeof(buf1), "$n \x02\x0A%s\x02\x01 $melf%c",vp,punct);
					    snprintf(buf2, sizeof(buf2), "You \x02\x0A%s\x02\x01 yourself%c [\x02\x0A-%d\x02\x01]",vs,punct,dam);
					  }
					  else
					  {
					    snprintf(buf1, sizeof(buf1), "$n \x02\x0A%s\x02\x01 $melf%c",vp,punct);
					    snprintf(buf2, sizeof(buf2), "You \x02\x0A%s\x02\x01 yourself%c",vs,punct);
					  }
					}
					else
					{
					  snprintf(buf1, sizeof(buf1), "$n \x02\x0A%s\x02\x01 $N%c",  vp, punct );

					  if (!IS_NPC(ch) && IS_SET(ch->act, PLR_DAMAGE_NUMBERS))
					    snprintf(buf2, sizeof(buf2), "You \x02\x0A%s\x02\x01 $N%c [\x02\x0A-%d\x02\x01]", vs, punct, dam );
					  else
					    snprintf(buf2, sizeof(buf2), "You \x02\x0A%s\x02\x01 $N%c", vs, punct );

					  if (!IS_NPC(victim) && IS_SET(victim->act, PLR_DAMAGE_NUMBERS))
					    snprintf(buf3, sizeof(buf3), "$n \x02\x0A%s\x02\x01 you%c [\x02\x0A-%d\x02\x01]", vp, punct, dam );
					  else
					    snprintf(buf3, sizeof(buf3), "$n \x02\x0A%s\x02\x01 you%c", vp, punct );
					}
				    }
				    else
				    {
					if ( dt == gsn_fists_of_fury && fists_noun != NULL )
	    attack      = fists_noun;
	else if ( dt >= 0 && dt < MAX_SKILL )
	    attack      = skill_table[dt].noun_damage;
	else if ( dt >= TYPE_HIT
	&& dt <= TYPE_HIT + MAX_DAMAGE_MESSAGE)
	    attack      = attack_table[dt - TYPE_HIT].name;
	else
	{
	    bug( "Dam_message: bad dt %d.", dt );
	    dt  = TYPE_HIT;
	    attack  = attack_table[0].name;
	}

	if (immune)
	{
	    if (ch == victim)
	    {
		snprintf(buf1, sizeof(buf1),"$n is\x02\x0A unaffected\x02\x01 by $s own %s.",attack);
		snprintf(buf2, sizeof(buf2),"Luckily, you are immune to that.");
	    }
	    else
	    {
		snprintf(buf1, sizeof(buf1),"$N is\x02\x0A unaffected\x02\x01 by $n's %s!",attack);
		snprintf(buf2, sizeof(buf2),"$N is\x02\x0A unaffected\x02\x01 by your %s!",attack);
		snprintf(buf3, sizeof(buf3),"$n's %s is\x02\x0A powerless\x02\x01 against you.",attack);
	    }
	}
	else
	{
		if (ch == victim)
		{
		if (IS_SET(ch->act, PLR_DAMAGE_NUMBERS))
			{
			snprintf(buf1, sizeof(buf1), "$n's %s\x02\x0A %s\x02\x01 $m%c [\x02\x0A-%d\x02\x01]", attack, vp, punct, dam);
			snprintf(buf2, sizeof(buf2), "Your %s\x02\x0A %s\x02\x01 you%c [\x02\x0A-%d\x02\x01]", attack, vp, punct, dam);
			}
		else
			{
			snprintf(buf1, sizeof(buf1), "$n's %s\x02\x0A %s\x02\x01 $m%c", attack, vp, punct);
			snprintf(buf2, sizeof(buf2), "Your %s\x02\x0A %s\x02\x01 you%c", attack, vp, punct);
			}
		}
	else
		{
		/* buf1 -- bystanders never see raw numbers */
		snprintf(buf1, sizeof(buf1), "$n's %s\x02\x0A %s\x02\x01 $N%c", attack, vp, punct);
		/* buf2 -- attacker sees numbers based on their own setting */
		if (IS_SET(ch->act, PLR_DAMAGE_NUMBERS))
			snprintf(buf2, sizeof(buf2), "Your %s\x02\x0A %s\x02\x01 $N%c [\x02\x0A-%d\x02\x01]", attack, vp, punct, dam);
		else
			snprintf(buf2, sizeof(buf2), "Your %s\x02\x0A %s\x02\x01 $N%c", attack, vp, punct);
		/* buf3 -- victim sees numbers based on their own setting */
		if (!IS_NPC(victim) && IS_SET(victim->act, PLR_DAMAGE_NUMBERS))
			snprintf(buf3, sizeof(buf3), "$n's %s\x02\x0A %s\x02\x01 you%c [\x02\x0A-%d\x02\x01]", attack, vp, punct, dam);
		else
			snprintf(buf3, sizeof(buf3), "$n's %s\x02\x0A %s\x02\x01 you%c", attack, vp, punct);
		}
	}
    }

    /* Routine blow lines: each recipient's SCREENREADER COMBAT setting
       decides whether they get one (comm.c act_new). */
    act_blow_dam = UMAX( 0, old_dam );
    if (ch == victim)
    {
	act(buf1,ch,NULL,NULL,TO_ROOM);
	act(buf2,ch,NULL,NULL,TO_CHAR);
    }
    else
    {
	act( buf1, ch, NULL, victim, TO_NOTVICT );
	act( buf2, ch, NULL, victim, TO_CHAR );
	act( buf3, ch, NULL, victim, TO_VICT );
    }
    act_blow_dam = -1;
    dam = old_dam;
    return;
}




/*
 * Disarm a creature.
 * Caller must check for successful attack.
 */
/*
 * Does a warrior's grip hold against something trying to take their
 * weapon?
 *
 * Every attempt is practice, won or lost, which is the only way past
 * what a guildmaster can teach. Callers emit their own message: losing
 * a weapon to a disarm and losing one to a numbing touch do not read
 * the same, and the reply should match what was tried.
 *
 * Only the wielding hand needs this. A dual-wielded second weapon is
 * worn in WEAR_SHIELD and nothing in combat takes a weapon from that
 * slot, so both hands are covered between them.
 */
bool heros_grip_holds( CHAR_DATA *victim )
{
    bool held;
    int grip;

    if ( !is_warrior_warrior( victim ) && !has_full_kit( victim ) )
        return false;

    if ( ( grip = get_skill( victim, gsn_heros_grip ) ) <= 0 )
        return false;

    held = number_percent( ) <= grip;
    check_improve( victim, gsn_heros_grip, held, 1 );

    return held;
}


void disarm( CHAR_DATA *ch, CHAR_DATA *victim )
{
    OBJ_DATA *obj;

    if ( ( obj = get_eq_char( victim, WEAR_WIELD ) ) == NULL )
	return;

    if ( IS_OBJ_STAT(obj,ITEM_NOREMOVE))
    {
	act("$S weapon won't budge!",ch,NULL,victim,TO_CHAR);
	act("$n tries to \x02\x0C" "disarm\x02\x01 you, but your weapon won't budge!",
	    ch,NULL,victim,TO_VICT);
	act("$n tries to \x02\x0C" "disarm\x02\x01 $N, but fails.",ch,NULL,victim,TO_NOTVICT);
	return;
    }

    /*
     * Heroic grip.  Nothing is done to the weapon -- the warrior simply
     * holds on -- so unlike a bewitched weapon they can still put it
     * down whenever they like.
     */
    if ( heros_grip_holds( victim ) )
    {
        act("You wrench at $N's weapon, but $E grips it like iron!",
            ch,NULL,victim,TO_CHAR);
        act("$n tries to \x02\x0C" "disarm\x02\x01 you -- you tighten "
            "your grip and hold fast!",
            ch,NULL,victim,TO_VICT);
        act("$n tries to \x02\x0C" "disarm\x02\x01 $N, but $N holds on "
            "through sheer strength.",
            ch,NULL,victim,TO_NOTVICT);
        return;
    }

    act( "$n DISARMS! you and sends your weapon flying!",
	 ch, NULL, victim, TO_VICT    );
    act( "You\x02\x0C disarm\x02\x01 $N!",  ch, NULL, victim, TO_CHAR    );
    act( "$n\x02\x0C disarms\x02\x01 $N!",  ch, NULL, victim, TO_NOTVICT );

    obj_from_char( obj );
    /* Empty Hands: a monster's weapon really left its hand. */
    if ( IS_NPC(victim) && !IS_NPC(ch) && !is_training_dummy( victim )
    &&   !is_staff( ch ) )
	achievement_count( ch, ACH_CTR_DISARMS, 1 );
    if ( IS_OBJ_STAT(obj,ITEM_NODROP) || IS_OBJ_STAT(obj,ITEM_INVENTORY) )
	obj_to_char( obj, victim );
    else
    {
	obj_to_room( obj, victim->in_room );
	if (IS_NPC(victim) && victim->wait == 0 && can_see_obj(victim,obj))
	    get_obj(victim,obj,NULL);
    }

    return;
}

void do_berserk( CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);
    int chance, hp_percent;

    if ((chance = get_skill(ch,gsn_berserk)) == 0
    ||  (IS_NPC(ch) && !IS_SET(ch->off_flags,OFF_BERSERK))
    ||  (!IS_NPC(ch)
    &&   !skill_level_reached( ch, gsn_berserk )))
    {
	send_to_char("You turn red in the face, but nothing happens.\n\r",ch);
	return;
    }

    if (IS_AFFECTED(ch,AFF_BERSERK) || is_affected(ch,gsn_berserk)
    ||  is_affected(ch,skill_lookup("frenzy")))
    {
	send_to_char("You get a little madder.\n\r",ch);
	return;
    }

    if (IS_AFFECTED(ch,AFF_CALM))
    {
	send_to_char("You're feeling to mellow to berserk.\n\r",ch);
	return;
    }

    if (ch->mana < 50)
    {
	send_to_char("You can't get up enough energy.\n\r",ch);
	return;
    }

    /* modifiers */

    /* fighting */
    if (ch->position == POS_FIGHTING)
	chance += 10;

    /* damage -- below 50% of hp helps, above hurts */
    hp_percent = pool_percent( ch->hit, ch->max_hit );
    chance += 25 - hp_percent/2;

    if ( skill_roll_landed( ch, number_percent() < chance ) )
    {
	AFFECT_DATA af;

	WAIT_STATE(ch,PULSE_VIOLENCE);
	ch->mana -= 50;
	ch->move /= 2;

	/* heal a little damage */
	ch->hit += ch->level * 2;
	ch->hit = UMIN(ch->hit,ch->max_hit);

	send_to_char("Your pulse races as you are consumned by rage!\n\r",ch);
	act("$n gets a wild look in $s eyes.",ch,NULL,NULL,TO_ROOM);
	check_improve(ch,gsn_berserk,true,2);

	af.type         = gsn_berserk;
	af.level        = ch->level;
	af.duration     = (sh_int)(number_fuzzy(ch->level / 8));
	af.modifier     = UMAX(1,ch->level/5);
	af.bitvector    = AFF_BERSERK;
	af.bitvector2   = 0;
	af.location     = APPLY_HITROLL;
	affect_to_char(ch,&af);

	af.location     = APPLY_DAMROLL;
	affect_to_char(ch,&af);

	af.modifier     = UMAX(10,10 * (ch->level/5));
	af.location     = APPLY_AC;
	affect_to_char(ch,&af);
    }

    else
    {
	WAIT_STATE(ch,3 * PULSE_VIOLENCE);
	ch->mana -= 25;
	ch->move /= 2;

	send_to_char("Your pulse speeds up, but nothing happens.\n\r",ch);
	check_improve(ch,gsn_berserk,false,2);
    }
}

void do_bash( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;
    one_argument(argument,arg);

    if ( (chance = get_skill(ch,gsn_bash)) == 0
    ||   (IS_NPC(ch) && !IS_SET(ch->off_flags,OFF_BASH))
    ||   (!IS_NPC(ch)
    &&    !skill_level_reached( ch, gsn_bash )))
    {
	send_to_char("Bashing? What's that?\n\r",ch);
	return;
    }

    if (arg[0] == '\0')
    {
	victim = ch->fighting;
	if (victim == NULL)
	{
	    send_to_char("But you aren't fighting anyone!\n\r",ch);
	    return;
	}
    }

    else if ((victim = get_char_room(ch,arg)) == NULL)
    {
	send_to_char("They aren't here.\n\r",ch);
	return;
    }

    if (victim->position < POS_FIGHTING)
    {
	act("You'll have to let $M get back up first.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if(victim->ridden || (!IS_NPC(victim) && victim->pcdata->mounted) )
    {
      send_to_char("You can't bash riders or steeds.\n\r",ch);
      return;
    }

    if (victim == ch)
    {
	send_to_char("You try to bash your brains out, but fail.\n\r",ch);
	return;
    }

    if (is_safe(ch,victim))
	return;

    /* Nothing knocks down a warrior inside a bladestorm (abilities_hero.c). */
    if ( bladestorm_shrugs( ch, victim, "bash" ) )
    {
	WAIT_STATE( ch, skill_table[gsn_bash].beats );
	return;
    }

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
	send_to_char("Kill stealing is not permitted.\n\r",ch);
	return;
    }

    if (IS_AFFECTED(ch,AFF_CHARM) && ch->master == victim)
    {
	act("But $N is your friend!",ch,NULL,victim,TO_CHAR);
	return;
    }

    if( !IS_NPC(victim) && victim->pcdata->dcount >= 6 )
    {
	send_to_char("They have been killed 6 times already this login.\n\r",ch);
	send_to_char("How bout picking on someone else?\n\r",ch);
	return;
    }

    if ( IS_AFFECTED2(victim, AFF2_GHOST ) )
    {
        act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
        act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
        return;
    }

    if ( IS_AFFECTED2(ch, AFF2_GHOST ) )
    {
        send_to_char("You cannot attack while in this form.\n\r",ch);
        return;
    }


    /* modifiers */

    /* size  and weight */
    chance += query_carry_weight(ch) / 25;
    chance -= query_carry_weight(victim) / 25;

    if (ch->size < victim->size)
	chance += (ch->size - victim->size) * 25;
    else
	chance += (ch->size - victim->size) * 10;


    /* stats */
    chance += get_curr_stat(ch,STAT_STR);
    chance -= get_curr_stat(victim,STAT_DEX) * 4/3;

    /* speed */
    if (IS_SET(ch->off_flags,OFF_FAST))
	chance += 10;
    if (IS_SET(victim->off_flags,OFF_FAST))
	chance -= 20;

    /* level */
    chance += (ch->level - victim->level) * 10;

    /* now the attack */
    if ( skill_roll_landed( ch, number_percent() < chance ) )
    {

	act("$n sends you sprawling with a powerful BASH!",
		ch,NULL,victim,TO_VICT);
	act("You SLAM into $N, and send $M flying!",ch,NULL,victim,TO_CHAR);
	act("$n sends $N sprawling with a powerful bash.",
		ch,NULL,victim,TO_NOTVICT);
	check_improve(ch,gsn_bash,true,1);

	WAIT_STATE(victim, 2 * PULSE_VIOLENCE);
	WAIT_STATE(ch,skill_table[gsn_bash].beats);
	victim->position = POS_RESTING;
	damage(ch,victim,number_range(2,2 + 2 * ch->size + chance/20),gsn_bash,
	    DAM_NONE);

    }
    else
    {
	damage(ch,victim,0,gsn_bash,DAM_NONE);
	act("You fall flat on your face!",
	    ch,NULL,victim,TO_CHAR);
	act("$n falls flat on $s face.",
	    ch,NULL,victim,TO_NOTVICT);
	act("You evade $n's bash, causing $m to fall flat on $s face.",
	    ch,NULL,victim,TO_VICT);
	check_improve(ch,gsn_bash,false,1);
	ch->position = POS_RESTING;
	WAIT_STATE(ch,skill_table[gsn_bash].beats * 3/2);
    }
}

void do_dirt( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;

    one_argument(argument,arg);

    if ( (chance = get_skill(ch,gsn_dirt)) == 0
    ||   (IS_NPC(ch) && !IS_SET(ch->off_flags,OFF_KICK_DIRT))
    ||   (!IS_NPC(ch)
    &&    !skill_level_reached( ch, gsn_dirt )))
    {
	send_to_char("You get your feet dirty.\n\r",ch);
	return;
    }

    if (arg[0] == '\0')
    {
	victim = ch->fighting;
	if (victim == NULL)
	{
	    send_to_char("But you aren't in combat!\n\r",ch);
	    return;
	}
    }

    else if ((victim = get_char_room(ch,arg)) == NULL)
    {
	send_to_char("They aren't here.\n\r",ch);
	return;
    }

    if (IS_AFFECTED(victim,AFF_BLIND))
    {
	act("$e's already been blinded.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if (victim == ch)
    {
	send_to_char("Very funny.\n\r",ch);
	return;
    }

    if( IS_AFFECTED2(victim, AFF2_GHOST) )
    {
	send_to_char("Pretty original kicking dirt at a ghost.\n\r",ch);
	return;
    }

    if( IS_AFFECTED2(ch, AFF2_GHOST) )
    {
	send_to_char("A ghost trying to kick dirt, pretty original.\n\r",ch);
	return;
    }

    if( !IS_NPC(victim) && victim->pcdata->dcount >= 6 )
    {
	send_to_char("They have been killed 6 times already this login.\n\r",ch);
	send_to_char("How bout picking on someone else?\n\r",ch);
	return;
    }

    if (is_safe(ch,victim))
	return;

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
	send_to_char("Kill stealing is not permitted.\n\r",ch);
	return;
    }

    if (IS_AFFECTED(ch,AFF_CHARM) && ch->master == victim)
    {
	act("But $N is such a good friend!",ch,NULL,victim,TO_CHAR);
	return;
    }

    /* modifiers */

    /* dexterity */
    chance += get_curr_stat(ch,STAT_DEX);
    chance -= 2 * get_curr_stat(victim,STAT_DEX);

    /* speed  */
    if (IS_SET(ch->off_flags,OFF_FAST) || IS_AFFECTED(ch,AFF_HASTE))
	chance += 10;
    if (IS_SET(victim->off_flags,OFF_FAST) || IS_AFFECTED(victim,AFF_HASTE))
	chance -= 25;

    /* level */
    chance += (ch->level - victim->level) * 2;

    /* sloppy hack to prevent false zeroes */
    if (chance % 5 == 0)
	chance += 1;

    /* terrain */

    switch(ch->in_room->sector_type)
    {
	case(SECT_INSIDE):              chance -= 20;   break;
	case(SECT_CITY):                chance -= 10;   break;
	case(SECT_FIELD):               chance +=  5;   break;
	case(SECT_FOREST):                              break;
	case(SECT_HILLS):                               break;
	case(SECT_MOUNTAIN):            chance -= 10;   break;
	case(SECT_WATER_SWIM):          chance  =  0;   break;
	case(SECT_WATER_NOSWIM):        chance  =  0;   break;
	case(SECT_AIR):                 chance  =  0;   break;
	case(SECT_DESERT):              chance += 10;   break;
    }

    if (chance == 0)
    {
	send_to_char("There isn't any dirt to kick.\n\r",ch);
	return;
    }

    /* now the attack */
    if ( skill_roll_landed( ch, number_percent() < chance ) )
    {
	AFFECT_DATA af;
	ROOM_INDEX_DATA *kicked_in = victim->in_room;

	act("$n is blinded by the dirt in $s eyes!",victim,NULL,NULL,TO_ROOM);
	WAIT_STATE(ch,skill_table[gsn_dirt].beats);
	damage(ch,victim,number_range(2,5),gsn_dirt,DAM_NONE);
	if ( gone_after_blow( victim, kicked_in ) )
	    return;  /* the dirt finished them */
	send_to_char("You can't see a thing!\n\r",victim);
	check_improve(ch,gsn_dirt,true,2);

	af.type         = gsn_dirt;
	af.level        = ch->level;
	af.duration     = 0;
	af.location     = APPLY_HITROLL;
	af.modifier     = -4;
	af.bitvector    = AFF_BLIND;
	af.bitvector2   = 0;
	affect_to_char(victim,&af);
    }
    else
    {
	damage(ch,victim,0,gsn_dirt,DAM_NONE);
	check_improve(ch,gsn_dirt,false,2);
	WAIT_STATE(ch,skill_table[gsn_dirt].beats);
    }
}

void do_trip( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance, f_chance;

    one_argument(argument,arg);

    if ( (chance = get_skill(ch,gsn_trip)) == 0
    ||   (IS_NPC(ch) && !IS_SET(ch->off_flags,OFF_TRIP))
    ||   (!IS_NPC(ch)
	  && !skill_level_reached( ch, gsn_trip )))
    {
	send_to_char("Tripping?  What's that?\n\r",ch);
	return;
    }


    if (arg[0] == '\0')
    {
	victim = ch->fighting;
	if (victim == NULL)
	{
	    send_to_char("But you aren't fighting anyone!\n\r",ch);
	    return;
	}
    }

    else if ((victim = get_char_room(ch,arg)) == NULL)
    {
	send_to_char("They aren't here.\n\r",ch);
	return;
    }

    if (is_safe(ch,victim))
	return;

    /* Nothing knocks down a warrior inside a bladestorm (abilities_hero.c). */
    if ( bladestorm_shrugs( ch, victim, "trip" ) )
    {
	WAIT_STATE( ch, skill_table[gsn_trip].beats );
	return;
    }

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
	send_to_char("Kill stealing is not permitted.\n\r",ch);
	return;
    }

    if (IS_AFFECTED(victim,AFF_FLYING))
    {
	act("$S feet aren't on the ground.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if(victim->ridden || (!IS_NPC(victim) && victim->pcdata->mounted) )
    {
      send_to_char("You can't trip riders or steeds.\n\r",ch);
      return;
    }

    if (victim->position < POS_FIGHTING)
    {
	act("$N is already down.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if (victim == ch)
    {
	send_to_char("You fall flat on your face!\n\r",ch);
	WAIT_STATE(ch,2 * skill_table[gsn_trip].beats);
	act("$n trips over $s own feet!",ch,NULL,NULL,TO_ROOM);
	return;
    }

    if (IS_AFFECTED(ch,AFF_CHARM) && ch->master == victim)
    {
	act("$N is your beloved master.",ch,NULL,victim,TO_CHAR);
	return;
    }

    if ( IS_AFFECTED2(victim, AFF2_GHOST ) )
    {
        act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
        act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
        return;
    }

    if ( IS_AFFECTED2(ch, AFF2_GHOST ) )
    {
        send_to_char("You cannot attack while in this form.\n\r",ch);
        return;
    }


    /* modifiers */

    /* size */
    if (ch->size < victim->size)
	chance += (ch->size - victim->size) * 10;  /* bigger = harder to trip */

    /* dex */
    chance += get_curr_stat(ch,STAT_DEX);
    chance -= get_curr_stat(victim,STAT_DEX) * 3 / 2;

    /* speed */
    if (IS_SET(ch->off_flags,OFF_FAST) || IS_AFFECTED(ch,AFF_HASTE))
	chance += 10;
    if (IS_SET(victim->off_flags,OFF_FAST) || IS_AFFECTED(victim,AFF_HASTE))
	chance -= 20;

    /* level */
    chance += (ch->level - victim->level) * 2;

    f_chance = dice(1,25);
    chance -= f_chance;

    /* now the attack */
    if ( skill_roll_landed( ch, number_percent() < chance ) )
    {
	act("$n trips you and you go down!",ch,NULL,victim,TO_VICT);
	act("You trip $N and $N goes down!",ch,NULL,victim,TO_CHAR);
	act("$n trips $N, sending $M to the ground.",ch,NULL,victim,TO_NOTVICT);
	check_improve(ch,gsn_trip,true,1);

	WAIT_STATE(victim,2 * PULSE_VIOLENCE);
	WAIT_STATE(ch,skill_table[gsn_trip].beats);
	victim->position = POS_RESTING;
	damage(ch,victim,number_range(2, 2 +  2 * victim->size),gsn_trip,
	    DAM_NONE);
    }
    else
    {
	damage(ch,victim,0,gsn_trip,DAM_NONE);
	WAIT_STATE(ch,skill_table[gsn_trip].beats*2/3);
	check_improve(ch,gsn_trip,false,1);
    }
}



void do_kill( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Kill whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( !IS_NPC(victim) )
    {
	if ( !IS_SET(victim->act, PLR_WANTED))
	{
	    send_to_char( "You must MURDER a player.\n\r", ch );
	    return;
	}
    }

    if ( victim == ch )
    {
	send_to_char( "You hit yourself.  Ouch!\n\r", ch );
	multi_hit( ch, ch, TYPE_UNDEFINED );
	return;
    }

    if ( is_safe( ch, victim ) )
	return;



    if ((!IS_NPC(ch)) && (victim->fighting != NULL) && (!IS_NPC(victim))
    &&  !duel_pair( ch, victim ))
    {   if ((ch->pcdata->pk_state != 1) ||
            ((ch->pcdata->pk_state == 1) && (victim->pcdata->pk_state != 1)))
        {   send_to_char("Kill stealing is not permitted.\n\r",ch);
	    return;
	}
    }

    if (IS_NPC(victim) && (victim->fighting != NULL) &&
	!is_same_group(ch,victim->fighting))
    {
        send_to_char("Kill stealing is not permitted.\n\r",ch);
        return;
    }

    if ( IS_AFFECTED(ch, AFF_CHARM) && ch->master == victim )
    {
	act( "$N is your beloved master.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( ch->position == POS_FIGHTING )
    {
	send_to_char( "You do the best you can!\n\r", ch );
	return;
    }

    if ( IS_SET( victim->act, ACT_NOKILL) )
    {
	act("$N slaps you and leaves in a huff!",ch,NULL,victim,TO_CHAR);
	act("$N disappears in a clap of thunder!",ch,NULL,victim,TO_ROOM);
	extract_char(victim, true);
	return;
    }

    if ( IS_AFFECTED2(victim, AFF2_GHOST ) )
    {
	act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2(ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    WAIT_STATE( ch, 1 * PULSE_VIOLENCE );
    check_killer( ch, victim );
    multi_hit( ch, victim, TYPE_UNDEFINED );
    return;
}



void do_murde( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    send_to_char( "If you want to MURDER, spell it out.\n\r", ch );
    return;
}



void do_murder( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Murder whom?\n\r", ch );
	return;
    }

    if (IS_AFFECTED(ch,AFF_CHARM) || (IS_NPC(ch) && IS_SET(ch->act,ACT_PET)))
	return;

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim == ch )
    {
	send_to_char( "Suicide is a mortal sin.\n\r", ch );
	return;
    }

    if ( is_safe( ch, victim ) )
	return;

    /* KILL has always refused these; MURDER never asked. */
    if ( IS_NPC(victim) && IS_SET( victim->act, ACT_NOKILL) )
    {
	act("$N slaps you and leaves in a huff!",ch,NULL,victim,TO_CHAR);
	act("$N disappears in a clap of thunder!",ch,NULL,victim,TO_ROOM);
	extract_char(victim, true);
	return;
    }

    if( IS_IMMORTAL(ch) || IS_IMMORTAL(victim) )
	return;

    if(victim->fighting && !IS_NPC(ch) && !IS_NPC(victim)
    && !duel_pair( ch, victim )) {
        if(ch->pcdata->pk_state != 1 || victim->pcdata->pk_state != 1) {
            send_to_char("Kill stealing is not permitted.\n\r",ch);
            return;
        }
    }

    if(IS_NPC(victim) && victim->fighting &&
        !is_same_group(ch,victim->fighting)) {
        send_to_char("Kill stealing is not permitted.\n\r",ch);
        return;
    }

    if ( IS_AFFECTED(ch, AFF_CHARM) && ch->master == victim )
    {
	act( "$N is your beloved master.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( IS_AFFECTED2(victim, AFF2_GHOST ) )
    {
	act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2(ch, AFF2_GHOST ) )
    {
	send_to_char("You may not murder in this form.\n\r",ch);
	return;
    }


    if ( ch->position == POS_FIGHTING )
    {
	send_to_char( "You do the best you can!\n\r", ch );
	return;
    }

    if( !IS_NPC(victim) && victim->pcdata->on_quest == 1 )
    {
	send_to_char( "They are on a heroquest leave them alone!\n\r",ch);
	return;
    }

    if ( !IS_NPC(ch) && ch->pcdata->on_quest == 1 )
    {
	send_to_char( "Dont you have better things do like quest?\n\r",ch);
	return;
    }

    if( !IS_NPC(victim) && victim->pcdata->dcount >= 6 )
    {
	send_to_char( "They have been killed six times already this login.\n\r",ch);
	send_to_char( "How bout picking on someone else?\n\r",ch);
	return;
    }

    if ((ch->in_room->vnum == ROOM_VNUM_TEMPLE) || (victim->in_room->vnum == ROOM_VNUM_TEMPLE) ||
        (ch->in_room->vnum == ROOM_VNUM_ALTAR) || (victim->in_room->vnum == ROOM_VNUM_ALTAR))
    {
        send_to_char( "Not in the temple my dear.\n\r",ch);
        return;
    }


    WAIT_STATE( ch, 1 * PULSE_VIOLENCE );
    if (IS_NPC(ch))
	snprintf(buf, sizeof(buf), "Help! I am being attacked by %s!",ch->short_descr);
    else
	snprintf(buf, sizeof(buf), "Help!  I am being attacked by %s!", ch->name );
    do_yell( victim, buf );
    check_killer( ch, victim );
    multi_hit( ch, victim, TYPE_UNDEFINED );
    return;
}

void do_smite( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    int chance;
		int weapondamage;

    one_argument( argument, arg );

    chance = 0;

    if (( arg[0] == '\0' ) && (ch->fighting == NULL))
    {
        send_to_char( "Smite whom?\n\r", ch );
        return;
    }

    if (IS_NPC(ch))
       return;

    if (ch->fighting == NULL)
       victim = get_char_room( ch, arg ) ;
    else
       victim = ch->fighting;

    if (victim == NULL)
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ((chance =  2 * get_skill(ch,gsn_smite) / 3) <= 5)
    {
      send_to_char("Better go practice the skill some more. \n\r",ch);
      return;
    }

    if ( victim == ch )
    {
        send_to_char( "Smiting yourself is not a good idea.\n\r", ch );
        return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
        act("Your smite passes right thru $N!",ch,NULL,victim,TO_CHAR);
        act("$n's smite passes right thru $N!",ch,NULL,victim,TO_ROOM);
        return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
        send_to_char("You have to be solid to be able to smite.\n\r",ch);
        return;
    }

    if ( is_safe( ch, victim ) )
      return;

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
        send_to_char("Kill stealing is not permitted.\n\r",ch);
        return;
    }

    if ( ( obj = get_eq_char( ch, WEAR_WIELD ) ) == NULL)
    {
        send_to_char( "You need to wield a weapon to smite.\n\r", ch );
        return;
    }

    check_killer( ch, victim );

    if (get_curr_stat(ch,STAT_STR) > 22)
        chance += 10;

    if (get_curr_stat(ch,STAT_DEX) > 24)
        chance += 10;

    chance += ch->level;
    chance -= victim->level;

    WAIT_STATE( ch, skill_table[gsn_smite].beats );

    if ( !IS_AWAKE(victim)
    ||   skill_roll_landed( ch, number_percent( ) < chance ) )
    {
        check_improve(ch,gsn_smite,true,1);
        multi_hit( ch, victim, gsn_smite );

		weapondamage = number_percent();
        if (weapondamage < 4)
		{
           /* re-fetch weapon -- it may have been disarmed during multi_hit */
           obj = get_eq_char( ch, WEAR_WIELD );
           /* The strain wears the weapon down; only a weapon worn to
              nothing breaks, as damage_eq breaks armour. It broke
              outright on every such roll -- one smite in thirty-three
              left a warrior unarmed mid-fight (class review,
              2026-10-26). A full repair is the same coin either way. */
           if ( obj != NULL )
               obj->condition = sh_int_clamp( obj->condition - number_range( SMITE_WEAR_MIN, SMITE_WEAR_MAX ) );
           if ( obj != NULL && obj->condition > 0 )
           {
               act( "Your $p groans under the blow.", ch, obj, NULL, TO_CHAR );
               obj = NULL;
           }
           if ( obj != NULL )
           {
               act("\n\r** Your weapon makes a loud CRACK and is badly damaged!\n\r**",ch,NULL,victim,TO_CHAR);
               act("$n's weapon makes a terrible cracking sound and is badly damaged!",ch,NULL,victim,TO_ROOM);
               obj->condition = 0;
               SET_BIT(obj->extra_flags, ITEM_DAMAGED);
               if ( obj->wear_loc != WEAR_NONE )
                   unequip_char(ch, obj);
               send_to_char("Your weapon falls into your pack -- take it to a repair shop.\n\r", ch);
               snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s's weapon was broken by a smite.", ch->name);
               log_string( log_buf );
               wizinfo( log_buf, MAX_LEVEL);
           }
        }



    }
    else
    {
        check_improve(ch,gsn_smite,false,1);
        damage( ch, victim, 0, gsn_smite,DAM_NONE );
    }
    return;
}


/* A backstab that kills leaves a second's pause, not the skill's six
   (owner, Dec 3, 2026: "the wait after a backstab when it kills is too
   long"): the fight is over, and the next victim is the point. A miss or
   a blow that leaves the victim standing keeps the full wait. */
#define BACKSTAB_KILL_WAIT      PULSE_PER_SECOND

static void backstab_kill_wait( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( IS_NPC(ch) || ch->fighting != NULL )
        return;
    /* Dead: a mobile is extracted (its memory on the free list), a
       player is moved to the altar. */
    if ( !char_is_live( victim ) || victim->position == POS_DEAD
    ||   victim->in_room != ch->in_room )
        ch->wait = UMIN( ch->wait, BACKSTAB_KILL_WAIT );
}

void do_backstab( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    int chance;

    one_argument( argument, arg );

    /* In a Shadow Dance, BACKSTAB alone is at the foe in front of you
       (abilities_hero.c). */
    if ( arg[0] == '\0' && shadow_dancing( ch ) && ch->fighting != NULL )
	victim = ch->fighting;
    else if ( arg[0] == '\0' )
    {
	send_to_char( "Backstab whom?\n\r", ch );
	return;
    }
    else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if(!IS_NPC(ch) && get_skill(ch,gsn_backstab) <= 1)
    {
      send_to_char("Better go practice the skill some more. Might cut yourself.\n\r",ch);
      return;
    }

    if ( victim == ch )
    {
	send_to_char( "How can you sneak up on yourself?\n\r", ch );
	return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your backstab passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's backstab passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You can't backstab in this form.\n\r",ch);
	return;
    }

    if ( is_safe( ch, victim ) )
      return;

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
	send_to_char("Kill stealing is not permitted.\n\r",ch);
	return;
    }

    if ( ( obj = get_eq_char( ch, WEAR_WIELD ) ) == NULL)
    {
	send_to_char( "You need to wield a weapon to backstab.\n\r", ch );
	return;
    }

    /* Shadow Dance: mid-fight, at full strength (abilities_hero.c). */
    if ( ch->fighting != NULL && !shadow_dancing( ch ) )
    {
	send_to_char( "You can't backstab while fighting.\n\r", ch );
	return;
    }

    if( IS_NPC(ch) )
    {
      if(number_percent() > 100 - ch->level)
	multi_hit( ch, victim, gsn_backstab );
      return;
    }

    if ( !IS_NPC(victim) && victim->pcdata->dcount >= 6 )
    {
        WAIT_STATE( ch, skill_table[gsn_backstab].beats );
        send_to_char("Go pick on someone else.\n\r",ch);
        return;
    }

    /* Shadow Dance lifts it only mid-fight (review, 2026-12-01). */
    if( victim->hit < victim->max_hit/3
    &&  !( shadow_dancing( ch ) && ch->fighting != NULL ) )
    {
        /* Not a missed roll: a wounded victim cannot be caught unawares,
           and "You failed." read as one (2026-10-13). */
        WAIT_STATE( ch, skill_table[gsn_backstab].beats );
        act( "$N is hurt and suspicious ... you can't sneak up.", ch,  NULL, victim, TO_CHAR );
        return;
    }

    check_killer( ch, victim );

    chance=ch->pcdata->learned[gsn_fatality]/20;

    if (get_curr_stat(ch,STAT_DEX) > 22)
        chance +=1;

    if (get_curr_stat(ch,STAT_DEX) > 24)
        chance +=1;

    if ((ch->level > victim->level+9) && IS_NPC(victim))
        chance +=3;

    if (!IS_NPC(victim))
        chance /=2;

    if (victim->position == POS_SLEEPING)
        chance *=2;

    if (ch->level < victim->level)
        chance = 0;

    if(ch->pcdata->learned[gsn_fatality] < 2)
        chance = 0;

    /* A Shadow Dance's backstab mid-fight is a blow, never an instant
       kill (abilities_hero.c). */
    if ( ch->fighting != NULL )
        chance = 0;

    /* The training dummy cannot die, so it cannot be finished either:
       a fatality skipped damage() and the yard's guard on it, and killed
       the dummy outright. The backstab lands as a backstab instead, and
       counts on the meter like any other blow. */
    if ( is_training_dummy( victim ) )
        chance = 0;

    /* Nor the treasure goblin, whose death is a chase, or the black market
       dealer: fatality() pays group_gain before it kills. */
    if ( is_unfindable_mob( victim ) )
        chance = 0;

    /* The divinely warded never suffer a fatality, and Ganon and Gohma
       only fall to their arrows: the backstab lands as a backstab. */
    if ( is_divinely_warded( victim ) || hyrule_defies_instant_death( victim ) )
        chance = 0;

    /* A clover's luck: the killer's raises it, a lucky victim's lowers
       it, only where a fatality could happen at all (holiday.c). */
    if ( chance > 0 )
        chance = UMAX( 1, chance + CLOVER_FATALITY_STEP
                                   * ( clover_luck( ch ) - clover_luck( victim ) ) );

    if ((chance >= number_percent()) && chance !=0)
    {
      fatality(ch,victim);
      backstab_kill_wait( ch, victim );
      return;
    }

/*  Old fatality equation replaced by Ricochet on 10/3/97 */



    WAIT_STATE( ch, skill_table[gsn_backstab].beats );
    if ( !IS_AWAKE(victim)
    ||   IS_NPC(ch)
    ||   skill_roll_landed( ch, number_percent( ) < ch->pcdata->learned[gsn_backstab] ) )
    {
	check_improve(ch,gsn_backstab,true,1);
	multi_hit( ch, victim, gsn_backstab );
	backstab_kill_wait( ch, victim );
    }
    else
    {
	check_improve(ch,gsn_backstab,false,1);
	damage( ch, victim, 0, gsn_backstab,DAM_NONE );
    }

    return;
}



void do_flee( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    ROOM_INDEX_DATA *was_in;
    ROOM_INDEX_DATA *now_in;
    CHAR_DATA *victim;
    int attempt;
    int fled_on;

    if ( ( victim = ch->fighting ) == NULL )
    {
	if ( ch->position == POS_FIGHTING )
	    ch->position = POS_STANDING;
	send_to_char( "You aren't fighting anyone.\n\r", ch );
	achievement_record_event( ch, ACHIEVEMENT_EVENT_FLEE_NOTHING, true );
	return;
    }
    /* Hamstrung: no flight, typed or WIMPY, a player's or a mobile's
       (AFF2_HOLD, abilities_round.c). */
    if ( is_held( ch ) )
    {
	send_to_char( "Your hamstrung leg will not carry you away!\n\r", ch );
	return;
    }
    /* Nor out of your own bladestorm (abilities_hero.c). */
    if ( bladestorm_holds( ch ) )
    {
	send_to_char( "You are caught up in your own bladestorm and cannot flee!\n\r", ch );
	return;
    }
    /* The hit points fled on, before the way out can change them. */
    fled_on = ch->hit;
    was_in = ch->in_room;
    /* Eight tries at a random one of ten directions: about the odds the
       old six tries at eight gave, now that SE and SW can be drawn. */
    for ( attempt = 0; attempt < 8; attempt++ )
    {
	EXIT_DATA *pexit;
	int door;

	/* In a smoke cloud, and in a dungeon (rooms of one or two compass
	   exits, where eight random tries of ten failed a flee from a dead
	   end two times in five: owner, Dec 4, 2026), every try is a real
	   way out (abilities_trick.c). */
	door = ( smoke_fills( was_in ) || dungeon_room( was_in ) )
	     ? smoke_flee_door( ch, was_in ) : number_door( );
	if ( ( pexit = was_in->exit[door] ) == 0
	||   pexit->u1.to_room == NULL
	||   IS_SET(pexit->exit_info, EX_CLOSED)
	|| ( IS_NPC(ch)
	&&   IS_SET(pexit->u1.to_room->room_flags, ROOM_NO_MOB) ) )
	    continue;

	{
	    /* Deaths so far: a trap on the way out or in kills inside
	       move_char and moves a player to the death room, which reads
	       as a room other than was_in, and the room captured after the
	       move cannot tell an escape from that (review, 2026-11-02). */
	    long deaths = IS_NPC(ch) ? 0 : ch->pcdata->achievement_deaths;

	    move_char( ch, door, false );
	    if ( ch->in_room == NULL || ch->position == POS_DEAD
	    ||   ( !IS_NPC(ch) && ch->pcdata->achievement_deaths != deaths ) )
		return;     /* the way out killed them: no flight, no close call */
	}
	if ( ( now_in = ch->in_room ) == was_in )
	    continue;

	ch->in_room = was_in;
	act( "$n has fled!", ch, NULL, NULL, TO_ROOM );
	ch->in_room = now_in;

	if(ch->pet != NULL && ch->pet->ridden
	&& ch->pet->in_room == ch->in_room)
	{
	  char_from_room(ch->pet);
	  char_to_room(ch->pet, now_in);
	}


	if ( !IS_NPC(ch) )
	{
	    send_to_char( "You flee from combat!  You lose 10 exps.\n\r", ch );
	    oracle_note_flight( ch, victim );       /* no PRAY just yet */
	    playlog_exp_as( "flee" );
	    gain_exp( ch, -10 );
	    progress_event( ch, "flee", victim );   /* log/progress.tsv */
	    hylog_flee( ch, victim );               /* log/hyrule.tsv */
	    dungeon_note_flee( ch );                /* Hermie's rescue (dungeon.c) */
	}

	if ( IS_NPC(ch) )                   /* a mobile's flight: log/progress.tsv */
	    progress_fight_stopped( ch, victim, "fled" );
	stop_fighting( ch, true );
	/* Close calls, after the flight is done (achievements.c) -- and
	   only if the way out did not kill them (a trap moves the dead to
	   the death room). */
	if ( !IS_NPC(ch) && fled_on > 0 && ch->in_room == now_in )
	{
	    bool low = ch->max_hit > 0 && pool_at_most( fled_on, ch->max_hit, 1, 20 );

	    if ( fled_on == 1 )
		achievement_record_event( ch, ACHIEVEMENT_EVENT_FLEE_ONE_HP, true );
	    if ( low )
		achievement_record_event( ch, ACHIEVEMENT_EVENT_FLEE_LOW_HP, true );
	    if ( fled_on == 1 || low )                              /* diary.c */
		diary_close_call( ch, fled_on == 1 ? "fled on one hit point"
		                                   : "fled near death" );
	}
	return;
    }

    send_to_char( "PANIC! You couldn't escape!\n\r", ch );
    return;
}



void do_rescue( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *fch;

    if(IS_NPC(ch) )
	return;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Rescue whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim == ch )
    {
	send_to_char( "What about fleeing instead?\n\r", ch );
	return;
    }

    if ( !is_same_group(ch,victim))
    {
	send_to_char("Kill stealing is not permitted.\n\r",ch);
	return;
    }

    if ( !IS_NPC(ch) && IS_NPC(victim) )
    {
	send_to_char( "Doesn't need your help!\n\r", ch );
	return;
    }

    if ( ch->fighting == victim )
    {
	send_to_char( "Too late.\n\r", ch );
	return;
    }

    if ( ( fch = victim->fighting ) == NULL )
    {
	send_to_char( "That person is not fighting right now.\n\r", ch );
	return;
    }

    WAIT_STATE( ch, skill_table[gsn_rescue].beats );
    if ( !IS_NPC(ch)
    &&   ( skill_untrained( ch, ch->pcdata->learned[gsn_rescue] )
        || skill_roll_missed( ch, number_percent( ) > ch->pcdata->learned[gsn_rescue] ) ) )
    {
	send_to_char( "You fail the rescue.\n\r", ch );
	check_improve(ch,gsn_rescue,false,1);
	return;
    }

    act( "You rescue $N!",  ch, NULL, victim, TO_CHAR    );
    act( "$n rescues you!", ch, NULL, victim, TO_VICT    );
    act( "$n rescues $N!",  ch, NULL, victim, TO_NOTVICT );
    check_improve(ch,gsn_rescue,true,1);
    /* Not Today: a groupmate pulled out from under a real monster. */
    if ( IS_NPC(fch) && !is_training_dummy( fch ) && !is_staff( ch ) )
	achievement_count( ch, ACH_CTR_RESCUES, 1 );

    stop_fighting( fch, false );
    stop_fighting( victim, false );

    check_killer( ch, fch );
    if(ch->fighting == NULL)
      set_fighting( ch, fch );
    set_fighting( fch, ch );
    return;
}



void do_kick( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    CHAR_DATA *victim;

    if ( !IS_NPC(ch)
    &&   !skill_level_reached( ch, gsn_kick ) )
    {
	send_to_char(
	    "You better leave the martial arts to fighters.\n\r", ch );
	return;
    }

    if (IS_NPC(ch) && !IS_SET(ch->off_flags,OFF_KICK))
	return;

    if ( ( victim = ch->fighting ) == NULL )
    {
	send_to_char( "You aren't fighting anyone.\n\r", ch );
	return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your kick passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's kick passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    WAIT_STATE( ch, skill_table[gsn_kick].beats );
    if ( IS_NPC(ch)
    ||   ( !skill_untrained( ch, ch->pcdata->learned[gsn_kick] )
           && skill_roll_landed( ch, number_percent( ) < ch->pcdata->learned[gsn_kick] ) ) )
    {
	damage( ch, victim, number_range( 1, ch->level ), gsn_kick,DAM_NONE );
	check_improve(ch,gsn_kick,true,1);
    }
    else
    {
	damage( ch, victim, 0, gsn_kick,DAM_NONE );
	check_improve(ch,gsn_kick,false,1);
    }

    return;
}




void do_disarm( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    int chance,hth,ch_weapon,vict_weapon,ch_vict_weapon;

    hth = 0;

    if ((chance = get_skill(ch,gsn_disarm)) == 0)
    {
	send_to_char( "You don't know how to disarm opponents.\n\r", ch );
	return;
    }

    if ( get_eq_char( ch, WEAR_WIELD ) == NULL
    &&   ((hth = get_skill(ch,gsn_hand_to_hand)) == 0
    ||    (IS_NPC(ch) && !IS_SET(ch->off_flags,OFF_DISARM))))
    {
	send_to_char( "You must wield a weapon to disarm.\n\r", ch );
	return;
    }

    if ( ( victim = ch->fighting ) == NULL )
    {
	send_to_char( "You aren't fighting anyone.\n\r", ch );
	return;
    }

    if ( ( obj = get_eq_char( victim, WEAR_WIELD ) ) == NULL )
    {
	send_to_char( "Your opponent is not wielding a weapon.\n\r", ch );
	return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your disarm attempt passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's disarm attempt passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    /* find weapon skills */
    ch_weapon = get_weapon_skill(ch,get_weapon_sn(ch));
    vict_weapon = get_weapon_skill(victim,get_weapon_sn(victim));
    ch_vict_weapon = get_weapon_skill(ch,get_weapon_sn(victim));

    /* modifiers */

    /* skill */
    if ( get_eq_char(ch,WEAR_WIELD) == NULL)
	chance = chance * hth/150;
    else
	chance = chance * ch_weapon/100;

    chance += (ch_vict_weapon/2 - vict_weapon) / 2;

    /* dex vs. strength */
    chance += get_curr_stat(ch,STAT_DEX);
    chance -= 2 * get_curr_stat(victim,STAT_STR);

    /* level */
    chance += (ch->level - victim->level) * 2;

    /* and now the attack */
    if ( skill_roll_landed( ch, number_percent() < chance ) )
    {
	WAIT_STATE( ch, skill_table[gsn_disarm].beats );
	disarm( ch, victim );
	check_improve(ch,gsn_disarm,true,1);
    }
    else
    {
	WAIT_STATE(ch,skill_table[gsn_disarm].beats);
	act("You fail to disarm $N.",ch,NULL,victim,TO_CHAR);
	act("$n tries to disarm you, but fails.",ch,NULL,victim,TO_VICT);
	act("$n tries to disarm $N, but fails.",ch,NULL,victim,TO_NOTVICT);
	check_improve(ch,gsn_disarm,false,1);
    }
    return;
}



void do_sla( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    send_to_char( "If you want to SLAY, spell it out.\n\r", ch );
    return;
}



void do_slay( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    char arg[MAX_INPUT_LENGTH];

    static const struct {
        const char *to_char;
        const char *to_vict;
        const char *to_room;
    } slay_msg[] = {
        {
            "You slay $M in cold blood!",
            "$n slays you in cold blood!",
            "$n slays $N in cold blood!"
        },
        {
            "A bolt of divine lightning arcs from your fingertip and reduces $M to cinders!",
            "A bolt of divine lightning arcs from $n's fingertip and reduces you to cinders!",
            "A bolt of divine lightning arcs from $n's fingertip and reduces $N to cinders!"
        },
        {
            "You point at $M and $E simply ceases to exist.",
            "$n points at you -- and you simply cease to exist.",
            "$n points at $N -- and $E simply ceases to exist."
        },
        {
            "With a contemptuous wave of your hand, $N is torn apart at the seams!",
            "With a contemptuous wave of $s hand, $n tears you apart at the seams!",
            "With a contemptuous wave of $s hand, $n tears $N apart at the seams!"
        },
        {
            "You utter a single word of power and $N explodes in a shower of gore!",
            "$n utters a single word of power -- you explode in a shower of gore!",
            "$n utters a single word of power and $N explodes in a shower of gore!"
        },
        {
            "You snap your fingers and $N is instantly vaporized!",
            "$n snaps $s fingers -- you are instantly vaporized!",
            "$n snaps $s fingers and $N is instantly vaporized!"
        },
        {
            "Shadows surge from your outstretched hand and swallow $M whole!",
            "Shadows surge from $n's outstretched hand and swallow you whole!",
            "Shadows surge from $n's outstretched hand and swallow $N whole!"
        },
        {
            "You call down the wrath of the gods upon $M, reducing $M to smoldering ash!",
            "$n calls down the wrath of the gods upon you, reducing you to smoldering ash!",
            "$n calls down the wrath of the gods upon $N, reducing $M to smoldering ash!"
        },
        {
            "Ice crackles across $S skin as you freeze $M solid, then shatter $M into a thousand pieces!",
            "Ice crackles across your skin as $n freezes you solid, then shatters you into a thousand pieces!",
            "Ice crackles across $S skin as $n freezes $N solid, then shatters $M into a thousand pieces!"
        },
        {
            "You snap your gaze to $M -- $E implodes with a sickening crunch.",
            "$n's gaze falls on you -- you implode with a sickening crunch.",
            "$n's gaze falls on $N -- $E implodes with a sickening crunch."
        },
        {
            "A pillar of holy fire descends from the heavens and consumes $M entirely!",
            "A pillar of holy fire descends from the heavens and consumes you entirely!",
            "A pillar of holy fire descends from the heavens and consumes $N entirely!"
        },
        {
            "You clench your fist and $N crumples to the ground, every bone crushed to powder.",
            "$n clenches $s fist and you crumple to the ground, every bone crushed to powder.",
            "$n clenches $s fist and $N crumples to the ground, every bone crushed to powder."
        },
        {
            "Reality itself recoils from your touch as $N is unmade from the inside out.",
            "Reality itself recoils as $n unmakes you from the inside out.",
            "Reality itself recoils as $n unmakes $N from the inside out."
        },
        {
            "You breathe a quiet word and $N withers away to dust and memory.",
            "$n breathes a quiet word and you wither away to dust and memory.",
            "$n breathes a quiet word and $N withers away to dust and memory."
        },
        {
            "With a flick of your wrist you open a void beneath $M, and $E falls forever into nothing.",
            "With a flick of $s wrist $n opens a void beneath you, and you fall forever into nothing.",
            "With a flick of $s wrist $n opens a void beneath $N, and $E falls forever into nothing."
        },
        {
            "You lay a single finger against $S temple -- $E drops like a puppet with cut strings.",
            "$n lays a single finger against your temple -- you drop like a puppet with cut strings.",
            "$n lays a single finger against $S temple -- $E drops like a puppet with cut strings."
        },
        /* Mortal Kombat fatalities */
        {
            "FINISH HIM!  You rip $S spine clean from $S body and hold it aloft in triumph!",
            "FINISH HIM!  $n rips your spine clean from your body!  FATALITY.",
            "FINISH HIM!  $n rips $N's spine clean from $S body and holds it aloft!  FATALITY."
        },
        {
            "You grab $M by the skull and tear $S head free -- spine dangling -- then raise it high.  FATALITY.",
            "$n grabs you by the skull and wrenches your head free!  FATALITY.",
            "$n tears $N's head clean off and raises it high, spine dangling.  FATALITY."
        },
        {
            "FLAWLESS VICTORY!  You reach into $S chest, rip out $S still-beating heart, and crush it in your fist.",
            "FLAWLESS VICTORY!  $n reaches into your chest and tears out your still-beating heart!",
            "FLAWLESS VICTORY!  $n tears $N's still-beating heart from $S chest and crushes it."
        },
        {
            "You freeze $M solid with an icy blast, then shatter $M into a hundred frozen chunks.  FATALITY.",
            "$n encases you in ice and shatters you into a hundred frozen chunks!  FATALITY.",
            "$n encases $N in ice, then shatters $M into frozen chunks.  FATALITY."
        },
        {
            "Searing hellfire erupts beneath $N's feet, and when the flames die only a charred skeleton remains.  FATALITY.",
            "Searing hellfire erupts beneath your feet -- you are incinerated to the bone!  FATALITY.",
            "Searing hellfire erupts beneath $N's feet, leaving only a charred skeleton.  FATALITY."
        },
        {
            "You hurl $M skyward on a rising pillar of flame, then detonate $M in a spectacular explosion.  TOASTY!",
            "$n hurls you skyward on a pillar of flame and detonates you!  TOASTY!",
            "$n hurls $N skyward on a pillar of flame and detonates $M in a ball of fire!  TOASTY!"
        },
        {
            "BRUTALITY!  A relentless flurry of blows reduces $N to a pile of gibs at your feet.",
            "BRUTALITY!  $n unleashes a relentless flurry that reduces you to nothing!",
            "BRUTALITY!  $n's relentless assault reduces $N to a pile of gibs!"
        },
        {
            "YOUR SOUL IS MINE!  You tear $S very soul from $S body and devour it whole.",
            "YOUR SOUL IS MINE!  $n tears your soul from your body and devours it!",
            "YOUR SOUL IS MINE!  $n tears $N's soul free and devours it whole!"
        },
    };
    static const int num_msgs = (int)(sizeof(slay_msg) / sizeof(slay_msg[0]));

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Slay whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( ch == victim )
    {
	send_to_char( "Suicide is a mortal sin.\n\r", ch );
	return;
    }

    if ( is_creator_in_person( victim ) )
    {
	divine_ward_backfire( ch, victim );
	return;
    }

    if ( is_oracle_mob(victim) )
    {
	send_to_char( "The Oracle cannot be slain.  Use ORACLE DISMISS.\n\r", ch );
	return;
    }

    /* The level test is stock and stays; rank_protects adds a trust
       above the caller's, which the level never shows (trust 71 on a
       lower level, review 2026-10-23). */
    if ( !IS_NPC(victim)
    &&   ( victim->level >= get_trust(ch) || rank_protects( ch, victim ) ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    {
        int idx = number_range( 0, num_msgs - 1 );
        act( slay_msg[idx].to_char, ch, NULL, victim, TO_CHAR    );
        act( slay_msg[idx].to_vict, ch, NULL, victim, TO_VICT    );
        act( slay_msg[idx].to_room, ch, NULL, victim, TO_NOTVICT );
    }
    raw_kill_internal( ch, victim, true );
    return;
}

/*
 * Hate stuff added by Haiku
 */

bool check_hate (CHAR_DATA *ch, CHAR_DATA *vict)
{
    HATE_DATA *hate, *nhate;

    if (!IS_NPC(ch) || IS_NPC(vict)
    || (ch->hates == NULL))
	return false;

    for (hate=ch->hates; hate != NULL; hate=nhate)
    {
	nhate = hate->next;
	if (hate->ch == player_serial( vict ))
	    return true;
    }

    return false;
}

void add_hate (CHAR_DATA *ch, CHAR_DATA *vict)
{
    HATE_DATA *hate;

    if (IS_NPC(ch) || !IS_NPC(vict))
	return;

    /* The training dummy never holds a grudge. A hate list is how a
       mobile goes back for somebody, and the dummy never starts a
       fight -- it only answers one. Left to hate, it charged the next
       player in a group the moment the first one's run ended,
       screaming at them for fleeing. */
    if ( is_training_dummy( vict ) || is_unfindable_mob( vict ) )
	return;

    if ( check_hate(vict, ch) ) /* No need to doubely hate em */
	return;

    if(IS_SET(vict->off_flags2, OFF2_HUNTER) )
    {
      if(number_percent () > 75 && vict->hunting == NULL)
	  do_start_hunting(vict, ch, 0);
    }

    hate       = alloc_mem( sizeof(*hate) );
    hate->next = vict->hates;
    hate->ch   = player_serial( ch );    /* never the Id: two characters can share one */
    vict->hates= hate;

    return;
}

void remove_hate (CHAR_DATA *ch, CHAR_DATA *vict)
{
    HATE_DATA *hate, *phate, *nhate;

    if (!IS_NPC(ch) || IS_NPC(vict) || (ch->hates == NULL))
	return;

    phate = NULL;
    for ( hate = ch->hates; hate != NULL; hate=nhate)
    {
	nhate = hate->next;
	if (hate->ch == player_serial( vict ))
	    break;
	phate = hate;
    }

    if (hate == NULL)
	return;

    if (phate == NULL)
	ch->hates = nhate;
    else
	phate->next = nhate;

    free_mem( hate, sizeof(*hate) );

    if(IS_SET(ch->off_flags2, OFF2_HUNTER) )
    {
       if(ch->hunting != NULL)
	 do_stop_hunting(ch, "the prey is slain");
    }

    return;
}

void remove_all_hates (CHAR_DATA *ch)
{
    HATE_DATA *hate, *nhate;

    for (hate = ch->hates; hate != NULL; hate = nhate)
    {
	nhate = hate->next;
	free_mem(hate, sizeof(*hate));
    }
    ch->hates = NULL;

    return;
}

bool check_recover( CHAR_DATA *ch )
{

   if( is_affected(ch, skill_lookup("confuse") ) )
   {
      if(number_percent () < 25 )
      {
	send_to_char("You wander around in a daze.\n\r",ch);
	act("$n wanders around with a confused look on $s face.",ch,NULL,NULL,TO_ROOM);
	return false;
      }
      else if( number_percent () < 15 )
      {
	REMOVE_BIT(ch->affected_by2, AFF2_STUNNED);
	affect_strip(ch,skill_lookup("confuse") );
	send_to_char("You are more aware of your surroundings.\n\r",ch);
	do_emote(ch,"appears more aware of their surroundings.");
	return true;
      }
   }

   if( is_affected(ch,skill_lookup("stunning blow") ) )
   {
     if( number_percent () < 10 )
     {
       send_to_char("You try and recover from a stunning blow.\n\r",ch);
       act("$n shakes $s head, looking a littled stunned.",ch,NULL,NULL,TO_ROOM);
       return false;
     }
     else
     {
       REMOVE_BIT(ch->affected_by2, AFF2_STUNNED);
       affect_strip(ch,skill_lookup("stunning blow") );
       send_to_char("You recover from being stunned.\n\r",ch);
			 	do_emote(ch,"recovers from being stunned.");
       return true;
     }
   }
   return false;
}

bool destroy(CHAR_DATA *ch, CHAR_DATA *victim)
{
   OBJ_DATA *obj;
   char buf[MAX_STRING_LENGTH];

    if ( ( obj = get_eq_char( victim, WEAR_WIELD ) ) == NULL
	|| get_eq_char(ch,WEAR_WIELD) == NULL)
	return false;

    /* A lucky victim's weapon holds (luck.c). */
    if ( luck_rescue( victim, "your weapon rings under the blow, and holds." ) )
	return false;

    act( "$n hits your $p and it SHATTERS into a thousand pieces!",
	 ch, obj, victim, TO_VICT    );
    act( "You DESTROY $N's $p!",  ch, obj, victim, TO_CHAR    );
    act( "$n DESTROY'S $N's $p!",  ch, obj, victim, TO_NOTVICT );
    WAIT_STATE( ch, skill_table[gsn_destruction].beats );
    check_improve(ch,gsn_destruction,true,5);
    snprintf(buf, sizeof(buf),"%s destroyed %s's %s. [Room: %d]",
	IS_NPC(ch) ? ch->short_descr : ch->name,
	IS_NPC(victim) ? victim->short_descr : victim->name,
	obj->short_descr, ch->in_room->vnum);
    wizinfo(buf,LEVEL_IMMORTAL);
    extract_obj( obj );
    return true;


}


void fatality(CHAR_DATA *ch, CHAR_DATA *victim)
{
  char buf[MAX_STRING_LENGTH];

    if ( hyrule_instant_kill_resisted( ch, victim ) )
        return;

    /* The Oracle, Herbie and Killuminati cannot be finished. */
    if ( is_divinely_warded( victim ) )
        return;

    act( "$n's attack has pierced a vital organ, killing you instantly!",
	 ch, NULL, victim, TO_VICT    );
    act( "Your vicious attack has pieced a vital organ, killing $N instantly!  *FATALITY*",  ch, NULL, victim, TO_CHAR    );
    act( "$n has pieced a vital organ, killing $N instantly!",  ch, NULL, victim, TO_NOTVICT );
    check_improve(ch,gsn_fatality,true,5);
    WAIT_STATE( ch, skill_table[gsn_fatality].beats );

    snprintf(buf, sizeof(buf),"%s finished %s... *FATALITY*. [Room: %d]",ch->name,
	IS_NPC(victim) ? victim->short_descr : victim->name, ch->in_room->vnum);
    wizinfo(buf,LEVEL_IMMORTAL);
    log_string( buf );

    instant_kill_finish( ch, victim );
}

/*
 * What follows an instant kill once its own lines are said: the arena and
 * quest-flag escapes, the experience, the death and the corpse. FATALITY's
 * and the Elder Wand's curse (hp_trial.c) share it.
 */
void instant_kill_finish( CHAR_DATA *ch, CHAR_DATA *victim )
{
    CHAR_DATA *vch;
    LIST_ITERATOR iter;

    /*
     * Arena / quest-flag kills: safe death, same as damage().
     * Skip pkill accounting and XP loss; teleport victim to altar.
     */
    if ( !IS_NPC(victim) && !IS_NPC(ch)
    &&   IS_SET(ch->in_room->room_flags, ROOM_ARENA) )
    {
	stop_fighting( victim, true );
	snprintf(log_buf, 2 * MAX_INPUT_LENGTH,
	    "%s *FATALITY* killed in arena by %s at %d",
	    victim->name, ch->name, ch->in_room->vnum);
	wizinfo(log_buf, LEVEL_IMMORTAL);
	act( "$N vanishes in a puff of purple smoke.", ch, NULL, victim, TO_CHAR );
	send_to_char("!<POOF>!\n\r", victim);
	char_from_room(victim);
	{
	    ROOM_INDEX_DATA *dest = get_room_index(ROOM_VNUM_ALTAR);
	    if (dest == NULL) dest = get_room_index(ROOM_VNUM_LIMBO);
	    char_to_room(victim, dest);
	}
	while ( victim->affected )
	    affect_remove( victim, victim->affected );
	victim->affected_by = 0;
	victim->affected_by2 = 0;
	reapply_innate_affects( victim );
	release_mount( victim );
	victim->position = POS_RESTING;
	victim->hit  = UMAX( 1, victim->hit  );
	victim->mana = UMAX( 1, victim->mana );
	victim->move = UMAX( 1, victim->move );
	return;
    }

    if ( IS_SET(victim->act, PLR_QFLAG) && !IS_NPC(victim) )
    {
	stop_fighting( victim, true );
	snprintf(log_buf, 2 * MAX_INPUT_LENGTH,
	    "%s *FATALITY* killed while on a quest by %s at %d",
	    victim->name, IS_NPC(ch) ? ch->short_descr : ch->name,
	    ch->in_room->vnum);
	wizinfo(log_buf, LEVEL_IMMORTAL);
	act( "$N vanishes in a puff of purple smoke.", ch, NULL, victim, TO_CHAR );
	send_to_char("!<POOF>!\n\r", victim);
	char_from_room(victim);
	{
	    ROOM_INDEX_DATA *dest = get_room_index(ROOM_VNUM_ALTAR);
	    if (dest == NULL) dest = get_room_index(ROOM_VNUM_LIMBO);
	    char_to_room(victim, dest);
	}
	while ( victim->affected )
	    affect_remove( victim, victim->affected );
	victim->affected_by = 0;
	victim->affected_by2 = 0;
	reapply_innate_affects( victim );
	release_mount( victim );
	victim->position = POS_RESTING;
	victim->hit  = UMAX( 1, victim->hit  );
	victim->mana = UMAX( 1, victim->mana );
	victim->move = UMAX( 1, victim->move );
	return;
    }

	group_gain( ch, victim );

	if ( !IS_NPC(victim) )
	{
	    snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s killed by %s at %d",
		victim->name,
		(IS_NPC(ch) ? ch->short_descr : ch->name),
		victim->in_room->vnum );
	    log_string( log_buf );
	    /* The same book damage() keeps. A fatality used to count every
	       kill on the PK board and never raised the death count: a naked
	       sleeping alt was a trophy every time, and backstab's death-count
	       limit never closed. */
	    record_player_kill( ch, victim );
	    wizinfo(log_buf, LEVEL_IMMORTAL);

	    /*
	     * Dying penalty:
	     * 1/2 way back to previous level.
	     */
	    remove_hate( ch, victim );
            { long curr_exp;
              long base_exp;
              base_exp = exp_per_level(victim,victim->pcdata->points) * victim->level;
              curr_exp = victim->exp;
              if (curr_exp > base_exp)
              {
                playlog_exp_as( "death" );
                gain_exp(victim, (int)UMIN(-1L * ((curr_exp - base_exp)/2),-1L));
              }
              else if (curr_exp < base_exp)
              { snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "[GAMEDRIVER] %s has %ld exp at level %d. Minimum for level is %ld.",
                                  victim->name, curr_exp, victim->level, base_exp);
                log_string(log_buf);
                wizinfo(log_buf,LEVEL_IMMORTAL);
              }
            }
	} else
	{
	    remove_all_hates(victim);
	}

	/* pre-save before raw_kill may free the victim struct */
	{
	  bool victim_was_npc = IS_NPC(victim);

	  if(IS_NPC(victim) && IS_SET(victim->off_flags,OFF_SUMMONER) )
	  {
	    raw_kill( ch, victim );

	    FOR_EACH_CHARACTER( iter, vch )
	    {

	      if ( vch->in_room == NULL )
	        continue;

	      if ( vch->in_room == ch->in_room )
	      {

	        if( IS_SET(vch->off_flags, NEEDS_MASTER) )
	        {
		  act("$N screams as it is pulled back into the abyss!",ch,
		     NULL,vch,TO_ROOM);
		  act("$N screams as it is pulled back into the abyss!",ch,
		     NULL,vch,TO_CHAR);
		  extract_char(vch, true);
	        }

	      }
	      continue;
	    }
	  }
	  else
	    raw_kill( ch, victim );

	  if ( victim_was_npc )
	    handle_automatic_corpse_commands( ch );
	}
   return;
}

void do_shoot( CHAR_DATA *ch, char *argument )
{
  ROOM_INDEX_DATA *was_in_room;
  char arg[MAX_INPUT_LENGTH];
  CHAR_DATA *victim = NULL;
  OBJ_DATA *obj;
  int chance;
  int door;
  int door1 = 0;
  int door2 = 0;
  EXIT_DATA *pexit;

    one_argument(argument,arg);

    if ( ( obj = get_eq_char( ch, WEAR_WIELD ) ) == NULL)
    {
	send_to_char( "You need to wield a bow to shoot.\n\r", ch );
	return;
    }

    /* Hyrule's bow and boomerangs shoot at an enemy in the room, without
       the Archery skill; the lag is paid before the blow (hyrule.c). */
    if ( hyrule_shoot( ch, obj, arg ) )
	return;

    if ( is_silver_arrow_weapon(obj) )
    {
        obj->level = HYRULE_SILVER_ARROW_LEVEL;

        if ( arg[0] == '\0' )
        {
            send_to_char( "Shoot whom with the Silver Arrow? Try SHOOT GANON.\n\r", ch );
            return;
        }

        if ( !IS_NPC(ch) && ch->level < HYRULE_SILVER_ARROW_LEVEL )
        {
            send_to_char( "You must be level 54 to command the Silver Arrow.\n\r", ch );
            return;
        }

        victim = get_char_room( ch, arg );
        if ( victim == NULL || !is_hyrule_ganon(victim) )
        {
            send_to_char( "The Silver Arrow can only be shot at Ganon while he is here.\n\r", ch );
            return;
        }

        if ( victim == ch )
        {
            send_to_char( "You cannot turn the Silver Arrow upon yourself.\n\r", ch );
            return;
        }

        if ( !is_stunned_hyrule_ganon(victim) )
        {
            send_to_char( "Ganon is not vulnerable yet. Wound him until he flashes bright red.\n\r", ch );
            return;
        }

        if ( ch->fighting != NULL && ch->fighting != victim )
        {
            send_to_char( "You are too busy fighting someone else to aim the Silver Arrow.\n\r", ch );
            return;
        }

        if ( is_safe(ch, victim) )
            return;

        stop_fighting( victim, true );
        WAIT_STATE( ch, skill_table[gsn_archery].beats );
        act( "{0FYou aim $p at $N and release its silver light!{00",
             ch, obj, victim, TO_CHAR );
        act( "{0F$n aims $p at $N and releases its silver light!{00",
             ch, obj, victim, TO_NOTVICT );
        act( "{0F$n aims $p at you and releases its silver light!{00",
             ch, obj, victim, TO_VICT );
        /* What he has left: the one hit point he collapsed at. damage()
           lets nothing turn this shot to nothing (hyrule_silver_arrow_finish). */
        damage( ch, victim, UMAX( 1, victim->hit ), gsn_archery, DAM_PIERCE );
        return;
    }

    if( obj->value[0] != WEAPON_BOW)
    {
      send_to_char("You can only shoot with a bow.\n\r",ch);
      return;
    }

    chance = get_skill( ch, gsn_archery );
    if( !IS_NPC(ch) && chance < 2)
    {
       send_to_char("You need to know archery to shoot.\n\r",ch);
       /* In Hyrule, say which bow needs none (players' logs, 2026-11-18:
          an Eagle archer's bow, a drop, was taken for Hyrule's own). */
       if ( ch->in_room != NULL && IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) )
       {
           if ( hyrule_carries( ch, HYRULE_BOW_VNUM ) )
               act( "$p needs ARCHERY, but Hyrule's short bow, which you carry, needs none: WIELD SHORT BOW, then SHOOT.",
                    ch, obj, NULL, TO_CHAR );
           else
               act( "$p needs ARCHERY.  Hyrule's own short bow, from Level 1's cellar, needs none.",
                    ch, obj, NULL, TO_CHAR );
       }
       return;
    }

    if ( arg[0] == '\0' )
    {
	send_to_char( "Shoot who, what, where?\n\r", ch );
	return;
    }

    was_in_room = ch->in_room;

    for ( door = 0; door <= 9; door++ )
    {
       if ( ( pexit = was_in_room->exit[door] ) != NULL
       &&   pexit->u1.to_room != NULL
       &&   pexit->u1.to_room != was_in_room
       &&   can_see_room(ch, pexit->u1.to_room)
       &&  !IS_SET(pexit->exit_info, EX_CLOSED)
       &&  !IS_SET(pexit->exit_info, EX_SECRET) )
       {
	  ch->in_room = pexit->u1.to_room;
	  victim = get_char_room( ch, arg );
	  ch->in_room = was_in_room;

	  if ( victim != NULL )
	  {
	    door1 = door;
	    door2 = rev_dir[door];
	    break;
	  }
       }
    }
    ch->in_room = was_in_room;

    if ( victim == NULL )
    {
	send_to_char( "They aren't within range.\n\r", ch );
	return;
    }

    if ( victim == ch )
    {
      send_to_char( "You stand on the ends of the bow...hmm. Nope, not gonna happen.\n\r",ch);
	return;
    }

    if ( !IS_NPC(victim) )
    {
	send_to_char( "You cannot shoot at players from another room.\n\r", ch );
	return;
    }

    /* Hyrule's bosses, guardians and named NPCs must be faced in their own
       rooms; regular Hyrule foes may be shot from an adjacent room. */
    if ( hyrule_named_or_boss( victim ) && !IS_IMMORTAL(ch) )
    {
	act( "$N is beyond a clear shot; you must face it in its own room.",
	     ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( is_safe( ch, victim ) )
      return;

    if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
    {
	send_to_char("Kill stealing is not permitted.\n\r",ch);
	return;
    }

    if(ch->fighting != NULL )
    {
      send_to_char("You're too busy fighting to shoot anyone!\n\r",ch);
      return;
    }

    check_killer( ch, victim );

    WAIT_STATE( ch, skill_table[gsn_archery].beats );

    act( "You let fly an arrow to the $T.", ch, NULL, dir_name[door1],
	  TO_CHAR );

    act( "$n lets fly an arrow to the $T.",ch,NULL,dir_name[door1],TO_ROOM);

    if( skill_roll_landed( ch, number_percent () < chance ) )
    {
      ROOM_INDEX_DATA *target_room = victim->in_room;

      if(victim->position < POS_STANDING)
	victim->position = POS_STANDING;

      check_improve( ch, gsn_archery, true, 4 );

      if(number_percent () > 25)
      {
	act( "You are struck by an arrow from $T.", victim,
			  NULL, arrive_dir_name[door1], TO_CHAR );
      }
      else
	 send_to_char("An arrow slams into you!\n\r",victim);

      act("$n has been shot by an arrow!",victim,NULL,NULL,TO_ROOM);

      /*
       * Through damage(), as every other blow is: this subtracted 2d4
       * from the hit points by hand, so piercing immunity, sanctuary and
       * the rest never applied, and nor did the dummy's, the goblin's or
       * Ganon's own rules (audit, 2026-10-21). dt is the skill, so no
       * parry or dodge turns an arrow from another room. damage() sets
       * both sides fighting; they are not in one room, so that is undone.
       */
      damage( ch, victim, dice(2,4), gsn_archery, DAM_PIERCE );
      if ( gone_after_blow( victim, target_room ) )
          return;
      /* The archer killed by the blow's answer (a damage shield) is not
         read again (review, Dec 4, 2026). */
      if ( gone_after_blow( ch, was_in_room ) )
          return;
      if ( ch->fighting == victim )
          stop_fighting( ch, false );
      if ( victim->fighting == ch )
          stop_fighting( victim, false );

      /* A sentinel holds its post: a shot used to pull guild guards, and
	 the training dummy, out of where they stand. Regular dungeon trash
	 and non-boss Hyrule foes may still be pulled out of crowded rooms. */
      if(IS_NPC(victim) && number_percent () < 50
      && (!IS_SET(victim->act, ACT_SENTINEL)
          || dungeon_trash_mob(victim)
          || (hyrule_foe(victim) && !is_hyrule_guardian(victim)))
      && !is_training_dummy(victim))
      {
	victim->position = POS_STANDING;
	move_char(victim,door2,false);
	if ( !character_is_active(victim) )
	  return;
	if(victim->in_room == was_in_room)
	{
	  act("I think this belongs to you $N! You'll pay now!",victim,NULL,
	      ch, TO_ROOM);
	  act("$n throws down a broken arrow. You're going to pay, $N.",
	      victim,NULL,ch,TO_ROOM);
	 one_hit(victim,ch,TYPE_UNDEFINED);
	}
	else
	{
	  send_to_char("Not nice to shoot someone who can't get to you.\n\r",ch);
	  ch->hit = UMAX(1, ch->hit - 4);
	}
      }
    }
    else
    {
      check_improve( ch, gsn_archery, false, 4 );
      act("An arrow skids off the ground nearby.",victim,NULL,NULL,TO_ROOM);
    }

    return;
}


void do_steel_fist( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA     *obj;
    AFFECT_DATA  af;
    int level = 0;
    int chance;

    one_argument(argument,arg);

    if(!IS_NPC(ch) )
    {
	if(ch->fighting != NULL)
	{
	  send_to_char("You cannot do this during battle.\n\r",ch);
	  return;
	}

	if( arg[0] != '\0' )
	{
	  send_to_char("You cannot do this to others.\n\r",ch);
	  return;
	}

	if( is_affected(ch,gsn_steel_fist) )
	{
	  send_to_char("Your hands can't get any harder.\n\r",ch);
	  return;
	}

	if( ( obj = get_eq_char(ch, WEAR_WIELD) ) != NULL )
	{
	  send_to_char("You cannot hold a weapon and do this.\n\r",ch);
	  return;
	}

	if( ch->mana < 15 )
	{
	  send_to_char("You don't have enough mana.\n\r",ch);
	  return;
	}

	if( (chance = get_skill(ch,gsn_steel_fist) ) < 2 )
	{
	  send_to_char("Your not skilled enough to use this.\n\r",ch);
	  return;
	}

	if( skill_roll_missed( ch, number_percent( ) > chance ) )
	{
		send_to_char("You lost your concentration.\n\r",ch);
		ch->mana -= (dice(1,6) + 2);
		check_improve(ch,gsn_steel_fist,false,4);
		return;
	}
	ch->mana -= 15;
    }
    else
    {
      if( IS_SET(ch->act, ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	  (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ) )
		return;

	 if( arg[0] == '\0')
	 {
	  send_to_char( "You can not do this to others\n\r", ch );
	  return;
	 }
    }

    level = ch->level;

    if(!is_affected( ch, skill_lookup("steel fist") ) )
    {
	af.type         = gsn_steel_fist;
	af.level        = (sh_int)(level);
	af.duration     = (sh_int)(dice(3,2) + 2);
	af.location     = APPLY_DAMROLL;
	af.modifier     = (dice(3,3) + level/6);
	af.bitvector    = 0;
	af.bitvector2   = 0;
	affect_to_char( ch, &af );
	send_to_char("You concentrate, and the molecules in your hands become more dense.\n\r",ch);
	act("$n looks more battle ready.",ch,NULL,NULL,TO_ROOM);
    }
    else
    {
      send_to_char("Your hands can't get any harder.\n\r",ch);
      return;
    }

    check_improve(ch,gsn_steel_fist,true,4);
    WAIT_STATE( ch, skill_table[gsn_steel_fist].beats);
    return;
}

void do_crane_dance( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *vch;
    OBJ_DATA *obj;
    ROOM_INDEX_DATA *room;
    bool hit = false;
    int dam = 0;
    LIST_ITERATOR iter;

    one_argument(argument,arg);

    if(!IS_NPC(ch))
    {
	if(ch->fighting != NULL )
	{
	  send_to_char("You cannot do this in battle.\n\r",ch);
	  return;
	}

	if(ch->move < ch->max_move/4 || ch->mana < 30)
	{
	  send_to_char("You do not have the stamina.\n\r",ch);
	  return;
	}

	if( ( obj = get_eq_char(ch, WEAR_WIELD) ) != NULL )
	{
	  send_to_char("This is an open handed attack. You can't wield a weapon.\n\r",ch);
	  return;
	}

	if( ( get_skill( ch, gsn_crane_dance ) ) < 2 )
	{
	  send_to_char("Your not skilled enough to use this.\n\r",ch);
	  return;
	}
    }
    else
      if( IS_SET(ch->act, ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	  (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		return;

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    send_to_char("You flow into action, striking at all your opponents.\n\r",ch);
    act( "$n begins a deadly dance.",ch,NULL
	  ,NULL, TO_ROOM );

    room = ch->in_room;
    FOR_EACH_CHARACTER( iter, vch )
    {

        if( vch->in_room == NULL )
                continue;

	if( skill_roll_missed( ch, number_percent () > get_skill(ch, gsn_crane_dance) - 1 ) )
	  continue;

	if( vch->in_room == room )
	{
	  if( vch != ch && !is_safe_spell(ch,vch,true) )
	  {
	    if ( IS_AFFECTED2( vch, AFF2_GHOST ) )
	      continue;
	    hit = true;
	    /* One continuous curve, a tenth either side of its mean
	       (crane_dance_mean: the old bands fell off cliffs at 1,000
	       and 4,000 hit points). */
	    {
	      int mean = crane_dance_mean( vch->hit, ch->level );

	      dam = number_range( mean - mean / 10, mean + mean / 10 );
	    }

            act( "You are mesmerized by $n's grace, then the strike hits.",ch,NULL,vch, TO_VICT );
            damage( ch, vch, dam, gsn_crane_dance, DAM_BASH );
            /* The dancer killed or moved by a blow (a damage shield):
               the dance and its cost end here, its room gone (review,
               Dec 4, 2026). */
            if ( gone_after_blow( ch, room ) )
            {
              /* A mobile's death released it (spec_monk dances too):
                 nothing of it is written then. */
              if ( !char_data_released( ch ) )
                WAIT_STATE( ch, skill_table[gsn_crane_dance].beats );
              return;
            }
          }
          continue;
        }

        if( vch->in_room->area == room->area )
        send_to_char("You hear the cries of a thousand cranes as they take flight.\n\r",vch);
    }

    if(!IS_NPC(ch) && hit)
    {
      ch->mana -= 30;
      ch->move /= 2;
      check_improve(ch,gsn_crane_dance,true,4);
    }
    else if( !IS_NPC(ch) && !hit )
    {
      send_to_char("Your attack was clumsy grasshopper. Go practice some more.\n\r",ch);
      ch->mana -= 30;
      ch->move -= ch->move/4;
      check_improve(ch,gsn_crane_dance,false,4);
    }
    WAIT_STATE(ch,skill_table[gsn_crane_dance].beats);

    return;

}

void do_nerve_damage( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    OBJ_DATA     *obj;
    AFFECT_DATA  af;
    int chance = 0;

    one_argument(argument,arg);

    if(!IS_NPC(ch) )
    {

	if( ( obj = get_eq_char(ch, WEAR_WIELD) ) != NULL )
	{
	  send_to_char("You cannot hold a weapon and do this.\n\r",ch);
	  return;
	}

	if( ch->mana < 20 || ch->move < 10 )
	{
	  send_to_char("You can't focus enough energy.\n\r",ch);
	  return;
	}

	if( arg[0] == '\0' && ch->fighting == NULL)
	{
	  send_to_char("Who do you want to attack?\n\r",ch);
	  return;
	}
	else if(arg[0] == '\0' && ch->fighting != NULL)
	     victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if( victim == ch)
	   return;

	if ( is_safe( ch, victim ) )
	   return;

	if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	{
	  send_to_char("Kill stealing is not permitted.\n\r",ch);
	  return;
	}

	if( (chance = get_skill(ch,gsn_nerve_damage) ) < 2 )
	{
	  send_to_char("Your not skilled enough to use this.\n\r",ch);
	  return;
	}
    }
    else
    {
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to damage?\n\r", ch );
	  return;
	 }
	 else if(arg[0] == '\0' && ch->fighting != NULL)
	   victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if( victim == ch)
	    return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    if ( !IS_NPC(ch) )
    {
	if( skill_roll_missed( ch, number_percent( ) > chance ) )
	{
	   send_to_char("You missed the nerve.\n\r",ch);
	   damage( ch, victim, dice(4,4) , gsn_nerve_damage, DAM_PIERCE );
	   ch->mana -= 10;
	   ch->move -= 5;
	   check_improve(ch,gsn_nerve_damage,false,4);
	   return;
	}
	ch->mana -= 15;
	ch->move -= 10;
    }

    if(!is_affected( victim, skill_lookup("nerve damage") ) )
    {
	af.type         = gsn_nerve_damage;
	af.level        = ch->level;
	af.duration     = (sh_int)(dice(3,3) + 3);
	af.location     = APPLY_DEX;
	af.modifier     = -3;
	af.bitvector    = 0;
	af.bitvector2   = AFF2_NO_RECOVER;
	affect_to_char( victim, &af );
    }

    act("You jab $N with wedged fingers, paralyzing a nerve.",ch,NULL,victim,TO_CHAR);
    damage( ch, victim, dice(ch->level/3,10) , gsn_nerve_damage, DAM_PIERCE );
    check_improve(ch,gsn_nerve_damage,true,4);
    WAIT_STATE( ch, skill_table[gsn_nerve_damage].beats);
    return;

}

void do_blinding_fists( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    OBJ_DATA     *obj;
    int chance, hit;

    one_argument(argument,arg);

    if(!IS_NPC(ch) )
    {

	if( ( obj = get_eq_char(ch, WEAR_WIELD) ) != NULL )
	{
	  send_to_char("You cannot hold a weapon and do this.\n\r",ch);
	  return;
	}

	if( ch->mana < 20 || ch->move < 20 )
	{
	  send_to_char("You can't focus enough energy.\n\r",ch);
	  return;
	}

	if( arg[0] == '\0' && ch->fighting == NULL)
	{
	  send_to_char("Who do you want to attack?\n\r",ch);
	  return;
	}
	else if(arg[0] == '\0' && ch->fighting != NULL)
	     victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if( victim == ch)
	   return;

	 if ( is_safe( ch, victim ) )
	   return;

	if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	{
	  send_to_char("Kill stealing is not permitted.\n\r",ch);
	  return;
	}

	if( (chance = get_skill(ch,gsn_blinding_fists) ) < 2 )
	{
	  send_to_char("Your not skilled enough to use this.\n\r",ch);
	  return;
	}
    }
    else
    {
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to damage?\n\r", ch );
	  return;
	 }
	 else if(arg[0] == '\0' && ch->fighting != NULL)
	   victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 chance = ch->level + 10;
	 if( victim == ch)
	    return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    if ( !IS_NPC(ch) )
    {
	ch->mana -= 20;
	ch->move -= 10;
    }

    act("$n blurs into motion.",ch,NULL,victim,TO_ROOM);
    send_to_char("You become a blur of motion.\n\r",ch);

    /* The flurry takes its time whether or not a blow lands, so it is paid
       for before the first roll, as KICK and SMITE are. Paid only after a
       landed blow, a flurry that missed every time cost no lag at all, and
       a monk could fire one a pulse until one connected (review,
       2026-11-12). */
    WAIT_STATE( ch, skill_table[gsn_blinding_fists].beats);

    for(hit = 4 + (ch->level >= 30) + (ch->level >= 40); hit > 0; hit-- )
    {
      if( skill_roll_missed( ch, number_percent( ) > chance ) )
      {
	/* The room's line, and one for the striker: TO_ROOM never reached
	   them, so a whiffed blow told the monk nothing. */
	act("$N avoids your blow.",ch,NULL,victim,TO_CHAR);
	act("Amazingly, $N avoids $n's blow.",ch,NULL,victim,TO_NOTVICT);
	act("You avoid $n's blow.",ch,NULL,victim,TO_VICT);
	check_improve(ch,gsn_blinding_fists,false,6);
      }
      else
      {    /* hit is used for dam type to give wider range */
	act("$n blurs into motion, striking you.",ch,NULL,victim,TO_VICT);
	{
	  ROOM_INDEX_DATA *struck_in = ch->in_room;

	  /* damage() is true for any blow that lands, not only a kill. */
	  damage( ch, victim, number_range(ch->level,ch->level*3),
		gsn_blinding_fists, hit );
	  if ( gone_after_blow( victim, struck_in )
	  ||   gone_after_blow( ch, struck_in ) )
	    break;  /* victim was killed; stop iterating */
	}
	check_improve(ch,gsn_blinding_fists,true,6);
      }
      if ( ch->fighting != victim )
          break;  /* victim fled or fight state changed */
    }
    return;

}


void do_fists_of_fury( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    OBJ_DATA     *obj;
    int chance, hit;
    bool struck = false;
    bool missed;

    one_argument(argument,arg);

    if(!IS_NPC(ch) )
    {
	if( ( obj = get_eq_char(ch, WEAR_WIELD) ) != NULL )
	{
	  send_to_char("You cannot hold a weapon and do this.\n\r",ch);
	  return;
	}

	if( ch->mana < 30 || ch->move < 15 )
	{
	  send_to_char("You can't focus enough energy.\n\r",ch);
	  return;
	}

	if( arg[0] == '\0' && ch->fighting == NULL)
	{
	  send_to_char("Who do you want to attack?\n\r",ch);
	  return;
	}
	else if(arg[0] == '\0' && ch->fighting != NULL)
	     victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if( victim == ch)
	   return;

	 if ( is_safe( ch, victim ) )
	   return;

	 if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	 {
	   send_to_char("Kill stealing is not permitted.\n\r",ch);
	   return;
	 }

	if( ( chance = get_skill(ch,gsn_fists_of_fury) ) < 2 )
	{
	  send_to_char("Your not skilled enough to use this.\n\r",ch);
	  return;
	}
    }
    else
    {
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to damage?\n\r", ch );
	  return;
	 }
	 else if(arg[0] == '\0' && ch->fighting != NULL)
	   victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 chance = ch->level + 10;
	 if( victim == ch)
	    return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    if ( !IS_NPC(ch) )
    {
	ch->mana -= 30;
	ch->move -= 15;
    }

    act("$n errupts in a fury of flying fists!",ch,NULL,victim,TO_ROOM);
    send_to_char("You attack in an all consuming fury!\n\r",ch);

    chance += 60;

    /* Paid before the first roll, as BLINDING FISTS is: a fury whose first
       blow missed sent the victim running and cost no lag (review,
       2026-11-12). */
    WAIT_STATE( ch, skill_table[gsn_fists_of_fury].beats);

    for(hit = number_bits(2) + 2 + (ch->level >= 35) + (ch->level >= 45); hit > 0; hit--)
    {
      /* The first blow is what starts a fight, so this asks only after
         one has landed: asked before it, FISTS <victim> out of a fight
         stopped at once -- the fury line, the mana and moves gone, and
         no blow at all (Alaric, 48 times on 2026-10-25). */
      if ( struck && ch->fighting != victim )
          break;  /* victim fled or fight state changed; stop iterating */
      /* Hyrule's creatures hold their ground: a guardian driven out of
	 its chamber, or an enemy out of a shuttered room, opened the
	 shutters with nothing killed (audit, 2026-11-10). The blow still
	 misses and ends the fury. */
      /* One roll a blow (code review, 2026-12-01): against anything not
	 of Hyrule the miss was rolled twice and both had to miss. */
      missed = skill_roll_missed( ch, number_percent( ) > chance );
      if( missed && hyrule_native( victim ) )
      {
	act("$N will not be driven from $S ground.",ch,NULL,victim,TO_CHAR);
	check_improve(ch,gsn_fists_of_fury,false,6);
	break;
      }
      else if( missed )
      {
	act("$N tries to flee from your onslaught.",ch,NULL,victim,TO_CHAR);
	act("You try and escape from $N's onslaught.",ch,NULL,victim,TO_VICT);
	do_flee(victim,"");
	check_improve(ch,gsn_fists_of_fury,false,6);
	break;  /* victim fled; stop attacking and don't use stale victim ptr */
      }
      else
      {    /* hit is used for dam type to give wider range */
	act("Lightning quick, $n's fists slam into you!",ch,NULL,victim,TO_VICT);
	{
	  ROOM_INDEX_DATA *struck_in = ch->in_room;

	  /* damage() is true for any blow that lands, not only a kill. */
	  fists_noun = fists_element_noun( hit );
	  damage( ch, victim, number_range(ch->level,ch->level*2),
		gsn_fists_of_fury, hit );
	  fists_noun = NULL;
	  struck = true;
	  if ( gone_after_blow( victim, struck_in )
	  ||   gone_after_blow( ch, struck_in ) )
	    break;  /* victim was killed; stop iterating */
	}
	check_improve(ch,gsn_fists_of_fury,true,6);
      }
    }
    return;

}

void do_stunning_blow( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    OBJ_DATA     *obj;
    AFFECT_DATA  af;
    int chance;
    int hit = 0;

    one_argument(argument,arg);

    if(!IS_NPC(ch) )
    {
	if( ( obj = get_eq_char(ch, WEAR_WIELD) ) != NULL )
	{
	  send_to_char("You cannot hold a weapon and do this.\n\r",ch);
	  return;
	}

	if( ch->mana < 15 || ch->move < 5 )
	{
	  send_to_char("You can't focus enough energy.\n\r",ch);
	  return;
	}

	if( arg[0] == '\0' && ch->fighting == NULL)
	{
	  send_to_char("Who do you want to attack?\n\r",ch);
	  return;
	}
	else if(arg[0] == '\0' && ch->fighting != NULL)
	     victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if( victim == ch)
	   return;

	 if ( is_safe( ch, victim ) )
	   return;

	 if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	 {
	   send_to_char("Kill stealing is not permitted.\n\r",ch);
	   return;
	 }

	if( ( chance = get_skill(ch,gsn_stunning_blow) ) < 2 )
	{
	  send_to_char("Your not skilled enough to use this.\n\r",ch);
	  return;
	}
    }
    else
    {
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to damage?\n\r", ch );
	  return;
	 }
	 else if(arg[0] == '\0' && ch->fighting != NULL)
	   victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 chance = 60;
	 if( victim == ch)
	    return;
    }

    if ( IS_AFFECTED2( victim, AFF2_GHOST ) )
    {
	act("Your attack passes right thru $N!",ch,NULL,victim,TO_CHAR);
	act("$n's attack passes right thru $N!",ch,NULL,victim,TO_ROOM);
	return;
    }

    if ( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You cannot attack while in this form.\n\r",ch);
	return;
    }

    if ( !IS_NPC(ch) )
    {
	ch->mana -= 15;
	ch->move -= 5;
    }

    if( skill_roll_landed( ch,
          number_percent () < 1 + (chance / 2) + ch->level - victim->level ) )
    {
      int low, high;

      act("You strike a stunning blow to $N.",ch,NULL,victim,TO_CHAR);
      act("$n strikes you with a stunning blow!",ch,NULL,victim,TO_VICT);
      stunning_blow_range( ch->level, 1, &low, &high );
      {
        ROOM_INDEX_DATA *struck_in = ch->in_room;

        /* Read as "killed", a landed blow returned here: no stun, no lag. */
        damage( ch, victim, number_range(low,high),
		gsn_stunning_blow, hit );
        if ( gone_after_blow( victim, struck_in )
        ||   gone_after_blow( ch, struck_in ) )
        {
          WAIT_STATE( ch, skill_table[gsn_stunning_blow].beats);
          return;  /* victim killed; do not use stale victim pointer */
        }
      }
      check_improve(ch,gsn_stunning_blow,true,6);

      /* No stun lands inside a bladestorm (abilities_hero.c). */
      if(!is_affected( victim, skill_lookup("stunning blow") )
      && !bladestorm_shrugs( ch, victim, "stun" ) )
      {
	af.type         = gsn_stunning_blow;
	af.level        = ch->level;
	af.duration     = sh_int_clamp( 1 + ch->level/5 );
	af.location     = APPLY_DEX;
	af.modifier     = +1;
	af.bitvector    = 0;
	af.bitvector2   = AFF2_STUNNED;
	affect_to_char( victim, &af );
      }
      WAIT_STATE( ch, skill_table[gsn_stunning_blow].beats);
      if ( !bladestorm_holds( victim ) && !ascendance_holds( victim ) )
	WAIT_STATE( victim, 1 * PULSE_VIOLENCE );
    }
    else
    {
      int low, high;

      /* A glancing blow: never more than the weakest that lands
	 (stunning_blow_range). It used to roll up to half again the best
	 landed blow, and said nothing of the miss. */
      act("Your blow glances off $N without stunning $M.",ch,NULL,victim,TO_CHAR);
      act("$n's blow glances off you.",ch,NULL,victim,TO_VICT);
      stunning_blow_range( ch->level, 0, &low, &high );
      {
        ROOM_INDEX_DATA *struck_in = ch->in_room;

        damage( ch, victim, number_range(low,high),
		gsn_stunning_blow, hit );
        if ( gone_after_blow( victim, struck_in )
        ||   gone_after_blow( ch, struck_in ) )
        {
          WAIT_STATE( ch, skill_table[gsn_stunning_blow].beats);
          return;  /* victim killed */
        }
      }
      check_improve(ch,gsn_stunning_blow,false,6);
      WAIT_STATE( ch, skill_table[gsn_stunning_blow].beats);
      if ( !bladestorm_holds( victim ) && !ascendance_holds( victim ) )
	WAIT_STATE( victim, 1 * PULSE_VIOLENCE );
    }
    return;

}

void do_iron_skin( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    AFFECT_DATA  af;
    int level = 0;
    int chance, pick;

    one_argument(argument,arg);

    if(!IS_NPC(ch) )
    {
	if(ch->fighting != NULL)
	{
	  send_to_char("You cannot do this in the heat of battle.\n\r",ch);
	  return;
	}

	if( arg[0] != '\0' )
	{
	  send_to_char("You cannot do this to others.\n\r",ch);
	  return;
	}

	if( is_affected(ch,gsn_iron_skin) )
	{
	  send_to_char("Your skin is already as hard as iron.\n\r",ch);
	  return;
	}

	if( ch->mana < 45 )
	{
	  send_to_char("You don't have enough mana.\n\r",ch);
	  return;
	}

	if( (chance = get_skill(ch,gsn_iron_skin) ) < 2 )
	{
	  send_to_char("You're not skilled enough to use this.\n\r",ch);
	  return;
	}

	if( skill_roll_missed( ch, number_percent( ) > chance ) )
	{
		send_to_char("You lost your concentration.\n\r",ch);
		ch->mana -= (dice(1,6) + 2);
		check_improve(ch,gsn_iron_skin,false,4);
		return;
	}
	ch->mana -= 45;
    }
    else
    {
      if( IS_SET(ch->act, ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	  (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		return;

	 if( arg[0] == '\0')
	 {
	  send_to_char( "You can not do this to others\n\r", ch );
	  return;
	 }
    }

    level = ch->level;

    if(!is_affected( ch, skill_lookup("iron skin") ) )
    {
	af.type         = gsn_iron_skin;
	af.level        = (sh_int)(level);
	af.duration     = (sh_int)(dice(1,2));
	af.location     = APPLY_AC;
	af.modifier     = -15 - ch->level/5;
	af.bitvector    = 0;
	af.bitvector2   = 0;
	affect_to_char( ch, &af );
	send_to_char("Your skin hardens.\n\r",ch);
	act("$n's skin takes on a metallic hue.",ch,NULL,NULL,TO_ROOM);

	pick = dice(1,4);

        /* Grant a random physical immunity through the affect system so it
           is properly removed when iron skin expires.  pick==4 grants none. */
        if (pick >= 1 && pick <= 3)
        {
            AFFECT_DATA imm_af;
            int imm_flag = (pick == 1) ? IMM_BASH
                          : (pick == 2) ? IMM_PIERCE
                          :               IMM_SLASH;
            imm_af.type      = gsn_iron_skin;
            imm_af.level     = (sh_int)level;
            imm_af.duration  = af.duration;
            imm_af.location  = APPLY_IMMUNITY;
            imm_af.modifier  = imm_flag;
            imm_af.bitvector  = 0;
            imm_af.bitvector2 = 0;
            affect_to_char( ch, &imm_af );
            /* Say which: AFFECTS names it too. */
            send_to_char( pick == 1 ? "Blunt blows cannot hurt you while it lasts.\n\r"
                        : pick == 2 ? "Piercing blows cannot hurt you while it lasts.\n\r"
                        :             "Slashing blows cannot hurt you while it lasts.\n\r", ch );
        }
        else
            /* Said, not left silent: a recast that drew no immunity read
               as the old one still holding (Trentlin, 2026-11-21). */
            send_to_char( "This time it turns no kind of blow aside; it only thickens your armour.\n\r", ch );
    }
    else
    {
      send_to_char("You Failed.\n\r",ch);
      return;
    }

    check_improve(ch,gsn_iron_skin,true,4);
    WAIT_STATE( ch, skill_table[gsn_iron_skin].beats);
    return;
}

void damage_eq(CHAR_DATA *victim, int dam)
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;
    int iWear, level;
    static int depth = 0;

    if (depth >= 3)      /* prevent deep recursion */
        return;

    iWear = number_range(0,MAX_WEAR - 1); /* get random wear slot (0..17) */
    obj = get_eq_char(victim, iWear);

    if(obj != NULL) /* is the person wearing at the wear slot? */
    {
        level = (obj->level *3)/2;

        if(level < dam)  /* is damage enough to damage the item? */
        {
            /* Integer division: a blow under five points over the item's
               level used to take off nothing, while the code below still
               flagged it damaged -- leaving it unwearable and, because
               do_repair tests condition, unrepairable. If it is worth
               flagging it is worth a point. */
            {
                int loss = (dam - level) / 5;

                if ( loss < 1 )
                    loss = 1;
                obj->condition = sh_int_clamp( obj->condition - loss );
            }

            /* Worn to nothing is broken (owner, 2026-10-22): a piece
               left at exactly 0 stayed on and unflagged, where heat
               metal sets 0 and the flag together. */
            if(obj->condition <= 0)
            {
                snprintf(buf, sizeof(buf),"The blow shatters your %s!\n\r",
                    obj->short_descr);
                send_to_char(buf,victim);
                unequip_char(victim, obj);
                SET_BIT(obj->extra_flags, ITEM_DAMAGED);
                obj->condition = 0;
                send_to_char("The item falls into your pack -- take it to a repair shop.\n\r", victim);
                if(number_percent() < 15)
                {
                    depth++;
                    damage_eq(victim,dam);
                    depth--;
                }
                return;
            }
            else
            {
                /* A dent, not a break.  The blow lowered the item's
                   condition a point or two (above), which show_obj_condition
                   already reports -- "great", "good", "average" and so on --
                   and the piece is still worn and still works.  It must NOT
                   be flagged ITEM_DAMAGED: that flag means broken, it paints
                   a "(Damaged)" tag on the item and makes do_use refuse it,
                   and setting it on every scratch left perfectly good gear
                   (a pirate ring, Excalibur) reading as damaged at 99/100.
                   Only the shatter branch above, where condition reaches
                   zero and the piece falls into the pack, flags it now. */
                snprintf(buf, sizeof(buf),"The blow damages your %s!\n\r",
                    obj->short_descr);
                send_to_char(buf,victim);
                if(number_percent() < 15)
                {
                    depth++;
                    damage_eq(victim,dam);
                    depth--;
                }
                return;
            }
        }
    }

    return;
}
