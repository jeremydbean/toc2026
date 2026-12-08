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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "dungeon_events.h"     /* dungeon events: corridor traps */
#include "numparse.h"
#include "interp.h"
#include "magic.h"
#include "dungeon.h"
#include "dungeon_loot.h"

/* command procedures needed */
DECLARE_DO_FUN(do_look	);
DECLARE_DO_FUN(do_switch);
DECLARE_DO_FUN(do_return);
DECLARE_DO_FUN(do_cast  );
DECLARE_DO_FUN(do_echo  );
DECLARE_DO_FUN(do_drop  );
DECLARE_DO_FUN(do_slay  );

void	check_killer	args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
bool    check_dispel    args( ( int dis_level, CHAR_DATA *victim, int sn) );

/*
 * The kludgy global is for spells who want more stuff from command line.
 */
extern char *target_name;

extern void say_spell   args( ( CHAR_DATA *ch, int sn ) );
extern void set_fighting args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
extern  const char * dir_name	[];
extern ROOM_INDEX_DATA *	room_index_hash		[MAX_KEY_HASH];
extern int top_room;
extern AREA_DATA * new_area;


static bool psionic_defense_active( CHAR_DATA *victim )
{
    return is_affected( victim, gsn_psionic_armor )
        || is_affected( victim, gsn_psychic_shield )
        || is_affected( victim, gsn_mindbar );
}

/* What psionic armor, psychic shield (a quarter off) or mindbar (half
   off) leaves of a mental blow or drain. They exclude one another
   (psionic_defense_active), so at most one applies. damage() asks this
   for DAM_MENTAL hit points; the drains ask it for mana and movement,
   which never pass through damage(), so nothing is reduced twice. */
int psionic_mental_reduce( CHAR_DATA *victim, int amount )
{
    if ( is_affected( victim, gsn_psionic_armor )
    ||   is_affected( victim, gsn_psychic_shield ) )
        amount -= amount / 4;
    else if ( is_affected( victim, gsn_mindbar ) )
        amount /= 2;

    return UMAX( 0, amount );
}

bool psionic_remote_room_blocked( CHAR_DATA *ch,
                                  ROOM_INDEX_DATA *room,
                                  bool block_safe,
                                  bool block_no_recall )
{
    if ( room == NULL
    ||   !can_see_room( ch, room )
    ||   room_is_private( room )
    ||   IS_SET( room->room_flags, ROOM_PRIVATE )
    ||   IS_SET( room->room_flags, ROOM_SOLITARY )
    ||   IS_SET( room->room_flags, ROOM_JAIL )
    ||   IS_SET( room->room_flags, ROOM_DT )
    ||   IS_SET( room->room_flags, ROOM_GODS_ONLY )
    ||   IS_SET( room->room_flags, ROOM_IMP_ONLY )
    ||   IS_SET( room->room_flags, ROOM_NEWBIES_ONLY )
    ||   IS_SET( room->room_flags2, ROOM2_NO_TPORT ) )
        return true;

    if ( block_safe && IS_SET( room->room_flags, ROOM_SAFE ) )
        return true;

    /* A destination keeps the rules walking in keeps (astral walk). */
    if ( block_safe && block_no_recall && travel_spell_refuses( ch, room ) )
        return true;

    if ( block_no_recall && IS_SET( room->room_flags, ROOM_NO_RECALL ) )
        return true;

    return false;
}

static bool psionic_switch_into( CHAR_DATA *ch, CHAR_DATA *projection )
{
    if ( ch == NULL || projection == NULL || ch->desc == NULL
    ||   ch->desc->original != NULL || projection->desc != NULL )
        return false;

    SET_CHAR_REF( ch->desc, character, projection );
    SET_CHAR_REF( ch->desc, original, ch );
    SET_DESC_REF( projection, desc, ch->desc );
    SET_DESC_REF( ch, desc, NULL );
    projection->comm     = ch->comm;
    projection->lines    = ch->lines;
    return true;
}

static void psionic_start_combat( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( ch == NULL || victim == NULL || ch == victim )
        return;

    check_killer( ch, victim );

    if ( ch->fighting == NULL && ch->position > POS_STUNNED )
        set_fighting( ch, victim );
    if ( victim->fighting == NULL && victim->position > POS_STUNNED )
        set_fighting( victim, ch );
}

/*
 * Psionic ward model.
 *
 * Psionic powers are focused mental intrusions rather than broad spells, so
 * they deliberately do not use the generic saves_spell() curve against a
 * target's mind. That curve is
 *
 *     save = 50 + (victim->level - level - victim->saving_throw) * 5
 *
 * clamped to 5..95. Because a good saving throw is negative in ROM, the
 * subtraction raises the save, and the negative saving throws most mobiles
 * carry push it straight to the 95 ceiling. Layering it behind a skill roll
 * made mastered powers fail or land at half strength on nearly every use.
 *
 * Instead a power consults the target's actual mental ward, the same
 * IMM/RES/VULN mechanism the damage code uses via check_immune(). A mind that
 * is immune to mental damage stops the intrusion outright; a resistant mind
 * gets one bounded roll to throw it off; a normal or vulnerable mind cannot
 * resist at all. Tune the resist band here and every power follows.
 */
#define PSI_RESIST_BASE         25
#define PSI_RESIST_MIN           5
#define PSI_RESIST_MAX          50

#define PSI_WARD_NONE            0      /* power lands at full strength */
#define PSI_WARD_REDUCED         1      /* resistant mind threw it off  */
#define PSI_WARD_BLOCKED         2      /* immune mind: nothing gets in */

static int psionic_ward_check( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int resist_chance;

    if ( ch == NULL || victim == NULL )
        return PSI_WARD_NONE;

    switch ( check_immune( victim, DAM_MENTAL ) )
    {
    case IS_IMMUNE:
        return PSI_WARD_BLOCKED;

    case IS_RESISTANT:
        resist_chance = URANGE( PSI_RESIST_MIN,
                                PSI_RESIST_BASE + (victim->level - ch->level),
                                PSI_RESIST_MAX );
        if ( number_percent() <= resist_chance )
            return PSI_WARD_REDUCED;
        return PSI_WARD_NONE;

    default:
        return PSI_WARD_NONE;
    }
}

static int lore_estimate( int value )
{
    int half = value / 2;
    int twice = value * 2;

    return number_range( UMIN(half, twice), UMAX(half, twice) );
}


/* The same guess, for a price -- which in copper does not fit an int. */
static long lore_estimate_price( long value )
{
    long half = value / 2;
    long twice = value * 2;
    long low = UMIN(half, twice);
    long high = UMAX(half, twice);

    if ( high <= low )
        return low;

    return low + (long)( number_range( 0, 1000 ) * (double)( high - low )
                         / 1000.0 );
}

/* Temp version of Lore. Needs work. */
void do_lore( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;
    AFFECT_DATA *paf;
    int chance;
    int check = 0;
    int stat1 = 0;
    int stat2 = 0;
    int research_cost;
    int i;

    if(IS_NPC(ch) )
       return;

    argument = one_argument (argument, arg);

    if ( arg[0] == '\0' )
    {
	send_to_char( "Use your Lore knowledge on what?\n\r", ch );
	return;
    }

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
      send_to_char( "You do not have that item.\n\r", ch );
      return;
    }


    if( IS_SET(obj->extra_flags, ITEM_NOIDENTIFY) )
    {
      send_to_char("It appears to be magical.\n\r",ch);
      return;
    }


    if( (chance = ch->pcdata->learned[gsn_lore]) < 1)
       return;

    research_cost = UMAX( 0,
        obj->level * 20 - ( chance * 2 + ch->level / 2 ) );
    if (!has_enough_gold(ch, research_cost))
    {
      send_to_char("You don't have enough gold for the research.\n\r",ch);
      return;
    }

    if ( research_cost > 0 )
    {
      add_money(ch, -research_cost);
      save_char_obj(ch);
    }

    WAIT_STATE( ch, skill_table[gsn_lore].beats );

    snprintf( buf, sizeof(buf), "The %s is a %s of some sort, and weights around %d stone.\n\r",
        obj->name,
        item_type_name( obj ),
        lore_estimate(obj->weight) );
    send_to_char( buf, ch );

    {
        char price_buf[MAX_INPUT_LENGTH];

        format_price( lore_estimate_price(obj->cost), price_buf,
                      sizeof(price_buf) );
        snprintf( buf, sizeof(buf),
                  "Looking it over closely, you estimate it's worth "
                  "about %s.\n\r", price_buf );
    }
    send_to_char( buf, ch );


    switch ( obj->item_type )
    {
    case ITEM_SCROLL:
    case ITEM_POTION:
    case ITEM_PILL:
        snprintf( buf, sizeof(buf), "Level %d spells of:",
        lore_estimate(obj->value[0]) );
        send_to_char( buf, ch );

        for ( i = 1; i <= 3; i++ )
        {
          if ( obj->value[i] >= 0 && obj->value[i] < MAX_SKILL
          &&   skill_roll_landed( ch, number_percent() <= chance ) )
          {
            send_to_char( " '", ch );
            send_to_char( skill_table[obj->value[i]].name, ch );
            send_to_char( "'", ch );
            check++;
          }
        }
        if( check < 1)
            send_to_char("Unknown",ch);

        send_to_char( ".\n\r", ch );
        break;

    case ITEM_WAND:
    case ITEM_STAFF:
        snprintf( buf, sizeof(buf), "The %s has %d(%d) charges of level %d,",
            obj->item_type == ITEM_WAND ? "wand" : "staff",
            lore_estimate(obj->value[1]),
            lore_estimate(obj->value[2]),
            lore_estimate(obj->value[0]) );
	send_to_char( buf, ch );

	if( skill_roll_landed( ch, number_percent () < chance ) )
	{
	  if ( obj->value[3] >= 0 && obj->value[3] < MAX_SKILL )
	  {
	    send_to_char( " '", ch );
	    send_to_char( skill_table[obj->value[3]].name, ch );
	    send_to_char( "'", ch );
	  }
	}
        else
            send_to_char("\n\rof a spell you can't seem to determine",ch);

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
	case(WEAPON_BOW)        : send_to_char("bow.\n\r",ch);          break;
	    default		: send_to_char("unknown.\n\r",ch);	break;
	}

	if( skill_roll_landed( ch, number_percent () < chance ) )
	{
	    stat1 = number_range(obj->value[1]/2, obj->value[1] + 5);
	    stat2 = number_range(obj->value[2]/2, obj->value[2] + 5);
	    check += 1;
	    snprintf(buf, sizeof buf,"Damage is %dd%d (average %d).\n\r",
		stat1,
		stat2,
		stat1 * ( stat2 + 1 ) / 2);
	}

	if( check > 0)
	  send_to_char( buf, ch );
	else
	  send_to_char("Your not sure what it's combat values are",ch);
	break;

    case ITEM_ARMOR:
        snprintf( buf, sizeof(buf),
        "Armor class is %d pierce, %d bash, %d slash, and %d vs. magic.\n\r",
            lore_estimate(obj->value[0]),
            lore_estimate(obj->value[1]),
            lore_estimate(obj->value[2]),
            lore_estimate(obj->value[3]) );
        send_to_char( buf, ch );
        break;
    }
/* BB
    if (!obj->enchanted)
*/
    for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
    {
	if ( paf->location != APPLY_NONE && paf->modifier != 0 )
	{
            snprintf( buf, sizeof(buf), "Affects %s by %d.\n\r",
                affect_loc_name( paf->location ),
                lore_estimate(paf->modifier) );
            send_to_char( buf, ch );
        }
    }

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
    {
	if ( paf->location != APPLY_NONE && paf->modifier != 0 )
	{
            snprintf( buf, sizeof(buf), "Affects %s by %d.\n\r",
                affect_loc_name( paf->location ),
                lore_estimate(paf->modifier) );
            send_to_char( buf, ch );
        }
    }

    if ( dloot_has_hidden( obj ) )
        send_to_char( "You sense something more lies hidden in it.\n\r", ch );

    check_improve(ch,gsn_lore,true,5);
    return;
}

/*   psi, same as wizard eye  */
void do_project( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *in_room;
    ROOM_INDEX_DATA *to_room;
    MOB_INDEX_DATA *pMobIndex;
    CHAR_DATA *victim;
    int chance;
    int level;
    int door;
    int move;


    if ( IS_NPC(ch) || (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
        return;

    /* A projection is a body outside the cell (jail.c). */
    if ( jail_refuses( ch ) )
        return;

    argument = one_argument (argument, arg);

    if ( (chance = get_skill(ch, gsn_project)) == 0 )
    {
	send_to_char("Do what?\n\r",ch);
	return;
    }

    if ( arg[0] == '\0' )
    {
	 send_to_char( "Specify a direction.\n\r", ch);
	 return;
    }
    /* Any start of a direction's name (door_direction_word). */
    door = door_direction_word( arg );
    if ( door < 0 )
    {
	send_to_char("That's not a direction.\n\r",ch);
	return;
    }

    if ( ch->desc == NULL || ch->desc->original != NULL )
    {
        send_to_char( "Your spirit cannot leave your body right now.\n\r", ch );
        return;
    }

    if ( (pMobIndex = get_mob_index(MOB_VNUM_PSIONIC_PROJECTION)) == NULL )
    {
        bug( "Do_project: projection mobile %d is missing.",
             MOB_VNUM_PSIONIC_PROJECTION );
        send_to_char( "The astral plane is unavailable right now.\n\r", ch );
        return;
    }

    if ( ch->mana < 25 )
    {
	 send_to_char("You don't have enough mana.\n\r",ch);
	 return;
    }

    if ( skill_roll_missed( ch, number_percent() > chance ) )
    {
        send_to_char( "You lost your concentration.\n\r", ch );
        ch->mana -= 5;
        check_improve( ch, gsn_project, false, 4 );
        return;
    }

    ch->mana -= 25;

    victim = create_mobile( pMobIndex );
    char_to_room( victim, ch->in_room );

    level = ch->level/4;
    in_room = ch->in_room;

    act( "Your spirit rises out of your body and floats off to the $t.", ch,
		dir_name[door], NULL, TO_CHAR );

    if( number_percent () > 50)
	 act( "A glowing aura rises out of $n and drifts off to the $t.", ch,
		 dir_name[door], NULL, TO_ROOM );

    if ( !psionic_switch_into(ch, victim) )
    {
        extract_char( victim, true );
        ch->mana = (int)(UMIN(ch->max_mana, ch->mana + 25));
        send_to_char( "Your spirit cannot separate from your body.\n\r", ch );
        return;
    }

    for ( move = 0; move <= level; move++ )
    {
        EXIT_DATA *pexit;

        if ( (pexit = in_room->exit[door]) == NULL
        ||   (to_room = pexit->u1.to_room) == NULL
        ||   IS_SET(pexit->exit_info, EX_SECRET)
        ||   IS_SET(pexit->exit_info, EX_WIZLOCKED)
        ||   psionic_remote_room_blocked(ch, to_room, false, false) )
        {
            send_to_char( "Your spirit has run into an impassable barrier.\n\r",
                          victim );
            send_to_char( "You return to your body.\n\r", victim );
            do_return( victim, "" );
            extract_char( victim, true );
            check_improve( ch, gsn_project, true, 4 );
            WAIT_STATE( ch, skill_table[gsn_project].beats );
            return;
        }

        char_from_room( victim );
        char_to_room( victim, to_room );
        do_look( victim, "auto" );
        if ( number_percent() > 50 )
            act( "You notice a ghostly figure out of the corner of your eye.",
                 victim, NULL, NULL, TO_ROOM );
        send_to_char( "\n\r", victim );
        in_room = victim->in_room;
    }

    send_to_char("You reach the end of your astral endurance.\n\r",victim );
    send_to_char( "You return to your body.\n\r", victim );

    do_return( victim, "" );
    extract_char( victim, true );
    check_improve( ch, gsn_project, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_project].beats );
    return;

}

/* psi */
void do_mindleech( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;
    int drain;
    int psi_ward;
    bool resisted;

    one_argument( argument, arg );

    if ( !IS_NPC(ch) )
    {
        if ( (chance = get_skill(ch, gsn_mindleech)) == 0 )
        {
            send_to_char( "Do what?\n\r", ch );
            return;
        }

        if ( arg[0] == '\0' && ch->fighting == NULL )
        {
            send_to_char( "Who do you want to leech?\n\r", ch );
            return;
        }
        else if ( arg[0] == '\0' && ch->fighting != NULL )
            victim = ch->fighting;
        else if ( (victim = get_char_room(ch, arg)) == NULL )
        {
            send_to_char( "They aren't here.\n\r", ch );
            return;
        }

        if ( victim == ch )
        {
            send_to_char( "You cannot leech yourself.\n\r", ch );
            return;
        }

        if ( ch->mana < 30 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( is_safe_spell(ch, victim, false) )
        {
            act( "$N cannot be harmed by you.", ch, NULL, victim, TO_CHAR );
            return;
        }

        if ( IS_AFFECTED2(victim, AFF2_GHOST) || IS_AFFECTED2(ch, AFF2_GHOST) )
        {
            send_to_char( "Ghosts have no mind to leech.\n\r", ch );
            return;
        }

        if ( victim->fighting != NULL && !is_same_group(ch, victim->fighting) )
        {
            send_to_char( "Kill stealing is not permitted.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve(ch, gsn_mindleech, false, 4);
            return;
        }

        ch->mana -= 30;
    }
    else
    {
        if ( IS_SET(ch->act, ACT_PET) || IS_SET(ch->affected_by, AFF_CHARM) ||
             (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;

        if ( arg[0] == '\0' && ch->fighting == NULL )
            return;
        else if ( arg[0] == '\0' && ch->fighting != NULL )
            victim = ch->fighting;
        else if ( (victim = get_char_room(ch, arg)) == NULL )
            return;

        if ( victim == ch )
            return;

        if ( is_safe_spell(ch, victim, false)
        ||   IS_AFFECTED2(victim, AFF2_GHOST)
        ||   IS_AFFECTED2(ch, AFF2_GHOST) )
            return;
    }

    /*
     * A mind immune to mental attack has nothing the leech can reach, so the
     * power finds no purchase at all. A resistant mind gives up half. See the
     * psionic ward model above; the generic saving throw is not used here.
     */
    psi_ward = psionic_ward_check( ch, victim );

    if ( psi_ward == PSI_WARD_BLOCKED )
    {
        act( "$N's mind is sealed against psionic intrusion.",
             ch, NULL, victim, TO_CHAR );
        act( "You feel $n reaching for your thoughts and find nothing to give.",
             ch, NULL, victim, TO_VICT );
        psionic_start_combat( ch, victim );
        if ( !IS_NPC(ch) )
            check_improve( ch, gsn_mindleech, false, 4 );
        WAIT_STATE( ch, skill_table[gsn_mindleech].beats );
        return;
    }

    resisted = (psi_ward == PSI_WARD_REDUCED);

    /* Amount to drain scales with caster level. */
    drain = number_range( ch->level * 2, ch->level * 3 );
    if ( resisted )
        drain /= 2;
    drain = psionic_mental_reduce( victim, drain );
    drain = UMIN( drain, victim->mana );

    if ( drain > 0 )
    {
        psionic_start_combat( ch, victim );
        victim->mana -= drain;
        /* Caster absorbs half the drained mana. */
        ch->mana = (int)(UMIN( ch->max_mana, ch->mana + drain / 2 ));
        act( "You reach into $N's mind and siphon away their mental energy!", ch, NULL, victim, TO_CHAR );
        act( "$n reaches into your mind, draining your mental energy!", ch, NULL, victim, TO_VICT );
        act( "$n's eyes glow as $e leeches $N's mental energy.", ch, NULL, victim, TO_NOTVICT );
    }
    else
    {
        /* Target has no mana, so the failed drain becomes mental damage. */
        drain = number_range( ch->level, ch->level * 2 );
        if ( resisted )
            drain /= 2;
        act( "You probe $N's empty mind and the shock damages $M!", ch, NULL, victim, TO_CHAR );
        act( "$n probes your empty mind and the backlash hurts!", ch, NULL, victim, TO_VICT );
        damage( ch, victim, drain, gsn_mindleech, DAM_MENTAL );
    }

    check_improve(ch, gsn_mindleech, true, 4);
    WAIT_STATE(ch, skill_table[gsn_mindleech].beats);

    return;
}

/* psi */
void do_enervate( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;
    int hp_drain;
    int move_drain;
    int victim_hit_before;
    int actual_damage;
    int psi_ward;
    bool resisted;

    one_argument( argument, arg );

    if ( !IS_NPC(ch) )
    {
        if ( (chance = get_skill(ch, gsn_enervate)) == 0 )
        {
            send_to_char( "Do what?\n\r", ch );
            return;
        }

        if ( arg[0] == '\0' && ch->fighting == NULL )
        {
            send_to_char( "Who do you want to enervate?\n\r", ch );
            return;
        }
        else if ( arg[0] == '\0' && ch->fighting != NULL )
            victim = ch->fighting;
        else if ( (victim = get_char_room(ch, arg)) == NULL )
        {
            send_to_char( "They aren't here.\n\r", ch );
            return;
        }

        if ( victim == ch )
        {
            send_to_char( "You would only drain yourself.\n\r", ch );
            return;
        }

        if ( ch->mana < 35 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( is_safe_spell(ch, victim, false) )
        {
            act( "$N cannot be harmed by you.", ch, NULL, victim, TO_CHAR );
            return;
        }

        if ( IS_AFFECTED2(victim, AFF2_GHOST) || IS_AFFECTED2(ch, AFF2_GHOST) )
        {
            send_to_char( "Ghosts have no vitality to drain.\n\r", ch );
            return;
        }

        if ( victim->fighting != NULL && !is_same_group(ch, victim->fighting) )
        {
            send_to_char( "Kill stealing is not permitted.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve(ch, gsn_enervate, false, 4);
            return;
        }

        ch->mana -= 35;
    }
    else
    {
        if ( IS_SET(ch->act, ACT_PET) || IS_SET(ch->affected_by, AFF_CHARM) ||
             (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;

        if ( arg[0] == '\0' && ch->fighting == NULL )
            return;
        else if ( arg[0] == '\0' && ch->fighting != NULL )
            victim = ch->fighting;
        else if ( (victim = get_char_room(ch, arg)) == NULL )
            return;

        if ( victim == ch )
            return;

        if ( is_safe_spell(ch, victim, false)
        ||   IS_AFFECTED2(victim, AFF2_GHOST)
        ||   IS_AFFECTED2(ch, AFF2_GHOST) )
            return;
    }

    /*
     * A mind immune to mental attack cannot have its vitality torn out this
     * way; a resistant one loses half. See the psionic ward model above.
     */
    psi_ward = psionic_ward_check( ch, victim );

    if ( psi_ward == PSI_WARD_BLOCKED )
    {
        act( "$N's mind is sealed against psionic intrusion.",
             ch, NULL, victim, TO_CHAR );
        act( "You feel $n clawing at your life force and shrug it off.",
             ch, NULL, victim, TO_VICT );
        psionic_start_combat( ch, victim );
        if ( !IS_NPC(ch) )
            check_improve( ch, gsn_enervate, false, 4 );
        WAIT_STATE( ch, skill_table[gsn_enervate].beats );
        return;
    }

    resisted = (psi_ward == PSI_WARD_REDUCED);

    /* Drain endurance (move) and absorb half back. */
    move_drain = number_range( ch->level, ch->level * 2 );
    if ( resisted )
        move_drain /= 2;
    move_drain = psionic_mental_reduce( victim, move_drain );
    move_drain = UMIN( move_drain, victim->move );
    if ( move_drain > 0 )
    {
        victim->move -= move_drain;
        ch->move = (int)(UMIN( ch->max_move, ch->move + move_drain / 2 ));
    }

    /* Deal HP damage and absorb half as healing. */
    hp_drain = number_range( ch->level, ch->level * 2 );
    if ( resisted )
        hp_drain /= 2;

    act( "You tear the life force from $N, drinking in $S vitality!", ch, NULL, victim, TO_CHAR );
    act( "$n tears your life force away, leaving you weakened and spent!", ch, NULL, victim, TO_VICT );
    act( "$n's eyes dim as $e drains $N's very life and endurance.", ch, NULL, victim, TO_NOTVICT );

    victim_hit_before = victim->hit;
    {
        ROOM_INDEX_DATA *struck_in = victim->in_room;

        /* damage() is true for any blow that lands, so this used to skip
           the healing every time it did anything (2026-10-04). A killing
           drain heals from what the victim had left. */
        damage( ch, victim, hp_drain, gsn_enervate, DAM_MENTAL );
        if ( gone_after_blow( victim, struck_in ) )
            actual_damage = UMAX( 0, UMIN( hp_drain, victim_hit_before ) );
        else
            /* Heal only from damage that actually passed saves, defenses, and immunity. */
            actual_damage = UMAX( 0, victim_hit_before - victim->hit );
    }
    ch->hit = (int)(UMIN( ch->max_hit, ch->hit + actual_damage / 2 ));

    check_improve(ch, gsn_enervate, true, 4);
    WAIT_STATE(ch, skill_table[gsn_enervate].beats);

    return;
}

/* psi */
void do_mindblast( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *vch;
    ROOM_INDEX_DATA *room;
    bool found = false;
    LIST_ITERATOR iter;
    int chance;
    int level;

    static const int16_t dam_each[] =
    {
	 0,
	 0,  0,  0,  0,	 0,	 0,  0,  0, 0,  0,
	 0,  0,  0,  0,	 0,	 0,  0,  0, 30, 31,
	32, 33, 34, 35,	36,	37, 38, 39, 40, 41,
	42, 43, 44, 45,	46,	47, 48, 49, 50, 51,
	52, 53, 54, 55,	56,	56, 57, 58, 59, 60
    };
    int dam;

    one_argument( argument, arg );

    if ( IS_AFFECTED2(ch, AFF2_GHOST) )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "You cannot attack while in this form.\n\r", ch );
        return;
    }

    if(!IS_NPC(ch))
    {
	 if( (chance = get_skill(ch,gsn_mindblast)) == 0)
	 {
	   send_to_char("Do what?\n\r",ch);
	   return;
	 }

	 if( ch->mana < 50)
	 {
	   send_to_char("You don't have enough mana.\n\r",ch);
	   return;
	 }

	 if( skill_roll_missed( ch, number_percent( ) > chance ) )
	 {
	   send_to_char("You lost your concentration.\n\r",ch);
	   ch->mana -= 5;
	   check_improve(ch,gsn_mindblast,false,4);
	   return;
	 }
	 ch->mana -= 50;
    }
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

    level = ch->level;
    room = ch->in_room;

    FOR_EACH_CHARACTER( iter, vch )
    {

	if ( vch->in_room == NULL )
	    continue;

        if ( IS_AFFECTED2(vch, AFF2_GHOST ) )
            continue;

	if ( vch->in_room == room )
	{
	if ( vch != ch && !is_safe_spell(ch,vch,true) )
	{
	 level	= UMIN(level, (int)(sizeof(dam_each)/sizeof(dam_each[0]) - 1));
	 level	= UMAX(0, level);
	 dam		= number_range( dam_each[level] / 2, dam_each[level] * 2 );
	 if ( saves_spell( level, vch ) )
	   dam /= 2;
         act("Blood oozes from $N's ears.",ch,NULL,vch,TO_ROOM);
	 act("Blood oozes from $N's ears.",ch,NULL,vch,TO_CHAR);
	 damage( ch, vch, dam, gsn_mindblast, DAM_MENTAL );
	 found = true;
	 /* The psionic killed or moved by a blow (a reflection, a damage
	    shield): the blast and the rest of this end here, its room
	    gone (review, Dec 4, 2026). */
	 if ( gone_after_blow( ch, room ) )
	 {
	     /* A mobile's death released it: nothing of it is written. */
	     if ( !char_data_released( ch ) )
		 WAIT_STATE(ch,skill_table[gsn_mindblast].beats);
	     return;
	 }
        }
	 continue;
	}

	if ( vch->in_room->area == room->area )
	 send_to_char( "A wave of vertigo hits you, then slowly passes.\n\r", vch );
    }

    check_improve(ch,gsn_mindblast,true, 4);
    WAIT_STATE(ch,skill_table[gsn_mindblast].beats);

    if(!found)
	 send_to_char("Your mindblast didn't affect anyone.\n\r",ch);

    return;
}

/* psi */
void do_nightmare( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    AFFECT_DATA af;
    int dream;
    int chance;
    int level;

    one_argument( argument, arg );

    level = ch->level;

    if(!IS_NPC(ch))
    {
	 if(( chance = get_skill(ch,gsn_nightmare)) == 0 )
	 {
	  send_to_char("Do what?\n\r",ch);
	  return;
	 }

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to give nightmares to?\n\r", ch );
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

	 if( ch->mana < 20)
	 {
	   send_to_char("You don't have enough mana.\n\r",ch);
	   return;
	 }

	 if(is_safe_spell(ch,victim,false))
	 {
	   act("$N cannot be harmed by you.",ch,NULL,victim,TO_CHAR);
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

	 if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	 {
	   send_to_char("Kill stealing is not permitted.\n\r",ch);
	   return;
	 }

         if ( is_affected(victim, gsn_nightmare) )
         {
             act( "$N is already trapped in a nightmare.",
                  ch, NULL, victim, TO_CHAR );
             return;
         }

	 if( skill_roll_missed( ch, number_percent( ) > chance ) )
	 {
	   send_to_char("You lost your concentration.\n\r",ch);
	   ch->mana -= 5;
	   check_improve(ch,gsn_nightmare,false,4);
	   return;
	 }
    ch->mana -= 20;
    }
    else
    {

	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to give nightmares to?\n\r", ch );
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

    if ( is_affected(victim, gsn_nightmare) )
    {
        if ( !IS_NPC(ch) )
            act( "$N is already trapped in a nightmare.",
                 ch, NULL, victim, TO_CHAR );
        return;
    }

    if ( saves_spell(level, victim) )
    {
        send_to_char( "You failed.\n\r", ch );
        psionic_start_combat( ch, victim );
        check_improve( ch, gsn_nightmare, false, 4 );
        WAIT_STATE( ch, skill_table[gsn_nightmare].beats );
        return;
    }

    dream = number_range( level/2, level * 3 );
    if(dream > victim->mana)
	 dream = victim->mana;

    af.type      = gsn_nightmare;
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level/3);
    af.location  = APPLY_MANA;
    af.modifier  = (-1 * (dream));
    af.bitvector = 0;
    af.bitvector2= AFF2_NO_RECOVER;
    affect_to_char( victim, &af );

    if(!IS_NPC(ch) && IS_NPC(victim) )
    {
	af.location = APPLY_AC;
	af.modifier = (dice(level/2,3));
	affect_to_char( victim, &af);
    }

    send_to_char( "You scream as horrible visions enter your mind!\n\r",
			    victim );
    act("$n breaks out in a cold sweat.",victim,NULL,NULL,TO_ROOM);
    send_to_char( "Your victim is now seeing horrible visions.\n\r",ch);
    check_improve(ch,gsn_nightmare,true,4);
    WAIT_STATE( ch,skill_table[gsn_nightmare].beats);
    psionic_start_combat( ch, victim );

    return;
}

/* psi or cleric */
void spell_cure_nightmare( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    CHAR_DATA *victim = (CHAR_DATA *) vo;

	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

    if ( !is_affected( victim, skill_lookup("nightmare") ) )
    {
	   if (victim == ch)
		send_to_char("You don't have problems sleeping.\n\r",ch);
	   else
		act("$N doesn't appear to have any problems sleeping.",ch,
		    NULL,victim,TO_CHAR);
	   return;
    }

    if (check_dispel(level,victim,skill_lookup("nightmare")))
    {
	send_to_char("The horrifying visions are gone.\n\r",victim);
	act("$n is no longer afraid of $s shadow.",victim,NULL,NULL,TO_ROOM);
    }
    else
	send_to_char("Spell failed.\n\r",ch);

    return;


}

/* psi */
void do_astral_walk( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    bool trans_pet;
    int chance = 0;
    int psi_ward;

    one_argument( argument, arg );

    if ( !IS_NPC(ch) )
    {
        if ( (chance = get_skill(ch, gsn_astral_walk)) == 0 )
        {
            send_to_char( "Do what?\n\r", ch );
            return;
        }
    }
    else if ( IS_SET(ch->act, ACT_PET)
         ||   IS_SET(ch->affected_by, AFF_CHARM)
         ||   (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
        return;

    if ( arg[0] == '\0' )
    {
        send_to_char( "Whose mind do you want to walk toward?\n\r", ch );
        return;
    }

    /*
     * Portal and astral walk may leave a no-recall room but never enter
     * one; jail stops both. So the origin passes block_no_recall = false
     * (jail, death traps, private rooms and the rest still refuse, from
     * the helper's own list) and the destination passes true. Gate,
     * summon, teleport, shift and the rest keep no-recall on both sides.
     */
    /* The first mind by that name it could reach, at any level (owner,
       2026-10-04); a mobile's summon immunity no longer stops it. */
    victim = travel_target( ch, arg, ch->level, TRAVEL_ASTRAL );
    if ( victim == NULL )
    {
        send_to_char( "You cannot find a safe astral path to that target.\n\r", ch );
        return;
    }

    if ( !IS_NPC(ch) )
    {
        if ( ch->mana < 70 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= 5;
            check_improve( ch, gsn_astral_walk, false, 4 );
            return;
        }
        ch->mana -= 70;
    }

    /*
     * Homing in on a mind is a psionic act, so gate it on the target's mental
     * ward rather than the generic saving throw. saves_spell() is driven by
     * the target's saving throw, which is negative on most mobiles and pins
     * the roll at its 95 ceiling, so a mastered Astral Walk could not reach
     * the high-level targets it exists to reach. See the psionic ward model.
     */
    if ( IS_NPC(victim) )
    {
        psi_ward = psionic_ward_check( ch, victim );

        if ( psi_ward == PSI_WARD_BLOCKED )
        {
            act( "$N's mind is sealed against psionic intrusion; you cannot "
                 "fix on $M.", ch, NULL, victim, TO_CHAR );
            check_improve( ch, gsn_astral_walk, false, 4 );
            WAIT_STATE( ch, skill_table[gsn_astral_walk].beats );
            return;
        }

        if ( psi_ward == PSI_WARD_REDUCED )
        {
            send_to_char( "The target resists your astral pull.\n\r", ch );
            check_improve( ch, gsn_astral_walk, false, 4 );
            WAIT_STATE( ch, skill_table[gsn_astral_walk].beats );
            return;
        }
    }

    if (ch->pet != NULL && ch->in_room == ch->pet->in_room)
	trans_pet = true;
    else
	trans_pet = false;

    act("$n bows $s head, then shimmers and is gone.",ch,NULL,NULL,TO_ROOM);
    send_to_char("You feel disorientated.\n\r",ch);
    char_from_room(ch);
    char_to_room(ch,victim->in_room);

    act("There is a shimmering in the air, followed by the appearance of $n.",
	   ch, NULL,NULL,TO_ROOM);
    send_to_char("\n\r",ch);
    do_look(ch,"auto");

    if (trans_pet)
    {
	/* Out of its fight first, as GATE does (review, 2026-12-01). */
	stop_fighting( ch->pet, true );
	act("$n shimmers and is gone.",ch->pet,NULL,NULL,TO_ROOM);
	send_to_char("You feel disorientated for a moment.\n\r",ch->pet);
	char_from_room(ch->pet);
	char_to_room(ch->pet,victim->in_room);
	act("There is a shimmering in the air, followed by the appearance of $n.",
		ch->pet,NULL,NULL,TO_ROOM);
	do_look(ch->pet,"auto");
    }

    /*
     * Arriving stunned is deliberate balance, not an oversight: it denies the
     * caster a free opening turn and stops Astral Walk being used to jump a
     * player and act immediately. The stun is cleared by char_update(), i.e.
     * on the next tick. Do not soften this without also solving the
     * player-killing abuse it exists to prevent.
     */
    if ( !IS_IMMORTAL(ch) )
    {
        ch->position = POS_STUNNED;
        send_to_char( "The crossing leaves you stunned; you need a moment to "
                      "recover.\n\r", ch );
    }

    check_improve( ch, gsn_astral_walk, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_astral_walk].beats );
    return;
}

/*  psi  */
void do_telekinesis( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    bool found = false;
    bool too_heavy = false;
    bool unreachable = false;   /* a match TK never moves (no-locate) */
    OBJ_DATA *guarded = NULL;   /* a player's corpse its rule protects */
    const char *guarded_why = NULL;
    bool is_corpse;
    int chance;
    LIST_ITERATOR iter;

    one_argument( argument, arg );

    if ( IS_NPC(ch) )
        return;

    if ( ch->pcdata->on_quest )
    {
        send_to_char( "You must prove that you know the game. TK will not\n\r", ch );
        send_to_char( "function while you are on a Hero Quest.\n\r", ch );
        return;
    }

    if ( (chance = get_skill(ch, gsn_telekinesis)) == 0 )
    {
        send_to_char( "Do what?\n\r", ch );
        return;
    }

    if ( arg[0] == '\0' )
    {
        send_to_char( "You must specify an object.\n\r", ch );
        return;
    }

    if ( ch->mana < 50 )
    {
        send_to_char( "You don't have enough mana.\n\r", ch );
        return;
    }

    /*
     * Look before rolling (Alaric, 2026-10-23). The roll used to come
     * first, so a corpse that had rotted away, or gear TK may never
     * fetch, answered "You lost your concentration." exactly as a missed
     * roll does: he spent forty tries on a cloak that was not there to
     * be had. A refusal is not a miss -- it says why and costs nothing.
     */
    FOR_EACH_OBJECT( iter, obj )
    {
        if ( !is_full_name( arg, obj->name )
        ||   obj->carried_by != NULL
        ||   obj->in_obj != NULL
        ||   obj->in_room == NULL
        ||   !can_see_obj( ch, obj ) )
            continue;

        /* A player's corpse is fetched from anywhere but a jail (owner, 2026-11-13:
           a death in a no-recall Hyrule dungeon left the corpse out of
           TK's reach) -- by whoever GET would let take it, below, and
           never one holding something bound in Hyrule but by its owner. */
        is_corpse = obj->item_type == ITEM_CORPSE_PC;
        /* Anywhere but a jail (owner, the same day): what lies in a cell
           is the sentence's. */
        if ( is_corpse
        &&   ( IS_SET( obj->in_room->room_flags, ROOM_JAIL )
            || obj->in_room->vnum == ROOM_VNUM_JAIL ) )
        {
            unreachable = true;
            continue;
        }
        if ( is_corpse && hyrule_holds_bound( obj )
        &&   ( obj->owner == NULL || str_cmp( obj->owner, ch->name ) ) )
        {
            unreachable = true;
            continue;
        }

        /* Named and lying somewhere, but of a kind TK never moves. */
        /* Nothing else lying in Hyrule: a cave's gift is given as a copy,
           once a character (hyrule_claim), and TK lifted the cave's own
           Heart Container out from anywhere in the world (audit,
           2026-11-10). */
        if ( !is_corpse
        &&   ( IS_OBJ_STAT(obj, ITEM_NOLOCATE)
            || IS_SET(obj->extra_flags2, ITEM2_NO_TPORT)
            || IS_HYRULE_ROOM_VNUM( obj->in_room->vnum ) ) )
        {
            unreachable = true;
            continue;
        }

        /* A player's corpse is fetched only by whoever GET would let take
           it (loot_refusal): said so, not taken for a miss. */
        if ( obj->item_type == ITEM_CORPSE_PC && !can_loot(ch, obj) )
        {
            if ( guarded == NULL )
            {
                guarded = obj;
                guarded_why = loot_refusal( ch, obj );
            }
            continue;
        }

        /* Still being laid to rest: GET refuses it, and so does TK. */
        if ( is_corpse && corpse_registry_settling( obj ) )
        {
            if ( guarded == NULL )
            {
                guarded = obj;
                guarded_why = "$p is still being laid to rest; try again in a moment.";
            }
            continue;
        }

        if ( ( !is_corpse
            && ( obj->item_type == ITEM_TREASURE
              || obj->item_type == ITEM_MONEY
              || !CAN_WEAR(obj, ITEM_TAKE)
              || obj->level > ch->level
              || psionic_remote_room_blocked(ch, obj->in_room, true, true) ) )
        ||   !can_loot(ch, obj)
        ||   ( quest_token_bound( obj )
          &&   !IS_IMMORTAL(ch) && !quest_token_owned_by( obj, ch ) ) )
            continue;

        /*
         * The object is eligible; the only thing left is whether it can be
         * carried. Checked after the match, not before, so a match that is
         * merely too heavy can be reported as such. Keep searching in case
         * another copy exists that does fit.
         *
         * item weight and item count fixes - Rico 9/9/98
         */
        if ( obj->item_type != ITEM_CORPSE_PC )
        {
            if ( ch->carry_number + get_obj_number( obj ) > can_carry_n( ch )
            ||   query_carry_weight(ch) + get_obj_weight( obj ) > can_carry_w( ch ) )
            {
                too_heavy = true;
                continue;
            }
        }

        found = true;
        break;
    }

    if ( !found )
    {
        if ( too_heavy )
            act( "You find the $T, but you cannot carry it.", ch,
                NULL, arg, TO_CHAR );
        else if ( guarded != NULL && guarded_why != NULL )
            act( guarded_why, ch, guarded, NULL, TO_CHAR );
        else if ( unreachable )
            act( "Your mind slides off the $T: that is a thing TK cannot "
                 "fetch.  You will have to go and get it.", ch, NULL, arg, TO_CHAR );
        else
            act( "Your mind finds no $T lying anywhere it can reach.",
                ch, NULL, arg, TO_CHAR );
        return;
    }

    /*
     * The concentration roll used to be chance/2, which capped Telekinesis at
     * a 50% success rate even at 100% skill -- no other psionic power halves
     * its own skill, and mastery could never make this one reliable. Use the
     * learned percentage like every other power. A miss costs the effort,
     * not the full casting.
     */
    if ( skill_roll_missed( ch, number_percent() > chance ) && !IS_IMMORTAL(ch) )
    {
        send_to_char( "You reach for it and lose your concentration.\n\r", ch );
        ch->mana -= (dice(1,5) + 3);
        check_improve( ch, gsn_telekinesis, false, 4 );
        return;
    }

    snprintf( buf, sizeof buf, "%s has TK'd %s from room %d", ch->name,
              obj->name, obj->in_room->vnum );
    wizinfo( buf, staff_notice_level( ch, LEVEL_IMMORTAL ) );
    obj_from_room( obj );
    obj_to_char( obj, ch );

    ch->mana -= 50;
    act( "You concentrate and $T flies to your hand.", ch, NULL,
        obj->short_descr, TO_CHAR );
    act( "$n bows $s head and $T flies to $s hand.", ch, NULL,
        obj->short_descr, TO_ROOM );
    check_improve( ch, gsn_telekinesis, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_telekinesis].beats );
    return;
}


/*  psi  */
void do_confuse( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    AFFECT_DATA af;
    int chance = 0;
    int mana_cost;
    int psi_ward;

    one_argument(argument,arg);

    if ( !IS_NPC(ch) )
    {
        if ( (chance = get_skill(ch, gsn_confuse)) == 0 )
        {
            send_to_char( "Do what?\n\r", ch );
            return;
        }
    }
    else if ( IS_SET(ch->act, ACT_PET)
         ||   IS_SET(ch->affected_by, AFF_CHARM)
         ||   (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
        return;

    if ( arg[0] == '\0' && ch->fighting == NULL )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "Who do you want to confuse?\n\r", ch );
        return;
    }
    else if ( arg[0] == '\0' )
        victim = ch->fighting;
    else if ( (victim = get_char_room(ch, arg)) == NULL )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( victim == ch )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "You cannot confuse yourself.\n\r", ch );
        return;
    }

    if ( is_safe_spell(ch, victim, false) )
    {
        if ( !IS_NPC(ch) )
            act( "$N cannot be harmed by you.", ch, NULL, victim, TO_CHAR );
        return;
    }

    if ( IS_AFFECTED2(victim, AFF2_GHOST) || IS_AFFECTED2(ch, AFF2_GHOST) )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "Ghosts cannot be affected by this power.\n\r", ch );
        return;
    }

    if ( victim->fighting != NULL && !is_same_group(ch, victim->fighting) )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "Kill stealing is not permitted.\n\r", ch );
        return;
    }

    if ( is_affected(victim, gsn_confuse) )
    {
        act( "$N is already pretty confused.", ch, NULL, victim, TO_CHAR );
        return;
    }

    /* The treasure goblin cannot be dazed (goblin.c). */
    if ( treasure_goblin_refuses_daze( ch, victim ) )
        return;

    /* Nor Hyrule's guardians: confused they were stunned for hours of game
       time, threw nothing and barely fought back, so one CONFUSE made
       Ganon a free kill (simulation, 2026-11-18). Refused before the mana. */
    if ( IS_NPC(victim) && is_hyrule_guardian( victim ) )
    {
        if ( !IS_NPC(ch) )
            act( "$N's will is too vast to cloud.", ch, NULL, victim, TO_CHAR );
        return;
    }

    mana_cost = ch->level + 50;
    if ( !IS_NPC(ch) )
    {
        if ( ch->mana < mana_cost )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve( ch, gsn_confuse, false, 4 );
            return;
        }
        ch->mana -= mana_cost;
    }

    /*
     * Confuse is all-or-nothing, so a warded mind blocks it entirely while a
     * normal one cannot resist. See the psionic ward model above.
     */
    psi_ward = psionic_ward_check( ch, victim );

    if ( psi_ward == PSI_WARD_BLOCKED )
    {
        act( "$N's mind is sealed against psionic intrusion.",
             ch, NULL, victim, TO_CHAR );
        act( "You feel $n groping at your thoughts and shrug it off.",
             ch, NULL, victim, TO_VICT );
        psionic_start_combat( ch, victim );
        check_improve( ch, gsn_confuse, false, 4 );
        WAIT_STATE( ch, skill_table[gsn_confuse].beats );
        return;
    }

    if ( psi_ward == PSI_WARD_REDUCED )
    {
        act( "$N resists your attempt to cloud $S mind.",
             ch, NULL, victim, TO_CHAR );
        act( "You push $n's confusing presence out of your mind.",
             ch, NULL, victim, TO_VICT );
        psionic_start_combat( ch, victim );
        check_improve( ch, gsn_confuse, false, 4 );
        WAIT_STATE( ch, skill_table[gsn_confuse].beats );
        return;
    }

    /* No stun lands inside a bladestorm (abilities_hero.c). */
    if ( bladestorm_shrugs( ch, victim, "confusion" ) )
    {
        psionic_start_combat( ch, victim );
        WAIT_STATE( ch, skill_table[gsn_confuse].beats );
        return;
    }

    af.type       = gsn_confuse;
    af.level      = (sh_int)(ch->level);
    af.duration   = (sh_int)(4 + (ch->level >= 30) + (ch->level >= 40));
    af.modifier   = 0;
    af.location   = APPLY_NONE;
    af.bitvector  = 0;
    af.bitvector2 = AFF2_STUNNED;
    affect_to_char( victim, &af );
    act( "You feel very confused.", victim, NULL, NULL, TO_CHAR );
    act( "$n looks very confused.", victim, NULL, NULL, TO_NOTVICT );

    psionic_start_combat( ch, victim );
    check_improve( ch, gsn_confuse, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_confuse].beats );

    return;
}
/* psi */
void do_clairvoyance( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *was_in_room;
    CHAR_DATA *victim;
    int chance;

    one_argument(argument,arg);

    if(!IS_NPC(ch))
    {
	if ( (chance = get_skill(ch,gsn_clairvoyance)) == 0 )
	 {
	   send_to_char("Do what?\n\r",ch);
	   return;
	 }

	 if( arg[0] == '\0')
	 {
	   send_to_char( "Who do you want to snoop on?\n\r", ch );
	   return;
	 }

	 if ( ( victim = get_char_world( ch, arg ) ) == NULL
	    ||  psionic_remote_room_blocked(ch, victim->in_room, false, false) )
	 {
	   send_to_char( "They aren't here.\n\r", ch );
	   return;
	 }

         if( IS_IMMORTAL(victim) && !IS_NPC(victim) )
         {
           send_to_char( "Scrying Immortals is not a good idea.\n\r", ch );
           return;
         }

         if ( victim == ch )
         {
           send_to_char( "You get an image of yourself.\n\r", ch );
           return;
         }

	 if( ch->mana < 25)
	 {
	   send_to_char("You don't have enough mana.\n\r",ch);
	   return;
	 }

	 if ( skill_roll_missed( ch, number_percent( ) > chance ) )
	 {
	   send_to_char("All you can see is a fuzzy image.\n\r",ch);
	   check_improve(ch,gsn_clairvoyance,false,4);
	   ch->mana -= (dice(1,5) +3);
	   return;
	 }
	    ch->mana -= 25;
    }
    else
    {
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0')
	 {
	   send_to_char( "Who do you want to snoop on?\n\r", ch );
	   return;
	 }

	 if ( ( victim = get_char_world( ch, arg ) ) == NULL
	    ||  psionic_remote_room_blocked(ch, victim->in_room, false, false) )
	 {
	   send_to_char( "They aren't here.\n\r", ch );
	   return;
	 }
    }

    if( victim == ch)
	 {
	   send_to_char("You get an image of yourself.\n\r",ch);
	   return;
	 }

    act( "You concentrate, and an image of $N appears in your mind.", ch,
	   NULL, victim, TO_CHAR );
    send_to_char("\n\r",ch);

    was_in_room = ch->in_room;
    ch->in_room = victim->in_room;
    do_look( ch, "auto" );
    if( number_percent () > 50)
	 send_to_char("You feel as if someone is watching you.\n\r",victim);
    ch->in_room = was_in_room;
    check_improve(ch,gsn_clairvoyance,true,4);
    WAIT_STATE(ch,skill_table[gsn_clairvoyance].beats);
    return;

}

void do_pyrotechnics ( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;
    int dam;

    one_argument(argument, arg);

    if ( !IS_NPC(ch) )
    {
        if ( (chance = get_skill(ch, gsn_pyrotechnics)) == 0 )
        {
            send_to_char("Do what?\n\r", ch);
            return;
        }

        if ( arg[0] == '\0' && ch->fighting == NULL )
        {
            send_to_char("Who do you want to burn?\n\r", ch);
            return;
        }
        else if ( arg[0] == '\0' && ch->fighting != NULL )
            victim = ch->fighting;
        else if ( (victim = get_char_room(ch, arg)) == NULL )
        {
            send_to_char("They aren't here.\n\r", ch);
            return;
        }

        if ( victim == ch )
            return;

        if ( ch->mana < 20 )
        {
            send_to_char("You don't have enough mana.\n\r", ch);
            return;
        }

        if ( is_safe_spell(ch, victim, false) )
        {
            act("$N cannot be harmed by you.", ch, NULL, victim, TO_CHAR);
            return;
        }

        if ( IS_AFFECTED2(victim, AFF2_GHOST) )
        {
            act("Your attack passes right thru $N!", ch, NULL, victim, TO_CHAR);
            act("$n's attack passes right thru $N!", ch, NULL, victim, TO_ROOM);
            return;
        }

        if ( IS_AFFECTED2(ch, AFF2_GHOST) )
        {
            send_to_char("You cannot attack while in this form.\n\r", ch);
            return;
        }

        if ( victim->fighting != NULL
        &&   !is_same_group(ch, victim->fighting) )
        {
            send_to_char("Kill stealing is not permitted.\n\r", ch);
            return;
        }

        /*
         * A failed cast pays its wait before it rolls, in do_cast.
         * This used to return free, so a miss could be retried on
         * the next keystroke -- which is what made pyrotechnics feel
         * faster than the fireball it is priced against.
         */
        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char("You lost your concentration.\n\r", ch);
            check_improve(ch, gsn_pyrotechnics, false, 4);
            ch->mana -= (dice(1, 5) + 3);
            WAIT_STATE(ch, skill_table[gsn_pyrotechnics].beats);
            return;
        }

        ch->mana -= 20;
    }
    else
    {
        if ( IS_SET(ch->act, ACT_PET) || IS_SET(ch->affected_by, AFF_CHARM) ||
             (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;

        if ( arg[0] == '\0' && ch->fighting == NULL )
            return;
        else if ( arg[0] == '\0' && ch->fighting != NULL )
            victim = ch->fighting;
        else if ( (victim = get_char_room(ch, arg)) == NULL )
            return;

        if ( victim == ch )
            return;
    }

    if ( victim->fighting != NULL && !is_same_group(ch, victim->fighting) )
    {
        send_to_char("Kill stealing is not permitted.\n\r", ch);
        return;
    }

    act("You focus your mind and unleash a torrent of psionic fire at $N!", ch, NULL, victim, TO_CHAR);
    act("$n's eyes blaze white as a column of psionic fire erupts around $N!", ch, NULL, victim, TO_ROOM);
    act("$n's mind ignites the air around you in searing psionic flame!", ch, NULL, victim, TO_VICT);

    /*
     * Fireball's damage, from fireball's table.  It used to roll
     * hp/14 .. hp/7 off the caster's current hit points, which made
     * it about three times its level-scaled peers at level 50 and
     * grew without bound with every remort.  The heated gear is what
     * it adds over a fireball, and what the extra mana pays for.
     */
    dam = fireball_damage_roll( ch->level );
    if ( saves_spell(ch->level, victim) )
        dam /= 2;

    try_heat_gear(ch, victim);
    damage(ch, victim, dam, gsn_pyrotechnics, DAM_FIRE);
    check_improve(ch, gsn_pyrotechnics, true, 4);
    WAIT_STATE(ch, skill_table[gsn_pyrotechnics].beats);
    return;

}


void do_ego_whip( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    AFFECT_DATA af;
    int what_affect;
    int chance;
    int level;
    int dam;
    bool resisted;

    one_argument(argument,arg);

    if(!IS_NPC(ch))
    {
	 if ( (chance = get_skill(ch,gsn_ego_whip)) == 0 )
	 {
	  send_to_char("Do what?\n\r",ch);
	  return;
	 }

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Whose mind do you wish to warp?\n\r", ch );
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

	 if( ch->mana < 20)
	 {
	   send_to_char("You don't have enough mana.\n\r",ch);
	   return;
	 }

	 if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	 {
	   send_to_char("Kill stealing is not permitted.\n\r",ch);
	   return;
	 }

	 if(is_safe_spell(ch,victim,false))
	 {
	   act("$N cannot be harmed by you.",ch,NULL,victim,TO_CHAR);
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


	 if ( skill_roll_missed( ch, number_percent( ) > chance ) )
	 {
	  send_to_char("You lost your concentration.\n\r",ch);
	  ch->mana -= (dice(1,5) + 3);
	  check_improve(ch,gsn_ego_whip,false,4);
	  return;
	 }

	ch->mana -= 20;
    }
    else
    {
    if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	(IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Whose mind do you wish to warp?\n\r", ch );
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

    level = ch->level;
    dam = dice(level/2, 4) + level/2;
    resisted = saves_spell( level, victim );

    if ( !resisted && !is_affected( victim, gsn_ego_whip ) )
    {
	af.type      = gsn_ego_whip;
	af.level	   = (sh_int)(level);
	af.duration  = (sh_int)(dice(4,5));
	af.bitvector  = 0;
	af.bitvector2 = 0;
	what_affect  = dice(1,4);
	switch (what_affect)
	 {
	  case 1:
	    af.location = APPLY_STR;
	    af.modifier = -1*(2 + (level >= 15) + (level >= 25) + (level >= 35));
	    send_to_char("You feel like such a weakling.\n\r",victim);
	    affect_to_char( victim, &af );
	  break;
	  case 2:
	    af.location  = APPLY_INT;
	    af.modifier  = -1*(2 + (level >= 15) + (level >= 25) + (level >= 35));
	    send_to_char("Everyone seems so much smarter than you.\n\r",victim);
	    affect_to_char( victim, &af );
	  break;
	  case 3:
	    af.location  = APPLY_WIS;
	    af.modifier  = -1*(2 + (level >= 15) + (level >= 25) + (level >= 35));
	    send_to_char("You feel like you do the stupidest things sometimes.\n\r",
				  victim);
	    affect_to_char( victim, &af );
	  break;
	  case 4:
	    af.location  = APPLY_DEX;
	    af.modifier  = -1*(2 + (level >= 15) + (level >= 25) + (level >= 35));
	    send_to_char("You sure feel like a klutz.\n\r",victim);
	    affect_to_char( victim, &af );
	  break;
	 }
    }

    if ( resisted )
	 dam /= 2;
    damage( ch, victim, dam, gsn_ego_whip, DAM_MENTAL );
    check_improve(ch,gsn_ego_whip,true,4);
    WAIT_STATE(ch,skill_table[gsn_ego_whip].beats);
    return;
}

void do_psionic_armor( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    AFFECT_DATA af;
    int chance = 0;
    int level;

    one_argument(argument,arg);
    level = ch->level;

    if ( IS_NPC(ch) )
    {
        if ( IS_SET(ch->act, ACT_PET)
        ||   IS_SET(ch->affected_by, AFF_CHARM)
        ||   (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;
    }
    else
    {
        if ( (chance = get_skill(ch, gsn_psionic_armor)) == 0 )
        {
            send_to_char( "Do what?\n\r", ch );
            return;
        }
    }

    if ( arg[0] == '\0' )
        victim = ch;
    else if ( (victim = get_char_room(ch, arg)) == NULL )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( psionic_defense_active(victim) )
    {
        if ( victim == ch )
            send_to_char( "You are already protected.\n\r", ch );
        else
            act( "$N is already protected.", ch, NULL, victim, TO_CHAR );
        return;
    }

    if ( !IS_NPC(ch) )
    {
        if ( ch->mana < 20 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve( ch, gsn_psionic_armor, false, 4 );
            return;
        }
        ch->mana -= 20;
    }

    af.type      = gsn_psionic_armor;
    af.level	  = (sh_int)(level);
    af.duration  = (sh_int)(level/2);
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    send_to_char( "You feel mentally defensive.\n\r", victim );

    check_improve( ch, gsn_psionic_armor, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_psionic_armor].beats );
    return;
}

void do_psychic_shield( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *gch;
    AFFECT_DATA af;
    int chance = 0;
    int level;
    int recipients = 0;

    UNUSED_PARAM(argument);
    level = ch->level;

    if ( IS_NPC(ch) )
    {
        if ( IS_SET(ch->act, ACT_PET)
        ||   IS_SET(ch->affected_by, AFF_CHARM)
        ||   (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;
    }
    else if ( (chance = get_skill(ch, gsn_psychic_shield)) == 0 )
    {
        send_to_char( "Do what?\n\r", ch );
        return;
    }

    if ( ch->in_room == NULL )
        return;

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
        if ( is_same_group(gch, ch) && !psionic_defense_active(gch) )
            recipients++;

    if ( recipients == 0 )
    {
        send_to_char( "Everyone in your group is already protected.\n\r", ch );
        return;
    }

    if ( !IS_NPC(ch) )
    {
        if ( ch->mana < 50 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve( ch, gsn_psychic_shield, false, 4 );
            return;
        }
        ch->mana -= 50;
    }

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
        if ( !is_same_group(gch, ch) || psionic_defense_active(gch) )
            continue;

        af.type       = gsn_psychic_shield;
        af.level      = (sh_int)(level);
        af.duration   = (sh_int)(level/2);
        af.location   = APPLY_NONE;
        af.modifier   = 0;
        af.bitvector  = 0;
        af.bitvector2 = 0;
        affect_to_char( gch, &af );
        send_to_char( "You feel a barrier surround your mind.\n\r", gch );
    }
    send_to_char( "You raise a psychic shield around your group.\n\r", ch );
    check_improve( ch, gsn_psychic_shield, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_psychic_shield].beats );
    return;
}

void do_mindbar( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    AFFECT_DATA af;
    int chance = 0;
    int level;

    one_argument(argument,arg);
    level = ch->level;

    if ( IS_NPC(ch) )
    {
        if ( IS_SET(ch->act, ACT_PET)
        ||   IS_SET(ch->affected_by, AFF_CHARM)
        ||   (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;
    }
    else if ( (chance = get_skill(ch, gsn_mindbar)) == 0 )
    {
        send_to_char( "Do what?\n\r", ch );
        return;
    }

    if ( arg[0] != '\0' )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "You can only use this on yourself.\n\r", ch );
        return;
    }

    if ( psionic_defense_active(ch) )
    {
        send_to_char( "You are already protected.\n\r", ch );
        return;
    }

    if ( !IS_NPC(ch) )
    {
        if ( ch->mana < 50 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve( ch, gsn_mindbar, false, 4 );
            return;
        }
        ch->mana -= 50;
    }

    af.type      = gsn_mindbar;
    af.level	  = (sh_int)(level);
    af.duration  = (sh_int)(number_fuzzy( level / 6 ));
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( ch, &af );
    send_to_char( "A mental fortress protects your mind.\n\r", ch );

    check_improve( ch, gsn_mindbar, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_mindbar].beats );
    return;
}


void do_torment( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;
    int level;
    int dam;

    one_argument(argument,arg);

    if(!IS_NPC(ch))
    {
	 if ( (chance = get_skill(ch,gsn_torment)) == 0 )
	 {
	  send_to_char("Do what?\n\r",ch);
	  return;
	 }

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to inflict pain on?\n\r", ch );
	  return;
	 }
	 else if(arg[0] == '\0' && ch->fighting != NULL)
	   victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if(victim == ch)
	    return;

	 if( ch->mana < 20)
	 {
	   send_to_char("You don't have enough mana.\n\r",ch);
	   return;
	 }

	 if ( is_safe_spell(ch, victim,false ) )
	 {
	   act("$N cannot be harmed by you.",ch,NULL,victim,TO_CHAR);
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

	 if ( victim->fighting != NULL && !is_same_group(ch,victim->fighting))
	 {
	   send_to_char("Kill stealing is not permitted.\n\r",ch);
	   return;
	 }

	 if ( skill_roll_missed( ch, number_percent( ) > chance ) )
	 {
	  send_to_char("You lost your concentration.\n\r",ch);
	  ch->mana -= (dice(1,5) + 3);
	  check_improve(ch,gsn_torment,false,4);
	  return;
	 }

	ch->mana -= 20;
    }
    else
    {
	if( IS_SET(ch->act,ACT_PET) || IS_SET(ch->affected_by,AFF_CHARM) ||
	    (IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ))
		 return;

	 if( arg[0] == '\0' && ch->fighting == NULL)
	 {
	  send_to_char( "Who do you want to inflict pain on?\n\r", ch );
	  return;
	 }
	 else if(arg[0] == '\0' && ch->fighting != NULL)
	   victim = ch->fighting;
	 else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	 {
	  send_to_char( "They aren't here.\n\r", ch );
	  return;
	 }

	 if(victim == ch)
	   return;
    }

    level = ch->level;

	act( "$N convulses in pain.", ch,
		 NULL, victim, TO_CHAR );
	act( "Your muscles contort and you scream out in agony!", ch,
		 NULL, victim, TO_VICT );
	act( "$N screams in agony!", ch,
		 NULL, victim, TO_NOTVICT );

    dam = number_range( level/2, level * 3 );
    if ( saves_spell( level, victim ) )
	 dam /= 2;
    damage( ch, victim, dam, gsn_torment, DAM_MENTAL );
    check_improve(ch,gsn_torment,true,4);
    WAIT_STATE(ch,skill_table[gsn_torment].beats);
    return;
}


/* psi */
void do_transfusion( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim = NULL;
    int chance = 0;

    one_argument(argument, arg);

    if ( IS_NPC(ch) )
    {
        if ( IS_SET(ch->act, ACT_PET)
        ||   IS_SET(ch->affected_by, AFF_CHARM)
        ||   (IS_SWITCHED(ch) && !IS_IMMORTAL(ch)) )
            return;
    }
    else
    {
        if ( (chance = get_skill(ch, gsn_transfusion)) == 0 )
        {
            send_to_char( "Do what?\n\r", ch );
            return;
        }
    }

    if ( arg[0] == '\0' )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "Who do you wish to give energy to?\n\r", ch );
        return;
    }

    if ( (victim = get_char_room(ch, arg)) == NULL )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( victim == ch )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "You cannot transfuse energy into yourself.\n\r", ch );
        return;
    }

    if ( victim->hit >= victim->max_hit )
    {
        if ( !IS_NPC(ch) )
            act( "$N is already at full health.", ch, NULL, victim, TO_CHAR );
        return;
    }

    if ( ch->hit <= 50 )
    {
        if ( !IS_NPC(ch) )
            send_to_char( "You need more than 50 hit points to transfuse safely.\n\r", ch );
        return;
    }

    if ( !IS_NPC(ch) )
    {
        if ( ch->mana < 20 )
        {
            send_to_char( "You don't have enough mana.\n\r", ch );
            return;
        }

        if ( skill_roll_missed( ch, number_percent() > chance ) )
        {
            send_to_char( "You lost your concentration.\n\r", ch );
            ch->mana -= (dice(1,5) + 3);
            check_improve( ch, gsn_transfusion, false, 4 );
            return;
        }
        ch->mana -= 20;
    }

    send_to_char( "You feel weary as energy leaves your body.\n\r", ch );
    send_to_char( "Some of your wounds disappear.\n\r", victim );
    act( "A strange aura envelopes $N and $n.", ch, NULL, victim,
	  TO_NOTVICT );

    ch->hit -= 50;
    victim->hit = UMIN( victim->hit + 50, victim->max_hit);
    update_pos( victim );
    check_improve( ch, gsn_transfusion, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_transfusion].beats );
    return;

}

/* psi */
void do_shift( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int chance;

    one_argument( argument, arg );

    if ( IS_NPC(ch) )
        return;

    if ( (chance = get_skill(ch, gsn_shift)) == 0 )
    {
        send_to_char( "Do what?\n\r", ch );
        return;
    }

    if ( arg[0] == '\0' )
    {
        send_to_char( "Who do you want to shift?\n\r", ch );
        return;
    }

    /* A sentence holds caster and target alike, before any mana, stun or
       rift (jail.c). The room tests below ask the cell's flags, and a
       cell without them let the cost and the success line through while
       char_to_room kept the prisoner where they were (review,
       2026-11-12). */
    if ( jail_refuses( ch ) )
        return;

    victim = get_char_world( ch, arg );
    if ( victim != NULL && victim != ch && is_jailed( victim ) )
    {
        act( "$N is serving a jail sentence. Nothing takes $M out of the cell "
             "but $S release.", ch, NULL, victim, TO_CHAR );
        return;
    }
    if ( victim == NULL
    ||   victim == ch
    ||   IS_IMMORTAL(victim)
    ||   (victim != NULL && victim->in_room == ch->in_room)
    ||   victim->fighting != NULL
    ||   ch->fighting != NULL
    ||   (IS_NPC(victim) && IS_SET(victim->act,ACT_AGGRESSIVE))
    ||   psionic_remote_room_blocked(ch, ch->in_room, false, true)
    /* The target's room: one the caster can see into, never safe or
       no-recall -- the rift pulls them out of it. */
    ||   psionic_remote_room_blocked(ch, victim->in_room, true, false)
    ||   IS_SET(victim->in_room->room_flags, ROOM_NO_RECALL)
    /* And what really happens: the target is carried into the caster's
       room. It asked travel_spell_refuses( caster, target's room ), which
       is astral walk's question, so anybody was pulled into a guild's
       hall whose guard would never let them walk in (review,
       2026-11-12). Asked of the target, as summon and teleport ask it,
       with a mobile kept out of a no-mob room as wandering keeps it. */
    ||   travel_spell_refuses(victim, ch->in_room)
    ||   (IS_NPC(victim) && IS_SET(ch->in_room->room_flags, ROOM_NO_MOB))
    ||   IS_SET(ch->in_room->room_flags, ROOM_TELEPORT)
    ||   IS_SET(ch->in_room->room_flags, ROOM_RIVER)
    ||   IS_SET(ch->in_room->room_flags, ROOM_ARENA)
    ||   IS_SET(victim->in_room->room_flags, ROOM_NEWBIES_ONLY)
    ||   (IS_NPC(victim) && IS_SET(victim->imm_flags,IMM_SUMMON))
    ||   (!IS_NPC(victim) && IS_SET(victim->act,PLR_NOSUMMON) ) )
    {
        send_to_char( "You cannot form a safe spatial path to that target.\n\r", ch );
        return;
    }

    if ( ch->mana < 70 )
    {
        send_to_char( "You don't have enough mana.\n\r", ch );
        return;
    }

    if ( skill_roll_missed( ch, number_percent() > chance ) )
    {
        send_to_char( "You lost your concentration.\n\r", ch );
        ch->mana -= (dice(1,5) + 3);
        check_improve( ch, gsn_shift, false, 4 );
        return;
    }
    ch->mana -= 70;

    if ( IS_NPC(victim) && saves_spell(ch->level, victim) )
    {
        send_to_char( "The target resists your spatial pull.\n\r", ch );
        check_improve( ch, gsn_shift, false, 4 );
        WAIT_STATE( ch, skill_table[gsn_shift].beats );
        return;
    }
    snprintf(buf, sizeof buf,"%s has shifted %s to room %d",ch->name,
	(IS_NPC(victim) ? victim->short_descr : victim->name), ch->in_room->vnum);
    wizinfo(buf,LEVEL_IMMORTAL);
    act( "$n is pulled into a spatial rift.", victim, NULL, NULL, TO_ROOM );
    char_from_room( victim );
    char_to_room( victim, ch->in_room );
    act( "A spatial rift opens up and $n falls out. The rift closes.", victim,
		NULL, NULL, TO_ROOM );
    act( "You have been pulled into a spatial rift by $n.", ch,
	   NULL, victim, TO_VICT );
    send_to_char("\n\r",victim);
    do_look( victim, "auto" );

    /*
     * Same deliberate anti-abuse stun as Astral Walk: pulling a target to you
     * must not also hand you the first move. Cleared on the next tick by
     * char_update().
     */
    if ( !IS_IMMORTAL(ch) )
    {
        ch->position = POS_STUNNED;
        send_to_char( "Opening the rift leaves you stunned; you need a moment "
                      "to recover.\n\r", ch );
    }

    if ( IS_NPC(victim) )
        victim->timer = 400;
    check_improve( ch, gsn_shift, true, 4 );
    WAIT_STATE( ch, skill_table[gsn_shift].beats );
    return;

}

void spell_major_globe( int sn, int level, CHAR_DATA *ch, void *vo )
{
    AFFECT_DATA af;
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    /* is_affected, by spell. IS_AFFECTED read the skill number (87) as
       affect bits -- blind, invisible, detect evil, detect magic and
       berserk -- so a recast stacked another -80-level AC for ever, and
       a necro under detect magic was told they were already globed. */
    /* HELP: a globe "cannot be combined with any of the others". Each of
       them refused a globe already standing, but the globe refused only a
       shroud -- cast last, it stacked on armor, shield and stone skin. */
    if ( is_affected(victim, skill_lookup("shroud"))
    ||   is_affected(victim, skill_lookup("armor"))
    ||   is_affected(victim, skill_lookup("shield"))
    ||   is_affected(victim, skill_lookup("stone skin")) )
    {
      send_to_char("A globe will not form around other protective magic.\n\r",ch);
      return;
    }

    if ( is_affected(victim, sn) )
    {
  if (victim == ch)
  send_to_char("You are already in a protective globe.\n\r",ch);
  else
    act("$N is already in protective globe.",ch,NULL,victim,TO_CHAR);
  return;
    }

/*
    if(is_affected(ch, skill_lookup("armor") )
    || is_affected(ch, skill_lookup("shield") )
    || is_affected(ch, skill_lookup("shroud") )
    || is_affected(ch, skill_lookup("stone skin") ) )
    {
      send_to_char("You can't combine this with other protective spells.\n\r",ch);
      return;
    }
*/
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = 24;
    af.modifier  = -80 - ch->level;
    af.location  = APPLY_AC;
    af.bitvector = 0;
    af.bitvector2= 0;
    affect_to_char( victim, &af );
    send_to_char("A misty globe surrounds you.\n\r",victim);
    act("A misty globe surrounds $n.",victim,NULL,NULL,TO_ROOM);
    return;
}

void spell_earth_travel( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    CHAR_DATA *victim = NULL;
    ROOM_INDEX_DATA *to = NULL;
    bool travel_pet;
    char buf[MAX_STRING_LENGTH];
    char place[96];

    /* A character, or an area's entrance (travel_destination). */
    if ( (!IS_NPC(ch) && ch->pcdata->mounted)
    ||   ( to = travel_destination( ch, target_name, level, TRAVEL_GATE,
                                    &victim, place, sizeof(place) ) ) == NULL )
    {
	send_to_char( "You failed.\n\r", ch );
	   return;
    }

    /* The pet comes too, as through a gate (code review, 2026-12-01). */
    travel_pet = ( ch->pet != NULL && ch->in_room == ch->pet->in_room );

    act("$n crosses $s arms and eerily sinks into the earth.",ch,NULL,NULL,TO_ROOM);
    send_to_char("You sink into the earth.\n\r",ch);
    char_from_room(ch);
    char_to_room(ch,to);

    act("$n hauntingly rises out of the earth, dust settling at $s feet.",ch,
       NULL,NULL,TO_ROOM);
    do_look(ch,"auto");

    if ( travel_pet )
    {
	/* Out of its fight first, both sides, as GATE and RECALL do (review,
	   2026-12-01): it arrived still fighting whoever it left behind. */
	stop_fighting( ch->pet, true );
	act("$n sinks into the earth.",ch->pet,NULL,NULL,TO_ROOM);
	send_to_char("You sink into the earth.\n\r",ch->pet);
	char_from_room(ch->pet);
	char_to_room(ch->pet,to);
	act("$n rises out of the earth.",ch->pet,NULL,NULL,TO_ROOM);
	do_look(ch->pet,"auto");
    }

    snprintf(buf, sizeof buf,"%s traveled to %s via the earth. [Room: %d]",
	 (ch->short_descr == NULL ? ch->name : ch->short_descr),
	 victim == NULL ? place
	 : (victim->short_descr == NULL ? victim->name : victim->short_descr),
	  to->vnum);

    if (IS_SET(ch->act, PLR_WIZINVIS) )
      wizinfo(buf, ch->invis_level);
    else
      wizinfo(buf, LEVEL_IMMORTAL);
}


void spell_remove_align( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
  OBJ_DATA *obj = (OBJ_DATA *) vo;

    if(number_percent () > level + 40)
    {
	act("$p begins to vibrate radically, then explodes!",ch,obj,NULL,TO_CHAR);
	act("$p begins to vibrate radically, then explodes!",ch,obj,NULL,TO_ROOM);
	extract_obj(obj);
	return;
    }

    if(IS_SET(obj->extra_flags, ITEM_ANTI_GOOD) )
       REMOVE_BIT(obj->extra_flags, ITEM_ANTI_GOOD);
    if(IS_SET(obj->extra_flags, ITEM_ANTI_EVIL) )
       REMOVE_BIT(obj->extra_flags, ITEM_ANTI_EVIL);
    if(IS_SET(obj->extra_flags, ITEM_ANTI_NEUTRAL) )
       REMOVE_BIT(obj->extra_flags, ITEM_ANTI_NEUTRAL);

    act("$p vibrates radically, then becomes still.",ch,obj,NULL,TO_CHAR);
    act("$p vibrates radically, then becomes still.",ch,obj,NULL,TO_ROOM);
    return;

}
/* psi
void do_danger_sense( CHAR_DATA *ch, char *argument )
{

}
*/

/*
*/

void spell_skeletal_hands( int sn, int level, CHAR_DATA *ch, void *vo )
{
   CHAR_DATA *victim = (CHAR_DATA *) vo;
   int hands, count, dam;
   ROOM_INDEX_DATA *room = ch->in_room;

   hands = 1 + ( level >= 20 ) + ( level >= 30 )
	     + ( level >= 45 ) + ( level >= 55 );

   if( hands == 1)
     act("A pair of moldy hands rise up out of the ground and claw $N.",ch,
	 NULL,victim,TO_ROOM);
   else
     act("Moldy hands rise up out of the ground and claw $N.",ch,
	 NULL,victim,TO_ROOM);

   send_to_char("You summon aid from the netherworld.\n\r",ch);


   for( count = 0; count < hands; count++)
   {
     dam  = dice(4, ch->level/3);
     if ( saves_spell( level, victim ) )
	 dam /= 2;
     damage( ch, victim, dam, sn, DAM_NEGATIVE );
     if ( gone_after_blow( victim, room ) || gone_after_blow( ch, room ) )
         return;  /* victim was killed */
   }

   return;
}

void spell_tentacles( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
   CHAR_DATA *vch;
   CHAR_DATA *vch_next;
   int tentacle, count, dam;
   ROOM_INDEX_DATA *room = ch->in_room;

   send_to_char("You call forth the power of the earth!\n\r",ch);

    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
      vch_next = vch->next_in_room;

      if ( !is_safe_spell(ch,vch,true) )
      {
	  act("Black tentacles rip out of the ground, flailing $n.",vch,
		NULL,NULL,TO_ROOM);

	  tentacle = dice(2,4) + 1;

	  for( count = 0; count < tentacle; count++)
	  {
	    dam  = dice(15, 10);
	    damage( ch, vch, dam, sn, DAM_SLASH );
	    if ( gone_after_blow( ch, room ) )
		return;  /* the caster fell */
	    if ( gone_after_blow( vch, room ) )
		break;  /* vch was killed */
	  }
      }
    }

    return;
}


void spell_vampiric_touch( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int dam;

    if ( saves_spell( level, victim ) )
    {
    act("You see a cold mist rise off of $N's hand as it barely misses you.",
	ch, NULL,victim,TO_VICT);
	return;
    }

    dam		 = dice(5, ch->level/3);

    act("$n's hand touches you, devouring your life force.",ch,
       NULL,victim,TO_VICT);
    act("You touch $N and devour $s life force.",ch,
       NULL,victim,TO_CHAR);
    /* The caster drinks half of what the touch really takes, measured
       where hit points come off (damage_drain_next): nothing from a target
       immune to negative energy, invulnerable, or the dummy; less from one
       resistant or sanctified; never more than the victim had. It healed
       from the rolled number before the blow (review, 2026-11-04). */
    damage_drain_next( 2 );
    damage( ch, victim, dam, sn, DAM_NEGATIVE );

    return;

}

/*
 * BREW, CONCOCT and SCRIBE (2026-10-25: rebuilt around one recipe table).
 *
 * They were three long if-chains, one block per recipe, and every
 * product's name and spells were written out by hand in each. They are
 * one table now, read by one matcher, and they share their rules:
 *
 *  - Every refusal comes before the roll and costs nothing: a missing or
 *    wrong ingredient, a combination that makes nothing, an herb no brew
 *    is known for (it used to be consumed for a tea with no spells).
 *  - Each attempt that reaches the roll pays the skill's lag first, so
 *    potions cannot be made as fast as the line can be typed mid-fight.
 *  - The product is made at the crafter's level and is that level: a
 *    level 3 cannot quaff a level 51 heal potion somebody handed down.
 *  - Staff are told of a remove-align or Farslay scroll only when one is
 *    really made, not on every attempt.
 *  - A missed roll teaches something, for all three.
 *
 * A recipe's identity, for A Varied Recipe Book, is its method and its
 * signature spell: the one that tells it from the rest.
 */

#define CRAFT_BREW      1
#define CRAFT_CONCOCT   2
#define CRAFT_SCRIBE    3

#define CRAFT_HALF_LEVEL    (A)   /* foxglove: cast at 1 + level/2 */
#define CRAFT_RISKY         (B)   /* belladonna: one in four goes bad */
#define CRAFT_TELL_STAFF    (C)   /* staff hear when one is made */
#define CRAFT_FARSLAY       (D)   /* the black scroll's own achievement */

#define OBJ_VNUM_CRAFTED_TEA     74
#define OBJ_VNUM_CRAFTED_POTION  75
#define OBJ_VNUM_CRAFTED_SCROLL  90

typedef struct craft_recipe
{
    int          method;
    int          parts[3];       /* ingredient vnums; 0 for none */
    const char * spells[3];      /* NULL for none */
    const char * colour;         /* names the product */
    const char * signature;      /* the spell that identifies it */
    long         flags;
} CRAFT_RECIPE;

static const CRAFT_RECIPE craft_recipes[] =
{
    /* BREW: one herb, a container of tea. */
    { CRAFT_BREW, { 34, 0, 0 }, { "cure light", "refresh", NULL }, "blue", "refresh", 0 },
    { CRAFT_BREW, { 35, 0, 0 }, { "cure light", "cure blindness", NULL }, "white", "cure blindness", 0 },
    { CRAFT_BREW, { 36, 0, 0 }, { "cure light", "cure light", NULL }, "pink", "cure light", CRAFT_RISKY },
    { CRAFT_BREW, { 37, 0, 0 }, { "cure light", "infravision", NULL }, "bloodstone", "infravision", 0 },
    { CRAFT_BREW, { 38, 0, 0 }, { "cure light", "haste", NULL }, "ruby", "haste", CRAFT_HALF_LEVEL },
    { CRAFT_BREW, { 39, 0, 0 }, { "cure light", NULL, NULL }, "plain", "cure light", 0 },
    /* Clove's second spell was detect poison, which wants an object: a
       quaffed tea has none, so it answered "You can't do that." */
    { CRAFT_BREW, { 40, 0, 0 }, { "cure light", "detect invis", NULL }, "off-white", "detect invis", 0 },
    { CRAFT_BREW, { 41, 0, 0 }, { "cure serious", "cure disease", "cure nightmare" }, "diamond", "cure nightmare", 0 },
    { CRAFT_BREW, { 42, 0, 0 }, { "cure critical", "cure nightmare", NULL }, "sapphire", "cure critical", 0 },
    { CRAFT_BREW, { 43, 0, 0 }, { "cure serious", NULL, NULL }, "green", "cure serious", 0 },
    { CRAFT_BREW, { 44, 0, 0 }, { "cure light", "protection evil", NULL }, "golden", "protection evil", 0 },
    { CRAFT_BREW, { 45, 0, 0 }, { "cure light", "cure serious", NULL }, "silver", "cure serious", 0 },
    { CRAFT_BREW, { 46, 0, 0 }, { "cure light", "cure critical", "cure critical" }, "onyx", "cure critical", 0 },
    { CRAFT_BREW, { 47, 0, 0 }, { "cure serious", "cure disease", NULL }, "lavender", "cure disease", 0 },
    { CRAFT_BREW, { 48, 0, 0 }, { "cure light", "giant strength", NULL }, "purple", "giant strength", 0 },
    { CRAFT_BREW, { 49, 0, 0 }, { "cure light", "calm", NULL }, "hazel", "calm", 0 },
    { CRAFT_BREW, { 50, 0, 0 }, { "cure light", NULL, NULL }, "pale green", "cure light", 0 },
    { CRAFT_BREW, { 51, 0, 0 }, { "cure critical", "heal", NULL }, "sky blue", "heal", 0 },
    { CRAFT_BREW, { 52, 0, 0 }, { "cure light", "cure poison", NULL }, "sea green", "cure poison", 0 },
    { CRAFT_BREW, { 53, 0, 0 }, { "cure light", "refresh", "restore mana" }, "rainbow", "restore mana", 0 },

    /* CONCOCT: two components, a potion. */
    { CRAFT_CONCOCT, { 60, 64, 0 }, { "fire shield", NULL, NULL }, "flaming red", "fire shield", 0 },
    { CRAFT_CONCOCT, { 63, 66, 0 }, { "cancellation", "heal", "restore mana" }, "colorless", "cancellation", 0 },
    { CRAFT_CONCOCT, { 61, 73, 0 }, { "restore mana", "restore mana", "restore mana" }, "pinkish", "restore mana", 0 },
    { CRAFT_CONCOCT, { 55, 59, 0 }, { "sanctuary", "heal", NULL }, "white", "sanctuary", 0 },
    { CRAFT_CONCOCT, { 62, 56, 0 }, { "heal", "pass door", NULL }, "clear", "pass door", 0 },
    { CRAFT_CONCOCT, { 54, 69, 0 }, { "heal", "heal", NULL }, "yellowish", "heal", 0 },
    { CRAFT_CONCOCT, { 67, 65, 0 }, { "heal", "heal", "sanctuary" }, "pale", "sanctuary", 0 },
    { CRAFT_CONCOCT, { 70, 71, 0 }, { "cure critical", "heal", "sanctuary" }, "blue", "cure critical", 0 },
    { CRAFT_CONCOCT, { 55, 68, 0 }, { "heal", "heal", "heal" }, "bright white", "heal", 0 },
    { CRAFT_CONCOCT, { 58, 72, 0 }, { "mass healing", "mass sanctuary", "power gloves" }, "softly glowing", "mass sanctuary", 0 },
    /* 2026-10-25: the four components nothing used, and the buffs no
       recipe made. */
    { CRAFT_CONCOCT, { 57, 59, 0 }, { "heal", "refresh", NULL }, "mottled green", "refresh", 0 },
    { CRAFT_CONCOCT, { 85, 65, 0 }, { "stone skin", "armor", "shield" }, "granite grey", "stone skin", 0 },
    { CRAFT_CONCOCT, { 86, 54, 0 }, { "invis", "pass door", NULL }, "translucent", "invis", 0 },
    { CRAFT_CONCOCT, { 82, 61, 0 }, { "cure poison", "cure disease", "cure blindness" }, "murky violet", "cure poison", 0 },
    { CRAFT_CONCOCT, { 63, 70, 0 }, { "fly", "haste", NULL }, "feathered gold", "haste", 0 },
    { CRAFT_CONCOCT, { 67, 58, 0 }, { "detect invis", "detect hidden", "detect magic" }, "many-eyed", "detect hidden", 0 },
    { CRAFT_CONCOCT, { 56, 72, 0 }, { "frenzy", "giant strength", NULL }, "blood red", "frenzy", 0 },
    { CRAFT_CONCOCT, { 62, 69, 0 }, { "frost shield", "cure critical", NULL }, "icy blue", "frost shield", 0 },
    /* The bundles Hermie gives free, to carry where she is not. */
    { CRAFT_CONCOCT, { 57, 72, 0 }, { "titanic", NULL, NULL }, "towering bronze", "titanic", 0 },
    { CRAFT_CONCOCT, { 55, 63, 0 }, { "empower", NULL, NULL }, "radiant gold", "empower", 0 },

    /* SCRIBE: three components, a scroll. */
    { CRAFT_SCRIBE, { 80, 84, 76 }, { "remove align", NULL, NULL }, "blank", "remove align", CRAFT_TELL_STAFF },
    { CRAFT_SCRIBE, { 83, 88, 77 }, { "fire shield", "sanctuary", "restore mana" }, "reddish-white", "fire shield", 0 },
    { CRAFT_SCRIBE, { 78, 81, 79 }, { "power gloves", "sanctuary", "heal" }, "blinding white", "power gloves", 0 },
    { CRAFT_SCRIBE, { 84, 78, 87 }, { "restore mana", "mass sanctuary", "restore mana" }, "yellow", "mass sanctuary", 0 },
    { CRAFT_SCRIBE, { 77, 76, 88 }, { "vengence", NULL, NULL }, "deadly black", "vengence", CRAFT_TELL_STAFF | CRAFT_FARSLAY },
    { CRAFT_SCRIBE, { 80, 81, 79 }, { "word of recall", "refresh", NULL }, "sky-blue", "word of recall", 0 },
    /* Ironbound was stone skin, shield and a major globe: a globe forms
       around no other protective magic, so the first two refused it every
       time and the scroll crumbled having given the lesser two (review,
       2026-10-27). The globe stays its signature and its point; strength
       and a blessing go with it, and neither stops a globe. */
    { CRAFT_SCRIBE, { 85, 86, 87 }, { "giant strength", "bless", "major globe" }, "ironbound", "major globe", 0 },
    { CRAFT_SCRIBE, { 82, 83, 76 }, { "remove curse", "cure poison", "cure disease" }, "ashen", "remove curse", 0 },
    { CRAFT_SCRIBE, { 57, 78, 88 }, { "aid", "bless", "armor" }, "hallowed", "aid", 0 },
    { CRAFT_SCRIBE, { 84, 77, 81 }, { "invis", "pass door", "fly" }, "shimmering", "fly", 0 },
    { CRAFT_SCRIBE, { 85, 76, 88 }, { "titanic", NULL, NULL }, "colossal", "titanic", 0 },
    { CRAFT_SCRIBE, { 78, 80, 83 }, { "empower", NULL, NULL }, "gilded", "empower", 0 },

    { 0, { 0, 0, 0 }, { NULL, NULL, NULL }, NULL, NULL, 0 }
};

/* The exact skill a recipe names, or 0. skill_lookup matches a prefix,
   which read "protection" as whichever protection came first; a name that
   matches nothing exactly is a mistake in the table, which
   tests/test_crafting_review.py fails on, not something to guess at. */
static int craft_spell( const char *name )
{
    int sn;

    if ( name == NULL )
        return 0;
    for ( sn = 1; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( !str_cmp( name, skill_table[sn].name ) )
            return sn;
    return 0;
}

/* The recipe these ingredients make, in any order, or NULL. */
static const CRAFT_RECIPE *craft_find( int method, OBJ_DATA **parts, int count )
{
    int i;

    for ( i = 0; craft_recipes[i].method != 0; i++ )
    {
        const CRAFT_RECIPE *recipe = &craft_recipes[i];
        bool used[3] = { false, false, false };
        int need = 0;
        int p;
        bool match = true;

        if ( recipe->method != method )
            continue;
        for ( p = 0; p < 3 && recipe->parts[p] != 0; p++ )
            need++;
        if ( need != count )
            continue;
        for ( p = 0; p < need && match; p++ )
        {
            int q;
            bool found = false;

            for ( q = 0; q < count && !found; q++ )
            {
                if ( !used[q] && parts[q] != NULL && parts[q]->pIndexData != NULL
                &&   parts[q]->pIndexData->vnum == recipe->parts[p] )
                {
                    used[q] = true;
                    found = true;
                }
            }
            match = found;
        }
        if ( match )
            return recipe;
    }
    return NULL;
}

/* The product, named and charged, at the crafter's level. */
static OBJ_DATA *craft_product( CHAR_DATA *ch, const CRAFT_RECIPE *recipe, bool spoiled )
{
    static const char *const bad_spells[3] = { "sleep", "poison", "blindness" };
    OBJ_INDEX_DATA *proto;
    OBJ_DATA *obj;
    const char *const *spells = spoiled ? bad_spells : recipe->spells;
    const char *colour = spoiled ? "reddish-black" : recipe->colour;
    const char *noun;
    char buf[MAX_STRING_LENGTH];
    int vnum;
    int i;

    switch ( recipe->method )
    {
        case CRAFT_BREW:    vnum = OBJ_VNUM_CRAFTED_TEA;    noun = "tea";    break;
        case CRAFT_CONCOCT: vnum = OBJ_VNUM_CRAFTED_POTION; noun = "potion"; break;
        default:            vnum = OBJ_VNUM_CRAFTED_SCROLL; noun = "scroll"; break;
    }
    if ( ( proto = get_obj_index( vnum ) ) == NULL )
        return NULL;

    obj = create_object( proto, ch->level );
    obj->level = ch->level;
    /* Worth a little, as a brewed thing is: not the four platinum the
       prototype asks, for a tea made from a weed. */
    obj->cost = UMAX( 1, ch->level ) * 20L;
    obj->value[0] = IS_SET( recipe->flags, CRAFT_HALF_LEVEL ) && !spoiled
        ? 1 + ch->level / 2 : ch->level;
    obj->value[1] = obj->value[2] = obj->value[3] = 0;
    for ( i = 0; i < 3; i++ )
        if ( spells[i] != NULL )
            obj->value[i + 1] = craft_spell( spells[i] );

    snprintf( buf, sizeof(buf), "%s %s %s%s",
              strchr( "aeiou", LOWER( colour[0] ) ) != NULL ? "an" : "a", colour,
              recipe->method == CRAFT_BREW ? "container of " : "", noun );
    free_string( obj->short_descr );
    obj->short_descr = str_dup( buf );
    /* On the ground it says what it is: the prototype's own line named no
       colour and no maker (review, 2026-10-27). */
    {
        char lying[MAX_STRING_LENGTH];

        snprintf( lying, sizeof(lying), "%.200s lies here, freshly %s.", buf,
                  recipe->method == CRAFT_BREW ? "brewed"
                  : recipe->method == CRAFT_CONCOCT ? "concocted" : "scribed" );
        lying[0] = UPPER( lying[0] );
        free_string( obj->description );
        obj->description = str_dup( lying );
    }
    /* The old words first -- "<colour> <noun>" -- so what players typed
       still works; then what it does and that it was made, so "recite
       globe" or "quaff haste" finds it too. */
    snprintf( buf, sizeof(buf), "%s %s%s crafted %s", colour, noun,
              recipe->method == CRAFT_BREW ? " container" : "",
              spoiled ? "spoiled" : recipe->signature );
    free_string( obj->name );
    obj->name = str_dup( buf );
    return obj;
}

/* A product made: the achievements, what staff are told, and the save. */
static void craft_succeeded( CHAR_DATA *ch, const CRAFT_RECIPE *recipe, OBJ_DATA *product )
{
    char buf[MAX_STRING_LENGTH];
    achievement_counter counter = recipe->method == CRAFT_BREW ? ACH_CTR_BREWS
        : recipe->method == CRAFT_CONCOCT ? ACH_CTR_CONCOCTIONS : ACH_CTR_SCROLLS;
    achievement_event_type event = recipe->method == CRAFT_BREW ? ACHIEVEMENT_EVENT_BREW
        : recipe->method == CRAFT_CONCOCT ? ACHIEVEMENT_EVENT_CONCOCT
        : ACHIEVEMENT_EVENT_SCRIBE;
    int signature = craft_spell( recipe->signature );

    if ( IS_SET( recipe->flags, CRAFT_TELL_STAFF ) )
    {
        snprintf( buf, sizeof(buf), "%s has scribed %s.", ch->name, product->short_descr );
        log_string( buf );
        /* Never below a wizinvis scriber's level: a level 60 listener was
           told a hidden 70's name (review, 2026-10-27). */
        wizinfo( buf, staff_notice_level( ch, LEVEL_IMMORTAL ) );
    }
    achievement_record_event( ch, event, true );
    if ( IS_SET( recipe->flags, CRAFT_FARSLAY ) )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_FARSLAY_SCROLL, true );
    if ( !is_staff( ch ) )
    {
        achievement_count( ch, counter, 1 );
        if ( signature > 0 )
            achievement_note( ch, ACH_SET_RECIPES, (long) recipe->method * 100000L + signature );
    }
}

/* What the three commands share before the roll: a player, the skill,
   and ingredients carried, each a different object of the right type. */
/* The nth carried object of the kind a craft takes that answers to the
   word: "feather" is the phoenix feather, not the feathered gold potion
   made from one a moment ago. NULL if there is none of that kind. */
static OBJ_DATA *craft_carried( CHAR_DATA *ch, char *word, int item_type )
{
    char name[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int number = number_argument( word, name );
    int seen = 0;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc != WEAR_NONE || obj->item_type != item_type
        ||   !can_see_obj( ch, obj ) || !is_name( name, obj->name ) )
            continue;
        if ( ++seen == number )
            return obj;
    }
    return NULL;
}

static bool craft_gather( CHAR_DATA *ch, int sn, char *argument, int count,
                          int item_type, OBJ_DATA **parts )
{
    char arg[MAX_INPUT_LENGTH];
    int i;
    int j;

    if ( IS_NPC(ch) || ( IS_SWITCHED(ch) && !IS_IMMORTAL(ch) ) )
        return false;
    if ( get_skill( ch, sn ) < 2 )
    {
        send_to_char( "Do what?\n\r", ch );
        return false;
    }
    for ( i = 0; i < count; i++ )
    {
        argument = one_argument( argument, arg );
        if ( arg[0] == '\0' )
        {
            send_to_char( count == 1 ? "What do you want to brew?\n\r"
                          : "What ingredients do you want to combine?\n\r", ch );
            return false;
        }
        if ( ( parts[i] = craft_carried( ch, arg, item_type ) ) == NULL
        &&   ( parts[i] = get_obj_carry( ch, arg ) ) == NULL )
        {
            act( "You are not carrying any $T.", ch, NULL, arg, TO_CHAR );
            return false;
        }
        for ( j = 0; j < i; j++ )
        {
            if ( parts[j] == parts[i] )
            {
                send_to_char( "Those are one and the same thing.  Name a second "
                              "one as 2.<name>.\n\r", ch );
                return false;
            }
        }
        if ( parts[i]->item_type != item_type )
        {
            act( item_type == ITEM_HERB ? "$p is not a brewable herb."
                 : "$p is not a spell ingredient.", ch, parts[i], NULL, TO_CHAR );
            return false;
        }
    }
    /* More named than the craft takes: say so rather than make something
       from the first few and ignore the rest. */
    while ( *argument == ' ' )
        argument++;
    if ( *argument != '\0' )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "%s takes %s; you named more (\"%.40s\").  Name "
                  "exactly %s.\n\r",
                  count == 1 ? "BREW" : count == 2 ? "CONCOCT" : "SCRIBE",
                  count == 1 ? "one herb" : count == 2 ? "two components" : "three components",
                  argument, count == 1 ? "one" : count == 2 ? "two" : "three" );
        send_to_char( buf, ch );
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------
 * The ingredients out and the product in, on the disk or not at all
 * (review, 2026-10-27: the save's result was ignored, so a craft announced
 * as done was gone after a crash, the ingredients back). DURABLE_*:
 *   OK         done.
 *   FAILED     the old file stands, so memory is put back to match it:
 *              the ingredients in the pack, no product; the player is told
 *              plainly. A crash then changes nothing either way.
 *   UNCERTAIN  the file was replaced but not confirmed: the new state
 *              stands -- giving the ingredients back could double them if
 *              the file is the new one -- and the next save confirms it.
 * The ingredients are never extracted before the save says so.
 */
static int craft_attempt_seq = 0;

static int craft_commit( CHAR_DATA *ch, OBJ_DATA **parts, int count, OBJ_DATA *product )
{
    char buf[MAX_STRING_LENGTH];
    int i, status;

    for ( i = 0; i < count; i++ )
        obj_from_char( parts[i] );
    if ( product != NULL )
        obj_to_char( product, ch );
    if ( recovery_fault( "craft-save" ) )
        status = DURABLE_FAILED;
    else
    {
        save_char_obj( ch );
        status = save_char_obj_status();
    }
    if ( status == DURABLE_FAILED )
    {
        if ( product != NULL )
        {
            obj_from_char( product );
            extract_obj( product );
        }
        for ( i = count - 1; i >= 0; i-- )
            obj_to_char( parts[i], ch );
        send_to_char( product != NULL
                      ? "Your work could not be saved -- the game could not write your file "
                        "-- so it is undone: your ingredients are back in your pack and "
                        "nothing was made or lost.  Try again in a moment.\n\r"
                      : "The game could not write your file, so the ingredients this "
                        "attempt spent are back in your pack.\n\r", ch );
        snprintf( buf, sizeof(buf), "CRAFT: %s's work was undone; their file could not be "
                  "saved.", ch->name );
        log_string( buf );
        return status;
    }
    for ( i = 0; i < count; i++ )
        extract_obj( parts[i] );
    if ( status != DURABLE_OK )
        send_to_char( "(Your work is in your file, but the disk has not confirmed it yet; "
                      "your next save does.)\n\r", ch );
    return status;
}

/* One line in the play journal for every real attempt (playlog.c), so a
   lost or doubled product can be traced: an attempt id, the recipe, what
   went in and came out, the chance, how it ended and whether it reached
   the disk. Numbers and names of things only. */
static void craft_inputs( OBJ_DATA **parts, int count, char *inputs, size_t size )
{
    int i;

    inputs[0] = '\0';
    for ( i = 0; i < count; i++ )
    {
        char one[16];

        snprintf( one, sizeof(one), "%s%d", i > 0 ? "," : "",
                  parts[i]->pIndexData != NULL ? parts[i]->pIndexData->vnum : 0 );
        toc_strlcat( inputs, one, size );
    }
}

static void craft_audit( CHAR_DATA *ch, const CRAFT_RECIPE *recipe, const char *inputs,
                         OBJ_DATA *product, int skill, int chance,
                         const char *outcome, int burned, int status )
{
    char fields[MAX_STRING_LENGTH], spells[96];
    int i;

    spells[0] = '\0';
    if ( product != NULL )
        for ( i = 1; i <= 3; i++ )
            if ( product->value[i] > 0 && product->value[i] < MAX_SKILL )
            {
                if ( spells[0] != '\0' )
                    toc_strlcat( spells, ",", sizeof(spells) );
                toc_strlcat( spells, skill_table[product->value[i]].name, sizeof(spells) );
            }
    snprintf( fields, sizeof(fields), "%ld-%d\t%s\t%s\t%s\t%s\t%d\t%s\t%d\t%d\t%d\t%s\t%d\t%s",
              (long) current_time, ++craft_attempt_seq,
              recipe->method == CRAFT_BREW ? "brew" : recipe->method == CRAFT_CONCOCT
                  ? "concoct" : "scribe",
              recipe->signature, recipe->colour, inputs,
              product != NULL && product->pIndexData != NULL ? product->pIndexData->vnum : 0,
              spells[0] != '\0' ? spells : "-",
              product != NULL ? (int) product->value[0] : 0, skill, chance, outcome, burned,
              status == DURABLE_OK ? "saved" : status == DURABLE_UNCERTAIN ? "unconfirmed"
                  : status == DURABLE_FAILED ? "undone" : "-" );
    playlog_craft( ch, fields );
    /* The command's row says how it came out, too (review, 2026-11-03):
       an undone save is a failure, an unconfirmed one uncertain, and a
       roll that made nothing a failure of the attempt. */
    playlog_result( ch, status == DURABLE_FAILED ? "failure"
                      : status == DURABLE_UNCERTAIN ? "uncertain"
                      : !strcmp( outcome, "made" ) ? "success" : "failure",
                    status == DURABLE_FAILED ? "save" : outcome );
}

/* ---------------------------------------------------------------------
 * <BREW|CONCOCT|SCRIBE> PREVIEW <ingredients>: what a real attempt with
 * these, carried now, would make and risk -- read-only, no lag, nothing
 * used. It names a recipe only for ingredients the player already holds,
 * through the same matcher, so it finds nothing that trying would not;
 * a rare recipe stays something to discover.
 */
static const char *craft_target_words( int sn )
{
    if ( sn <= 0 || sn >= MAX_SKILL )
        return "";
    switch ( skill_table[sn].target )
    {
        case TAR_CHAR_OFFENSIVE: return "against a foe";
        case TAR_OBJ_INV:        return "on an object you carry";
        case TAR_IGNORE:         return "around you";
        default:                 return "on whoever uses it";
    }
}

/* A concoction's or a scroll's chance at a skill (owner, 2026-11-10: at
   100% they should fail about one time in a hundred): 45% untrained, as
   it always was, rising evenly to 99% at 100. It was skill / 2 + 45,
   which left a master failing one try in twenty. BREW is the skill
   itself. */
static int craft_mix_chance( int skill )
{
    return URANGE( 0, 45 + URANGE( 0, skill, 100 ) * 54 / 100, 99 );
}


static void craft_preview( CHAR_DATA *ch, int method, int sn, char *argument )
{
    static const char *const verbs[] = { "", "BREW", "CONCOCT", "SCRIBE" };
    static const int counts[] = { 0, 1, 2, 3 };
    OBJ_DATA *parts[3];
    const CRAFT_RECIPE *recipe;
    char buf[MAX_STRING_LENGTH];
    int skill, chance, i, beats, cast_level;

    if ( !craft_gather( ch, sn, argument, counts[method],
                        method == CRAFT_BREW ? ITEM_HERB : ITEM_SPELL_COMPONENT, parts ) )
        return;
    if ( ( recipe = craft_find( method, parts, counts[method] ) ) == NULL )
    {
        send_to_char( method == CRAFT_BREW ? "You know no brew that uses that.\n\r"
                      : method == CRAFT_CONCOCT ? "Combining those ingredients won't do anything.\n\r"
                      : "Combining those ingredients won't make a usable ink.\n\r", ch );
        return;
    }
    skill = get_skill( ch, sn );
    chance = method == CRAFT_BREW ? URANGE( 0, skill, 100 ) : craft_mix_chance( skill );
    beats = skill_table[sn].beats;
    cast_level = IS_SET( recipe->flags, CRAFT_HALF_LEVEL ) ? 1 + ch->level / 2 : ch->level;

    snprintf( buf, sizeof(buf), "%s PREVIEW -- nothing is used and no time passes.\n\r",
              verbs[method] );
    send_to_char( buf, ch );
    for ( i = 0; i < counts[method]; i++ )
    {
        snprintf( buf, sizeof(buf), "  %s %s\n\r", i == 0 ? "In: " : "    ",
                  parts[i]->short_descr );
        send_to_char( buf, ch );
    }
    /* Read from the recipe: no object is made to describe one. */
    snprintf( buf, sizeof(buf), "  Out: %s %s %s%s, level %d, cast at level %d:\n\r",
              strchr( "aeiou", LOWER( recipe->colour[0] ) ) != NULL ? "an" : "a",
              recipe->colour, method == CRAFT_BREW ? "container of " : "",
              method == CRAFT_BREW ? "tea" : method == CRAFT_CONCOCT ? "potion" : "scroll",
              ch->level, cast_level );
    send_to_char( buf, ch );
    for ( i = 0; i < 3; i++ )
    {
        int spell = craft_spell( recipe->spells[i] );

        if ( spell <= 0 )
            continue;
        snprintf( buf, sizeof(buf), "        %s, %s\n\r", skill_table[spell].name,
                  craft_target_words( spell ) );
        send_to_char( buf, ch );
    }
    snprintf( buf, sizeof(buf), "  Your chance to make it: %d%%.  An attempt costs %d.%02d "
              "seconds of lag first.\n\r", chance, beats / PULSE_PER_SECOND,
              ( beats % PULSE_PER_SECOND ) * 100 / PULSE_PER_SECOND );
    send_to_char( buf, ch );
    send_to_char( method == CRAFT_BREW ? "  If it fails, the herb is used up and nothing is made.\n\r"
                  : method == CRAFT_CONCOCT ? "  If it fails, both are used up and the cauldron "
                    "explodes: 2d10 fire damage to you, which can kill.\n\r"
                  : "  If it fails, all three are used up and nothing is made.\n\r", ch );
    if ( IS_SET( recipe->flags, CRAFT_RISKY ) )
        send_to_char( "  One in four of these goes bad even when it brews: sleep, poison and "
                      "blindness instead.\n\r", ch );
    if ( IS_SET( recipe->flags, CRAFT_TELL_STAFF ) )
        send_to_char( "  Staff are told when one of these is made.\n\r", ch );
    if ( method == CRAFT_SCRIBE )
    {
        int read = URANGE( 0, 20 + get_skill( ch, gsn_scrolls ) * 4 / 5 - 1, 100 );

        snprintf( buf, sizeof(buf), "  Reading it later is a separate roll: RECITE works %d%% "
                  "of the time for you now (your scrolls skill).\n\r", read );
        send_to_char( buf, ch );
    }
}

/* PREVIEW as the first word: a preview, not an attempt. */
static bool craft_wants_preview( char **argument )
{
    char word[MAX_INPUT_LENGTH];
    char *rest = one_argument( *argument, word );

    if ( word[0] == '\0' || str_cmp( word, "preview" ) )
        return false;
    *argument = rest;
    return true;
}

/* ---------------------------------------------------- the Magic Book */

/* Append text to buf, wrapped at width with indent spaces before every
   line but the first (which the caller has begun). */
static void book_wrap( char *buf, size_t size, const char *text, int col, int indent )
{
    const char *p = text;
    int width = 76;
    bool first = true;

    while ( *p != '\0' )
    {
        const char *word;
        int len = 0;
        char piece[128];

        while ( *p == ' ' )
            p++;
        if ( *p == '\0' )
            break;
        word = p;
        while ( word[len] != '\0' && word[len] != ' ' )
            len++;
        /* The space goes before a word, never at the end of a line. */
        if ( !first && col + 1 + len > width && col > indent )
        {
            int i;

            toc_strlcat( buf, "\n\r", size );
            for ( i = 0; i < indent; i++ )
                toc_strlcat( buf, " ", size );
            col = indent;
        }
        else if ( !first )
        {
            toc_strlcat( buf, " ", size );
            col++;
        }
        snprintf( piece, sizeof(piece), "%.*s", len < 120 ? len : 120, word );
        toc_strlcat( buf, piece, size );
        col += len;
        first = false;
        p = word + len;
    }
}

/* "heal x2, sanctuary": a recipe's spells, a repeated one counted. */
static void book_spells( const CRAFT_RECIPE *recipe, char *out, size_t size )
{
    int i, j;

    out[0] = '\0';
    for ( i = 0; i < 3; i++ )
    {
        int times = 0;
        bool seen = false;
        char piece[64];

        if ( recipe->spells[i] == NULL )
            continue;
        for ( j = 0; j < i; j++ )
            if ( recipe->spells[j] != NULL && !str_cmp( recipe->spells[j], recipe->spells[i] ) )
                seen = true;
        if ( seen )
            continue;
        for ( j = i; j < 3; j++ )
            if ( recipe->spells[j] != NULL && !str_cmp( recipe->spells[j], recipe->spells[i] ) )
                times++;
        if ( times > 1 )
            snprintf( piece, sizeof(piece), "%s x%d", recipe->spells[i], times );
        else
            snprintf( piece, sizeof(piece), "%s", recipe->spells[i] );
        if ( out[0] != '\0' )
            toc_strlcat( out, ", ", size );
        toc_strlcat( out, piece, size );
    }
    if ( IS_SET( recipe->flags, CRAFT_HALF_LEVEL ) )
        toc_strlcat( out, " (cast at half your level)", size );
    if ( IS_SET( recipe->flags, CRAFT_RISKY ) )
        toc_strlcat( out, " (one in four goes bad)", size );
}

/*
 * READ or OPEN the Magic Book (Hyrule, object 30415): every recipe BREW,
 * CONCOCT and SCRIBE know, written from craft_recipes itself so the book
 * can never list one the table does not make (owner, 2026-11-03). True
 * when obj is the book and it was read.
 */
bool craft_recipe_book( CHAR_DATA *ch, OBJ_DATA *obj )
{
    static const struct { int method; const char *title; const char *what; const char *how; } parts[] =
    {
        { CRAFT_BREW,    "BREW",    "one herb, a container of tea",    "BREW <herb>" },
        { CRAFT_CONCOCT, "CONCOCT", "two components, a potion",        "CONCOCT <one> <two>" },
        { CRAFT_SCRIBE,  "SCRIBE",  "three components, a scroll",      "SCRIBE <a> <b> <c>" },
    };
    char *buf;
    const size_t size = 30000;
    char line[MAX_STRING_LENGTH];
    char spells[MAX_STRING_LENGTH];
    char from[MAX_STRING_LENGTH];
    size_t s;
    int i, p;

    if ( ch == NULL || obj == NULL || obj->pIndexData == NULL
    ||   obj->pIndexData->vnum != OBJ_VNUM_HYRULE_MAGIC_BOOK )
        return false;

    buf = alloc_mem( (int) size );   /* 30000: fits */
    buf[0] = '\0';
    toc_strlcat( buf,
        "{0F         .-~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~-.{00\n\r"
        "{0F         |         ~  T H E   M A G I C   B O O K  ~         |{00\n\r"
        "{0F         '-~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~-'{00\n\r"
        "  Fire crackles along the edges of pages older than the kingdom. Every\n\r"
        "  brew, potion and scroll the craft knows is written here. Ingredients\n\r"
        "  may be named in any order, and what you make is made at your level.\n\r",
        size );

    for ( s = 0; s < sizeof(parts) / sizeof(parts[0]); s++ )
    {
        snprintf( line, sizeof(line),
                  "\n\r{0F%-8s{00 %-34s %s\n\r"
                  "{0F---------------------------------------------------------------------------{00\n\r",
                  parts[s].title, parts[s].what, parts[s].how );
        toc_strlcat( buf, line, size );

        for ( i = 0; craft_recipes[i].method != 0; i++ )
        {
            const CRAFT_RECIPE *recipe = &craft_recipes[i];
            const char *noun = recipe->method == CRAFT_BREW ? "tea"
                             : recipe->method == CRAFT_CONCOCT ? "potion" : "scroll";
            char product[96];

            if ( recipe->method != parts[s].method )
                continue;
            snprintf( product, sizeof(product), "%s %s", recipe->colour, noun );
            book_spells( recipe, spells, sizeof(spells) );
            snprintf( line, sizeof(line), "  {0D%-22s{00 ", product );
            toc_strlcat( buf, line, size );
            book_wrap( buf, size, spells, 25, 25 );
            toc_strlcat( buf, "\n\r", size );

            from[0] = '\0';
            for ( p = 0; p < 3 && recipe->parts[p] != 0; p++ )
            {
                OBJ_INDEX_DATA *part = get_obj_index( recipe->parts[p] );

                if ( p > 0 )
                    toc_strlcat( from, " + ", sizeof(from) );
                toc_strlcat( from, part != NULL ? part->short_descr : "something lost",
                             sizeof(from) );
            }
            toc_strlcat( buf, "        from ", size );
            book_wrap( buf, size, from, 13, 13 );
            toc_strlcat( buf, "\n\r", size );
        }
    }
    toc_strlcat( buf,
        "\n\r  Not sure? PREVIEW first -- BREW PREVIEW <herb>, CONCOCT PREVIEW <one>\n\r"
        "  <two>, SCRIBE PREVIEW <a> <b> <c> -- says what you would make and your\n\r"
        "  chance, and uses nothing up.\n\r", size );

    act( "You open $p, and fire crackles along its ancient pages.", ch, obj, NULL, TO_CHAR );
    act( "$n opens $p and reads.", ch, obj, NULL, TO_ROOM );
    page_to_char( buf, ch );
    free_mem( buf, (int) size );
    return true;
}

void do_brew( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *parts[1];
    const CRAFT_RECIPE *recipe;
    OBJ_DATA *tea;
    char inputs[64];
    bool spoiled;
    int skill, status;

    if ( craft_wants_preview( &argument ) )
    {
        craft_preview( ch, CRAFT_BREW, gsn_brew, argument );
        return;
    }
    if ( !craft_gather( ch, gsn_brew, argument, 1, ITEM_HERB, parts ) )
        return;
    if ( ( recipe = craft_find( CRAFT_BREW, parts, 1 ) ) == NULL )
    {
        act( "You know no brew that uses $p.", ch, parts[0], NULL, TO_CHAR );
        return;
    }
    craft_inputs( parts, 1, inputs, sizeof(inputs) );
    skill = get_skill( ch, gsn_brew );

    WAIT_STATE( ch, skill_table[gsn_brew].beats );
    send_to_char( "You set about making your herbal brew.\n\r", ch );
    act( "$n lights a small fire and places a pot of water on it to boil.",
         ch, NULL, NULL, TO_ROOM );
    act( "The water begins to boil, so $n adds some herbs to it.", ch,
         NULL, NULL, TO_ROOM );
    act( "As the brew cools down, $n spoons out a small amount.", ch,
         NULL, NULL, TO_ROOM );

    if ( skill_roll_missed( ch, number_percent() > skill ) )
    {
        check_improve( ch, gsn_brew, false, 3 );
        status = craft_commit( ch, parts, 1, NULL );
        craft_audit( ch, recipe, inputs, NULL, skill, skill, "failed", 0, status );
        if ( status == DURABLE_FAILED )
            return;
        send_to_char( "It doesn't taste right. You failed.\n\r", ch );
        act( "$n spits it out. Apparently the herbs didn't mix correctly.", ch,
             NULL, NULL, TO_ROOM );
        return;
    }

    spoiled = IS_SET( recipe->flags, CRAFT_RISKY ) && number_percent() <= 25;
    if ( ( tea = craft_product( ch, recipe, spoiled ) ) == NULL )
    {
        send_to_char( "You have nothing to pour it into.\n\r", ch );
        return;
    }
    check_improve( ch, gsn_brew, true, 5 );
    status = craft_commit( ch, parts, 1, tea );
    craft_audit( ch, recipe, inputs, status != DURABLE_FAILED ? tea : NULL, skill, skill,
                 spoiled ? "spoiled" : "made", 0, status );
    if ( status == DURABLE_FAILED )
        return;
    if ( spoiled )
        send_to_char( "Hmmm. It seems to have brewed correctly, but the taste "
                      "is slightly off.\n\r", ch );
    act( "$n says, 'Tastes good,' and smiles.", ch, NULL, NULL, TO_ROOM );
    act( "$n then pours the brewed liquid into a container.", ch,
         NULL, NULL, TO_ROOM );
    send_to_char( "The herbs have brewed, and you pour the liquid into a container.\n\r", ch );
    craft_succeeded( ch, recipe, tea );
}

void do_concoct( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *parts[2];
    const CRAFT_RECIPE *recipe;
    OBJ_DATA *potion;
    char buf[MAX_STRING_LENGTH];
    char inputs[64];
    int skill, chance, status;

    if ( craft_wants_preview( &argument ) )
    {
        craft_preview( ch, CRAFT_CONCOCT, gsn_concoct, argument );
        return;
    }
    if ( !craft_gather( ch, gsn_concoct, argument, 2, ITEM_SPELL_COMPONENT, parts ) )
        return;
    if ( ( recipe = craft_find( CRAFT_CONCOCT, parts, 2 ) ) == NULL )
    {
        send_to_char( "Combining those ingredients won't do anything.\n\r", ch );
        return;
    }
    craft_inputs( parts, 2, inputs, sizeof(inputs) );

    skill = get_skill( ch, gsn_concoct );
    chance = craft_mix_chance( skill );
    /* The lag comes first: a failure burns the brewer, and a command that
       deals damage pays for it before the blow (test_damage_lag.py). */
    WAIT_STATE( ch, skill_table[gsn_concoct].beats );
    send_to_char( "You pull out your equipment and begin to concoct a potion.\n\r", ch );
    act( "$n lights a small fire and places a cauldron of water on it to boil.",
         ch, NULL, NULL, TO_ROOM );
    act( "As the water begins to bubble and boil, $n then adds", ch,
         NULL, NULL, TO_ROOM );
    snprintf( buf, sizeof buf, "%s and %s to the mixture.", parts[0]->short_descr,
              parts[1]->short_descr );
    act( buf, ch, NULL, NULL, TO_ROOM );
    act( "$n then says a few arcane words over it as the contents begin to "
         "froth and smoke.", ch, NULL, NULL, TO_ROOM );

    if ( skill_roll_missed( ch, number_percent() > craft_mix_chance( skill ) ) )
    {
        int burn = dice( 2, 10 );

        /* The ingredients are spent before the blast, not after it: a
           blast that killed left them in the corpse, though a failed
           attempt consumes them (review, 2026-10-27). */
        check_improve( ch, gsn_concoct, false, 5 );
        status = craft_commit( ch, parts, 2, NULL );
        craft_audit( ch, recipe, inputs, NULL, skill, chance,
                     status == DURABLE_FAILED ? "failed" : "exploded",
                     status == DURABLE_FAILED ? 0 : burn, status );
        /* Undone is undone: the file still holds the ingredients, so the
           blast that spends them does not happen either. */
        if ( status == DURABLE_FAILED )
            return;
        send_to_char( "Uh oh. Something isn't right.\n\r", ch );
        act( "The cauldron explodes its noxious contents all over $n!", ch,
             NULL, NULL, TO_ROOM );
        damage( ch, ch, burn, gsn_concoct, DAM_FIRE );
        return;
    }

    if ( ( potion = craft_product( ch, recipe, false ) ) == NULL )
    {
        send_to_char( "You have no flask to pour it into.\n\r", ch );
        return;
    }
    check_improve( ch, gsn_concoct, true, 5 );
    status = craft_commit( ch, parts, 2, potion );
    craft_audit( ch, recipe, inputs, status != DURABLE_FAILED ? potion : NULL, skill, chance,
                 "made", 0, status );
    if ( status == DURABLE_FAILED )
        return;
    act( "The mixture settles, and you pour off $p.", ch, potion, NULL, TO_CHAR );
    craft_succeeded( ch, recipe, potion );
}

void do_scribe( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *parts[3];
    const CRAFT_RECIPE *recipe;
    OBJ_DATA *scroll;
    char inputs[64];
    int skill, chance, status;

    if ( craft_wants_preview( &argument ) )
    {
        craft_preview( ch, CRAFT_SCRIBE, gsn_scribe, argument );
        return;
    }
    if ( !craft_gather( ch, gsn_scribe, argument, 3, ITEM_SPELL_COMPONENT, parts ) )
        return;
    if ( ( recipe = craft_find( CRAFT_SCRIBE, parts, 3 ) ) == NULL )
    {
        send_to_char( "Combining those ingredients won't make a usable ink.\n\r", ch );
        return;
    }
    craft_inputs( parts, 3, inputs, sizeof(inputs) );

    skill = get_skill( ch, gsn_scribe );
    chance = craft_mix_chance( skill );
    WAIT_STATE( ch, skill_table[gsn_scribe].beats );
    send_to_char( "You pull out your equipment and start work on the ink.\n\r", ch );
    act( "$n pulls out $p and pours it into a bowl.", ch, parts[0], NULL, TO_ROOM );
    act( "Stirring it, $e adds a pinch of $p.", ch, parts[1], NULL, TO_ROOM );
    act( "$e then mumbles some strange syllables and the mixture begins to smoke.",
         ch, NULL, NULL, TO_ROOM );
    act( "Ever so carefully, $n then adds $p to the bowl.", ch, parts[2], NULL, TO_ROOM );
    act( "A brief flash of light follows the addition of the final ingredient.", ch,
         NULL, NULL, TO_ROOM );

    if ( skill_roll_missed( ch, number_percent() > craft_mix_chance( skill ) ) )
    {
        check_improve( ch, gsn_scribe, false, 5 );
        status = craft_commit( ch, parts, 3, NULL );
        craft_audit( ch, recipe, inputs, NULL, skill, chance, "failed", 0, status );
        if ( status == DURABLE_FAILED )
            return;
        send_to_char( "You measured out the wrong amount of liquids.\n\r", ch );
        act( "$n throws the mix on the ground, cussing about random chance!", ch,
             NULL, NULL, TO_ROOM );
        return;
    }

    if ( ( scroll = craft_product( ch, recipe, false ) ) == NULL )
    {
        send_to_char( "You have no vellum to write on.\n\r", ch );
        return;
    }
    check_improve( ch, gsn_scribe, true, 5 );
    status = craft_commit( ch, parts, 3, scroll );
    craft_audit( ch, recipe, inputs, status != DURABLE_FAILED ? scroll : NULL, skill, chance,
                 "made", 0, status );
    if ( status == DURABLE_FAILED )
        return;
    send_to_char( "Success!!! The ink will work!\n\r", ch );
    send_to_char( "You get out your quill and begin writing the spells with the ink.\n\r", ch );
    act( "Smiling gleefully, $n pulls out a sheet of vellum and writes out the spells.",
         ch, NULL, NULL, TO_ROOM );
    /* Say what was made, as CONCOCT and BREW do. */
    act( "You finish $p.", ch, scroll, NULL, TO_CHAR );
    craft_succeeded( ch, recipe, scroll );
}

void spell_vengence( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    int nuke = 0;
    char buf[MAX_STRING_LENGTH];
    int chance;
    int penalty;

    if(victim == NULL)
      return;

    /* Only a player pays Farslayer's price: a mobile reading it (a
       charmie ordered to, a switched body) killed anywhere in the world
       for nothing (review, Dec 4, 2026). */
    if ( IS_NPC(ch) )
    {
      send_to_char("Farslayer answers no mobile's call.\n\r",ch);
      return;
    }

    if(victim == ch)
    {
      send_to_char("You can not kills yourself with Farslayer.\n\r",ch);
      return;
    }

    act("A strange mist begins to rise from the ground, swirling at $n's",
	 ch,NULL,NULL,TO_ROOM);
    act("A strange mist begins to rise from the ground, swirling at your feet.",
	 ch,NULL,NULL,TO_CHAR);
    act("feet.  A small vortex opens in the center of the mist and a",
	 ch,NULL,NULL,TO_ROOM);
    act("A small vortex opens in the center of the mist and a sword begins",
	 ch,NULL,NULL,TO_CHAR);
    act("sword begins to rise out of it.  $n reaches down and grasps the",
	 ch,NULL,NULL,TO_ROOM);
    act("to rise out of it.  You reach down and grasp the hilt.",
	 ch,NULL,NULL,TO_CHAR);
    act("hilt. Spinning in circles $e begins to recite:",
	 ch,NULL,NULL,TO_ROOM);
    act("You start to spin in circles uncontrollable, then words are forced out of you:",
	 ch,NULL,NULL,TO_CHAR);
    act("Farslayer howls across the world", ch,NULL,NULL,TO_ROOM);
    act("Farslayer howls across the world", ch,NULL,NULL,TO_CHAR);
    act("For thy heart, for thy heart, who hast wronged",ch,
	NULL,NULL,TO_ROOM);
    act("For thy heart, for thy heart, who hast wronged",ch,
	NULL,NULL,TO_CHAR);
    act("me!", ch,NULL,NULL,TO_ROOM);
    act("me!", ch,NULL,NULL,TO_CHAR);
    act("Vengence is his who casts the blade",ch,NULL,NULL,TO_ROOM);
    act("Vengence is his who casts the blade",ch,NULL,NULL,TO_CHAR);
    act("Yet he will in the end no triumph see.",ch,NULL,NULL,TO_ROOM);
    act("Yet he will in the end no triumph see.",ch,NULL,NULL,TO_CHAR);
    act("Die $N!!!",ch,NULL,victim,TO_ROOM);
    act("Die $N!!!",ch,NULL,victim,TO_CHAR);

    act("The sword rips out of $n's hand, flashing across the sky.",
	 ch,NULL,NULL,TO_ROOM);
    act("The sword rips out of your hand, flashing across the sky.",
	 ch,NULL,NULL,TO_CHAR);

    if ( is_divinely_warded( victim ) )
    {
        divine_ward_backfire( ch, victim );
        return;
    }

    /* A shopkeeper, trainer, healer, the quest master and the like are
       not anybody's vengeance: the rite would have killed them anywhere
       in the world. Players remain fair game -- the reader pays for it. */
    if ( is_protected_npc( victim ) )
    {
        act( "The blade circles $N once and falls, unwilling.",
             ch, NULL, victim, TO_CHAR );
        return;
    }

    /* A dungeon's creature falls to Farslay only from inside its run
       (mob protection, Dec 2, 2026): read from anywhere it opened another
       party's stair. */
    if ( dungeon_farslay_refused( ch, victim ) )
        return;

    /* Even odds, tilted by a clover's luck: the caster's toward the
       victim, the victim's back toward the caster (holiday.c). */
    chance = number_percent()
           + CLOVER_FARSLAY_STEP * ( clover_luck( ch ) - clover_luck( victim ) );

    if (chance > 50)
    {
    send_to_char("You hear a whistling sound. As you look up, a SWORD plunges into your heart!\n\r",victim);
    act("You hear a whistling sound, then a SWORD plunges into $n's heart!",victim,NULL,NULL,TO_ROOM);
    if(!IS_NPC(victim) && IS_IMMORTAL(victim) )
      do_echo(ch,"You hear a horrible howling as a GOD meets FARSLAYER!");
    }
    else
    {
    send_to_char("You hear a whistling sound. Your vengeance has gone awry!!!\n\r",ch);
    act("You hear a whistling sound, then a SWORD plunges into $n's heart!",ch,NULL,NULL,TO_ROOM);
    }

    if ( !IS_IMMORTAL(ch) )
    {
      ch->hit = 1;
      ch->mana = 1;
      ch->move = 1;
      ch->position = POS_STUNNED;

      if ( !IS_NPC(ch) && ch->pcdata != NULL )
      {
	penalty = UMAX(25, 2 * ch->level);
	ch->max_hit = (int)UMAX(1, ch->max_hit - penalty);
	ch->max_mana = (int)UMAX(1, ch->max_mana - penalty);
	ch->max_move = (int)UMAX(1, ch->max_move - penalty);
	ch->pcdata->perm_hit = UMAX(1, ch->pcdata->perm_hit - penalty);
	ch->pcdata->perm_mana = UMAX(1, ch->pcdata->perm_mana - penalty);
	ch->pcdata->perm_move = UMAX(1, ch->pcdata->perm_move - penalty);

	nuke = number_range(0, MAX_STATS - 1);
	ch->perm_stat[nuke] = (sh_int)UMAX(3, ch->perm_stat[nuke] - 3);
	save_char_obj( ch );
      }
    }

    if (chance > 50)
    {
    if ( hyrule_defies_instant_death( victim ) )
    {
      /* Ganon and Gohma take it as one hard blow (raw_kill says how). */
      act("Farslayer tears through $n, but $e does not fall!",
	  victim,NULL,NULL,TO_ROOM);
      if ( !IS_NPC(ch) )
      {
	SET_BIT(ch->act, PLR_WANTED);
	send_to_char("You are now WANTED!!\n\r",ch);
      }
      raw_kill(ch,victim);
      return;
    }

    act("Farslayer does UNSPEAKABLE things to $n!",victim,NULL,NULL,TO_ROOM);
    act("Farslayer does UNSPEAKABLE things to you!",victim,NULL,NULL,TO_CHAR);
    act( "$n is DEAD!!", victim, NULL, NULL, TO_ROOM );
    send_to_char( "You have been KILLED!!\n\r\n\r", victim );
    dungeon_boss_before_instant_kill( victim ); /* a boss's tenth: of this */
    victim->hit = 1;
    victim->mana = 1;
    victim->move = 1;
    snprintf(buf, sizeof buf,"%s got farslayed by %s.",victim->name,ch->name);
    wizinfo(buf, LEVEL_IMMORTAL);
    log_string(buf);
    if ( !IS_NPC(ch) )
    {
      SET_BIT(ch->act, PLR_WANTED);
      send_to_char("You are now WANTED!!\n\r",ch);
    }
    if (!IS_NPC(victim))
    {
      achievement_record_event(victim, ACHIEVEMENT_EVENT_FARSLAYED, true);
      achievement_record_event(ch, ACHIEVEMENT_EVENT_FARSLAY_KILL, true);
    }
    raw_kill(ch,victim);
    }
    else
    {
    act("Farslayer does UNSPEAKABLE things to $n!",ch,NULL,NULL,TO_ROOM);
    act("Farslayer does UNSPEAKABLE things to you!",ch,NULL,NULL,TO_CHAR);
    act("$n is DEAD!!",ch,NULL,NULL,TO_ROOM);
    send_to_char("You have been KILLED!!\n\r\n\r",ch);
    ch->hit = 1;
    ch->mana = 1;
    ch->move = 1;
    snprintf(buf, sizeof buf,"%s got hit by their own farslay *tee-hee*",ch->name);
    wizinfo(buf,LEVEL_IMMORTAL);
    log_string(buf);
    achievement_record_event(ch, ACHIEVEMENT_EVENT_FARSLAY_BACKFIRE, true);
    raw_kill(ch,ch);
    }

    return;
}

/*
 * RAISE DEAD pulls a corpse's owner to the caster and gives back what
 * they can carry; the rest falls to the floor and the corpse is used up.
 * Unlike RESURRECTION it asks no consent (NOSUMMON is the owner's no),
 * and it moves only what fits. The giving is corpse_give_to_owner's, the
 * same protected transfer ACCEPT makes (review, 2026-11-04: it moved the
 * things, extracted the corpse and ignored the save, so a failed save and
 * a crash lost the kit it had given back): nothing happens -- the owner
 * stays where they are and the corpse whole -- unless the owner's file
 * took it, or may have (a save not confirmed, settled later from the
 * file's mark).
 */
#define RAISE_DEAD_MAX_OBJECTS  512

void spell_raise_dead( int sn, int level, CHAR_DATA *ch, void *vo )
{
    OBJ_DATA *corpse = (OBJ_DATA *) vo;
    OBJ_DATA *moved[RAISE_DEAD_MAX_OBJECTS];
    CHAR_DATA *victim;
    char name[MAX_INPUT_LENGTH];
    char op[64], why[MAX_STRING_LENGTH], note[MAX_STRING_LENGTH];
    int given = 0, status;

    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);

    if ( corpse == NULL || corpse->item_type != ITEM_CORPSE_PC || ch->in_room == NULL )
    {
      send_to_char("That's not a players corpse!\n\r",ch);
      return;
    }

    /* Whose body, as the registry reads it; and only somebody playing --
       never a copy loaded from a file for a moment -- and nobody the
       caster's rank cannot see or command. */
    resurrect_corpse_owner( corpse, name, sizeof(name) );
    victim = name[0] != '\0' ? resurrect_find_owner( name ) : NULL;
    if ( victim == NULL || wizinvis_hides( victim, ch )
    ||   ( victim != ch && is_staff( victim ) && rank_protects( ch, victim ) ) )
    {
      send_to_char("Their spirit is adrift on another plane right now.\n\r",ch);
      return;
    }

    if(victim == ch)
    {
      send_to_char("The gods will only allow you to raise the dead of others.\n\r",ch);
      return;
    }

    if(IS_SET(victim->act, PLR_NOSUMMON) )
    {
      send_to_char("They do not wish to return to the land of the living.\n\r",ch);
      return;
    }

    /* It moves the player to the caster: a summons, held to earth
       travel's rules -- no way out of a jail or a no-recall room, none
       into one, a private room, the middle of a fight, or anywhere the
       travel spells may not take them (another class's guild rooms, a
       guard's hall, Hyrule's order). */
    if ( victim->in_room == NULL || victim->fighting != NULL
    ||   victim->position < POS_RESTING
    ||   IS_SET(victim->in_room->room_flags, ROOM_JAIL)
    ||   is_jailed( victim )
    ||   IS_SET(victim->in_room->room_flags, ROOM_NO_RECALL)
    ||   IS_SET(ch->in_room->room_flags, ROOM_JAIL)
    ||   IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL)
    ||   ( victim->in_room != ch->in_room
        && ( travel_spell_refuses( victim, ch->in_room )
          || ( room_is_private( ch->in_room )
            && !can_enter_private_room( victim, ch->in_room ) ) ) ) )
    {
      send_to_char("Their spirit cannot find its way to you from there.\n\r",ch);
      return;
    }

    if(ch->class == CLASS_CLERIC)
    {
      act(" $n bows $s head in prayer. Saying 'amen', $n holds up $s holy symbol.",ch,
	  NULL,NULL,TO_ROOM);
      send_to_char("You bow your head in a prayer to your god.\n",ch);
      act("Asking for $N's life returned to $S.",ch,NULL,victim,TO_CHAR);
      act("$n shouts, 'RETURN TO THE LIVING $N!!!'",ch,NULL,victim,TO_ROOM);
    }
    else
    {
      act("$n sprinkles a strange power all over the corpse of $N.",ch,
	 NULL,victim,TO_ROOM);
      send_to_char("You sprinkle the dust of life over the corpse,\n",ch);
      send_to_char("then call on the powers of death to let loose there bonds.\n\r",ch);
      act("$n then shouts, 'NATHRAC VENCOSE ELMORTIS $N'",ch,NULL,victim,TO_ROOM);
    }

    /* The belongings first, while the owner stands where they are: only
       once the owner's file has them (or may have) does anything else
       happen. */
    status = corpse_give_to_owner( victim, corpse, "raised", ch->name, true, "raise-save",
                                   moved, RAISE_DEAD_MAX_OBJECTS, &given, op, sizeof(op),
                                   why, sizeof(why) );
    if ( status == CORPSE_GIVE_REFUSED )
    {
      act("The corpse of $N will not answer.",ch,NULL,victim,TO_CHAR);
      send_to_char( why, ch );
      send_to_char( "\n\r", ch );
      return;
    }
    if ( status == DURABLE_FAILED )
    {
      act("$N's spirit stirs, then slips away: nothing could be written down, and the "
          "corpse lies as it was.",ch,NULL,victim,TO_CHAR);
      send_to_char("Something pulls at your spirit, then lets go: your return could not be "
                   "written down, and your body still lies where it was with everything in "
                   "it.\n\r",victim);
      snprintf( note, sizeof(note), "RAISE DEAD: %s's return by %s was undone: their file "
                "could not be saved (%s).", victim->name, ch->name, op );
      log_string( note );
      snprintf( note, sizeof(note), "moved=0 caster=%s", ch->name );
      playlog_outcome( victim, "raise-dead", "failure", "save", op, note );
      return;
    }
    snprintf( note, sizeof(note), "objects=%d caster=%s", given, ch->name );
    playlog_outcome( victim, "raise-dead", status == DURABLE_OK ? "success" : "uncertain",
                     status == DURABLE_OK ? "-" : "save-unconfirmed", op, note );

    if(victim->in_room != ch->in_room)
    {
      act("$n slowly loses $s corporeal form to return to a previous existence.", victim, NULL,NULL, TO_ROOM);
      send_to_char("Your corporeal form dissipates as you return to a previous existence.\n\r",victim);
      char_from_room(victim);
      char_to_room(victim, ch->in_room);
    }

    /* Always used up. A corpse left holding what was too heavy could be
       raised again and again, pulling its owner to the caster from
       anywhere each time; what does not fit falls to the floor here. Its
       held record, whole, is the history's copy of all of it. */
    if ( corpse->contains != NULL )
    {
      send_to_char("Some belongings were too heavy to carry and fall to the ground.\n\r",victim);
      act("Some of $N's belongings fall to the ground.",ch,NULL,victim,TO_CHAR);
      spill_corpse( corpse );
    }
    extract_obj(corpse);

    save_char_obj(victim);

    if(ch->class == CLASS_CLERIC)
    {
      act("A strange glow envelopes the corpse of $N.",ch,NULL,victim,TO_NOTVICT);
      act("Moments later, $N blinks and sits up.",ch,NULL,victim,TO_NOTVICT);
    }
    else
    {
      act("The corpse of $N jerks about in convulsive spasms.",ch,NULL,victim,TO_NOTVICT);
      act("When the convulsions stop, $N sits up and screams, 'No!!!'",ch,NULL,victim,TO_NOTVICT);
    }

    act("$N has risen from the dead.",ch,NULL,victim,TO_NOTVICT);
    act("You have returned $N to the land of the living.",ch,NULL,victim,TO_CHAR);
    act("Everything goes black. When you wake up, you notice a vaguely familiar scene",
	  ch,NULL,victim,TO_VICT);
    act("$n has returned you to the land of the living.",ch,NULL,victim,TO_VICT);
    return;


}

void spell_dust_devil( int sn, int level, CHAR_DATA *ch, void *vo )
{

    damage( ch, (CHAR_DATA *) vo, dice(8, 6) + level, sn, DAM_WIND );
    return;
}

void spell_vortex( int sn, int level, CHAR_DATA *ch, void *vo )
{
    send_to_char("You call forth the power of the winds!\n\r",ch);
    act("$n calls forth the power of the winds!",ch,NULL,NULL,TO_ROOM);
    damage( ch, (CHAR_DATA *) vo, dice(10, 10) + level, sn, DAM_WIND );
    return;
}

static OBJ_DATA *find_water_catalyst( CHAR_DATA *ch, int amount )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc == WEAR_NONE
        &&   can_see_obj(ch, obj)
        &&   obj->item_type == ITEM_DRINK_CON
        &&   obj->value[2] == LIQ_WATER
        &&   obj->value[1] >= amount )
            return obj;
    }

    return NULL;
}

void spell_water_burst( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    OBJ_DATA *obj;

    obj = find_water_catalyst( ch, 20 );
    if( obj == NULL )
    {
      send_to_char("You need a carried water container holding at least 20 units.\n\r",ch);
      return;
    }

    obj->value[1] -= 20;
    if ( !IS_NPC(ch) )
        save_char_obj(ch);
    act("Water jets out of $p and slams into $N!",ch,obj,victim,TO_ROOM);
    act("Water jets out of $p and slams into $N!",ch,obj,victim,TO_CHAR);
    act("Water jets out of $n's $p and slams into you!",ch,obj,victim,TO_VICT);
    damage( ch, victim, dice(5, 8) + level/2, sn, DAM_DROWNING );
    return;

}
void spell_geyser( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    OBJ_DATA *obj;

    obj = find_water_catalyst( ch, 45 );
    if( obj == NULL )
    {
      send_to_char("You need a carried water container holding at least 45 units.\n\r",ch);
      return;
    }

    act("$n pours water out of $p onto the ground.",ch,obj,NULL,TO_ROOM);
    act("Seconds later, a geyser of water erupts under $N!",ch,obj,victim,TO_ROOM);
    act("$n pours water out of $p onto the ground.",ch,obj,NULL,TO_CHAR);
    act("Seconds later, a geyser of water erupts under $N!",ch,obj,victim,TO_CHAR);
    act("$n pours water out of $p onto the ground.",ch,obj,NULL,TO_VICT);
    act("Seconds later, a geyser of water erupts under YOU!",ch,obj,victim,TO_VICT);

    obj->value[1] -= 45;
    if ( !IS_NPC(ch) )
        save_char_obj(ch);

    {
        ROOM_INDEX_DATA *struck_in = victim->in_room;

        /* Was !damage(): knocked down only when the geyser missed. */
        damage( ch, victim, dice(10, 10) + level, sn, DAM_DROWNING );
        if ( !gone_after_blow( victim, struck_in ) )
            victim->position = POS_RESTING;  /* victim survived; knock them down */
    }
    return;
}

void spell_spiritual_hammer( int sn, int level, CHAR_DATA *ch, void *vo )
{
    OBJ_DATA *obj;
    bool found = false;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE
	&&   can_see_obj( ch, obj )
	&&   obj->item_type == ITEM_WEAPON
	&&   obj->value[0] == WEAPON_MACE )
	{
	  found = true;
	  break;
	}
    }

    if(!found)
    {
      send_to_char("You need a hammer to fuel this spell.\n\r",ch);
      return;
    }

    {
    int saved_obj_level = obj->level;  /* save before extract frees obj */
    extract_obj(obj);

    if(ch->alignment > 250)
       damage( ch, (CHAR_DATA *) vo, dice(level/3, 6) + saved_obj_level/2, sn, DAM_HOLY );
    else if(ch->alignment < -250 )
       damage( ch, (CHAR_DATA *) vo, dice(level/3, 6) + saved_obj_level/2, sn, DAM_UNHOLY );
    else
       damage( ch, (CHAR_DATA *) vo, dice(level/3, 6) + saved_obj_level/2, sn, DAM_BASH );
    return;
    }

}

void spell_evil_eye( int sn, int level, CHAR_DATA *ch, void *vo )
{
   CHAR_DATA *victim = (CHAR_DATA *) vo;

    send_to_char("    ___     ___   \n",victim);
    send_to_char("   ( 0 )   ( 0 )  \n\r\n\r",victim);

    damage( ch, victim, dice(level/2, 5), sn, DAM_NEGATIVE );
    return;

}

void spell_sunray( int sn, int level, CHAR_DATA *ch, void *vo )
{
   CHAR_DATA *victim = (CHAR_DATA *) vo;

    if( weather_info.sunlight == 0 || weather_info.sunlight == 3 )
    {
      send_to_char("There isn't enough light to use this spell.\n\r",ch);
      return;
    }

    send_to_char("You gather the light of the sun and project it!\n\r",ch);
    act("$n gather's the light of the sun and projects it at $N",ch,NULL,victim,TO_ROOM);
    damage( ch, victim, dice(level, 4) + level, sn, DAM_LIGHT );
    return;
}

void spell_moonbeam( int sn, int level, CHAR_DATA *ch, void *vo )
{
   CHAR_DATA *victim = (CHAR_DATA *) vo;

    if( weather_info.sunlight == 1 || weather_info.sunlight == 2 )
    {
      send_to_char("There isn't enough moonlight to use this spell.\n\r",ch);
      return;
    }

    send_to_char("You gather the light of the moon and project it!\n\r",ch);
    act("$n gather's the light of the moon and projects it at $N",ch,NULL,victim,TO_ROOM);
    damage( ch, victim, dice(level, 4) + level, sn, DAM_LIGHT );
    return;
}

void spell_force_sword( int sn, int level, CHAR_DATA *ch, void *vo )
{
    AFFECT_DATA af;
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    if ( IS_AFFECTED2(victim, AFF2_FORCE_SWORD) )
    {
       send_to_char("You already have a force sword on guard.\n\r",ch);
       return;
    }
    act( "A sword materializes out of nowhere to guard $n.", victim, NULL, NULL, TO_ROOM );
    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = (sh_int)(dice(2,2) + 1);
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = AFF2_FORCE_SWORD;
    affect_to_char( victim, &af );
    send_to_char( "A sword materializes next to you and stands guard.\n\r", victim );
    return;

}

/* TAR_OBJ_HERE */
/*
 * ------------------------------------------------------------------------
 * Raising the dead.
 *
 * The three create spells differ in grade, not in shape, so the shape is
 * here and each spell keeps its own chant.
 * ------------------------------------------------------------------------
 */

/* What a servant costs of the budget, by the name raise_undead gave it:
   every servant is MOB_VNUM_ANIMATE, and only the three create spells
   make one. */
static int undead_servant_cost( const CHAR_DATA *servant )
{
    if ( !str_cmp( servant->name, "vampire" ) )
        return UNDEAD_COST_VAMPIRE;
    if ( !str_cmp( servant->name, "wraith" ) )
        return UNDEAD_COST_WRAITH;
    return UNDEAD_COST_SKELETON;
}

/*
 * How much of the budget this necromancer's servants already hold.
 *
 * It used to be a head count checked against 5, 2 and 1, so what you
 * could have depended on the order you raised it: a vampire, then a
 * wraith, then three skeletons all passed, while five skeletons refused
 * anything more (review, 2026-10-26). One budget of UNDEAD_BUDGET (10),
 * a skeleton 2, a wraith 5 and a vampire 10, keeps the pure armies --
 * five skeletons, two wraiths or one vampire -- and prices every mix the
 * same whichever way round it is raised (owner, 2026-10-26).
 */
static int undead_budget_used( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *gch;
    int used = 0;

    FOR_EACH_CHARACTER( iter, gch )
    {
        /* Bound to this necromancer, whoever leads the group: counted by
           is_same_group, a necro following anyone counted none and the
           cap was gone. A servant whose charm has lapsed has no master
           and costs nothing. */
        /* Army of the Dead's skeletons are borrowed for a few rounds and
           crumble on their own: they cost nothing (abilities_hero.c). */
        if ( IS_NPC( gch ) && gch->master == ch
          && gch->pIndexData != NULL
          && gch->pIndexData->vnum == MOB_VNUM_ANIMATE
          && !is_affected( gch, gsn_army_of_the_dead ) )
            used += undead_servant_cost( gch );
    }

    return used;
}

/* True, having said why, when raising one more of `cost` would pass the
   budget. */
static bool undead_budget_refuses( CHAR_DATA *ch, int cost )
{
    char buf[MAX_STRING_LENGTH];
    int used = undead_budget_used( ch );

    if ( used + cost <= UNDEAD_BUDGET )
        return false;
    snprintf( buf, sizeof(buf),
              "You can't control any more undead: your servants hold %d of "
              "the %d your will can bear, and this would take %d.\n\r",
              used, UNDEAD_BUDGET, cost );
    send_to_char( buf, ch );
    return true;
}

/*
 * Raised undead do not outlive their bond. When their necromancer leaves
 * the game, refuses followers or remorts, they crumble: left standing
 * they were a charmed mobile pointing at a character who had gone -- the
 * next one allocated from the pool inherited them -- or a free mobile for
 * somebody else to farm.
 */
void dismiss_undead_servants( CHAR_DATA *master )
{
    LIST_ITERATOR iter;
    CHAR_DATA *gch;

    FOR_EACH_CHARACTER( iter, gch )
    {
        if ( gch == master || !IS_NPC( gch ) || gch->master != master
          || gch->pIndexData == NULL
          || gch->pIndexData->vnum != MOB_VNUM_ANIMATE )
            continue;

        if ( gch->in_room != NULL )
            act( "$n crumbles into dust.", gch, NULL, NULL, TO_ROOM );
        REMOVE_BIT( gch->affected_by, AFF_CHARM );
        SET_CHAR_REF( gch, master, NULL );
        SET_CHAR_REF( gch, leader, NULL );
        extract_char( gch, true );
    }
}


/*
 * A corpse to work with, if there is one.
 *
 * Named if the caster named one, otherwise whatever is lying here. Returns
 * NULL rather than complaining: going without is allowed now, it is just
 * worse.
 */
static OBJ_DATA *raisable_corpse( CHAR_DATA *ch, const char *arg )
{
    OBJ_DATA *obj;
    char name[MAX_INPUT_LENGTH];

    if ( arg != NULL && arg[0] != '\0' )
    {
        /* get_obj_here takes a writable argument; give it a copy. */
        toc_strlcpy( name, arg, sizeof(name) );
        obj = get_obj_here( ch, name );
        return ( obj != NULL && obj->item_type == ITEM_CORPSE_NPC )
               ? obj : NULL;
    }

    for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
    {
        if ( obj->item_type == ITEM_CORPSE_NPC && can_see_obj( ch, obj ) )
            return obj;
    }

    return NULL;
}


/*
 * Build one undead servant and bind it to the caster.
 *
 * `grade' scales everything: 40 for a skeleton, 65 for a wraith, 100 for a
 * vampire. A corpse raises the servant's level, its body and how long it
 * lasts -- it is the difference between clothing a spirit and calling one
 * bare.
 *
 * The corpse is consumed only if one was used.
 */
/* The caster's maximum hit points without what a spell lends them for a
   while. A servant keeps its hit points for its whole life -- up to five
   hundred ticks -- so raising one under TITANIC (thirty ticks, six times
   the caster's maximum) built a servant six times as tough for good
   (class review, 2026-10-26). Gear, permanent affects and the caster's own
   growth still count. */
static int lasting_max_hit( CHAR_DATA *ch )
{
    AFFECT_DATA *paf;
    long hp = ch->max_hit;

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->location == APPLY_HIT && paf->duration >= 0 && paf->modifier > 0 )
            hp -= paf->modifier;
    return (int)URANGE( 1, hp, ch->max_hit );
}

static CHAR_DATA *raise_undead( CHAR_DATA *ch, OBJ_DATA *corpse,
                                int grade, int hp_dice, int timer,
                                const char *keyword,
                                const char *short_descr )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    AFFECT_DATA af;
    int level;

    victim = create_mobile( get_mob_index( MOB_VNUM_ANIMATE ) );
    if ( victim == NULL )
        return NULL;

    char_to_room( victim, ch->in_room );

    /*
     * The caster's own level is the floor. A corpse adds a quarter of what
     * it was worth, so raising something formidable is better than raising
     * a rat, but raising a rat is no longer worse than raising nothing.
     */
    level = ch->level * grade / 100;
    if ( corpse != NULL )
        level += corpse->level / 4;

    victim->level = (sh_int) URANGE( 1, level, ch->level );

    victim->max_hit = pool_scale( (long long) dice( hp_dice, 8 ) * 400
                                  + (long long) lasting_max_hit( ch ) * grade,
                                  1, 400, POOL_MAX );
    if ( corpse != NULL )
        victim->max_hit = pool_scale( victim->max_hit, 3, 2, POOL_MAX );
    victim->hit = victim->max_hit;

    victim->armor[AC_PIERCE] = (sh_int)( 100 - victim->level * 2 );
    victim->armor[AC_BASH]   = victim->armor[AC_PIERCE];
    victim->armor[AC_SLASH]  = victim->armor[AC_PIERCE];
    victim->armor[AC_EXOTIC] = victim->armor[AC_PIERCE];

    victim->hitroll = (sh_int)( victim->level * grade / 100 );
    victim->damroll = (sh_int)( victim->level * grade / 100 );
    victim->damage[DICE_NUMBER] = (sh_int)( 2 + victim->level / 8 );
    victim->damage[DICE_TYPE]   = (sh_int)( 4 + victim->level / 6 );

    victim->timer = (sh_int)( corpse != NULL ? timer * 2 : timer );

    if ( corpse != NULL )
    {
        spill_corpse( corpse );
        extract_obj( corpse );
    }

    /* Named before it is bound: add_follower announces the servant by
       name, and an unnamed one introduces itself as "an undead mob". */
    free_string( victim->name );
    victim->name = str_dup( keyword );

    free_string( victim->short_descr );
    victim->short_descr = str_dup( short_descr );

    snprintf( buf, sizeof buf, "%s is here serving %s.\n\r",
              capitalize( short_descr ), ch->name );
    free_string( victim->long_descr );
    victim->long_descr = str_dup( buf );

    add_follower( victim, ch );
    SET_CHAR_REF( victim, leader, ch );

    af.type       = (sh_int)( skill_lookup( "charm person" ) );
    af.level      = ch->level;
    af.duration   = sh_int_clamp( victim->timer );
    af.location   = 0;
    af.modifier   = 0;
    af.bitvector  = AFF_CHARM;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );

    return victim;
}


void spell_create_skeleton( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    CHAR_DATA *victim;
    OBJ_DATA *corpse;

    if ( undead_budget_refuses( ch, UNDEAD_COST_SKELETON ) )
        return;

    corpse = raisable_corpse( ch, target_name );

    act("$n chants, 'Oh lost spirit of the damned, come to me from wence thou haunt.",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'Oh lost spirit of the damned, come to me from wence thou haunt.",ch,NULL,NULL,TO_CHAR);
    act("$n chants, 'My offer, the chance for revenge on the living.",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'My offer, the chance for revenge on the living.",ch,NULL,NULL,TO_CHAR);
    act("$n chants, 'My command, POSSESSION!!!",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'My command, POSSESSION!!!",ch,NULL,NULL,TO_CHAR);

    if ( ( victim = raise_undead( ch, corpse, 40, 8, 50,
                                  "skeleton", "a skeleton" ) ) == NULL )
    {
        send_to_char("Nothing answers you.\n\r",ch);
        return;
    }
    achievement_record_event( ch, ACHIEVEMENT_EVENT_RAISE_SKELETON, true );

    if ( corpse != NULL )
    {
        act("Flesh melts from bone, and a skeleton stands up.",ch,NULL,NULL,TO_ROOM);
        act("Flesh melts from bone, and a skeleton stands up.",ch,NULL,NULL,TO_CHAR);
    }
    else
    {
        act("Bones drag themselves out of the earth and lock together.",ch,NULL,NULL,TO_ROOM);
        act("Bones drag themselves out of the earth and lock together.",ch,NULL,NULL,TO_CHAR);
    }

    return;
}
/* TAR_OBJ_HERE */
void spell_create_wraith( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    CHAR_DATA *victim;
    OBJ_DATA *corpse;

    if ( undead_budget_refuses( ch, UNDEAD_COST_WRAITH ) )
        return;

    corpse = raisable_corpse( ch, target_name );

    act("$n chants, 'Spirit of shadow, hear me and be bound.",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'Spirit of shadow, hear me and be bound.",ch,NULL,NULL,TO_CHAR);
    act("$n chants, 'Take shape, and know my voice for your master's.",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'Take shape, and know my voice for your master's.",ch,NULL,NULL,TO_CHAR);

    if ( ( victim = raise_undead( ch, corpse, 65, 20, 150,
                                  "wraith", "a wraith" ) ) == NULL )
    {
        send_to_char("Nothing answers you.\n\r",ch);
        return;
    }
    achievement_record_event( ch, ACHIEVEMENT_EVENT_RAISE_WRAITH, true );

    if ( corpse != NULL )
    {
        act("The corpse darkens, thins, and rises as a wraith.",ch,NULL,NULL,TO_ROOM);
        act("The corpse darkens, thins, and rises as a wraith.",ch,NULL,NULL,TO_CHAR);
    }
    else
    {
        act("The air curdles, and a wraith pulls itself out of it.",ch,NULL,NULL,TO_ROOM);
        act("The air curdles, and a wraith pulls itself out of it.",ch,NULL,NULL,TO_CHAR);
    }

    return;
}
/* TAR_OBJ_HERE */
void spell_create_vampire( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    CHAR_DATA *victim;
    OBJ_DATA *corpse;

    if ( undead_budget_refuses( ch, UNDEAD_COST_VAMPIRE ) )
        return;

    corpse = raisable_corpse( ch, target_name );

    act("$n chants, 'Rise, and hunger, and serve.",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'Rise, and hunger, and serve.",ch,NULL,NULL,TO_CHAR);
    act("$n chants, 'The night is long and you will not be full.",ch,NULL,NULL,TO_ROOM);
    act("You chant, 'The night is long and you will not be full.",ch,NULL,NULL,TO_CHAR);

    if ( ( victim = raise_undead( ch, corpse, 100, 30, 250,
                                  "vampire", "a vampire" ) ) == NULL )
    {
        send_to_char("Nothing answers you.\n\r",ch);
        return;
    }
    achievement_record_event( ch, ACHIEVEMENT_EVENT_RAISE_VAMPIRE, true );

    if ( corpse != NULL )
    {
        act("The corpse opens its eyes, and they are not its own.",ch,NULL,NULL,TO_ROOM);
        act("The corpse opens its eyes, and they are not its own.",ch,NULL,NULL,TO_CHAR);
    }
    else
    {
        act("Something steps out of the dark that was not there a moment ago.",ch,NULL,NULL,TO_ROOM);
        act("Something steps out of the dark that was not there a moment ago.",ch,NULL,NULL,TO_CHAR);
    }

    return;
}

/* TAR_OBJ_HERE */
void spell_animate_parts( int sn, int level, CHAR_DATA *ch, void *vo )
{
  UNUSED_PARAM(vo);
  OBJ_DATA *obj;
  OBJ_DATA *part_obj = NULL;
  CHAR_DATA *victim;
  int part = 0;
  int dam = 0;

  if(ch->fighting == NULL)
  {
    send_to_char("You can only cast this while fighting.\n\r",ch);
    return;
  }
  else
    victim = ch->fighting;

  /*
   * A part if there is one, and no complaint if there is not.
   *
   * This used to be TAR_OBJ_HERE on one of five vnums that only BUTCHER
   * produces, so casting it needed a corpse cut up in the room during the
   * fight. The spell now works either way and the part is what makes it
   * hurt.
   */
  for( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
  {
    if( obj->pIndexData == NULL || !can_see_obj( ch, obj ) )
      continue;

    if( obj->pIndexData->vnum >= OBJ_VNUM_SEVERED_HEAD
     && obj->pIndexData->vnum <= OBJ_VNUM_SEVERED_GUTS )
    {
      part_obj = obj;
      part     = obj->pIndexData->vnum;
      break;
    }
  }

  switch( part )
  {
    case OBJ_VNUM_SEVERED_HEAD:
      send_to_char("A head rolls over and bites you on the leg!\n\r",victim);
      act("A head rolls over and bites $N on the leg!",ch,NULL,victim,TO_ROOM);
      dam = dice(level,6);
    break;
    case OBJ_VNUM_SEVERED_HEART:
      send_to_char("A bleeding heart flies up and...bleeds on you?\n\r",victim);
      act("A bleeding heart flies up and...bleeds on $N.",ch,NULL,victim,TO_ROOM);
      dam = dice(level,10);
    break;
    case OBJ_VNUM_SEVERED_ARM:
      send_to_char("A severed arm leaps into the air and hits you!\n\r",victim);
      act("A severed arm leaps into the air and beats on $N!",ch,NULL,victim,TO_ROOM);
      dam = dice(level,8);
    break;
    case OBJ_VNUM_SEVERED_LEG:
      send_to_char("A severed leg hops up and kicks you!\n\r",victim);
      act("A severed leg hops up and kicks $N!",ch,NULL,victim,TO_ROOM);
      dam = dice(level,8);
    break;
    case OBJ_VNUM_SEVERED_GUTS:
      send_to_char("Some guts float over to you and try to strangle you!\n\r",victim);
      act("Some guts float over and try to strangle $N!",ch,NULL,victim,TO_ROOM);
      dam = dice(level,7);
    break;
    default:
      send_to_char("Gore gathers out of nothing and claws at you!\n\r",victim);
      act("Gore gathers out of nothing and claws at $N!",ch,NULL,victim,TO_ROOM);
      dam = dice(level,4);
    break;
  }

  if( part_obj != NULL )
    send_to_char("The severed part attacks!\n\r",ch);
  else
    send_to_char("You pull a handful of carrion out of the air.\n\r",ch);

  damage( ch, victim, dam, sn, DAM_BASH );

  if( part_obj != NULL )
    extract_obj(part_obj);

  return;
}

void spell_maze( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;
    int chance;

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("You can't use this on yourself.\n\r",ch);
	else
	  act("$N is already affected.",ch,NULL,victim,TO_CHAR);
	return;
    }

    chance = number_percent();

    if ( saves_spell( level, victim ) && chance < 65 )
    {
      victim = ch;
      /* Turned back on a caster already lost: it used to stack a second
         maze on them. */
      if ( is_affected( ch, sn ) )
      {
        send_to_char( "Your maze unravels against your own confusion.\n\r", ch );
        return;
      }
    }

    af.type      = (sh_int)(sn);
    af.level	 = (sh_int)(level);
    af.duration  = 12;
    af.modifier  = 0;
    af.location  = 0;
    af.bitvector = 0;
    af.bitvector2= 0;
    affect_to_char( victim, &af );
    send_to_char( "You lose your direction sense.\n\r", victim );
    if ( ch != victim )
	act("$N has lost their direction sense.",ch,NULL,victim,TO_CHAR);
    return;

}

void spell_shroud( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    if( is_affected(victim, skill_lookup("major globe") ) )
    {
      send_to_char("You can't combine this with a globe spell.\n\r",ch);
      return;
    }

    if ( is_affected( victim, sn ) )
    {
	if (victim == ch)
	  send_to_char("You are already cloaked in a shroud of darkness.\n\r",ch);
	else
	  act("$N is already cloaked in a shroud of darkness.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    af.duration  = (sh_int)(level);
    af.location  = APPLY_AC;
    af.modifier  = -35;
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );
    act( "$n is cloaked in a shroud of darkness.", victim, NULL, NULL, TO_ROOM );
    send_to_char( "A shroud of darkness enfolds you in it's protection.\n\r", victim );
    return;
}

void spell_cone_of_cold( int sn, int level, CHAR_DATA *ch, void *vo )
{
   UNUSED_PARAM(vo);
   CHAR_DATA *vch;
   CHAR_DATA *vch_next;
   ROOM_INDEX_DATA *room = ch->in_room;


    send_to_char( "A cone of frost fans out from your hands!\n\r", ch );
    act( "A cone of frost fans out from $n's hands.", ch, NULL, NULL, TO_ROOM );

    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
      vch_next = vch->next_in_room;

      if ( !is_safe_spell(ch,vch,true) )
      {
          if ( vch != ch )
          {
              damage(ch,vch,dice(level/2,6),sn,DAM_COLD);
              if ( gone_after_blow( ch, room ) )
                  return;  /* the caster fell */
          }
      }

    }
   return;
}


void spell_embalm( int sn, int level, CHAR_DATA *ch, void *vo )
{
  UNUSED_PARAM(sn);
  UNUSED_PARAM(level);
  OBJ_DATA *obj = (OBJ_DATA *) vo;
  char buf[MAX_STRING_LENGTH];
  int part = 0;
  int count;

  for( count = 10; count < 17; count++ )
  {
    if(obj->pIndexData->vnum == count)
    {
      part = count;
      break;
    }
  }

  if(part == 0 )
  {
    send_to_char("There is nothing here that you can embalm.\n\r",ch);
    return;
  }

  if(obj->timer > 0 && obj->timer < 30)
  {
    snprintf(buf, sizeof buf,"%s throws a strange powder on the %s.",
	   ch->name,obj->short_descr ? obj->short_descr : obj->name);
    act( buf, ch, NULL, NULL, TO_ROOM );
    snprintf(buf, sizeof buf,"The powder is quickly absorbed by the %s.",
	   obj->short_descr ? obj->short_descr : obj->name);
    act( buf, ch, NULL, NULL, TO_ROOM );

    snprintf(buf, sizeof buf,"You throw a preservative powder on the %s, which is quickly absorbed.",
	   obj->short_descr ? obj->short_descr : obj->name);
    act( buf, ch, NULL, NULL, TO_CHAR );
    obj->timer = sh_int_clamp( obj->timer + 5 );
    SET_BIT( obj->extra_flags, ITEM_EMBALMED );
  }
  else
    send_to_char("You can't preserve it any more than it already is!\n\r",ch);

  return;

}

/* Meteor swarm recoded on 2/25/99 - Rico */
void spell_meteor_swarm( int sn, int level, CHAR_DATA *ch, void *vo )
{
     UNUSED_PARAM(vo);
     CHAR_DATA *gch, *vch;
   int count2,count3;

    send_to_char( "Meteors explode from your hands!\n\r", ch );
    act( "Meteors explode from $n's outstretched palms.", ch, NULL, NULL, TO_ROOM );


    vch = ch->in_room->people;

    count2 = 0;
    count3 = 0;

    /* count up the mobs/players in the room, 3 meteors per */
    for ( gch = vch; gch != NULL; gch = gch->next_in_room )
       count3 += 3;

    /* Don't give too many attacks, 12 is plenty */
    if (count3 > 12)
       count3 = 12;

      {
      CHAR_DATA *gch_next;
      for ( gch = vch; gch != NULL; gch = gch_next )
      {
        gch_next = gch->next_in_room;  /* save before possible extraction */
                            /*fix?*/
        if ( gch != ch && !is_safe_spell(ch,gch,true) && gch->in_room == ch->in_room)
        {
           ROOM_INDEX_DATA *struck_in = ch->in_room;

           /* For some randomness, lets subtract 1 meteor 15% of the time */
           if (number_percent() > 85)
             count3--;

           /* Do 4 attacks at most per mob, then go to the next mob. This
              stopped at damage()'s result, which is true of every blow
              that lands, so each target took one meteor of its four
              (audit, 2026-10-22). Gone means dead or moved. */
           while( count2 < 4 && count3 > 0 && gch->in_room == ch->in_room)
           {
             if(saves_spell(level,gch) )
               damage(ch,gch,dice(level,5),sn,DAM_FIRE);
             else
               damage(ch,gch,dice(level,7),sn,DAM_FIRE);
             count2++;
             count3--;
             if ( gone_after_blow( gch, struck_in ) )
               break;
             /* The caster gone with the blow (a reflection, a damage
                shield): no more meteors (review, Dec 4, 2026). */
             if ( gone_after_blow( ch, struck_in ) )
               return;
           }

           if (count3 < 1)
             break;

           /* The next in the room may have gone with the meteors. */
           if ( gch_next != NULL && !still_in_room( gch_next, struck_in ) )
             break;

           count2 = 0;

        }
      }
      }
   return;
}


/* Fixed trap the soul recoded from the original trap the soul code by Ricochet on
   10/1/97.  Look at the do_open function in act_move.c for the rest of the code */

void spell_trap_the_soul_fixed(int sn,int level, CHAR_DATA *ch, void *vo)
{

  UNUSED_PARAM(sn);
  CHAR_DATA *victim = (CHAR_DATA *) vo;
  OBJ_DATA *obj;
  bool found=false;
  char buf[MAX_STRING_LENGTH];

      /* Nothing of Hyrule's is bottled (review, 2026-11-10): a guardian
         went with its key, its shutters read the room as clear, no
         clear-room reward came, and the bottle let a copy loose anywhere.
         Said before the roll, as charm says it. */
      if ( IS_NPC(victim) && hyrule_native( victim ) )
      {
        act( "$N's soul is bound to Hyrule; no bottle will hold it.",
             ch, NULL, victim, TO_CHAR );
        return;
      }

      /* Nor a dungeon run's creature (mob protection, Dec 2, 2026): a
         bottled boss left the world and the run paid its completion. */
      if ( dungeon_creature_kept( ch, victim,
             "$N's soul is bound to the dungeon; no bottle will hold it." ) )
        return;

      /* is_protected_npc too: the training dummy stands in an arena, which
         is_safe_spell waves through, and bottling it carried it out of the
         yard; a quest master or a no-kill mobile bottled is gone, and a
         unique one comes back twice -- the reset and the bottle. */
      if(!IS_NPC(victim) || is_safe_spell(ch,victim,false) ||
       is_protected_npc(victim) ||
       saves_spell(level,victim) || IS_SET(victim->act, ACT_AGGRESSIVE) ||
       victim->fighting != NULL)
      {
        send_to_char("Spell failed.\n\r",ch);
        return;
      }

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc == WEAR_NONE
        &&   can_see_obj( ch, obj )
        &&   obj->item_type == ITEM_SOUL_CONTAINER
        &&   obj->trapped == NULL
        &&   obj->value[3] == 0 )
        {
          found = true;
          break;
        }
    }

    if (!found)
    {
        send_to_char("You have no empty soul container to put them in.\n\r",ch);
        return;
    }

    if ( victim->fighting != NULL)
    {
        send_to_char("Spell failed.\n\r",ch);
        return;
    }


    if (IS_SET(victim->act,ACT_AGGRESSIVE))
    {
	send_to_char("Spell failed.\n\r",ch);
        return;
    }

    if (victim->level > ch->level)
    {
        send_to_char("Spell failed.\n\r",ch);
        return;
    }

    if(found)
     {
      act("$N screams as $e is sucked into $p!",ch,obj,victim,TO_NOTVICT);
      act("$N screams as $e is sucked into $p!",ch,obj,victim,TO_CHAR);
      act("You scream as you are sucked into $p!",ch,obj,victim,TO_VICT);
      obj->value[3] = victim->pIndexData->vnum;
      free_string(obj->short_descr);
      snprintf(buf, sizeof buf,"a bottle containing essence of %s",victim->name);
      obj->short_descr = str_dup(buf);
      free_string(obj->description);
      snprintf(buf, sizeof buf,"A bottle containing essence of %s is here.",victim->name);
      obj->description = str_dup(buf);
      extract_char(victim, true);
      if ( !IS_NPC(ch) )
        save_char_obj(ch);
     }
    else
      send_to_char("Nothing happens.\n\r",ch);
   return;
}



void spell_fire_shield( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

  if( is_affected( victim, sn )
  ||  IS_AFFECTED2(victim, AFF2_FLAMING_HOT)
  ||  IS_AFFECTED2(victim, AFF2_FLAMING_COLD) )
    {
	if (victim == ch)
	  send_to_char("You are already enveloped in flames.\n\r",ch);
	else
	  act("You can't cast this spell on $N.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
      af.duration  = ch->level;
    else
      af.duration  = (sh_int)(dice(10,2) + 5);
    af.location  = 0;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = AFF2_FLAMING_HOT;
    affect_to_char( victim, &af );
    act( "$n shouts 'FLAME ON!' and bursts into flames.", victim,
	  NULL, NULL, TO_ROOM );
    send_to_char( "You are enveloped in an aura of molten flame!\n\r", victim );
    return;
}

void spell_frost_shield( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

  if( is_affected( victim, sn )
  ||  IS_AFFECTED2(victim, AFF2_FLAMING_HOT)
  ||  IS_AFFECTED2(victim, AFF2_FLAMING_COLD) )
    {
	if (victim == ch)
	  send_to_char("You are already enveloped in frost.\n\r",ch);
	else
	  act("You can't cast this spell on $N.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_IMMORTAL(ch) )
    af.duration  = ch->level;
    else
    af.duration  = (sh_int)(dice(10,2) + 5);
    af.location  = 0;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = AFF2_FLAMING_COLD;
    affect_to_char( victim, &af );
    act( "$n shouts 'ICE ICE BABY!' and bursts into frozen flames.", victim,
	  NULL, NULL, TO_ROOM );
    send_to_char( "You are enveloped in an aura of frozen flame!\n\r", victim );
    return;
}

void spell_death_shroud( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

  if( is_affected( victim, sn )
  ||  IS_AFFECTED2(victim, AFF2_FLAMING_HOT)
  ||  IS_AFFECTED2(victim, AFF2_FLAMING_COLD) )
    {
	if (victim == ch)
	  send_to_char("You are already surrounded by dark flames.\n\r",ch);
	else
	  act("You can't cast this spell on $N.",ch,NULL,victim,TO_CHAR);
	return;
    }
    af.type      = (sh_int)(sn);
    af.level     = (sh_int)(level);
    if(IS_NPC(ch) )
      af.duration  = (sh_int)(dice(10,2) + 5);
    else
      af.duration  = (sh_int)(level/15 + 1);
    af.location  = 0;
    af.modifier  = 0;
    af.bitvector = 0;
    if(number_percent () > 60)
       af.bitvector2 = AFF2_FLAMING_COLD;
    else
       af.bitvector2 = AFF2_FLAMING_HOT;
    affect_to_char( victim, &af );
    act( "$n's chants, 'Harm those who would harm me.'", victim,
	  NULL, NULL, TO_ROOM );
    send_to_char( "You an aura of dark flames surrounds you.\n\r", victim );
    return;
}


void spell_detect_traps( int sn, int level, CHAR_DATA *ch, void *vo )
{
  UNUSED_PARAM(sn);
  UNUSED_PARAM(level);
  UNUSED_PARAM(vo);
  int door;
  OBJ_DATA *obj;
  bool found = false;
  EXIT_DATA *pexit;
  char buf[MAX_STRING_LENGTH];
  char direction[MAX_STRING_LENGTH];

     for ( door = 0; door <= 9; door++ )
     {
       switch ( door )
       {
        case 0:  toc_strlcpy( direction, "north", sizeof(direction));
        break;
        case 1:  toc_strlcpy( direction, "east", sizeof(direction));
        break;
        case 2:  toc_strlcpy( direction, "south", sizeof(direction));
        break;
        case 3:  toc_strlcpy( direction, "west", sizeof(direction));
        break;
        case 4:  toc_strlcpy( direction, "up", sizeof(direction));
        break;
        case 5:  toc_strlcpy( direction, "down", sizeof(direction));
        break;
        case 6:  toc_strlcpy( direction, "northeast", sizeof(direction));
        break;
        case 7:  toc_strlcpy( direction, "northwest", sizeof(direction));
        break;
        case 8:  toc_strlcpy( direction, "southeast", sizeof(direction));
        break;
        case 9:  toc_strlcpy( direction, "southwest", sizeof(direction));
        break;
       }

         if ( ( pexit = ch->in_room->exit[door] ) != NULL
             && IS_SET(pexit->exit_info, EX_ISDOOR)
             && IS_SET(pexit->exit_info, EX_TRAPPED) )
             {
              snprintf(buf, sizeof buf,
                       "There is a trap on the %.200s to the %.32s!\n\r",
                       pexit->keyword,
                       direction);
	     send_to_char(buf,ch);
	     found = true;
	   }
     }

    for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
    {
	if ( can_see_obj( ch, obj ) )
	{
	 if ( obj->item_type == ITEM_CONTAINER
	  &&  IS_SET(obj->value[1], CONT_TRAPPED) )
	  {
	    act( "$p is trapped!", ch,  obj, NULL, TO_CHAR );
	    found = true;
	  }
	}

    }

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( can_see_obj( ch, obj ) )
	{
	 if ( obj->item_type == ITEM_CONTAINER
	  &&  IS_SET(obj->value[1], CONT_TRAPPED) )
	  {
	    act( "$p you hold is trapped!", ch, obj, NULL, TO_CHAR );
	    found = true;
	  }
	}
    }

    /* A random dungeon's corridor traps, here and a step away. */
    if ( dungeon_events_detect_traps( ch ) )
      found = true;

    if(!found)
      send_to_char("Your magic revealed no traps.\n\r",ch);
    return;
}


void spell_stinking_cloud( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    ROOM_AFF_DATA *raf;
    CHAR_DATA *gch;
    CHAR_DATA *gch_next;

    if(ch->in_room->affected != NULL)
    {
       send_to_char("Nothing seems to happen.\n\r",ch);
       return;
    }

    raf             = alloc_mem(sizeof(*raf) );
    raf->room       = ch->in_room;
    raf->timer      = (sh_int)(dice(1,3));
    raf->type       = 1;
    raf->level      = ch->level;
    raf->name       = "stinking cloud";
    raf->bitvector  = AFF_POISON;
    raf->bitvector2 = 0;
    raf->modifier   = -2;
    raf->location   = APPLY_HITROLL;
    raf->duration   = (sh_int)(dice(1,4));
    raf->aff_exit   = 10;
    raf->dam_dice   = 2;
    raf->dam_number = 8;
    ch->in_room->affected = raf;
    affect_to_room(ch->in_room, ch->in_room->affected);

    send_to_char("You call forth noxious fumes from the bowels of the earth.\n\r",ch);
    act("$n shouts out, 'Lords of the Earth! I beseach your aid! Guard my retreat!'",ch,NULL,NULL,TO_ROOM);
    act("$n call is heard, and noxious fumes rise out of the ground!",ch,NULL,NULL,TO_ROOM);

    for ( gch = ch->in_room->people; gch != NULL; gch = gch_next )
    {
       gch_next = gch->next_in_room;
       if(gch == ch)
         continue;
       room_affect(gch, ch->in_room, 10);
    }
    return;
}

/*
 * A pocket room for ROPE TRICK and HAVEN (review, 2026-11-27). Both used to
 * allocate the room before looking for a free vnum -- a failed search
 * leaked it -- and hang the way back on ch->in_room, which for HAVEN is the
 * room the group left when the caster was not pulled in with them. Now the
 * vnum is found first, and the room owns its one exit, down to `origin`:
 * extract_room (handler.c), which only pocket rooms reach, frees it with
 * the room. The exit's keyword and description are empty literals, never
 * freed. NULL, and nothing made, when no vnum is free.
 */
static ROOM_INDEX_DATA *pocket_room_new( ROOM_INDEX_DATA *origin )
{
    ROOM_INDEX_DATA *pRoomIndex;
    EXIT_DATA *pexit;
    int attempts, vnum = 0, iHash;

    for ( attempts = 0; attempts < 1000; attempts++ )
    {
        vnum = number_range( 1, 30000 );
        if ( get_room_index( vnum ) == NULL )
            break;
        vnum = 0;
    }
    if ( vnum == 0 )
        return NULL;

    pRoomIndex = alloc_mem( sizeof(*pRoomIndex) );
    memset( pRoomIndex, 0, sizeof(*pRoomIndex) );
    pRoomIndex->area        = new_area;
    pRoomIndex->vnum        = vnum;
    pRoomIndex->name        = str_dup( "In a pocket dimension.\n\r" );
    pRoomIndex->description = str_dup( "You stand in a misty room out of phase with the world.\n\r" );

    pexit = alloc_mem( sizeof(*pexit) );
    memset( pexit, 0, sizeof(*pexit) );
    pexit->description = "";
    pexit->keyword     = "";
    pexit->u1.to_room  = origin;
    pRoomIndex->exit[DIR_DOWN] = pexit;

    iHash                  = vnum % MAX_KEY_HASH;
    pRoomIndex->next       = room_index_hash[iHash];
    room_index_hash[iHash] = pRoomIndex;
    return pRoomIndex;
}

static void pocket_room_affect( ROOM_INDEX_DATA *pRoomIndex, CHAR_DATA *ch, int timer,
                                char *name )
{
    ROOM_AFF_DATA *raf = alloc_mem( sizeof(*raf) );

    memset( raf, 0, sizeof(*raf) );
    {
        /* Tests only: how many ticks a pocket lasts. */
        const char *env = getenv( "TOC_POCKET_TICKS" );
        int ticks;

        if ( env != NULL && parse_int( env, 1, 999, &ticks ) )
            timer = ticks;
    }
    raf->room       = pRoomIndex;
    raf->timer      = (sh_int) timer;
    raf->type       = EXTRA_DIMENSIONAL;
    raf->level      = ch->level;
    raf->name       = name;
    raf->aff_exit   = 10;
    pRoomIndex->affected = raf;
    affect_to_room( pRoomIndex, raf );
    SET_BIT(pRoomIndex->room_flags, ROOM_MANA_REGEN);
    SET_BIT(pRoomIndex->room_flags, ROOM_SAFE);
    SET_BIT(pRoomIndex->room_flags, ROOM_NO_RECALL);
}

/* Whether a pocket may be made from here: not from a pocket, a jail or a
   room that holds you (quitting in the pocket loads you in Limbo, which
   allows recall). */
static bool pocket_room_allowed( CHAR_DATA *ch )
{
    if ( ch->in_room->affected != NULL && ch->in_room->affected->type == EXTRA_DIMENSIONAL )
    {
      send_to_char( "You failed.\n\r", ch );
      return false;
    }
    /* A pocket room is a room outside the cell: refused before one is
       made, never abandoned by the sentence (jail.c). */
    if ( jail_refuses( ch ) )
      return false;
    if ( IS_SET(ch->in_room->room_flags, ROOM_JAIL)
    ||   IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL) )
    {
      send_to_char( "The walls here hold too tight to fold.\n\r", ch );
      return false;
    }
    return true;
}

void spell_rope_trick( int sn, int level, CHAR_DATA *ch, void *vo )
{
    ROOM_INDEX_DATA *pRoomIndex, *origin;

    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    if ( !pocket_room_allowed( ch ) )
      return;
    origin = ch->in_room;
    if ( ( pRoomIndex = pocket_room_new( origin ) ) == NULL )
    {
      send_to_char( "The magic fails to find a suitable dimension.\n\r", ch );
      return;
    }

    /* The way back is the pocket's down exit and nothing else. It was
       kept in was_in_room, the idle void's return pointer, which nothing
       cleared: the caster was never sent to the void again that session,
       and a reconnect was greeted as a return from it. */
    char_from_room(ch);
    char_to_room(ch,pRoomIndex);

    /* A ridden mount goes where its rider goes. The rider used to vanish
       into the pocket alone, still flagged as riding a mount left behind. */
    if ( !IS_NPC(ch) && ch->pcdata->mounted && ch->pet != NULL
    &&   ch->pet->in_room == origin )
    {
      char_from_room( ch->pet );
      char_to_room( ch->pet, pRoomIndex );
    }

    pocket_room_affect( pRoomIndex, ch, 1 + dice(2,2), "rope trick" );

    send_to_char("You throw a rope into the air and climb up it.\n\r",ch);
    act("$n throws a rope in the air, climbs up it, and is gone!",ch,NULL,NULL,TO_ROOM);
    do_look(ch,"auto");
}

void spell_haven( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *gch, *gch_next;
    ROOM_INDEX_DATA *pRoomIndex, *in_room;

    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    if ( !pocket_room_allowed( ch ) )
      return;
    in_room = ch->in_room;
    if ( ( pRoomIndex = pocket_room_new( in_room ) ) == NULL )
    {
      send_to_char( "The magic fails to find a suitable haven.\n\r", ch );
      return;
    }

    act("$n says, 'Rulers of the elemental planes, hear my plea!'",ch,NULL,NULL,TO_ROOM);
    act("'My companions and I are weary, and would seek a safe haven.'",ch,NULL,NULL,TO_ROOM);
    act("'Lend us but a small part of your vast holdings so we may rest.'",ch,NULL,NULL,TO_ROOM);

    for(gch = in_room->people; gch != NULL; gch = gch_next)
    {
      gch_next = gch->next_in_room;

      if(is_same_group(gch,ch) && !gch->fighting)
      {
	act("$n is pulled into a magical portal and is gone.",gch,NULL,NULL,TO_ROOM);
	char_from_room(gch);
	char_to_room(gch,pRoomIndex);
	do_look(gch,"auto");
      }
    }

    /* Riders bring their mounts, which the group pull can leave behind. */
    for ( gch = pRoomIndex->people; gch != NULL; gch = gch->next_in_room )
      if ( !IS_NPC(gch) && gch->pcdata->mounted && gch->pet != NULL
      &&   gch->pet->in_room == in_room )
      {
        char_from_room( gch->pet );
        char_to_room( gch->pet, pRoomIndex );
      }

    pocket_room_affect( pRoomIndex, ch, 2 + dice(3,2), "haven" );
    SET_BIT(pRoomIndex->room_flags, ROOM_HP_REGEN);
}

void spell_butcher( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    OBJ_DATA *corpse = (OBJ_DATA *) vo;
    OBJ_DATA *arm1 = NULL;
    OBJ_DATA *arm2 = NULL;
    OBJ_DATA *head = NULL;
    OBJ_DATA *leg1 = NULL;
    OBJ_DATA *leg2 = NULL;
    char buf[MAX_STRING_LENGTH];

    if(corpse->item_type != ITEM_CORPSE_NPC)
    {
	send_to_char( "You can't do this on players corpses!\n\r",ch);
	return;
    }

    act("$n pulls out a rusty cleaver and cuts into the corpse.",ch,NULL,NULL,TO_ROOM);
    act("You pull out a rusty cleaver and cut into the corpse.",ch,NULL,NULL,TO_CHAR);
    act("$n yells 'Praise the dark lords fresh body parts!'",ch,NULL,NULL,TO_ROOM);
    act("You yell 'Praise the dark lords fresh body parts!'",ch,NULL,NULL,TO_CHAR);


    arm1 = create_object( get_obj_index( OBJ_VNUM_SLICED_ARM ), 0 );
    snprintf( buf, sizeof(buf), "A surgically removed arm" );
    free_string( arm1->short_descr );
    arm1->short_descr = str_dup( buf );
    snprintf( buf, sizeof(buf), "A surgically removed arm waits to serve %s", ch->name );
    free_string( arm1->description );
    arm1->description = str_dup( buf );
    obj_to_room( arm1, ch->in_room );
    arm1->timer = 250;
    arm2 = create_object( get_obj_index( OBJ_VNUM_SLICED_ARM ), 0 );
    snprintf( buf, sizeof(buf), "A surgically removed arm" );
    free_string( arm2->short_descr );
    arm2->short_descr = str_dup( buf );
    snprintf( buf, sizeof(buf), "A surgically removed arm waits to serve %s", ch->name );
    free_string( arm2->description );
    arm2->description = str_dup( buf );
    obj_to_room( arm2, ch->in_room );
    arm2->timer = 250;
    leg1 = create_object( get_obj_index( OBJ_VNUM_SLICED_LEG ), 0 );
    snprintf( buf, sizeof(buf), "A surgically removed leg" );
    free_string( leg1->short_descr );
    leg1->short_descr = str_dup( buf );
    snprintf( buf, sizeof(buf), "A surgically removed leg waits to serve %s", ch->name );
    free_string( leg1->description );
    leg1->description = str_dup( buf );
    obj_to_room( leg1, ch->in_room );
    leg1->timer = 250;
    leg2 = create_object( get_obj_index( OBJ_VNUM_SLICED_LEG ), 0 );
    snprintf(buf, sizeof buf,"A surgically removed leg" );
    free_string( leg2->short_descr );
    leg2->short_descr = str_dup( buf );
    snprintf(buf, sizeof buf,"A surgically removed leg waits to serve %s", ch->name );
    free_string( leg2->description );
    leg2->description = str_dup( buf );
    obj_to_room( leg2, ch->in_room );
    leg2->timer = 250;
    head = create_object( get_obj_index( OBJ_VNUM_SEVERED_HEAD ), 0 );
    snprintf( buf, sizeof(buf), "A surgically removed head" );
    free_string( head->short_descr );
    head->short_descr = str_dup( buf );
    snprintf( buf, sizeof(buf), "A surgically removed head grins at %s", ch->name );
    free_string( head->description );
    head->description = str_dup( buf );
    obj_to_room( head, ch->in_room );
    head->timer = 250;
    spill_corpse( corpse );
    extract_obj( corpse );
    return;
}

void spell_bewitch_weapon( int sn, int level, CHAR_DATA *ch, void *vo )
{

    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);

    OBJ_DATA *obj = (OBJ_DATA *) vo;

    if ( obj->wear_loc != -1 )
    {
	send_to_char("You must be carrying this item to curse it.\n\r",ch);
	return;
    }

    if ( obj->level > ch->level )
    {
	send_to_char("The weapon resists your curse!\n\r",ch);
	return;
    }

    if ( obj->item_type != ITEM_WEAPON )
    {
	send_to_char("It has to be a weapon.\n\r",ch);
	return;
    }

    if( IS_SET(obj->extra_flags, ITEM_NOREMOVE ) )
    {
	send_to_char("This item is bewitched already!\n\r",ch);
	return;
    }

    act("$n begins a low rumbling chant..",ch, NULL,NULL,TO_ROOM);
    act("You begin a low rumbling chant.",ch,NULL,NULL,TO_CHAR);
    act("Suddenly black mists form over the weapon.",ch,NULL,NULL,TO_ROOM);
    act("Suddenly black mists form over the weapon.",ch,NULL,NULL,TO_CHAR);
    act("$n screams 'AIGEN BALTHEMEL CIOR!!",ch,NULL,NULL,TO_ROOM);
    act("You scream words of power!",ch,NULL,NULL,TO_CHAR);
    act("A sharp blast of lightning blinds you, but you see the weapon glow.",
	 ch, NULL, NULL, TO_ROOM );
    act("A sharp blast of lightning blinds you, but you see the weapon glow.",
	 ch, NULL, NULL, TO_CHAR );

    SET_BIT(obj->extra_flags, ITEM_NOREMOVE );

    return;

}

void spell_divine_intervention( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    CHAR_DATA *gch;

    if( ch->mana < 130 )
    {
	send_to_char("You failed.\n\r",ch);
	return;
    }

    act("$n falls to their knees and gestures at the sky",
	 ch,NULL,NULL,TO_ROOM);
    act("You fall to your knees and open your arms towards the sky.",
	 ch,NULL,NULL,TO_CHAR);
    act("Suddenly the sky breaks open and a shaft of light strikes you!",
	 ch, NULL, NULL, TO_ROOM);
    act("You are suddenly enveloped in a brillant shaft of light!",
	 ch, NULL, NULL, TO_CHAR);
    act("$n yells 'Let the stream of life HEAL! these mortal shells.'",
	 ch, NULL, NULL, TO_ROOM);
    act("You yell 'Let the stream of life HEAL! these mortal shells.'",
	 ch, NULL, NULL, TO_CHAR);

    ch->mana = 0;

    for( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
    	if(!is_same_group(gch, ch))
	  continue;

    gch->hit = gch->max_hit;
    gch->move = gch->max_move;

    gch->position = POS_RESTING;

    }

    act("You fall to the ground exausted.",ch,NULL,NULL,TO_ROOM);
    act("You fall to the ground exausted.",ch,NULL,NULL,TO_CHAR);

    return;

}

/*
 * Balls nasty area dispel magic for necromancer
 */

void spell_neutrality_field( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    CHAR_DATA *vch;
    CHAR_DATA *vch_next;
    int sn2;

    sn2 = skill_lookup("dispel magic");
    if ( sn2 < 0 )
        return;

    if( ch->position != POS_FIGHTING )
    {
	send_to_char("You may only cast this in combat.\n\r",ch);
	return;
    }

    act("A wave of black energy flys from your hand.",ch,NULL,NULL,TO_CHAR);
    act("The room becomes dim and suffocating.",ch,NULL,NULL,TO_ROOM);


    for ( vch = ch->in_room->people; vch != NULL; vch = vch_next )
    {
	vch_next = vch->next_in_room;
	if(!is_safe_spell(ch,vch,true))
	{
	    vo = (void *)vch;
	    (*skill_table[sn2].spell_fun) (sn2, ch->level, ch, vo );
	}
    }
    return;
}

void spell_shock_sphere( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;

    act("A glowing ball of electrical energy flys from $n's hand!",
	 ch,NULL,NULL,TO_ROOM);
    act("A glowing ball of electrical energy flys from your hand!",
	 ch,NULL,NULL,TO_CHAR);
    act("It strikes $N and they jiggle and shake.",ch,NULL,victim,TO_ROOM);
    act("It strikes $N and they jiggle and shake.",ch,NULL,victim,TO_CHAR);

    damage( ch, victim, dice(level, 5)+ level, sn, DAM_LIGHTNING );
    return;

}

void spell_ghostly_presence( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(vo);
    AFFECT_DATA af;

    if( IS_AFFECTED2( ch, AFF2_GHOST ) )
    {
	send_to_char("You are already affected by this spell.\n\r",ch);
	return;
    }

    af.type = (sh_int)(sn);
    af.level		= (sh_int)(level);
    af.duration		= (sh_int)(dice(2,2) + 1);
    af.location		= APPLY_NONE;
    af.modifier		= 0;
    af.bitvector	= 0;
    af.bitvector2	= AFF2_GHOST;
    affect_to_char( ch, &af );
    act("$n chants 'To the great lords of the dead'",ch,NULL,NULL,TO_ROOM );
    act("You chant 'To the great lords of the dead'",ch,NULL,NULL,TO_CHAR );
    act("$n chants 'Protect this body from earthly dread'",ch,NULL,NULL,TO_ROOM);
    act("You chant 'Protect this body from earthly dread'",ch,NULL,NULL,TO_CHAR);
    act("$n chants 'Make this form which was alive'",ch,NULL,NULL,TO_ROOM);
    act("You chant 'Make this form which was alive'",ch,NULL,NULL,TO_CHAR);
    act("$n chants 'Appear to be the living dead!'",ch,NULL,NULL,TO_ROOM);
    act("You chant 'Appear to be the living dead!'",ch,NULL,NULL,TO_CHAR);
    act("$n's body fades and becomes ghostly in apperance.",ch,NULL,NULL,TO_ROOM);
    act("Your body fades and becomes ghostly in apperance.",ch,NULL,NULL,TO_CHAR);

    return;
}

/* spells for spec_beholder and spec_deathknight */

void spell_death_ray( int sn, int level, CHAR_DATA *ch, void *vo )
{
    UNUSED_PARAM(sn);
    UNUSED_PARAM(level);
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    char buf[MAX_STRING_LENGTH];

    if(victim == NULL)
 	return;

    if(victim == ch)
    {
	send_to_char("Trying to kill yourself pretty silly!\n\r",ch);
	return;
    }

    if(victim->level == MAX_LEVEL) {
	snprintf(buf, sizeof buf," %s",ch->name);
	do_slay(victim,buf);
	return;
    }
    send_to_char("A sickly ray of green light flys from your hand!\n\r",ch);
    act("A sickly ray of green light flys from $n's hand and strikes you!",
	 ch,NULL,NULL,TO_VICT);
    act("A sickly ray of green light flys from $n's hand and strikes $N!",
	 ch,NULL,victim,TO_ROOM);
    if ( hyrule_defies_instant_death( victim ) )
    {
        act("$n staggers in the green light, but does not fall!",
            victim,NULL,NULL,TO_ROOM);
        raw_kill(ch,victim);
        return;
    }
    act("$n screams and dies!",victim,NULL,NULL,TO_ROOM);
    achievement_record_event(victim, ACHIEVEMENT_EVENT_DEATH_RAY, true);
    raw_kill(ch,victim);
    return;
}

void spell_cause_madness( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    AFFECT_DATA af;

    /*
     * Hoisted from further down, where it sat after three dereferences of
     * this same pointer and so could never have fired. TAR_CHAR_DEFENSIVE
     * targeting means vo is the caster when no target is named, so NULL is
     * not reachable today -- but a guard placed after the dereferences it is
     * meant to protect is worse than no guard at all.
     */
    if ( victim == NULL )
        return;

    if( IS_NPC(victim) )
    {
	send_to_char("You cannot cast this on NPC's.\n\r",ch);
	return;
    }

    if( IS_AFFECTED2( victim, AFF2_MADNESS ) )
    {
	if(victim == ch)
	{
	    send_to_char("You are mad enough already.\n\r",ch);
	    return;
	}
	else
	{
	    send_to_char("They are pretty mad already.\n\r",ch);
	    return;
	}
    }

	if(victim == ch)
	{
	    send_to_char("You cannot cast this spell on yourself.\n\r",ch);
	    return;
	}

    af.type		= (sh_int)(sn);
    af.level		= (sh_int)(level);
    af.duration		= 10;
    af.location		= APPLY_INT;
    af.modifier		= -3;
    af.bitvector	= 0;
    af.bitvector2	= AFF2_MADNESS;
    affect_to_char(victim, &af);
    act("$n falls to the ground clutching their head in pain!",
		victim,NULL,NULL,TO_ROOM);
    act("You fall to the ground clutching your head in pain!",
		victim, NULL, NULL, TO_CHAR);
    act("$n gets up with a insane gleam in their eyes",
		victim,NULL,NULL,TO_ROOM);
    act("You get up from the ground and feel quite insane.",
		victim,NULL,NULL,TO_CHAR);
    return;
}

/*

*/


/*
 * FARSLAY -- a god's version of the rite: it never misses and never
 * backfires, save on Killuminati, who turns it back on the caster.
 */
void do_farslay( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "Farslay whom?\n\r", ch );
        return;
    }
    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
        send_to_char( "They are not in this world.\n\r", ch );
        return;
    }
    if ( victim == ch )
    {
        send_to_char( "You cannot farslay yourself.\n\r", ch );
        return;
    }

    if ( is_creator_in_person( victim ) )
    {
        divine_ward_backfire( ch, victim );
        return;
    }

    /* The creator's ward turns it back; anyone else who outranks the
       caller -- trust 71 -- is simply out of reach (review, 2026-10-23). */
    if ( !IS_NPC(victim) && rank_protects( ch, victim ) )
    {
        send_to_char( "They outrank you.\n\r", ch );
        return;
    }

    act( "Farslayer howls across the world and finds $N!", ch, NULL, victim, TO_CHAR );
    act( "Farslayer howls across the world and finds $N!", ch, NULL, victim, TO_ROOM );
    if ( victim->in_room != NULL )
    {
        act( "Farslayer does UNSPEAKABLE things to $n!", victim, NULL, NULL, TO_ROOM );
        send_to_char( "Farslayer does UNSPEAKABLE things to you!\n\r", victim );
        act( "$n is DEAD!!", victim, NULL, NULL, TO_ROOM );
        send_to_char( "You have been KILLED!!\n\r\n\r", victim );
    }
    dungeon_boss_before_instant_kill( victim ); /* a boss's tenth: of this */
    victim->hit = 1;
    victim->mana = 1;
    victim->move = 1;
    snprintf( buf, sizeof buf, "%s farslew %s.", ch->name, victim->name );
    wizinfo( buf, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
    log_string( buf );
    if ( !IS_NPC(victim) )
        achievement_record_event( victim, ACHIEVEMENT_EVENT_FARSLAYED, true );
    raw_kill( ch, victim );
}
