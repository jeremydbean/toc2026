/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/

/* do_dns needs getaddrinfo and friends. They are hidden under the strict
   -std=c17 the CMake build uses unless the feature macros are set before
   any header is pulled in -- comm.c does the same for the same reason. */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#if defined(macintosh)
#include <types.h>
#include <time.h>
#else
#include <sys/types.h>
#include <sys/time.h>
#include <sys/stat.h>   /* mkdir, for ANEW's built/ directory */
#include <dirent.h>
#endif
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <stdlib.h>
#include <ctype.h>
#include <unistd.h>
#include <limits.h>
/* do_dns: address parsing and resolver lookups. */
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include "merc.h"
#include "dungeon.h"
#include "holiday_rules.h"
#include "interp.h"
#include "magic.h"
#include "dnsasync.h"
#include "db.h"

/* macOS hides NI_MAXHOST under _POSIX_C_SOURCE; comm.c does the same. */
#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif

#pragma GCC diagnostic ignored "-Wcomment"
#pragma GCC diagnostic ignored "-Wformat-truncation"

static int16_t clamp_sh_int( int value )
{
    if ( value > SHRT_MAX )
        return SHRT_MAX;

    if ( value < SHRT_MIN )
        return SHRT_MIN;

    return (int16_t) value;
}

/* command procedures needed */
DECLARE_DO_FUN(do_rstat         );
DECLARE_DO_FUN(do_mstat         );
DECLARE_DO_FUN(do_ostat         );
DECLARE_DO_FUN(do_rset          );
DECLARE_DO_FUN(do_rlink         );
DECLARE_DO_FUN(do_rsave         );

/* The area rooms made with `goto <unused vnum>' land in. */
extern AREA_DATA *      new_area;
extern AREA_DATA *      area_first;
extern AREA_DATA *      area_last;
extern int              top_exit;
extern char * const     dir_name[];
extern const int16_t    rev_dir[];
DECLARE_DO_FUN(do_mset          );
DECLARE_DO_FUN(do_oset          );
DECLARE_DO_FUN(do_sset          );
DECLARE_DO_FUN(do_mfind         );
DECLARE_DO_FUN(do_ofind         );
DECLARE_DO_FUN(do_slookup       );
DECLARE_DO_FUN(do_mload         );
DECLARE_DO_FUN(do_oload         );
DECLARE_DO_FUN(do_force         );
DECLARE_DO_FUN(do_quit          );
DECLARE_DO_FUN(do_save          );
DECLARE_DO_FUN(do_look          );
DECLARE_DO_FUN(do_force         );
DECLARE_DO_FUN(do_run		);
DECLARE_DO_FUN(do_drop          );
DECLARE_DO_FUN(do_forcesave     );
DECLARE_DO_FUN(do_resetpass     );

extern const WERE_FORM were_types[];


/*
 * Local functions.
 */
ROOM_INDEX_DATA *       find_location   args( ( CHAR_DATA *ch, char *arg ) );
void edit_name( CHAR_DATA *ch, char *argument );
void edit_desc( CHAR_DATA *ch, char *argument );
void edit_exit( CHAR_DATA *ch, char *argument );
extern	char 	*initial	args( ( const char *str ) );

/*
 * Whether rank shields a player from the staff member acting on them: the
 * commands that move, disconnect, empower or rewrite a player refuse then
 * (code review, 2026-12-01). The rule is rank_protects's -- an equal rank
 * is protected below implementor, implementors may act on their peers, and
 * nobody but the founder acts on the founder -- asked of the player
 * behind a switched mobile. It compared with `>` at first, so equal-rank
 * staff could DISCONNECT, TRANSFER or DRAG each other (review,
 * 2026-12-01). A mobile nobody is in is never shielded, and neither is
 * the caller's own body.
 */
/* Also ORACLE BAN and ALLOW (oracle.c). */
bool victim_outranks( CHAR_DATA *ch, CHAR_DATA *victim )
{
    CHAR_DATA *who;
    CHAR_DATA *me;

    if ( ch == NULL || victim == NULL || victim == ch )
        return false;
    who = ( victim->desc != NULL && victim->desc->original != NULL )
        ? victim->desc->original : victim;
    me = ( ch->desc != NULL && ch->desc->original != NULL )
        ? ch->desc->original : ch;
    if ( IS_NPC(who) || who == me )
        return false;
    return rank_protects( ch, who );
}

void do_explode( CHAR_DATA *ch, char *argument)
{
  char arg1[MAX_INPUT_LENGTH];
  char arg2[MAX_INPUT_LENGTH];
  ROOM_INDEX_DATA *pRoomIndex = NULL;
  MOB_INDEX_DATA  *pMobIndex;
  CHAR_DATA       *rch;
  CHAR_DATA       *rch_next;
  CHAR_DATA       *victim = NULL;
  OBJ_DATA        *container = NULL;
  OBJ_DATA        *obj_next;
  OBJ_DATA        *obj;
  bool found     = false;
  LIST_ITERATOR iter;

  argument = one_argument( argument, arg1 );
  argument = one_argument( argument, arg2 );

  if( arg1[0] == '\0')
  {
   send_to_char("What do you want to explode?\n\r",ch);
   return;
  }
  /* check to see if is explode container, and do if it is */
  if(is_name( arg1, "container" ) )
  {
    if( arg2[0] == '\0')
    {
	send_to_char("Syntax: explode container <container name>\n\r",ch);
	return;
    }
    /* check to see if ch has the container, and set as obj if is */
    if ( ( container = get_obj_carry( ch, arg2 ) ) == NULL )
    {
	send_to_char( "You do not have that item.\n\r", ch );
	return;
    }

    /* do the explode part */
    for ( obj = container->contains; obj != NULL; obj = obj_next )
    {
	obj_next = obj->next_content;

	obj_from_obj( obj );
	obj_to_char(obj,ch);

	{
	    int wiz_attempts;
	    for ( wiz_attempts = 0; wiz_attempts < 200 && !found; wiz_attempts++ )
	    {
	        pMobIndex = random_mob_index( );
	        if ( pMobIndex != NULL )
	        {
	            FOR_EACH_CHARACTER( iter, victim )
	            {
	                if ( IS_NPC(victim)
	                  && victim->in_room != NULL
	                  && (pMobIndex == victim->pIndexData ) )
	                 {
	                   found = true;
	                   break;
	                 }
	            }
	            if(found)
	                break;
	        }
	    }
	}

	  if( victim != NULL && (number_percent () > 99) )
	  {
	    obj_from_char(obj);
	    obj_to_char( obj, victim );
	  }
	  else
	  {
	    {
		int attempts;
		for ( attempts = 0; attempts < 200; attempts++ )
		{
		    pRoomIndex = random_room_index( );
		    if ( pRoomIndex != NULL )
			break;
		}
		if ( pRoomIndex == NULL )
		    pRoomIndex = get_room_index( ROOM_VNUM_TEMPLE );
	    }
	    obj_from_char(obj);
	    obj_to_room( obj, pRoomIndex );
	  }

    found = false;
    }
    act( "Your $p explodes!", ch, container, NULL, TO_CHAR );
    act( "$n's $p explodes!.", ch, container, NULL, TO_ROOM );
  }
  else
  {
   if(arg1[0] != '\0')
   {
    if(!is_name( arg1, "room" ) )
    {
	 send_to_char("Syntax: explode room\n\r",ch);
	 send_to_char("        explode container <container name>\n\r",ch);
	 return;
    }

    for (rch = ch->in_room->people; rch != NULL; rch = rch_next)
    {
	rch_next = rch->next_in_room;

	 if( IS_NPC(rch) )
	 {
	   {
		int attempts;
		for ( attempts = 0; attempts < 200; attempts++ )
		{
		    pRoomIndex = random_room_index( );
		    if ( pRoomIndex != NULL )
		    {
			char_from_room(rch);
			char_to_room(rch, pRoomIndex);
			rch = ch->in_room->people;
			break;
		    }
		}
	   }
	 }
    }

	act( "A vortex opens up and the monsters are whisked away!", ch,
	    NULL, NULL, TO_CHAR );
	act( "A vortex opens up and the monsters are whisked away!.", ch,
	    NULL, NULL, TO_ROOM );

   }
   else
   {
	 send_to_char("Syntax: explode room\n\r",ch);
	 send_to_char("        explode container <container name>\n\r",ch);
	 return;
   }
  }
 return;
}



/* equips a character */
/*
 * Fill one empty slot: with the starter item for it if one is in the pack
 * (a remort keeps its old school gear carried), else a new one. True when
 * the slot was filled. A slot already worn is left as it is, so OUTFIT
 * run again makes nothing.
 */
static bool outfit_slot( CHAR_DATA *ch, int wear, int vnum, bool free_item )
{
    OBJ_INDEX_DATA *proto;
    OBJ_DATA *obj;

    if ( get_eq_char( ch, wear ) != NULL )
	return false;
    /* No hand for a shield beside a two-handed weapon: the weapon is
       kept, and no shield is put on or made. */
    if ( wear == WEAR_SHIELD && !shield_hand_free( ch ) )
	return false;
    /* Only a copy WEAR would let them put on: a broken, hot, over-level
       or wrong-race one stays in the pack as it is, and the next match
       or a new one is used instead. */
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
	if ( obj->wear_loc == WEAR_NONE && obj->pIndexData != NULL
	&&   obj->pIndexData->vnum == vnum && can_see_obj( ch, obj )
	&&   wear_requirements_quiet( ch, obj ) )
	    break;
    if ( obj == NULL )
    {
	if ( ( proto = get_obj_index( vnum ) ) == NULL )
	    return false;
	obj = create_object( proto, -1 * ch->level );
	if ( free_item )
	    obj->cost = 0;
	obj_to_char( obj, ch );
    }
    equip_char( ch, obj, wear );
    return get_eq_char( ch, wear ) == obj;   /* equip_char can still refuse */
}

void do_outfit ( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    bool filled = false;

    if (ch->level > 5 || IS_NPC(ch))
    {
	send_to_char("Find it yourself!\n\r",ch);
	return;
    }

    /*
     * Slot by slot. This returned "You already have some equipment, put
     * it on." at the first carried item keyworded "sub" -- every school
     * item is -- so a remort carrying one old piece got no starter gear at
     * all, a new mage no dagger, and the weapon skill below was never
     * floored (remort report, 2026-10-21).
     */
    filled |= outfit_slot( ch, WEAR_LIGHT,  OBJ_VNUM_SCHOOL_BANNER, true );
    filled |= outfit_slot( ch, WEAR_BODY,   OBJ_VNUM_SCHOOL_VEST,   true );
    filled |= outfit_slot( ch, WEAR_SHIELD, OBJ_VNUM_SCHOOL_SHIELD, true );

    /*
     * A monk fights with bare hands: "monk basics" is hand to hand and
     * nothing else, and unarmed damage has a monk formula of its own.
     * Handing one the class table's dagger started every monk on a
     * weapon they had no use for, and floored the dagger skill below
     * instead of the one they fight with.
     */
    if ( ch->class != CLASS_MONK )
	filled |= outfit_slot( ch, WEAR_WIELD, class_table[ch->class].weapon, false );

    /*
     * group_add() grants every starting skill at 1%, which is fine for the
     * ones a character practises their way into. It is not fine for the two
     * they need in order to function at all: the weapon the game just put
     * in their hand, and the recall that gets them out of trouble. Missing
     * almost every swing, or failing to escape, is not a learning curve.
     *
     * Floors, not assignments -- a character who has already practised past
     * these keeps what they earned, and `outfit' can be run again safely.
     */
    if ( !IS_NPC(ch) && ch->pcdata != NULL )
    {
	int weapon_sn = get_weapon_sn( ch );

	if ( weapon_sn > 0
	  && ch->pcdata->learned[weapon_sn] < STARTING_WEAPON_SKILL )
	    ch->pcdata->learned[weapon_sn] = STARTING_WEAPON_SKILL;

	/* A monk fights unarmed whatever is in hand: a remort that kept a
	   school sword floored sword above and left hand to hand at the
	   group's 1% (remort review, 2026-10-21). */
	if ( ch->class == CLASS_MONK && gsn_hand_to_hand > 0
	  && ch->pcdata->learned[gsn_hand_to_hand] < STARTING_WEAPON_SKILL )
	    ch->pcdata->learned[gsn_hand_to_hand] = STARTING_WEAPON_SKILL;

	if ( gsn_recall > 0
	  && ch->pcdata->learned[gsn_recall] < STARTING_RECALL_SKILL )
	    ch->pcdata->learned[gsn_recall] = STARTING_RECALL_SKILL;
    }

    send_to_char( filled ? "You have been equipped by the Gods.\n\r"
                         : "You are already equipped.\n\r", ch );
    return;
}


/* RT nochannels command, for those spammers */
void do_nochannels( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Nochannel whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( rank_protects( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    /* From now on the flag is staff's, not the sentence's (jail.c). */
    jail_restriction_touched( victim, COMM_NOCHANNELS );
    if ( IS_SET(victim->comm, COMM_NOCHANNELS) )
    {
	REMOVE_BIT(victim->comm, COMM_NOCHANNELS);
	send_to_char( "The gods have restored your channel privileges.\n\r",
		      victim );
	snprintf(buf, sizeof(buf),"NO_CHANNEL flag removed from %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else
    {
	SET_BIT(victim->comm, COMM_NOCHANNELS);
	send_to_char( "The gods have revoked your channel privileges.\n\r",
		       victim );
	snprintf(buf, sizeof(buf),"NO_CHANNEL flag set on %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }

    return;
}

void do_notitle( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if( arg[0] == '\0' ) {
	send_to_char("No title who?\n\r",ch);
	return;
    }

    if( ( victim = get_char_world(ch,arg) ) == NULL ) {
	send_to_char("They aren't here.\n\r",ch);
	return;
    }

    if( rank_protects( ch, victim ) ) {
	send_to_char("You Failed.\n\r",ch);
	return;
    }

    jail_restriction_touched( victim, COMM_NOTITLE );
    if( IS_SET(victim->comm, COMM_NOTITLE) ) {
	REMOVE_BIT(victim->comm, COMM_NOTITLE);
	send_to_char("Your title command has been returned to you.\n\r",victim);
	snprintf(buf, sizeof(buf),"NO_TITLE flag removed from %s.\n\r",victim->name);
	send_to_char(buf,ch);
    }
    else {
	SET_BIT(victim->comm, COMM_NOTITLE);
	send_to_char("Your title command has been revoked.\n\r",victim);
	snprintf(buf, sizeof(buf),"NO_TITLE flag added to %s, use notitle again to remove.\n\r",victim->name);
	send_to_char(buf,ch);
    }

    return;

}

void do_whiner( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Who's a whiner?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( (rank_protects( ch, victim ) )
	&& (victim != ch))
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( IS_SET(victim->comm, COMM_WHINE) )
    {
	REMOVE_BIT(victim->comm, COMM_WHINE);
	send_to_char( "The gods have decided you are no longer a whiner.\n\r",
		      victim );
	snprintf(buf, sizeof(buf),"WHINER flag removed from %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else
    {
	SET_BIT(victim->comm, COMM_WHINE);
	send_to_char( "The gods have decided you are a whiner.\n\r",
		       victim );
	snprintf(buf, sizeof(buf),"WHINER flag set on %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }

    return;
}

/* Lift a warning: the flag, and the LOG only if the warning turned it on
   (owner, 2026-11-12: a LOG staff set with LOG <name> outlives it). */
static void warn_lift( CHAR_DATA *victim )
{
    REMOVE_BIT(victim->act, PLR_WARNED);
    if ( victim->pcdata != NULL && victim->pcdata->warn_log )
	REMOVE_BIT(victim->act, PLR_LOG);
    if ( victim->pcdata != NULL )
	victim->pcdata->warn_log = false;
}

void do_warn( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Warn who?\n\r",ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch);
	return;
    }

    /* A mobile's act bits are ACT_ flags: PLR_LOG on one is
       ACT_MOUNTABLE, and the warning was announced on INFO for a
       mobile nobody can warn. */
    if ( IS_NPC(victim) )
    {
	send_to_char( "Only players can be warned.\n\r", ch );
	return;
    }

    if ( ( rank_protects( ch, victim ) )
	&& ( victim != ch ))
    {
	send_to_char( "You Failed.\n\r", ch );
	return;
    }

    if ( IS_SET(victim->act, PLR_WARNED ) )
    {
	warn_lift( victim );
	send_to_char( "Remember its not good to break the rules!\n\r", victim);
	snprintf(buf, sizeof(buf),"%s no longer has a WARNING flag.\n\r",victim->name);
	send_to_char( buf,ch );
/*	ch->pcdata->jw_timer = 0;*/
    }
    else
    {
	SET_BIT(victim->act, PLR_WARNED);
	/* Only a LOG the warning turned on is the warning's to lift. */
	victim->pcdata->warn_log = !IS_SET(victim->act, PLR_LOG);
	SET_BIT(victim->act, PLR_LOG);
	send_to_char( "You have been warned about breaking the rules.\n\r", victim);
	snprintf(buf, sizeof(buf),"WARNING flag set on %s.\n\r",victim->name);
	send_to_char( buf, ch);
/*	victim->pcdata->jw_timer = current_time;*/
	snprintf(buf, sizeof(buf), "%s has been warned for breaking the rules!", victim->name);
	send_info(buf);
    }
   return;
}

/* JAIL is jail.c's. */

void do_nonote( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Nonote whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( (rank_protects( ch, victim ) )
	&& (victim != ch))
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( IS_SET(victim->comm, COMM_NONOTE) )
    {
	REMOVE_BIT(victim->comm, COMM_NONOTE);
	send_to_char( "The gods have restored your note privileges.\n\r",
		      victim );
	snprintf(buf, sizeof(buf),"NO_NOTE flag removed from %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else
    {
	SET_BIT(victim->comm, COMM_NONOTE);
	send_to_char( "The gods have revoked your note privileges.\n\r",
		       victim );
	snprintf(buf, sizeof(buf),"NO_NOTE flag set on %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }

    return;
}

void do_bamfin( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    if ( !IS_NPC(ch) )
    {
	smash_tilde( argument );

	if (argument[0] == '\0')
	{
	    snprintf(buf, sizeof(buf),"Your poofin is %s\n\r",ch->pcdata->bamfin);
	    send_to_char(buf,ch);
	    return;
	}

	if ( strstr(argument,ch->name) == NULL)
	{
	    send_to_char("You must include your name.\n\r",ch);
	    return;
	}

	free_string( ch->pcdata->bamfin );
	ch->pcdata->bamfin = str_dup( argument );

	snprintf(buf, sizeof(buf),"Your poofin is now %s\n\r",ch->pcdata->bamfin);
	send_to_char(buf,ch);
    }
    return;
}



void do_bamfout( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    if ( !IS_NPC(ch) )
    {
	smash_tilde( argument );

	if (argument[0] == '\0')
	{
	    snprintf(buf, sizeof(buf),"Your poofout is %s\n\r",ch->pcdata->bamfout);
	    send_to_char(buf,ch);
	    return;
	}

	if ( strstr(argument,ch->name) == NULL)
	{
	    send_to_char("You must include your name.\n\r",ch);
	    return;
	}

	free_string( ch->pcdata->bamfout );
	ch->pcdata->bamfout = str_dup( argument );

	snprintf(buf, sizeof(buf),"Your poofout is now %s\n\r",ch->pcdata->bamfout);
	send_to_char(buf,ch);
    }
    return;
}



void do_deny( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Deny whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    if ( rank_protects( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    SET_BIT(victim->act, PLR_DENY);
    send_to_char( "You are denied access!\n\r", victim );
    snprintf(buf, sizeof(buf),"%s denied access to the game.\n\r",victim->name);
    send_to_char( buf, ch );
    save_char_obj(victim);
    do_quit( victim, "" );

    return;
}

void do_disconnect( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    DESCRIPTOR_DATA *d;
    CHAR_DATA *victim;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Disconnect whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim_outranks( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( victim->desc == NULL )
    {
	act( "$N doesn't have a descriptor.", ch, NULL, victim, TO_CHAR );
	return;
    }

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if ( d == victim->desc )
	{
	    snprintf(buf, sizeof(buf),"%s successfully disconnected.\n\r",victim->name);
	    send_to_char( buf, ch );
	    close_socket( d );
	    return;
	}
    }

    bug( "Do_disconnect: desc not found.", 0 );
    send_to_char( "Descriptor not found!\n\r", ch );
    return;
}

/*  Quest flag added by Rico on 5/20/98 so that dying on a quest has
    none of the regular death penalties */

void set_questflag(CHAR_DATA *ch, char *argument)
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0')
    {
        send_to_char("Syntax: qflag <character>.\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Not on NPC's.\n\r", ch );
        return;
    }

        if ( IS_SET(victim->act, PLR_QFLAG) )
        {
            REMOVE_BIT( victim->act, PLR_QFLAG );
            snprintf(buf, sizeof(buf),"Questing flag removed from %s.\n\r",victim->name);
            send_to_char( buf, ch );
            send_to_char( "You are no longer questing.\n\r", victim );
            return;
        }
        else
	{
	    SET_BIT(victim->act, PLR_QFLAG);
	    snprintf(buf, sizeof(buf),"Questing flag set on %s.\n\r",victim->name);
	    send_to_char(buf,ch);
	    send_to_char("You are now questing!\n\r",victim);
	    return;
	}

        send_to_char("Syntax: qflag <character>.\n\r", ch );
        return;
}


void do_pardon( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
	send_to_char("Syntax: pardon <character> <flag>\n\r", ch );
	send_to_char("  Flags: wanted excon pkiller warned freeze deny all\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    if ( !str_cmp( arg2, "wanted" ) || !str_cmp( arg2, "killer" ) )
    {
	REMOVE_BIT( victim->act, PLR_WANTED );
	snprintf(buf, sizeof(buf), "WANTED flag removed from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	send_to_char( "You are no longer WANTED.\n\r", victim );
	save_char_obj( victim );
	return;
    }

    if ( !str_cmp( arg2, "excon" ) || !str_cmp( arg2, "thief" ) )
    {
	REMOVE_BIT( victim->act, PLR_EXCON );
	snprintf(buf, sizeof(buf), "EXCON flag removed from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	send_to_char( "You are no longer considered an EXCON.\n\r", victim );
	save_char_obj( victim );
	return;
    }

    if ( !str_cmp( arg2, "pkiller" ) )
    {
	victim->pcdata->pk_state = 0;
	snprintf(buf, sizeof(buf), "PKiller status cleared from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	send_to_char( "Your PKiller status has been cleared.\n\r", victim );
	save_char_obj( victim );
	return;
    }

    if ( !str_cmp( arg2, "warned" ) )
    {
	warn_lift( victim );
	snprintf(buf, sizeof(buf), "WARNED flag removed from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	send_to_char( "Your WARNED flag has been cleared.\n\r", victim );
	save_char_obj( victim );
	return;
    }

    if ( !str_cmp( arg2, "freeze" ) )
    {
	if ( rank_protects( ch, victim ) )
	{
	    send_to_char( "You failed.\n\r", ch );
	    return;
	}
	REMOVE_BIT( victim->act, PLR_FREEZE );
	snprintf(buf, sizeof(buf), "FREEZE flag removed from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	send_to_char( "You can play again.\n\r", victim );
	save_char_obj( victim );
	return;
    }

    if ( !str_cmp( arg2, "deny" ) )
    {
	/* DENY and UNDENY are the creator's (2026-10-22); so is this. */
	if ( !is_creator( ch ) )
	{
	    send_to_char( "Only the creator lifts a denial.\n\r", ch );
	    return;
	}
	if ( rank_protects( ch, victim ) )
	{
	    send_to_char( "You failed.\n\r", ch );
	    return;
	}
	REMOVE_BIT( victim->act, PLR_DENY );
	snprintf(buf, sizeof(buf), "DENY flag removed from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	save_char_obj( victim );
	return;
    }

    if ( !str_cmp( arg2, "all" ) )
    {
	victim->pcdata->pk_state = 0;
	REMOVE_BIT( victim->act, PLR_WANTED );
	REMOVE_BIT( victim->act, PLR_EXCON );
	warn_lift( victim );
	snprintf(buf, sizeof(buf),
	    "All punishment flags cleared from %s.\n\r", victim->name);
	send_to_char( buf, ch );
	send_to_char(
	    "An immortal has pardoned you.  All punishment flags have been cleared.\n\r",
	    victim);
	save_char_obj( victim );
	return;
    }

    /* give them the syntax */
    do_pardon(ch,"");
    return;
}

void do_echo( CHAR_DATA *ch, char *argument )
{
    DESCRIPTOR_DATA *d;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Global echo what?\n\r", ch );
	return;
    }

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if ( d->connected == CON_PLAYING )
	{
	    if (staff_trust(d->character) >= get_trust(ch))
		send_to_char( "global> ",d->character);
	    send_to_char( argument, d->character );
	    send_to_char( "\n\r",   d->character );
	}
    }

    return;
}

void do_recho( CHAR_DATA *ch, char *argument )
{
    DESCRIPTOR_DATA *d;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Local echo what?\n\r", ch );

	return;
    }

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if ( d->connected == CON_PLAYING
	&&   d->character->in_room == ch->in_room )
	{
	    if (get_trust(d->character) >= get_trust(ch))
		send_to_char( "local> ",d->character);
	    send_to_char( argument, d->character );
	    send_to_char( "\n\r",   d->character );
	}
    }

    return;
}

void do_pecho( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    argument = one_argument(argument, arg);

    if ( argument[0] == '\0' || arg[0] == '\0' )
    {
	send_to_char("Personal echo what?\n\r", ch);
	return;
    }

    if  ( (victim = get_char_world(ch, arg) ) == NULL )
    {
	send_to_char("Target not found.\n\r",ch);
	return;
    }

    if (staff_trust(victim) >= get_trust(ch) && get_trust(ch) < MAX_LEVEL)
	send_to_char( "personal> ",victim);

    send_to_char(argument,victim);
    send_to_char("\n\r",victim);
    send_to_char( "personal> ",ch);
    send_to_char(argument,ch);
    send_to_char("\n\r",ch);
}


ROOM_INDEX_DATA *find_location( CHAR_DATA *ch, char *arg )
{
    CHAR_DATA *victim;
    OBJ_DATA *obj;

    if ( is_number(arg) )
    {
	int vnum;

	/* A number past int's range names no room. */
	return parse_int( arg, INT_MIN, INT_MAX, &vnum ) ? get_room_index( vnum ) : NULL;
    }

    if ( ( victim = get_char_world( ch, arg ) ) != NULL )
	return victim->in_room;

    if ( ( obj = get_obj_world( ch, arg ) ) != NULL )
	return obj->in_room;

    return NULL;
}



void do_transfer( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *location;
    DESCRIPTOR_DATA *d;
    CHAR_DATA *victim;
    bool trans_pet = false;
    int room_vnum;

    argument = one_argument( argument, arg1 );

    if (IS_NPC(ch))
        return;

    if ( arg1[0] == '\0' )
    {
	send_to_char( "Transfer whom (and where)?\n\r", ch );
	return;
    }

    if ( !IS_NPC(ch) && !str_cmp( arg1, "message" ) )
    {
	smash_tilde( argument );

	if (argument[0] == '\0')
	{
	    snprintf(buf, sizeof(buf),"Your trans is %s\n\r",ch->pcdata->trans);
	    send_to_char(buf,ch);
	    return;
	}

	if ( strstr(argument,"$n") == NULL)
	{
	    send_to_char("You must include a $n in the message.\n\r",ch);
	    return;
	}

	free_string( ch->pcdata->trans );
	ch->pcdata->trans = str_dup( argument );

	snprintf(buf, sizeof(buf),"Your trans is now %s\n\r",ch->pcdata->trans);
	send_to_char(buf,ch);
	return;
    }
    argument = one_argument( argument, arg2 );

    /* Crash bug fix - Rico 8/6/98 */
    if (is_number(arg2) && !parse_int(arg2, 1, INT_MAX, &room_vnum))
    {
            send_to_char("Invalid room number.\n\r",ch);
            return;
    }

    if ( !str_cmp( arg1, "all" ) )
    {
        for ( d = descriptor_list; d != NULL; d = d->next )
        {
            if ( d->connected == CON_PLAYING
            &&   d->character != ch
            &&   d->character->in_room != NULL
            &&   can_see( ch, d->character )
            &&   !victim_outranks( ch, d->character ) )
            {
                snprintf( buf, sizeof(buf), "%s %s", d->character->name, arg2 );
                do_transfer( ch, buf );
            }
        }
        return;
    }

    /*
	* Thanks to Grodyn for the optional location parameter.
     */
    if ( arg2[0] == '\0' )
    {
	location = ch->in_room;
    }
    else
    {

	if ( ( location = find_location( ch, arg2 ) ) == NULL )
	{
	    send_to_char( "No such location.\n\r", ch );
	    return;
	}


	if ( !can_enter_private_room( ch, location ) )
	{
	    send_to_char( "That room is private right now.\n\r", ch );
	    return;
	}
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim->in_room == NULL )
    {
	send_to_char( "They are in limbo.\n\r", ch );
	return;
    }

    if ( victim_outranks( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    /* A prisoner is moved by JAIL RELEASE, never by a staff summons
       (jail.c). */
    if ( jail_refuses_staff_move( ch, victim, location ) )
	return;

    if ( victim->fighting != NULL )
	stop_fighting( victim, true );

    if (victim->pet != NULL && (!IS_NPC(victim) && victim->pcdata->mounted) )
	trans_pet = true;
    else if(victim->ridden && victim->master != NULL && !IS_NPC(victim->master) )
    {
      victim->master->pcdata->mounted = false;
      victim->ridden = false;
    }

    if(!IS_SWITCHED(ch) && ch->pcdata->trans[0] != '\0')
      act( ch->pcdata->trans, victim, NULL, NULL, TO_ROOM );
    else
      act("$n has been summoned by an Immortal.",victim,NULL,NULL,TO_ROOM);

    char_from_room( victim );
    char_to_room( victim, location );

    if (trans_pet )
    {
	char_from_room(victim->pet);
	char_to_room(victim->pet,victim->in_room);
    }

    act( "$n appears before you.", victim, NULL, NULL, TO_ROOM );
    if ( ch != victim )
	act( "$n has summoned you.", ch, NULL, victim, TO_VICT );
    do_look( victim, "auto" );
    send_to_char( "Ok.\n\r", ch );
}



void do_at( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *location;
    ROOM_INDEX_DATA *original;
    CHAR_DATA *wch;
    LIST_ITERATOR iter;

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' || argument[0] == '\0' )
    {
	send_to_char( "At where what?\n\r", ch );
	return;
    }

    if ( ( location = find_location( ch, arg ) ) == NULL )
    {
	send_to_char( "No such location.\n\r", ch );
	return;
    }

    if ( !can_enter_private_room( ch, location ) )
    {
	send_to_char( "That room is private right now.\n\r", ch );
	return;
    }

    original = ch->in_room;
    char_from_room( ch );
    char_to_room( ch, location );
    interpret( ch, argument );

    /*
     * See if 'ch' still exists before continuing!
     * Handles 'at XXXX quit' case.
     */
    FOR_EACH_CHARACTER( iter, wch )
    {
        if ( wch == ch )
        {
            char_from_room( ch );
	    char_to_room( ch, original );
	    break;
	}
    }

    return;
}

void do_gather( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char message[MAX_STRING_LENGTH];
    bool found = false;
    bool by_vnum;
    int vnum;
    OBJ_DATA *obj;
    OBJ_INDEX_DATA *search = NULL;
    OBJ_DATA *search1 = NULL;
    OBJ_DATA *search2 = NULL;
    CHAR_DATA *victim = NULL;
    LIST_ITERATOR iter;

    argument = one_argument( argument, arg );
    argument = one_argument( argument, arg2);

    if( arg[0] == '\0' )
    {
      send_to_char( "Syntax:  gather <object name>.\n\r", ch );
      send_to_char( "         gather <object vnum>.\n\r", ch );
      send_to_char( "         gather <object name> <victim name>.\n\r", ch );
      return;
    }

    if( arg2[0] != '\0' )
    {
      if ( ( victim = get_char_world( ch, arg2 ) ) == NULL )
      {
	send_to_char( "They aren't here.\n\r", ch );
	return;
      }

      if ( victim_outranks( ch, victim ) )
      {
	send_to_char( "You failed.\n\r", ch );
	return;
      }

      if( (search1 = get_obj_wear(victim, arg) ) == NULL
       && (search2 = get_obj_carry(victim, arg) ) == NULL )
      {
	send_to_char("They don't have that object.\n\r",ch);
	return;
      }

      if(search1 != NULL)
      {
	obj_from_char(search1);
	obj_to_char(search1, ch);
	act("$N's $p is now in your possession.",ch, search1, victim, TO_CHAR);
	act("$n takes $p from you.",ch, search1, victim, TO_VICT);
      }
      else
      {
	obj_from_char(search2);
	obj_to_char(search2, ch);
	act("$N's $p is now in your possession.",ch, search2, victim, TO_CHAR);
	act("$n takes $p from you.",ch, search2, victim, TO_VICT);
      }

      return;
    }

    if(get_trust(ch) < 65)
    {
      send_to_char("You can only gather objects from individuals.\n\r",ch);
      return;
    }

    by_vnum = is_number( arg );
    if(by_vnum)
    {
      if( !parse_int( arg, INT_MIN, INT_MAX, &vnum )
       || ( search = get_obj_index( vnum ) ) == NULL)
      {
	send_to_char("There is no object with that vnum.\n\r",ch);
	return;
      }
    }
    else if( get_trust(ch) < 68)
    {
      send_to_char("You can't gather objects by name at your level.\n\r",ch);
      return;
    }

    FOR_EACH_OBJECT( iter, obj )
    {

        if( search != NULL)
	{
	  if( search->vnum != obj->pIndexData->vnum)
	    continue;
	}
	else if ( !is_name( arg, obj->name ) )
	   continue;

	found = true;

	if ( obj->carried_by != NULL )
	{
          snprintf(message, sizeof(message), "$p has been gathered by the Gods.");
          act( message, obj->carried_by, obj, NULL, TO_CHAR );

	  obj_from_char( obj );
	  obj_to_char(obj, ch);
	}
	else if( obj->in_obj != NULL )
	{
	   if(obj->in_obj->carried_by != NULL)
	   {
             snprintf(message, sizeof(message), "$p has been gathered by the Gods.");
             act( message, obj->in_obj->carried_by, obj, NULL, TO_CHAR );
	   }
	  obj_from_obj( obj);
	  obj_to_char( obj, ch );
	}
	else if( obj->in_room != NULL)
	{
          snprintf(message, sizeof(message), "%s has been gathered by the Gods.\n\r",
          obj->short_descr ? obj->short_descr : obj->name);
          send_to_room(message,obj->in_room->vnum);

	  obj_from_room( obj );
	  obj_to_char( obj, ch );
	}
    }


    if ( !found )
      send_to_char("Nothing like that in hell, earth, or heaven.\n\r" , ch );
    else
    {
       if(by_vnum)
       {
         snprintf(message, sizeof(message), "All objects with vnum %d have been gathered.", search->vnum);
         act(message,ch, NULL, NULL, TO_CHAR);
       }
       else
	 act("All $T's have been gathered.",ch, NULL, arg, TO_CHAR);
    }
    return;

}

void do_goto( CHAR_DATA *ch, char *argument )
{
    ROOM_INDEX_DATA *location;
    CHAR_DATA *rch;
    bool trans_pet = false;
    int vnum_asked = 0;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Goto where? (syntax: goto <name> or goto <room vnum>)\n\r", ch );
	return;
    }

    /* Crash bug fix - Rico 8/6/98 */
    if (is_number(argument) && !parse_int(argument, 1, INT_MAX, &vnum_asked))
    {
        send_to_char("Invalid room number.\n\r",ch);
        return;
    }

    if ( ( location = find_location( ch, argument ) ) == NULL )
    {
	if ( is_number(argument) )
	{
	    int vnum = vnum_asked;

	    if (vnum <= MAX_VNUM)
	    {
		send_to_char( "You form order from nothingness.\n\r", ch );
		create_room( vnum );
		location = get_room_index( vnum );
	    } else
	    {
		send_to_char( "Room number is too large.\n\r", ch );
		return;
	    }
	} else
	{
	    char area_name[96];

	    /* No character, object or room by that name: an area's
	       entrance, as WALKTO finds it (walkto.c). */
	    if ( ( location = walkto_area_entrance( argument, area_name,
	                                            sizeof(area_name) ) ) == NULL )
	    {
		send_to_char( "No place like that around.\n\r", ch);
		return;
	    }
	}
    }

    if ( !can_enter_private_room( ch, location ) )
    {
	send_to_char( "That room is private right now.\n\r", ch );
	return;
    }

    if ( ch->fighting != NULL )
	stop_fighting( ch, true );

    for (rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room)
    {
	if (staff_trust(rch) >= ch->invis_level)
	{
	    if (ch->pcdata != NULL && ch->pcdata->bamfout[0] != '\0')
		act("$t",ch,ch->pcdata->bamfout,rch,TO_VICT);
	    else
		act("$n raises into the sky, and is gone.",ch,NULL,rch,TO_VICT);
	}
    }

    if (ch->pet != NULL && (!IS_NPC(ch) && ch->pcdata->mounted) )
	trans_pet = true;

    char_from_room( ch );
    char_to_room( ch, location );

    if (trans_pet)
    {
	char_from_room(ch->pet);
	char_to_room(ch->pet,ch->in_room);
    }

    for (rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room)
    {
	if (staff_trust(rch) >= ch->invis_level)
	{
	    if (ch->pcdata != NULL && ch->pcdata->bamfin[0] != '\0')
		act("$t",ch,ch->pcdata->bamfin,rch,TO_VICT);
	    else
		act("$n appears before you.",ch,NULL,rch,TO_VICT);
	}
    }

    do_look( ch, "auto" );
    return;
}

/* RT to replace the 3 stat commands */

void do_stat ( CHAR_DATA *ch, char *argument )
{
   char arg[MAX_INPUT_LENGTH];
   char *string;
   OBJ_DATA *obj;
   ROOM_INDEX_DATA *location;
   CHAR_DATA *victim;

   string = one_argument(argument, arg);
   if ( arg[0] == '\0')
   {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  stat <name>\n\r",ch);
	send_to_char("  stat obj <name>\n\r",ch);
	send_to_char("  stat mob <name>\n\r",ch);
	send_to_char("  stat room <number>\n\r",ch);
	return;
   }

   if (!str_cmp(arg,"room"))
   {
	do_rstat(ch,string);
	return;
   }

   if (!str_cmp(arg,"obj"))
   {
	do_ostat(ch,string);
	return;
   }

   if(!str_cmp(arg,"char")  || !str_cmp(arg,"mob"))
   {
	do_mstat(ch,string);
	return;
   }

   /* do it the old way */

   obj = get_obj_world(ch,argument);
   if (obj != NULL)
   {
     do_ostat(ch,argument);
     return;
   }

  victim = get_char_world(ch,argument);
  if (victim != NULL)
  {
    do_mstat(ch,argument);
    return;
  }

  location = find_location(ch,argument);
  if (location != NULL)
  {
    do_rstat(ch,argument);
    return;
  }

  send_to_char("Nothing by that name found anywhere.\n\r",ch);
}


void do_rstat( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *location;
    OBJ_DATA *obj;
    CHAR_DATA *rch;
    int door;

    one_argument( argument, arg );
    location = ( arg[0] == '\0' ) ? ch->in_room : find_location( ch, arg );
    if ( location == NULL )
    {
	send_to_char( "No such location.\n\r", ch );
	return;
    }

    if ( ch->in_room != location && room_is_private( location ) &&
	 get_trust(ch) < MAX_LEVEL)
    {
	send_to_char( "That room is private right now.\n\r", ch );
	return;
    }

    /* get_trust(), not ch->trust: trust is 0 unless explicitly set, so the
       raw read refused every immortal who had never had one assigned. */
    if ( get_trust(ch) < 65 )
    {
	send_to_char("You must be level 65 to stat a room.\n\r",ch);
	return;
    }

    one_argument(location->area->name,arg);
    one_argument(location->area->name,arg);

    snprintf( buf, sizeof(buf), "Name: '%s.'\n\rArea: '%s'  Number: %d.   Disaster: %d\n\r",
        location->name,
        one_argument(location->area->name,arg),
        location->number,
        location->area->disaster_type );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf),
        "Vnum: %d.  Sector: %d.  Light: %d.\n\r",
        location->vnum,
        location->sector_type,
        location->light);
    send_to_char( buf, ch );

    if(location->affected != NULL )
    {
      snprintf(buf, sizeof(buf),
	"Affected by: %s.     Timer: %d.\n\r",
	location->affected->name ? location->affected->name : "Unknown",
	location->affected->timer ? location->affected->timer : 666);
	send_to_char( buf, ch );
    }
    snprintf( buf, sizeof(buf),
        "Room flags: %d.   Room flags 2: %s.\n\rDescription:\n\r%s",
        location->room_flags,
        room_flag2_name(location->room_flags2),
        location->description );
    send_to_char( buf, ch );

    if ( location->extra_descr != NULL )
    {
	EXTRA_DESCR_DATA *ed;

	send_to_char( "Extra description keywords: '", ch );
	for ( ed = location->extra_descr; ed; ed = ed->next )
	{
	    send_to_char( ed->keyword, ch );
	    if ( ed->next != NULL )
		send_to_char( " ", ch );
	}
	send_to_char( "'.\n\r", ch );
    }

    send_to_char( "Characters:", ch );
    for ( rch = location->people; rch; rch = rch->next_in_room )
    {
	if (can_see(ch,rch))
	{
	    send_to_char( " ", ch );
	    one_argument( rch->name, buf );
	    send_to_char( buf, ch );
	}
    }

    send_to_char( ".\n\rObjects:   ", ch );
    for ( obj = location->contents; obj; obj = obj->next_content )
    {
	send_to_char( " ", ch );
	one_argument( obj->name, buf );
	send_to_char( buf, ch );
    }
    send_to_char( ".\n\r", ch );

    for ( door = 0; door <= 9; door++ )
    {
	EXIT_DATA *pexit;

	if ( ( pexit = location->exit[door] ) != NULL )
	{
            snprintf( buf, sizeof(buf),
                "Door: %d.  To: %d.  Key: %d.  Exit flags: %d.\n\rTrap: %d.  Keyword: '%s'.  Description: %s",

                door,
                (pexit->u1.to_room == NULL ? -1 : pexit->u1.to_room->vnum),
                pexit->key,
                pexit->exit_info,
                pexit->trap,
                pexit->keyword,
                pexit->description[0] != '\0'
                    ? pexit->description : "(none).\n\r");
                send_to_char( buf, ch );
	}
    }

    return;
}



void do_ostat( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    AFFECT_DATA *paf;
    OBJ_DATA *obj;
    OBJ_INDEX_DATA *pObj;
    int vnum;
    int loaded_object;


    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Stat what?\n\r", ch );
	return;
    }
    loaded_object = 0;

    if (is_number(argument)) {
      if (!parse_int(argument, 1, INT_MAX, &vnum)) {
        send_to_char("Please enter an positive number.\n\r",ch);
        return;
      }
      pObj = get_obj_index(vnum);
      if (pObj == NULL) {
         snprintf(buf, sizeof(buf),"There is no object with number: %d\n\r",vnum);
         send_to_char(buf,ch);
         return;
      }
      obj = create_object(pObj,-1);
      if (obj == NULL) {
        send_to_char("Loading failed of object.\n\r",ch);
        return;
      }
      loaded_object = 1;
    }
    else
      if ( ( obj = get_obj_world( ch, argument ) ) == NULL )
      {
        send_to_char( "Nothing like that in hell, earth, or heaven.\n\r", ch );
        return;
      }


    snprintf( buf, sizeof(buf), "Name(s): %s\n\r",
        obj->name );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Vnum: %d  Format: %s  Type: %s  Resets: %d\n\r",
        obj->pIndexData->vnum, obj->pIndexData->new_format ? "new" : "old",
        item_type_name(obj), obj->pIndexData->reset_num );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Short description: %s\n\rLong description: %s\n\r",
        obj->short_descr, obj->description );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Wear bits: %s\n\rExtra bits: %s\n\rExtra bits 2: %s\n\r",
        wear_bit_name(obj->wear_flags), extra_bit_name( obj->extra_flags ),
        extra2_bit_name(obj->extra_flags2) );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Number: %d/%d  Weight: %d/%d  Material: %s\n\r",
        1,           get_obj_number( obj ),
        obj->weight, get_obj_weight( obj ),
        material_name(obj->material) );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Level: %d  Cost: %ld  Condition: %d  Timer: %d\n\r",
        obj->level, obj->cost, obj->condition, obj->timer );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf),
        "In room: %d  In object: %s  Carried by: %s  Wear_loc: %d\n\r",
        obj->in_room    == NULL    ?        0 : obj->in_room->vnum,
        obj->in_obj     == NULL    ? "(none)" : obj->in_obj->short_descr,
        obj->carried_by == NULL    ? "(none)" :
            can_see(ch,obj->carried_by) ? obj->carried_by->name
                                        : "someone",
        obj->wear_loc );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Values: %d %d %d %d %d\n\r",
        obj->value[0], obj->value[1], obj->value[2], obj->value[3],
        obj->value[4] );
    send_to_char( buf, ch );

    /* now give out vital statistics as per identify */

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
		case(WEAPON_EXOTIC)     : send_to_char("exotic\n\r",ch);        break;
		case(WEAPON_SWORD)      : send_to_char("sword\n\r",ch); break;
		case(WEAPON_DAGGER)     : send_to_char("dagger\n\r",ch);        break;
		case(WEAPON_SPEAR)      : send_to_char("spear/staff\n\r",ch);   break;
		case(WEAPON_MACE)       : send_to_char("mace/club\n\r",ch);     break;
		case(WEAPON_AXE)        : send_to_char("axe\n\r",ch);           break;
		case(WEAPON_FLAIL)      : send_to_char("flail\n\r",ch);         break;
		case(WEAPON_WHIP)       : send_to_char("whip\n\r",ch);          break;
		case(WEAPON_POLEARM)    : send_to_char("polearm\n\r",ch);       break;
		case(WEAPON_BOW)        : send_to_char("bow\n\r",ch);           break;
		default                 : send_to_char("unknown\n\r",ch);       break;
	    }
	    if (obj->pIndexData->new_format)
		snprintf(buf, sizeof(buf),"Damage is %dd%d (average %d)\n\r",
		    obj->value[1],obj->value[2],
		    (1 + obj->value[2]) * obj->value[1] / 2);
            else
                snprintf( buf, sizeof(buf), "Damage is %d to %d (average %d)\n\r",
                    obj->value[1], obj->value[2],
                    ( obj->value[1] + obj->value[2] ) / 2 );
            send_to_char( buf, ch );

	    if (obj->value[4])  /* weapon flags */
	    {
		snprintf(buf, sizeof(buf),"Weapons flags: %s\n\r",weapon_bit_name(obj->value[4]));
		send_to_char(buf,ch);
	    }
	break;

        case ITEM_ARMOR:
            snprintf( buf, sizeof(buf),
                "Armor class is %d pierce, %d bash, %d slash, and %d vs. magic\n\r",
                obj->value[0], obj->value[1], obj->value[2], obj->value[3] );
            send_to_char( buf, ch );
        break;
	case ITEM_SOUL_CONTAINER:
	   if(obj->trapped != NULL )
	   {
	     snprintf(buf, sizeof(buf),"Trapped inside: %s.\n\r",
	     obj->trapped->short_descr ? obj->trapped->short_descr : obj->trapped->name);
	     send_to_char(buf,ch);
	   }
	   else
	     send_to_char("empty.\n\r",ch);
	break;

    }


    if ( obj->extra_descr != NULL || obj->pIndexData->extra_descr != NULL )
    {
	EXTRA_DESCR_DATA *ed;

	send_to_char( "Extra description keywords: '", ch );

	for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
	{
	    send_to_char( ed->keyword, ch );
	    if ( ed->next != NULL )
		send_to_char( " ", ch );
	}

	for ( ed = obj->pIndexData->extra_descr; ed != NULL; ed = ed->next )
	{
	    send_to_char( ed->keyword, ch );
	    if ( ed->next != NULL )
		send_to_char( " ", ch );
	}

	send_to_char( "'\n\r", ch );
    }

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
    {
        snprintf( buf, sizeof(buf), "Affects %s by %d, level %d.\n\r",
            affect_loc_name( paf->location ), paf->modifier,paf->level );
        send_to_char( buf, ch );
    }
/* BB
    if (!obj->enchanted)
*/
    for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
    {
        snprintf( buf, sizeof(buf), "Affects %s by %d, level %d.\n\r",
            affect_loc_name( paf->location ), paf->modifier,paf->level );
        send_to_char( buf, ch );
    }

    if (loaded_object) {
      extract_obj(obj);
    }

    return;
}



void do_mstat( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    AFFECT_DATA *paf;
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Stat whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, argument ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    snprintf( buf, sizeof(buf), "Name: %-20s",
        victim->name );
    send_to_char( buf, ch );

    if(!IS_NPC(victim)) {
        snprintf( buf, sizeof(buf)," Pkill: %s",victim->pcdata->pk_state == 1 ?
                "Yes" : "No");
        send_to_char(buf,ch);
    } else {
        send_to_char("\n\r",ch);
    }
    if(!IS_NPC(victim)) {
        snprintf( buf, sizeof(buf),"        Psionic: %s\n\r",victim->pcdata->psionic == 1 ?
    "Yes" : "No");
  send_to_char(buf,ch);
    } else {
  send_to_char("\n\r",ch);
    }

    snprintf( buf, sizeof(buf), "Vnum: %d  Format: %s  Race: %s  Sex: %s  Room: %d\n\r",
        IS_NPC(victim) ? victim->pIndexData->vnum : 0,
        IS_NPC(victim) ? victim->pIndexData->new_format ? "new" : "old" : "pc",
        race_table[victim->race].name,
	victim->sex == SEX_MALE    ? "male"   :
	victim->sex == SEX_FEMALE  ? "female" : "sex-less",
	victim->in_room == NULL    ?        0 : victim->in_room->vnum
	);
    send_to_char( buf, ch );

    if (IS_NPC(victim))
    {
	snprintf(buf, sizeof(buf),"Count: %d  Killed: %d\n\r",
	    victim->pIndexData->count,victim->pIndexData->killed);
	send_to_char(buf,ch);
    }

    snprintf( buf, sizeof(buf),
        "Str: %d(%d)  Int: %d(%d)  Wis: %d(%d)  Dex: %d(%d)  Con: %d(%d)  Lck: %d(%d)\n\r",
        victim->perm_stat[STAT_STR],
        get_curr_stat(victim,STAT_STR),
        victim->perm_stat[STAT_INT],
	get_curr_stat(victim,STAT_INT),
	victim->perm_stat[STAT_WIS],
	get_curr_stat(victim,STAT_WIS),
	victim->perm_stat[STAT_DEX],
	get_curr_stat(victim,STAT_DEX),
        victim->perm_stat[STAT_CON],
        get_curr_stat(victim,STAT_CON),
        victim->perm_stat[STAT_LCK],
        get_curr_stat(victim,STAT_LCK) );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Hp: %d/%d  Mana: %d/%d  End: %d/%d  Practices: %d\n\r",
        victim->hit,         victim->max_hit,
        victim->mana,        victim->max_mana,
        victim->move,        victim->max_move,
        IS_NPC(victim) ? 0 : victim->practice );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf),
        "Lv: %d  Class: %s  Guild: %s  Castle: %s\n\rAlign: %d  Exp: %ld  Trains: %d\n\r",
        victim->level,
        IS_NPC(victim) ? "mobile" : class_table[victim->class].name,
        IS_NPC(victim) ? "none" : get_guildname(victim->pcdata->guild),
        IS_NPC(victim) ? "none" : get_castlename(victim->pcdata->castle),
        victim->alignment, victim->exp, victim->train );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf),
        "Money: %ld Platinum, %ld Gold, %ld Silver, %ld Copper\n\r",
        victim->new_platinum, victim->new_gold, victim->new_silver, victim->new_copper);
    send_to_char(buf,ch);

    snprintf(buf, sizeof(buf),"Armor: pierce: %d  bash: %d  slash: %d  magic: %d\n\r",
	    GET_AC(victim,AC_PIERCE), GET_AC(victim,AC_BASH),
	    GET_AC(victim,AC_SLASH),  GET_AC(victim,AC_EXOTIC));
    send_to_char(buf,ch);

    snprintf( buf, sizeof(buf), "Hit: %d  Dam: %d  Saves: %d  Position: %d  Wimpy: %d\n\r",
        GET_HITROLL(victim), GET_DAMROLL(victim), victim->saving_throw,
        victim->position,    victim->wimpy );
    send_to_char( buf, ch );

    if (IS_NPC(victim) && victim->pIndexData->new_format)
    {
	snprintf(buf, sizeof(buf), "Damage: %dd%d  Message:  %s\n\r",
	    victim->damage[DICE_NUMBER],victim->damage[DICE_TYPE],
	    attack_table[victim->dam_type].name);
	send_to_char(buf,ch);
    }
    snprintf( buf, sizeof(buf), "Fighting: %s     Timer: %d    Hates: %s\n\r",
        victim->fighting ? victim->fighting->name : "(none)",victim->timer,
        victim->hates ? "yes" : "no");
    send_to_char( buf, ch );

    if ( !IS_NPC(victim) )
    {
        snprintf( buf, sizeof(buf),
            "Thirst: %d  Full: %d  Drunk: %d  Psi: %d  ",
            victim->pcdata->condition[COND_THIRST],
            victim->pcdata->condition[COND_FULL],
            victim->pcdata->condition[COND_DRUNK],
            victim->pcdata->psionic );
        send_to_char( buf, ch );
	if( get_trust( ch ) >= MAX_LEVEL )
	{
	  if(victim->trust > 0 )
	  {
	    snprintf(buf, sizeof(buf),"Trust Lvl: %d.\n\r",victim->trust);
	    send_to_char(buf,ch);
	  }
	  else
	    send_to_char("\n\r",ch);
	}
    }

    snprintf( buf, sizeof(buf), "Carry number: %d  Carry weight: %d\n\r",
        victim->carry_number, query_carry_weight(victim) );
    send_to_char( buf, ch );


    if (!IS_NPC(victim))
    {
        snprintf( buf, sizeof(buf),
            "Age: %d  Played: %d  Psi Checks: %d/3  Quest Points: %d\n\r",
            get_age(victim),
            (int) (victim->played + current_time - victim->logon) / 3600,
            victim->pcdata->last_level, victim->questpoints);
	send_to_char( buf, ch );
    }


    snprintf(buf, sizeof(buf), "Act 1: %s\n\r",act_bit_name(victim->act));
    send_to_char(buf,ch);

    snprintf(buf, sizeof(buf), "Act 2: %s\n\r",act2_bit_name(victim->act, victim->act2) );
    send_to_char(buf,ch);

    if (victim->comm)
    {
	snprintf(buf, sizeof(buf),"Comm: %s\n\r",comm_bit_name(victim->comm));
	send_to_char(buf,ch);
    }

    if(victim->were_shape.were_type > 0)
    {
      snprintf(buf, sizeof(buf),"     Were: %s      Mvnum %d     Carry %d.\n\r",
		IS_NPC(victim) ? "NO" : victim->were_shape.name ?
				   victim->were_shape.name : "None",
		victim->were_shape.mob_vnum, victim->were_shape.can_carry);
      send_to_char(buf,ch);

    }
    else
      send_to_char(".\n\r",ch);

    if (IS_NPC(victim) && victim->off_flags)
    {
	snprintf(buf, sizeof(buf), "Offense: %s\n\r",off_bit_name(victim->off_flags));
	send_to_char(buf,ch);
    }

    if (IS_NPC(victim) && victim->off_flags2)
    {
	snprintf(buf, sizeof(buf), "Offense 2: %s\n",off2_bit_name(victim->off_flags2));
	send_to_char(buf, ch);
    }

    if (victim->imm_flags)
    {
	snprintf(buf, sizeof(buf), "Immune: %s\n\r",imm_bit_name(victim->imm_flags));
	send_to_char(buf,ch);
    }

    if (victim->imm_flags2)
    {
	snprintf(buf, sizeof(buf),"Immune 2: %s\n",imm2_bit_name(victim->imm_flags2));
	send_to_char(buf, ch);
    }

    if (victim->res_flags)
    {
	snprintf(buf, sizeof(buf), "Resist: %s\n\r", res_bit_name(victim->res_flags));
	send_to_char(buf,ch);
    }

    if (victim->vuln_flags)
    {
	snprintf(buf, sizeof(buf), "Vulnerable: %s\n\r", vuln_bit_name(victim->vuln_flags));
	send_to_char(buf,ch);
    }

    snprintf(buf, sizeof(buf), "Form: %s\n\rParts: %s\n\r",
	form_bit_name(victim->form), part_bit_name(victim->parts));
    send_to_char(buf,ch);

    if (victim->affected_by)
    {
	snprintf(buf, sizeof(buf), "Affect 1: %s\n\r",
	    affect_bit_name(victim->affected_by));
	send_to_char(buf,ch);
    }

    if(victim->affected_by2)
    {
	snprintf(buf, sizeof(buf), "Affect 2: %s\n\r",
	    affect2_bit_name(victim->affected_by2));
	send_to_char(buf,ch);
    }
    snprintf( buf, sizeof(buf), "Master: %s  Leader: %s  Pet: %s\n\r",
        victim->master      ? victim->master->name   : "(none)",
        victim->leader      ? victim->leader->name   : "(none)",
        victim->pet         ? victim->pet->name      : "(none)");
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Short description: %s\n\rLong  description: %s",
        victim->short_descr,
        victim->long_descr[0] != '\0' ? victim->long_descr : "(none)\n\r" );
    send_to_char( buf, ch );

    if ( IS_NPC(victim) && victim->hunting != NULL )
    {
	snprintf(buf, sizeof(buf), "Hunting victim:  %s\n\r", IS_NPC(victim->hunting)
					       ? victim->hunting->short_descr
					       : victim->hunting->name);
	send_to_char(buf, ch);
    }

    if ( IS_NPC(victim) && victim->spec_fun != 0 )
    {
	snprintf(buf, sizeof(buf),"Spec Proc: %s.\n\r", special_name( victim->spec_fun ) );
	send_to_char( buf, ch );
    }
    else
      send_to_char("Spec Proc: None.\n\r", ch);

    for ( paf = victim->affected; paf != NULL; paf = paf->next )
    {
        snprintf( buf, sizeof(buf),"Spell: '%s' modifies %s by %d for %d hours with bits",
            skill_table[(int) paf->type].name,
            affect_loc_name( paf->location ),
            paf->modifier,
	    paf->duration);
	send_to_char(buf,ch);

	if(paf->bitvector != 0)
	{
	   snprintf(buf, sizeof(buf)," %s, level %d.\n\r",
	   affect_bit_name(paf->bitvector),paf->level);
	}
	else if(paf->bitvector2 != 0)
	{
	   snprintf(buf, sizeof(buf)," %s, level %d.\n\r",
	   affect2_bit_name(paf->bitvector2), paf->level);
	}
	else
	  snprintf(buf, sizeof(buf)," none, level %d.\n\r",paf->level);

	send_to_char( buf, ch );
    }

    return;
}

/* ofind and mfind replaced with vnum, vnum skill also added */

void do_vnum(CHAR_DATA *ch, char *argument)
{
    char arg[MAX_INPUT_LENGTH];
    char *string;

    string = one_argument(argument,arg);

    if (arg[0] == '\0')
    {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  vnum obj <name>\n\r",ch);
	send_to_char("  vnum mob <name>\n\r",ch);
	send_to_char("  vnum skill <skill or spell>\n\r",ch);
	return;
    }

    if (!str_cmp(arg,"obj"))
    {
	do_ofind(ch,string);
	return;
    }

    if (!str_cmp(arg,"mob") || !str_cmp(arg,"char"))
    {
	do_mfind(ch,string);
	return;
    }

    if (!str_cmp(arg,"skill") || !str_cmp(arg,"spell"))
    {
	do_slookup(ch,string);
	return;
    }
    /* do both */
    do_mfind(ch,argument);
    do_ofind(ch,argument);
}


void do_mfind( CHAR_DATA *ch, char *argument )
{
    extern int top_mob_index;
    char buf[MAX_STRING_LENGTH];
    char buffer[8*MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    MOB_INDEX_DATA *pMobIndex;
    int vnum;
    int nMatch;
    bool fAll;
    bool found;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Find whom?\n\r", ch );
	return;
    }

    fAll        = false; /* !str_cmp( arg, "all" ); */
    found       = false;
    nMatch      = 0;
    buffer[0] = '\0';
    /*
     * Yeah, so iterating over all vnum's takes 10,000 loops.
     * Get_mob_index is fast, and I don't feel like threading another link.
     * Do you?
	* -- Furey
     */
    for ( vnum = 0; nMatch < top_mob_index; vnum++ )
    {
	if ( ( pMobIndex = get_mob_index( vnum ) ) != NULL )
	{
	    nMatch++;
	    if ( fAll || is_name( argument, pMobIndex->player_name ) )
	    {
		found = true;
		snprintf( buf, sizeof(buf), "[%5d] %s\n\r",
		    pMobIndex->vnum, pMobIndex->short_descr );
/*		send_to_char( buf, ch );*/
                toc_strlcat(buffer, buf, sizeof(buffer));
	    }
	}
    }

    if ( !found )
	send_to_char( "No mobiles by that name.\n\r", ch );
    else
        if (ch->lines)
            page_to_char(buffer,ch);
        else
            send_to_char(buffer,ch);

    return;
}



void do_ofind( CHAR_DATA *ch, char *argument )
{
    extern int top_obj_index;
    char buf[MAX_STRING_LENGTH];
    char buffer[8*MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    OBJ_INDEX_DATA *pObjIndex;
    int vnum;
    int nMatch;
    bool fAll;
    bool found;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Find what?\n\r", ch );
	return;
    }

    fAll        = false; /* !str_cmp( arg, "all" ); */
    found       = false;
    nMatch      = 0;
    buffer[0] = '\0';
    /*
     * Yeah, so iterating over all vnum's takes 10,000 loops.
     * Get_obj_index is fast, and I don't feel like threading another link.
     * Do you?
     * -- Furey
     */
    for ( vnum = 0; nMatch < top_obj_index; vnum++ )
    {
	if ( ( pObjIndex = get_obj_index( vnum ) ) != NULL )
	{
	    nMatch++;
	    if ( fAll || is_name( argument, pObjIndex->name ) )
	    {
		found = true;
		snprintf( buf, sizeof(buf), "[%5d] %s\n\r",
		    pObjIndex->vnum, pObjIndex->short_descr );
/*		send_to_char( buf, ch );*/
                toc_strlcat(buffer, buf, sizeof(buffer));
	    }
	}
    }

    if ( !found )
	send_to_char( "No objects by that name.\n\r", ch );
    else
        if (ch->lines)
            page_to_char(buffer,ch);
        else
            send_to_char(buffer,ch);


    return;
}

/* Rwhere coded by Ricochet to be able to locate specific rooms on the mud
   if you know the room's name or part of the room's name 6/20/98 */

void do_rwhere( CHAR_DATA *ch, char *argument )
{
    ROOM_INDEX_DATA *location;
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char buffer[8*MAX_STRING_LENGTH];
    bool found;
    int i, count;

    toc_strlcpy( arg, argument, sizeof(arg) );

    if ( arg[0] == '\0')
    {
        send_to_char("Rwhere which room?\n\r",ch);
        return;
    }

    found = false;
    buffer[0] = '\0';

    count = 0;

    for ( i = 1; i <= top_vnum_room; i++ )
    {

        location = get_room_index(i);

          if (count > 100)
           break;

/*        if ( location != NULL && strstr(location->name, arg))*/
        if ( location != NULL && !str_infix(arg, location->name))
        {
           found = true;
            snprintf(buf, sizeof(buf),"%-40s [%5d]\n\r",location->name, location->vnum);
            toc_strlcat(buffer, buf, sizeof(buffer));
           count++;
        }
    }

    if ( !found )
        act( "You didn't find any rooms with that name.", ch, NULL, argument, TO_CHAR );
    else
        if (ch->lines)
            page_to_char(buffer,ch);
        else
            send_to_char(buffer,ch);

      arg[0] = '\0';

    return;

}


/*  101 item and mob limit to owhere and mwhere added by Ricochet 7/11/98
    to keep mud from crashing on very very long loops */

void do_mwhere( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char buffer[8*MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    bool found;
    int count;
    LIST_ITERATOR iter;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Mwhere whom?\n\r", ch );
	return;
    }

    count = 0;

    found = false;
    buffer[0] = '\0';
    FOR_EACH_CHARACTER( iter, victim )
    {

        if (count > 100)
        break;

	if ( IS_NPC(victim)
	&&   victim->in_room != NULL
	&&   is_name( argument, victim->name ) )
	{
	    found = true;
            snprintf( buf, sizeof(buf), "[%5d] %-28s [%5d] %s\n\r",
                victim->pIndexData->vnum,
                victim->short_descr,
                victim->in_room->vnum,
                victim->in_room->name );
            toc_strlcat(buffer, buf, sizeof(buffer));
            count++;
	}
    }

    if ( !found )
	act( "You didn't find any $T.", ch, NULL, argument, TO_CHAR );
    else
	if (ch->lines)
	    page_to_char(buffer,ch);
	else
	    send_to_char(buffer,ch);

    return;
}

/*
 * PWHERE: every player in the world and where they are -- level, room,
 * area, and whether they are link-dead, fighting or idle. GWHERE walks the
 * descriptors and so misses the link-dead; this walks the characters.
 * Staff the viewer cannot see are left out, as everywhere else.
 */
void do_pwhere( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char buffer[8 * MAX_STRING_LENGTH];
    char area[64];
    CHAR_DATA *victim;
    LIST_ITERATOR iter;
    int count = 0;

    UNUSED_PARAM(argument);

    snprintf( buffer, sizeof(buffer), "%-12s %3s  %-6s %-30s %s\n\r",
              "Player", "Lvl", "Room", "Room name", "Area / state" );
    FOR_EACH_CHARACTER( iter, victim )
    {
        const char *state;

        if ( IS_NPC(victim) || victim->in_room == NULL || !can_see( ch, victim ) )
            continue;
        state = victim->desc == NULL ? " (link-dead)"
              : victim->fighting != NULL ? " (fighting)"
              : victim->timer >= 5 ? " (idle)" : "";
        toc_strlcpy( area, victim->in_room->area != NULL && victim->in_room->area->name != NULL
                     ? area_shown_name( victim->in_room->area->name ) : "?", sizeof(area) );
        snprintf( buf, sizeof(buf), "%-12s %3d  %-6d %-30.30s %s%s\n\r",
                  victim->name, victim->level, victim->in_room->vnum,
                  victim->in_room->name, area, state );
        toc_strlcat( buffer, buf, sizeof(buffer) );
        if ( ++count >= 100 )
            break;
    }
    if ( count == 0 )
    {
        send_to_char( "Nobody you can see is in the game.\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf), "%d player%s.\n\r", count, count == 1 ? "" : "s" );
    toc_strlcat( buffer, buf, sizeof(buffer) );
    page_to_char( buffer, ch );
}

void do_diagnostics( CHAR_DATA *ch, char *argument )
{
    extern char str_boot_time[];
    extern long backup;
    extern long dailybackup;
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];
    char boot_ts[MAX_INPUT_LENGTH];
    char backup_ts[32];
    char daily_ts[32];
    char *nl;
    int descriptors = 0;

    UNUSED_PARAM(argument);

    for ( d = descriptor_list; d != NULL; d = d->next )
        descriptors++;

    toc_strlcpy( boot_ts, str_boot_time, sizeof(boot_ts) );
    nl = strchr( boot_ts, '\n' );
    if ( nl != NULL )
        *nl = '\0';

    toc_strlcpy( backup_ts, ctime(&backup), sizeof(backup_ts) );
    nl = strchr( backup_ts, '\n' );
    if ( nl != NULL )
        *nl = '\0';

    toc_strlcpy( daily_ts, ctime(&dailybackup), sizeof(daily_ts) );
    nl = strchr( daily_ts, '\n' );
    if ( nl != NULL )
        *nl = '\0';

    send_to_char( "Server diagnostics:\n\r", ch );

    snprintf( buf, sizeof(buf), "  Boot time: %s\n\r", boot_ts );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf),
              "  Areas: %d  Rooms: %d  Mob indexes: %d  Object indexes: %d\n\r",
              top_area, top_room, top_mob_index, top_obj_index );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf),
              "  Active descriptors: %d  Characters: %lu  Objects: %lu  Active mobs: %d\n\r",
              descriptors,
              (unsigned long)character_list.size,
              (unsigned long)object_list.size,
              mobile_count );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "  Next pfile backup: %s\n\r", backup_ts );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "  Next daily backup: %s\n\r", daily_ts );
    send_to_char( buf, ch );
}

void do_owhere( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char buffer[8*MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    bool found = false, bvnum = false;
    OBJ_DATA *obj;
    OBJ_DATA *in_obj;
    int count, vnum;
    int obj_counter = 1;
    LIST_ITERATOR iter;

    one_argument( argument, arg );

    vnum = count = 0;

    if( arg[0] == '\0' ) {
	send_to_char( "Syntax:  owhere <object>.\n\r", ch );
	return;
    } else {
	if(is_number(arg)) {
	    bvnum = true;
	    if ( !parse_int( arg, INT_MIN, INT_MAX, &vnum ) ) {
		send_to_char( "That is not a valid vnum.\n\r", ch );
		return;
	    }
	}

        buffer[0] = '\0';
        FOR_EACH_OBJECT( iter, obj ) {
            if (count > 100)
                break;

	    if(bvnum) {
		if(!can_see_obj(ch,obj) || obj->pIndexData->vnum != vnum) {
		    continue;
		}
	    } else {
	        if(!can_see_obj(ch,obj) || !is_name(arg,obj->name)) {
		    continue;
		}
	    }

	    found = true;

	    for ( in_obj = obj; in_obj->in_obj != NULL;
		 in_obj = in_obj->in_obj )
		   ;

	    if ( in_obj->carried_by != NULL )
	    {
                if( in_obj->carried_by->in_room != NULL )
                  snprintf( buf, sizeof(buf), "[%3d] %35s [%5d] carried by %s. Room [%5d]\n\r",
                        obj_counter,
                        obj->short_descr,
                        obj->pIndexData->vnum,
                        PERS( in_obj->carried_by, ch ),
                        in_obj->carried_by->in_room->vnum );
                else
                  snprintf( buf, sizeof(buf), "[%3d] %35s [%5d] carried by %s.\n\r",
                        obj_counter,
                        obj->short_descr,
                        obj->pIndexData->vnum,
                        PERS( in_obj->carried_by, ch ) );
	    }
	    else if(obj->in_obj != NULL )
	    {
                if( in_obj->in_room != NULL )
                  snprintf( buf, sizeof(buf), "[%3d] %35s [%5d] in %s [%5d], room [%5d].\n\r", obj_counter,
                        obj->short_descr,
                        obj->pIndexData->vnum,
                        in_obj->name,
                        in_obj->pIndexData->vnum,
                        in_obj->in_room->vnum);
                else
                  snprintf( buf, sizeof(buf), "[%3d] %35s [%5d] in %s.\n\r", obj_counter,
                        obj->short_descr,
                        obj->pIndexData->vnum,
                        obj->in_obj->name);
	    }
	    else if(obj->in_room != NULL)
	    {
	      snprintf(buf, sizeof(buf), "[%3d] %35s [%5d] in room [%5d].\n\r",
		     obj_counter,
		     obj->short_descr,
                     obj->pIndexData->vnum,
		     obj->in_room->vnum);
	    }
            count++;
	    obj_counter++;
            toc_strlcat(buffer, buf, sizeof(buffer));
	}
    }

    if ( !found )
	send_to_char( "Nothing like that in hell, earth, or heaven.\n\r" , ch );
    else
     if(ch->lines)
	page_to_char(buffer,ch);
     else
	send_to_char(buffer,ch);
    return;
}

static CHAR_DATA *staff_actor( CHAR_DATA *ch );

/*
 * Whether the staff member behind a command is wizinvis: a switched
 * immortal's own character, never the body. A mobile's act bits are
 * ACT_ flags, so reading PLR_WIZINVIS off the body read some other flag.
 */
static bool staff_wizinvis( CHAR_DATA *ch )
{
    CHAR_DATA *actor = staff_actor( ch );

    return !IS_NPC(actor) && IS_SET(actor->act, PLR_WIZINVIS);
}

/*
 * REBOOT's ending: the loop let go and every connection closed, with no
 * area/shutdown.txt, so startup.sh, the container's entrypoint and
 * toc-game.service (Restart=always) start the game again. The automatic
 * seasonal restart (season.c) ends the same way.
 */
void game_reboot_close( void )
{
    extern bool merc_down;
    DESCRIPTOR_DATA *d,*d_next;

    merc_down = true;
    for ( d = descriptor_list; d != NULL; d = d_next )
    {
	d_next = d->next;
	close_socket(d);
    }
}

/*
 * A reboot nobody typed (season.c): every player saved -- link-dead and
 * switched ones too, as the SIGTERM path saves them, since there is no
 * caller whose trust FSAVE's sweep could be measured against -- then
 * REBOOT's ending.
 */
void game_reboot_unattended( void )
{
    CHAR_DATA *vch;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, vch )
    {
	if ( !IS_NPC(vch) && vch->level >= 1 )
	    save_char_obj( vch );
    }
    game_reboot_close();
}

void do_reboot( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    char buf[MAX_STRING_LENGTH];

    if ( !staff_wizinvis( ch ) )
    {
	snprintf( buf, sizeof(buf), "Reboot by %s.", staff_actor( ch )->name );
	do_echo( ch, buf );
    }
/*    do_force ( ch, "all save");*/
    do_forcesave(ch,"");
    do_save (ch, "");
    game_reboot_close();
    return;
}


void do_shutdown( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    char buf[MAX_STRING_LENGTH];
    extern bool merc_down;
    DESCRIPTOR_DATA *d,*d_next;
    CHAR_DATA *actor = staff_actor( ch );
    FILE *fp;
    bool marked;

    /*
     * The marker is the whole difference between SHUTDOWN and REBOOT:
     * startup.sh, the container's entrypoint and the host's service all
     * start the game again unless area/shutdown.txt is there. It used to
     * be written only when the caller was visible (and through
     * append_file, which writes nothing for a mobile, so a switched
     * immortal missed it too), so a wizinvis creator's SHUTDOWN was a
     * REBOOT. Wizinvis now changes only what players are told. A marker
     * that cannot be written would make this a reboot after all, so the
     * game stays up and says why.
     */
    snprintf( buf, sizeof(buf), "Shutdown by %s.", actor->name );
    reserve_release();
    fp = fopen( SHUTDOWN_FILE, "a" );
    marked = fp != NULL && fprintf( fp, "%s\n", buf ) > 0;
    if ( fp != NULL && fclose( fp ) != 0 )
        marked = false;
    fpReserve = fopen( NULL_FILE, "r" );
    if ( !marked )
    {
        log_string( "SHUTDOWN: could not write shutdown.txt; the game stays up." );
        send_to_char( "Could not write area/shutdown.txt, so the game would only "
                      "restart. Nothing was done.\n\r", ch );
        return;
    }

    if ( staff_wizinvis( ch ) )
        snprintf( buf, sizeof(buf), "The game is shutting down." );
    do_echo( ch, buf );
/*    do_force ( ch, "all save");*/
    do_forcesave(ch,"");
    do_save (ch, "");
    merc_down = true;
    for ( d = descriptor_list; d != NULL; d = d_next)
    {
	d_next = d->next;
	close_socket(d);
    }
    return;
}


/* Force save command by Ricochet, to ensure people really are getting
   saved on a reboot, and so you can force everyone to save without
   sending them a message - 8/15/98 Rico */

void do_forcesave(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);
    CHAR_DATA *vch;
    LIST_ITERATOR iter;

     FOR_EACH_CHARACTER( iter, vch )
     {

       if(IS_NPC(vch) || vch->level < 3 || get_trust(vch) > get_trust(ch))
         continue;

       if (!vch->desc)
         act("$N (linkdead) has been saved.",ch,NULL,vch,TO_CHAR);
       else
         act("$N has been saved.",ch,NULL,vch,TO_CHAR);

       save_char_obj(vch);
     }

    return;
}



void do_snoop( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    DESCRIPTOR_DATA *d;
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Snoop whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim->desc == NULL )
    {
	send_to_char( "No descriptor to snoop.\n\r", ch );
	return;
    }

    if ( victim == ch )
    {
	send_to_char( "Cancelling all snoops.\n\r", ch );
	for ( d = descriptor_list; d != NULL; d = d->next )
	{
	    if ( d->snoop_by == ch->desc )
		SET_DESC_REF( d, snoop_by, NULL );
	}
	return;
    }

    if ( victim->desc->snoop_by != NULL )
    {
	send_to_char( "Busy already.\n\r", ch );
	return;
    }

    if ( rank_protects( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( ch->desc != NULL )
    {
	for ( d = ch->desc->snoop_by; d != NULL; d = d->snoop_by )
	{
	    if ( d->character == victim || d->original == victim )
	    {
		send_to_char( "No snoop loops.\n\r", ch );
		return;
	    }
	}
    }

    SET_DESC_REF( victim->desc, snoop_by, ch->desc );
    snprintf(buf, sizeof(buf),"%s now being snooped.\n\r",victim->name);
    send_to_char( buf, ch );
    return;
}



void do_switch( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Switch into whom?\n\r", ch );
	return;
    }

    if ( ch->desc == NULL )
	return;

    if ( ch->desc->original != NULL )
    {
	send_to_char( "You are already switched.\n\r", ch );
	return;
    }

    /* A body to act through outside the cell (jail.c). */
    if ( jail_refuses( ch ) )
	return;

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim == ch )
    {
	send_to_char( "Wonder Twin Powers Activate!\n\r", ch );
	return;
    }

    if (!IS_NPC(victim))
    {
	send_to_char("You can only switch into mobiles.\n\r",ch);
	return;
    }

    if ( victim->desc != NULL )
    {
	send_to_char( "Character in use.\n\r", ch );
	return;
    }

    /* Possession is staff's, by level (owner, 2026-11-12: trusted players
       act as mortals across the board). A mortal given trust may type
       SWITCH and is told so, as INVULN tells them: through a mobile they
       acted at their trust past the PK rules, with kills credited to it
       (review, 2026-11-14). The werewolf shapeshift below (lycanthropy,
       disabled) is the only other way in. */
    if ( !is_staff( ch ) && ch->were_shape.name == NULL )
    {
	send_to_char( "Possessing a mobile is an immortal's power; your trust lets you\n\r"
		      "type SWITCH, not use it.\n\r", ch );
	return;
    }

    if ( is_staff( ch ) )
    {
	snprintf(buf, sizeof(buf),"%s is now Possessed by you.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else if(strcmp(victim->name,"ghost") != 0)
     {
       ROOM_INDEX_DATA *hold = get_room_index( 9 );

       if ( hold == NULL )
       {
	 send_to_char( "The change will not come.\n\r", ch );
	 return;
       }
       snprintf(buf, sizeof(buf),"You turn into a %s.\n\r",victim->name);
       send_to_char(buf,ch);
       char_from_room(ch);
       char_to_room(ch,hold);
       victim->were_shape = ch->were_shape;
     }
    /* A walk the body was on stops: walkto_update follows the descriptor,
       so it went on walking the body after the RETURN. */
    walkto_clear( ch );
    SET_CHAR_REF( ch->desc, character, victim );
    SET_CHAR_REF( ch->desc, original, ch );
    SET_DESC_REF( victim, desc, ch->desc );
    SET_DESC_REF( ch, desc, NULL );
    /* change communications to match */
    victim->comm = ch->comm;
    victim->lines = ch->lines;
    return;
}

void do_return( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    bool found = false;

    if ( ch->desc == NULL )
	return;

    if ( ch->desc->original == NULL )
    {
	send_to_char( "You aren't switched.\n\r", ch );
	return;
    }

    if( IS_SET(ch->act2,ACT2_LYCANTH) )
    {
      send_to_char("You become human once again.\n\r",ch);
      found = true;
    }
    else if(strcmp(ch->name,"ghost") != 0)
      send_to_char( "Your body feels like it's old self.\n\r", ch );

    SET_CHAR_REF( ch->desc, character, ch->desc->original );
    SET_CHAR_REF( ch->desc, original, NULL );
    SET_DESC_REF( ch->desc->character, desc, ch->desc );

    if(found)
    {
      CHAR_DATA *human = ch->desc->character;
      OBJ_DATA *carried, *carried_next;

      /*
       * Give back what the beast was holding.
       *
       * extract_char below destroys the mob and everything on it, so
       * anything picked up during the night used to be gone at dawn.
       * do_lycanthropy remembered up to four object vnums to soften that,
       * which lost the fifth item, lost every enchantment, charge and
       * container on the four, and handed none of them to the player
       * anyway. Moving the objects keeps them whole and keeps all of them.
       */
      for ( carried = ch->carrying; carried != NULL; carried = carried_next )
      {
        carried_next = carried->next_content;

        if ( carried->wear_loc != WEAR_NONE )
          unequip_char( ch, carried );

        obj_from_char( carried );
        obj_to_char( carried, human );
      }

      char_from_room(human);
      char_to_room(human,ch->in_room);
      human->timer               = 0;
      SET_DESC_REF( ch, desc, NULL );
      /* extract_char returns a switched mobile before extracting it, and
         extracted the beast a second time on its way out (review,
         2026-11-14): leave a beast already going to that extraction. */
      if ( !extract_char_returning )
        extract_char(ch,true);
      return;
    }
    SET_DESC_REF( ch, desc, NULL );

    return;
}

/* trust levels for load and clone */
static bool obj_check (CHAR_DATA *ch, OBJ_DATA *obj)
{
	if (IS_TRUSTED(ch,DEMI)
	/* Costs are copper now; these ceilings were written in gold. */
	|| (IS_TRUSTED(ch,ANGEL)   && obj->level <= 35
	    && obj->cost <= 25000L * COPPER_PER_GOLD)
	|| (IS_TRUSTED(ch,AVATAR)	 && obj->level <= 25
	    && obj->cost <= 15000L * COPPER_PER_GOLD)
	|| (IS_TRUSTED(ch,IMMORTAL) && obj->level <= 15
	    && obj->cost <= 5000L * COPPER_PER_GOLD) )
	return true;
    else
	return false;
}

/* for clone, to insure that cloning goes many levels deep */
static void recursive_clone(CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *clone)
{
    OBJ_DATA *c_obj, *t_obj;


    for (c_obj = obj->contains; c_obj != NULL; c_obj = c_obj->next_content)
    {
	if (obj_check(ch,c_obj))
	{
	    t_obj = create_object(c_obj->pIndexData,-1*c_obj->level);
	    clone_object(c_obj,t_obj);
	    obj_to_obj(t_obj,clone);
	    recursive_clone(ch,c_obj,t_obj);
	}
    }
}

/* command that is similar to load */
void do_clone(CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char *rest;
    CHAR_DATA *mob;
    OBJ_DATA  *obj;

    rest = one_argument( argument, arg );

    if (arg[0] == '\0')
    {
	send_to_char("Clone what?\n\r",ch);
	return;
    }

    if (!str_prefix(arg,"object"))
    {
	mob = NULL;
	obj = get_obj_here(ch,rest);
	if (obj == NULL)
	{
	    send_to_char("You don't see that here.\n\r",ch);
	    return;
	}
    }
    else if (!str_prefix(arg,"mobile") || !str_prefix(arg,"character"))
    {
	obj = NULL;
	mob = get_char_room(ch,rest);
	if (mob == NULL)
	{
	    send_to_char("You don't see that here.\n\r",ch);
	    return;
	}
    }
    else /* find both */
    {
	mob = get_char_room(ch,argument);
	obj = get_obj_here(ch,argument);
	if (mob == NULL && obj == NULL)
	{
	    send_to_char("You don't see that here.\n\r",ch);
	    return;
	}
    }

    /* clone an object */
    if (obj != NULL)
    {
	OBJ_DATA *clone;

	if (!obj_check(ch,obj))
	{
	    send_to_char(
		"Your powers are not great enough for such a task.\n\r",ch);
	    return;
	}

	clone = create_object(obj->pIndexData,-1 * obj->level);
	clone_object(obj,clone);
	if (obj->carried_by != NULL)
	    obj_to_char(clone,ch);
	else
	    obj_to_room(clone,ch->in_room);
	recursive_clone(ch,obj,clone);

	act("$n has created $p.",ch,clone,NULL,TO_ROOM);
	act("You clone $p.",ch,clone,NULL,TO_CHAR);
	return;
    }
    else if (mob != NULL)
    {
	CHAR_DATA *clone;
	OBJ_DATA *new_obj;

	if (!IS_NPC(mob))
	{
	    send_to_char("You can only clone mobiles.\n\r",ch);
	    return;
	}

	if ((mob->level > 50 && !IS_TRUSTED(ch,ANGEL))
	||  (mob->level > 40 && !IS_TRUSTED(ch,AVATAR))
	||  !IS_TRUSTED(ch,IMMORTAL))
	{
	    send_to_char(
		"Your powers are not great enough for such a task.\n\r",ch);
	    return;
	}

	clone = create_mobile(mob->pIndexData);
	clone_mobile(mob,clone);

	for (obj = mob->carrying; obj != NULL; obj = obj->next_content)
	{
	    if (obj_check(ch,obj))
	    {
		new_obj = create_object(obj->pIndexData,-1*obj->level);
		clone_object(obj,new_obj);
		recursive_clone(ch,obj,new_obj);
		obj_to_char(new_obj,clone);
		new_obj->wear_loc = obj->wear_loc;
	    }
	}
	char_to_room(clone,ch->in_room);
	act("$n has created $N.",ch,NULL,clone,TO_ROOM);
	act("You clone $N.",ch,NULL,clone,TO_CHAR);
	return;
    }
}

void do_load(CHAR_DATA *ch, char *argument )
{
   char arg[MAX_INPUT_LENGTH];

    argument = one_argument(argument,arg);

    if (arg[0] == '\0')
    {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  load mob <vnum>\n\r",ch);
	send_to_char("  load obj <vnum> <level>\n\r",ch);
	return;
    }

    if (!str_cmp(arg,"mob") || !str_cmp(arg,"char"))
    {
	do_mload(ch,argument);
	return;
    }

    if (!str_cmp(arg,"obj"))
    {
	do_oload(ch,argument);
	return;
    }
    /* echo syntax */
    do_load(ch,"");
}


void do_mload( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    MOB_INDEX_DATA *pMobIndex;
    CHAR_DATA *victim;
    int vnum;

    one_argument( argument, arg );

    if ( arg[0] == '\0' || !is_number(arg) )
    {
	send_to_char( "Syntax: load mob <vnum>.\n\r", ch );
	return;
    }

    /* Crash bug fix - Rico 8/6/98 */
    if (!parse_int(arg, 1, INT_MAX, &vnum))
    {
        send_to_char("Invalid mob number.\n\r",ch);
        return;
    }

    if ( ( pMobIndex = get_mob_index( vnum ) ) == NULL )
    {
	send_to_char( "No mob has that vnum.\n\r", ch );
	return;
    }

    victim = create_mobile( pMobIndex );
    char_to_room( victim, ch->in_room );
    act( "$n has created $N!", ch, NULL, victim, TO_ROOM );
    act( "You create $N.",ch, NULL, victim, TO_CHAR);
    return;
}



void do_oload( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH] ,arg2[MAX_INPUT_LENGTH];
    OBJ_INDEX_DATA *pObjIndex;
    OBJ_DATA *obj = NULL;
    int level, vnum;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || !is_number(arg1))
    {
	send_to_char( "Syntax: load obj <vnum> <level>.\n\r", ch );
	return;
    }

    /* Crash bug fix - Rico 8/6/98 */
    if (!parse_int(arg1, 1, INT_MAX, &vnum))
    {
        send_to_char("Invalid object number.\n\r",ch);
        return;
    }

    /* Objects stop at MAX_LEVEL; trust above it (71, the creator's 72)
       is rank, not an object level. */
    level = UMIN( get_trust(ch), MAX_LEVEL ); /* default */

    if ( arg2[0] != '\0')  /* load with a level */
    {
	if (!is_number(arg2))
	{
	  send_to_char( "Syntax: oload <vnum> <level>.\n\r", ch );
	  return;
	}
	if (!parse_int(arg2, 0, UMIN( get_trust(ch), MAX_LEVEL ), &level))
	{
	  send_to_char( "Level must be be between 0 and your level.\n\r",ch);
	  return;
	}
    }

    if ( ( pObjIndex = get_obj_index( vnum ) ) == NULL )
    {
	send_to_char( "No object has that vnum.\n\r", ch );
	return;
    }

    if((pObjIndex->item_type == ITEM_PORTAL
     || pObjIndex->item_type == ITEM_MANIPULATION
     || pObjIndex->item_type == ITEM_SPELL_COMPONENT)
     && get_trust(ch) < MAX_LEVEL)
    {
      send_to_char("You can not load this item.\n\r",ch);
      return;
    }

    obj = create_object( pObjIndex, -1 * level );
    if ( CAN_WEAR(obj, ITEM_TAKE) )
	obj_to_char( obj, ch );
    else
	obj_to_room( obj, ch->in_room );
    act( "$n has created $p!", ch, obj, NULL, TO_ROOM );
    act( "You create $p.", ch, obj, NULL, TO_CHAR );
    return;
}

void do_purge( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    DESCRIPTOR_DATA *d;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	/* 'purge' */
	CHAR_DATA *vnext;
	OBJ_DATA  *obj_next;

	if ( ch->in_room == NULL )
	{
	    send_to_char( "You aren't in a room.\n\r", ch );
	    return;
	}

	for ( victim = ch->in_room->people; victim != NULL; victim = vnext )
	{
	    vnext = victim->next_in_room;
	    if ( IS_NPC(victim) && !IS_SET(victim->act,ACT_NOPURGE)
	    &&   victim != ch /* safety precaution */ )
	    {
                victim->position = POS_STANDING;
		extract_char( victim, true );
            }
	    else if(!IS_NPC(victim) && victim->pcdata->mounted)
	      victim->pcdata->mounted = false;
	}

	for ( obj = ch->in_room->contents; obj != NULL; obj = obj_next )
	{
	    obj_next = obj->next_content;

	    if (!IS_OBJ_STAT(obj,ITEM_NOPURGE))
	      extract_obj( obj );
	}

	act( "A flash of brilliant light blinds you, and the room is completely clean.", ch, NULL, NULL, TO_ROOM );
	send_to_char( "Room purged.\n\r", ch );
	return;
    }

    /*
     * What the word names, nearest first (review, 2026-11-11: `purge corpse'
     * took a mobile somewhere in the world before the corpse at the staff
     * member's feet): somebody in this room, then an object here (in the
     * room or carried), and only then somebody elsewhere in the world. A
     * single target named is removed even if NOPURGE, which only shields
     * things from a room-wide PURGE; the answer says what went, and where.
     */
    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	OBJ_DATA *target;

	if ( ( target = get_obj_here( ch, arg ) ) != NULL )
	{
	    act( "$n disintegrates $p.", ch, target, NULL, TO_ROOM );
	    snprintf( buf, sizeof(buf), "%s (object %d) purged%s%s.\n\r",
		      target->short_descr,
		      target->pIndexData != NULL ? target->pIndexData->vnum : 0,
		      target->carried_by == ch ? " from your inventory" : " from this room",
		      IS_OBJ_STAT(target, ITEM_NOPURGE) ? " (it was flagged nopurge)" : "" );
	    send_to_char( buf, ch );
	    extract_obj( target );
	    return;
	}
	if ( ( victim = get_char_world( ch, arg ) ) == NULL )
	{
	    send_to_char( "Nothing here or in the world answers to that.\n\r", ch );
	    return;
	}
    }

    if ( !IS_NPC(victim) )
    {

	if (ch == victim)
	{
	  send_to_char("Yeah right.\n\r",ch);
	  return;
	}

	if (rank_protects( ch, victim ))
	{
	  send_to_char("Maybe that wasn't a good idea...\n\r",ch);
	  snprintf(buf, sizeof(buf),"%s tried to purge you!\n\r",ch->name);
	  send_to_char(buf,victim);
	  return;
	}

	/* Cut the link rather than extracting the character.  Purging a
	   player used to destroy them outright, which is a much bigger
	   hammer than the word suggests; going linkdead is recoverable and
	   is what the command is actually reached for. */
	if ( victim->desc == NULL )
	{
	    act( "$N has no link to cut.", ch, NULL, victim, TO_CHAR );
	    return;
	}

	send_to_char( "The gods sever your link.\n\r", victim );
	act( "$N purged -- link severed, character left linkdead.",
	     ch, NULL, victim, TO_CHAR );
        victim->position = POS_STANDING;
	if (victim->level > 3)
	    save_char_obj( victim );
	d = victim->desc;
	close_socket( d );

	return;
    }

    /* A mobile purging itself -- a switched immortal's body, or the
       dashboard's stand-in, which run_web_command extracts again after
       the command -- would be extracted under its own feet. */
    if ( victim == ch )
    {
	send_to_char( "Yeah right.\n\r", ch );
	return;
    }

    act( "$n purged $N.", ch, NULL, victim, TO_NOTVICT );
    snprintf( buf, sizeof(buf), "%s (mobile %d) purged %s %d.\n\r",
	      victim->short_descr,
	      victim->pIndexData != NULL ? victim->pIndexData->vnum : 0,
	      victim->in_room == ch->in_room ? "from this room," : "from elsewhere: room",
	      victim->in_room != NULL ? victim->in_room->vnum : 0 );
    send_to_char( buf, ch );
    victim->position = POS_STANDING;
    extract_char( victim, true );
    return;
}



void do_advance( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int level;
    int iLevel;
/*    int updown = 1; */

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' || !is_number( arg2 ) )
    {
	send_to_char( "Syntax: advance <char> <level>.\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg1 ) ) == NULL )
    {
	send_to_char( "That player is not here.\n\r", ch);
	return;
    }

    if( get_trust(ch) < 69 && victim != ch)
    {
       send_to_char("You can only advance yourself at your current level.\n\r",ch);
       return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    if ( !parse_int( arg2, 1, 70, &level ) )
    {
	send_to_char( "Level must be 1 to 70.\n\r", ch );
	return;
    }

    if ( level > get_trust( ch ) )
    {
	send_to_char( "Limited to your trust level.\n\r", ch );
	return;
    }

    /* The requested level was checked against the caller's trust; the
       victim's rank was not, so an implementor could demote trust 71 or
       the creator (review, 2026-10-22). */
    if ( victim != ch && rank_protects( ch, victim ) )
    {
	send_to_char( "They outrank you.\n\r", ch );
	return;
    }

    /* Before the level changes: a demotion resets everything to level 1,
       so without the copy on the disk nothing changes. */
    if ( !player_milestone_required( ch, victim, "advance" ) )
	return;

    /*
	* Lower level:
     *   Reset to level 1.
     *   Then raise again.
     *   Currently, an imp can lower another imp.
	*   -- Swiftest
	*/
    if ( level <= victim->level )
    {
	snprintf(buf, sizeof(buf),"%s is now level %d.\n\r",victim->name, level);
	send_to_char( buf, ch );
	send_to_char( "**** OOOOHHHHHHHHHH  NNNNOOOO ****\n\r", victim );
	victim->level    = 1;
	/* The immortal kit goes with the levels: each skill it raised is
	   put back (abilities.c); passing 66 again grants it afresh. */
	full_kit_revoke( victim );
	victim->exp      = exp_per_level(victim,victim->pcdata->points);
	victim->max_hit  = 20;
	victim->max_mana = 100;
	victim->max_move  = 100;
	pool_carry_clear( victim );
	victim->practice = 0;
	victim->train    = 0;
	victim->hit      = victim->max_hit;
	victim->mana     = victim->max_mana;
	victim->move     = victim->max_move;

	if(!IS_NPC(victim) )
	{
	  victim->pcdata->perm_hit	= 20;
	  victim->pcdata->perm_mana	= 100;
	  victim->pcdata->perm_move	= 100;
	}

/*	updown = -1; */
    }
    else
    {
	snprintf(buf, sizeof(buf),"%s is now level %d.\n\r",victim->name, level);
	send_to_char( buf, ch );
	send_to_char( "**** OOOOHHHHHHHHHH  YYYYEEEESSS ****\n\r", victim );
    }

    for ( iLevel = victim->level ; iLevel < level; iLevel++ )
    {
       send_to_char( "You raise a level!!  ", victim );
       victim->level = sh_int_clamp( victim->level + 1 );
       advance_level( victim, true );

    }
  victim->level = sh_int_clamp( victim->level - 1 );
  victim->exp = next_xp_level(victim);
  victim->level = sh_int_clamp( victim->level + 1 );

  /* victim->trust = 0; EC */

  /* do_check_psi holds the whole condition, including the 18-21
     awakening roll, which used to be open-coded here and at the other
     call site where it could not be logged. "levelup" is what makes
     it a fresh chance: a login passes no argument and never rolls. */
  do_check_psi(victim,"levelup");

  update_wizlist(victim,level);
  save_char_obj(victim);
  return;
}



void do_trust( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int level;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' || !is_number( arg2 ) )
    {
	send_to_char( "Syntax: trust <char> <level>.\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg1 ) ) == NULL )
    {
	send_to_char( "That player is not here.\n\r", ch);
	return;
    }

    if ( !parse_int( arg2, 0, LEVEL_TRUST_MAX, &level ) )
    {
	snprintf( buf, sizeof(buf),
	    "Level must be 0 (reset) or 1 to %d.\n\r", LEVEL_TRUST_MAX );
	send_to_char( buf, ch );
	return;
    }

    if ( level > get_trust( ch ) )
    {
	send_to_char( "Limited to your trust.\n\r", ch );
	return;
    }

    /* 71 is the creator's to give, and nobody else's -- a character at
       71 could otherwise pass it on (review, 2026-10-22). */
    if ( level >= LEVEL_TRUST_MAX && !is_creator( ch ) )
    {
	send_to_char( "Only the creator gives that trust.\n\r", ch );
	return;
    }

    /* Nothing stopped an implementor resetting the trust of anybody in
       the room, which would undo trust 71 the moment it was given. */
    if ( victim != ch && rank_protects( ch, victim ) )
    {
	send_to_char( "They outrank you.\n\r", ch );
	return;
    }

    snprintf(buf, sizeof(buf),"%s is now trusted at level %d.\n\r",victim->name, level);
    send_to_char(buf,ch);
    victim->trust = clamp_sh_int( level );

    /* Their access just changed; nothing used to say so, to them or to
       anyone else online. */
    if ( level == 0 )
        send_to_char( "Your trust has been reset to your own level.\n\r", victim );
    else
    {
        char note[MAX_STRING_LENGTH];

        snprintf( note, sizeof(note),
            "You have been trusted at level %d.\n\r", level );
        send_to_char( note, victim );
    }

    {
        char note[MAX_STRING_LENGTH];

        snprintf( note, sizeof(note), "%s set %s's trust to %d.",
                  ch->name, victim->name, level );
        log_string( note );
        /* It names both: no lower than either one's WIZINVIS. */
        wizinfo( note, UMAX( staff_notice_level( ch, LEVEL_IMMORTAL ),
                             staff_notice_level( victim, LEVEL_IMMORTAL ) ) );
    }
    return;
}



/*
 * CREATOR [<player> on|off] (owner, 2026-10-22): the creator's rank as a
 * saved flag. Alone it lists the creators online; with a name, the
 * founder grants or takes it -- nobody else may, and nobody may take it
 * from the founder. A player offline is changed in their file. Taking it
 * away also brings a WIZINVIS level down to the trust that remains, so
 * nobody stays hidden at a rank they no longer hold.
 */
void do_creator( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char how[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA offline_desc;
    CHAR_DATA *victim;
    bool offline = false;
    bool logging_in = false;
    bool on;

    argument = one_argument( argument, arg );
    one_argument( argument, how );

    if ( arg[0] == '\0' )
    {
        DESCRIPTOR_DATA *d;
        int count = 0;

        send_to_char( "Creators online:\n\r", ch );
        for ( d = descriptor_list; d != NULL; d = d->next )
        {
            CHAR_DATA *wch = d->original != NULL ? d->original : d->character;

            if ( d->connected != CON_PLAYING || wch == NULL
            ||   !is_creator_in_person( wch ) )
                continue;
            snprintf( buf, sizeof(buf), "  %s%s\n\r", wch->name,
                      is_creator_founder( wch ) ? " (founder)" : "" );
            send_to_char( buf, ch );
            count++;
        }
        if ( count == 0 )
            send_to_char( "  none\n\r", ch );
        send_to_char( "Syntax: creator <player> on|off\n\r", ch );
        return;
    }

    if ( !is_creator_founder( ch ) )
    {
        send_to_char( "Only the founding creator grants or takes that rank.\n\r", ch );
        return;
    }

    if ( str_cmp( how, "on" ) && str_cmp( how, "off" ) )
    {
        send_to_char( "Syntax: creator <player> on|off\n\r", ch );
        return;
    }
    on = !str_cmp( how, "on" );

    /* By name, seen or not; never a second copy of somebody online. */
    victim = player_in_game( arg, &logging_in );
    if ( victim != NULL && logging_in )
    {
        send_to_char( "They are logging in; try again in a moment.\n\r", ch );
        return;
    }
    if ( victim == NULL )
    {
        if ( ( victim = offline_player_load( &offline_desc, arg, NULL ) ) == NULL )
        {
            send_to_char( "No player by that name is online or saved.\n\r", ch );
            return;
        }
        offline = true;
    }

    if ( IS_NPC(victim) || victim->pcdata == NULL )
    {
        send_to_char( "Not on NPC's.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    if ( is_creator_founder( victim ) )
    {
        send_to_char( "The founder's rank is not yours to change.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    if ( victim->pcdata->creator == on )
    {
        snprintf( buf, sizeof(buf), "%s %s a creator already.\n\r",
                  victim->name, on ? "is" : "is not" );
        send_to_char( buf, ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    /* A rank changes nothing a snapshot would bring back, so a copy that
       did not land is said and the change goes ahead. */
    if ( !player_snapshot_milestone( victim, "creator", true ) )
        send_to_char( "(The snapshot before this did not land on the disk.)\n\r", ch );
    victim->pcdata->creator = on;
    if ( !on && victim->invis_level > get_trust( victim ) )
        victim->invis_level = clamp_sh_int( get_trust( victim ) );
    save_char_obj( victim );

    snprintf( buf, sizeof(buf), "%s %s the creator's rank%s.\n\r",
              victim->name, on ? "now holds" : "no longer holds",
              offline ? " (saved; they are offline)" : "" );
    send_to_char( buf, ch );
    if ( !offline )
        send_to_char( on ? "You have been given the creator's rank.\n\r"
                         : "The creator's rank has been taken from you.\n\r",
                      victim );

    snprintf( buf, sizeof(buf), "%s %s the creator's rank %s %s.", ch->name,
              on ? "granted" : "took", on ? "to" : "from", victim->name );
    log_string( buf );
    wizinfo( buf, LEVEL_CREATOR );

    if ( offline )
        extract_char( victim, true );
}


void do_restore( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *vch;
    DESCRIPTOR_DATA *d;

    one_argument( argument, arg );
    if (arg[0] == '\0' || !str_cmp(arg,"room"))
    {
    /* cure room */

	for (vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room)
	{
	    affect_strip(vch,gsn_plague);
	    affect_strip(vch,gsn_poison);
	    affect_strip(vch,gsn_blindness);
	    affect_strip(vch,gsn_sleep);
	    affect_strip(vch,gsn_curse);

	    vch->hit    = vch->max_hit;
	    vch->mana   = vch->max_mana;
	    vch->move   = vch->max_move;

	    update_pos( vch);
	    act("An angel glides down from heaven and cures all your wounds.",
		ch,NULL,vch,TO_VICT);
	}

	send_to_char("Room restored.\n\r",ch);
	return;

    }

    if ( get_trust(ch) >= 68 && !str_cmp(arg,"all"))
    {
    /* cure all */

	for (d = descriptor_list; d != NULL; d = d->next)
	{
	    victim = d->character;

	    if (victim == NULL || IS_NPC(victim))
		continue;

	    affect_strip(victim,gsn_plague);
	    affect_strip(victim,gsn_poison);
	    affect_strip(victim,gsn_blindness);
	    affect_strip(victim,gsn_sleep);
	    affect_strip(victim,gsn_curse);

	    victim->hit         = victim->max_hit;
	    victim->mana        = victim->max_mana;
	    victim->move        = victim->max_move;
      victim->pcdata->condition[COND_THIRST] = 100;
      victim->pcdata->condition[COND_FULL] = 100;
	    update_pos( victim);
	    if (victim->in_room != NULL)
	      act("An angel glides down from heaven and cures all your wounds.",
			ch,NULL,victim,TO_VICT);
	}
	send_to_char("All active players restored.\n\r",ch);
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    affect_strip(victim,gsn_plague);
    affect_strip(victim,gsn_poison);
    affect_strip(victim,gsn_blindness);
    affect_strip(victim,gsn_sleep);
    affect_strip(victim,gsn_curse);
    victim->hit  = victim->max_hit;
    victim->mana = victim->max_mana;
    victim->move = victim->max_move;
    if ( !IS_NPC(victim) && victim->pcdata != NULL )
    {
        victim->pcdata->condition[COND_THIRST] = 100;
        victim->pcdata->condition[COND_FULL] = 100;
    }
    update_pos( victim );
    act( "An angel glides down from heaven and cures all your wounds.",
	ch, NULL, victim, TO_VICT );
    act( "$N restored.", ch, NULL, victim, TO_CHAR );

    return;
}


/* Herbie command - allows lower-level immortals to use restore on players
 * Added for level 61 (Saints) to help players without full restore access
 */
void do_herbie( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *herbie;
    MOB_INDEX_DATA *herbie_idx;
    bool borrowed;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Syntax: herbie <player>\n\r", ch );
        send_to_char( "Sends Herbie the Angel to restore a player's health, mana, and movement.\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC(victim)
    ||   victim->desc == NULL || victim->desc->connected != CON_PLAYING )
    {
        send_to_char( "That player is not online.\n\r", ch );
        return;
    }

    if ( rank_protects( ch, victim ) && victim != ch )
    {
        send_to_char( "You cannot use herbie on someone of equal or higher level.\n\r", ch );
        return;
    }

    if ( victim->in_room == NULL )
    {
        send_to_char( "They don't seem to be anywhere.\n\r", ch );
        return;
    }

    /*
     * Send the Herbie who is already standing in his own room, so he
     * really does leave it to come. Only if none is loaded is one made,
     * and it still gets the whole visit rather than a short version.
     */
    herbie = NULL;
    {
        LIST_ITERATOR iter;
        CHAR_DATA *wch;

        FOR_EACH_CHARACTER( iter, wch )
        {
            if ( IS_NPC(wch) && wch->pIndexData != NULL
              && wch->pIndexData->vnum == MOB_VNUM_HERBIE
              && wch->in_room != NULL && wch->fighting == NULL )
            {
                herbie = wch;
                break;
            }
        }
    }

    borrowed = ( herbie == NULL );

    if ( borrowed )
    {
        herbie_idx = get_mob_index( MOB_VNUM_HERBIE );

        if ( herbie_idx == NULL )
        {
            /* No Herbie in the world and none to build: heal quietly. */
            act( "An angel named Herbie glides down from heaven and cures "
                 "all your wounds.", ch, NULL, victim, TO_VICT );
            victim->hit  = victim->max_hit;
            victim->mana = victim->max_mana;
            victim->move = victim->max_move;
        }
        else
        {
            herbie = create_mobile( herbie_idx );
            char_to_room( herbie, victim->in_room );
        }
    }

    if ( herbie != NULL )
        herbie_visit( herbie, victim );

    if ( borrowed && herbie != NULL )
        extract_char( herbie, TRUE );

    /*
     * What the real Herbie does not do. All of it is silent, so it cannot
     * give the visit away, and it is what makes the command worth having.
     */
    affect_strip( victim, gsn_plague );
    affect_strip( victim, gsn_poison );
    affect_strip( victim, gsn_blindness );
    affect_strip( victim, gsn_sleep );
    affect_strip( victim, gsn_curse );

    victim->move = victim->max_move;

    if ( victim->pcdata != NULL )
    {
        victim->pcdata->condition[COND_THIRST] = 100;
        victim->pcdata->condition[COND_FULL]   = 100;
    }

    update_pos( victim );

    snprintf( buf, sizeof(buf), "Herbie has visited %s.\n\r", victim->name );
    send_to_char( buf, ch );
    return;
}


void do_freeze( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Freeze whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    if ( rank_protects( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( IS_SET(victim->act, PLR_FREEZE) )
    {
	REMOVE_BIT(victim->act, PLR_FREEZE);
	send_to_char( "You can play again.\n\r", victim );
	snprintf(buf, sizeof(buf),"FREEZE flag removed from %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else
    {
	SET_BIT(victim->act, PLR_FREEZE);
	send_to_char( "You can't do ANYTHING!\n\r", victim );
	snprintf(buf, sizeof(buf),"%s is now FROZEN.\n\r",victim->name);
	send_to_char(buf, ch );
    }

    save_char_obj( victim );

    return;
}

void do_log( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Log whom?\n\r", ch );
	return;
    }

    if ( !str_cmp( arg, "all" ) )
    {
	if ( fLogAll )
	{
	    fLogAll = false;
	    send_to_char( "Log ALL off: only characters flagged with LOG <name> are watched.\n\r", ch );
	}
	else
	{
	    fLogAll = true;
	    send_to_char( "Log ALL on: every player is watched (tells by name only).\n\r", ch );
	}
	snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "%s turned LOG ALL %s.",
	    ch->name, fLogAll ? "on" : "off" );
	log_string( log_buf );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    /*
     * No level check, gods can log anyone.
     */
    /* A LOG staff touch is staff's from then on: lifting a warning no
       longer takes it off (warn_lift). */
    if ( victim->pcdata != NULL )
	victim->pcdata->warn_log = false;

    if ( IS_SET(victim->act, PLR_LOG) )
    {
	REMOVE_BIT(victim->act, PLR_LOG);
	snprintf(buf, sizeof(buf),"%s is no longer being LOGGED.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else
    {
	SET_BIT(victim->act, PLR_LOG);
	snprintf(buf, sizeof(buf),"%s is now being LOGGED.\n\r",victim->name);
	send_to_char( buf, ch );
    }

    return;
}


void do_noemote( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Noemote whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }


    if ( rank_protects( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( IS_SET(victim->comm, COMM_NOEMOTE) )
    {
	REMOVE_BIT(victim->comm, COMM_NOEMOTE);
	send_to_char( "Your emote command has been restored.\n\r", victim );
	snprintf(buf, sizeof(buf),"NO_EMOTE flag removed from %s.\n\r",victim->name);
	send_to_char(buf, ch );
    }
    else
    {
	SET_BIT(victim->comm, COMM_NOEMOTE);
	send_to_char( "Your emote command has been revoked!\n\r", victim );
	snprintf(buf, sizeof(buf),"NO_EMOTE flag set on %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }

    return;
}

void do_noshout( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Noshout whom?\n\r",ch);
	return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    if ( rank_protects( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( IS_SET(victim->comm, COMM_SHOUTBAN) )
    {
	REMOVE_BIT(victim->comm, COMM_SHOUTBAN);
	send_to_char( "You can shout again.\n\r", victim );
	snprintf(buf, sizeof(buf),"NO_SHOUT flag removed from %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }
    else
    {
	SET_BIT(victim->comm, COMM_SHOUTBAN);
	send_to_char( "You can't shout!\n\r", victim );
	snprintf(buf, sizeof(buf),"NO_SHOUT flag set on %s.\n\r",victim->name);
	send_to_char( buf, ch );
    }

    return;
}


void do_peace( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    CHAR_DATA *rch;
    CHAR_DATA *rch_next;

    if ( ch->in_room == NULL )
	return;

    for ( rch = ch->in_room->people; rch != NULL; rch = rch_next )
    {
	rch_next = rch->next_in_room;
	if ( rch->fighting != NULL )
	    stop_fighting( rch, true );
	if (IS_NPC(rch))
	{
	    remove_all_hates(rch);
	    if (IS_SET(rch->act,ACT_AGGRESSIVE))
		REMOVE_BIT(rch->act,ACT_AGGRESSIVE);
	    do_stop_hunting(rch,"of peace");
	}
    }

    act( "$n speaks a word of power and the battle is ended.",
	ch, NULL, NULL, TO_ROOM );

    send_to_char( "All is peaceful.\n\r", ch );
    return;
}



BAN_DATA *              ban_list;

/* Two ban entries name the same thing: the same address by family and
   bytes, however each was spelled, or the same host name. */
static bool ban_names_same( const char *a, const char *b )
{
    NET_ADDR x, y;

    if ( a == NULL || b == NULL )
        return FALSE;
    if ( net_addr_parse( a, &x ) && net_addr_parse( b, &y ) )
        return net_addr_equal( &x, &y );
    return !str_cmp( a, b );
}

void do_ban( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    BAN_DATA *pban;

    if ( IS_NPC(ch) )
	return;

    one_argument( argument, arg );
    /* An address is kept in its one canonical spelling, so an IPv6 ban
       typed whole matches the compressed form a connection arrives as;
       anything else is a host name (review, 2026-11-06). */
    net_addr_canonical( arg, arg, sizeof(arg) );

    if ( arg[0] == '\0' )
    {
        toc_strlcpy( buf, "Banned sites:\n\r", sizeof(buf) );
        for ( pban = ban_list; pban != NULL; pban = pban->next )
        {
            toc_strlcat( buf, pban->name, sizeof(buf) );
            toc_strlcat( buf, "\n\r", sizeof(buf) );
        }
        send_to_char( buf, ch );
        return;
    }

    for ( pban = ban_list; pban != NULL; pban = pban->next )
    {
	if ( ban_names_same( arg, pban->name ) )
	{
	    send_to_char( "That site is already banned!\n\r", ch );
	    return;
	}
    }

    pban            = alloc_mem( sizeof(*pban) );

    pban->name  = str_dup( arg );
    pban->next  = ban_list;
    ban_list    = pban;
    {
        NET_ADDR parsed;

        snprintf( buf, sizeof(buf), "%s is now banned%s.\n\r", pban->name,
                  net_addr_parse( pban->name, &parsed ) ? " (an address: matched exactly)"
                                                        : " (a host name: matched once it resolves)" );
    }
    send_to_char( buf, ch );
    ban_update( );
    return;
}

void do_allow( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    BAN_DATA *prev;
    BAN_DATA *curr;

    one_argument( argument, arg );
    net_addr_canonical( arg, arg, sizeof(arg) );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Remove which site from the ban list?\n\r", ch );
	return;
    }

    prev = NULL;
    for ( curr = ban_list; curr != NULL; prev = curr, curr = curr->next )
    {
	if ( ban_names_same( arg, curr->name ) )
	{
	    if ( prev == NULL )
		ban_list   = ban_list->next;
	    else
		prev->next = curr->next;

	    snprintf(buf, sizeof(buf),"%s is no longer banned.\n\r", curr->name);
	    send_to_char( buf, ch );
	    free_string( curr->name );
	    free_mem( curr, sizeof(*curr) );
	    ban_update( );
	    return;
	}
    }

    send_to_char( "Site is not banned.\n\r", ch );
    return;
}



void do_wizlock( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    extern bool wizlock;
    wizlock = !wizlock;

    if ( wizlock )
	send_to_char( "Game Wizlocked.\n\r", ch );
    else
	send_to_char( "Wizlock removed.\n\r", ch );

    return;
}

/* RT anti-newbie code */

void do_newlock( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    extern bool newlock;
    newlock = !newlock;

    if ( newlock )
	send_to_char( "New characters have been locked out.\n\r", ch );
    else
	send_to_char( "Newlock removed.\n\r", ch );

    return;
}


void do_slookup( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    int sn;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Lookup which skill or spell?\n\r", ch );
	return;
    }

    if ( !str_cmp( arg, "all" ) )
    {
	for ( sn = 0; sn < MAX_SKILL; sn++ )
	{
	    if ( skill_table[sn].name == NULL )
		break;
            snprintf( buf, sizeof(buf), "Sn: %3d  Slot: %3d  Skill/spell: '%s'\n\r",
                sn, skill_table[sn].slot, skill_table[sn].name );
            send_to_char( buf, ch );
	}
    }
    else
    {
	if ( ( sn = skill_lookup( arg ) ) < 0 )
	{
	    send_to_char( "No such skill or spell.\n\r", ch );
	    return;
	}

        snprintf( buf, sizeof(buf), "Sn: %3d  Slot: %3d  Skill/spell: '%s'\n\r",
            sn, skill_table[sn].slot, skill_table[sn].name );
        send_to_char( buf, ch );
    }

    return;
}

/* RT set replaces sset, mset, oset, and rset */

void do_set( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    argument = one_argument(argument,arg);

    if (arg[0] == '\0')
    {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  set player <name> <field> <value>\n\r",ch);
	send_to_char("  set mob   <name> <field> <value>\n\r",ch);
	send_to_char("  set obj   <name> <field> <value>\n\r",ch);
	send_to_char("  set room  <room> <field> <value>\n\r",ch);
	send_to_char("  set skill <name> <spell or skill> <value>\n\r",ch);
	return;
    }

    /* "player" as well as "mobile" and "character": when the target
       is a player that is the word an immortal reaches for, and it
       is not a prefix of any other subcommand here. */
    if (!str_prefix(arg,"mobile") || !str_prefix(arg,"character")
    ||  !str_prefix(arg,"player"))
    {
	char target[MAX_INPUT_LENGTH];

	/* A number is a mobile prototype being built (build.c); a name is
	   somebody in the world. No character is called "21002". */
	one_argument(argument,target);
	if (!str_prefix(arg,"mobile") && is_number(target))
	{
	    build_set_mob(ch,argument);
	    return;
	}
	do_mset(ch,argument);
	return;
    }

    if (!str_prefix(arg,"skill") || !str_prefix(arg,"spell"))
    {
	do_sset(ch,argument);
	return;
    }

    if (!str_prefix(arg,"object"))
    {
	char target[MAX_INPUT_LENGTH];

	/* A number is an object prototype being built (build.c). */
	one_argument(argument,target);
	if (is_number(target))
	{
	    build_set_obj(ch,argument);
	    return;
	}
	do_oset(ch,argument);
	return;
    }

    if (!str_prefix(arg,"room"))
    {
	do_rset(ch,argument);
	return;
    }
    /* echo syntax */
    do_set(ch,"");
}


static void sync_class_groups( CHAR_DATA *victim, int old_class, bool clear_all )
{
    int gn;

    if ( victim == NULL || IS_NPC(victim) || victim->pcdata == NULL )
	return;
    if ( clear_all )
    {
	for ( gn = 0; gn < MAX_GROUP; gn++ )
	    victim->pcdata->group_known[gn] = false;
    }
    else if ( old_class >= 0 && old_class < MAX_CLASS && old_class != victim->class )
    {
	if ( class_table[old_class].base_group != NULL
	&&   ( gn = group_lookup( class_table[old_class].base_group ) ) >= 0 )
	    victim->pcdata->group_known[gn] = false;
	if ( class_table[old_class].default_group != NULL
	&&   ( gn = group_lookup( class_table[old_class].default_group ) ) >= 0 )
	    victim->pcdata->group_known[gn] = false;
    }
    if ( ( gn = group_lookup( "rom basics" ) ) >= 0 )
	victim->pcdata->group_known[gn] = true;
    if ( victim->class >= 0 && victim->class < MAX_CLASS )
    {
	if ( class_table[victim->class].base_group != NULL
	&&   ( gn = group_lookup( class_table[victim->class].base_group ) ) >= 0 )
	    victim->pcdata->group_known[gn] = true;
	if ( class_table[victim->class].default_group != NULL
	&&   ( gn = group_lookup( class_table[victim->class].default_group ) ) >= 0 )
	    victim->pcdata->group_known[gn] = true;
    }
}

void do_sset( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int value = 100;
    int sn = 0;
    int mode = -1;
    bool fReset = false;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    argument = one_argument( argument, arg3 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
	send_to_char( "Syntax:\n\r", ch );
	send_to_char( "  set skill <name> <spell or skill> <0-100>\n\r", ch );
	send_to_char( "  set skill <name> regular  [0-100]  (mortal class/guild skills, default 100)\n\r", ch );
	send_to_char( "  set skill <name> class    [0-100]  (class/guild skills + hero skills, default 100)\n\r", ch );
	send_to_char( "  set skill <name> psionics [0-100]  (all psionic powers, default 100)\n\r", ch );
	send_to_char( "  set skill <name> all      [0-100]  (every playable skill/spell, default 100)\n\r", ch );
	send_to_char( "  set skill <name> reset             (clear all skills to 0)\n\r", ch );
	send_to_char( "  (use the name of the skill, not the number)\n\r", ch );
	return;
    }

    if ( !str_cmp( arg2, "all" ) )
	mode = SSET_MODE_ALL;
    else if ( !str_cmp( arg2, "class" ) )
	mode = SSET_MODE_CLASS;
    else if ( !str_cmp( arg2, "regular" ) )
	mode = SSET_MODE_REGULAR;
    else if ( !str_cmp( arg2, "psionics" ) || !str_cmp( arg2, "psi" ) )
	mode = SSET_MODE_PSIONICS;
    else if ( !str_cmp( arg2, "reset" ) )
	fReset = true;

    if ( mode < 0 && !fReset && arg3[0] == '\0' )
    {
	send_to_char( "Syntax: set skill <name> <spell or skill> <0-100>\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_NPC(victim) )
    {
	send_to_char( "Not on NPC's.\n\r", ch );
	return;
    }

    if ( victim != ch && rank_protects( ch, victim ) )
    {
	send_to_char( "They outrank you.\n\r", ch );
	return;
    }

    if ( fReset )
    {
	int cleared = 0;

	if ( arg3[0] != '\0' && strcmp( arg3, "0" ) != 0 )
	{
	    send_to_char( "Syntax: set skill <name> reset\n\r", ch );
	    return;
	}
	for ( sn = 0; sn < MAX_SKILL; sn++ )
	    if ( victim->pcdata->learned[sn] != 0 )
	    {
		victim->pcdata->learned[sn] = 0;
		cleared++;
	    }
	sync_class_groups( victim, victim->class, true );
	skill_grants_forget( victim );
	snprintf( buf, sizeof(buf), "All %s skills reset to 0 (%d cleared).\n\r",
		  victim->name, cleared );
	send_to_char( buf, ch );
	return;
    }

    if ( mode < 0 && ( sn = skill_lookup( arg2 ) ) < 0 )
    {
	send_to_char( "No such skill or spell.\n\r", ch );
	return;
    }

    /*
     * Snarf the value (bulk modes default to 100 when omitted).
     */
    if ( arg3[0] != '\0' )
    {
	if ( !is_number( arg3 ) )
	{
	    send_to_char( "Value must be numeric.\n\r", ch );
	    return;
	}

	if ( !parse_int( arg3, 0, 100, &value ) )
	{
	    send_to_char( "Value range is 0 to 100.\n\r", ch );
	    return;
	}
    }

    if ( mode >= 0 )
    {
	static bool mask[MAX_SKILL];
	int count = abilities_sset_mask( victim, mode, mask );
	const char *label = mode == SSET_MODE_CLASS    ? "class "
			  : mode == SSET_MODE_REGULAR  ? "regular "
			  : mode == SSET_MODE_PSIONICS ? "psionic " : "";

	for ( sn = 0; sn < MAX_SKILL; sn++ )
	    if ( mask[sn] )
		victim->pcdata->learned[sn] = clamp_sh_int( value );

	if ( mode == SSET_MODE_ALL )
	    snprintf( buf, sizeof(buf), "All %s skills set to %d (%d skills).\n\r",
		      victim->name, value, count );
	else
	    snprintf( buf, sizeof(buf), "%s %sskills set to %d (%d skills).\n\r",
		      victim->name, label, value, count );
	send_to_char( buf, ch );
    }
    else
    {
	bool unreached;

	/* A skill staff give works whatever the class, guild or race
	   (skill_granted, legacy.c); 0 takes the grant back. Asked before
	   the grant, so the note says when it is the grant that opens it. */
	victim->pcdata->granted[sn] = false;
	unreached = !skill_level_reached( victim, sn );
	victim->pcdata->learned[sn] = clamp_sh_int( value );
	victim->pcdata->granted[sn] = value > 0;
	if ( ch != victim )
	    snprintf( buf, sizeof(buf), "%s %s skill set to %d.\n\r",
		      victim->name, skill_table[sn].name, value );
	else
	    snprintf( buf, sizeof(buf), "Your %s skill is now %d.\n\r",
		      skill_table[sn].name, value );
	send_to_char( buf, ch );
	if ( value > 0 && unreached )
	{
	    snprintf( buf, sizeof(buf), "Granted: %s can use it now, whatever %s class.\n\r",
		      ch != victim ? victim->name : "you",
		      ch != victim ? "their" : "your" );
	    send_to_char( buf, ch );
	}
    }

    return;
}

/*
 * Which SET CHAR field arg2 names, read in do_mset's own order (an exact
 * name or a prefix, as each branch tests it), and whether that field takes
 * a number. A numeric field given text that is not a whole number in
 * range is refused before anything changes: the failed parse used to read
 * as -1, which several fields accepted (review, 2026-11-11: an overlong
 * HP set the maximum to -1).
 */
static bool mset_field_is_numeric( const char *field )
{
    static const struct { const char *name; bool prefix; bool numeric; } fields[] =
    {
	{ "str", false, true }, { "int", false, true }, { "wis", false, true },
	{ "dex", false, true }, { "con", false, true }, { "lck", false, true },
	{ "luck", false, true }, { "sex", true, true },
	{ "class", true, false }, { "guild", true, false },
	{ "castle", true, false }, { "castlehead", true, false },
	{ "level", true, true }, { "copper", true, true }, { "silver", true, true },
	{ "platinum", true, true }, { "gold", true, true }, { "hp", true, true },
	{ "mana", true, true }, { "end", true, true }, { "practice", true, true },
	{ "stash", true, true }, { "items", true, true }, { "carryitems", true, true },
	{ "maxitems", true, true }, { "encumbrance", true, true },
	{ "carryweight", true, true }, { "maxweight", true, true },
	{ "train", true, true }, { "align", true, true },
	{ "thirst", true, true }, { "drunk", true, true }, { "qp", true, true },
	{ "hunger", true, true }, { "timer", true, true }, { "race", true, false },
	{ "hunt", true, false }, { "annoy", true, false },
	{ "mountable", true, false }, { "were", true, true },
	{ "pkiller", true, false }, { "excon", true, false },
	{ "wanted", true, false }, { "freeze", true, false },
	{ "deny", true, false }, { "bank", true, true }, { "dcount", true, true },
	{ "pkills", true, true }, { "move", false, true }, { "maxmove", false, true },
	{ "exp", false, true }, { "hitroll", false, true }, { "damroll", false, true },
	{ "armor", false, true }, { "ac", false, true }, { "wimpy", false, true },
    };
    size_t i;

    for ( i = 0; i < sizeof(fields) / sizeof(fields[0]); i++ )
	if ( fields[i].prefix ? !str_prefix( field, fields[i].name )
			      : !str_cmp( field, fields[i].name ) )
	    return fields[i].numeric;
    return false;
}

void do_mset( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int value;

    smash_tilde( argument );
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    toc_strlcpy( arg3, argument, sizeof(arg3) );

    if ( arg1[0] == '\0' || arg2[0] == '\0' || arg3[0] == '\0' )
    {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  set char <name> <field> <value>\n\r",ch);
	send_to_char( "  Field being one of:\n\r",                      ch );
	send_to_char( "    str int wis dex con lck sex class level\n\r",    ch );
	send_to_char( "    race platinum gold silver copper hp mana end practice align\n\r",  ch );
	send_to_char( "    train thirst drunk hunger timer hunt annoy\n\r",ch );
	send_to_char( "    guild castle castlehead mountable were\n\r",	ch );
	send_to_char( "    pkiller excon wanted freeze deny bank dcount pkills\n\r", ch );
	send_to_char( "    move maxmove exp hitroll damroll armor wimpy color\n\r", ch );
	send_to_char( "    stash items encumbrance (0 resets items/encumbrance to default)\n\r", ch );
	return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    /* Only freeze and deny asked rank, so an implementor could SET the
       hit points of trust 71 or the creator (review, 2026-10-22). Asked
       before the snapshot, so a refusal leaves nothing behind. */
    if ( !IS_NPC(victim) && victim != ch && rank_protects( ch, victim ) )
    {
	send_to_char( "They outrank you.\n\r", ch );
	return;
    }

    /*
     * Snarf the value (which need not be numeric: the text fields read arg3
     * themselves). A field that takes a number refuses anything else here,
     * before the snapshot, so a refusal changes nothing.
     */
    if ( !parse_int( arg3, INT_MIN, INT_MAX, &value ) )
    {
	if ( mset_field_is_numeric( arg2 ) )
	{
	    send_to_char( "That field takes a whole number, and that is not one in range.\n\r", ch );
	    return;
	}
	value = -1;
    }

    /* A staff SET on a player can change anything; keep them as they were. */
    if ( !IS_NPC(victim) && !player_milestone_required( ch, victim, "staffset" ) )
	return;

    /*
	* Set something.
	*/
    if ( !str_cmp( arg2, "color" ) )
    {
	if ( IS_NPC(victim) || victim->pcdata == NULL )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}
	if ( !str_cmp( arg3, "on" ) )
	{
	    victim->pcdata->color = true;
	    color_update_defaults( victim, false );
	    save_char_obj( victim );
	    snprintf( buf, sizeof(buf), "Color enabled on %s.\n\r", victim->name );
	    send_to_char( buf, ch );
	    return;
	}
	if ( !str_cmp( arg3, "off" ) )
	{
	    victim->pcdata->color = false;
	    save_char_obj( victim );
	    snprintf( buf, sizeof(buf), "Color disabled on %s.\n\r", victim->name );
	    send_to_char( buf, ch );
	    return;
	}
	if ( !str_cmp( arg3, "default" ) || !str_cmp( arg3, "defaults" ) )
	{
	    victim->pcdata->color = true;
	    color_update_defaults( victim, true );
	    save_char_obj( victim );
	    snprintf( buf, sizeof(buf), "Color enabled and reset to defaults on %s.\n\r", victim->name );
	    send_to_char( buf, ch );
	    return;
	}
	send_to_char( "Usage: set char <name> color on|off|defaults\n\r", ch );
	return;
    }

    if ( !str_cmp( arg2, "str" ) )
    {
	if ( value < 3 || value > get_max_train(victim,STAT_STR) )
	{
	    snprintf(buf, sizeof(buf),"Strength range is 3 to %d\n\r.",
		get_max_train(victim,STAT_STR));
	    send_to_char(buf,ch);
	    return;
	}

   victim->perm_stat[STAT_STR] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Strength value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Strength is now %d.\n\r",value);

	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "int" ) )
    {
	if ( value < 3 || value > get_max_train(victim,STAT_INT) )
	{
	    snprintf(buf, sizeof(buf),
		"Intelligence range is 3 to %d.\n\r",
		get_max_train(victim,STAT_INT));
	    send_to_char(buf,ch);
	    return;
	}

   victim->perm_stat[STAT_INT] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Inteligence value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Inteligence is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "wis" ) )
    {
	if ( value < 3 || value > get_max_train(victim,STAT_WIS) )
	{
	    snprintf(buf, sizeof(buf),
		"Wisdom range is 3 to %d.\n\r",get_max_train(victim,STAT_WIS));
	    send_to_char( buf, ch );
	    return;
	}

   victim->perm_stat[STAT_WIS] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Wisdom value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Wisdom is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "dex" ) )
    {
	if ( value < 3 || value > get_max_train(victim,STAT_DEX) )
	{
	    snprintf(buf, sizeof(buf),
		"Dexterity ranges is 3 to %d.\n\r",
		get_max_train(victim,STAT_DEX));
	    send_to_char( buf, ch );
	    return;
	}

   victim->perm_stat[STAT_DEX] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Dexterity value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Dexterity is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "con" ) )
    {
	if ( value < 3 || value > get_max_train(victim,STAT_CON) )
	{
	    snprintf(buf, sizeof(buf),
		"Constitution range is 3 to %d.\n\r",
		get_max_train(victim,STAT_CON));
	    send_to_char( buf, ch );
	    return;
	}

   victim->perm_stat[STAT_CON] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Constitution value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Constitution is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "lck" ) || !str_cmp( arg2, "luck" ) )
    {
	if ( value < 3 || value > get_max_train(victim,STAT_LCK) )
	{
	    snprintf(buf, sizeof(buf),
		"Luck range is 3 to %d.\n\r",
		get_max_train(victim,STAT_LCK));
	    send_to_char( buf, ch );
	    return;
	}

   victim->perm_stat[STAT_LCK] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Luck value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Luck is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "sex" ) )
    {
	if ( value < 0 || value > 2 )
	{
	    send_to_char( "Sex range is 0 to 2.\n\r", ch );
	    return;
	}
	/*
	 * CHANGE SEX is an affect with a modifier. Left standing, it wore
	 * off after this and subtracted itself from the value set here,
	 * flipping the character again -- or past the end of the range.
	 * Lift it first, so what is set here is what stays.
	 */
	{
	    int sn_change_sex = skill_lookup( "change sex" );

	    if ( sn_change_sex > 0 && is_affected( victim, sn_change_sex ) )
		affect_strip( victim, sn_change_sex );
	}
   victim->sex = clamp_sh_int( value );

	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Sex on %s set to %s.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,
	  victim->sex == SEX_MALE    ? "male"   :
	  victim->sex == SEX_FEMALE  ? "female" : "sex-less");
	else
	  snprintf(buf, sizeof(buf),"You are now %s.\n\r",
	  victim->sex == SEX_MALE    ? "male"   :
	 victim->sex == SEX_FEMALE  ? "female" : "sex-less");
	send_to_char(buf,ch);
	if (!IS_NPC(victim))
      victim->pcdata->true_sex = clamp_sh_int( value );
	return;
    }

    if ( !str_prefix( arg2, "class" ) )
    {
	int class;

	if (IS_NPC(victim))
	{
	    send_to_char("Mobiles have no class.\n\r",ch);
	    return;
	}

        class = class_lookup(arg3);
        if ( class == -1 )
        {
            toc_strlcpy( buf, "Possible classes are: ", sizeof(buf) );
            for ( class = 0; class < MAX_CLASS; class++ )
            {
                if ( class > 0 )
                    toc_strlcat( buf, " ", sizeof(buf) );
                toc_strlcat( buf, class_table[class].name, sizeof(buf) );
            }
            toc_strlcat( buf, ".\n\r", sizeof(buf) );

            send_to_char(buf,ch);
            return;
        }

        {
            int old_class = victim->class;
            victim->class = clamp_sh_int( class );
            sync_class_groups( victim, old_class, false );
        }
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s Class now set to %s.\n\r",victim->name,class_table[class].name);
	else
	  snprintf(buf, sizeof(buf),"Your Class is now %s.\n\r",class_table[class].name);
	send_to_char(buf,ch);
	return;
    }


    if ( !str_prefix( arg2, "guild" ) )
    {
	int guild;

	if (IS_NPC(victim))
	{
	    send_to_char("Mobiles have no guild.\n\r",ch);
	    return;
	}

	if(victim->class == CLASS_MONK && ch->level < MAX_LEVEL)
	{
	  send_to_char("You can not set that guild.\n\r",ch);
	  return;
	}

        guild = guild_lookup(arg3);
        if ( guild == -1 || guild == GUILD_ANY )
        {
            toc_strlcpy( buf, "Possible guilds are: mage, cleric, warrior, ", sizeof(buf) );
            toc_strlcat( buf, "thief, none.\n\r", sizeof(buf) );

            send_to_char(buf,ch);
            return;
        }

        victim->pcdata->guild = clamp_sh_int( guild );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s Guild now set to %s.\n\r",victim->name,get_guildname(victim->pcdata->guild));
	else
	  snprintf(buf, sizeof(buf),"Your Guild is now %s.\n\r",get_guildname(victim->pcdata->guild));
	send_to_char(buf,ch);
	return;
    }


    if ( !str_prefix( arg2, "castle" ) )
    {
	int castle;

	if (IS_NPC(victim))
	{
	    send_to_char("Mobiles have no castle.\n\r",ch);
	    return;
	}

        castle = castle_lookup(arg3);
        if ( castle == -1 )
        {
            toc_strlcpy( buf, "Possible castles are: none, valhalla and rogue.", sizeof(buf) );

            send_to_char(buf,ch);
            return;
        }

        victim->pcdata->castle = clamp_sh_int( castle );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s Castle now set to %s.\n\r",victim->name,get_castlename(victim->pcdata->castle));
	else
	  snprintf(buf, sizeof(buf),"Your Castle is now %s.\n\r",get_castlename(victim->pcdata->castle));
	send_to_char(buf,ch);
	return;
    }


    if ( !str_prefix( arg2, "castlehead" ) )
    {
	if (IS_NPC(victim))
	{
	    send_to_char("Mobiles have no castle.\n\r",ch);
	    return;
	}

	if ( victim->pcdata->castle == 0 )
	{
	    send_to_char("That player is not a member of a castle.\n\r", ch);
	    return;
	}

	if ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") )
	{
	    SET_BIT(victim->act, PLR_CASTLEHEAD);
	    act("$N is now the head of the $t castle.", ch,
		get_castlename(victim->pcdata->castle), victim, TO_CHAR);
	    return;
	}

	if ( !str_prefix(arg3, "off") || !str_prefix(arg3, "no") )
	{
	    REMOVE_BIT(victim->act, PLR_CASTLEHEAD);
	    act("Now $N is not the head of the $t castle.", ch,
		get_castlename(victim->pcdata->castle), victim, TO_CHAR);
	    return;
	}

	send_to_char("Field should either be yes/no or on/off.\n\r", ch);
	return;
    }

    if ( !str_prefix( arg2, "level" ) )
    {
	if ( !IS_NPC(victim) )
	{
	    send_to_char( "Not on PC's.\n\r", ch );
	    return;
	}

	if ( value < 0 || value > 80 )
	{
	    send_to_char( "Level range is 0 to 80.\n\r", ch );
	    return;
	}

   victim->level = clamp_sh_int( value );
	snprintf(buf, sizeof(buf),"Level on %s now set to %d.\n\r",victim->short_descr,value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "copper" ) )
    {
        victim->new_copper = value;
        if(victim != ch)
          snprintf(buf, sizeof(buf),"Copper amount on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
        else
          snprintf(buf, sizeof(buf),"You now have %d Copper.\n\r",value);
        send_to_char(buf,ch);
        return;
    }

    if ( !str_prefix( arg2, "silver" ) )
    {
        victim->new_silver = value;
        if(victim != ch)
          snprintf(buf, sizeof(buf),"Silver amount on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
        else
          snprintf(buf, sizeof(buf),"You now have %d Silver.\n\r",value);
        send_to_char(buf,ch);
        return;
    }

    if ( !str_prefix( arg2, "platinum" ) )
    {
	victim->new_platinum = value;
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Platinum amount on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Platinum.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "gold" ) )
    {
	victim->new_gold = value;
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Gold amount on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Gold.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "hp" ) )
    {
	if ( value < -10 || value > POOL_MAX )
	{
	    send_to_char( "Hp range is -10 to 1,000,000,000 hit points.\n\r", ch );
	    return;
	}
        /* The base, under whatever bonuses stand (pool_set_base). */
        pool_set_base( victim, APPLY_HIT, value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Hit Points on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Hit Points.\n\r",value);
	send_to_char(buf,ch);
	if (!IS_NPC(victim))
            victim->pcdata->perm_hit = value;
	return;
    }

    if ( !str_prefix( arg2, "mana" ) )
    {
	if ( value < 0 || value > POOL_MAX )
	{
	    send_to_char( "Mana range is 0 to 1,000,000,000 mana points.\n\r", ch );
	    return;
	}
        pool_set_base( victim, APPLY_MANA, value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Mana value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Mana.\n\r",value);
	send_to_char(buf,ch);
	if (!IS_NPC(victim))
            victim->pcdata->perm_mana = value;
	return;
    }

    if ( !str_prefix( arg2, "end" ) )
    {
	if ( value < 0 || value > POOL_MAX )
	{
	    send_to_char( "Endurance range is 0 to 1,000,000,000 points.\n\r", ch );
	    return;
	}
        pool_set_base( victim, APPLY_MOVE, value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Endurance value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Endurance.\n\r",value);
	send_to_char(buf,ch);
	if (!IS_NPC(victim))
            victim->pcdata->perm_move = value;
	return;
    }

    if ( !str_prefix( arg2, "practice" ) )
    {
	if ( value < 0 || value > 250 )
	{
	    send_to_char( "Practice range is 0 to 250 sessions.\n\r", ch );
	    return;
	}
        victim->practice = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s Practices now set to %d.\n\r",victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Practices.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "items" ) || !str_cmp( arg2, "carryitems" )
    ||   !str_cmp( arg2, "maxitems" ) )
    {
	if ( IS_NPC(victim) || victim->pcdata == NULL )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}
	if ( value < 0 || value > 10000 )
	{
	    send_to_char( "Carry items range is 0 (default) to 10000.\n\r", ch );
	    return;
	}
	victim->pcdata->carry_n_override = value;
	save_char_obj( victim );
	if ( value == 0 )
	    snprintf( buf, sizeof(buf),
		"Reset %s's carry item limit to default (%d).\n\r",
		victim->name, can_carry_n( victim ) );
	else
	    snprintf( buf, sizeof(buf),
		"Set %s's carry item limit to %d.\n\r", victim->name, value );
	send_to_char( buf, ch );
	return;
    }

    if ( !str_cmp( arg2, "encumbrance" ) || !str_cmp( arg2, "carryweight" )
    ||   !str_cmp( arg2, "maxweight" ) )
    {
	if ( IS_NPC(victim) || victim->pcdata == NULL )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}
	if ( value < 0 || value > 1000000 )
	{
	    send_to_char( "Carry encumbrance range is 0 (default) to 1000000.\n\r", ch );
	    return;
	}
	victim->pcdata->carry_w_override = value;
	save_char_obj( victim );
	if ( value == 0 )
	    snprintf( buf, sizeof(buf),
		"Reset %s's carry encumbrance limit to default (%d).\n\r",
		victim->name, can_carry_w( victim ) );
	else
	    snprintf( buf, sizeof(buf),
		"Set %s's carry encumbrance limit to %d.\n\r", victim->name, value );
	send_to_char( buf, ch );
	return;
    }

    if ( !str_prefix( arg2, "stash" ) )
    {
	if ( IS_NPC(victim) || victim->pcdata == NULL )
	{
	    send_to_char( "Mobiles have nowhere to put anything.\n\r", ch );
	    return;
	}

	if ( value < STASH_SLOTS_START || value > STASH_SLOTS_MAX )
	{
	    snprintf( buf, sizeof(buf),
		"Stash range is %d to %d slots.\n\r",
		STASH_SLOTS_START, STASH_SLOTS_MAX );
	    send_to_char( buf, ch );
	    return;
	}

	/* Shrinking below what is already in there would strand items
	   nobody could reach: the count is checked on the way in, not on
	   the way out, so they would simply sit there unreturnable. */
	if ( value < stash_count( victim ) )
	{
	    snprintf( buf, sizeof(buf),
		"%s already has %d things stashed.\n\r",
		victim->name, stash_count( victim ) );
	    send_to_char( buf, ch );
	    return;
	}

	victim->pcdata->stash_max = value;
	if ( victim != ch )
	    snprintf( buf, sizeof(buf), "%s's stash now holds %d.\n\r",
		victim->name, value );
	else
	    snprintf( buf, sizeof(buf), "Your stash now holds %d.\n\r", value );
	send_to_char( buf, ch );
	save_char_obj( victim );
	return;
    }

    if ( !str_prefix( arg2, "train" ))
    {
	if (value < 0 || value > 50 )
	{
	    send_to_char("Training session range is 0 to 50 sessions.\n\r",ch);
	    return;
	}
        victim->train = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s Trains now set to %d.\n\r",victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"You now have %d Trains.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "align" ) )
    {
	if ( value < -1000 || value > 1000 )
	{
	    send_to_char( "Alignment range is -1000 to 1000.\n\r", ch );
	    return;
	}
        victim->alignment = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Alignment value on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Alignment is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "thirst" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value < -1 || value > 100 )
	{
	    send_to_char( "Thirst range is -1 to 100.\n\r", ch );
	    return;
	}

        victim->pcdata->condition[COND_THIRST] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Thirst value on %s now set to %d.\n\r",victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Thirst value is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "drunk" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value < -1 || value > 100 )
	{
	    send_to_char( "Drunk range is -1 to 100.\n\r", ch );
	    return;
	}

        victim->pcdata->condition[COND_DRUNK] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Drunk value on %s now set to %d.\n\r",victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Drunk value is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }
    if ( !str_prefix( arg2, "qp" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value > 100 && get_trust(ch) < 70 )
	    value = 100;

	victim->questpoints += value;

	if(victim != ch)
	  snprintf(buf, sizeof(buf),"QP value on %s advanced %d points.\n\r",victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your QP value advanced %d points.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_prefix( arg2, "hunger" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value < -1 || value > 100 )
	{
	    send_to_char( "Hunger range is -1 to 100.\n\r", ch );
	    return;
	}

        victim->pcdata->condition[COND_FULL] = clamp_sh_int( value );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Hunger value on %s now set to %d.\n\r",victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Hunger value is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if (!str_prefix( arg2, "timer" ) )
    {
	if ( value < 50 || value > 500 )
	{
	  send_to_char("Timer must be between 50 and 500\n\r",ch);
	  return;
	}

        victim->timer = value;
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Timer on %s now set to %d.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,value);
	else
	  snprintf(buf, sizeof(buf),"Your Timer is now %d.\n\r",value);
	send_to_char(buf,ch);
	return;
    }

    if (!str_prefix(arg2, "race" ) )
    {
	int race;

	race = race_lookup(arg3);

	if ( race == 0)
	{
	    send_to_char("That is not a valid race.\n\r",ch);
	    return;
	}

	if (!IS_NPC(victim) && !race_table[race].pc_race)
	{
	    send_to_char("That is not a valid player race.\n\r",ch);
	    return;
	}

        victim->race = clamp_sh_int( race );
	if(victim != ch)
	  snprintf(buf, sizeof(buf),"Race on %s now set to %s.\n\r",IS_NPC(victim) ? victim->short_descr : victim->name,race_table[victim->race].name);
	else
	  snprintf(buf, sizeof(buf),"Your Race is now %s.\n\r",race_table[victim->race].name);

	send_to_char(buf,ch);
	return;
    }

    if (!str_prefix(arg2, "hunt"))
    {
	CHAR_DATA *hunted;

	if ( (hunted = get_char_world(victim, arg3)) == NULL )
	{
	    send_to_char("Victim to hunt is not here.\n\r", ch);
	    return;
	}

	do_start_hunting(victim,hunted,0);

	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s is now Hunting %s.\n\r",victim->name,hunted->name);
	else
	  snprintf(buf, sizeof(buf),"%s is now Hunting you.\n\r",victim->name);
	send_to_char(buf, ch);
	return;
    }
    if (!str_prefix(arg2, "annoy"))
    {
	CHAR_DATA *hunted;

	if ( (hunted = get_char_world(victim, arg3)) == NULL )
	{
	    send_to_char("Victim to annoy is not here.\n\r", ch);
	    return;
	}

	do_start_hunting(victim,hunted,1);

	if(victim != ch)
	  snprintf(buf, sizeof(buf),"%s is now Annoying %s.\n\r",victim->name,hunted->name);
	else
	  snprintf(buf, sizeof(buf),"%s is now Annoying you.\n\r",victim->name);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "mountable" ) )
    {

      if(IS_NPC(victim) && !IS_SET(victim->act, ACT_AGGRESSIVE)
      && !IS_SET(victim->act, ACT_MOUNTABLE)
      && ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") ) )
	SET_BIT(victim->act, ACT_MOUNTABLE);
      else
      {
	send_to_char("Cant set PC's, aggressives, or mobs with mount flag.\n\r",ch);
	return;
      }

      snprintf(buf, sizeof(buf),"%s can now be used as a mount. Please slay/destroy\n",victim->name);
      send_to_char(buf,ch);
      send_to_char("after joy ride, or when mob is no longer of use to you.\n\r",ch);
      return;
    }

    if( !str_prefix(arg2, "were") )
    {
      if(value < 0 || value > 6)
      { send_to_char("Value must be between 0 and 6.\n\r",ch); return;}

      victim->were_shape.were_type  = value;
      victim->were_shape.name       = were_types[value].name;
      victim->were_shape.str        = were_types[value].str;
      victim->were_shape.dex	     = were_types[value].dex;
      victim->were_shape.con        = were_types[value].con;
      victim->were_shape.intel      = were_types[value].intel;
      victim->were_shape.wis	     = were_types[value].wis;
      victim->were_shape.hp	     = were_types[value].hp;
      victim->were_shape.can_carry      = were_types[value].can_carry;
      victim->were_shape.factor         = were_types[value].factor;
      victim->were_shape.mob_vnum       = were_types[value].mob_vnum;

/*      victim->were_shape.obj[0]         = NULL;*/

/* Above line commented out because it gives a pointer error
   and replaced with the line shown below - Rico */

      victim->were_shape.obj[0]         = 0;

      return;
    }

    if ( !str_prefix( arg2, "pkiller" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") || !str_cmp(arg3, "1") )
	{
	    victim->pcdata->pk_state = 1;
	    snprintf(buf, sizeof(buf), "%s is now a PKiller.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("You have been flagged as a PKiller by an immortal.\n\r", victim);
	}
	else if ( !str_prefix(arg3, "off") || !str_prefix(arg3, "no") || !str_cmp(arg3, "0") )
	{
	    victim->pcdata->pk_state = 0;
	    snprintf(buf, sizeof(buf), "PKiller flag removed from %s.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("Your PKiller status has been cleared by an immortal.\n\r", victim);
	}
	else
	    send_to_char("Pkiller: use on/off or yes/no or 1/0.\n\r", ch);
	return;
    }

    if ( !str_prefix( arg2, "excon" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") )
	{
	    SET_BIT(victim->act, PLR_EXCON);
	    snprintf(buf, sizeof(buf), "%s is now flagged EXCON.\n\r", victim->name);
	    send_to_char(buf, ch);
	}
	else if ( !str_prefix(arg3, "off") || !str_prefix(arg3, "no") )
	{
	    REMOVE_BIT(victim->act, PLR_EXCON);
	    snprintf(buf, sizeof(buf), "EXCON flag removed from %s.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("Your EXCON status has been cleared.\n\r", victim);
	}
	else
	    send_to_char("Excon: use on/off or yes/no.\n\r", ch);
	return;
    }

    if ( !str_prefix( arg2, "wanted" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") )
	{
	    SET_BIT(victim->act, PLR_WANTED);
	    snprintf(buf, sizeof(buf), "%s is now WANTED.\n\r", victim->name);
	    send_to_char(buf, ch);
	}
	else if ( !str_prefix(arg3, "off") || !str_prefix(arg3, "no") )
	{
	    REMOVE_BIT(victim->act, PLR_WANTED);
	    snprintf(buf, sizeof(buf), "WANTED flag removed from %s.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("You are no longer WANTED.\n\r", victim);
	}
	else
	    send_to_char("Wanted: use on/off or yes/no.\n\r", ch);
	return;
    }

    if ( !str_prefix( arg2, "freeze" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( rank_protects( ch, victim ) )
	{
	    send_to_char("You failed.\n\r", ch);
	    return;
	}

	if ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") )
	{
	    SET_BIT(victim->act, PLR_FREEZE);
	    snprintf(buf, sizeof(buf), "%s is now FROZEN.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("You can't do ANYTHING!\n\r", victim);
	    save_char_obj(victim);
	}
	else if ( !str_prefix(arg3, "off") || !str_prefix(arg3, "no") )
	{
	    REMOVE_BIT(victim->act, PLR_FREEZE);
	    snprintf(buf, sizeof(buf), "FREEZE flag removed from %s.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("You can play again.\n\r", victim);
	    save_char_obj(victim);
	}
	else
	    send_to_char("Freeze: use on/off or yes/no.\n\r", ch);
	return;
    }

    if ( !str_prefix( arg2, "deny" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	/* DENY and UNDENY are the creator's (2026-10-22); SET's own
	   route to the same flag must not reopen them (review). */
	if ( !is_creator( ch ) )
	{
	    send_to_char( "Only the creator sets or lifts a denial.\n\r", ch );
	    return;
	}

	if ( rank_protects( ch, victim ) )
	{
	    send_to_char("You failed.\n\r", ch);
	    return;
	}

	if ( !str_prefix(arg3, "on") || !str_prefix(arg3, "yes") )
	{
	    SET_BIT(victim->act, PLR_DENY);
	    snprintf(buf, sizeof(buf), "%s has been DENIED access.\n\r", victim->name);
	    send_to_char(buf, ch);
	    send_to_char("You are denied access!\n\r", victim);
	    save_char_obj(victim);
	}
	else if ( !str_prefix(arg3, "off") || !str_prefix(arg3, "no") )
	{
	    REMOVE_BIT(victim->act, PLR_DENY);
	    snprintf(buf, sizeof(buf), "DENY flag removed from %s.\n\r", victim->name);
	    send_to_char(buf, ch);
	    save_char_obj(victim);
	}
	else
	    send_to_char("Deny: use on/off or yes/no.\n\r", ch);
	return;
    }

    if ( !str_prefix( arg2, "bank" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value < 0 )
	{
	    send_to_char("Bank balance cannot be negative.\n\r", ch);
	    return;
	}

	victim->pcdata->bank = value;
	snprintf(buf, sizeof(buf), "%s bank balance set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "dcount" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value < 0 )
	{
	    send_to_char("Death count cannot be negative.\n\r", ch);
	    return;
	}

	victim->pcdata->dcount = value;
	snprintf(buf, sizeof(buf), "%s death count set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "pkills" ) )
    {
	if ( IS_NPC(victim) )
	{
	    send_to_char( "Not on NPC's.\n\r", ch );
	    return;
	}

	if ( value < 0 )
	{
	    send_to_char("PK kill count cannot be negative.\n\r", ch);
	    return;
	}

	victim->pcdata->pkills_given   = value;
	victim->pcdata->pkills_received = value;
	snprintf(buf, sizeof(buf), "%s PK kills (given and received) set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "move" ) )
    {
	if ( value < 0 || value > POOL_MAX )
	{
	    send_to_char( "Move range is 0 to 1,000,000,000.\n\r", ch );
	    return;
	}
	victim->move = value;
	snprintf(buf, sizeof(buf), "%s movement set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "maxmove" ) )
    {
	if ( value < 1 || value > POOL_MAX )
	{
	    send_to_char( "Maximum move range is 1 to 1,000,000,000.\n\r", ch );
	    return;
	}
	victim->max_move = value;
	victim->pool_carry[POOL_CARRY_MOVE] = 0;     /* the maximum, exactly */
	if ( victim->move > victim->max_move )
	    victim->move = victim->max_move;
	snprintf(buf, sizeof(buf), "%s maximum movement set to %d.\n\r",
		 victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "exp" ) )
    {
	if ( value < 0 )
	{
	    send_to_char( "Experience cannot be negative.\n\r", ch );
	    return;
	}
	victim->exp = value;
	snprintf(buf, sizeof(buf), "%s experience set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "hitroll" ) )
    {
	if ( value < -500 || value > 500 )
	{
	    send_to_char( "Hitroll range is -500 to 500.\n\r", ch );
	    return;
	}
	victim->hitroll = clamp_sh_int( value );
	snprintf(buf, sizeof(buf), "%s hitroll set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "damroll" ) )
    {
	if ( value < -500 || value > 500 )
	{
	    send_to_char( "Damroll range is -500 to 500.\n\r", ch );
	    return;
	}
	victim->damroll = clamp_sh_int( value );
	snprintf(buf, sizeof(buf), "%s damroll set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "armor" ) || !str_cmp( arg2, "ac" ) )
    {
	int index;

	if ( value < -2000 || value > 2000 )
	{
	    send_to_char( "Armour range is -2000 to 2000.\n\r", ch );
	    return;
	}
	/* All four classes together: setting one and not the others is
	   almost never what is meant, and armour is read per class. */
	for ( index = 0; index < 4; index++ )
	    victim->armor[index] = clamp_sh_int( value );
	snprintf(buf, sizeof(buf), "%s armour set to %d (all four classes).\n\r",
		 victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "wimpy" ) )
    {
	if ( value < 0 || value > POOL_MAX )
	{
	    snprintf( buf, sizeof(buf), "Wimpy range is 0 to %d.\n\r", POOL_MAX );
	    send_to_char( buf, ch );
	    return;
	}
	victim->wimpy = value;
	snprintf(buf, sizeof(buf), "%s wimpy set to %d.\n\r", victim->name, value);
	send_to_char(buf, ch);
	return;
    }

    /*
     * Generate usage message.
     */
    do_mset( ch, "" );
    return;
}

void do_string( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char type [MAX_INPUT_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;

    smash_tilde( argument );
    argument = one_argument( argument, type );
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    toc_strlcpy( arg3, argument, sizeof(arg3) );

    if ( type[0] == '\0' || arg1[0] == '\0' || arg2[0] == '\0' || arg3[0] == '\0' )
    {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  string char <name> <field> <string>\n\r",ch);
	send_to_char("    fields: name short long desc title spec\n\r",ch);
	send_to_char("  string obj  <name> <field> <string>\n\r",ch);
	send_to_char("    fields: name short long extended action_to_room\n\r",ch);
        send_to_char("            action_to_char\n\r",ch);
	return;
    }

    if (!str_prefix(type,"character") || !str_prefix(type,"mobile"))
    {
	if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
	{
	    send_to_char( "They aren't here.\n\r", ch );
	    return;
	}

	if ( victim_outranks( ch, victim ) )
	{
	    send_to_char( "You failed.\n\r", ch );
	    return;
	}

	/* string something */

	if ( !str_prefix( arg2, "name" ) )
	{
	    if ( !IS_NPC(victim) )
	    {
		send_to_char( "Not on PC's.\n\r", ch );
		return;
	    }

	    snprintf(buf, sizeof(buf),"Name on %s now set as: ",victim->name);
	    send_to_char(buf,ch);
	    free_string( victim->name );
	    victim->name = str_dup( arg3 );
	    snprintf(buf, sizeof(buf),"%s.\n\r",victim->name);
	    send_to_char(buf,ch);
	    return;
	}

	if ( !str_prefix( arg2, "description" ) )
	{
	    free_string(victim->description);
	    victim->description = str_dup(arg3);
	    snprintf(buf, sizeof(buf),"Description now: %s.\n\r",victim->short_descr);
	    send_to_char(buf,ch);
	    return;
	}

	if ( !str_prefix( arg2, "short" ) )
	{
	    free_string( victim->short_descr );
	    victim->short_descr = str_dup( arg3 );
	    snprintf(buf, sizeof(buf),"Short Desc now: %s.\n\r",victim->short_descr);
	    send_to_char(buf,ch);
	    return;
	}

        if ( !str_prefix( arg2, "long" ) )
        {
            free_string( victim->long_descr );
            toc_strlcat(arg3,"\n\r", sizeof(arg3));
            victim->long_descr = str_dup( arg3 );
            snprintf(buf, sizeof(buf),"Long Desc now: %s.\n\r",victim->long_descr);
            send_to_char(buf,ch);
            return;
        }

	if ( !str_prefix( arg2, "title" ) )
	{
	    if ( IS_NPC(victim) )
	    {
		send_to_char( "Not on NPC's.\n\r", ch );
		return;
	    }

	    set_title( victim, arg3 );
	    /* Set by hand, so a level-up must not take it away. */
	    victim->pcdata->title_custom = true;
	    snprintf(buf, sizeof(buf),"New title now in place on %s.\n\r",victim->name);
	    send_to_char(buf,ch);
	    return;
	}

	if ( !str_prefix( arg2, "spec" ) )
	{
	    if ( !IS_NPC(victim) )
	    {
		send_to_char( "Not on PC's.\n\r", ch );
		return;
	    }

	    if ( ( victim->spec_fun = spec_lookup( arg3 ) ) == 0 )
	    {
		send_to_char( "No such spec fun.\n\r", ch );
		return;
	    }

	    snprintf(buf, sizeof(buf),"Special Procedure now active on %s.\n\r",victim->short_descr);
	    send_to_char(buf,ch);
	    return;
	}
    }

    if (!str_prefix(type,"object"))
    {
	/* string an obj */

	if ( ( obj = get_obj_world( ch, arg1 ) ) == NULL )
	{
	    send_to_char( "Nothing like that in heaven or earth.\n\r", ch );
	    return;
	}

	if ( !str_prefix( arg2, "name" ) )
	{
	    snprintf(buf, sizeof(buf),"Name on %s is now ",obj->name);
	    send_to_char(buf,ch);
	    free_string( obj->name );
	    obj->name = str_dup( arg3 );
	    snprintf(buf, sizeof(buf),"%s.\n\r",obj->name);
	    send_to_char(buf,ch);
	    return;
	}

	if ( !str_prefix( arg2, "short" ) )
	{
	    free_string( obj->short_descr );
	    obj->short_descr = str_dup( arg3 );
	    snprintf(buf, sizeof(buf),"Short Desc: %s.\n\r",obj->short_descr);
	    send_to_char(buf,ch);
	    return;
	}

	if ( !str_prefix( arg2, "long" ) )
	{
	    free_string( obj->description );
	    obj->description = str_dup( arg3 );
	    snprintf(buf, sizeof(buf),"Long Desc: %s.\n\r",obj->description);
	    send_to_char(buf,ch);
	    return;
	}

/* Object action restrings coded by Ricochet on 1/17/98 */
/* Look in save.c merc.h handler.c for the other parts of this code */

        if ( !str_prefix( arg2, "action_to_room"))
        {
            free_string( obj->action_to_room);
            obj->action_to_room = str_dup(arg3);
            snprintf(buf, sizeof(buf),"Action to room: %s.\n\r",obj->action_to_room);
            send_to_char(buf,ch);
            return;
        }

        if (!str_prefix( arg2, "action_to_char"))
        {
            free_string(obj->action_to_char);
            obj->action_to_char = str_dup(arg3);
            snprintf(buf, sizeof(buf),"Action to char: %s.\n\r",obj->action_to_char);
            send_to_char(buf,ch);
            return;
        }

	if ( !str_prefix( arg2, "ed" ) || !str_prefix( arg2, "extended"))
	{
	    EXTRA_DESCR_DATA *ed;

	    argument = one_argument( argument, arg3 );
	    if ( argument == NULL )
	    {
		send_to_char( "Syntax: oset <object> ed <keyword> <string>\n\r",
		    ch );
		return;
	    }

	    {
		/* argument is a pointer: sizeof(argument) was 8, so the
		   newline was dropped from any description of 7+ chars. */
		char edbuf[MAX_STRING_LENGTH];

		toc_strlcpy( edbuf, argument, sizeof(edbuf) );
		toc_strlcat( edbuf, "\n\r", sizeof(edbuf) );
		ed                  = extra_descr_new( );
		ed->description     = str_dup( edbuf );
	    }

	    ed->keyword         = str_dup( arg3     );
	    ed->next            = obj->extra_descr;
	    obj->extra_descr    = ed;
	    snprintf(buf, sizeof(buf),"Extended Description on %s set.\n\r",obj->name);
	    send_to_char(buf,ch);
	    return;
	}
    }


    /* echo bad use message */
    do_string(ch,"");
}



void do_oset( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int value;
    bool value_ok;

    smash_tilde( argument );
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    toc_strlcpy( arg3, argument, sizeof(arg3) );

    if ( arg1[0] == '\0' || arg2[0] == '\0' || arg3[0] == '\0' )
    {
	send_to_char("Syntax:\n\r",ch);
	send_to_char("  set obj <object> <field> <value>\n\r",ch);
	send_to_char("  Field being one of:\n\r",                               ch );
	send_to_char("    value0 value1 value2 value3 value4 (v1-v4)\n\r",      ch );
	send_to_char("    extra wear level weight cost timer type\n\r",              ch );
	send_to_char("    condition material\n\r",                                 ch );
	send_to_char("    name short long        (text, not numbers)\n\r",         ch );
	return;
    }

    if ( ( obj = get_obj_world( ch, arg1 ) ) == NULL )
    {
	send_to_char( "Nothing like that in heaven or earth.\n\r", ch );
	return;
    }

    if( (obj->item_type == ITEM_PORTAL
      || obj->item_type == ITEM_MANIPULATION )
    && get_trust(ch) < MAX_LEVEL)
    {
      send_to_char("You can not set this item.\n\r",ch);
      return;
    }

    /*
     * Snarf the value (which need not be numeric: the text and flag fields
     * read arg3 themselves). A numeric field refuses anything that is not
     * a whole number in int's range.
     */
    value_ok = parse_int( arg3, INT_MIN, INT_MAX, &value );
    if ( !value_ok )
	value = 0;

    /*
     * Set something.
     */
    if ( !str_cmp( arg2, "value0" ) || !str_cmp( arg2, "v0" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
	obj->value[0] = UMIN(50,value);
	snprintf(buf, sizeof(buf),"V0 on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "value1" ) || !str_cmp( arg2, "v1" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
       if(obj->item_type == ITEM_WEAPON && value > 75 )
       {
	 send_to_char("You don't need weapon that powerful. 75 is Max.\n\r",ch);
	 return;
       }

       obj->value[1] = value;
	snprintf(buf, sizeof(buf),"V1 on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
       return;
    }

    if ( !str_cmp( arg2, "value2" ) || !str_cmp( arg2, "v2" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
       if(obj->item_type == ITEM_WEAPON && value > 75 )
       {
	 send_to_char("You don't need a weapon that powerful. 75 is Max.\n\r",ch);
	 return;
       }

	obj->value[2] = value;
	snprintf(buf, sizeof(buf),"V2 on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "value3" ) || !str_cmp( arg2, "v3" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
	obj->value[3] = value;
	snprintf(buf, sizeof(buf),"V3 on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_cmp( arg2, "value4" ) || !str_cmp( arg2, "v4" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
	obj->value[4] = value;
	snprintf(buf, sizeof(buf),"V4 on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "extra" ) )
    {
        int updated;

        /* Letters, as area files and STAT write them. clamp_sh_int used to
           cap this at 32767 while extra_flags is an int, so ITEM_ROT_DEATH
           at bit P (32768) and everything above it could not be set. */
        if ( !flags_from_argument( arg3, obj->extra_flags, &updated ) )
        {
            send_to_char( "Extra flags are letters: 'extra AGH'.\n\r", ch );
            send_to_char( "Lead with + to add or - to remove, or give a number.\n\r", ch );
            return;
        }

        obj->extra_flags = updated;
        snprintf(buf, sizeof(buf),"Extra flags on %s are now: %s\n\r",
                 obj->short_descr, extra_bit_name( obj->extra_flags ));
        send_to_char(buf, ch);
        return;
    }

    if ( !str_prefix( arg2, "wear" ) )
    {
        int updated;

        if ( !flags_from_argument( arg3, obj->wear_flags, &updated ) )
        {
            send_to_char( "Wear flags are letters: 'wear AD' for take and body.\n\r", ch );
            send_to_char( "Lead with + to add or - to remove, or give a number.\n\r", ch );
            return;
        }

        obj->wear_flags = clamp_sh_int( updated );
        snprintf(buf, sizeof(buf),"Wear flags on %s set to %d.\n\r",
                 obj->short_descr, (int) obj->wear_flags);
        send_to_char(buf, ch);
        return;
    }

    if ( !str_prefix( arg2, "level" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
   obj->level = clamp_sh_int( value );
	snprintf(buf, sizeof(buf),"Level on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "weight" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
   obj->weight = clamp_sh_int( value );
	snprintf(buf, sizeof(buf),"Weight on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "cost" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
	obj->cost = value;
	snprintf(buf, sizeof(buf),"Cost on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "timer" ) )
    {
	if ( !value_ok )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
   obj->timer = clamp_sh_int( value );
	snprintf(buf, sizeof(buf),"Timer on %s set to %d.\n\r",obj->short_descr,value);
	send_to_char(buf, ch);
	return;
    }

    if ( !str_prefix( arg2, "type" ) )
    {
      if(get_trust(ch) < MAX_LEVEL)
      {
	send_to_char("Your level isn't high enough to set object types.\n\r",ch);
	return;
      }

      if ( !value_ok )
      {
	send_to_char( "That is not a valid number.\n\r", ch );
	return;
      }
      obj->item_type = clamp_sh_int( value );
      snprintf(buf, sizeof(buf),"Type on %s set to %d.\n\r",obj->short_descr,value);
      send_to_char(buf,ch);
      return;
    }
    if ( !str_cmp( arg2, "name" ) )
    {
	free_string( obj->name );
	obj->name = str_dup( arg3 );
	snprintf(buf, sizeof(buf),"Keywords on %s set to '%s'.\n\r",
		 obj->short_descr, arg3);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "short" ) )
    {
	free_string( obj->short_descr );
	obj->short_descr = str_dup( arg3 );
	snprintf(buf, sizeof(buf),"Short description set to '%s'.\n\r", arg3);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "long" ) )
    {
	free_string( obj->description );
	obj->description = str_dup( arg3 );
	snprintf(buf, sizeof(buf),"Long description set to '%s'.\n\r", arg3);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "condition" ) )
    {
	if ( !value_ok || value < 0 || value > 100 )
	{
	    send_to_char( "Condition range is 0 to 100.\n\r", ch );
	    return;
	}
	obj->condition = clamp_sh_int( value );
	snprintf(buf, sizeof(buf),"Condition on %s set to %d.\n\r",
		 obj->short_descr, value);
	send_to_char(buf,ch);
	return;
    }

    if ( !str_cmp( arg2, "material" ) )
    {
	if ( !is_number( arg3 ) )
	{
	    send_to_char( "Material must be numeric.\n\r", ch );
	    return;
	}
	obj->material = clamp_sh_int( value );
	snprintf(buf, sizeof(buf),"Material on %s set to %d.\n\r",
		 obj->short_descr, value);
	send_to_char(buf,ch);
	return;
    }

    /*
     * Generate usage message.
     */
    do_oset( ch, "" );
    return;
}



/*
 * ------------------------------------------------------------------------
 * Building rooms in game.
 * ------------------------------------------------------------------------
 */

/*
 * Rooms made in game live in the builder area and are nobody's work but
 * the builder's. Rooms that came out of a shipped .are file are somebody
 * else's, and changing one is an implementor's call.
 */
bool may_edit_room( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    if ( room == NULL )
        return false;

    /* A dungeon's room lives for one run, and its exits' words are
       literals an edit would free (review, 2026-12-02): nobody edits one. */
    if ( dungeon_room( room ) )
        return false;

    /* The builder workshop and any ANEW area with a declared range are
       freely editable by whoever may build there; a shipped area is an
       implementor's call. */
    if ( area_is_buildable( room->area ) )
        return may_build_area( ch, room->area );

    return get_trust( ch ) >= MAX_LEVEL;
}


/*
 * Whether this character may build in this area. An implementor may build
 * anywhere. Otherwise the area's Builders list decides: empty, "All", or a
 * name match (a space-separated list) lets the builder in. The builder
 * workshop (new_area) is open to any immortal who reached these commands.
 */
bool may_build_area( CHAR_DATA *ch, AREA_DATA *pArea )
{
    char arg[MAX_INPUT_LENGTH];
    const char *list;

    if ( ch == NULL || pArea == NULL )
        return false;

    if ( get_trust( ch ) >= MAX_LEVEL )
        return true;

    if ( pArea == new_area )
        return true;

    list = pArea->builders;
    if ( list == NULL || list[0] == '\0' || !str_cmp( list, "All" ) )
        return true;

    while ( *list != '\0' )
    {
        list = one_argument_const( list, arg );
        if ( arg[0] != '\0' && !str_cmp( arg, ch->name ) )
            return true;
    }

    return false;
}


/* A file-name slug from an area name: lowercase letters and digits, every
   other run collapsed to a single underscore, then ".are". */
static void area_slug( const char *name, char *out, size_t size )
{
    size_t o = 0;
    bool last_us = false;

    for ( ; *name != '\0' && o < size - 6; name++ )
    {
        if ( isalnum( (unsigned char) *name ) )
        {
            out[o++] = LOWER( *name );
            last_us  = false;
        }
        else if ( !last_us && o > 0 )
        {
            out[o++] = '_';
            last_us  = true;
        }
    }
    while ( o > 0 && out[o - 1] == '_' )
        o--;
    if ( o == 0 )
        out[o++] = 'a';
    out[o] = '\0';
    toc_strlcat( out, ".are", size );
}


/*
 * ANEW <low> <high> <name> -- make a new buildable area with its own vnum
 * range. It writes a stub .are (an #AREADATA header and an empty #ROOMS
 * section) in built/, lists it in built/built.lst so it loads next boot
 * (after area.lst), and links it live
 * so building can start at once. GOTO a vnum in the range to make a room;
 * RSAVE writes the rooms into the file.
 */
void do_anew( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char slug[MAX_INPUT_LENGTH];
    char why[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea;
    FILE *fp;
    int lo, hi, vnum;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    smash_tilde( argument );

    if ( arg1[0] == '\0' || arg2[0] == '\0' || argument[0] == '\0'
      || !is_number( arg1 ) || !is_number( arg2 ) )
    {
        send_to_char( "Syntax: anew <low vnum> <high vnum> <name>\n\r", ch );
        send_to_char( "  e.g.  anew 31000 31099 The Sunken Grotto\n\r", ch );
        return;
    }

    if ( !parse_int( arg1, 1, MAX_VNUM, &lo )
      || !parse_int( arg2, 1, MAX_VNUM, &hi ) || lo > hi )
    {
        snprintf( buf, sizeof(buf),
                  "Vnums run from 1 to %d, low first.\n\r", MAX_VNUM );
        send_to_char( buf, ch );
        return;
    }

    if ( hi - lo + 1 > 5000 )
    {
        send_to_char( "That range is enormous; keep an area under 5000 "
                      "vnums.\n\r", ch );
        return;
    }

    /* The dungeons' runtime rooms (dungeon.h) are empty between runs but
       never an area's (review, 2026-12-02). */
    if ( lo <= DUNGEON_ROOM_HI && hi >= DUNGEON_ROOM_LO )
    {
        snprintf( buf, sizeof(buf), "Vnums %d-%d are the dungeons'; pick another range.\n\r",
                  DUNGEON_ROOM_LO, DUNGEON_ROOM_HI );
        send_to_char( buf, ch );
        return;
    }

    /* The range must be empty and must not overlap another area's. */
    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        if ( pArea->min_vnum > 0 && lo <= pArea->max_vnum && hi >= pArea->min_vnum )
        {
            snprintf( buf, sizeof(buf),
                      "That overlaps %s (%d-%d).\n\r",
                      pArea->name != NULL ? area_shown_name( pArea->name ) : "another area",
                      pArea->min_vnum, pArea->max_vnum );
            send_to_char( buf, ch );
            return;
        }
    }

    for ( vnum = lo; vnum <= hi; vnum++ )
    {
        if ( get_room_index( vnum ) != NULL || get_mob_index( vnum ) != NULL
          || get_obj_index( vnum ) != NULL )
        {
            snprintf( buf, sizeof(buf),
                      "Vnum %d is already in use; pick an empty range "
                      "(try RLIST or VNUM).\n\r", vnum );
            send_to_char( buf, ch );
            return;
        }
    }

    /* built/<name>.are: areas made in game live apart from the shipped
       world (see BUILT_AREA_DIR), which is what lets the state sync carry
       them to git and deploys leave them be. */
    {
        char base[MAX_INPUT_LENGTH];

        area_slug( argument, base, sizeof(base) );
        snprintf( slug, sizeof(slug), "%s/%s", BUILT_AREA_DIR, base );
        if ( mkdir( BUILT_AREA_DIR, 0775 ) != 0 && errno != EEXIST )
        {
            snprintf( buf, sizeof(buf), "Could not make the %s directory.\n\r",
                      BUILT_AREA_DIR );
            send_to_char( buf, ch );
            return;
        }
    }

    if ( ( fp = fopen( slug, "r" ) ) != NULL )
    {
        fclose( fp );
        snprintf( buf, sizeof(buf),
                  "A file named %s already exists; rename the area.\n\r",
                  slug );
        send_to_char( buf, ch );
        return;
    }

    if ( ( fp = fopen( slug, "w" ) ) == NULL )
    {
        snprintf( buf, sizeof(buf), "Could not create %s.\n\r", slug );
        send_to_char( buf, ch );
        return;
    }

    fprintf( fp,
             "#AREADATA\n"
             "Name %s~\n"
             "Builders %s~\n"
             "VNUMs %d %d\n"
             "End\n\n"
             "#ROOMS\n#0\n\n"
             "#$\n",
             argument, ch->name != NULL ? ch->name : "All", lo, hi );
    /* A full disk shows itself at the close; an area listed with a
       truncated file would stop the next boot. */
    if ( !file_write_finished( fp ) )
    {
        unlink( slug );
        snprintf( buf, sizeof(buf), "Could not write %s; nothing was created.\n\r", slug );
        send_to_char( buf, ch );
        return;
    }

    if ( !append_area_to_list( BUILT_AREA_LIST, slug, why, sizeof(why) ) )
    {
        snprintf( buf, sizeof(buf),
                  "Wrote %s but could not list it in %s (%s); add it by "
                  "hand before the next boot.\n\r",
                  slug, BUILT_AREA_LIST, why );
        send_to_char( buf, ch );
        /* Fall through and link it live anyway. */
    }

    pArea                = alloc_perm( sizeof(*pArea) );
    pArea->reset_first   = NULL;
    pArea->reset_last    = NULL;
    pArea->name          = str_dup( argument );
    pArea->file_name     = str_dup( slug );
    pArea->min_vnum      = lo;
    pArea->max_vnum      = hi;
    pArea->builders      = str_dup( ch->name != NULL ? ch->name : "All" );
    pArea->age           = 15;
    pArea->nplayer       = 0;
    pArea->empty         = false;
    pArea->disaster_type = 0;
    pArea->next          = NULL;

    if ( area_first == NULL )
        area_first = pArea;
    if ( area_last != NULL )
        area_last->next = pArea;
    area_last = pArea;

    snprintf( buf, sizeof(buf),
              "Created area '%s' (%d-%d) in %s.\n\r"
              "GOTO a vnum in the range to start a room, then RSAVE.\n\r",
              area_shown_name( pArea->name ), lo, hi, slug );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "%s created area %s (%d-%d), file %s.",
              ch->name, area_shown_name( pArea->name ), lo, hi, slug );
    wizinfo( buf, LEVEL_IMMORTAL );
    log_string( buf );
}


/* Rooms, mobiles and objects an area holds, counted for ALIST/ASTAT. */
static void area_counts( AREA_DATA *pArea, int *rooms, int *mobs, int *objs )
{
    int vnum, bucket;

    *rooms = *mobs = *objs = 0;

    /* Rooms carry an area pointer; count those. By the hash, not by
       every vnum: ALIST asks this of each area, and vnums run to
       MAX_VNUM. */
    for ( bucket = 0; bucket < MAX_KEY_HASH; bucket++ )
    {
        ROOM_INDEX_DATA *room;

        for ( room = room_index_hash[bucket]; room != NULL; room = room->next )
            if ( room->area == pArea )
                (*rooms)++;
    }

    /* Mobs and objects have no area pointer, so a buildable area counts
       them by its declared range. A shipped area reports 0 here. */
    if ( pArea->min_vnum > 0 )
    {
        for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
        {
            if ( get_mob_index( vnum ) != NULL )
                (*mobs)++;
            if ( get_obj_index( vnum ) != NULL )
                (*objs)++;
        }
    }
}


/* ALIST -- every area, its file, vnum range and contents. */
void do_alist( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea;
    int n = 0;

    UNUSED_PARAM( argument );

    snprintf( buf, sizeof(buf),
              "%-28s %-16s %-11s %5s %5s %5s\n\r",
              "Area", "File", "Vnums", "Rooms", "Mobs", "Objs" );
    send_to_char( buf, ch );

    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        char range[16];
        int rooms, mobs, objs;

        area_counts( pArea, &rooms, &mobs, &objs );
        if ( pArea->min_vnum > 0 )
            snprintf( range, sizeof(range), "%d-%d",
                      pArea->min_vnum, pArea->max_vnum );
        else
            toc_strlcpy( range, "-", sizeof(range) );

        snprintf( buf, sizeof(buf),
                  "%-28.28s %-16.16s %-11s %5d %5d %5d%s\n\r",
                  pArea->name != NULL ? pArea->name : "(unnamed)",
                  pArea->file_name != NULL ? pArea->file_name : "-",
                  range, rooms, mobs, objs,
                  area_is_buildable( pArea ) ? " *" : "" );
        send_to_char( buf, ch );
        n++;
    }

    snprintf( buf, sizeof(buf),
              "%d areas; * marks a buildable one (RSAVE/ASAVE writes it).\n\r",
              n );
    send_to_char( buf, ch );
}


/* ASTAT -- details of one area (named, or the one you are standing in). */
void do_astat( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea = NULL;
    int rooms, mobs, objs;

    if ( argument[0] == '\0' )
    {
        if ( ch->in_room != NULL )
            pArea = ch->in_room->area;
    }
    else
    {
        for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
            if ( pArea->name != NULL && !str_prefix( argument, pArea->name ) )
                break;
    }

    if ( pArea == NULL )
    {
        send_to_char( "No such area.  ASTAT with no argument reads the one "
                      "you are in.\n\r", ch );
        return;
    }

    area_counts( pArea, &rooms, &mobs, &objs );

    char range[32];
    if ( pArea->min_vnum > 0 )
        snprintf( range, sizeof(range), "%d-%d",
                  pArea->min_vnum, pArea->max_vnum );
    else
        toc_strlcpy( range, "none (shipped area)", sizeof(range) );

    snprintf( buf, sizeof(buf),
              "Name:     %s\n\r"
              "File:     %s\n\r"
              "Vnums:    %s\n\r"
              "Builders: %s\n\r"
              "Contents: %d rooms, %d mobiles, %d objects\n\r"
              "Buildable: %s\n\r",
              pArea->name != NULL ? area_shown_name( pArea->name ) : "(unnamed)",
              pArea->file_name != NULL ? pArea->file_name : "-",
              range,
              pArea->builders != NULL && pArea->builders[0] != '\0'
                ? pArea->builders : "All",
              rooms, mobs, objs,
              area_is_buildable( pArea )
                ? ( may_build_area( ch, pArea ) ? "yes" : "yes, but not by you" )
                : "no (implementor only)" );
    send_to_char( buf, ch );
}


/* Resets an area holds, for the save report. */
static int area_reset_count( AREA_DATA *pArea )
{
    RESET_DATA *r;
    int n = 0;

    for ( r = pArea->reset_first; r != NULL; r = r->next )
        n++;
    return n;
}


/*
 * Write a whole ANEW area -- mobiles, objects, rooms, resets, shops and
 * specials -- and tell the builder what went. Shared by ASAVE and by RSAVE,
 * which hands an area with a declared range to it, so that saving rooms
 * can never quietly leave the area's mobiles behind.
 */
static void report_full_save( CHAR_DATA *ch, AREA_DATA *pArea )
{
    char buf[MAX_STRING_LENGTH];
    char why[MAX_STRING_LENGTH];
    int rooms, mobs, objs;

    if ( !save_area_full( pArea, why, sizeof(why) ) )
    {
        snprintf( buf, sizeof(buf), "Nothing was written: %s.\n\r", why );
        send_to_char( buf, ch );
        return;
    }

    area_counts( pArea, &rooms, &mobs, &objs );
    snprintf( buf, sizeof(buf),
              "Saved %s: %d room%s, %d mobile%s, %d object%s, %d reset%s.\n\r"
              "Written to %s.\n\r",
              pArea->name != NULL ? area_shown_name( pArea->name ) : "(unnamed)",
              rooms, rooms == 1 ? "" : "s", mobs, mobs == 1 ? "" : "s",
              objs, objs == 1 ? "" : "s",
              area_reset_count( pArea ), area_reset_count( pArea ) == 1 ? "" : "s",
              why );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "%s saved area %s (%d rooms, %d mobiles, "
              "%d objects) to %s.", ch->name, area_shown_name( pArea->name ), rooms, mobs, objs, why );
    wizinfo( buf, LEVEL_IMMORTAL );
    log_string( buf );
}


/* ASAVE [area] -- save everything in an area you built. */
void do_asave( CHAR_DATA *ch, char *argument )
{
    AREA_DATA *pArea = NULL;

    if ( IS_NPC( ch ) )
        return;

    if ( argument[0] == '\0' )
    {
        if ( ch->in_room != NULL )
            pArea = ch->in_room->area;
    }
    else
    {
        for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
            if ( pArea->name != NULL && !str_prefix( argument, pArea->name ) )
                break;
    }

    if ( pArea == NULL )
    {
        send_to_char( "No such area.  ASAVE with no argument saves the one you "
                      "are in.\n\r", ch );
        return;
    }

    if ( !area_is_built( pArea ) )
    {
        send_to_char( "That area was not made with ANEW, so ASAVE will not write "
                      "it whole.\n\rRSAVE writes its rooms.  Areas made with ANEW "
                      "save whole.\n\r", ch );
        return;
    }

    if ( !may_build_area( ch, pArea ) )
    {
        send_to_char( "You are not one of that area's builders.\n\r", ch );
        return;
    }

    report_full_save( ch, pArea );
}


/*
 * Which area a new mobile or object at this vnum would belong to, or NULL
 * after saying why it cannot be made there. A prototype lives in an ANEW
 * area's range, because the range is how the area knows the prototype is
 * its own to save.
 */
static AREA_DATA *build_area_for_new( CHAR_DATA *ch, int vnum, const char *what )
{
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea = area_for_vnum( vnum );

    if ( pArea == NULL )
    {
        snprintf( buf, sizeof(buf),
                  "Vnum %d is in no area you can build in.  A new %s goes in "
                  "the range of an\n\rarea made with ANEW; ALIST shows the "
                  "ranges.\n\r", vnum, what );
        send_to_char( buf, ch );
        return NULL;
    }

    if ( !may_build_area( ch, pArea ) )
    {
        snprintf( buf, sizeof(buf), "%s belongs to %s, and you are not one of "
                  "its builders.\n\r",
                  pArea->name != NULL ? area_shown_name( pArea->name ) : "That area",
                  pArea->builders != NULL ? pArea->builders : "nobody" );
        send_to_char( buf, ch );
        return NULL;
    }

    return pArea;
}


/* The vnum argument of MCREATE/OCREATE, or -1. */
static int build_vnum_arg( const char *arg )
{
    int vnum;

    if ( arg[0] == '\0' || !is_number( arg )
      || !parse_int( arg, INT_MIN, INT_MAX, &vnum ) )
        return -1;
    return vnum;
}


/* MCREATE <vnum> [<vnum to copy>] -- a new mobile prototype. */
void do_mcreate( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    MOB_INDEX_DATA *source = NULL;
    MOB_INDEX_DATA *made;
    AREA_DATA *pArea;
    int vnum;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( ( vnum = build_vnum_arg( arg1 ) ) <= 0 )
    {
        send_to_char( "Syntax: mcreate <vnum>               a blank mobile\n\r"
                      "        mcreate <vnum> <copy vnum>   a copy of an existing one\n\r",
                      ch );
        return;
    }

    if ( ( pArea = build_area_for_new( ch, vnum, "mobile" ) ) == NULL )
        return;

    if ( get_mob_index( vnum ) != NULL )
    {
        snprintf( buf, sizeof(buf), "Mobile %d already exists.\n\r", vnum );
        send_to_char( buf, ch );
        return;
    }

    if ( arg2[0] != '\0' )
    {
        int from = build_vnum_arg( arg2 );

        if ( from <= 0 || ( source = get_mob_index( from ) ) == NULL )
        {
            snprintf( buf, sizeof(buf), "There is no mobile %s to copy.\n\r", arg2 );
            send_to_char( buf, ch );
            return;
        }
    }

    made = new_mob_index( vnum, source );

    if ( source != NULL )
        snprintf( buf, sizeof(buf), "Mobile %d made in %s, a copy of %d (%s).\n\r",
                  vnum, area_shown_name( pArea->name ), source->vnum, made->short_descr );
    else
        snprintf( buf, sizeof(buf), "Mobile %d made in %s: a blank level 1 "
                  "human.\n\r", vnum, area_shown_name( pArea->name ) );
    send_to_char( buf, ch );
    send_to_char( "LOAD MOB <vnum> to see it.  ASAVE to keep it.\n\r", ch );

    snprintf( buf, sizeof(buf), "%s made mobile %d in %s%s.", ch->name, vnum,
              area_shown_name( pArea->name ), source != NULL ? " (a copy)" : "" );
    log_string( buf );
}


/* OCREATE <vnum> [<vnum to copy>] -- a new object prototype. */
void do_ocreate( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    OBJ_INDEX_DATA *source = NULL;
    OBJ_INDEX_DATA *made;
    AREA_DATA *pArea;
    int vnum;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( ( vnum = build_vnum_arg( arg1 ) ) <= 0 )
    {
        send_to_char( "Syntax: ocreate <vnum>               a blank object\n\r"
                      "        ocreate <vnum> <copy vnum>   a copy of an existing one\n\r",
                      ch );
        return;
    }

    if ( ( pArea = build_area_for_new( ch, vnum, "object" ) ) == NULL )
        return;

    if ( get_obj_index( vnum ) != NULL )
    {
        snprintf( buf, sizeof(buf), "Object %d already exists.\n\r", vnum );
        send_to_char( buf, ch );
        return;
    }

    if ( arg2[0] != '\0' )
    {
        int from = build_vnum_arg( arg2 );

        if ( from <= 0 || ( source = get_obj_index( from ) ) == NULL )
        {
            snprintf( buf, sizeof(buf), "There is no object %s to copy.\n\r", arg2 );
            send_to_char( buf, ch );
            return;
        }
    }

    made = new_obj_index( vnum, source );

    if ( source != NULL )
        snprintf( buf, sizeof(buf), "Object %d made in %s, a copy of %d (%s).\n\r",
                  vnum, area_shown_name( pArea->name ), source->vnum, made->short_descr );
    else
        snprintf( buf, sizeof(buf), "Object %d made in %s: a blank piece of "
                  "trash you can pick up.\n\r", vnum, area_shown_name( pArea->name ) );
    send_to_char( buf, ch );
    send_to_char( "LOAD OBJ <vnum> to see it.  ASAVE to keep it.\n\r", ch );

    snprintf( buf, sizeof(buf), "%s made object %d in %s%s.", ch->name, vnum,
              area_shown_name( pArea->name ), source != NULL ? " (a copy)" : "" );
    log_string( buf );
}


/*
 * Turn a lock number into the exit_info bits, the way load_rooms does.
 * Keeping the two in step matters: lock is what gets written to the file
 * and exit_info is what the game plays with, so a room that behaved one
 * way before a save has to behave the same way after a reboot.
 */
static void set_exit_lock( EXIT_DATA *pexit, sh_int lock )
{
    pexit->lock      = lock;
    pexit->exit_info = 0;

    switch ( lock )
    {
    case 1: pexit->exit_info = EX_ISDOOR;                break;
    case 2: pexit->exit_info = EX_ISDOOR | EX_PICKPROOF; break;
    case 3: pexit->exit_info = EX_ISDOOR;                break;
    case 4: pexit->exit_info = EX_ISDOOR;                break;
    case 5: pexit->exit_info = EX_ISDOOR | EX_PICKPROOF; break;
    }
}


static EXIT_DATA *make_exit( ROOM_INDEX_DATA *from, int door,
                             ROOM_INDEX_DATA *to )
{
    EXIT_DATA *pexit = from->exit[door];

    if ( pexit == NULL )
    {
        pexit                  = alloc_perm( sizeof(*pexit) );
        pexit->description     = str_dup( "" );
        pexit->keyword         = str_dup( "" );
        pexit->exit_info       = 0;
        pexit->trap            = 0;
        pexit->lock            = 0;
        pexit->key             = 0;
        from->exit[door]       = pexit;
        top_exit++;
    }

    pexit->u1.to_room = to;
    return pexit;
}


void do_rlink( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    ROOM_INDEX_DATA *here;
    ROOM_INDEX_DATA *there;
    EXIT_DATA *pexit;
    int door;

    if ( IS_NPC( ch ) )
        return;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax:\n\r", ch );
        send_to_char( "  rlink <dir> <vnum>      dig an exit, and the way back\n\r", ch );
        send_to_char( "  rlink <dir> none        take the exit out again\n\r", ch );
        send_to_char( "  rlink <dir> open        a plain doorway, no door\n\r", ch );
        send_to_char( "  rlink <dir> door        a door that can be closed\n\r", ch );
        send_to_char( "  rlink <dir> pick        a door that cannot be picked\n\r", ch );
        send_to_char( "  rlink <dir> secret      a door that does not show in exits\n\r", ch );
        send_to_char( "  rlink <dir> key <vnum>  the object that unlocks it\n\r", ch );
        send_to_char( "  rlink <dir> name <word> what to call it: 'door gate'\n\r", ch );
        send_to_char( "  rlink <dir> desc <text> what you see looking that way\n\r", ch );
        send_to_char( "\n\r", ch );
        send_to_char( "Directions: north east south west up down\n\r", ch );
        send_to_char( "            northeast northwest southeast southwest\n\r", ch );
        send_to_char( "Nothing is written to disk until you RSAVE.\n\r", ch );
        return;
    }

    here = ch->in_room;

    if ( !may_edit_room( ch, here ) )
    {
        send_to_char( "This room came out of an area file.  Only an "
                      "implementor may change it.\n\r", ch );
        return;
    }

    for ( door = 0; door <= 9; door++ )
    {
        if ( !str_prefix( arg1, dir_name[door] ) )
            break;
    }

    if ( door > 9 )
    {
        send_to_char( "That is not a direction.\n\r", ch );
        return;
    }

    if ( arg2[0] == '\0' )
    {
        send_to_char( "Link it to what?  Type RLINK for the list.\n\r", ch );
        return;
    }

    /* Everything below the dig needs an exit to work on. */
    if ( str_cmp( arg2, "none" ) && !is_number( arg2 ) )
    {
        pexit = here->exit[door];

        if ( pexit == NULL )
        {
            snprintf( buf, sizeof(buf),
                      "There is no exit %s yet.  Dig one first: "
                      "rlink %s <vnum>\n\r", dir_name[door], dir_name[door] );
            send_to_char( buf, ch );
            return;
        }

        if ( !str_cmp( arg2, "open" ) )
        {
            set_exit_lock( pexit, 0 );
            build_forget_door( here, door );
            snprintf( buf, sizeof(buf), "The way %s is open.\n\r",
                      dir_name[door] );
        }
        else if ( !str_cmp( arg2, "door" ) )
        {
            set_exit_lock( pexit, 1 );
            snprintf( buf, sizeof(buf), "There is a door %s now.\n\r",
                      dir_name[door] );
        }
        else if ( !str_prefix( arg2, "pickproof" ) )
        {
            set_exit_lock( pexit, 2 );
            snprintf( buf, sizeof(buf), "The door %s cannot be picked.\n\r",
                      dir_name[door] );
        }
        else if ( !str_cmp( arg2, "secret" ) )
        {
            /* load_rooms forces lock 4 on any exit keyworded "secret", so
               the keyword has to match or a reboot would undo this. */
            set_exit_lock( pexit, 4 );
            free_string( pexit->keyword );
            pexit->keyword = str_dup( "secret" );
            snprintf( buf, sizeof(buf),
                      "The way %s is hidden.  Give it more keywords with "
                      "'rlink %s name secret <word>'.\n\r",
                      dir_name[door], dir_name[door] );
        }
        else if ( !str_cmp( arg2, "key" ) )
        {
            int key;

            if ( !parse_int( argument, -1, MAX_VNUM, &key ) )
            {
                send_to_char( "Which object vnum is the key?\n\r", ch );
                return;
            }

            pexit->key = key;
            snprintf( buf, sizeof(buf), "Object %d unlocks the way %s.\n\r",
                      (int) pexit->key, dir_name[door] );
        }
        else if ( !str_cmp( arg2, "name" ) )
        {
            /* The loader reads "secret" as lock 4 whatever the lock field
               said, so keep the two agreeing here too. */
            free_string( pexit->keyword );
            pexit->keyword = str_dup( argument );

            if ( !str_prefix( "secret", argument ) )
                set_exit_lock( pexit, 4 );

            snprintf( buf, sizeof(buf), "The way %s answers to '%s'.\n\r",
                      dir_name[door], argument );
        }
        else if ( !str_prefix( arg2, "description" ) )
        {
            free_string( pexit->description );
            pexit->description = str_dup( argument );
            snprintf( buf, sizeof(buf), "Set what you see looking %s.\n\r",
                      dir_name[door] );
        }
        else
        {
            send_to_char( "Type RLINK for what it takes.\n\r", ch );
            return;
        }

        send_to_char( buf, ch );

        /* A door is a door from both sides: its kind and its key go onto
           the exit back as well, when that leads here and is one this
           builder may edit -- otherwise PLACE DOOR LOCKED locks one side
           of a door the other side calls an open way. A secret way is
           left one-sided on purpose: hidden from one side only is a
           thing builders mean. */
        if ( !str_cmp( arg2, "open" ) || !str_cmp( arg2, "door" )
          || !str_prefix( arg2, "pickproof" ) || !str_cmp( arg2, "key" ) )
        {
            ROOM_INDEX_DATA *far_room = pexit->u1.to_room;
            EXIT_DATA *back;

            if ( far_room != NULL && far_room != here
              && ( back = far_room->exit[rev_dir[door]] ) != NULL
              && back->u1.to_room == here && may_edit_room( ch, far_room )
              && back->lock != 4 && back->lock != 5 )
            {
                if ( !str_cmp( arg2, "key" ) )
                    back->key = pexit->key;
                else
                    set_exit_lock( back, pexit->lock );
                if ( pexit->lock == 0 )
                    build_forget_door( far_room, rev_dir[door] );
                snprintf( buf, sizeof(buf), "The way back, %s from room %d, "
                          "matches.\n\r", dir_name[rev_dir[door]], far_room->vnum );
                send_to_char( buf, ch );
            }
        }
        return;
    }

    /* Removing an exit. */
    if ( !str_cmp( arg2, "none" ) )
    {
        pexit = here->exit[door];

        if ( pexit == NULL )
        {
            send_to_char( "There is no exit that way.\n\r", ch );
            return;
        }

        there = pexit->u1.to_room;
        here->exit[door] = NULL;
        build_forget_door( here, door );

        snprintf( buf, sizeof(buf), "The way %s closes up.\n\r",
                  dir_name[door] );
        send_to_char( buf, ch );

        /* And the way back, if it led here and we are allowed to touch it. */
        if ( there != NULL
          && there->exit[rev_dir[door]] != NULL
          && there->exit[rev_dir[door]]->u1.to_room == here
          && may_edit_room( ch, there ) )
        {
            there->exit[rev_dir[door]] = NULL;
            build_forget_door( there, rev_dir[door] );
            snprintf( buf, sizeof(buf), "So does the way %s out of room %d.\n\r",
                      dir_name[rev_dir[door]], there->vnum );
            send_to_char( buf, ch );
        }

        return;
    }

    /* Digging. */
    {
        int vnum;

        if ( !parse_int( arg2, 1, MAX_VNUM, &vnum ) )
        {
            snprintf( buf, sizeof(buf), "Room numbers run from 1 to %d.\n\r",
                      MAX_VNUM );
            send_to_char( buf, ch );
            return;
        }

        if ( ( there = get_room_index( vnum ) ) == NULL )
        {
            create_room( vnum );
            there = get_room_index( vnum );

            if ( there == NULL )
            {
                send_to_char( "That room could not be made.\n\r", ch );
                return;
            }

            snprintf( buf, sizeof(buf), "Room %d forms out of nothing.\n\r",
                      vnum );
            send_to_char( buf, ch );
        }

        make_exit( here, door, there );
        snprintf( buf, sizeof(buf), "Room %d now leads %s to room %d.\n\r",
                  here->vnum, dir_name[door], there->vnum );
        send_to_char( buf, ch );

        if ( there->exit[rev_dir[door]] != NULL )
        {
            snprintf( buf, sizeof(buf),
                      "Room %d already has an exit %s, so it was left alone.\n\r",
                      there->vnum, dir_name[rev_dir[door]] );
            send_to_char( buf, ch );
        }
        else if ( !may_edit_room( ch, there ) )
        {
            /* One-way, rather than quietly editing an area file room. */
            snprintf( buf, sizeof(buf),
                      "Room %d came out of an area file, so there is no way "
                      "back.  An implementor can add one.\n\r", there->vnum );
            send_to_char( buf, ch );
        }
        else
        {
            make_exit( there, rev_dir[door], here );
            snprintf( buf, sizeof(buf), "Room %d leads %s back to room %d.\n\r",
                      there->vnum, dir_name[rev_dir[door]], here->vnum );
            send_to_char( buf, ch );
        }

        snprintf( buf, sizeof(buf), "Remember to RSAVE, or this goes away at "
                                    "the next reboot.\n\r" );
        send_to_char( buf, ch );
    }

    return;
}


void do_rsave( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char why[MAX_STRING_LENGTH];
    AREA_DATA *pArea;
    const char *base;
    bool builder;
    int count = 0;
    int vnum;

    if ( IS_NPC( ch ) || ch->in_room == NULL )
        return;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    pArea = ch->in_room->area;

    if ( pArea == NULL || pArea->file_name == NULL )
    {
        send_to_char( "This room belongs to no area file.\n\r", ch );
        return;
    }

    /* A buildable area (the workshop or an ANEW area) saves with a plain
       "rsave confirm"; a shipped area makes an implementor name the file. */
    builder = area_is_buildable( pArea );

    if ( !builder && get_trust( ch ) < MAX_LEVEL )
    {
        send_to_char( "That area shipped with the game.  Only an implementor "
                      "may write to it.\n\r", ch );
        send_to_char( "Build in rooms you made yourself and RSAVE there "
                      "instead.\n\r", ch );
        return;
    }

    /* An area made with ANEW is saved whole: writing only its rooms would
       leave the mobiles and objects built beside them out of the file. */
    if ( area_is_built( pArea ) )
    {
        if ( str_cmp( arg1, "confirm" ) )
        {
            send_to_char( "This area was made with ANEW, so it saves whole: "
                          "rooms, mobiles, objects,\n\rresets and shops.  The "
                          "old file is kept beside the new one.\n\r"
                          "To go ahead: rsave confirm   (or ASAVE)\n\r", ch );
            return;
        }
        if ( !may_build_area( ch, pArea ) )
        {
            send_to_char( "You are not one of that area's builders.\n\r", ch );
            return;
        }
        report_full_save( ch, pArea );
        return;
    }

    for ( vnum = 0; vnum <= top_vnum_room; vnum++ )
    {
        ROOM_INDEX_DATA *room = get_room_index( vnum );

        if ( room != NULL && room->area == pArea )
            count++;
    }

    /* The last path element, which is what the confirmation has to name. */
    base = strrchr( pArea->file_name, '/' );
    base = base != NULL ? base + 1 : pArea->file_name;

    if ( str_cmp( arg1, "confirm" ) )
    {
        snprintf( buf, sizeof(buf),
            "Area:  %s\n\r"
            "File:  %s\n\r"
            "Rooms: %d\n\r"
            "\n\r"
            "Saving rewrites the rooms in that file from what is loaded right\n\r"
            "now, including anything another immortal has changed this boot.\n\r"
            "Mobiles, objects, resets and shops are left as they are, and the\n\r"
            "old file is kept alongside it.\n\r"
            "\n\r",
            pArea->name != NULL ? area_shown_name( pArea->name ) : "(unnamed)",
            pArea->file_name, count );
        send_to_char( buf, ch );

        if ( builder )
            snprintf( buf, sizeof(buf), "To go ahead: rsave confirm\n\r" );
        else
            snprintf( buf, sizeof(buf),
                      "This area shipped with the game.  To go ahead, name "
                      "the file:\n\r  rsave confirm %s\n\r", base );

        send_to_char( buf, ch );
        return;
    }

    if ( !builder && str_cmp( arg2, base ) )
    {
        snprintf( buf, sizeof(buf),
                  "Name the file to confirm:  rsave confirm %s\n\r", base );
        send_to_char( buf, ch );
        return;
    }

    if ( !save_area_rooms( pArea, why, sizeof(why) ) )
    {
        snprintf( buf, sizeof(buf), "Nothing was written: %s.\n\r", why );
        send_to_char( buf, ch );
        return;
    }

    snprintf( buf, sizeof(buf), "Wrote %d rooms to %s.\n\r", count, why );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "%s saved %d rooms to %s.",
              ch->name, count, why );
    wizinfo( buf, LEVEL_IMMORTAL );
    log_string( buf );
    return;
}


void do_rset( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *location;

    smash_tilde( argument );
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    toc_strlcpy( arg3, argument, sizeof(arg3) );

    if ( arg1[0] == '\0' || arg2[0] == '\0' || arg3[0] == '\0' )
    {
	send_to_char( "Syntax:\n\r",ch);
	send_to_char( "  set room <location> <field> <value>\n\r",ch);
	send_to_char( "  Field being one of:\n\r",                      ch );
	send_to_char( "    name <text>           desc <text>  (desc + <text> adds)\n\r", ch );
	send_to_char( "    flags +indoors -dark ...   sector forest\n\r", ch );
	send_to_char( "    detail <keyword> <text>    (RSHOW <vnum> reads a room)\n\r", ch );
	return;
    }

    if ( ( location = find_location( ch, arg1 ) ) == NULL )
    {
	send_to_char( "No such location.\n\r", ch );
	return;
    }

    if ( !may_edit_room( ch, location ) )
    {
        send_to_char( "That room came out of an area file.  Only an "
                      "implementor may change it.\n\r", ch );
        send_to_char( "Rooms you make yourself with GOTO are yours to "
                      "edit freely.\n\r", ch );
        return;
    }

    /* Flags, ground, description and details take words (build.c);
       the old flag letters and sector numbers still work there too. */
    {
        bool changed;

        if ( build_set_room( ch, location, arg2, arg3, &changed ) )
            return;
    }

    if ( !str_cmp( arg2, "name" ) )
    {
	free_string( location->name );
	location->name = str_dup( arg3 );
	snprintf(buf, sizeof(buf),"Room %d renamed to '%s'.\n\r",
		 location->vnum, arg3);
	send_to_char(buf,ch);
	return;
    }

    /*
     * Generate usage message.
     */
    do_rset( ch, "" );
    return;
}

void do_tset( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    int value;

    smash_tilde( argument );
    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0'  )
    {
	send_to_char( "Syntax:\n\r",ch);
	send_to_char( "  tset  <hour/day>\n\r",ch);
	return;
    }

    /* INT_MIN would overflow the day's "value - 1". */
    if ( !parse_int( arg2, INT_MIN + 1, INT_MAX, &value ) )
    {
	send_to_char( "Value must be numeric.\n\r", ch );
	return;
    }

    if ( !str_prefix( arg1, "day") )
    {
       time_info.day = value - 1;
       snprintf(buf, sizeof(buf),"Day now set to %d.\n\r",value - 1);
       send_to_char(buf,ch);
    }

    if ( !str_prefix( arg1, "hour") )
    {
       time_info.hour = value;
       snprintf(buf, sizeof(buf),"Hour now set to %d.\n\r",value);
       send_to_char(buf,ch);
    }

    if(value >= 7 && value < 19)
	weather_info.moon_place = MOON_DOWN;
    else
	weather_info.moon_place = MOON_UP;
    return;
}

/*
 * Build a starter kit and hand it over.
 *
 *   newbie          - the pack appears in your own hands
 *   newbie <player> - the pack is handed to them, with a bit of ceremony
 *
 * The pack is a metallic container renamed on the spot, so the contents live
 * here rather than in an area file: the list changes when the game changes,
 * and a builder editing korzath1.are should not have to know about it.
 */
static const struct newbie_item
{
    int vnum;
    int count;
} newbie_contents[] =
{
    {  3715,  1 },   /* a mud school diploma       */
    { 20301,  5 },   /* A Red Potion               */
    {  5780,  1 },   /* a string of red berries    */
    {  5776,  1 },   /* a string of blueberries    */
                     /* Both strings are levelling gear rather than
                        food, whatever their names suggest. */
    {  3094,  1 },   /* an endless snack pack      */
    {  3093,  1 },   /* an endless water jug       */
                     /* The food and drink, and both endless, so
                        nobody starts out carrying perishables. The
                        ordinary water jug was what came out -- this
                        one was taken with it by mistake and put back. */
    {  3081,  2 },   /* a potion of sanctuary      */
    {  4639,  2 },   /* a potion of extra healing  */
    {  3605,  2 },   /* An etched signet ring      */
    { 15011,  1 },   /* a condom                   */
    { 29009,  1 },   /* a prism cube               */
    {  5003,  2 },   /* the amulet                 */
    { 29085,  2 },   /* an ID bracelet             */
    {   104,  2 },   /* a small necklace           */
    { 29008,  1 },   /* a cord belt                */
    {     0,  0 }
};

#define NEWBIE_PACK_VNUM 29032
#define NEWBIE_PACK_PLATINUM 100

static OBJ_DATA *make_newbie_pack( CHAR_DATA *ch )
{
    OBJ_INDEX_DATA *index;
    OBJ_DATA *pack;
    OBJ_DATA *item;
    int entry;
    int copy;
    int missing;

    if ( ( index = get_obj_index( NEWBIE_PACK_VNUM ) ) == NULL )
    {
        send_to_char( "The pack object is missing from the world.\n\r", ch );
        return NULL;
    }

    pack = create_object( index, 1 );
    free_string( pack->name );
    pack->name = str_dup( "newbie pack starter" );
    free_string( pack->short_descr );
    pack->short_descr = str_dup( "A *NEWBIE* pack!" );
    free_string( pack->description );
    pack->description = str_dup( "A *NEWBIE* pack! has been left here." );
    pack->level = 1;

    /* Twice what the prototype holds. It is carrying a starter kit and
       is meant to go on carrying whatever they pick up next. value[0]
       is a container's capacity in weight. */
    if ( pack->item_type == ITEM_CONTAINER )
        pack->value[0] = UMAX( pack->value[0] * 2, pack->value[0] );

    missing = 0;
    for ( entry = 0; newbie_contents[entry].vnum != 0; entry++ )
    {
        if ( ( index = get_obj_index( newbie_contents[entry].vnum ) ) == NULL )
        {
            missing++;
            continue;
        }

        for ( copy = 0; copy < newbie_contents[entry].count; copy++ )
        {
            item = create_object( index, 1 );

            /* Cleared on the copy rather than on the vnum: these
               items exist elsewhere in the world, where a NODROP is
               somebody's deliberate choice. Doing it here also means a
               later addition to the table cannot reintroduce it. */
            REMOVE_BIT( item->extra_flags, ITEM_NODROP );
            REMOVE_BIT( item->extra_flags, ITEM_NOREMOVE );

            /* Usable on arrival: several of these sit above level 1, so
               the character the pack is for could carry them and not
               wear them. */
            item->level = 1;

            /* And light enough to carry all at once. A level 1
               character has very little strength, and a starter kit
               they cannot lift is not a starter kit. */
            item->weight = 1;

            obj_to_obj( item, pack );
        }
    }

    /* Something to spend before they can earn it. */
    {
        OBJ_DATA *coins = create_money( NEWBIE_PACK_PLATINUM, TYPE_PLATINUM );

        if ( coins != NULL )
        {
            coins->level = 1;
            obj_to_obj( coins, pack );
        }
    }

    if ( missing > 0 )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf),
            "Warning: %d pack item%s could not be created; the world may have "
            "changed.\n\r", missing, missing == 1 ? "" : "s" );
        send_to_char( buf, ch );
    }

    return pack;
}


void do_newbie( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *pack;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        if ( ( pack = make_newbie_pack( ch ) ) == NULL )
            return;
        obj_to_char( pack, ch );
        act( "You conjure $p into your hands.", ch, pack, NULL, TO_CHAR );
        act( "$n conjures $p out of thin air.", ch, pack, NULL, TO_ROOM );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
        send_to_char( "They are not here.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Newbie packs are for players.\n\r", ch );
        return;
    }

    if ( ( pack = make_newbie_pack( ch ) ) == NULL )
        return;

    obj_to_char( pack, victim );

    /* The ceremony: the recipient, their room, and the giver if elsewhere. */
    act( "$N raises a hand, and $p settles into your arms, full of all the "
         "gear you need to get started!", victim, pack, ch, TO_CHAR );
    act( "$N raises a hand, and $p settles into $n's arms!",
         victim, pack, ch, TO_NOTVICT );

    if ( victim->in_room != ch->in_room )
    {
        snprintf( buf, sizeof(buf), "You hand a newbie pack to %s.\n\r",
            victim->name );
        send_to_char( buf, ch );
    }

    snprintf( buf, sizeof(buf), "%s gave a newbie pack to %s.",
        ch->name, victim->name );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
    return;
}


/* Undeny coded by Ricochet 7/11/98.  Some of the code I borrowed from
   Smaug mud */

void do_undeny(CHAR_DATA *ch, char *argument)
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    DESCRIPTOR_DATA d;
    bool char_exists = false;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "Undeny whom?\n\r", ch );
        return;
    }

    arg[0] = UPPER(arg[0]);

    if ( player_in_game( arg, NULL ) != NULL )
    {
    send_to_char( "That person is already connected!\n\r", ch );
    return;
    }

    /* d was never initialised here: offline_player_load clears it, checks
       the name and frees what a missing file leaves behind. */
    char_exists = offline_player_load( &d, arg, NULL ) != NULL;

    if (!char_exists)
    {
    send_to_char("Hmmm.. Their pfile can't be found!\n\r", ch);
    return;
    }

    if (char_exists)
    {

       if (!IS_SET(d.character->act, PLR_DENY))
       {
           send_to_char("That player isn't denied!\n\r",ch);
           extract_char( d.character, true );
     /*      close_socket(d.character);*/
           return;
       }
       else
       {
           REMOVE_BIT(d.character->act, PLR_DENY);
           snprintf(buf, sizeof(buf),"%s has been undenied by %s.\n\r",d.character->name, ch->name);
           log_string(buf);
           wizinfo(buf,DEMI);
           save_char_obj(d.character);
           extract_char( d.character, true );
        /*   close_socket(d.character);*/
           return;
       }
    }
    else
    send_to_char("Hmm, how the hell did you get this message!\n\r",ch);

    return;
}




/*
 * DNS: the resolver switch, what it made of the people connected, and a
 * lookup for one address.
 */
/*
 * Whether a staff listing of connections may show this one to ch: a
 * connection still at the login prompts with nobody loaded, or one whose
 * body -- and, when switched, whose original, by whose name it is listed --
 * ch can see (review, 2026-10-22). SOCKETS and DNS LIST both ask it, and a
 * row it refuses is left out whole, address included: DNS LIST showed a
 * creator SOCKETS hid (review, 2026-11-06).
 */
/* Who did it: a switched immortal's own character, not the body. A notice
   naming them goes out at that character's staff_notice_level, never
   LEVEL_IMMORTAL flat -- DNS ALLOW and DNS ON/OFF named a wizinvis creator
   to every immortal (review of f1388da0, 2026-11-06). */
static CHAR_DATA *staff_actor( CHAR_DATA *ch )
{
    return ch->desc != NULL && ch->desc->original != NULL ? ch->desc->original : ch;
}

static bool staff_may_see_descriptor( CHAR_DATA *ch, DESCRIPTOR_DATA *d )
{
    if ( d->character == NULL )
        return TRUE;
    return can_see( ch, d->character )
        && ( d->original == NULL || can_see( ch, d->original ) );
}

void do_dns( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
    int count;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        extern long dns_stale_results;
        DNS_ASYNC_STATS stats;
        long made;

        dns_async_stats( &stats );
        made = stats.found + stats.failed;
        snprintf( buf, sizeof(buf),
            "Resolver: %d worker%s; %ld asked, %ld named, %ld with no name, %ld refused (queue\n\r"
            "full), %ld dropped (connection closed), %ld dropped (waited too long), %ld\n\r"
            "names for connections already gone; average %ld ms, slowest %ld ms.\n\r",
            stats.workers, stats.workers == 1 ? "" : "s", stats.submitted, stats.found,
            stats.failed, stats.queue_full, stats.cancelled, stats.expired, dns_stale_results,
            made > 0 ? stats.total_ms / made : 0, stats.slowest_ms );
        send_to_char( buf, ch );
        if ( stats.workers == 0 && stats.submitted == 0 && dns_lookup_enabled )
            send_to_char( "(No lookup has been asked yet, or no worker could be started.)\n\r", ch );
        snprintf( buf, sizeof(buf),
            "Hostname lookups are %s (made off the game loop; %d waiting).\n\r"
            "  dns on | off       resolve connecting addresses, or do not\n\r"
            "  dns list           what the resolver made of who is connected\n\r"
            "  dns guard          the connection guard: pauses and player addresses\n\r"
            "  dns allow <addr>   lift a guard pause and count the address (IPv4 or\n\r"
            "                     IPv6) a player's\n\r"
            "  dns <address>      look one up now\n\r",
            dns_lookup_enabled ? "ON" : "OFF", dns_async_pending() );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_cmp( arg, "on" ) || !str_cmp( arg, "off" ) )
    {
        dns_lookup_enabled = !str_cmp( arg, "on" );
        snprintf( buf, sizeof(buf), "Hostname lookups are now %s.\n\r",
                  dns_lookup_enabled ? "ON" : "OFF" );
        send_to_char( buf, ch );

        if ( !dns_lookup_enabled )
            send_to_char( "Bans written against host names will not match; bans on\n\r"
                          "addresses still do.\n\r", ch );

        snprintf( buf, sizeof(buf), "%s turned DNS lookups %s.",
                  staff_actor( ch )->name, dns_lookup_enabled ? "on" : "off" );
        log_string( buf );
        wizinfo( buf, staff_notice_level( staff_actor( ch ), LEVEL_IMMORTAL ) );
        return;
    }

    if ( !str_cmp( arg, "guard" ) )
    {
        conn_guard_report( ch );
        login_lock_report( ch );
        return;
    }

    if ( !str_cmp( arg, "allow" ) )
    {
        char addr[MAX_INPUT_LENGTH];
        char canonical[NET_ADDR_TEXT];

        argument = one_argument( argument, arg );
        one_argument( argument, addr );
        if ( !net_addr_canonical( addr, canonical, sizeof(canonical) )
        ||   !conn_guard_allow( canonical ) )
        {
            send_to_char( "Syntax: dns allow <IPv4 or IPv6 address>\n\r", ch );
            return;
        }
        toc_strlcpy( addr, canonical, sizeof(addr) );
        snprintf( buf, sizeof(buf), "%s is no longer held back by the connection guard.\n\r", addr );
        send_to_char( buf, ch );
        {
            NET_ADDR lifted;

            if ( net_addr_parse( addr, &lifted ) && login_lock_lift( &lifted ) )
            {
                snprintf( buf, sizeof(buf), "Its wrong-password lockout and history are cleared.\n\r" );
                send_to_char( buf, ch );
            }
        }
        snprintf( buf, sizeof(buf), "%s lifted the connection guard from %s.",
                  staff_actor( ch )->name, addr );
        log_string( buf );
        wizinfo( buf, staff_notice_level( staff_actor( ch ), LEVEL_IMMORTAL ) );
        return;
    }

    if ( !str_cmp( arg, "list" ) )
    {
        count = 0;
        send_to_char( "Connected descriptors:\n\r", ch );
        for ( d = descriptor_list; d != NULL; d = d->next )
        {
            CHAR_DATA *who = ( d->original != NULL ) ? d->original : d->character;

            if ( !staff_may_see_descriptor( ch, d ) )
                continue;
            /* The address as the connection came (or as the web bridge
               named it), never the throttle's key folded from it. */
            {
                char client[96];

                client_describe( d, client, sizeof(client) );
                snprintf( buf, sizeof(buf), "  %-14s %-32s %s (%s)%s%s%s\n\r",
                    who != NULL && who->name != NULL ? who->name : "(connecting)",
                    d->host != NULL ? d->host : "(none)",
                    d->addr_text[0] != '\0' ? d->addr_text : "?",
                    conn_kind_name( d->conn_kind ),
                    client[0] != '\0' ? "  [" : "", client,
                    client[0] != '\0' ? "]" : "" );
            }
            send_to_char( buf, ch );
            count++;
        }

        if ( count == 0 )
            send_to_char( "  Nobody is connected.\n\r", ch );
        return;
    }

    /* A lookup of an arbitrary address. Blocking, like every other
       resolver call here, so it is deliberate rather than on a timer. */
    {
        struct sockaddr_in numeric;
        struct addrinfo hints;
        struct addrinfo *results;
        char host[NI_MAXHOST];

        memset( &numeric, 0, sizeof(numeric) );
        numeric.sin_family = AF_INET;

        /* An address gets a reverse lookup; anything else a forward one. */
        if ( inet_pton( AF_INET, arg, &numeric.sin_addr ) == 1 )
        {
            if ( getnameinfo( (struct sockaddr *) &numeric, sizeof(numeric),
                              host, sizeof(host), NULL, 0, NI_NAMEREQD ) == 0 )
                snprintf( buf, sizeof(buf), "%s resolves to %s.\n\r", arg, host );
            else
                snprintf( buf, sizeof(buf), "%s has no host name.\n\r", arg );
            send_to_char( buf, ch );
            return;
        }

        memset( &hints, 0, sizeof(hints) );
        hints.ai_family   = AF_INET;
        hints.ai_socktype = SOCK_STREAM;

        if ( getaddrinfo( arg, NULL, &hints, &results ) != 0 || results == NULL )
        {
            snprintf( buf, sizeof(buf), "%s does not resolve.\n\r", arg );
            send_to_char( buf, ch );
            return;
        }

        if ( getnameinfo( results->ai_addr, results->ai_addrlen,
                          host, sizeof(host), NULL, 0, NI_NUMERICHOST ) == 0 )
            snprintf( buf, sizeof(buf), "%s resolves to %s.\n\r", arg, host );
        else
            snprintf( buf, sizeof(buf), "%s resolved, but its address could "
                                        "not be read back.\n\r", arg );
        send_to_char( buf, ch );
        freeaddrinfo( results );
    }
}


void do_sockets( CHAR_DATA *ch, char *argument )
{
    char buf[2 * MAX_STRING_LENGTH];
    char buf2[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char chhost[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
    int count;
    int counts;

    buf[0]      = '\0';

    argument = one_argument( argument, arg );
    argument = one_argument( argument, arg2 );

    count = 0;
    counts = 0;

       /* Optional IP arguement coded by Ricochet so you can
	  list everyone from a certain IP address 1/27/98 */


        if ( !str_cmp( arg, "ip" ))
        {
            counts = 1;

                for ( d = descriptor_list; d != NULL; d = d->next )
                {
                     /* The host and the address: a resolved name hid the
                        address an IP search was for. */
                     snprintf( chhost, sizeof(chhost), "%s %s", d->host, d->addr_text );

                   if (d->character == NULL)
                   {
                     if (!str_infix(arg2,chhost))
                     {
                      count++;
                      {
                          size_t len = strlen(buf);
                          snprintf( buf + len, sizeof(buf) - len, "[%3d %2d] (none)@%s (%s)\n\r",
                              d->descriptor,
                              d->connected,
                              d->host,
                              conn_kind_name( d->conn_kind )
                              );
                      }
                     }
                   }

                   if ( d->character != NULL && staff_may_see_descriptor( ch, d ) )
                   {
                     if (!str_infix(arg2,chhost))
                     {
                     count++;
                     {
                         size_t len = strlen(buf);
                         snprintf( buf + len, sizeof(buf) - len, "[%3d %2d] %s@%s (%s)\n\r",
                         d->descriptor,
                         d->connected,
                         d->original  ? d->original->name  :
                         d->character ? d->character->name : "(none)",
                         d->host,
                         conn_kind_name( d->conn_kind )
                         );
                     }
                     }
                   }
                }
        }

         if (counts == 0)
  {
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        if (d->character == NULL)
        {
            count++;
            {
                size_t len = strlen(buf);
                snprintf( buf + len, sizeof(buf) - len, "[%3d %2d] (none)@%s (%s)\n\r",
                    d->descriptor,
                    d->connected,
                    d->host,
                    conn_kind_name( d->conn_kind )
                    );
            }
        }

	/* Listed by the original's name when switched, so the original
	   must be visible as well as the body (review, 2026-10-22). */
	if ( d->character != NULL && staff_may_see_descriptor( ch, d )
	&& (arg[0] == '\0' || is_name(arg,d->character->name)
			   || (d->original && is_name(arg,d->original->name))))
	{
            count++;
            {
                size_t len = strlen(buf);
                snprintf( buf + len, sizeof(buf) - len, "[%3d %2d] %s@%s (%s)\n\r",
                    d->descriptor,
                    d->connected,
                    d->original  ? d->original->name  :
                    d->character ? d->character->name : "(none)",
                    d->host,
                    conn_kind_name( d->conn_kind )
                    );
            }
	}
    }
  }
    if (count == 0)
    {
	send_to_char("No one by that name is connected.\n\r",ch);
	return;
    }

    snprintf( buf2, sizeof(buf2), "%d user%s\n\r", count, count == 1 ? "" : "s" );
    toc_strlcat(buf, buf2, sizeof(buf));
    page_to_char( buf, ch );
    return;
}


/*
 * Render a session length for the LASTLOG table.
 *
 * Only the rows that end a session carry one, so a login on its own, and a
 * session still in progress, print a dash rather than a misleading zero.
 */
static void lastlog_played( char *dest, size_t size, const char *seconds )
{
    char digits[24];
    long total;
    long hours;
    long minutes;

    if ( seconds == NULL || seconds[0] == '\0' )
    {
        toc_strlcpy( dest, "-", size );
        return;
    }

    /* is_number takes a mutable string; copy rather than cast const away. */
    toc_strlcpy( digits, seconds, sizeof(digits) );
    if ( !is_number( digits ) )
    {
        toc_strlcpy( dest, "-", size );
        return;
    }

    total   = atol( seconds );
    hours   = total / 3600;
    minutes = ( total % 3600 ) / 60;

    if ( hours > 0 )
        snprintf( dest, size, "%ldh %02ldm", hours, minutes );
    else if ( minutes > 0 )
        snprintf( dest, size, "%ldm %02lds", minutes, total % 60 );
    else
        snprintf( dest, size, "%lds", total );
}


/*
 * Recent logins, newest first.
 *
 * do_sockets above can only report a host while that descriptor is still
 * connected, so it says nothing about who was here an hour ago.  This reads
 * the journal comm.c appends at every login, which survives disconnects and
 * restarts alike.
 *
 * Syntax: lastlog [count] [name]
 */
void do_lastlog( CHAR_DATA *ch, char *argument )
{
    static char kept[LOGIN_JOURNAL_KEEP][LOGIN_JOURNAL_LINE];
    char buf[MAX_STRING_LENGTH];
    char work[LOGIN_JOURNAL_LINE];
    char line[LOGIN_JOURNAL_LINE];
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char stamp[64];
    char played[24];
    char *fields[5] = { NULL, NULL, NULL, NULL, NULL };
    char *point;
    FILE *fp;
    struct tm *when_tm;
    time_t when;
    long total;
    long slot;
    size_t length;
    int field_count;
    int limit;
    int shown;
    int index;
    int count;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    limit = 20;
    if ( arg1[0] != '\0' && is_number( arg1 ) )
    {
        if ( !parse_int( arg1, INT_MIN, INT_MAX, &limit ) )
        {
            send_to_char( "That is not a valid number.\n\r", ch );
            return;
        }
        toc_strlcpy( arg1, arg2, sizeof(arg1) );
    }
    limit = URANGE( 1, limit, LOGIN_JOURNAL_KEEP );

    if ( ( fp = fopen( LOGIN_JOURNAL_FILE, "r" ) ) == NULL )
    {
        send_to_char( "No login history has been recorded yet.\n\r", ch );
        return;
    }

    total = 0;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        toc_strlcpy( kept[total % LOGIN_JOURNAL_KEEP], line,
                     LOGIN_JOURNAL_LINE );
        total++;
    }
    fclose( fp );

    count = total < LOGIN_JOURNAL_KEEP ? (int)total : LOGIN_JOURNAL_KEEP;
    if ( count == 0 )
    {
        send_to_char( "No login history has been recorded yet.\n\r", ch );
        return;
    }

    snprintf( buf, sizeof(buf),
              "Recent logins, newest first:\n\r"
              "%-24s %-14s %-10s %-10s %s\n\r",
              "Date/Time (Eastern)", "Character", "Event", "Played", "Host" );

    shown = 0;
    for ( index = count - 1; index >= 0 && shown < limit; index-- )
    {
        slot = ( total - count + index ) % LOGIN_JOURNAL_KEEP;
        toc_strlcpy( work, kept[slot], sizeof(work) );

        if ( ( point = strchr( work, '\n' ) ) != NULL )
            *point = '\0';

        field_count = 0;
        point = work;
        while ( field_count < 5 )
        {
            fields[field_count++] = point;
            if ( ( point = strchr( point, '\t' ) ) == NULL )
                break;
            *point++ = '\0';
        }
        if ( field_count < 4 )
            continue;

        if ( arg1[0] != '\0' && str_prefix( arg1, fields[1] ) )
            continue;

        when = (time_t)atol( fields[0] );
        {
            long offset = holiday_new_york_offset( (long long)when );
            time_t eastern = when + (time_t)offset;

            when_tm = gmtime( &eastern );
            if ( when_tm == NULL
              || strftime( stamp, sizeof(stamp), "%a %b %d %H:%M:%S",
                           when_tm ) == 0 )
                toc_strlcpy( stamp, "(bad timestamp)", sizeof(stamp) );
            else
                toc_strlcat( stamp, offset == -4L * 3600 ? " EDT" : " EST",
                             sizeof(stamp) );
        }

        lastlog_played( played, sizeof(played),
                        field_count >= 5 ? fields[4] : NULL );

        length = strlen( buf );
        snprintf( buf + length, sizeof(buf) - length,
                  "%-24s %-14s %-10s %-10s %s\n\r",
                  stamp, fields[1], fields[3], played, fields[2] );
        shown++;
    }

    if ( shown == 0 )
    {
        send_to_char( "No logins match that name.\n\r", ch );
        return;
    }

    length = strlen( buf );
    snprintf( buf + length, sizeof(buf) - length,
              "%d login%s shown of %ld recorded.\n\r",
              shown, shown == 1 ? "" : "s", total );
    page_to_char( buf, ch );
    return;
}


/*
 * Thanks to Grodyn for pointing out bugs in this function.
 */
void do_force( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    LIST_ITERATOR iter;

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' || argument[0] == '\0' )
    {
	send_to_char( "Force whom to do what?\n\r", ch );
	return;
    }

    one_argument(argument,arg2);

    if (!str_cmp(arg2,"delete"))
    {
	send_to_char("That will NOT be done.\n\r",ch);
	return;
    }

    /* The order goes in as $t, never into the format: a $ in it was read
       as an act() code. */
    toc_strlcpy( buf, "$n forces you to '$t'.", sizeof(buf) );

    if ( !str_cmp( arg, "all" ) )
    {
        CHAR_DATA *vch;

        if (get_trust(ch) < MAX_LEVEL - 2)
        {
            send_to_char("Not at your level!\n\r",ch);
            return;
        }

        FOR_EACH_CHARACTER( iter, vch )
        {

            if ( !IS_NPC(vch) && get_trust( vch ) < get_trust( ch ) )
            {
                act( buf, ch, argument, vch, TO_VICT );
                interpret( vch, argument );
            }
        }
    }
    else if (!str_cmp(arg,"players"))
    {
        CHAR_DATA *vch;

	if (get_trust(ch) < MAX_LEVEL - 2)
	{
	    send_to_char("Not at your level!\n\r",ch);
	    return;
	}

        FOR_EACH_CHARACTER( iter, vch )
        {

            if ( !IS_NPC(vch) && get_trust( vch ) < get_trust( ch )
            &&   vch->level < LEVEL_HERO)
	    {
		act( buf, ch, argument, vch, TO_VICT );
		interpret( vch, argument );
	    }
	}
    }
    else if (!str_cmp(arg,"gods"))
    {
        CHAR_DATA *vch;

	if (get_trust(ch) < MAX_LEVEL)
	{
	    send_to_char("Not at your level!\n\r",ch);
	    return;
	}

        FOR_EACH_CHARACTER( iter, vch )
        {

            if ( !IS_NPC(vch) && get_trust( vch ) < get_trust( ch )
            &&   vch->level >= LEVEL_HERO)
	    {
		act( buf, ch, argument, vch, TO_VICT );
		interpret( vch, argument );
	    }
	}
    }
    else
    {
	CHAR_DATA *victim;

	if ( ( victim = get_char_world( ch, arg ) ) == NULL )
	{
	    send_to_char( "They aren't here.\n\r", ch );
	    return;
	}

	if ( victim == ch )
	{
	    send_to_char( "Aye aye, right away!\n\r", ch );
	    return;
	}

	if ( rank_protects( ch, victim ) )
	{
	    send_to_char( "Do it yourself!\n\r", ch );
	    return;
	}

	if ( !IS_NPC(victim) && get_trust(ch) < MAX_LEVEL -3)
	{
	    send_to_char("Not at your level!\n\r",ch);
	    return;
	}

	if( victim->ridden )
	{
	  send_to_char("Beasts of burden can be so tempermental. It won't do anything for you.\n\r",ch);
	  return;
	}

	act( buf, ch, argument, victim, TO_VICT );
	interpret( victim, argument );
    }

    send_to_char( "Force command issued.\n\r", ch );
    return;
}



/*
 * New routines by Dionysos.
 */
void do_invis( CHAR_DATA *ch, char *argument )
{
    int level;
    char arg[MAX_STRING_LENGTH];

    if ( IS_NPC(ch) )
	return;

    /* RT code for taking a level argument */
    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    /* take the default path */

      if ( IS_SET(ch->act, PLR_WIZINVIS) )
      {
	  REMOVE_BIT(ch->act, PLR_WIZINVIS);
	  ch->invis_level = 0;
	  act( "$n slowly fades into existence.", ch, NULL, NULL, TO_ROOM );
	  send_to_char( "You slowly fade back into existence.\n\r", ch );
      }
      else
      {
	  SET_BIT(ch->act, PLR_WIZINVIS);
          ch->invis_level = clamp_sh_int( get_trust(ch) );
	  act( "There is a strange shimmering in the air",
	  NULL, NULL, NULL, TO_ROOM );
	  send_to_char( "You slowly vanish into thin air.\n\r", ch );
	 }
    else
    /* do the level thing */
    {
      if ( !parse_int( arg, INT_MIN, INT_MAX, &level ) )
          level = -1;     /* not a level: refused below */
      if ( level == 0 && is_number( arg ) )
      {
          if ( IS_SET(ch->act, PLR_WIZINVIS) )
          {
              REMOVE_BIT(ch->act, PLR_WIZINVIS);
              ch->invis_level = 0;
              act( "$n slowly fades into existence.", ch, NULL, NULL, TO_ROOM );
              send_to_char( "You slowly fade back into existence.\n\r", ch );
          }
          else
              send_to_char( "You are not wizinvis.\n\r", ch );
          return;
      }
      if (level < 2 || level > get_trust(ch))
      {
	send_to_char("Invis level must be between 2 and your level.\n\r",ch);
	return;
      }
      else
      {
	  SET_CHAR_REF( ch, reply, NULL );
	  SET_BIT(ch->act, PLR_WIZINVIS);
          ch->invis_level = clamp_sh_int( level );
	  act( "There is a strange shimmering in the air",
	  NULL, NULL, NULL, TO_ROOM );
	  send_to_char( "You slowly vanish into thin air.\n\r", ch );
      }
    }

    return;
}

/*
 * Cloaking routines by Gravestone
 * Improved to at RT level conversions
 */

void do_cloak( CHAR_DATA *ch, char *argument )
{
    int level;
    char arg[MAX_STRING_LENGTH];

    if(IS_NPC(ch))
	return;

    one_argument( argument, arg );

    /* Take the default route baby! */

    if( arg[0] == '\0' )

    if( IS_SET(ch->act, PLR_CLOAKED ) )
    {
	REMOVE_BIT( ch->act, PLR_CLOAKED );
	ch->cloak_level = 0;
	send_to_char("Cloaking device disengaged.\n\r",ch);
	act("The air shimmers and ripples.",ch,NULL,NULL,TO_ROOM);
    }
    else
    {
	SET_BIT( ch->act, PLR_CLOAKED );
        ch->cloak_level = clamp_sh_int( get_trust(ch) );
	send_to_char("Cloaking device engaged.\n\r",ch);
	act("The air shimmers and ripples.",ch,NULL,NULL,TO_ROOM);
    }
    else
    {
	if ( !parse_int( arg, 2, get_trust(ch), &level ) )
	{
	    send_to_char("Cloak settings are between 2 and your trust level.\n\r",ch);
	    return;
	}
	else
	{
	    SET_CHAR_REF( ch, reply, NULL );
	    SET_BIT(ch->act, PLR_CLOAKED);
            ch->cloak_level = clamp_sh_int( level );
	    act("The air shimmers and ripples.",ch,NULL,NULL,TO_ROOM);
	    send_to_char("Cloaking device re-aligned.\n\r",ch);
	}
    }

  return;

}

/*
 * Whether a character is currently proof against everything.
 *
 * Immortals by level only (is_staff; owner, 2026-11-12: "let trusted
 * players act as mortals across the board"). A mortal whose trust lets
 * them type INVULN is told it is an immortal's and is hurt like anyone,
 * and a bit left over from before is read as nothing.
 *
 * NPCs are refused outright rather than consulted: PLR_INVULN and the
 * ACT_* flags share a bitfield, so a mobile would answer this question
 * with an unrelated bit. That also means a switched immortal is not
 * protected -- while you are wearing a mobile you are as killable as it
 * is.
 */
bool is_invulnerable( CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch)
        && is_staff( ch )
        && IS_SET(ch->act, PLR_INVULN);
}

void do_invuln( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    if ( IS_NPC(ch) )
	return;

    if ( !is_staff( ch ) )
    {
	REMOVE_BIT(ch->act, PLR_INVULN);
	send_to_char( "Invulnerability is an immortal's.  A mortal, trusted"
	    " or not, is hurt like anyone.\n\r", ch );
	return;
    }

    one_argument( argument, arg );

    if ( arg[0] != '\0' )
    {
	if ( !str_prefix(arg, "off") )
	{
	    REMOVE_BIT(ch->act, PLR_INVULN);
	    send_to_char( "Invulnerability off. You can be hurt again.\n\r",
		ch );
	    return;
	}

	/* The two ways a blow can read. Damage is the default because it
	   is the one that leaves a fight looking like a fight, which is
	   what you want when you are watching one work. */
	if ( !str_prefix(arg, "damage") )
	    REMOVE_BIT(ch->act, PLR_INVULN_ABSORB);
	else if ( !str_prefix(arg, "absorb") )
	    SET_BIT(ch->act, PLR_INVULN_ABSORB);
	else
	{
	    send_to_char( "Syntax: invuln [damage|absorb|off]\n\r", ch );
	    return;
	}

	SET_BIT(ch->act, PLR_INVULN);
    }
    else if ( IS_SET(ch->act, PLR_INVULN) )
    {
	REMOVE_BIT(ch->act, PLR_INVULN);
	send_to_char( "Invulnerability off. You can be hurt again.\n\r", ch );
	return;
    }
    else
	SET_BIT(ch->act, PLR_INVULN);

    if ( IS_SET(ch->act, PLR_INVULN_ABSORB) )
	send_to_char(
	    "Invulnerability on. Blows will visibly have no effect.\n\r", ch );
    else
	send_to_char(
	    "Invulnerability on. Blows will land and read normally, and take"
	    " nothing off you.\n\r", ch );
}

void do_holylight( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    if ( IS_NPC(ch) )
	return;

    if ( IS_SET(ch->act, PLR_HOLYLIGHT) )
    {
	REMOVE_BIT(ch->act, PLR_HOLYLIGHT);
	send_to_char( "Holy light mode off.\n\r", ch );
    }
    else
    {
	SET_BIT(ch->act, PLR_HOLYLIGHT);
	send_to_char( "Holy light mode on.\n\r", ch );
    }

    return;
}


/* Online restoring by Haiku */
void do_restorechar( CHAR_DATA *ch, char *argument )
{
    char date[MAX_INPUT_LENGTH];
    char name[MAX_INPUT_LENGTH];
    char filename[MAX_INPUT_LENGTH];
    char playerfile[MAX_INPUT_LENGTH];
    char buf[MAX_INPUT_LENGTH];
    FILE *tempfile;
    int already_there;

#ifndef BACKUP_DIR
    return;
#else
    argument = one_argument (argument, name);
    argument = one_argument (argument, date);

    if (date[0] == '\0' || name[0] == '\0' || argument[0] != '\0')
    {
	send_to_char( "Usage: restorechar <name> <date>\n\r", ch);
	send_to_char( "Example: restorechar Modib Nov.11\n\r", ch);
	return;
    }

    toc_strlcpy (name, capitalize(name), sizeof(name));
    toc_strlcpy (date, capitalize(date), sizeof(date));
    snprintf(filename, sizeof(filename), "%s%s.tar.gz", BACKUP_DIR, date);
    snprintf(playerfile, sizeof(playerfile), "%s%s", PLAYER_DIR, name);
    snprintf(buf, sizeof(buf), "Restoring %s from %s\n\r", name, date);
    send_to_char(buf, ch);

    /* check to see if the file is there or not before doing system call */
    if ( ( tempfile = fopen( filename, "r" ) ) == NULL )
    {
	snprintf(buf, sizeof(buf), "No backup file found for %s!\n\r", date);
	send_to_char( buf, ch);
	return;
    }
    fclose(tempfile);

    /* keep what we got in case we need it */
 /*   already_there = 1;*/

    already_there = 0;

    if (!already_there)
    {
/*	send_to_char("Storing current character file before extracting "
			"previous file.\n\r", ch);*/

	snprintf(buf, sizeof(buf), "cd %s; mv %s %s;gunzip -c %s | tar xvf - %s%s.restored",
		PLAYER_DIR, name, PLAYER_TEMP, filename, PLAYER_DIR, name);
    }
    else
    {
	send_to_char("Restoring from file...", ch);
    	snprintf(buf, sizeof(buf), "cd %s;   %s | tar xvf - %s",
		PLAYER_DIR, filename, name);
    }
    int rc = system(buf);
    if ( rc != 0 )
    {
        bug( "do_restorechar: system call failed", 0 );
        send_to_char( "Restore failed. Check the server logs for details.\n\r", ch );
        return;
    }

    /* ok, check to see if we got it or not */
    if ( ( tempfile = fopen( playerfile, "r" ) ) == NULL )
    {
	snprintf(buf, sizeof(buf), "Character file for %s not found in %s backup!\n\r",
		name, date);
	send_to_char( buf, ch);
	if (already_there)
	{
	    send_to_char( "Keeping current file for character.\n\r", ch);
	    snprintf(buf, sizeof(buf), "mv %s %s", PLAYER_TEMP, playerfile);
	}
	return;
    }
    fclose(tempfile);

    snprintf(buf, sizeof(buf), "Successfully restored %s!\n\r", name);
    send_to_char(buf, ch);

    return;
#endif
}


void do_showhunt( CHAR_DATA *ch, char *argument )
{
    char buf[100];
    char arg[MAX_STRING_LENGTH];
    const char  *action[] = { "hunting", "annoying" };
    int i;
    int hunter_count=0;

    if ( IS_NPC(ch) )
	return;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	for ( i=0; i < MAX_HUNTERS; i++)
	      if (hunter_list[i].ch ) hunter_count++;
	snprintf(buf, sizeof(buf),"There are %d hunting mobs in the game. (MAX=%d)\n\r",
		hunter_count,MAX_HUNTERS);
	send_to_char(buf,ch);
    }
    else if (!str_cmp(arg,"all"))
    {
	for ( i=0; i < MAX_HUNTERS; i++)
	{
	    if (hunter_list[i].ch ) hunter_count++;
	    if (hunter_list[i].ch && hunter_list[i].ch->hunting &&
		hunter_list[i].ch->in_room && hunter_list[i].ch->hunting->in_room )
	    {
		snprintf(buf, sizeof(buf),"[R#%4d]%s is %s [R#%4d]%s (wait=%d)\n\r",
		      hunter_list[i].ch->in_room->vnum,
		      IS_NPC(hunter_list[i].ch) ? hunter_list[i].ch->short_descr
						: hunter_list[i].ch->name,
		      action[hunter_list[i].status],
		      hunter_list[i].ch->hunting->in_room->vnum,
		      IS_NPC(hunter_list[i].ch->hunting)
				       ? hunter_list[i].ch->hunting->short_descr
				       : hunter_list[i].ch->hunting->name,
		      hunter_list[i].ch->wait);
		send_to_char(buf,ch);
	    }
	}
	snprintf(buf, sizeof(buf),"There are %d hunting mobs in the game. (MAX=%d)\n\r",
		hunter_count,MAX_HUNTERS);
	send_to_char(buf,ch);
	/* any discrepancies between the hunter_count and the display shown are
	   due to dead victim that aren't updated properly */
    }

    return;
}

void do_hpardon( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char buf[MAX_INPUT_LENGTH];
    CHAR_DATA   *victim;
    int i;

    argument = one_argument( argument, arg1 );

    if ( arg1[0] == '\0' )
    {
	send_to_char("Syntax: hpardon <character|all>.\n\r", ch );
	return;
    }

    if (!str_cmp(arg1,"all") && get_trust(ch) >= MAX_LEVEL)
    {
	send_to_char( "All hunters removed.\n\r", ch );
	/* disable hunting on all hunters */
	for ( i=0; i < MAX_HUNTERS; i++)
	{
	    if (hunter_list[i].ch)
		do_stop_hunting(hunter_list[i].ch,"of hpardon");
	}
    }
    else if ( ( victim = get_char_world( ch, arg1 ) ) != NULL )
    {
	snprintf(buf, sizeof(buf),"Stopping mobs from hunting %s.\n\r",
		    IS_NPC(victim) ? victim->short_descr : victim->name);
	send_to_char( buf, ch );
	for ( i=0; i < MAX_HUNTERS; i++)
	{
	    if ( hunter_list[i].ch && hunter_list[i].ch->hunting == victim )
		do_stop_hunting(hunter_list[i].ch,"of hpardon");
	}
    }
    else
    {
	snprintf(buf, sizeof(buf),"%s isn't here.\n\r",arg1);
	send_to_char( buf, ch );
	return;
    }
}

void do_pstat( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
   CHAR_DATA *victim;
   char buf[MAX_INPUT_LENGTH];
   DESCRIPTOR_DATA *d;

     send_to_char("Player       Level   Hitpoints    Mana       End     Hit/Dam    Align Were Psi\n\r",ch);
     send_to_char("------------------------------------------------------------------------------\n\r",ch);

     for( d = descriptor_list; d != NULL; d = d->next )
     {
	if (d->connected == CON_PLAYING
	&& (victim = d->character ) != NULL
	&& !IS_NPC(victim)
	&& victim != ch
	&& can_see(ch,victim) )
	{
          snprintf( buf, sizeof(buf), "%-12s  [%2d]  %4d(%4d)/%4d(%4d)/%4d(%4d)  %2d/%2d    %5d   %1d    %1d\n\r",
          victim->name,  victim->level,  victim->hit,  victim->max_hit,
          victim->mana, victim->max_mana,  victim->move, victim->max_move,
          GET_HITROLL(victim), GET_DAMROLL(victim), victim->alignment,
           victim->were_shape.were_type ? victim->were_shape.were_type : 0,
           victim->pcdata->psionic);
          send_to_char( buf, ch );
        }

     }

   return;
}


/*
 * GRANTPSI writes what it changed and says how it landed (review,
 * 2026-10-30: an offline grant whose save failed was reported as saved
 * and its copy freed, so the grant was lost without a word). The usual
 * contract: a failed save leaves an offline file as it was -- nothing was
 * granted -- and an online character's grant in effect, written by their
 * next save; a save that is in place but not confirmed is never undone.
 * "grantpsi-save" fails it for the tests, as "craft-save" does a craft.
 */
static int grantpsi_save( CHAR_DATA *victim )
{
    if ( recovery_fault( "grantpsi-save" ) )
        return DURABLE_FAILED;
    save_char_obj( victim );
    return save_char_obj_status();
}

static void grantpsi_report_save( CHAR_DATA *ch, int status, bool offline )
{
    if ( status == DURABLE_OK )
        send_to_char( offline ? "Saved to their player file (they are offline).\n\r"
                              : "Saved to their player file.\n\r", ch );
    else if ( status == DURABLE_UNCERTAIN )
        send_to_char( "Written to their player file, but the disk has not "
                      "confirmed the write.\n\r", ch );
    else
        send_to_char( "Their player file could not be saved just now. It is "
                      "in effect, and their next save writes it.\n\r", ch );
}

static void grantpsi_lost( CHAR_DATA *ch, CHAR_DATA *victim, const char *what )
{
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "%s's player file could not be saved, so the "
              "%s was not kept: the file is as it was. Try again.\n\r",
              victim->name, what );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "GRANTPSI: %s's %s for offline %s was not saved; "
              "nothing kept.", ch->name, what, victim->name );
    log_string( buf );
    wizinfo( buf, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
}

void do_grantpsi( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    DESCRIPTOR_DATA offline_desc;
    char arg[MAX_INPUT_LENGTH];
    char mode[MAX_INPUT_LENGTH];
    char list_buf[MAX_STRING_LENGTH];
    char invalid[MAX_INPUT_LENGTH];
    bool immediate = false;
    bool next_level = false;
    bool offline = false;
    int status;

    list_buf[0] = '\0';

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Syntax: grantpsi <player> [now|level] [skill1,skill2,...]\n\r", ch );
        send_to_char( "Separate multiple skill names with commas.\n\r", ch );
        return;
    }

    {
        bool logging_in;

        /* By name, seen or not; never a second copy of somebody online. */
        victim = player_in_game( arg, &logging_in );
        if ( victim != NULL && logging_in )
        {
            send_to_char( "They are logging in; try again in a moment.\n\r", ch );
            return;
        }
        if ( victim == NULL
        &&   ( victim = get_char_world( ch, arg ) ) != NULL && !IS_NPC(victim) )
            ;
        else if ( victim == NULL )
        {
            /* Not connected: work on their save file instead of refusing. */
            if ( ( victim = offline_player_load( &offline_desc, arg, NULL ) ) == NULL )
            {
                send_to_char( "No player by that name is online or saved.\n\r", ch );
                return;
            }
            offline = true;
        }
    }

    if ( IS_NPC( victim ) )
    {
        send_to_char( "Not on NPC's.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    argument = one_argument( argument, mode );

    /* A grant is irreversible; keep the character as they were. It takes
       nothing away, so a copy that did not land is said, not a refusal. */
    if ( !player_snapshot_milestone( victim, "grantpsi", true ) )
        send_to_char( "(The snapshot before this did not land on the disk.)\n\r", ch );

    if ( !str_cmp( mode, "now" ) )
    {
        immediate = true;
    }
    else if ( !str_cmp( mode, "level" ) )
    {
        next_level = true;
    }
    else if ( mode[0] != '\0' )
    {
        if ( list_buf[0] != '\0' )
        {
            toc_strlcat( list_buf, " ", sizeof(list_buf) );
        }
        toc_strlcat( list_buf, mode, sizeof(list_buf) );
    }

    if ( !immediate && !next_level && argument[0] != '\0' )
    {
        if ( list_buf[0] != '\0' )
        {
            toc_strlcat( list_buf, " ", sizeof(list_buf) );
        }
        toc_strlcat( list_buf, argument, sizeof(list_buf) );
    }

    if ( immediate || next_level )
    {
        toc_strlcpy( list_buf, argument, sizeof(list_buf) );
    }

    if ( !normalize_psionic_arguments( list_buf, list_buf, sizeof(list_buf), invalid ) )
    {
        snprintf( arg, sizeof(arg), "Invalid psionic selection: %.180s.\n\r", invalid );
        send_to_char( arg, ch );
        send_to_char( "Valid options: astral walk, clairvoyance, confuse, ego whip,\n\r", ch );
        send_to_char( "enervate, mind leech, mindbar, mindblast, nightmare, project,\n\r", ch );
        send_to_char( "psionic armor, psychic shield, pyrotechnics, shift, telekinesis,\n\r", ch );
        send_to_char( "torment, and transfusion.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    free_string( victim->pcdata->psionic_grant_spec );
    victim->pcdata->psionic_grant_spec = str_dup( list_buf );

    /*
     * Three ways to grant (owner, 2026-10-27), and none of them says a
     * word to the player: they hear of it when the powers awaken, in the
     * same words as anybody whose mind awakens on its own.
     *
     *   GRANTPSI <name>        at the awakening check: the first level
     *                          gained inside PSI_AWAKEN_MIN..MAX. Past the
     *                          band, that is when they reach it again.
     *   GRANTPSI <name> LEVEL  on the next level gained, whatever it is.
     *   GRANTPSI <name> NOW    at once, online or not.
     */
    if ( immediate )
    {
        char note[MAX_STRING_LENGTH];

        int added;

        victim->pcdata->psionic_grant_pending = PSI_GRANT_NONE;
        added = grant_psionics( victim, 100, true );
        status = grantpsi_save( victim );
        if ( offline && status == DURABLE_FAILED )
        {
            grantpsi_lost( ch, victim, "immediate grant" );
            extract_char( victim, true );
            return;
        }
        if ( added > 0 )
            send_to_char( "Psionics granted immediately.\n\r", ch );
        else
            /* With no list the sets only top up to what the remorts give,
               so somebody already holding that gets nothing new -- and
               used to be reported as granted. */
            send_to_char( "Nothing new: they already hold every power that "
                          "grant could give. Name powers to add others.\n\r", ch );
        grantpsi_report_save( ch, status, offline );
        snprintf( note, sizeof(note),
                  "%s granted %s psionics immediately at level %d (%s)%s.",
                  ch->name, victim->name, victim->level, list_buf,
                  offline ? " while offline" : "" );
        wizinfo( note, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );

        /* An offline victim is a loaded copy: freed here, never left in
           the character list for the life of the process. */
        if ( offline )
            extract_char( victim, true );
        return;
    }

    /* The flag and nothing else. This also zeroed psionic -- which made a
       character already holding powers read as never awakened -- and
       last_level, which sends the next login through reset_char's full
       rebuild of the permanent stats: two side effects a grant has no
       business having (found reviewing psionics, 2026-10-20). */
    victim->pcdata->psionic_grant_pending = next_level ? PSI_GRANT_NEXT_LEVEL
                                                       : PSI_GRANT_BAND;
    status = grantpsi_save( victim );
    if ( offline && status == DURABLE_FAILED )
    {
        grantpsi_lost( ch, victim, "grant flag" );
        extract_char( victim, true );
        return;
    }
    if ( next_level )
        send_to_char( "Grant flag applied. They will receive psionics the next "
                      "time they gain a level.\n\r", ch );
    else if ( victim->level < PSI_AWAKEN_MIN )
        send_to_char( "Grant flag applied. They will receive psionics at their "
                      "awakening check: the first level they gain from 18 to "
                      "21.\n\r", ch );
    else if ( victim->level < PSI_AWAKEN_MAX )
        send_to_char( "Grant flag applied. They will receive psionics at their "
                      "awakening check: the next level they gain.\n\r", ch );
    else
        send_to_char( "Grant flag applied, but they are past the 18-21 awakening "
                      "band: it lands when they next reach it, after a remort. "
                      "GRANTPSI <name> LEVEL gives it on their next level, NOW "
                      "at once.\n\r", ch );

    grantpsi_report_save( ch, status, offline );

    {
        char note[MAX_STRING_LENGTH];

        snprintf( note, sizeof(note), "%s flagged %s for psionics %s (%s)%s.",
                  ch->name, victim->name,
                  next_level ? "on their next level" : "at their awakening check",
                  list_buf, offline ? " while offline" : "" );
        wizinfo( note, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
    }

    if ( offline )
        extract_char( victim, true );
}


void do_gkick( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    EXIT_DATA *pexit;
    CHAR_DATA *vch;
    int door;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( *arg1 == '\0' || *arg2 == '\0' )
    {
        send_to_char( "Usage: kick <player> <direction>\n\r", ch );
        return;
    }

    if ( ( vch = get_char_room( ch, arg1 ) ) == NULL )
    {
        send_to_char( "Nobody here by that name.\n\r", ch );
        return;
    }

    if ( vch == ch )
    {
	send_to_char( "Heck! Try kicking someone else instead!\n\r", ch );
	return;
    }

    /* Players only, as the usage says: a kicked mobile is a shopkeeper
       out of its shop or a guardian out of its chamber. */
    if ( IS_NPC(vch) )
    {
	send_to_char( "You can only kick players.\n\r", ch );
	return;
    }

    /* Rank, before anything is said or moved (review, 2026-11-12: a
       lower staff member could kick a higher one out of the room). */
    if ( rank_protects( ch, vch ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    if ( ch->in_room == NULL )
    {
	send_to_char( "You aren't in a room.\n\r", ch );
	return;
    }

    /* Any of the ten, by any start of its name (door_direction_word). */
    if ( ( door = door_direction_word( arg2 ) ) < 0 )
    {
	send_to_char( "That's not a valid direction!\n\r", ch );
	return;
    }

    if ( ( pexit = ch->in_room->exit[door] ) == NULL )
    {
	send_to_char( "That's not a valid direction!\n\r", ch );
	return;
    }

    /* A prisoner leaves the cell only by JAIL RELEASE, as with TRANSFER. */
    if ( jail_refuses_staff_move( ch, vch, pexit->u1.to_room ) )
	return;

    act( "You kick $N full on $S butt!", ch, NULL, vch, TO_CHAR );
    act( "$n kicks you full on your butt!", ch, NULL, vch, TO_VICT );
    act( "$n kicks $N full on $S butt!", ch, NULL, vch, TO_NOTVICT );
    act( "$n laughs as $N goes screaming out of the room trailing fire!",ch,NULL,vch,TO_ROOM);
    act( "You laugh as $N goes screaming out of the room trailing fire!",ch,NULL,vch,TO_CHAR );
    do_run( vch, arg2 );
    return;
}


void do_swedish( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if( arg[0] == '\0' ) {
	send_to_char("Who do you want to swedish?\n\r",ch);
	return;
    }

    if( ( victim = get_char_world( ch, arg ) ) == NULL ) {
	send_to_char("They aren't here.\n\r",ch);
	return;
    }

    if( IS_NPC(victim) ) {
	send_to_char("Not on NPC's\n\r",ch);
	return;
    }

    if( rank_protects( ch, victim ) ) {
	send_to_char("You failed\n\r",ch);
	return;
    }

    if( IS_SET(victim->act, PLR_SWEDISH ) )
    {
	REMOVE_BIT(victim->act, PLR_SWEDISH );
	send_to_char("They are no longer swedish!\n\r",ch);
	snprintf(buf, sizeof(buf),"You are no longer swedish.\n\r");
	send_to_char(buf, victim);
    }
    else {
	SET_BIT(victim->act, PLR_SWEDISH);
	send_to_char("You are swedish!\n\r",victim);
	snprintf(buf, sizeof(buf),"%s is swedish now...:)\n\r", victim->name );
	send_to_char( buf, ch );
    }
    return;
}

void do_bowl( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *location;
    int stupid_stuff;

    argument = one_argument( argument, arg );

    if( arg[0] == '\0' ) {
	send_to_char("Bowl who?\n\r",ch);
	return;
    }

    if(!str_cmp(arg,"all")) {
        for( d = descriptor_list; d != NULL; d = d->next) {
          if( d->connected == CON_PLAYING
            && ( victim = d->character ) != NULL
            &&   !IS_NPC(victim)
            &&   victim->in_room != NULL
            &&   victim != ch
            &&   !victim_outranks( ch, victim ) ) {

	    stupid_stuff = number_range(1,4);
	    location = get_random_room(victim);

	    act("You pick up $N and hurl them up into the sky!",ch,NULL,victim,TO_CHAR);
	    act("$n picks up $N and hurls them into the sky!",ch,NULL,victim,TO_ROOM);
	    act("$n picks you up and hurls you into the sky!",ch,NULL,victim,TO_VICT);
	    char_from_room(victim);
	    char_to_room(victim,location);
	    do_look(victim,"auto");
	    snprintf(buf, sizeof(buf),"%s screams as they plummet towards the earth!",victim->name);
	    do_echo(ch,buf);
	    switch( stupid_stuff ) {
	        case 1:
	            snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	       	    do_echo(ch,buf);
	            snprintf(buf, sizeof(buf),"An Immortal yells,'DOH! Seven-Ten SPLIT!'");
	            do_echo(ch,buf);
	            break;

	        case 2:
	            snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	            do_echo(ch,buf);
	            snprintf(buf, sizeof(buf),"An Immortal yells,'HA! Made the spare!'");
	            do_echo(ch,buf);
	            break;

	        case 3:
	            snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	            do_echo(ch,buf);
	            snprintf(buf, sizeof(buf),"An Immortal yells,'Dang! GUTTER BALL!'");
	            do_echo(ch,buf);
	            break;

	        case 4:
	            snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	            do_echo(ch,buf);
	            snprintf(buf, sizeof(buf),"An Immortal yells,'SSSSTTTRRRIIIKKKEEE!!!'");
	            do_echo(ch,buf);
	            break;
	    }
	  }
	}
	return;
    }

    if( ( victim = get_char_world( ch,arg ) ) == NULL ) {
	send_to_char("They aren't here.\n\r",ch);
	return;
    }

    if( IS_NPC(victim) ) {
	send_to_char("You can't bowl a mob silly.\n\r",ch);
	return;
    }

    if ( victim_outranks( ch, victim ) ) {
	send_to_char("You failed.\n\r",ch);
	return;
    }

    stupid_stuff = number_range(1,4);
    location = get_random_room(victim);

    act("You pick up $N and hurl them up into the sky!",ch,NULL,victim,TO_CHAR);
    act("$n picks up $N and hurls them into the sky!",ch,NULL,victim,TO_ROOM);
    act("$n picks you up and hurls you into the sky!",ch,NULL,victim,TO_VICT);
    char_from_room(victim);
    char_to_room(victim,location);
    do_look(victim,"auto");
    snprintf(buf, sizeof(buf),"%s screams as they plummet towards the earth!",victim->name);
    do_echo(ch,buf);
    switch( stupid_stuff ) {
	case 1:
	    snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	    do_echo(ch,buf);
	    snprintf(buf, sizeof(buf),"An Immortal yells,'DOH! Seven-Ten SPLIT!'");
	    do_echo(ch,buf);
	    break;

  	case 2:
	    snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	    do_echo(ch,buf);
	    snprintf(buf, sizeof(buf),"An Immortal yells,'HA! Made the spare!'");
	    do_echo(ch,buf);
	    break;

	case 3:
	    snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	    do_echo(ch,buf);
	    snprintf(buf, sizeof(buf),"An Immortal yells,'Dang! GUTTER BALL!'");
	    do_echo(ch,buf);
	    break;

	case 4:
	    snprintf(buf, sizeof(buf),"You hear a wet thud far off in the distance.");
	    do_echo(ch,buf);
	    snprintf(buf, sizeof(buf),"An Immortal yells,'SSSSTTTRRRIIIKKKEEE!!!'");
	    do_echo(ch,buf);
	    break;
    }


    return;

}

void do_ksock( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    DESCRIPTOR_DATA *d;
    int sock;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Kill who's socket?\n\r", ch );
	return;
    }

    if(!parse_int(arg, 0, INT_MAX, &sock) )
    {
      send_to_char("You have to specify a numerical socket.\n\r",ch);
      return;
    }

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if ( d->descriptor == sock )
	{

          if (d->character != NULL)
          {
            if(d->descriptor == ch->desc->descriptor ||
               get_trust(ch) < get_trust(d->character))
            {
              send_to_char("Yeah. Right. Ok. Whatever. Like, duh.\n\r",ch);
              return;
            }
          }
	    snprintf(buf, sizeof(buf),"%d socket killed.\n\r",sock);
	    send_to_char( buf, ch );
	    close_socket( d );
	    return;
	}
    }

    send_to_char( "Descriptor not found!\n\r", ch );
    return;
}

void do_itrans( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *location;
    DESCRIPTOR_DATA *d;
    CHAR_DATA *victim;
    bool trans_pet = false;
    int room_vnum;

    argument = one_argument( argument, arg1 );

    if (IS_NPC(ch))
        return;


    if ( arg1[0] == '\0' )
    {
	send_to_char( "Sneak a Transfer on whom (and where)?\n\r", ch );
	return;
    }

    argument = one_argument( argument, arg2 );

    /* Crash bug fix - Rico 8/6/98 */
    if (is_number(arg2) && !parse_int(arg2, 1, INT_MAX, &room_vnum))
    {
            send_to_char("Invalid room number.\n\r",ch);
            return;
    }

    if ( !str_cmp( arg1, "all" ) )
    {
	for ( d = descriptor_list; d != NULL; d = d->next )
	{
	    if ( d->connected == CON_PLAYING
	    &&   d->character != ch
	    &&   d->character->in_room != NULL
	    &&   can_see( ch, d->character )
	    &&   !victim_outranks( ch, d->character ) )
	    {
                char buf[MAX_STRING_LENGTH];
                snprintf( buf, sizeof(buf), "%s %s", d->character->name, arg2 );
                do_transfer( ch, buf );
            }
        }
	return;
    }

    /*
	* Thanks to Grodyn for the optional location parameter.
     */
    if ( arg2[0] == '\0' )
    {
	location = ch->in_room;
    }
    else
    {
	if ( ( location = find_location( ch, arg2 ) ) == NULL )
	{
	    send_to_char( "No such location.\n\r", ch );
	    return;
	}

	if ( !can_enter_private_room( ch, location ) )
	{
	    send_to_char( "That room is private right now.\n\r", ch );
	    return;
	}
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim->in_room == NULL )
    {
	send_to_char( "They are in limbo.\n\r", ch );
	return;
    }

    if ( victim_outranks( ch, victim ) )
    {
	send_to_char( "You failed.\n\r", ch );
	return;
    }

    /* A prisoner is moved by JAIL RELEASE, never by a staff summons
       (jail.c). */
    if ( jail_refuses_staff_move( ch, victim, location ) )
	return;

    if ( victim->fighting != NULL )
	stop_fighting( victim, true );

    if (victim->pet != NULL && (!IS_NPC(victim) && victim->pcdata->mounted) )
	trans_pet = true;
    else if(victim->ridden && victim->master != NULL && !IS_NPC(victim->master) )
    {
      victim->master->pcdata->mounted = false;
      victim->ridden = false;
    }

    char_from_room( victim );
    char_to_room( victim, location );

    if (trans_pet )
    {
	char_from_room(victim->pet);
	char_to_room(victim->pet,victim->in_room);
    }

    send_to_char( "Ok.\n\r", ch );
}

/*
 * Scatter a round of herbs and spell components.
 *
 * It used to answer "New Components Scattered!" whatever happened, which
 * was the only thing anyone could go on -- and for years what happened
 * was mostly nothing, because the room picker underneath was a lottery
 * over 65,536 vnums that gave up nine times in ten. Counting before and
 * after and printing both numbers means the next person to wonder
 * whether it works can see the answer.
 */
void do_component_update( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    int before_herbs, before_comps;
    int after_herbs, after_comps;
    int moved, moved_herbs, moved_comps;

    UNUSED_PARAM(argument);

    /* What lay too long moves on (update.c). */
    moved = forage_relocate_stale( &moved_herbs, &moved_comps );
    count_components( &before_herbs, &before_comps );
    component_scatter( true );
    component_scatter( true );
    component_scatter( true );
    count_components( &after_herbs, &after_comps );
    forage_announce( moved_herbs, moved_comps, after_herbs - before_herbs,
                     after_comps - before_comps );

    snprintf( buf, sizeof(buf),
        "Scattered %d herb%s and %d spell component%s.\n\r"
        "%d of %d herbs and %d of %d components now lie waiting to be found.\n\r",
        after_herbs - before_herbs,
        after_herbs - before_herbs == 1 ? "" : "s",
        after_comps - before_comps,
        after_comps - before_comps == 1 ? "" : "s",
        after_herbs, HERB_CEILING, after_comps, COMPONENT_CEILING );
    send_to_char( buf, ch );
    if ( moved > 0 )
    {
        snprintf( buf, sizeof(buf), "Moved %d that had lain unfound too long.\n\r", moved );
        send_to_char( buf, ch );
    }
    return;
}

void do_iportal( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *portal;
    OBJ_INDEX_DATA *pObjIndex;
    ROOM_INDEX_DATA *to_room;
    int timer;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax: iportal <target> [timer] [description]\n\r", ch );
        send_to_char( "  Target: Room vnum or mob name.\n\r", ch );
        send_to_char( "  Timer:  0 for permanent, or number of ticks.\n\r", ch );
        return;
    }

    /* Find target room */
    if ( is_number( arg1 ) )
    {
        int vnum;

        if ( !parse_int( arg1, INT_MIN, INT_MAX, &vnum )
          || ( to_room = get_room_index( vnum ) ) == NULL )
        {
            send_to_char( "No such room.\n\r", ch );
            return;
        }
    }
    else
    {
        if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
        {
            send_to_char( "No such character.\n\r", ch );
            return;
        }
        to_room = victim->in_room;
    }

    if ( to_room == NULL )
    {
        send_to_char( "Target is not in a room.\n\r", ch );
        return;
    }

    /* Parse timer */
    if ( arg2[0] == '\0' )
        timer = 0;
    else if ( !parse_int( arg2, SHRT_MIN, SHRT_MAX, &timer ) )
    {
        send_to_char( "Timer must be a number.\n\r", ch );
        return;
    }

    pObjIndex = get_obj_index( 33 ); /* Portal object */
    if ( pObjIndex == NULL )
    {
        send_to_char( "Portal object (vnum 33) not found.\n\r", ch );
        return;
    }

    portal = create_object( pObjIndex, 0 );
    portal->timer = (sh_int)(timer);
    portal->value[0] = 3; /* Portal type: portal spell */
    portal->value[1] = to_room->vnum;
    portal->value[2] = 10000; /* High charges */

    /* Description */
    if ( argument[0] != '\0' )
    {
        free_string( portal->description );
        portal->description = str_dup( argument );
    }
    else
    {
        /* Default description with (Shimmering) */
        snprintf( buf, sizeof(buf), "(Shimmering) %s", pObjIndex->description );
        free_string( portal->description );
        portal->description = str_dup( buf );
    }

    obj_to_room( portal, ch->in_room );

    act( "$p appears before you.", ch, portal, NULL, TO_CHAR );
    act( "$p appears before you.", ch, portal, NULL, TO_ROOM );
    
    snprintf(buf, sizeof(buf), "Portal created to room %d with timer %d.\n\r", to_room->vnum, timer);
    send_to_char(buf, ch);
}


/*
 * Announce: colored global banner broadcast to all players.
 */
void do_announce( CHAR_DATA *ch, char *argument )
{
    if ( argument[0] == '\0' )
    {
        send_to_char( "Announce what?\n\r", ch );
        return;
    }

    /* One implementation, so the dashboard and this command cannot drift. */
    announce_to_world( ch->name, argument );
    return;
}


/*
 * Repop: force-reset the current area immediately.
 */
void do_repop( CHAR_DATA *ch, char *argument )
{
    extern void reset_area( AREA_DATA *pArea );
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea;

    UNUSED_PARAM(argument);

    if ( ch->in_room == NULL || ch->in_room->area == NULL )
    {
        send_to_char( "You are not in a valid area.\n\r", ch );
        return;
    }

    pArea = ch->in_room->area;
    reset_area( pArea );
    pArea->age = (sh_int)(number_range( 0, 3 ));

    snprintf( buf, sizeof(buf), "Area '%s' has been repopulated.\n\r", area_shown_name( pArea->name ) );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "REPOP: %s force-reset area '%s'.", ch->name, area_shown_name( pArea->name ) );
    log_string( buf );

    return;
}


/*
 * Stasis: lock a player in their room (can talk, cannot move/flee/recall).
 */
void do_stasis( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Put whom in stasis?\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Not on NPCs.\n\r", ch );
        return;
    }

    if ( rank_protects( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    if ( IS_SET(victim->act, PLR_STASIS) )
    {
        REMOVE_BIT( victim->act, PLR_STASIS );
        send_to_char( "You can move freely again.\n\r", victim );
        snprintf( buf, sizeof(buf), "Stasis removed from %s.\n\r", victim->name );
        send_to_char( buf, ch );
    }
    else
    {
        SET_BIT( victim->act, PLR_STASIS );
        send_to_char( "You are locked in place -- you cannot move!\n\r", victim );
        snprintf( buf, sizeof(buf), "%s is now in stasis.\n\r", victim->name );
        send_to_char( buf, ch );
    }

    save_char_obj( victim );

    return;
}


/*
 * Smash: purge all objects from the current room, leaving mobs intact.
 */
void do_smash( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    char buf[MAX_STRING_LENGTH];
    int count;

    UNUSED_PARAM(argument);

    if ( ch->in_room == NULL )
    {
        send_to_char( "You aren't in a room.\n\r", ch );
        return;
    }

    count = 0;
    for ( obj = ch->in_room->contents; obj != NULL; obj = obj_next )
    {
        obj_next = obj->next_content;
        if ( !IS_OBJ_STAT(obj, ITEM_NOPURGE) )
        {
            extract_obj( obj );
            count++;
        }
    }

    snprintf( buf, sizeof(buf), "%d object%s removed from the room.\n\r",
        count, count == 1 ? "" : "s" );
    send_to_char( buf, ch );
    act( "The room is swept clean of all objects.", ch, NULL, NULL, TO_ROOM );

    return;
}


/*
 * Rename: rename an online player character, updating their save file.
 */
void do_rename( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char old_file[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    const char *p;
    size_t len;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
        send_to_char( "Syntax: rename <player> <new_name>\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
        send_to_char( "That player is not online.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Not on NPCs.\n\r", ch );
        return;
    }

    if ( rank_protects( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    len = strlen( arg2 );
    if ( len < 2 || len > 12 )
    {
        send_to_char( "New name must be 2-12 letters.\n\r", ch );
        return;
    }

    for ( p = arg2; *p != '\0'; p++ )
    {
        if ( !isalpha( (unsigned char)*p ) )
        {
            send_to_char( "New name must contain only letters.\n\r", ch );
            return;
        }
    }

    /* Check: new name must not be in use by another online character */
    {
        DESCRIPTOR_DATA *d;
        for ( d = descriptor_list; d != NULL; d = d->next )
        {
            CHAR_DATA *wch = ( d->original != NULL ) ? d->original : d->character;
            if ( wch != NULL && wch != victim
                 && !IS_NPC(wch)
                 && !str_cmp( wch->name, arg2 ) )
            {
                send_to_char( "That name is already in use by an online player.\n\r", ch );
                return;
            }
        }
    }

    /* Check: new name must not have an existing player file on disk --
       one that cannot be opened counts (player_file_presence). */
    if ( player_file_presence( arg2 ) != PLAYER_FILE_ABSENT )
    {
        send_to_char( "A player with that name already exists.\n\r", ch );
        return;
    }

    /* A name a rename gave up stays that player's (renames.c) -- unless it
       is this very character's own old name, given back. */
    {
        char now[MAX_INPUT_LENGTH];

        /* Not known is not free: an unreadable ledger refuses (2026-11-24). */
        if ( !rename_ledger_known( ) )
        {
            send_to_char( "The rename record cannot be read right now, so no name "
                          "can be checked; try again shortly.\n\r", ch );
            return;
        }
        if ( rename_current_name( arg2, now, sizeof(now) )
        &&   str_cmp( now, victim->name ) )
        {
            send_to_char( "That name was given up by a rename and still belongs "
                          "to that player.\n\r", ch );
            return;
        }
    }

    /* Record old save path before changing the name */
    snprintf( old_file, sizeof(old_file), "%s%s", PLAYER_DIR, capitalize(victim->name) );

    /* Capitalize and apply new name */
    arg2[0] = (char)UPPER( (unsigned char)arg2[0] );
    {
        char old_name[MAX_INPUT_LENGTH];

        toc_strlcpy( old_name, victim->name, sizeof(old_name) );
        player_serial_rename( victim->name, arg2 );     /* the serial goes with them */
        diary_rename( victim->name, arg2 );             /* and the diary (diary.c) */
        free_string( victim->name );
        victim->name = str_dup( arg2 );

        /* The new file first, and the old one goes only once it is there
           (review, 2026-11-13: the old file was unlinked before an
           unchecked save, so a failed save or a crash between them left the
           character with no file at all). */
        save_char_obj( victim );
        if ( save_char_obj_status() == DURABLE_FAILED )
        {
            player_serial_rename( victim->name, old_name );
            diary_rename( victim->name, old_name );
            free_string( victim->name );
            victim->name = str_dup( old_name );
            send_to_char( "The new name's file could not be saved, so nothing was "
                          "changed; their old file stands.\n\r", ch );
            return;
        }

        /* The rename on the disk before the old file goes (renames.c): the
           old name then leads only to this character, and the notes and
           IGNORE lists that name it follow. A record that did not land
           undoes the rename -- the new file goes, the old one was never
           touched -- or the old name would be anybody's, with this
           player's mail still addressed to it (review of 2b6b5826d,
           2026-11-23). */
        if ( !rename_record( old_name, victim->name ) )
        {
            char new_file[MAX_STRING_LENGTH];

            snprintf( new_file, sizeof(new_file), "%s%s", PLAYER_DIR,
                      capitalize( victim->name ) );
            unlink( new_file );
            player_serial_rename( victim->name, old_name );
            diary_rename( victim->name, old_name );
            free_string( victim->name );
            victim->name = str_dup( old_name );
            send_to_char( "The rename could not be recorded, so nothing was "
                          "changed; their old file stands.\n\r", ch );
            snprintf( buf, sizeof(buf), "RENAME: %s's rename of '%s' undone: the "
                      "record could not be written.", ch->name, old_name );
            log_string( buf );
            return;
        }
        unlink( old_file );
        notes_follow_renames( );
        ignore_follow_renames( );
    }

    snprintf( buf, sizeof(buf), "%s has been renamed to %s.\n\r", arg1, arg2 );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "Your name has been changed to %s by an immortal.\n\r", arg2 );
    send_to_char( buf, victim );
    snprintf( buf, sizeof(buf), "RENAME: %s renamed '%s' to '%s'.", ch->name, arg1, arg2 );
    log_string( buf );

    return;
}


/*
 * MUTE: silences all speech channels for a player.
 */
void do_mute( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Mute whom?\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Not on NPCs.\n\r", ch );
        return;
    }

    if ( rank_protects( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    /*
     * MUTE is COMM_MUTE and nothing else (review, 2026-12-01): every check
     * NOCHANNELS, NOTELL, the shout ban and NOEMOTE guard refuses under it
     * too (COMM_BARRED), so a restriction staff set on its own outlives a
     * MUTE and its UNMUTE. It used to set and then clear all four, and
     * NOSHOUT, MUTE, UNMUTE lifted the shout ban. A mute saved before this
     * carries the four beside COMM_MUTE; UNMUTE leaves them, as it would
     * one staff set, and names them for staff to lift one at a time.
     */
    if ( IS_SET(victim->comm, COMM_MUTE) )
    {
        static const struct { long bit; const char *command; } left[] =
        {
            { COMM_NOCHANNELS, "nochannels" }, { COMM_NOTELL, "notell" },
            { COMM_SHOUTBAN, "noshout" },      { COMM_NOEMOTE, "noemote" },
        };
        char still[64];         /* " nochannels notell noshout noemote" */
        size_t i;

        REMOVE_BIT( victim->comm, COMM_MUTE );
        send_to_char( "The silence lifts -- you can speak again.\n\r", victim );
        snprintf( buf, sizeof(buf), "Mute removed from %s.\n\r", victim->name );
        send_to_char( buf, ch );
        still[0] = '\0';
        for ( i = 0; i < sizeof(left) / sizeof(left[0]); i++ )
            if ( IS_SET(victim->comm, left[i].bit) )
            {
                toc_strlcat( still, " ", sizeof(still) );
                toc_strlcat( still, left[i].command, sizeof(still) );
            }
        if ( still[0] != '\0' )
        {
            snprintf( buf, sizeof(buf),
                      "Still set on %s, each lifted by its own command:%s.\n\r",
                      victim->name, still );
            send_to_char( buf, ch );
        }
    }
    else
    {
        SET_BIT( victim->comm, COMM_MUTE );
        send_to_char( "The gods have silenced you -- you cannot speak!\n\r", victim );
        snprintf( buf, sizeof(buf), "%s has been muted.\n\r", victim->name );
        send_to_char( buf, ch );
    }

    save_char_obj( victim );
    return;
}


/*
 * DRAG: pull a player from anywhere to your current room.
 */
void do_drag( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Drag whom here?\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Not on NPCs.\n\r", ch );
        return;
    }

    if ( victim == ch )
    {
        send_to_char( "You can't drag yourself.\n\r", ch );
        return;
    }

    if ( victim_outranks( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    if ( victim->in_room == NULL )
    {
        send_to_char( "They are in limbo.\n\r", ch );
        return;
    }

    if ( ch->in_room == NULL )
    {
        send_to_char( "You are in limbo.\n\r", ch );
        return;
    }

    if ( jail_refuses_staff_move( ch, victim, ch->in_room ) )
        return;

    if ( victim->fighting != NULL )
        stop_fighting( victim, true );

    act( "$n is dragged away by an unseen force!", victim, NULL, NULL, TO_ROOM );
    char_from_room( victim );
    char_to_room( victim, ch->in_room );
    act( "$n is dragged in!", victim, NULL, NULL, TO_ROOM );
    act( "An unseen force drags you here!", ch, NULL, victim, TO_VICT );
    do_look( victim, "auto" );
    send_to_char( "Ok.\n\r", ch );
    return;
}


/*
 * DUEL keeps PK as it was (owner, 2026-12-01). It never touches pk_state:
 * the two duellists, and only they, may fight each other while it lasts
 * (duel_pair, asked by is_safe, is_safe_spell, KILL, MURDER and
 * check_killer), whatever their PK and levels. Turning pk_state on for
 * the duel let any PK player in range attack a duellist who was not PK
 * (review, 2026-12-01). One already PK keeps their ordinary PK exposure.
 * It ends when either dies, when neither is fighting the other any more
 * (PEACE, FLEE, RECALL, leaving the room -- every one of them a
 * stop_fighting, which asks duel_check), and when either quits, loses
 * link or is extracted (duel_end). Nothing of it is saved.
 */
static bool in_duel( const CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
        && ch->pcdata->duel_with[0] != '\0';
}

/* Whether ch and victim are duelling each other: each names the other. */
bool duel_pair( const CHAR_DATA *ch, const CHAR_DATA *victim )
{
    return ch != victim && in_duel( ch ) && in_duel( victim )
        && !str_cmp( ch->pcdata->duel_with, victim->name )
        && !str_cmp( victim->pcdata->duel_with, ch->name );
}

/* The other duellist, in the game, or NULL. */
static CHAR_DATA *duel_partner( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    if ( !in_duel( ch ) )
        return NULL;
    FOR_EACH_CHARACTER( iter, wch )
        if ( wch != ch && !IS_NPC(wch) && wch->pcdata != NULL
        &&   !str_cmp( wch->name, ch->pcdata->duel_with ) )
            return wch;
    return NULL;
}

static void duel_release( CHAR_DATA *ch )
{
    ch->pcdata->duel_with[0] = '\0';
    send_to_char( "The duel is over.\n\r", ch );
}

/* End the duel ch is in, for both of them. */
void duel_end( CHAR_DATA *ch )
{
    CHAR_DATA *partner;

    if ( !in_duel( ch ) )
        return;
    partner = duel_partner( ch );
    duel_release( ch );
    if ( partner != NULL && in_duel( partner )
    &&   !str_cmp( partner->pcdata->duel_with, ch->name ) )
        duel_release( partner );
}

/* After a stop_fighting: the duel is over once neither duellist is
   fighting the other (one stunned still has the other fighting them). */
void duel_check( CHAR_DATA *ch )
{
    CHAR_DATA *partner;

    if ( !in_duel( ch ) )
        return;
    if ( ( partner = duel_partner( ch ) ) == NULL
    ||   ( ch->fighting != partner && partner->fighting != ch ) )
        duel_end( ch );
}

/*
 * DUEL: force combat between two online players.
 */
void do_duel( CHAR_DATA *ch, char *argument )
{
    extern void set_fighting( CHAR_DATA *ch, CHAR_DATA *victim );
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *p1;
    CHAR_DATA *p2;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
        send_to_char( "Syntax: duel <player1> <player2>\n\r", ch );
        return;
    }

    if ( ( p1 = get_char_world( ch, arg1 ) ) == NULL || IS_NPC(p1) )
    {
        send_to_char( "First player not found online.\n\r", ch );
        return;
    }

    if ( ( p2 = get_char_world( ch, arg2 ) ) == NULL || IS_NPC(p2) )
    {
        send_to_char( "Second player not found online.\n\r", ch );
        return;
    }

    if ( p1 == p2 )
    {
        send_to_char( "A duel requires two different players.\n\r", ch );
        return;
    }

    if ( victim_outranks( ch, p1 ) || victim_outranks( ch, p2 ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    /* A prisoner is not fetched out of the cell, nor fought in it. */
    if ( is_jailed( p1 ) || is_jailed( p2 ) )
    {
        send_to_char( "Not while one of them is jailed.\n\r", ch );
        return;
    }

    if ( p1->in_room == NULL || p2->in_room == NULL )
    {
        send_to_char( "One of the players is in limbo.\n\r", ch );
        return;
    }

    /* Stop any existing fights */
    if ( p1->fighting != NULL )
        stop_fighting( p1, true );
    if ( p2->fighting != NULL )
        stop_fighting( p2, true );

    /* Move p2 to p1's room */
    act( "$n vanishes in a flash of light!", p2, NULL, NULL, TO_ROOM );
    char_from_room( p2 );
    char_to_room( p2, p1->in_room );
    act( "$n crashes in, ready to fight!", p2, NULL, NULL, TO_ROOM );
    do_look( p2, "auto" );

    /* Each other's duellist, and nobody else's; their PK is left as it
       is (duel_pair). An earlier duel of either ends first. */
    duel_end( p1 );
    duel_end( p2 );
    toc_strlcpy( p1->pcdata->duel_with, p2->name, sizeof(p1->pcdata->duel_with) );
    toc_strlcpy( p2->pcdata->duel_with, p1->name, sizeof(p2->pcdata->duel_with) );

    /* Start the duel */
    set_fighting( p1, p2 );
    set_fighting( p2, p1 );

    snprintf( buf, sizeof(buf), "The gods have forced a duel between %s and %s!\n\r",
              p1->name, p2->name );
    send_to_char( buf, p1 );
    send_to_char( buf, p2 );
    send_to_char( buf, ch );

    multi_hit( p1, p2, TYPE_UNDEFINED );
    return;
}


/*
 * IMWEATHER: set weather conditions instantly.
 */
void do_imweather( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    const char *desc;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Syntax: iweather <sunny|cloudy|rain|storm>\n\r", ch );
        snprintf( buf, sizeof(buf), "Current sky: %d (0=sunny 1=cloudy 2=rain 3=storm)\n\r",
                  weather_info.sky );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_prefix( arg, "sunny" ) || !str_prefix( arg, "clear" ) )
    {
        weather_info.sky  = SKY_CLOUDLESS;
        weather_info.mmhg = 1010;
        desc = "The skies clear and the sun shines brightly.";
    }
    else if ( !str_prefix( arg, "cloudy" ) || !str_prefix( arg, "overcast" ) )
    {
        weather_info.sky  = SKY_CLOUDY;
        weather_info.mmhg = 990;
        desc = "Clouds roll in and cover the sky.";
    }
    else if ( !str_prefix( arg, "rain" ) || !str_prefix( arg, "raining" ) )
    {
        weather_info.sky  = SKY_RAINING;
        weather_info.mmhg = 970;
        desc = "Dark clouds open up as rain begins to fall.";
    }
    else if (  !str_prefix( arg, "storm" )    || !str_prefix( arg, "lightning" )
            || !str_prefix( arg, "thunder" )  )
    {
        weather_info.sky  = SKY_LIGHTNING;
        weather_info.mmhg = 950;
        desc = "The sky erupts with lightning and thunder!";
    }
    else
    {
        send_to_char( "Syntax: iweather <sunny|cloudy|rain|storm>\n\r", ch );
        return;
    }

    /* Broadcast to all connected players */
    {
        DESCRIPTOR_DATA *d;
        snprintf( buf, sizeof(buf), "%s\n\r", desc );
        for ( d = descriptor_list; d != NULL; d = d->next )
            if ( d->connected == CON_PLAYING )
                send_to_char( buf, d->character );
    }
    send_to_char( "Weather changed.\n\r", ch );
    return;
}


/*
 * LIGHTS: toggle ROOM_DARK on the current room.
 */
void do_lights( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    if ( ch->in_room == NULL )
    {
        send_to_char( "You aren't in a room.\n\r", ch );
        return;
    }

    if ( IS_SET(ch->in_room->room_flags, ROOM_DARK) )
    {
        REMOVE_BIT( ch->in_room->room_flags, ROOM_DARK );
        act( "$n reaches over and flips the light switch back on. *CLICK*  Blinding light floods the area.", ch, NULL, NULL, TO_ROOM );
        send_to_char( "You reach over and flip the light switch on. *CLICK*  Let there be light!\n\r", ch );
    }
    else
    {
        SET_BIT( ch->in_room->room_flags, ROOM_DARK );
        act( "$n casually reaches over and flips the light switch. *CLICK*  The room plunges into darkness.", ch, NULL, NULL, TO_ROOM );
        send_to_char( "You casually reach over and flip the light switch. *CLICK*  Niiiice.\n\r", ch );
    }
    return;
}


/*
 * SEAL: toggle EX_WIZLOCKED on a room exit.
 */
void do_seal( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    int door = -1;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Syntax: seal <north|east|south|west|up|down|ne|nw|se|sw>\n\r", ch );
        return;
    }

    if ( ch->in_room == NULL )
    {
        send_to_char( "You aren't in a room.\n\r", ch );
        return;
    }

    /* Any start of a direction's name, and ne/nw/se/sw, as movement and
       LISTEN read them (door_direction_word). The prefix chain here never
       took "ne", "nw", "se" or "sw" -- the syntax line's own words -- since
       none of them begins "northeast" or the rest (review, 2026-11-12). */
    door = door_direction_word( arg );

    if ( door < 0 )
    {
        send_to_char( "Invalid direction.\n\r", ch );
        return;
    }

    if ( ch->in_room->exit[door] == NULL )
    {
        send_to_char( "There is no exit in that direction.\n\r", ch );
        return;
    }

    if ( IS_SET(ch->in_room->exit[door]->exit_info, EX_WIZLOCKED) )
    {
        REMOVE_BIT( ch->in_room->exit[door]->exit_info, EX_WIZLOCKED );
        send_to_char( "Exit unsealed.\n\r", ch );
    }
    else
    {
        SET_BIT( ch->in_room->exit[door]->exit_info, EX_WIZLOCKED );
        send_to_char( "Exit sealed.\n\r", ch );
    }
    return;
}


/*
 * MIRROR: take off what you are wearing and put on somebody else's kit.
 *
 * For looking at a character's setup from the inside -- why they are
 * taking the damage they are, whether a slot is empty, what a build
 * actually adds up to -- without asking them to hand anything over, and
 * without needing them to be online.
 *
 * Fresh objects are made from the vnums the target is wearing, so what
 * you get is the prototype of each piece, not their copy of it: an
 * enchantment they put on their own sword is not reproduced, and neither
 * is its wear and tear. Everything the immortal already had on comes off
 * into their inventory first and is not destroyed.
 *
 * An online character is read from the game. An offline one is read from
 * the player file, which writes "Wear <n>" for every object it saves;
 * anything at nest level zero with a wear location is something they had
 * on when they logged out.
 *
 * MIRROR RESTORE undoes the whole thing: the borrowed kit goes into a
 * pack in the immortal's inventory and their own gear goes back on.
 */

/* Take it all off, and optionally write down what was there. Nothing is
   destroyed: it lands in the character's inventory, which is where
   MIRROR RESTORE goes looking for it again. */
static void mirror_strip( CHAR_DATA *ch, bool remember )
{
    OBJ_DATA *obj;
    int iWear;

    for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
    {
	if ( remember )
	    ch->pcdata->mirror_worn[iWear] = 0;

	if ( ( obj = get_eq_char( ch, iWear ) ) == NULL )
	    continue;

	if ( remember && obj->pIndexData != NULL )
	    ch->pcdata->mirror_worn[iWear] = obj->pIndexData->vnum;

	unequip_char( ch, obj );
    }
}

/* The first one of these carried loose, so the copy that just went into
   the pack is never mistaken for the original. */
static OBJ_DATA *mirror_find_carried( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE
	&&   obj->pIndexData != NULL
	&&   obj->pIndexData->vnum == vnum )
	    return obj;
    }

    return NULL;
}

/*
 * Give back the kit MIRROR borrowed, and put the immortal's own on.
 *
 * The borrowed pieces are bagged rather than dropped or destroyed: they
 * are what you came to look at, and having them to hand afterwards is
 * more use than having to mirror again to see them.
 */
static void mirror_restore( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *pack = NULL;
    OBJ_DATA *obj;
    OBJ_INDEX_DATA *pObjIndex;
    int iWear;
    int packed = 0;
    int back = 0;

    if ( ch->pcdata->mirror_of[0] == '\0' )
    {
	send_to_char( "You are not wearing anybody else's kit.\n\r", ch );
	return;
    }

    if ( ( pObjIndex = get_obj_index( OBJ_VNUM_MIRROR_PACK ) ) != NULL )
    {
	pack = create_object( pObjIndex, 0 );

	snprintf( buf, sizeof(buf), "%s's gear", ch->pcdata->mirror_of );
	free_string( pack->short_descr );
	pack->short_descr = str_dup( buf );

	snprintf( buf, sizeof(buf), "%s's gear lies here.",
	    ch->pcdata->mirror_of );
	free_string( pack->description );
	pack->description = str_dup( buf );

	snprintf( buf, sizeof(buf), "gear pack %s", ch->pcdata->mirror_of );
	free_string( pack->name );
	pack->name = str_dup( buf );

	/* Room for a full set of end-game armour, which an ordinary bag
	   does not have. The weight multiplier is left alone: a bag is
	   already kind about what it carries, and this one is holding a
	   whole character's kit. */
	pack->value[0] = 10000;
    }

    for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
    {
	if ( ( obj = get_eq_char( ch, iWear ) ) == NULL )
	    continue;

	unequip_char( ch, obj );
	if ( pack != NULL )
	{
	    obj_from_char( obj );
	    obj_to_obj( obj, pack );
	}
	packed++;
    }

    if ( pack != NULL )
	obj_to_char( pack, ch );

    /* Backwards, so the weapon goes on before the shield. */
    for ( iWear = MAX_WEAR - 1; iWear >= 0; iWear-- )
    {
	if ( ch->pcdata->mirror_worn[iWear] == 0 )
	    continue;
	if ( get_eq_char( ch, iWear ) != NULL )
	    continue;

	obj = mirror_find_carried( ch, ch->pcdata->mirror_worn[iWear] );
	if ( obj == NULL )
	    continue;

	equip_char( ch, obj, iWear );
	if ( get_eq_char( ch, iWear ) == obj )
	    back++;
    }

    snprintf( buf, sizeof(buf),
	"%d piece%s of %s's kit %s in %s, and you have %d of your own back on.\n\r",
	packed, packed == 1 ? "" : "s", ch->pcdata->mirror_of,
	packed == 1 ? "is" : "are",
	pack != NULL ? pack->short_descr : "your inventory", back );
    send_to_char( buf, ch );

    for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
	ch->pcdata->mirror_worn[iWear] = 0;
    ch->pcdata->mirror_of[0] = '\0';
}

static bool mirror_wear( CHAR_DATA *ch, int vnum, int iWear )
{
    OBJ_INDEX_DATA *pObjIndex;
    OBJ_DATA *obj;

    if ( iWear < 0 || iWear >= MAX_WEAR )
	return false;
    if ( get_eq_char( ch, iWear ) != NULL )
	return false;
    if ( ( pObjIndex = get_obj_index( vnum ) ) == NULL )
	return false;

    /* equip_char fires an ITEM_ACTION: one of them recalls you and one
       of them kills you outright, which is not something a diagnostic
       should do to the person running it. This is the only piece MIRROR
       will not put on, and it says so rather than passing over it. */
    if ( pObjIndex->item_type == ITEM_ACTION )
	return false;

    obj = create_object( pObjIndex, 0 );

    /* The whole point is to see the kit, so nothing about the wearer
       gets to refuse it. These three make equip_char zap the item off
       you and drop it -- "You are zapped by a completely black armor"
       -- for an alignment the character this belongs to evidently does
       not have. Clearing them on this copy changes nothing for anyone
       else: the prototype and the owner's own item are untouched. */
    REMOVE_BIT( obj->extra_flags, ITEM_ANTI_GOOD );
    REMOVE_BIT( obj->extra_flags, ITEM_ANTI_EVIL );
    REMOVE_BIT( obj->extra_flags, ITEM_ANTI_NEUTRAL );

    obj_to_char( obj, ch );
    equip_char( ch, obj, iWear );

    return get_eq_char( ch, iWear ) == obj;
}

void do_mirror( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char fname[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    FILE *fp;
    int worn = 0;
    int missed = 0;

    if ( IS_NPC(ch) )
	return;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Syntax: mirror <player>\n\r"
	              "        mirror restore\n\r"
	              "        mirror clear\n\r", ch );
	return;
    }

    if ( !str_prefix( arg, "restore" ) )
    {
	mirror_restore( ch );
	return;
    }

    if ( !str_prefix( arg, "clear" ) || !str_prefix( arg, "off" ) )
    {
	mirror_strip( ch, false );
	send_to_char( "You take everything off.\n\r", ch );
	return;
    }

    /* Online: read the character rather than a file that may be stale. */
    if ( ( victim = get_char_world( ch, arg ) ) != NULL && !IS_NPC(victim) )
    {
	int wanted[MAX_WEAR];
	OBJ_DATA *obj;
	int iWear;

	for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
	    wanted[iWear] = -1;

	for ( obj = victim->carrying; obj != NULL; obj = obj->next_content )
	{
	    if ( obj->wear_loc >= 0 && obj->wear_loc < MAX_WEAR
	    &&   obj->pIndexData != NULL )
		wanted[obj->wear_loc] = obj->pIndexData->vnum;
	}

	mirror_strip( ch, true );
	toc_strlcpy( ch->pcdata->mirror_of, victim->name,
	    sizeof(ch->pcdata->mirror_of) );

	/* Backwards, so the weapon goes on before the shield. equip_char
	   takes a shield off to free both hands for a two-hander, and
	   forwards it would do that to a kit the owner was wearing quite
	   happily. */
	for ( iWear = MAX_WEAR - 1; iWear >= 0; iWear-- )
	{
	    if ( wanted[iWear] < 0 )
		continue;
	    if ( mirror_wear( ch, wanted[iWear], iWear ) )
		worn++;
	    else
		missed++;
	}

	snprintf( buf, sizeof(buf),
	    "You are wearing %s's kit: %d piece%s.%s\n\r",
	    victim->name, worn, worn == 1 ? "" : "s",
	    missed > 0
		? "  One or more were ITEM_ACTION and were left off:"
		  " wearing those recalls or kills you."
		: "" );
	send_to_char( buf, ch );
	return;
    }

    player_file_read_path( arg, fname, sizeof(fname) );

    if ( ( fp = fopen( fname, "r" ) ) == NULL )
    {
	send_to_char( "No player by that name found.\n\r", ch );
	return;
    }

    mirror_strip( ch, true );
    toc_strlcpy( ch->pcdata->mirror_of, capitalize( arg ),
	sizeof(ch->pcdata->mirror_of) );

    {
	char linebuf[256];
	char keyword[64];
	int  wanted[MAX_WEAR];
	int  vnum = 0;
	int  nest = 0;
	int  iWear;
	bool have_vnum = false;

	for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
	    wanted[iWear] = -1;

	while ( fgets( linebuf, (int)sizeof(linebuf), fp ) != NULL )
	{
	    if ( sscanf( linebuf, "%60s", keyword ) != 1 )
		continue;

	    if ( !strcmp( keyword, "#O" ) )
	    {
		vnum = 0;
		nest = 0;
		have_vnum = false;
	    }
	    else if ( !strcmp( keyword, "Vnum" ) )
	    {
		have_vnum = sscanf( linebuf, "%*s %d", &vnum ) == 1;
	    }
	    else if ( !strcmp( keyword, "Nest" ) )
	    {
		sscanf( linebuf, "%*s %d", &nest );
	    }
	    else if ( !strcmp( keyword, "Wear" ) )
	    {
		int slot = -1;

		sscanf( linebuf, "%*s %d", &slot );
		/* Nest zero is what they had on them rather than inside
		   something, and WEAR_NONE is carried rather than worn. */
		if ( have_vnum && nest == 0 && slot >= 0 && slot < MAX_WEAR )
		    wanted[slot] = vnum;
	    }
	}

	/* Collected first and put on backwards, for the same reason as
	   the online path: the weapon before the shield. */
	for ( iWear = MAX_WEAR - 1; iWear >= 0; iWear-- )
	{
	    if ( wanted[iWear] < 0 )
		continue;
	    if ( mirror_wear( ch, wanted[iWear], iWear ) )
		worn++;
	    else
		missed++;
	}
    }

    fclose( fp );

    snprintf( buf, sizeof(buf),
	"You are wearing %s's kit as they last saved it: %d piece%s.%s\n\r",
	capitalize( arg ), worn, worn == 1 ? "" : "s",
	missed > 0
	    ? "  One or more were ITEM_ACTION and were left off:"
	      " wearing those recalls or kills you."
	    : "" );
    send_to_char( buf, ch );
}

/*
 * FINGER: look up player info (online or offline).
 */
void do_finger( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char fname[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    FILE *fp;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Finger whom?\n\r", ch );
        return;
    }

    /* Online player */
    if ( ( victim = get_char_world( ch, arg ) ) != NULL && !IS_NPC(victim) )
    {
        static const char *guild_names[] =
            { "Mage","Cleric","Thief","Warrior","Monk","Necromancer",
              "?6","?7","?8","?9","Any","None" };
        const char *guild_name;
        int days, hours, mins;
        int played = victim->played + (int)( current_time - victim->logon );

        days  = played / 86400;
        hours = ( played % 86400 ) / 3600;
        mins  = ( played % 3600 ) / 60;

        guild_name = ( victim->pcdata->guild >= 0
                       && victim->pcdata->guild <= GUILD_NONE )
                     ? guild_names[victim->pcdata->guild] : "Unknown";

        snprintf( buf, sizeof(buf),
            "=== Finger: %s ===\n\r"
            "  Level : %-3d  Race : %-10s  Class: %s\n\r"
            "  Guild : %-12s  Remorts: %d\n\r"
            "  Title : %s\n\r"
            "  HP    : %d/%d   Mana: %d/%d   Move: %d/%d\n\r"
            "  Room  : %s [vnum %d]\n\r"
            "  Played: %dd %dh %dm  (online now)\n\r",
            victim->name,
            victim->level,
            pc_race_table[victim->race].name,
            ( victim->class >= 0 && victim->class < MAX_CLASS )
                ? class_table[victim->class].name : "Unknown",
            guild_name,
            victim->pcdata->num_remorts,
            victim->pcdata->title,
            victim->hit, victim->max_hit,
            victim->mana, victim->max_mana,
            victim->move, victim->max_move,
            victim->in_room ? victim->in_room->name : "Limbo",
            victim->in_room ? victim->in_room->vnum : 0,
            days, hours, mins );
        send_to_char( buf, ch );
        return;
    }

    /* Offline player -- scan save file */
    player_file_read_path( arg, fname, sizeof(fname) );

    if ( ( fp = fopen( fname, "r" ) ) == NULL )
    {
        send_to_char( "No player by that name found.\n\r", ch );
        return;
    }

    {
        static const char *guild_names[] =
            { "Mage","Cleric","Thief","Warrior","Monk","Necromancer",
              "?6","?7","?8","?9","Any","None" };
        int  p_level    = 0;
        int  p_class    = -1;
        int  p_played   = 0;
        long p_logoff   = 0L;
        int  p_guild    = GUILD_NONE;
        int  p_remorts  = 0;
        char p_race[64];
        char keyword[64];
        char linebuf[256];
        p_race[0] = '\0';

        while ( fgets( linebuf, (int)sizeof(linebuf), fp ) != NULL )
        {
            if ( sscanf( linebuf, "%60s", keyword ) != 1 )
                continue;
            if ( !strcmp( keyword, "Levl" ) )
                sscanf( linebuf, "%*s %d", &p_level );
            else if ( !strcmp( keyword, "Cla" ) )
                sscanf( linebuf, "%*s %d", &p_class );
            else if ( !strcmp( keyword, "Plyd" ) )
                sscanf( linebuf, "%*s %d", &p_played );
            else if ( !strcmp( keyword, "LogO" ) )
                sscanf( linebuf, "%*s %ld", &p_logoff );
            else if ( !strcmp( keyword, "Gui" ) )
                sscanf( linebuf, "%*s %d", &p_guild );
            else if ( !strcmp( keyword, "NumRemorts" ) )
                sscanf( linebuf, "%*s %d", &p_remorts );
            else if ( !strcmp( keyword, "Race" ) )
            {
                char *tilde;
                sscanf( linebuf, "%*s %60s", p_race );
                tilde = strchr( p_race, '~' );
                if ( tilde ) *tilde = '\0';
            }
        }
        fclose( fp );

        {
            int  days  =  p_played / 86400;
            int  hours = ( p_played % 86400 ) / 3600;
            int  mins  = ( p_played % 3600 ) / 60;
            const char *class_name =
                ( p_class >= 0 && p_class < MAX_CLASS )
                    ? class_table[p_class].name : "Unknown";
            const char *guild_name =
                ( p_guild >= 0 && p_guild <= GUILD_NONE )
                    ? guild_names[p_guild] : "Unknown";
            time_t logoff_time = (time_t)p_logoff;
            char logoff_str[32];
            char *nl;

            if ( p_logoff ) {
                toc_strlcpy( logoff_str, ctime( &logoff_time ), sizeof(logoff_str) );
                nl = strchr( logoff_str, '\n' );
                if ( nl ) *nl = '\0';
            } else {
                toc_strlcpy( logoff_str, "Unknown", sizeof(logoff_str) );
            }

            snprintf( buf, sizeof(buf),
                "=== Finger: %s (offline) ===\n\r"
                "  Level : %-3d  Race : %-10s  Class: %s\n\r"
                "  Guild : %-12s  Remorts: %d\n\r"
                "  Last on : %s\n\r"
                "  Played  : %dd %dh %dm\n\r",
                capitalize( arg ),
                p_level, p_race[0] ? p_race : "Unknown", class_name,
                guild_name, p_remorts,
                logoff_str,
                days, hours, mins );
            send_to_char( buf, ch );
        }
    }
    return;
}


/*
 * TRAIL: show the last rooms visited by a player.
 */
void do_trail( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    int i;
    int idx;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Trail whom?\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC(victim) )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( victim->pcdata == NULL )
    {
        send_to_char( "No trail data.\n\r", ch );
        return;
    }

    snprintf( buf, sizeof(buf), "Recent trail for %s (oldest first):\n\r", victim->name );
    send_to_char( buf, ch );

    for ( i = 0; i < TRAIL_LEN; i++ )
    {
        ROOM_INDEX_DATA *room;
        int vnum;

        /* Walk the ring buffer oldest-to-newest */
        idx = ( victim->pcdata->trail_head + i ) % TRAIL_LEN;
        vnum = victim->pcdata->trail[idx];

        if ( vnum == 0 )
            continue;

        room = get_room_index( vnum );
        if ( room != NULL )
            snprintf( buf, sizeof(buf), "  [%5d] %s\n\r", vnum, room->name );
        else
            snprintf( buf, sizeof(buf), "  [%5d] <unknown room>\n\r", vnum );
        send_to_char( buf, ch );
    }
    return;
}


/*
 * ACTIVITY: show session stats for a player (online live data or last-session snapshot).
 */
void do_activity( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    FILE *fp;
    char fname[MAX_INPUT_LENGTH];

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Activity for whom?\n\r", ch );
        return;
    }

    /* Online player -- show live session data */
    if ( ( victim = get_char_world( ch, arg ) ) != NULL && !IS_NPC(victim) )
    {
        long dur       = (long)(current_time - victim->pcdata->session_logon);
        long exp_gained = victim->exp - victim->pcdata->session_start_exp;
        int  lvl_gained = (int)victim->level - victim->pcdata->session_start_level;
        int  hours      = (int)(dur / 3600);
        int  mins       = (int)((dur % 3600) / 60);
        time_t login_t  = (time_t)victim->pcdata->session_logon;
        char *login_str = ctime( &login_t );
        login_str[strlen(login_str) - 1] = '\0';

        snprintf( buf, sizeof(buf),
            "=== Activity: %s (online) ===\n\r"
            "  Login    : %s\n\r"
            "  Duration : %dh %dm (and counting)\n\r"
            "  Level    : %d  (gained %d this session)\n\r"
            "  Exp      : %ld  (gained %ld this session)\n\r"
            "  Session  : Kills %-4d  PK Kills %-3d  Deaths %-3d  Quests %d\n\r",
            victim->name,
            login_str,
            hours, mins,
            (int)victim->level, lvl_gained,
            victim->exp, exp_gained,
            victim->pcdata->session_kills,
            victim->pcdata->session_pk_kills,
            victim->pcdata->session_deaths,
            victim->pcdata->session_quests );
        send_to_char( buf, ch );
        return;
    }

    /* Offline player -- scan save file for last-session snapshot */
    player_file_read_path( arg, fname, sizeof(fname) );

    if ( ( fp = fopen( fname, "r" ) ) == NULL )
    {
        send_to_char( "No player by that name found.\n\r", ch );
        return;
    }

    {
        long p_login  = 0L;
        long p_dur    = 0L;
        long p_exp_g  = 0L;
        int  p_lvl_g  = 0;
        int  p_kills  = 0;
        int  p_pk     = 0;
        int  p_deaths = 0;
        int  p_quests = 0;
        int  p_level  = 0;
        char keyword[64];
        char linebuf[256];

        while ( fgets( linebuf, (int)sizeof(linebuf), fp ) != NULL )
        {
            if ( sscanf( linebuf, "%60s", keyword ) != 1 )
                continue;
            if      ( !strcmp( keyword, "Levl"     ) ) sscanf( linebuf, "%*s %d",  &p_level );
            else if ( !strcmp( keyword, "SesLogin" ) ) sscanf( linebuf, "%*s %ld", &p_login );
            else if ( !strcmp( keyword, "SesDur"   ) ) sscanf( linebuf, "%*s %ld", &p_dur   );
            else if ( !strcmp( keyword, "SesExpG"  ) ) sscanf( linebuf, "%*s %ld", &p_exp_g );
            else if ( !strcmp( keyword, "SesLvlG"  ) ) sscanf( linebuf, "%*s %d",  &p_lvl_g );
            else if ( !strcmp( keyword, "SesKill"  ) ) sscanf( linebuf, "%*s %d",  &p_kills );
            else if ( !strcmp( keyword, "SesPK"    ) ) sscanf( linebuf, "%*s %d",  &p_pk    );
            else if ( !strcmp( keyword, "SesDead"  ) ) sscanf( linebuf, "%*s %d",  &p_deaths);
            else if ( !strcmp( keyword, "SesQuest" ) ) sscanf( linebuf, "%*s %d",  &p_quests);
        }
        fclose( fp );

        if ( p_login == 0L )
        {
            snprintf( buf, sizeof(buf),
                "=== Activity: %s (offline) ===\n\r"
                "  No session data recorded yet.\n\r",
                capitalize( arg ) );
        }
        else
        {
            int  hours  = (int)(p_dur / 3600);
            int  mins   = (int)((p_dur % 3600) / 60);
            time_t login_t = (time_t)p_login;
            char *login_str = ctime( &login_t );
            login_str[strlen(login_str) - 1] = '\0';

            snprintf( buf, sizeof(buf),
                "=== Activity: %s (offline) ===\n\r"
                "  Last Login : %s\n\r"
                "  Duration   : %dh %dm\n\r"
                "  Level      : %d  (gained %d last session)\n\r"
                "  Exp Gained : %+ld\n\r"
                "  Session    : Kills %-4d  PK Kills %-3d  Deaths %-3d  Quests %d\n\r",
                capitalize( arg ),
                login_str,
                hours, mins,
                p_level, p_lvl_g,
                p_exp_g,
                p_kills, p_pk, p_deaths, p_quests );
        }
        send_to_char( buf, ch );
    }
    return;
}


/*
 * PRESTORE: List and restore versioned player file snapshots.
 * Syntax: prestore <player>          -- list available versions with dates
 *         prestore <player> <number> -- restore that numbered version
 */
/*
 * PRESTORE <player> <n> STASH: put the stash a snapshot holds back into
 * the character and change nothing else about them. Alaric lost his
 * stash to a death twice on 2026-10-10 -- extract_char freed it and the
 * next save wrote it empty -- and the whole-file restore would have
 * taken his new life's levels with it. The death snapshot is taken
 * before the dead are extracted, so it still holds everything.
 *
 * The objects are read as login reads them and added to whatever the
 * stash holds now; nothing is removed, so a restore nobody needed is a
 * duplicate to take out, not a loss. Works on a character who is
 * online (into the live stash, saved at once) or offline (a loaded
 * copy, saved and freed).
 */
/*
 * Whether a snapshot is a whole player file: save_char_obj ends every one
 * with "#END". A copy cut short -- a crash while a snapshot was being
 * written -- must never replace a good live file (audit, 2026-10-21).
 */
static bool prestore_snapshot_complete( const char *path )
{
    char tail[64];
    FILE *fp;
    long size;
    size_t got;

    if ( ( fp = fopen( path, "rb" ) ) == NULL )
        return false;
    if ( fseek( fp, 0, SEEK_END ) != 0 || ( size = ftell( fp ) ) < 0 )
    {
        fclose( fp );
        return false;
    }
    if ( fseek( fp, size > (long) sizeof(tail) - 1 ? size - (long) sizeof(tail) + 1 : 0,
                SEEK_SET ) != 0 )
    {
        fclose( fp );
        return false;
    }
    got = fread( tail, 1, sizeof(tail) - 1, fp );
    fclose( fp );
    tail[got] = '\0';
    return strstr( tail, "#END" ) != NULL;
}

/* A name a player could have: 2 to 12 letters, as offline_player_load
   demands, before it is used in a path. */
static bool prestore_name_ok( const char *name )
{
    size_t i, len = strlen( name );

    if ( len < 2 || len > 12 )
        return false;
    for ( i = 0; i < len; i++ )
        if ( !isalpha( (unsigned char) name[i] ) )
            return false;
    return true;
}

/* Every snapshot of one player, newest first: thousands, now that saves
   are kept for a year (save.c, snapshot_prune) -- as many as there are,
   a page at a time. It stopped at 6,000 (handoff review, 2026-10-23).
   The list lives until do_prestore returns. */
#define PRESTORE_LIST_DEFAULT  30
#define PRESTORE_PAGE          50
static char **prestore_versions = NULL;
static int prestore_version_count = 0;

/* What a kind of snapshot was taken for, in words. */
static const char *prestore_kind_label( const char *tag )
{
    static char label[MAX_INPUT_LENGTH];

    if ( tag == NULL )
        return "";
    if ( !strcmp( tag, "level" ) )        return "  -- after a level gain";
    if ( !strcmp( tag, "quest" ) )        return "  -- after a quest";
    if ( !strcmp( tag, "import" ) )       return "  -- imported from git";
    if ( !strcmp( tag, "prepenalty" ) )   return "  -- dying, before the death's experience penalty";
    /* Taken as the corpse is made, after a mobile's kill has taken its
       experience: "prepenalty", a moment earlier, is from before that. */
    if ( !strcmp( tag, "death" ) )        return "  -- before death";
    if ( !strcmp( tag, "prestore" ) )     return "  -- before a PRESTORE (undoes it)";
    if ( !strcmp( tag, "gitrestore" ) )   return "  -- before a restore from git (undoes it)";
    if ( !strcmp( tag, "gearrestore" ) )  return "  -- before a GEAR restore";
    if ( !strcmp( tag, "stashrestore" ) ) return "  -- before a STASH restore";
    if ( !strcmp( tag, "corpserestore" ) ) return "  -- before a CORPSE restore";
    snprintf( label, sizeof(label), "  -- before %s", tag );
    return label;
}

/* Whether a kind belongs in a filtered list. */
static bool prestore_kind_matches( const char *filter, const char *tag )
{
    size_t len;

    if ( filter == NULL )
        return true;
    if ( tag == NULL )
        return false;
    if ( !strcmp( filter, "*" ) || !strcmp( filter, tag ) )
        return true;
    if ( !strcmp( filter, "death" ) )
        return !strcmp( tag, "prepenalty" );
    if ( !strcmp( filter, "restore" ) )
    {
        len = strlen( tag );
        return !strcmp( tag, "import" ) || !strcmp( tag, "prestore" )
            || ( len > 7 && !strcmp( tag + len - 7, "restore" ) );
    }
    return false;
}

/* Who a restore is for: online, or a copy loaded from their file. NULL,
   with the reason told to ch, when it may not be done. */
static CHAR_DATA *prestore_target( CHAR_DATA *ch, const char *capname,
                                   DESCRIPTOR_DATA *offline_desc, bool *offline )
{
    CHAR_DATA *victim;
    bool logging_in = false;

    *offline = false;
    victim = player_in_game( capname, &logging_in );
    if ( victim != NULL && logging_in )
    {
        send_to_char( "They are logging in; try again in a moment.\n\r", ch );
        return NULL;
    }
    if ( victim == NULL )
    {
        if ( ( victim = offline_player_load( offline_desc, capname, NULL ) ) == NULL )
        {
            send_to_char( "No player by that name is online or saved.\n\r", ch );
            return NULL;
        }
        *offline = true;
    }
    if ( victim == ch )
    {
        send_to_char( "You cannot prestore yourself.\n\r", ch );
        return NULL;
    }
    if ( IS_NPC( victim ) || victim->pcdata == NULL || rank_protects( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        if ( *offline )
            extract_char( victim, true );
        return NULL;
    }
    return victim;
}

/* "12 minutes ago", "10 hours ago", "3 days ago", padded to a column. */
static void prestore_age( time_t then, char *buf, size_t size )
{
    long ago = (long) difftime( current_time > 0 ? current_time : time( NULL ), then );
    long n;
    const char *unit;

    if ( ago < 60 )
    {
        snprintf( buf, size, "%-15s", "just now" );
        return;
    }
    if ( ago < 3600 )       { n = ago / 60;    unit = "minute"; }
    else if ( ago < 86400 ) { n = ago / 3600;  unit = "hour";   }
    else                    { n = ago / 86400; unit = "day";    }
    {
        char text[32];

        snprintf( text, sizeof(text), "%ld %s%s ago", n, unit, n == 1 ? "" : "s" );
        snprintf( buf, size, "%-15s", text );
    }
}

/* One object and what is inside it, indented, for SHOW. */
static void prestore_show_tree( OBJ_DATA *list, int depth, char *out, size_t size,
                                int *lines )
{
    OBJ_DATA *obj;
    char buf[MAX_STRING_LENGTH];

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        snprintf( buf, sizeof(buf), "  %*s%s (%d)\n\r", depth * 2, "",
                  obj->short_descr != NULL ? obj->short_descr : "something",
                  obj->pIndexData != NULL ? obj->pIndexData->vnum : 0 );
        toc_strlcat( out, buf, size );
        ( *lines )++;
        prestore_show_tree( obj->contains, depth + 1, out, size, lines );
    }
}

/* PRESTORE <player> <stamp> SHOW: what that snapshot holds -- worn and
   carried, and the stash -- read aside and thrown away, nothing changed.
   So staff can see what a restore would give before giving it. */
static void prestore_show( CHAR_DATA *ch, const char *capname,
                           const char *srcpath, const char *version )
{
    static char out[64 * 1024];
    char why[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *gear = NULL, *stash = NULL;
    int ngear, nstash, lines = 0;

    /* The reader works through a character; staff's own will do, since
       nothing read joins anybody. */
    ngear = snapshot_read_gear( ch, srcpath, why, sizeof(why), &gear );
    if ( ngear < 0 )
    {
        snprintf( buf, sizeof(buf), "That snapshot's gear cannot be read: %s.\n\r", why );
        send_to_char( buf, ch );
        return;
    }
    nstash = snapshot_read_stash( ch, srcpath, why, sizeof(why), &stash );

    snprintf( out, sizeof(out), "%s as of %s:\n\rWorn and carried (%d):\n\r",
              capname, version, ngear );
    prestore_show_tree( gear, 0, out, sizeof(out), &lines );
    if ( nstash < 0 )
    {
        snprintf( buf, sizeof(buf), "Stash: cannot be read (%s).\n\r", why );
        toc_strlcat( out, buf, sizeof(out) );
    }
    else
    {
        snprintf( buf, sizeof(buf), "Stash (%d):\n\r", nstash );
        toc_strlcat( out, buf, sizeof(out) );
        prestore_show_tree( stash, 0, out, sizeof(out), &lines );
    }
    toc_strlcat( out, "Nothing was changed.  GEAR or STASH in place of SHOW gives these back.\n\r",
                 sizeof(out) );
    snapshot_discard_gear( gear );
    snapshot_discard_gear( stash );
    page_to_char( out, ch );
}

/* Whether a player's own corpse still lies somewhere in the world: the
   gear in it is theirs to fetch, and restoring it besides would make two
   of everything. */
static bool prestore_corpse_exists( const char *capname )
{
    OBJ_DATA *obj;
    LIST_ITERATOR iter;

    FOR_EACH_OBJECT( iter, obj )
        if ( obj->item_type == ITEM_CORPSE_PC && obj->owner != NULL
        &&   !str_cmp( obj->owner, capname ) && obj->contains != NULL )
            return true;
    return false;
}

/* A restore's result in the play journal, under the ledger's operation
   id so the two can be read together (review, 2026-11-03). */
static void prestore_journal( CHAR_DATA *ch, const char *kind, const char *result,
                              const char *reason, const char *op, const char *capname,
                              int count, const char *source )
{
    char what[32], detail[256];

    snprintf( what, sizeof(what), "prestore-%s", kind );
    snprintf( detail, sizeof(detail), "objects=%d to=%s from=%s", count, capname, source );
    playlog_outcome( ch, what, result, reason, op, detail );
}

/*
 * Give objects read aside to a player -- PRESTORE GEAR, STASH and CORPSE
 * all come here -- as one operation that is either done or not, and says
 * which (independent review, 2026-10-23: a corpse restore whose save failed
 * reported success, committed its receipt, refused a retry, and dropped
 * the offline copy holding the only restored objects):
 *
 *   1. the copy that undoes it, published, read back and on the disk;
 *   2. a pending receipt in the ledger;
 *   3. the objects, and the mark "restore:<op>" in their file;
 *   4. the save -- on the disk;
 *   5. the committed receipt.
 *
 * Any of 1 or 2 failing gives nothing. A save that fails gives nothing to
 * an offline copy (the source is untouched, so it can be done again) and
 * leaves an online player's objects in memory with the receipt pending.
 * A pending receipt is settled at their next login by the file's mark
 * (recovery_reconcile_login): there, committed; not there, abandoned.
 */
static void prestore_give( CHAR_DATA *ch, const char *capname, OBJ_DATA *list,
                           int count, bool to_stash, const char *op, const char *kind,
                           const char *undo_tag, const char *source )
{
    DESCRIPTOR_DATA offline_desc;
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    char mark[96];
    char detail[MAX_STRING_LENGTH];
    char buf[MAX_STRING_LENGTH];
    bool offline;
    int status;

    if ( ( victim = prestore_target( ch, capname, &offline_desc, &offline ) ) == NULL )
    {
        snapshot_discard_gear( list );
        return;
    }
    snprintf( mark, sizeof(mark), "restore:%s", op );

    /* Given last time and still pending: the mark says the objects were
       handed over, and only the disk says whether they were kept. An
       offline copy was just read from the file, so its mark is the file's.
       An online player's mark is in memory, and a save that failed left it
       only there (review, 2026-10-26: a retry committed it unsaved, and a
       crash then lost the restore and refused another). So save first --
       nothing is given again -- and commit only on a save on the disk and
       a receipt the ledger took. */
    if ( recovery_request_state( op ) == RECOVERY_PENDING && player_fix_has( victim, mark ) )
    {
        snapshot_discard_gear( list );
        if ( !offline )
        {
            /* "prestore-save" fails this save alone in a test, as it
               does the give's below: "save-<Name>" can be taken first
               by the character's own autosave (CI, run 40542002076). */
            if ( recovery_fault( "prestore-save" ) )
                status = DURABLE_FAILED;
            else
            {
                save_char_obj( victim );
                status = save_char_obj_status();
            }
            if ( status != DURABLE_OK )
            {
                snprintf( buf, sizeof(buf), "%s already holds that restore, but their file "
                          "%s.  Nothing was given again and the receipt stays pending: "
                          "try again once a save lands.\n\r", capname,
                          status == DURABLE_FAILED ? "still cannot be saved"
                                                   : "is not confirmed on the disk" );
                send_to_char( buf, ch );
                return;
            }
        }
        if ( !recovery_record( "request", "committed", capname, op, kind, ch->name,
                               offline ? "already in their file; committed now"
                                       : "saved on a retry; committed now" ) )
        {
            send_to_char( "That was already given and is in their file, but the ledger "
                          "could not record it: the receipt stays pending.\n\r", ch );
            if ( offline )
                extract_char( victim, true );
            return;
        }
        send_to_char( offline ? "That was already given: it reached their file before the "
                                "receipt was finished, which is done now.\n\r"
                              : "That was already given; their file is saved with it now, "
                                "and the receipt is finished.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    /* The mark that will say it landed must fit whole: a cut-off mark
       reads as "never given" after a crash. */
    if ( !player_fix_can_record( victim, mark ) )
    {
        snapshot_discard_gear( list );
        send_to_char( "Nothing was given: their Fixes list is full, so the mark that "
                      "proves a restore landed would not fit.  See the log.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }
    if ( !player_snapshot_milestone( victim, undo_tag, true ) )
    {
        snapshot_discard_gear( list );
        send_to_char( "Nothing was given: the copy of them that would undo it could not "
                      "be taken, or not confirmed on the disk.  See the log.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }
    snprintf( detail, sizeof(detail), "%d object%s from %s%s; undo with %s", count,
              count == 1 ? "" : "s", source, to_stash ? " into the stash" : "",
              player_snapshot_last_milestone() );
    if ( !recovery_record( "request", "pending", capname, op, kind, ch->name, detail ) )
    {
        snapshot_discard_gear( list );
        send_to_char( "Nothing was given: the recovery ledger could not be written.\n\r", ch );
        if ( offline )
            extract_char( victim, true );
        return;
    }

    while ( ( obj = list ) != NULL )
    {
        list = obj->next_content;
        obj->next_content = NULL;
        if ( to_stash )
            stash_receive( victim, obj );
        else
            obj_to_char( obj, victim );
    }
    if ( !player_fix_record( victim, mark ) )
        bug( "prestore_give: a mark that fit a moment ago did not", 0 );
    if ( recovery_fault( "prestore-save" ) )
        status = DURABLE_FAILED;
    else
    {
        save_char_obj( victim );
        status = save_char_obj_status();
    }

    if ( status != DURABLE_FAILED && recovery_fault( "crash-before-commit" ) )
        _exit( 3 );             /* the test of a crash between the two */

    if ( status == DURABLE_FAILED )
    {
        if ( offline )
        {
            /* Not saved, and this copy is about to go: nothing was given.
               The source is untouched, so it can be done again. */
            recovery_record( "request", "abandoned", capname, op, kind, ch->name,
                             "their file could not be saved; nothing was given" );
            extract_char( victim, true );
            snprintf( buf, sizeof(buf), "Nothing was given: %s's file could not be saved. "
                      "The source is untouched; try again once the disk is mended.\n\r",
                      capname );
            send_to_char( buf, ch );
            snprintf( buf, sizeof(buf), "%s's %s restore for %s from %s: the save failed; "
                      "abandoned, nothing given", ch->name, kind, capname, source );
            log_string( buf );
            prestore_journal( ch, kind, "failure", "save", op, capname, count, source );
            return;
        }
        snprintf( buf, sizeof(buf), "%s has the %d object%s in hand, but their file could "
                  "not be saved.  The receipt stays pending: it is committed when a save "
                  "lands, and dropped if they log in without it.\n\r",
                  capname, count, count == 1 ? "" : "s" );
        send_to_char( buf, ch );
        snprintf( buf, sizeof(buf), "%s's %s restore for %s from %s: given in memory, the "
                  "save failed; pending", ch->name, kind, capname, source );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
        prestore_journal( ch, kind, "pending", "save", op, capname, count, source );
        return;
    }

    corpse_registry_forget_player( capname );
    if ( status == DURABLE_UNCERTAIN
    ||   !recovery_record( "request", "committed", capname, op, kind, ch->name, detail ) )
    {
        prestore_journal( ch, kind, "uncertain",
                          status == DURABLE_UNCERTAIN ? "save-unconfirmed" : "ledger",
                          op, capname, count, source );
        snprintf( buf, sizeof(buf), "Given: %d object%s to %s, saved -- but %s.  The "
                  "receipt is settled at their next login from the mark in their file.\n\r",
                  count, count == 1 ? "" : "s", capname,
                  status == DURABLE_UNCERTAIN ? "the save is not confirmed on the disk"
                                              : "the ledger could not record it" );
        send_to_char( buf, ch );
    }
    else if ( to_stash )
    {
        prestore_journal( ch, kind, "success", "-", op, capname, count, source );
        snprintf( buf, sizeof(buf),
                  "Restored %d object%s from %s into %s's stash, which now holds %d of %d.\n\r",
                  count, count == 1 ? "" : "s", source, capname,
                  stash_count( victim ), victim->pcdata->stash_max );
        send_to_char( buf, ch );
    }
    else
    {
        prestore_journal( ch, kind, "success", "-", op, capname, count, source );
        snprintf( buf, sizeof(buf), "Restored %d object%s from %s into %s's inventory.\n\r",
                  count, count == 1 ? "" : "s", source, capname );
        send_to_char( buf, ch );
    }
    snprintf( buf, sizeof(buf), "%s restored %d %s object%s to %s from %s%s", ch->name,
              count, kind, count == 1 ? "" : "s", capname, source,
              offline ? " while offline" : "" );
    log_string( buf );

    if ( offline )
        extract_char( victim, true );
    else if ( count > 0 )
    {
        if ( to_stash )
            snprintf( buf, sizeof(buf), "An immortal has put %d object%s back into your "
                      "stash.\n\r", count, count == 1 ? "" : "s" );
        else
            snprintf( buf, sizeof(buf), "An immortal has given back %d object%s you lost; "
                      "they are in your inventory.\n\r", count, count == 1 ? "" : "s" );
        send_to_char( buf, victim );
    }
}

/* A unique operation id for an additive restore: "gear:<seq>". */
static void prestore_op( char *op, size_t size, const char *kind )
{
    snprintf( op, size, "%s:%ld", kind, recovery_sequence() + 1 );
}

/* PRESTORE <player> <stamp> STASH: the snapshot's stash, added to theirs.
   Read aside first and whole, or nothing is given. */
static void prestore_stash( CHAR_DATA *ch, const char *capname,
                            const char *srcpath, const char *version )
{
    OBJ_DATA *list = NULL;
    char why[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char op[48];
    int count;

    if ( ( count = snapshot_read_stash( ch, srcpath, why, sizeof(why), &list ) ) < 0 )
    {
        snprintf( buf, sizeof(buf), "Nothing was restored: %s's stash in %s %s.\n\r",
                  capname, version, why );
        send_to_char( buf, ch );
        return;
    }
    if ( count == 0 )
    {
        send_to_char( "That snapshot's stash was empty.\n\r", ch );
        return;
    }
    prestore_op( op, sizeof(op), "stash" );
    prestore_give( ch, capname, list, count, true, op, "stash", "stashrestore", version );
}

/* PRESTORE <player> <stamp> GEAR [FORCE]: what the snapshot's character
   wore and carried, into their inventory, nothing else changed (owner,
   2026-10-23). Waits while their corpse still holds things, unless FORCE. */
static void prestore_gear( CHAR_DATA *ch, const char *capname,
                           const char *srcpath, const char *version, bool force )
{
    OBJ_DATA *list = NULL;
    char why[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char op[48];
    int count;

    if ( !force && prestore_corpse_exists( capname ) )
    {
        snprintf( buf, sizeof(buf),
                  "%s's corpse still lies in the world with things in it; they can "
                  "fetch it.  Restoring the gear too would make two of each.  Add "
                  "FORCE if the corpse is not theirs to reach.\n\r", capname );
        send_to_char( buf, ch );
        return;
    }
    if ( ( count = snapshot_read_gear( ch, srcpath, why, sizeof(why), &list ) ) < 0 )
    {
        snprintf( buf, sizeof(buf), "Nothing was restored: %s's gear in %s %s.\n\r",
                  capname, version, why );
        send_to_char( buf, ch );
        return;
    }
    if ( count == 0 )
    {
        send_to_char( "That snapshot held no gear.\n\r", ch );
        return;
    }
    prestore_op( op, sizeof(op), "gear" );
    prestore_give( ch, capname, list, count, false, op, "gear", "gearrestore", version );
}

/*
 * PRESTORE <player> CORPSE <id> SHOW | GEAR [FORCE]: what one of their
 * corpses held when it ended -- rotted, purged, picked up -- from its
 * record in the corpse history (corpses.c), exactly as it was, into their
 * inventory. Refused while the corpse is still in the world (it is theirs
 * to fetch), a second time for the same corpse, and for a corpse of a
 * different character who had the name before, unless FORCE.
 */
static void prestore_corpse( CHAR_DATA *ch, const char *capname, const char *id,
                             const char *how, bool force )
{
    CORPSE_RECORD rec;
    OBJ_DATA *list = NULL;
    char path[MAX_STRING_LENGTH];
    char why[MAX_INPUT_LENGTH];
    char op[64];
    char source[96];
    char buf[MAX_STRING_LENGTH];
    const char *uid;
    bool live;
    int count, state;

    if ( !corpse_record_path( capname, id, path, sizeof(path), &live, &rec ) )
    {
        snprintf( buf, sizeof(buf), "%s has no corpse %s on record.  PRESTORE %s "
                  "CORPSES lists them.\n\r", capname, id, capname );
        send_to_char( buf, ch );
        return;
    }
    if ( ( count = corpse_file_read( path, &rec, &list, why, sizeof(why) ) ) < 0 )
    {
        snprintf( buf, sizeof(buf), "That corpse's record cannot be read: %s.\n\r", why );
        send_to_char( buf, ch );
        return;
    }
    if ( how[0] == '\0' || !str_prefix( how, "show" ) )
    {
        static char out[64 * 1024];
        int lines = 0;

        snprintf( out, sizeof(out), "%s's corpse %s, %s%s%s, room %d, %d object%s:\n\r",
                  capname, rec.id, live ? "still in the world" : rec.state,
                  rec.why[0] != '\0' ? ": " : "", rec.why, rec.room,
                  rec.objects, rec.objects == 1 ? "" : "s" );
        prestore_show_tree( list, 0, out, sizeof(out), &lines );
        toc_strlcat( out, "Nothing was changed.  GEAR in place of SHOW gives these back.\n\r",
                     sizeof(out) );
        snapshot_discard_gear( list );
        page_to_char( out, ch );
        return;
    }
    if ( str_prefix( how, "gear" ) )
    {
        snapshot_discard_gear( list );
        send_to_char( "Syntax: prestore <player> corpse <id> [show|gear] [force]\n\r", ch );
        return;
    }
    if ( !force && live )
    {
        snapshot_discard_gear( list );
        snprintf( buf, sizeof(buf), "That corpse still lies in room %d; it is theirs to "
                  "fetch.  FORCE gives its things back anyway.\n\r", rec.room );
        send_to_char( buf, ch );
        return;
    }
    /* Whose it was: a corpse of somebody who had the name before is not
       this character's to have. */
    uid = recovery_uid( capname );
    if ( !force && rec.uid[0] != '\0' && uid[0] != '\0' && strcmp( rec.uid, uid ) )
    {
        snapshot_discard_gear( list );
        send_to_char( "That corpse belonged to an earlier character of that name.  FORCE "
                      "gives its things to this one anyway.\n\r", ch );
        return;
    }
    snprintf( op, sizeof(op), "corpse:%s", rec.id );
    state = recovery_request_state( op );
    if ( state == RECOVERY_COMMITTED )
    {
        if ( !force )
        {
            snapshot_discard_gear( list );
            send_to_char( "That corpse's things were already given back once.  FORCE gives "
                          "them again.\n\r", ch );
            return;
        }
        snprintf( op, sizeof(op), "corpse:%s:%ld", rec.id, recovery_sequence() + 1 );
    }
    if ( count == 0 )
    {
        send_to_char( "That corpse held nothing when it ended.\n\r", ch );
        return;
    }
    snprintf( source, sizeof(source), "corpse %s (%s)", rec.id, rec.state );
    prestore_give( ch, capname, list, count, false, op, "corpse", "corpserestore", source );
}

/*
 * Who a snapshot says it is, read from its player block: the name and the
 * trust it would have (get_trust's rule: creator, else trust capped, else
 * level). For a character with no file to load -- deleted -- this is all
 * there is to rank-check against.
 */
static bool prestore_snapshot_identity( const char *path, char *name, size_t size,
                                        int *trust )
{
    FILE *fp = fopen( path, "rb" );
    char line[MAX_STRING_LENGTH];
    int level = 0, tru = 0, flag = 0;
    bool creator = false;
    bool malformed = false;

    name[0] = '\0';
    *trust = 0;
    if ( fp == NULL )
        return false;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        if ( !strcmp( line, "End\n" ) || !strcmp( line, "End\r\n" ) )
            break;
        if ( !strncmp( line, "Name ", 5 ) )
        {
            toc_strlcpy( name, line + 5, size );
            name[strcspn( name, "~\r\n" )] = '\0';
        }
        /* A rank read from a damaged line is no rank: refuse the copy,
           as the loader would, rather than rank-check against garbage. */
        else if ( !strncmp( line, "Levl ", 5 ) )
            malformed |= !parse_int( line + 5, INT_MIN, INT_MAX, &level );
        else if ( !strncmp( line, "Tru ", 4 ) )
            malformed |= !parse_int( line + 4, INT_MIN, INT_MAX, &tru );
        else if ( !strncmp( line, "Creator ", 8 ) )
        {
            malformed |= !parse_int( line + 8, INT_MIN, INT_MAX, &flag );
            creator = flag != 0;
        }
    }
    fclose( fp );
    if ( malformed )
        return false;
    if ( creator || !str_cmp( name, "Killuminati" ) )
        *trust = LEVEL_CREATOR;
    else if ( tru != 0 )
        *trust = UMIN( tru, LEVEL_TRUST_MAX );
    else
        *trust = level;
    return name[0] != '\0';
}

/*
 * A full PRESTORE keeps the jail sentence as it stands now (review,
 * 2026-11-13: a snapshot from before the sentence ended it with no JAIL
 * RELEASE, and one taken during a sentence since released brought it
 * back). What each file says about it, read from the player section.
 */
typedef struct
{
    bool read;          /* the file was read */
    long act;
    bool info;          /* a JailInfo line: what the sentence imposed is known */
    int  added;
} PRESTORE_JAIL;

static void prestore_jail_scan( const char *path, PRESTORE_JAIL *j )
{
    FILE *fp;
    char *line;

    memset( j, 0, sizeof(*j) );
    if ( path == NULL || ( fp = fopen( path, "rb" ) ) == NULL )
        return;
    j->read = true;
    while ( ( line = read_whole_line( fp ) ) != NULL )
    {
        long since;
        int added;

        if ( !strcmp( line, "End\n" ) || !strcmp( line, "End\r\n" ) )
        {
            free( line );
            break;
        }
        if ( !strncmp( line, "Act ", 4 ) )
            j->act = strtol( line + 4, NULL, 10 );
        else if ( !strncmp( line, "JailInfo ", 9 )
             &&   sscanf( line + 9, "%ld %d", &since, &added ) == 2 )
        {
            j->info  = true;
            j->added = added & JAIL_ADDED_KNOWN;
        }
        free( line );
    }
    fclose( fp );
}

/* The snapshot's Act or Comm line, rewritten for the sentence now; true
   when it was written here and the caller writes nothing. */
static bool prestore_jail_line( const char *line, const PRESTORE_JAIL *cur,
                                const PRESTORE_JAIL *snap, FILE *out )
{
    long value;

    if ( !cur->read )
        return false;
    if ( !strncmp( line, "Act ", 4 ) )
    {
        value = strtol( line + 4, NULL, 10 );
        value = ( value & ~PLR_JAILED ) | ( cur->act & PLR_JAILED );
        fprintf( out, "Act  %ld\n", value );
        return true;
    }
    if ( !strncmp( line, "Comm ", 5 ) )
    {
        value = strtol( line + 5, NULL, 10 );
        /* What the snapshot's sentence imposed goes with it ... */
        if ( ( snap->act & PLR_JAILED ) && snap->info && !( snap->added & JAIL_LEGACY ) )
        {
            if ( snap->added & JAIL_ADDED_NOCHANNELS )
                value &= ~COMM_NOCHANNELS;
            if ( snap->added & JAIL_ADDED_NOTITLE )
                value &= ~COMM_NOTITLE;
        }
        /* ... and what the sentence now imposed is put back. */
        if ( ( cur->act & PLR_JAILED ) && cur->info )
        {
            if ( cur->added & JAIL_ADDED_NOCHANNELS )
                value |= COMM_NOCHANNELS;
            if ( cur->added & JAIL_ADDED_NOTITLE )
                value |= COMM_NOTITLE;
        }
        fprintf( out, "Comm %ld\n", value );
        return true;
    }
    return false;
}

static void prestore_command( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char arg3[MAX_INPUT_LENGTH];
    char arg4[MAX_INPUT_LENGTH];
    char vdir[MAX_STRING_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char capname[MAX_INPUT_LENGTH];
    char srcpath[MAX_STRING_LENGTH];
    char dstpath[MAX_STRING_LENGTH];
    char tmppath[MAX_STRING_LENGTH];
    char cpbuf[MAX_STRING_LENGTH];
    char datebuf[64];
    char **versions;
    const char *filter = NULL;          /* a kind of milestone, "*" any, NULL all */
    bool show_all = false;
    const char *ts;
    FILE *fsrc;
    FILE *fdst;
    CHAR_DATA *victim;
    DESCRIPTOR_DATA *d;
    struct tm t;
    int count;
    int i, n;
    int yr, mo, dy, hr, mn, sc;
    int found_online;
    bool absent = false;
    char snap_uid[24] = "";
    char undo_name[MAX_INPUT_LENGTH] = "";
    char op[48];
    int replace_status;
    int namelen;
    int page = 1;
    bool copy_failed;
    char arg5[MAX_INPUT_LENGTH];

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    argument = one_argument( argument, arg3 );
    argument = one_argument( argument, arg4 );
    one_argument( argument, arg5 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax: prestore <player>\n\r", ch );
        send_to_char( "        prestore <player> <number|stamp>\n\r", ch );
        send_to_char( "        prestore <player> <number|stamp> stash\n\r", ch );
        return;
    }

    if ( !prestore_name_ok( arg1 ) )
    {
        send_to_char( "That is not a player's name.\n\r", ch );
        return;
    }
    toc_strlcpy( capname, capitalize( arg1 ), sizeof(capname) );
    player_unarchive( capname );       /* a restore rewrites the file */
    snprintf( vdir, sizeof(vdir), "%s%s", PLAYER_VER_DIR, capname );

    /* Corpses are kept apart from the snapshots (corpses.c). */
    if ( !str_cmp( arg2, "corpses" ) )
    {
        corpse_registry_list( ch, capname );
        return;
    }
    if ( !str_cmp( arg2, "corpse" ) )
    {
        if ( arg3[0] == '\0' )
        {
            send_to_char( "Syntax: prestore <player> corpse <id> [show|gear] [force]\n\r", ch );
            return;
        }
        prestore_corpse( ch, capname, arg3, arg4,
                         !str_cmp( arg4, "force" ) || !str_cmp( arg5, "force" ) );
        return;
    }

    /* Every snapshot, newest first: the names sort by their stamps. */
    namelen = (int) strlen( capname );
    count = snapshot_list_sorted( capname, &prestore_versions );
    prestore_version_count = count;
    versions = prestore_versions;
    if ( count == 0 )
    {
        snprintf( buf, sizeof(buf), "No versions on record for %s.\n\r", capname );
        send_to_char( buf, ch );
        return;
    }

    /* A word in place of a number or stamp chooses what the list shows. */
    if ( !str_cmp( arg2, "all" ) )
        show_all = true;
    else if ( !str_prefix( "death", arg2 ) && arg2[0] != '\0' )
        filter = "death";
    else if ( !str_prefix( "remort", arg2 ) && arg2[0] != '\0' )
        filter = "remort";
    else if ( !str_prefix( "level", arg2 ) && arg2[0] != '\0' )
        filter = "level";
    else if ( !str_prefix( "quest", arg2 ) && arg2[0] != '\0' )
        filter = "quest";
    else if ( !str_prefix( "milestone", arg2 ) && arg2[0] != '\0' )
        filter = "*";
    else if ( !str_prefix( "restores", arg2 ) && arg2[0] != '\0' )
        filter = "restore";
    if ( filter != NULL || show_all )
    {
        arg2[0] = '\0';
        if ( is_number( arg3 ) )
        {
            if ( !parse_int( arg3, INT_MIN, INT_MAX, &page ) )
            {
                send_to_char( "That is not a valid page number.\n\r", ch );
                return;
            }
            page = UMAX( 1, page );
        }
    }

    if ( arg2[0] == '\0' || !str_cmp( arg2, "list" ) )
    {
        /* LIST mode: show numbered versions with human-readable dates + level */
        char fpath[MAX_STRING_LENGTH];
        char linebuf[128];
        FILE *fv;
        int  snap_level;

        static char out[( PRESTORE_PAGE + 8 ) * 192];
        int shown = 0, matched = 0, skip;
        int limit = ( show_all || filter != NULL ) ? PRESTORE_PAGE : PRESTORE_LIST_DEFAULT;

        skip = ( page - 1 ) * limit;
        snprintf( out, sizeof(out),
                  "Version history for %s (%d snapshot%s)%s%s%s:\n\r",
                  capname, count, count == 1 ? "" : "s",
                  filter != NULL ? ", showing " : "",
                  filter == NULL ? "" : !strcmp( filter, "*" ) ? "milestones" : filter,
                  filter != NULL && strcmp( filter, "*" ) ? "s" : "" );

        for ( i = 0; i < count; i++ )
        {
            const char *kind = NULL;
            size_t stamp_len = 15;

            snapshot_name_parse( versions[i], capname, &stamp_len, &kind );
            if ( !prestore_kind_matches( filter, kind ) )
                continue;
            if ( matched++ < skip || shown >= limit )
                continue;
            shown++;
            ts = versions[i] + namelen + 1;  /* skip "<Name>." */
            if ( sscanf( ts, "%4d%2d%2d_%2d%2d%2d",
                         &yr, &mo, &dy, &hr, &mn, &sc ) == 6 )
            {
                memset( &t, 0, sizeof(t) );
                t.tm_year = yr - 1900;
                t.tm_mon  = mo - 1;
                t.tm_mday = dy;
                t.tm_hour = hr;
                t.tm_min  = mn;
                t.tm_sec  = sc;
                t.tm_isdst = -1;
                {
                    /* How long ago first -- what staff want to know -- and
                       then the time itself, its zone named, since the
                       server keeps UTC and the staff do not (owner,
                       2026-10-23). */
                    time_t then = mktime( &t );
                    char when[48];

                    prestore_age( then, datebuf, sizeof(datebuf) );
                    strftime( when, sizeof(when), "%b %d %H:%M %Z", &t );
                    toc_strlcat( datebuf, "  ", sizeof(datebuf) );
                    toc_strlcat( datebuf, when, sizeof(datebuf) );
                }
            }
            else
            {
                toc_strlcpy( datebuf, ts, sizeof(datebuf) );
            }

            /* Scan this snapshot file for "Levl <n>" */
            snap_level = 0;
            snprintf( fpath, sizeof(fpath), "%s%s/%s",
                      PLAYER_VER_DIR, capname, versions[i] );
            fv = fopen( fpath, "rb" );
            if ( fv != NULL )
            {
                while ( fgets( linebuf, (int)sizeof(linebuf), fv ) != NULL )
                {
                    if ( strncmp( linebuf, "Levl ", 5 ) == 0 )
                    {
                        sscanf( linebuf + 5, "%d", &snap_level );
                        break;
                    }
                }
                fclose( fv );
            }

            {
                const char *label = prestore_kind_label( kind );

                /* The stamp is the stable name: every save adds a
                   snapshot at the top and moves the numbers down. */
                if ( snap_level > 0 )
                    snprintf( buf, sizeof(buf), "  [%2d] %s  (level %d)%s  stamp %.*s\n\r",
                              i + 1, datebuf, snap_level, label, (int) stamp_len, ts );
                else
                    snprintf( buf, sizeof(buf), "  [%2d] %s%s  stamp %.*s\n\r",
                              i + 1, datebuf, label, (int) stamp_len, ts );
            }
            toc_strlcat( out, buf, sizeof(out) );
        }
        if ( filter == NULL && !show_all )
        {
            if ( shown < count )
            {
                snprintf( buf, sizeof(buf), "...and %d older.  PRESTORE %s ALL lists every "
                          "one; DEATHS, REMORTS, LEVELS, QUESTS, RESTORES or MILESTONES list "
                          "one kind; CORPSES lists their corpses.\n\r", count - shown, capname );
                toc_strlcat( out, buf, sizeof(out) );
            }
        }
        else
        {
            int pages = UMAX( 1, ( matched + limit - 1 ) / limit );

            snprintf( buf, sizeof(buf), "Page %d of %d (%d in all)%s\n\r", UMIN( page, pages ),
                      pages, matched, page < pages ? "; add the next page's number for more."
                                                   : "." );
            toc_strlcat( out, buf, sizeof(out) );
        }
        toc_strlcat( out, "Restore with 'prestore <player> <stamp>' (the whole character), "
                     "adding STASH or GEAR for only that, or SHOW to see what it holds.\n\r",
                     sizeof(out) );
        page_to_char( out, ch );
    }
    else
    {
        /* RESTORE mode: by list number, or by the stamp the list shows.
           The numbers move every time a save adds a snapshot at the top,
           so a number typed a minute after listing can name the wrong
           file; the stamp cannot. A prefix of it will do if it is
           unique -- 20261010_1626 names a minute. */
        n = 0;
        if ( strlen( arg2 ) >= 8 )
        {
            /* Eight or more characters is a stamp, digits only or not:
               a list number is never that long, and the date half of a
               stamp (20261010) has no underscore to tell it apart. */
            int matches = 0;
            int exact = 0;

            for ( i = 0; i < count; i++ )
            {
                if ( !str_prefix( arg2, versions[i] + namelen + 1 ) )
                {
                    n = i + 1;
                    matches++;
                    /* The whole name typed -- "20261010_162657.death", or
                       the bare stamp of an untagged copy -- beats a copy
                       taken the same second with a tag on it. */
                    if ( !str_cmp( arg2, versions[i] + namelen + 1 ) )
                        exact = i + 1;
                }
            }
            if ( matches > 1 && exact > 0 )
            {
                n = exact;
                matches = 1;
            }
            if ( matches > 1 )
            {
                snprintf( buf, sizeof(buf),
                          "%s names %d of %s's snapshots; give more of the stamp.\n\r",
                          arg2, matches, capname );
                send_to_char( buf, ch );
                return;
            }
        }
        else if ( is_number( arg2 ) && !parse_int( arg2, 1, INT_MAX, &n ) )
            n = 0;      /* refused just below */
        if ( n < 1 || n > count )
        {
            snprintf( buf, sizeof(buf),
                      "Invalid snapshot. Choose 1-%d or a stamp (use 'prestore %s' to list).\n\r",
                      count, capname );
            send_to_char( buf, ch );
            return;
        }

        snprintf( srcpath, sizeof(srcpath), "%s%s/%s",
                  PLAYER_VER_DIR, capname, versions[n - 1] );
        /* Every save and copy below rotates the snapshots; none may take
           this one. do_prestore unpins it on every way out. */
        player_snapshot_pin( versions[n - 1] );

        /* Only the stash, onto the character as they are now -- and,
           as for the whole file, never from a snapshot that is not whole:
           the STASH form skipped this check, and a copy cut inside a
           number took the game down (audit, 2026-10-22). */
        if ( !str_cmp( arg3, "stash" ) )
        {
            if ( !prestore_snapshot_complete( srcpath ) )
            {
                send_to_char( "That snapshot is incomplete (no #END); nothing was restored.\n\r", ch );
                return;
            }
            prestore_stash( ch, capname, srcpath, versions[n - 1] );
            return;
        }
        if ( !str_cmp( arg3, "show" ) )
        {
            if ( !prestore_snapshot_complete( srcpath ) )
            {
                send_to_char( "That snapshot is incomplete (no #END).\n\r", ch );
                return;
            }
            prestore_show( ch, capname, srcpath, versions[n - 1] );
            return;
        }
        if ( !str_cmp( arg3, "gear" ) )
        {
            if ( arg4[0] != '\0' && str_cmp( arg4, "force" ) )
            {
                send_to_char( "Syntax: prestore <player> <number|stamp> gear [force]\n\r", ch );
                return;
            }
            if ( !prestore_snapshot_complete( srcpath ) )
            {
                send_to_char( "That snapshot is incomplete (no #END); nothing was restored.\n\r", ch );
                return;
            }
            prestore_gear( ch, capname, srcpath, versions[n - 1], arg4[0] != '\0' );
            return;
        }
        if ( arg3[0] != '\0' )
        {
            send_to_char( "After the stamp, the only thing to restore on its own is STASH or "
                          "GEAR; SHOW lists what it holds.\n\r", ch );
            return;
        }

        snprintf( dstpath, sizeof(dstpath), "%s%s",
                  PLAYER_DIR, capname );
        snprintf( tmppath, sizeof(tmppath), "%s.restore.tmp", dstpath );

        /* Nothing is disturbed for a snapshot that is not whole. */
        if ( !prestore_snapshot_complete( srcpath ) )
        {
            send_to_char( "That snapshot is incomplete (no #END); the live file is unchanged.\n\r", ch );
            return;
        }

        /*
         * A deleted character has no file, and the copy that undoes a
         * restore is a copy of the file -- so none could be taken and a
         * deletion could never be undone (review, 2026-10-26). Absence is
         * a state of its own, but only when proved: stat says ENOENT. Any
         * other failure, or a file that is there and cannot be read, is
         * refused exactly as before -- never taken for "deleted".
         */
        {
            struct stat st;

            absent = false;
            if ( stat( dstpath, &st ) != 0 )
            {
                if ( errno != ENOENT )
                {
                    snprintf( buf, sizeof(buf), "Nothing was changed: whether %s has a file "
                              "cannot be told (%s).\n\r", capname, strerror( errno ) );
                    send_to_char( buf, ch );
                    return;
                }
                absent = true;
            }
            else if ( access( dstpath, R_OK ) != 0 )
            {
                send_to_char( "Nothing was changed: their file is there but cannot be "
                              "read, so it could not be kept to undo this.\n\r", ch );
                return;
            }
        }
        if ( absent )
        {
            char snapname[MAX_INPUT_LENGTH];
            int snaptrust, mine = get_trust( ch );
            bool logging_in = false;
            const char *current_uid;

            if ( player_in_game( capname, &logging_in ) != NULL )
            {
                send_to_char( "Somebody holds that name in the game now, with no file; "
                              "nothing was changed.\n\r", ch );
                return;
            }
            if ( !prestore_snapshot_identity( srcpath, snapname, sizeof(snapname), &snaptrust )
            ||   str_cmp( snapname, capname ) )
            {
                send_to_char( "That snapshot is not of a character by that name; nothing "
                              "was changed.\n\r", ch );
                return;
            }
            /* rank_protects' rule, from what the snapshot says it is. */
            if ( ( !str_cmp( capname, "Killuminati" ) && !is_creator_founder( ch ) )
            ||   ( mine >= MAX_LEVEL ? snaptrust > mine : snaptrust >= mine ) )
            {
                send_to_char( "You failed.\n\r", ch );
                return;
            }
            /* The same character, or none: the name may have been taken
               since by somebody else, whose uid then holds it. */
            recovery_snapshot_uid( versions[n - 1], snap_uid, sizeof(snap_uid) );
            current_uid = recovery_uid( capname );
            if ( current_uid[0] != '\0'
            &&   ( snap_uid[0] == '\0' || strcmp( current_uid, snap_uid ) ) )
            {
                snprintf( buf, sizeof(buf), "Nothing was changed: the name %s belongs to "
                          "%s now, and that snapshot %s.\n\r", capname, current_uid,
                          snap_uid[0] != '\0' ? "is of another character"
                                              : "cannot be shown to be the same one" );
                send_to_char( buf, ch );
                return;
            }
        }

        /*
         * Who they are, whether anyone can see them or not. This asked
         * get_char_world, which goes by sight: a wizinvis or melded target,
         * or one at the password prompt, read as offline, so no rank check
         * ran, and the copy still in the game saved over the restore
         * (audit, 2026-10-21). An offline target is rank-checked from a
         * loaded copy, as the STASH form always was.
         */
        found_online = 0;
        victim = NULL;
        if ( !absent )
        {
            bool logging_in = false;

            victim = player_in_game( capname, &logging_in );
            if ( victim != NULL && logging_in )
            {
                send_to_char( "They are logging in; try again in a moment.\n\r", ch );
                return;
            }
            if ( victim == NULL )
            {
                DESCRIPTOR_DATA offline_desc;
                CHAR_DATA *loaded = offline_player_load( &offline_desc, capname, NULL );

                if ( loaded != NULL )
                {
                    bool refused = rank_protects( ch, loaded );

                    extract_char( loaded, true );
                    if ( refused )
                    {
                        send_to_char( "You failed.\n\r", ch );
                        return;
                    }
                }
            }
        }
        if ( victim != NULL )
        {
            if ( victim == ch )
            {
                send_to_char( "You cannot prestore yourself.\n\r", ch );
                return;
            }

            if ( rank_protects( ch, victim ) )
            {
                send_to_char( "You failed.\n\r", ch );
                return;
            }
            found_online = 1;
            /* Their state now, on the disk, before anything else -- or
               nothing is done: the copy below would be of an older file
               (independent review, 2026-10-23). */
            if ( !save_char_obj( victim ) )
            {
                send_to_char( "Nothing was changed: their current state could not be saved "
                              "(or not confirmed on the disk), so it could not be kept to "
                              "undo this.  See the log.\n\r", ch );
                return;
            }
        }

        /* The copy that undoes this, published, read back and on the disk
           -- or nothing is done. The restore used to go on with "(the copy
           failed)" in its receipt (independent review, 2026-10-23). */
        if ( absent )
            /* Nothing to copy: what undoes it is the absence, recorded in
               the receipt -- delete the file and they are gone again. */
            toc_strlcpy( undo_name, "no file (it was absent: delete it to undo)",
                         sizeof(undo_name) );
        else
        {
            SNAPSHOT_RESULT pre;

            if ( !player_snapshot_tagged( capname, "prestore", &pre ) )
            {
                send_to_char( "Nothing was changed: the copy of them as they are, which "
                              "would undo this, could not be taken or confirmed on the "
                              "disk.  See the log.\n\r", ch );
                return;
            }
            toc_strlcpy( undo_name, pre.name, sizeof(undo_name) );
        }

        /*
         * What a rollback of their play must not roll back, taken from
         * their file as it is now: the password, the trust and creator
         * rank (review, 2026-10-23: a copy from before CREATOR OFF handed
         * the rank back), the login fixes and restore marks already done,
         * and the one-time claims -- Hyrule's secrets and the black
         * market's purchases -- so nothing is paid twice.
         */
        {
            /* And the jail sentence (review, 2026-11-13): only staff
               release or a term's expiry ends one, so a restore keeps the
               sentence as it stands now -- Jw_Timer and JailInfo from the
               current file, PLR_JAILED in Act and the restrictions the
               sentence imposed in Comm (prestore_jail_bits) -- neither
               ending one nor bringing an old one back. */
            static const char *const keep_keys[] =
                { "Pass ", "Tru ", "Creator ", "Fixes ", "HyruleSecrets ", "BlackMarket ",
                  "Jw_Timer ", "JailInfo ", NULL };
            /* Whole lines, however long: a Fixes list past 4096 bytes was
               split by fgets, its first piece kept and the rest written
               after the inserted '~' as garbage keys (review, 2026-10-27). */
            char *kept[12];
            int nkept = 0, k;
            bool have_current = false, have_fixes = false;
            FILE *fcur = fopen( dstpath, "rb" );
            char *line;
            PRESTORE_JAIL cur_jail, snap_jail;

            snprintf( op, sizeof(op), "full:%ld", recovery_sequence() + 1 );
            if ( fcur == NULL && !absent )
            {
                send_to_char( "Nothing was changed: their file could not be read.\n\r", ch );
                return;
            }
            if ( fcur != NULL )
            {
                have_current = true;
                while ( nkept < 12 && ( line = read_whole_line( fcur ) ) != NULL )
                {
                    if ( !strcmp( line, "End\n" ) || !strcmp( line, "End\r\n" ) )
                    {
                        free( line );
                        break;
                    }
                    for ( k = 0; keep_keys[k] != NULL; k++ )
                        if ( !strncmp( line, keep_keys[k], strlen( keep_keys[k] ) ) )
                        {
                            /* The restore's own mark rides on the fixes. */
                            if ( !strncmp( line, "Fixes ", 6 ) )
                            {
                                char *tilde = strrchr( line, '~' );
                                size_t need = strlen( line ) + strlen( op ) + 16;

                                if ( tilde != NULL )
                                    *tilde = '\0';
                                if ( ( kept[nkept] = malloc( need ) ) != NULL )
                                    snprintf( kept[nkept], need, "%s%srestore:%s~\n",
                                              line, line[6] != '\0' ? " " : "", op );
                                have_fixes = true;
                            }
                            else
                                kept[nkept] = strdup( line );
                            if ( kept[nkept] != NULL )
                                nkept++;
                            break;
                        }
                    free( line );
                }
                fclose( fcur );
            }
            if ( !have_fixes && nkept < 12 )
            {
                size_t need = strlen( op ) + 24;

                if ( ( kept[nkept] = malloc( need ) ) != NULL )
                    snprintf( kept[nkept++], need, "Fixes restore:%s~\n", op );
            }

            prestore_jail_scan( have_current ? dstpath : NULL, &cur_jail );
            prestore_jail_scan( srcpath, &snap_jail );
            fsrc = fopen( srcpath, "rb" );
            if ( fsrc == NULL )
            {
                bug( "do_prestore: cannot open source snapshot", 0 );
                send_to_char( "Error: cannot read snapshot file; nothing was changed.\n\r", ch );
                for ( k = 0; k < nkept; k++ )
                    free( kept[k] );
                return;
            }
            fdst = fopen( tmppath, "wb" );
            if ( fdst == NULL )
            {
                bug( "do_prestore: cannot open dest player file", 0 );
                send_to_char( "Error: cannot create temporary restore file; nothing was "
                              "changed.\n\r", ch );
                fclose( fsrc );
                for ( k = 0; k < nkept; k++ )
                    free( kept[k] );
                return;
            }

            copy_failed = false;
            {
                bool in_player = true;

                while ( ( line = read_whole_line( fsrc ) ) != NULL )
                {
                    bool skip = false;

                    if ( in_player )
                    {
                        /* The snapshot's own copies of what is kept go;
                           with no current file, only its creator rank
                           does, and its fixes gain the mark. */
                        for ( k = 0; keep_keys[k] != NULL; k++ )
                            if ( !strncmp( line, keep_keys[k], strlen( keep_keys[k] ) )
                            &&   ( have_current || !strcmp( keep_keys[k], "Creator " )
                                || !strcmp( keep_keys[k], "Fixes " ) ) )
                                skip = true;
                        if ( !strcmp( line, "End\n" ) || !strcmp( line, "End\r\n" ) )
                        {
                            in_player = false;
                            for ( k = 0; k < nkept; k++ )
                            {
                                if ( !have_current && strncmp( kept[k], "Fixes ", 6 ) )
                                    continue;
                                if ( fputs( kept[k], fdst ) == EOF )
                                    copy_failed = true;
                            }
                        }
                    }
                    if ( !skip && in_player && have_current
                    &&   prestore_jail_line( line, &cur_jail, &snap_jail, fdst ) )
                        skip = true;
                    if ( !skip && fputs( line, fdst ) == EOF )
                        copy_failed = true;
                    free( line );
                    if ( copy_failed )
                        break;
                }
            }
            for ( k = 0; k < nkept; k++ )
                free( kept[k] );
            if ( ferror(fsrc) )
                copy_failed = true;
            fclose( fsrc );
            /* On the disk before it is renamed over anything. */
            if ( !durable_close( fdst ) )
                copy_failed = true;
            if ( copy_failed )
            {
                remove( tmppath );
                bug( "do_prestore: snapshot copy failed", 0 );
                send_to_char( "Error: restore copy failed; nothing was changed.\n\r", ch );
                return;
            }
        }

        /* A pending receipt before the one irreversible step. */
        snprintf( cpbuf, sizeof(cpbuf), "from %s; undo with %s", versions[n - 1], undo_name );
        if ( !recovery_record( "prestore", "pending", capname, op, "full", ch->name, cpbuf ) )
        {
            remove( tmppath );
            send_to_char( "Nothing was changed: the recovery ledger could not be written.\n\r", ch );
            return;
        }

        if ( victim != NULL )
        {
            DESCRIPTOR_DATA *d_next;

            send_to_char(
                "An immortal is restoring your character to an earlier state.\n\r"
                "Please reconnect.\n\r", victim );
            /* Their own descriptor, or one switched into a mobile:
               close_socket puts a switched one back in its body. */
            for ( d = descriptor_list; d != NULL; d = d_next )
            {
                d_next = d->next;
                if ( d->character == victim || d->original == victim )
                    close_socket( d );
            }
            /* Extract the link-dead character so reconnection loads the
               restored file rather than reattaching to in-memory state. */
            extract_char( victim, TRUE );
        }

        if ( rename( tmppath, dstpath ) != 0 )
        {
            remove( tmppath );
            bug( "do_prestore: atomic replace failed", 0 );
            recovery_record( "prestore", "abandoned", capname, op, "full", ch->name,
                             "the file could not be replaced; nothing was changed" );
            send_to_char( "Error: restore replace failed; the live file is unchanged.\n\r", ch );
            return;
        }
        replace_status = durable_dir_sync( dstpath ) ? DURABLE_OK : DURABLE_UNCERTAIN;
        if ( replace_status == DURABLE_OK && recovery_fault( "crash-before-commit" ) )
            _exit( 3 );
        if ( replace_status != DURABLE_OK
        ||   !recovery_record( "prestore", "committed", capname, op, "full", ch->name, cpbuf ) )
            send_to_char( "The restore is in place, but not confirmed on the disk or not "
                          "recorded; the receipt is settled at their next login.\n\r", ch );

        /* Format the restored date for display and logging */
        ts = versions[n - 1] + namelen + 1;
        if ( sscanf( ts, "%4d%2d%2d_%2d%2d%2d",
                     &yr, &mo, &dy, &hr, &mn, &sc ) == 6 )
        {
            memset( &t, 0, sizeof(t) );
            t.tm_year = yr - 1900;
            t.tm_mon  = mo - 1;
            t.tm_mday = dy;
            t.tm_hour = hr;
            t.tm_min  = mn;
            t.tm_sec  = sc;
            t.tm_isdst = -1;
            {
                time_t then = mktime( &t );
                char when[48];
                char age[48];

                prestore_age( then, age, sizeof(age) );
                strftime( when, sizeof(when), "%b %d %H:%M:%S %Z", &t );
                /* prestore_age pads to a column; the sentence wants it bare. */
                {
                    size_t l = strlen( age );

                    while ( l > 0 && age[l - 1] == ' ' )
                        age[--l] = '\0';
                }
                snprintf( datebuf, sizeof(datebuf), "%s (%s)", when, age );
            }
        }
        else
        {
            toc_strlcpy( datebuf, ts, sizeof(datebuf) );
        }

        /* A deleted character back: their own uid back with them, or --
           a snapshot the ledger never recorded -- a new one at their next
           login, said plainly. */
        if ( absent )
        {
            if ( snap_uid[0] != '\0' )
            {
                if ( !recovery_reinstate_uid( capname, snap_uid, "restored after deletion" ) )
                    send_to_char( "Their uid could not be put back in the ledger; they "
                                  "are given a new one at their next login.\n\r", ch );
            }
            else
                send_to_char( "The ledger never recorded that snapshot, so which uid it "
                              "had is unknown: they are given a new one at their next "
                              "login.\n\r", ch );
        }

        /* Restored whole from a snapshot: a corpse left from before it
           must not be made again at the next boot (corpses.c). */
        corpse_registry_forget_player( capname );

        snprintf( cpbuf, sizeof(cpbuf),
                  "%s restored %s to: %s%s",
                  ch->name, capname, datebuf,
                  found_online ? " (was online, disconnected)" : "" );
        log_string( cpbuf );

        snprintf( buf, sizeof(buf),
                  "%s restored to: %s\n\r", capname, datebuf );
        send_to_char( buf, ch );
        if ( found_online )
            send_to_char( "Player was online and has been disconnected.\n\r", ch );
    }

    return;
}

void do_prestore( CHAR_DATA *ch, char *argument )
{
    prestore_command( ch, argument );
    player_snapshot_pin( NULL );
    snapshot_list_free( prestore_versions, prestore_version_count );
    prestore_versions = NULL;
    prestore_version_count = 0;
}


/*
 * PETRIFY: turn a player to stone, blocking all commands.
 */
void do_petrify( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    AFFECT_DATA af;
    int duration;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax: petrify <player> [duration]\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( IS_NPC(victim) )
    {
        send_to_char( "Not on NPCs.\n\r", ch );
        return;
    }

    if ( rank_protects( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    /* Toggle off if already petrified */
    if ( is_affected( victim, gsn_petrify ) )
    {
        affect_strip( victim, gsn_petrify );
        send_to_char( "The stone shatters -- you can move again!\n\r", victim );
        snprintf( buf, sizeof(buf), "Petrify removed from %s.\n\r", victim->name );
        send_to_char( buf, ch );
        return;
    }

    duration = 50;
    if ( arg2[0] != '\0' && !parse_int( arg2, INT_MIN, SHRT_MAX, &duration ) )
    {
        send_to_char( "Duration must be a number of ticks up to 32767.\n\r", ch );
        return;
    }
    if ( duration < 1 ) duration = 50;

    af.type      = gsn_petrify;
    af.level     = (sh_int)ch->level;
    af.duration  = (sh_int)duration;
    af.location  = APPLY_NONE;
    af.modifier  = 0;
    af.bitvector = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );

    act( "$n is turned to stone!", victim, NULL, NULL, TO_ROOM );
    send_to_char( "Your body hardens -- you have been turned to stone!\n\r", victim );
    snprintf( buf, sizeof(buf), "%s has been petrified for %d ticks.\n\r", victim->name, duration );
    send_to_char( buf, ch );
    save_char_obj( victim );
    return;
}


/*
 * EMPOWER: apply all major beneficial effects and boost stats.
 */
/* Helper: add a real-spell affect tagged "via empower" by using the actual
 * spell's gsn as the type.  The caller sets af.duration/af.level first. */
static void empower_add_spell( CHAR_DATA *victim, AFFECT_DATA *af,
                                const char *spell_name,
                                int location, int modifier,
                                int bitvector, int bitvector2 )
{
    sh_int sn = (sh_int)skill_lookup( spell_name );
    if ( sn < 0 ) sn = 0;   /* fallback: won't display prettily but won't crash */
    af->type      = sn;
    af->location  = (sh_int)location;
    af->modifier  = modifier;
    af->bitvector  = bitvector;
    af->bitvector2 = bitvector2;
    affect_to_char( victim, af );
}

/* Spells granted by empower -- used both for apply and for strip on toggle-off */
static const char * const empower_spells[] =
{
    "sanctuary",
    "haste",
    "fly",
    "pass door",
    "protection evil",
    "fire shield",
    "divine protection",
    "giant strength",
    NULL
};

/* EMPOWER's effects, without a word said. The staff command, Hermie and
   a crafted potion or scroll of empower all lay down exactly this. */
static void empower_apply( CHAR_DATA *victim, int level, int duration )
{
    AFFECT_DATA af;

    /* Sentinel affect -- type=gsn_empower, no bitvector, no location.
     * is_affected(gsn_empower) uses this for toggle detection.        */
    af.type       = gsn_empower;
    af.level      = (sh_int)level;
    af.duration   = (sh_int)duration;
    af.location   = APPLY_NONE;
    af.modifier   = 0;
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char( victim, &af );

    /* Granted spells -- each uses its real spell type so affect shows by name */
    af.level    = (sh_int)level;
    af.duration = (sh_int)duration;

    empower_add_spell( victim, &af, "sanctuary",       APPLY_NONE,    0,  AFF_SANCTUARY,     0 );
    empower_add_spell( victim, &af, "haste",           APPLY_DEX,     4,  AFF_HASTE,         0 );
    empower_add_spell( victim, &af, "fly",             APPLY_NONE,    0,  AFF_FLYING,        0 );
    empower_add_spell( victim, &af, "pass door",       APPLY_NONE,    0,  AFF_PASS_DOOR,     0 );
    empower_add_spell( victim, &af, "protection evil", APPLY_NONE,    0,  AFF_PROTECT,       0 );
    empower_add_spell( victim, &af, "fire shield",     APPLY_NONE,    0,  0,                 AFF2_FLAMING_HOT );
    empower_add_spell( victim, &af, "divine protection",APPLY_NONE,   0,  0,                 AFF2_DIVINE_PROT );
    empower_add_spell( victim, &af, "giant strength",  APPLY_STR,    15,  0,                 0 );

    /* Stat/combat boosts -- type=gsn_empower so they group cleanly */
    af.type       = gsn_empower;
    af.bitvector  = 0;
    af.bitvector2 = 0;

    af.location = APPLY_INT;     af.modifier = 15;   affect_to_char( victim, &af );
    af.location = APPLY_WIS;     af.modifier = 15;   affect_to_char( victim, &af );
    af.location = APPLY_DEX;     af.modifier = 11;   affect_to_char( victim, &af );
    af.location = APPLY_CON;     af.modifier = 15;   affect_to_char( victim, &af );
    af.location = APPLY_HITROLL; af.modifier = 20;   affect_to_char( victim, &af );
    af.location = APPLY_DAMROLL; af.modifier = 20;   affect_to_char( victim, &af );
    af.location = APPLY_AC;      af.modifier = -100; affect_to_char( victim, &af );
    /* Half again the experience while it lasts (owner, 2026-11-12: EMPOWER
       was always meant to speed levelling; it carries TITANIC's bonus now
       that Hermie no longer hands TITANIC out). gain_exp reads it through
       pcdata->exp_bonus, and toggling EMPOWER off strips it with the rest. */
    af.location = APPLY_EXP;     af.modifier = 50;   affect_to_char( victim, &af );

}

/* TITANIC's effects, without a word said: each pool made five times what
   it was -- a boost of four times, so the total is 5x, not 6x (owner,
   2026-11-12) -- capped at POOL_MAX, and every pool filled. Shared like
   empower_apply. The boosts given come back through the pointers. */
static void titanic_apply( CHAR_DATA *victim, int level, int duration,
                           int *hp_out, int *mana_out, int *move_out )
{
    AFFECT_DATA af;
    int hp_boost, mana_boost, move_boost;

    /* Five times in all: a boost of four times the current maximum, held so
       the pool plus its boost stays within POOL_MAX. */
    hp_boost   = pool_scale( victim->max_hit, TITANIC_MULTIPLE - 1, 1, POOL_MAX );
    mana_boost = pool_scale( victim->max_mana, TITANIC_MULTIPLE - 1, 1, POOL_MAX );
    move_boost = pool_scale( victim->max_move, TITANIC_MULTIPLE - 1, 1, POOL_MAX );
    if ( (long)victim->max_hit  + hp_boost   > POOL_MAX ) hp_boost   = POOL_MAX - victim->max_hit;
    if ( (long)victim->max_mana + mana_boost > POOL_MAX ) mana_boost = POOL_MAX - victim->max_mana;
    if ( (long)victim->max_move + move_boost > POOL_MAX ) move_boost = POOL_MAX - victim->max_move;
    if ( hp_boost   < 0 ) hp_boost   = 0;
    if ( mana_boost < 0 ) mana_boost = 0;
    if ( move_boost < 0 ) move_boost = 0;

    af.type     = gsn_titanic;
    af.level    = (sh_int)level;
    af.duration = (sh_int)duration;
    af.bitvector  = 0;
    af.bitvector2 = 0;

    af.location = APPLY_HIT;  af.modifier = hp_boost;
    affect_to_char( victim, &af );

    af.location = APPLY_MANA; af.modifier = mana_boost;
    affect_to_char( victim, &af );

    af.location = APPLY_MOVE; af.modifier = move_boost;
    affect_to_char( victim, &af );

    af.location = APPLY_EXP;  af.modifier = 50;
    affect_to_char( victim, &af );

    /* Heal to full immediately */
    victim->hit  = victim->max_hit;
    victim->mana = victim->max_mana;
    victim->move = victim->max_move;

    *hp_out   = hp_boost;
    *mana_out = mana_boost;
    *move_out = move_boost;
}

/* Set while Hermie hands out EMPOWER or TITANIC (spellup_grant), which she
   does as the player on themselves: the staff notice then names her, not
   "Alaric empowered Alaric" as though a mortal had run a staff command. */
static const char *buff_giver = NULL;

void do_empower( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    int duration;
    int i;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax: empower <player> [duration | perm | toggle]\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( victim_outranks( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    /* Toggle off if already empowered (sentinel is gsn_empower) */
    if ( is_affected( victim, gsn_empower ) )
    {
        /* Strip sentinel + stat/combat boosts */
        affect_strip( victim, gsn_empower );
        /* Strip each granted spell */
        for ( i = 0; empower_spells[i] != NULL; i++ )
        {
            sh_int sn = (sh_int)skill_lookup( empower_spells[i] );
            if ( sn >= 0 ) affect_strip( victim, sn );
        }
        act( "The divine empowerment fades from $n.", victim, NULL, NULL, TO_ROOM );
        send_to_char( "The divine empowerment fades away.\n\r", victim );
        snprintf( buf, sizeof(buf), "Empowerment removed from %s.\n\r", victim->name );
        send_to_char( buf, ch );
        return;
    }

    if ( arg2[0] == '\0' || !str_prefix( arg2, "toggle" )
    ||   !str_prefix( arg2, "perm" ) )
        duration = -1;
    else if ( !parse_int( arg2, INT_MIN, SHRT_MAX, &duration ) )
    {
        send_to_char( "Duration must be a number of ticks up to 32767, or perm.\n\r", ch );
        return;
    }
    else if ( duration < 1 )
        duration = 100;

    empower_apply( victim, ch->level, duration );

    act( "$n is surrounded by a blazing divine aura!", victim, NULL, NULL, TO_ROOM );
    send_to_char( "You are filled with divine power -- all buffs applied, and 50% more experience!\n\r", victim );
    {
        char note[MAX_STRING_LENGTH];

        if ( buff_giver != NULL )
            snprintf( note, sizeof(note), "%s empowered %s through BUFF (temporary).",
                buff_giver, victim->name );
        else
            snprintf( note, sizeof(note), "%s empowered %s (%s).",
                ch->name, victim->name,
                duration == -1 ? "permanent" : "temporary" );
        wizinfo( note, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
    }
    if ( duration == -1 )
        snprintf( buf, sizeof(buf), "%s has been permanently empowered.\n\r", victim->name );
    else
        snprintf( buf, sizeof(buf), "%s has been empowered for %d ticks.\n\r", victim->name, duration );
    send_to_char( buf, ch );
    return;
}


/*
 * TITANIC: each of HP, mana and movement made five times what it was.
 */
void do_titanic( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    int duration;
    int hp_boost, mana_boost, move_boost;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax: titanic <player> [duration | perm | toggle]\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg1 ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( victim_outranks( ch, victim ) )
    {
        send_to_char( "You failed.\n\r", ch );
        return;
    }

    /* Toggle off if already colossus */
    if ( is_affected( victim, gsn_titanic ) )
    {
        affect_strip( victim, gsn_titanic );
        if ( victim->hit   > victim->max_hit  ) victim->hit   = victim->max_hit;
        if ( victim->mana  > victim->max_mana ) victim->mana  = victim->max_mana;
        if ( victim->move  > victim->max_move ) victim->move  = victim->max_move;
        act( "$n shrinks back to mortal proportions.", victim, NULL, NULL, TO_ROOM );
        send_to_char( "Your titanic stature fades away.\n\r", victim );
        snprintf( buf, sizeof(buf), "Titanic removed from %s.\n\r", victim->name );
        send_to_char( buf, ch );
        return;
    }

    if ( arg2[0] == '\0' || !str_prefix( arg2, "toggle" )
    ||   !str_prefix( arg2, "perm" ) )
        duration = -1;
    else if ( !parse_int( arg2, INT_MIN, SHRT_MAX, &duration ) )
    {
        send_to_char( "Duration must be a number of ticks up to 32767, or perm.\n\r", ch );
        return;
    }
    else if ( duration < 1 )
        duration = 100;

    titanic_apply( victim, ch->level, duration,
                   &hp_boost, &mana_boost, &move_boost );

    {
        char note[MAX_STRING_LENGTH];

        if ( buff_giver != NULL )
            snprintf( note, sizeof(note), "%s made %s titanic through BUFF (temporary).",
                buff_giver, victim->name );
        else
            snprintf( note, sizeof(note), "%s made %s titanic (%s).",
                ch->name, victim->name,
                duration == -1 ? "permanent" : "temporary" );
        wizinfo( note, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
    }
    act( "$n grows to titanic proportions!", victim, NULL, NULL, TO_ROOM );
    send_to_char( "Your body surges with titanic power -- HP, mana, and move five times over, and you gain 50% bonus experience!\n\r", victim );
    if ( duration == -1 )
        snprintf( buf, sizeof(buf), "%s made titanic permanently (+%d HP, +%d mana, +%d move, +50%% exp).\n\r",
                  victim->name, hp_boost, mana_boost, move_boost );
    else
        snprintf( buf, sizeof(buf), "%s made titanic for %d ticks (+%d HP, +%d mana, +%d move, +50%% exp).\n\r",
                  victim->name, duration, hp_boost, mana_boost, move_boost );
    send_to_char( buf, ch );
    return;
}


/*
 * The two bundles as spells, for the potions CONCOCT makes and the scrolls
 * SCRIBE writes (2026-10-25). No class learns either -- the skill rows sit
 * at level 72, like the monster wards -- so nobody casts them; they reach
 * a player only from an object, at the crafter's level. They last half
 * that level in ticks, never longer than Hermie's free ones, and never
 * strip what is already there, as the staff commands' toggle would.
 */
static int crafted_bundle_duration( int level )
{
    return URANGE( 5, level / 2, SPELLUP_DURATION );
}

void spell_empower( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    char note[MAX_STRING_LENGTH];

    UNUSED_PARAM( sn );
    if ( victim == NULL )
        victim = ch;
    if ( IS_NPC(victim) )
    {
        act( "The power slides off $N; it is meant for an adventurer.",
            ch, NULL, victim, TO_CHAR );
        return;
    }
    if ( is_affected( victim, gsn_empower ) )
    {
        if ( victim == ch )
            send_to_char( "You are already carrying all the power you can hold.\n\r", ch );
        else
            act( "$N is already empowered.", ch, NULL, victim, TO_CHAR );
        return;
    }

    empower_apply( victim, level, crafted_bundle_duration( level ) );
    act( "$n is surrounded by a blazing divine aura!", victim, NULL, NULL, TO_ROOM );
    send_to_char( "You are filled with divine power -- every ward and blessing at once!\n\r", victim );
    snprintf( note, sizeof(note), "%s empowered %s with a crafted bundle (level %d).",
        ch->name, victim->name, level );
    wizinfo( note, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
}

void spell_titanic( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *victim = (CHAR_DATA *) vo;
    char note[MAX_STRING_LENGTH];
    int hp_boost, mana_boost, move_boost;

    UNUSED_PARAM( sn );
    if ( victim == NULL )
        victim = ch;
    if ( IS_NPC(victim) )
    {
        act( "The power slides off $N; it is meant for an adventurer.",
            ch, NULL, victim, TO_CHAR );
        return;
    }
    if ( is_affected( victim, gsn_titanic ) )
    {
        if ( victim == ch )
            send_to_char( "You are quite large enough already.\n\r", ch );
        else
            act( "$N is titanic already.", ch, NULL, victim, TO_CHAR );
        return;
    }

    titanic_apply( victim, level, crafted_bundle_duration( level ),
                   &hp_boost, &mana_boost, &move_boost );
    act( "$n grows to titanic proportions!", victim, NULL, NULL, TO_ROOM );
    send_to_char( "Your body surges with titanic power -- hit points, mana and movement multiplied, and 50% more experience!\n\r", victim );
    snprintf( note, sizeof(note), "%s made %s titanic with a crafted bundle (level %d).",
        ch->name, victim->name, level );
    wizinfo( note, staff_notice_level_pair( ch, victim, LEVEL_IMMORTAL ) );
}


extern ROOM_INDEX_DATA *room_index_hash[MAX_KEY_HASH];

/* For the spell_null guard below: some skill_table rows are placeholders. */
DECLARE_SPELL_FUN( spell_null );

/*
 * ------------------------------------------------------------------------
 * Hermie -- Herbie's girlfriend, and a standing spellup desk.
 *
 * Herbie glides in, heals, and leaves.  Hermie stays: `spellup' plants her
 * in the room and she buffs whoever talks to her, one spell at a time, from
 * a menu she reads out on request.  She keeps standing there until an
 * immortal purges her -- either with the ordinary `purge', which is why she
 * deliberately does not carry ACT_NOPURGE, or with `spellpurge', which
 * clears every copy of her in the world at once.
 *
 * Everything she hands out is pinned to SPELLUP_DURATION ticks.  The spell
 * functions set their own duration from the caster's level, so we cast
 * first and rewrite the duration afterwards; that keeps the magnitudes she
 * grants (giant strength scales with level, for instance) while making the
 * timing uniform, which is the whole point of her.
 * ------------------------------------------------------------------------
 */

#define SPELLUP_SPELL       0
#define SPELLUP_EMPOWER     1
/* 2 was SPELLUP_TITANIC, retired 2026-11-12 */
#define SPELLUP_RESTORE     3   /* fill a pool rather than cast at it */
#define SPELLUP_UNCURSE_MAX 30  /* remove curse castings for one ask   */

/* Which pool SPELLUP_RESTORE fills. */
#define SPELLUP_POOL_HIT    1
#define SPELLUP_POOL_MANA   2
#define SPELLUP_POOL_MOVE   4
#define SPELLUP_POOL_ALL    (SPELLUP_POOL_HIT|SPELLUP_POOL_MANA|SPELLUP_POOL_MOVE)

struct spellup_entry
{
    const char *keyword;    /* one word a player can say                  */
    const char *spell;      /* skill_table name; NULL for the two bundles */
    const char *label;      /* how it reads on her menu                   */
    int         kind;
    int         pool;       /* SPELLUP_POOL_* for SPELLUP_RESTORE          */
};

/* Named handfuls, so nobody has to ask for nine things one at a time. */
struct spellup_group
{
    const char *keyword;
    const char *label;
    const char *members;    /* space-separated entry keywords */
};

static const struct spellup_group spellup_groups[] =
{
    { "defense", "every ward she has",
      "armor shield stoneskin sanctuary protection divine globe"
      " fireshield frostshield" },
    { "detects", "every detection",
      "detectinvis detecthidden detectmagic detectgood detectevil"
      " infravision" },
    { "travel",  "getting about",
      "fly passdoor haste" },
    { "cures",   "everything ailing you",
      "cureblind curedisease curepoison curenightmare uncurse" },
    { "restore", "hit points, mana and movement",
      "heal mana refresh" },
    { "combat",  "before a fight",
      "giant frenzy haste stoneskin sanctuary" },
    { NULL, NULL, NULL }
};

/* Every beneficial spell she offers, including each one that `empower'
 * bundles together, so a player can take just the piece they want. */
static const struct spellup_entry spellup_table[] =
{
    { "armor",      "armor",             "armor",             SPELLUP_SPELL, 0 },
    { "bless",      "bless",             "bless",             SPELLUP_SPELL, 0 },
    { "shield",     "shield",            "shield",            SPELLUP_SPELL, 0 },
    { "stoneskin",  "stone skin",        "stone skin",        SPELLUP_SPELL, 0 },
    { "sanctuary",  "sanctuary",         "sanctuary",         SPELLUP_SPELL, 0 },
    { "haste",      "haste",             "haste",             SPELLUP_SPELL, 0 },
    { "fly",        "fly",               "fly",               SPELLUP_SPELL, 0 },
    { "passdoor",   "pass door",         "pass door",         SPELLUP_SPELL, 0 },
    { "protection", "protection evil",   "protection evil",   SPELLUP_SPELL, 0 },
    { "fireshield", "fire shield",       "fire shield",       SPELLUP_SPELL, 0 },
    { "frostshield","frost shield",      "frost shield",      SPELLUP_SPELL, 0 },
    { "divine",     "divine protection", "divine protection", SPELLUP_SPELL, 0 },
    { "giant",      "giant strength",    "giant strength",    SPELLUP_SPELL, 0 },
    { "frenzy",     "frenzy",            "frenzy",            SPELLUP_SPELL, 0 },
    { "globe",      "major globe",       "major globe",       SPELLUP_SPELL, 0 },
    { "infravision","infravision",       "infravision",       SPELLUP_SPELL, 0 },
    { "detectinvis","detect invis",      "detect invis",      SPELLUP_SPELL, 0 },
    { "detecthidden","detect hidden",    "detect hidden",     SPELLUP_SPELL, 0 },
    { "detectmagic","detect magic",      "detect magic",      SPELLUP_SPELL, 0 },
    { "detectgood", "detect good",       "detect good",       SPELLUP_SPELL, 0 },
    { "detectevil", "detect evil",       "detect evil",       SPELLUP_SPELL, 0 },
    /* Filled rather than cast at. The spells behind these hand out a
     * slice -- which is why a player topping up said "22" nine times in
     * three seconds. She is a free service standing in the temple; she
     * can simply fill the pool. */
    { "refresh",    NULL,                "refresh (full)",    SPELLUP_RESTORE,
      SPELLUP_POOL_MOVE },
    { "heal",       NULL,                "heal (full)",       SPELLUP_RESTORE,
      SPELLUP_POOL_HIT  },
    { "mana",       NULL,                "restore mana (full)", SPELLUP_RESTORE,
      SPELLUP_POOL_MANA },
    { "vitals",     NULL,                "all three pools",   SPELLUP_RESTORE,
      SPELLUP_POOL_ALL  },

    { "cureblind",  "cure blindness",    "cure blindness",    SPELLUP_SPELL, 0 },
    { "curedisease","cure disease",      "cure disease",      SPELLUP_SPELL, 0 },
    { "curepoison", "cure poison",       "cure poison",       SPELLUP_SPELL, 0 },
    { "curenightmare","cure nightmare",  "cure nightmare",    SPELLUP_SPELL, 0 },
    { "uncurse",    "remove curse",      "remove curse",      SPELLUP_SPELL, 0 },
    { "invis",      "invis",             "invisibility",      SPELLUP_SPELL, 0 },
    { "gloves",     "power gloves",      "power gloves",      SPELLUP_SPELL, 0 },
    { "shroud",     "shroud",            "shroud",            SPELLUP_SPELL, 0 },
    { "align",      "know alignment",    "know alignment",    SPELLUP_SPELL, 0 },

    { "empower",    NULL,                "empower (bundle)",  SPELLUP_EMPOWER, 0 },
    /* TITANIC is staff's and crafted bundles' only (owner, 2026-11-12):
       Hermie no longer offers it; EMPOWER carries its experience bonus. */
    { NULL,         NULL,                NULL,                0,               0 }
};

static int spellup_count( void )
{
    int count = 0;
    while ( spellup_table[count].keyword != NULL )
        count++;
    return count;
}

/* Find Hermie in a room, if she is standing in it. */
static CHAR_DATA *spellup_mob_in_room( ROOM_INDEX_DATA *room )
{
    CHAR_DATA *mob;

    if ( room == NULL )
        return NULL;

    for ( mob = room->people; mob != NULL; mob = mob->next_in_room )
    {
        if ( IS_NPC(mob) && mob->pIndexData != NULL
          && mob->pIndexData->vnum == MOB_VNUM_SPELLUP )
            return mob;
    }

    return NULL;
}

/*
 * Pin a freshly cast affect to the flat duration.
 *
 * Safe to apply bluntly: we only ever call this immediately after casting
 * sn, and the spell functions refuse when the target already carries sn, so
 * the only affect of that type present is the one we just laid down.
 * Permanent affects (duration -1) are left alone so this never downgrades
 * something an immortal made permanent.
 */
static void spellup_pin_duration( CHAR_DATA *victim, int sn )
{
    AFFECT_DATA *paf;

    for ( paf = victim->affected; paf != NULL; paf = paf->next )
    {
        if ( paf->type == sn && paf->duration != -1 )
            paf->duration = SPELLUP_DURATION;
    }
}

/* One menu choice, applied.  Returns TRUE if anything was handed over. */
static bool spellup_grant( CHAR_DATA *mob, CHAR_DATA *victim,
                           const struct spellup_entry *entry )
{
    char buf[MAX_INPUT_LENGTH];
    int sn;

    if ( entry->kind == SPELLUP_EMPOWER )
    {
        /* do_empower toggles off when the target is already empowered, and
         * stripping buffs is the opposite of what she is for. */
        if ( is_affected( victim, gsn_empower ) )
        {
            act( "$n says 'You are already carrying everything I could give you.'",
                mob, NULL, victim, TO_VICT );
            return FALSE;
        }
        /* The player is the actor, not Hermie. do_empower resolves its
           target with get_char_world, which filters on can_see, so a
           wizinvis immortal is invisible to her: the command failed and
           printed "They aren't here." to a mobile with no descriptor,
           and the player saw nothing but the wink. Asking the character
           to empower themselves cannot fail that way. The affect then
           carries their level rather than hers. */
        snprintf( buf, sizeof(buf), "%s %d", victim->name, SPELLUP_DURATION );
        buff_giver = mob->short_descr;
        do_empower( victim, buf );
        buff_giver = NULL;
        return TRUE;
    }

    if ( entry->kind == SPELLUP_RESTORE )
    {
        bool filled = FALSE;

        if ( IS_SET( entry->pool, SPELLUP_POOL_HIT )
        &&   victim->hit < victim->max_hit )
        {
            victim->hit = victim->max_hit;
            filled = TRUE;
        }
        if ( IS_SET( entry->pool, SPELLUP_POOL_MANA )
        &&   victim->mana < victim->max_mana )
        {
            victim->mana = victim->max_mana;
            filled = TRUE;
        }
        if ( IS_SET( entry->pool, SPELLUP_POOL_MOVE )
        &&   victim->move < victim->max_move )
        {
            victim->move = victim->max_move;
            filled = TRUE;
        }

        if ( !filled )
        {
            act( "$n looks you over.  'Nothing wanting there.'",
                mob, NULL, victim, TO_VICT );
            return FALSE;
        }

        act( "$n rests a hand on your shoulder, and the ache goes out of you.",
            mob, NULL, victim, TO_VICT );
        act( "$n rests a hand on $N's shoulder.", mob, NULL, victim,
            TO_NOTVICT );
        return TRUE;
    }

    sn = skill_lookup( entry->spell );
    if ( sn < 0 || skill_table[sn].spell_fun == NULL
      || skill_table[sn].spell_fun == spell_null )
    {
        act( "$n pats her pockets.  'I seem to have misplaced that one.'",
            mob, NULL, victim, TO_VICT );
        return FALSE;
    }

    /* Uncurse answers as the pit healer does. With NOSUMMON on, the
     * spell refuses cursed gear and told the player "Your victim is
     * immune to remove curse." -- Trentlin's note of 2026-10-21 said he
     * seemed immune to uncurse, and nothing said why. */
    if ( !str_cmp( skill_table[sn].name, "remove curse" )
    &&   !remove_curse_has_work( victim ) )
    {
        if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_NOSUMMON)
        &&   remove_curse_gear_cursed( victim ) )
            act( "$n says 'Your gear is closed to my magic while you shun "
                 "summoning.  Type NOSUMMON to open it, then ask again.'",
                mob, NULL, victim, TO_VICT );
        else
            act( "$n says 'I see no curse on you or on anything you carry.'",
                mob, NULL, victim, TO_VICT );
        return FALSE;
    }

    /* Cast at her level for the magnitude, but with the player as the
     * caster so the spell's own messages and refusals reach them rather
     * than vanishing into a mob with no descriptor. */
    ( *skill_table[sn].spell_fun )( sn, mob->level, victim, (void *) victim );

    /* The spell frees one item a casting, and she is free, so Trentlin
       (2026-10-24) asked ten times running to clear nine cursed pieces.
       She keeps casting while there is work, as the restores fill a
       pool outright; bounded, since a curse can keep saving. */
    if ( !str_cmp( skill_table[sn].name, "remove curse" ) )
    {
        int casts = 1;

        while ( casts++ < SPELLUP_UNCURSE_MAX && remove_curse_has_work( victim ) )
            ( *skill_table[sn].spell_fun )( sn, mob->level, victim, (void *) victim );
    }

    spellup_pin_duration( victim, sn );
    return TRUE;
}

/* Defined below, beside the rest of the parsing. */
static const struct spellup_entry *spellup_match( const char *said );

static const struct spellup_group *spellup_group_match( const char *said )
{
    int i;

    if ( said == NULL || said[0] == '\0' )
        return NULL;

    for ( i = 0; spellup_groups[i].keyword != NULL; i++ )
    {
        if ( !str_cmp( said, spellup_groups[i].keyword ) )
            return &spellup_groups[i];
    }

    return NULL;
}

/*
 * Hand out every entry a group names. Counted rather than assumed: a
 * keyword that no longer exists should be visible as a shortfall and
 * not quietly skipped.
 */
static int spellup_grant_group( CHAR_DATA *mob, CHAR_DATA *victim,
                                const struct spellup_group *group )
{
    char members[MAX_STRING_LENGTH];
    char *rest;
    char one[MAX_INPUT_LENGTH];
    int given = 0;

    toc_strlcpy( members, group->members, sizeof(members) );
    rest = members;

    while ( rest != NULL && *rest != '\0' )
    {
        const struct spellup_entry *entry;
        char *space = strchr( rest, ' ' );

        if ( space != NULL )
            *space = '\0';
        toc_strlcpy( one, rest, sizeof(one) );
        rest = ( space != NULL ) ? space + 1 : NULL;

        if ( one[0] == '\0' )
            continue;
        if ( ( entry = spellup_match( one ) ) == NULL )
            continue;
        if ( spellup_grant( mob, victim, entry ) )
            given++;
    }

    return given;
}

static void spellup_show_menu( CHAR_DATA *mob, CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char line[MAX_INPUT_LENGTH];
    int total = spellup_count();
    int column = 0;
    int i;

    /*
     * Three across, because down one column it was three screens.
     *
     * The first version copied the healer's price list exactly: one
     * spell per line with its full name and a price column reading
     * "free" forty times over. The healer offers ten things and hers
     * fits; Hermie offers forty and it did not. A player had to press
     * return twice to see the end of it, and -- worse -- anything they
     * typed while the pager was waiting was swallowed as the keypress,
     * so asking for a buff straight after reading the menu did
     * nothing at all. That cost two tests and would have cost players
     * more.
     *
     * The keyword is what you type and is its own label for almost
     * everything on the list, so the second column was mostly saying
     * the word again. Price says itself once, in the opening line.
     */
    /* The word "free" earns its place: she is the free one, and that
       is the whole difference between her and the healer. */
    act( "$N says 'All of it free.  Anything on this list:'",
        ch, NULL, mob, TO_CHAR );

    buf[0] = '\0';
    line[0] = '\0';

    for ( i = 0; i < total; i++ )
    {
        char cell[32];

        snprintf( cell, sizeof(cell), "  %-16s", spellup_table[i].keyword );
        toc_strlcat( line, cell, sizeof(line) );

        if ( ++column == 3 )
        {
            toc_strlcat( line, "\n\r", sizeof(line) );
            if ( strlen( buf ) + strlen( line ) + 512 >= sizeof(buf) )
                break;
            toc_strlcat( buf, line, sizeof(buf) );
            line[0] = '\0';
            column = 0;
        }
    }

    if ( column != 0 )
    {
        toc_strlcat( line, "\n\r", sizeof(line) );
        toc_strlcat( buf, line, sizeof(buf) );
    }

    /*
     * The groups on one line. Seven of them with their labels was
     * another nine lines and tipped the whole thing onto a second
     * page again -- and the names say what they are.
     */
    toc_strlcat( buf, "\n\r Or a handful at once:  ", sizeof(buf) );
    for ( i = 0; spellup_groups[i].keyword != NULL; i++ )
    {
        snprintf( line, sizeof(line), "%s ", spellup_groups[i].keyword );
        if ( strlen( buf ) + strlen( line ) + 192 >= sizeof(buf) )
            break;
        toc_strlcat( buf, line, sizeof(buf) );
    }
    snprintf( line, sizeof(line),
        "all\n\r\n\r Type heal <name>, or heal <number> by row.  Each lasts %d ticks.\n\r",
        SPELLUP_DURATION );
    toc_strlcat( buf, line, sizeof(buf) );

    page_to_char( buf, ch );
}

static void spellup_normalise( const char *argument, char *out, size_t size )
{
    size_t length;
    size_t i;

    for ( i = 0; i + 1 < size && argument[i] != '\0'; i++ )
        out[i] = (char) LOWER( argument[i] );
    out[i] = '\0';

    length = strlen( out );
    while ( length > 0
      && ( out[length - 1] == '?' || out[length - 1] == '!'
        || out[length - 1] == '.' || out[length - 1] == ' ' ) )
        out[--length] = '\0';
}

/* Match a normalised request to a menu row, or NULL. */
static const struct spellup_entry *spellup_match( const char *said )
{
    int total = spellup_count();
    int i;

    if ( said[0] == '\0' )
        return NULL;

    if ( is_number( said ) )
    {
        int choice;

        if ( parse_int( said, 1, total, &choice ) )
            return &spellup_table[choice - 1];
        return NULL;
    }

    /* Exact first, so "shield" cannot be swallowed by "fire shield" and
     * "detect invis" does not depend on table order. */
    for ( i = 0; i < total; i++ )
    {
        if ( !str_cmp( said, spellup_table[i].keyword )
          || ( spellup_table[i].spell != NULL
            && !str_cmp( said, spellup_table[i].spell ) ) )
            return &spellup_table[i];
    }

    for ( i = 0; i < total; i++ )
    {
        if ( !str_prefix( said, spellup_table[i].keyword )
          || ( spellup_table[i].spell != NULL
            && !str_prefix( said, spellup_table[i].spell ) ) )
            return &spellup_table[i];
    }

    return NULL;
}

/*
 * Is she being spoken to, as opposed to spoken near?
 *
 * Without this she pastes her whole list over every line of any
 * conversation happening in her room, which makes her unusable anywhere
 * players actually gather -- which is the only place worth putting her.
 */
static bool spellup_addressed( const char *said )
{
    static const char * const openers[] =
    {
        "hermie", "menu", "list", "hi", "hey", "hello", "greetings",
        "spellup", "spellups", "buff", "buffs", "help", "please", NULL
    };
    char word[MAX_INPUT_LENGTH];
    const char *p = said;
    int i;

    while ( *p != '\0' )
    {
        size_t n = 0;

        if ( *p == ' ' || *p == ',' )
        {
            p++;
            continue;
        }

        while ( *p != '\0' && *p != ' ' && *p != ',' )
        {
            if ( n + 1 < sizeof(word) )
                word[n++] = *p;
            p++;
        }
        word[n] = '\0';

        for ( i = 0; openers[i] != NULL; i++ )
        {
            if ( !str_cmp( word, openers[i] ) )
                return TRUE;
        }
    }

    return FALSE;
}


/*
 * Called from do_say.  spec_funs never see player speech and there is no
 * script event for it either, so this is the hook.
 */
/*
 * BUFF: the same service, asked for the way the healer at the pit is
 * asked, because that is the shape players already know. Hers is free.
 *
 * Speech still works -- she has answered `say' since she was built --
 * but a command is discoverable, survives a client that eats leading
 * numbers, and cannot be mistaken for chat by everyone else in the room.
 */
void spellup_listen( CHAR_DATA *ch, const char *argument );

bool spellup_here( CHAR_DATA *ch )
{
    return ch != NULL && ch->in_room != NULL
        && spellup_mob_in_room( ch->in_room ) != NULL;
}

void do_buff( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *mob;

    if ( IS_NPC(ch) )
        return;

    if ( ( mob = spellup_mob_in_room( ch->in_room ) ) == NULL )
    {
        send_to_char( "There is nobody here offering that.\n\r", ch );
        return;
    }

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        spellup_show_menu( mob, ch );
        return;
    }

    /*
     * Only the first word means anything to her, and remove curse in
     * particular cannot be aimed -- it frees whichever cursed item
     * fails its save first. A watched session showed somebody type
     * "heal uncurse shieldb" eight times, try to drop the thing, and
     * try again, with nothing ever telling them the name was being
     * thrown away. The healer at the pit says so; she does now too.
     */
    if ( argument[0] != '\0' && !str_prefix( arg, "uncurse" ) )
        act( "$n says 'I lift what I can reach, not what you name.'",
            mob, NULL, ch, TO_VICT );

    /* Asked by command, she always answers. spellup_listen keeps quiet
       on a word she does not know, so as not to answer every SAY in the
       room, and HEAL FRES got nothing at all (play journal, 2026-10-22). */
    {
        char said[MAX_INPUT_LENGTH];

        spellup_normalise( arg, said, sizeof(said) );
        if ( str_cmp( said, "all" ) && str_cmp( said, "everything" )
        &&   spellup_group_match( said ) == NULL
        &&   spellup_match( said ) == NULL )
        {
            act( "$n tilts her head.  'I don't know that one.  Here is what I do.'",
                mob, NULL, ch, TO_VICT );
            spellup_show_menu( mob, ch );
            return;
        }
    }

    /* One path for both ways of asking, so they can never drift. */
    spellup_listen( ch, arg );
}

void spellup_listen( CHAR_DATA *ch, const char *argument )
{
    char said[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    const struct spellup_entry *entry;
    CHAR_DATA *mob;

    if ( ch == NULL || IS_NPC(ch) || argument == NULL )
        return;

    if ( ( mob = spellup_mob_in_room( ch->in_room ) ) == NULL )
        return;

    spellup_normalise( argument, said, sizeof(said) );

    if ( !str_cmp( said, "all" ) || !str_cmp( said, "everything" ) )
    {
        int total = spellup_count();
        int i;

        act( "$n rolls up her sleeves.  'All of it, then.  Hold still.'",
            mob, NULL, ch, TO_VICT );

        for ( i = 0; i < total; i++ )
            spellup_grant( mob, ch, &spellup_table[i] );

        snprintf( buf, sizeof(buf),
            "Spellup: %s gave %s the full list (%d ticks) in room %d.",
            mob->short_descr, ch->name, SPELLUP_DURATION,
            ch->in_room != NULL ? ch->in_room->vnum : 0 );
        log_string( buf );
        return;
    }

    {
        const struct spellup_group *group = spellup_group_match( said );

        if ( group != NULL )
        {
            int given;

            act( "$n nods.  'That lot, then.'", mob, NULL, ch, TO_VICT );
            given = spellup_grant_group( mob, ch, group );

            snprintf( buf, sizeof(buf),
                "Spellup: %s gave %s the %s group (%d spells) in room %d.",
                mob->short_descr, ch->name, group->keyword, given,
                ch->in_room != NULL ? ch->in_room->vnum : 0 );
            log_string( buf );
            return;
        }
    }

    if ( ( entry = spellup_match( said ) ) == NULL )
    {
        /* Not a request she can fill.  Read out the list if she was being
         * addressed, and otherwise stay out of the conversation. */
        if ( spellup_addressed( said ) )
            spellup_show_menu( mob, ch );
        return;
    }

    act( "$n turns to you with a wink.", mob, NULL, ch, TO_VICT );
    act( "$n turns to $N with a wink.", mob, NULL, ch, TO_NOTVICT );

    if ( !spellup_grant( mob, ch, entry ) )
        return;

    snprintf( buf, sizeof(buf), "Spellup: %s gave %s %s (%d ticks) in room %d.",
        mob->short_descr, ch->name, entry->label, SPELLUP_DURATION,
        ch->in_room != NULL ? ch->in_room->vnum : 0 );
    log_string( buf );
}


/*
 * spellup -- plant Hermie in the current room.
 */
/* mobile_update counts a mobile's timer down once every PULSE_MOBILE. */
#define SPELLUP_TICKS_PER_MINUTE ( 60 * PULSE_PER_SECOND / PULSE_MOBILE )
#define SPELLUP_MAX_MINUTES      1440

/* Give her a lifespan: mobile_update counts the timer down and sends her
   home at zero. UPDATE_ALWAYS, because mobile_update skips an empty
   area, and she should leave on time whether anybody is there or not. */
static void spellup_set_minutes( CHAR_DATA *mob, int minutes )
{
    mob->timer = minutes * SPELLUP_TICKS_PER_MINUTE;
    SET_BIT( mob->act, ACT_UPDATE_ALWAYS );
}

void do_spellup( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    MOB_INDEX_DATA *idx;
    CHAR_DATA *mob;
    int minutes = 0;

    if ( ch->in_room == NULL )
    {
        send_to_char( "You are nowhere she could stand.\n\r", ch );
        return;
    }

    /* spellup <minutes>: she leaves on her own when they run out. */
    one_argument( argument, arg );
    if ( arg[0] != '\0' )
    {
        if ( !is_number( arg ) || strlen( arg ) > 5
            || !parse_int( arg, 1, SPELLUP_MAX_MINUTES, &minutes ) )
        {
            snprintf( buf, sizeof(buf),
                "Syntax: spellup [minutes]   (1 to %d; leave it off and she stays until purged)\n\r",
                SPELLUP_MAX_MINUTES );
            send_to_char( buf, ch );
            return;
        }
    }

    if ( ( mob = spellup_mob_in_room( ch->in_room ) ) != NULL )
    {
        if ( minutes == 0 )
        {
            send_to_char( "She is already standing right here.\n\r", ch );
            return;
        }
        spellup_set_minutes( mob, minutes );
        snprintf( buf, sizeof(buf), "%s will stay %d more minute%s.\n\r",
            mob->short_descr, minutes, minutes == 1 ? "" : "s" );
        send_to_char( buf, ch );
        return;
    }

    if ( ( idx = get_mob_index( MOB_VNUM_SPELLUP ) ) == NULL )
    {
        snprintf( buf, sizeof(buf),
            "Mob %d is missing from the area files, so she has nowhere to come from.\n\r",
            MOB_VNUM_SPELLUP );
        send_to_char( buf, ch );
        return;
    }

    mob = create_mobile( idx );
    char_to_room( mob, ch->in_room );
    if ( minutes > 0 )
        spellup_set_minutes( mob, minutes );

    act( "The air warms, and $n steps out of it with a notebook under $s arm.",
        mob, NULL, NULL, TO_ROOM );
    act( "$n says 'Say my name and I will read you the list.  Look at me for the details.'",
        mob, NULL, NULL, TO_ROOM );

    if ( minutes > 0 )
        snprintf( buf, sizeof(buf), "%s is now taking requests here for %d minute%s.\n\r",
                  mob->short_descr, minutes, minutes == 1 ? "" : "s" );
    else
        snprintf( buf, sizeof(buf), "%s is now taking requests here.\n\r",
                  mob->short_descr );
    send_to_char( buf, ch );

    if ( minutes > 0 )
        snprintf( buf, sizeof(buf), "Spellup: %s placed in room %d by %s for %d minute%s.",
            mob->short_descr, ch->in_room->vnum, ch->name,
            minutes, minutes == 1 ? "" : "s" );
    else
        snprintf( buf, sizeof(buf), "Spellup: %s placed in room %d by %s.",
            mob->short_descr, ch->in_room->vnum, ch->name );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
}


/*
 * spellpurge -- clear every copy of her in the world.
 */
void do_spellpurge( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    ROOM_INDEX_DATA *room;
    int bucket;
    int count = 0;

    UNUSED_PARAM(argument);
    /* There is no global character list in this codebase, so sweep the room
     * index the way do_owhere does.  next_in_room is captured before the
     * extract because extract_char unlinks her from it. */
    for ( bucket = 0; bucket < MAX_KEY_HASH; bucket++ )
    {
        for ( room = room_index_hash[bucket]; room != NULL; room = room->next )
        {
            CHAR_DATA *mob;
            CHAR_DATA *mob_next;

            for ( mob = room->people; mob != NULL; mob = mob_next )
            {
                mob_next = mob->next_in_room;

                if ( !IS_NPC(mob) || mob->pIndexData == NULL
                  || mob->pIndexData->vnum != MOB_VNUM_SPELLUP )
                    continue;

                act( "$n closes her notebook, blows a kiss to the room, and is gone.",
                    mob, NULL, NULL, TO_ROOM );
                extract_char( mob, TRUE );
                count++;
            }
        }
    }

    if ( count == 0 )
    {
        send_to_char( "There are none of her anywhere in the world.\n\r", ch );
        return;
    }

    snprintf( buf, sizeof(buf), "Removed %d spellup mob%s from the world.\n\r",
              count, count == 1 ? "" : "s" );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "Spellup: %s purged %d spellup mob%s worldwide.",
              ch->name, count, count == 1 ? "" : "s" );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
}


/*
 * Hermie after a restart (owner, 2026-11-10: "a play reward for players
 * who get kicked off due to a restart"). Every pulse the game knows how
 * many mortals are playing, and writes it to HERMIE_ONLINE_FILE when it
 * changes and at least once a minute -- never while going down, since the
 * shutdown closes every connection without another pulse. At boot that
 * file says whether the restart put mortals off: if it did, and it was
 * written within HERMIE_ONLINE_FRESH of the boot, Hermie keeps the Oak
 * Tree Square for HERMIE_BOOT_SECONDS (four hours), standing there while
 * any mortal is playing and stepping away while none is. A mortal who
 * played within HERMIE_RECENT (ten minutes) of the boot counts too (owner,
 * 2026-11-11): a deploy warns players first, and one who quits at the
 * warning was put off by the restart as surely as one it disconnected, so
 * the file also keeps when a mortal last played and how many did then
 * (`<when> <count> <last played> <how many>`). A restart with
 * only staff, or nobody, on gives no Hermie. A crash with players on
 * counts as a restart: the file is the last minute's. Staff SPELLPURGE
 * ends the window; a Hermie staff placed there is never taken away by
 * this. Every step is logged and told to staff.
 */
#define HERMIE_ONLINE_FILE   "../log/online.txt"
#define HERMIE_BOOT_SECONDS  ( 4 * 60 * 60 )
#define HERMIE_ONLINE_FRESH  ( 30 * 60 )
#define HERMIE_RECENT        ( 10 * 60 )
#define HERMIE_VISIT_SECONDS ( 60 * 60 )     /* 1 real hour per scheduled visit */
#define HERMIE_SCHED_SLOTS   3               /* daytime, early-eve, prime-eve */
#define ROOM_VNUM_SQUARE     2401            /* the Oak Tree Square */

static time_t hermie_boot_until;        /* the window's end; 0 for none */
static bool   hermie_boot_ours;         /* she stands there by this */
static int    hermie_online_written = -1;
static time_t hermie_online_at;
static time_t hermie_last_mortal_at;    /* when a mortal last played */
static int    hermie_last_mortals;      /* how many did then */

/* Random daily visits at Center Oak Tree Square (owner, Dec 9, 2026):
   3 random 1-hour visits per UTC day weighted to actual Eastern player
   hours (07-13 EST = 12-18 UTC, 15-17 EST = 20-22 UTC, 19-22 EST = 00-03 UTC).
   She echoes to players on arrival and flies away after an hour. */
static long   hermie_sched_day = -1;
static time_t hermie_sched_start[HERMIE_SCHED_SLOTS];
static bool   hermie_sched_used[HERMIE_SCHED_SLOTS];
static bool   hermie_sched_test_mode;
static time_t hermie_sched_until;
static bool   hermie_sched_ours;

static int mortals_playing( void )
{
    DESCRIPTOR_DATA *d;
    int n = 0;

    for ( d = descriptor_list; d != NULL; d = d->next )
        if ( d->connected == CON_PLAYING && d->character != NULL
        &&   !IS_NPC(d->character) && !is_staff( d->character ) )
            n++;
    return n;
}

static void hermie_say( const char *text )
{
    log_string( text );
    wizinfo( text, LEVEL_IMMORTAL );
}

static int hermie_window_seconds( void )
{
    const char *env = getenv( "TOC_HERMIE_BOOT_SECONDS" );   /* tests only */
    int s = 0;

    if ( env == NULL || !parse_int( env, 1, INT_MAX, &s ) )
        s = 0;

    return s > 0 ? s : HERMIE_BOOT_SECONDS;
}

static int hermie_visit_seconds( void )
{
    const char *env = getenv( "TOC_HERMIE_VISIT_SECONDS" );  /* tests only */
    int s = 0;

    if ( env == NULL || !parse_int( env, 1, INT_MAX, &s ) )
        s = 0;

    return s > 0 ? s : HERMIE_VISIT_SECONDS;
}

static void hermie_world_echo( ROOM_INDEX_DATA *skip_room, const char *msg )
{
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "\n\r{%02X%s{00\n\r", COL_HIGHLIGHT, msg );
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *wch = d->character;

        if ( d->connected != CON_PLAYING || wch == NULL || !IS_AWAKE(wch) )
            continue;
        if ( skip_room != NULL && wch->in_room == skip_room )
            continue;
        if ( IS_SET(wch->comm, COMM_QUIET) )
            continue;
        send_to_char( buf, wch );
    }
}

static void hermie_plan_day( time_t now, bool skip_past )
{
    /* Peak-weighted UTC hour bands matching player activity (EST = UTC-5):
       00-03 UTC (19-22 EST prime evening), 12-18 UTC (07-13 EST morning/midday),
       20-22 UTC (15-17 EST after-work peak). Bands stay >= 2 hours apart. */
    static const int band_lo[HERMIE_SCHED_SLOTS] = {  0, 12, 20 };
    static const int band_hi[HERMIE_SCHED_SLOTS] = {  3, 18, 22 };
    long day = (long) ( now / 86400 );
    time_t day_start = (time_t) day * 86400;
    char buf[MAX_STRING_LENGTH];
    int i;

    hermie_sched_day = day;
    for ( i = 0; i < HERMIE_SCHED_SLOTS; i++ )
    {
        int hour = number_range( band_lo[i], band_hi[i] );
        int min  = number_range( 0, 59 );
        time_t when = day_start + (time_t) ( hour * 3600 + min * 60 );

        hermie_sched_start[i] = when;
        /* On boot, skip slots already passed or within 2 minutes of boot so
           a restart doesn't immediately pop a scheduled visit over boot checks. */
        hermie_sched_used[i] = skip_past && ( when < now + 120 );
    }

    snprintf( buf, sizeof(buf),
              "Hermie: planned daily visits (UTC) at %02d:%02d%s, %02d:%02d%s, %02d:%02d%s.",
              (int) ( ( hermie_sched_start[0] - day_start ) / 3600 ),
              (int) ( ( ( hermie_sched_start[0] - day_start ) % 3600 ) / 60 ),
              hermie_sched_used[0] ? " (past)" : "",
              (int) ( ( hermie_sched_start[1] - day_start ) / 3600 ),
              (int) ( ( ( hermie_sched_start[1] - day_start ) % 3600 ) / 60 ),
              hermie_sched_used[1] ? " (past)" : "",
              (int) ( ( hermie_sched_start[2] - day_start ) / 3600 ),
              (int) ( ( ( hermie_sched_start[2] - day_start ) % 3600 ) / 60 ),
              hermie_sched_used[2] ? " (past)" : "" );
    hermie_say( buf );
}

static void hermie_sched_init( void )
{
    const char *env = getenv( "TOC_HERMIE_SCHED_DELAY" );    /* tests only */
    int delay = 0;
    int i;

    hermie_sched_until = 0;
    hermie_sched_ours = false;
    hermie_sched_test_mode = false;

    if ( env != NULL && parse_int( env, 1, 86400, &delay ) )
    {
        hermie_sched_test_mode = true;
        hermie_sched_day = (long) ( current_time / 86400 );
        hermie_sched_start[0] = current_time + delay;
        hermie_sched_used[0] = false;
        for ( i = 1; i < HERMIE_SCHED_SLOTS; i++ )
        {
            hermie_sched_start[i] = 0;
            hermie_sched_used[i] = true;
        }
        return;
    }

    hermie_plan_day( current_time, true );
}

static void hermie_sched_update( ROOM_INDEX_DATA *square )
{
    CHAR_DATA *mob;
    MOB_INDEX_DATA *idx;
    char buf[MAX_STRING_LENGTH];
    int visit_secs;
    int i;

    if ( square == NULL )
        return;

    if ( !hermie_sched_test_mode && (long) ( current_time / 86400 ) != hermie_sched_day )
        hermie_plan_day( current_time, false );

    mob = spellup_mob_in_room( square );

    if ( hermie_sched_ours )
    {
        if ( mob == NULL )
        {
            hermie_sched_ours = false;
            hermie_sched_until = 0;
            hermie_say( "Hermie: scheduled visit ended early (removed by staff)." );
            return;
        }
        if ( current_time >= hermie_sched_until )
        {
            act( "$n closes her notebook, blows a kiss to the square, and flies away into the sky!",
                 mob, NULL, NULL, TO_ROOM );
            hermie_world_echo( square,
                "Hermie closes her notebook, waves to the crowd, and flies away from Oak Tree Square." );
            extract_char( mob, TRUE );
            hermie_sched_ours = false;
            hermie_sched_until = 0;
            hermie_say( "Hermie: scheduled visit ended; she flew away from Oak Tree Square." );
        }
        return;
    }

    if ( hermie_boot_until != 0 || mob != NULL )
        return;

    visit_secs = hermie_visit_seconds();
    for ( i = 0; i < HERMIE_SCHED_SLOTS; i++ )
    {
        if ( hermie_sched_used[i] )
            continue;
        if ( current_time < hermie_sched_start[i] )
            continue;
        hermie_sched_used[i] = true;
        if ( current_time >= hermie_sched_start[i] + visit_secs )
            continue;
        if ( ( idx = get_mob_index( MOB_VNUM_SPELLUP ) ) == NULL )
            return;

        mob = create_mobile( idx );
        char_to_room( mob, square );
        hermie_sched_ours = true;
        hermie_sched_until = current_time + visit_secs;

        act( "A warm golden breeze sweeps through the square as $n glides down from above with a notebook under $s arm.",
             mob, NULL, NULL, TO_ROOM );
        act( "$n says 'I am visiting Oak Tree Square for the next hour -- type BUFF or say my name for free spells!'",
             mob, NULL, NULL, TO_ROOM );
        hermie_world_echo( square,
            "A warm golden breeze sweeps through the realm as Hermie glides down into the center of Oak Tree Square!  (WALKTO HERMIE -- staying 1 hour)" );
        snprintf( buf, sizeof(buf),
                  "Hermie: scheduled visit at the Oak Tree Square (%d) for %d minutes.",
                  ROOM_VNUM_SQUARE, visit_secs / 60 );
        hermie_say( buf );
        return;
    }
}

void spellup_boot_check( void )
{
    char buf[MAX_STRING_LENGTH];
    FILE *fp;
    long when = 0, last_at = 0;
    int count = 0, last_count = 0, put_off = 0, fields;
    bool recent = false;

    hermie_boot_until = 0;
    hermie_sched_init( );
    if ( ( fp = fopen( HERMIE_ONLINE_FILE, "r" ) ) == NULL )
    {
        hermie_say( "Hermie: no record of who was playing before this boot; she stays away." );
        return;
    }
    fields = fscanf( fp, "%ld %d %ld %d", &when, &count, &last_at, &last_count );
    fclose( fp );
    if ( fields < 2 )
        when = count = 0;
    if ( fields < 4 || last_at <= 0 || last_count <= 0 || last_at > (long) current_time )
        last_at = last_count = 0;
    /* Carried over, so a second restart soon after the first still knows. */
    hermie_last_mortal_at = (time_t) last_at;
    hermie_last_mortals = last_count;

    if ( count > 0 && when > 0 && (long) current_time - when <= HERMIE_ONLINE_FRESH )
        put_off = count;
    else if ( last_count > 0 && (long) current_time - last_at <= HERMIE_RECENT )
    {
        put_off = last_count;
        recent = true;
    }
    if ( put_off <= 0 )
    {
        snprintf( buf, sizeof(buf),
                  "Hermie: the restart put no mortal off (%d playing, recorded %ld seconds "
                  "before the boot; a mortal last played %s); she stays away.",
                  UMAX( 0, count ), when > 0 ? (long) current_time - when : -1L,
                  last_at > 0 ? "over ten minutes before it" : "at no time on record" );
        hermie_say( buf );
        return;
    }
    hermie_boot_until = current_time + hermie_window_seconds();
    snprintf( buf, sizeof(buf),
              "Hermie: the restart put %d mortal%s off%s; she keeps the Oak Tree Square (%d) "
              "for %d minutes, while any mortal plays.",
              put_off, put_off == 1 ? "" : "s",
              recent ? " (gone within ten minutes of the boot)" : "",
              ROOM_VNUM_SQUARE, hermie_window_seconds() / 60 );
    hermie_say( buf );
}

static void hermie_note_online( int mortals )
{
    FILE *fp;

    if ( merc_down )
        return;
    if ( mortals > 0 )
    {
        hermie_last_mortal_at = current_time;
        hermie_last_mortals = mortals;
    }
    if ( mortals == hermie_online_written && current_time - hermie_online_at < 60 )
        return;
    if ( ( fp = fopen( HERMIE_ONLINE_FILE ".tmp", "w" ) ) == NULL )
        return;
    fprintf( fp, "%ld %d %ld %d\n", (long) current_time, mortals,
             (long) hermie_last_mortal_at, hermie_last_mortals );
    if ( temp_file_commit( fp, HERMIE_ONLINE_FILE ".tmp", HERMIE_ONLINE_FILE ) )
    {
        hermie_online_written = mortals;
        hermie_online_at = current_time;
    }
}

/* Every pulse (update_handler). */
void spellup_boot_update( void )
{
    char buf[MAX_STRING_LENGTH];
    ROOM_INDEX_DATA *square;
    MOB_INDEX_DATA *idx;
    CHAR_DATA *mob;
    int mortals = mortals_playing();

    hermie_note_online( mortals );
    square = get_room_index( ROOM_VNUM_SQUARE );
    if ( square == NULL )
        return;
    if ( hermie_boot_until == 0 )
    {
        hermie_sched_update( square );
        return;
    }
    mob = spellup_mob_in_room( square );

    /* Ours was taken away -- a SPELLPURGE: the window is over. */
    if ( hermie_boot_ours && mob == NULL )
    {
        hermie_boot_ours = false;
        hermie_boot_until = 0;
        hermie_say( "Hermie: removed from the Oak Tree Square by staff; the restart's window is over." );
        return;
    }

    if ( current_time >= hermie_boot_until )
    {
        hermie_boot_until = 0;
        if ( hermie_boot_ours && mob != NULL )
        {
            act( "$n closes her notebook, blows a kiss to the square, and is gone.",
                 mob, NULL, NULL, TO_ROOM );
            extract_char( mob, TRUE );
        }
        hermie_boot_ours = false;
        hermie_say( "Hermie: the restart's four hours are over; she leaves the Oak Tree Square." );
        return;
    }

    if ( mortals > 0 && mob == NULL && !hermie_boot_ours
    &&   ( idx = get_mob_index( MOB_VNUM_SPELLUP ) ) != NULL )
    {
        mob = create_mobile( idx );
        char_to_room( mob, square );
        hermie_boot_ours = true;
        act( "The air warms, and $n steps out of it with a notebook under $s arm.",
             mob, NULL, NULL, TO_ROOM );
        act( "$n says 'Sorry about the restart, darlings. Say my name and I will read "
             "you the list -- free, for a while.'", mob, NULL, NULL, TO_ROOM );
        snprintf( buf, sizeof(buf),
                  "Hermie: at the Oak Tree Square (%d) for the restart, %d mortal%s playing; "
                  "%ld minutes of the window left.", ROOM_VNUM_SQUARE, mortals,
                  mortals == 1 ? "" : "s", (long) ( hermie_boot_until - current_time ) / 60 );
        hermie_say( buf );
    }
    else if ( mortals == 0 && hermie_boot_ours && mob != NULL )
    {
        act( "$n tucks her notebook away and steps out of sight.", mob, NULL, NULL, TO_ROOM );
        extract_char( mob, TRUE );
        hermie_boot_ours = false;
        hermie_say( "Hermie: no mortal playing; she steps away from the Oak Tree Square "
                    "until one is." );
    }
}


/*
 * summonevent -- immortal command to manually spawn or despawn the seasonal
 *               event boss.  Works regardless of active season (for testing).
 *
 * Usage:
 *   summonevent         -- spawn the boss (or despawn if already alive)
 *   summonevent status  -- show current boss state without changing it
 */
void do_summonevent( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    const char *season_name;
    int  forced_vnum = 0;

    one_argument( argument, arg );
    season_name = get_season_name();   /* NULL if off-season */

    /* event_boss_mob is cleared as the boss leaves the world (its death,
       or event_boss_forget from extract_char), so it is never stale. */

    /* --- Status query --- */
    if ( !str_cmp( arg, "status" ) )
    {
        if ( season_name )
        {
            snprintf( buf, sizeof(buf), "Active season  : %s\n\r", season_name );
            send_to_char( buf, ch );
        }
        else
            send_to_char( "Active season  : none (off-season)\n\r", ch );
        snprintf( buf, sizeof(buf), "Areas loaded   : %s\n\r",
                  season_loaded_name() != NULL
                      ? season_loaded_name()
                      : "the ordinary ones (no seasonal copies at boot)" );
        send_to_char( buf, ch );

        if ( event_boss_mob != NULL )
        {
            snprintf( buf, sizeof(buf),
                      "Event boss     : %s (vnum %d) -- ALIVE\n\r",
                      event_boss_mob->short_descr,
                      event_boss_mob->pIndexData->vnum );
            send_to_char( buf, ch );
        }
        else
            send_to_char( "Event boss     : none\n\r", ch );

        return;
    }

    /* --- The despawn case: if a boss is alive, any invocation without a
           specific name arg will toggle it off.  If a specific name is
           given we always (re)spawn that boss. --- */
    if ( !str_cmp( arg, "horseman" ) )
        forced_vnum = MOB_VNUM_EVENT_HORSEMAN;
    else if ( !str_cmp( arg, "father" ) || !str_cmp( arg, "winter" ) )
        forced_vnum = MOB_VNUM_EVENT_FATHER;

    /* Despawn if alive and no specific target was requested. */
    if ( event_boss_mob != NULL && forced_vnum == 0 )
    {
        send_to_char( "Despawning the event boss.\n\r", ch );
        despawn_event_boss();
        return;
    }

    /* Despawn existing if we're switching to a different boss. */
    if ( event_boss_mob != NULL && forced_vnum != 0
         && event_boss_mob->pIndexData->vnum != forced_vnum )
    {
        send_to_char( "Despawning the current event boss first.\n\r", ch );
        despawn_event_boss();
    }

    if ( season_name == NULL && forced_vnum == 0 )
        send_to_char(
            "No seasonal event is currently active -- spawning for testing.\n\r", ch );

    spawn_event_boss( forced_vnum );

    if ( event_boss_mob != NULL )
    {
        snprintf( buf, sizeof(buf),
                  "Event boss spawned: %s (vnum %d) at room %d.\n\r",
                  event_boss_mob->short_descr,
                  event_boss_mob->pIndexData->vnum,
                  EVENT_BOSS_SPAWN_ROOM );
        send_to_char( buf, ch );
    }
    else
        send_to_char( "spawn_event_boss failed -- check logs.\n\r", ch );
}

/*
 * do_resetpwd -- reset an offline player's password
 *
 * Usage: resetpwd <player> <newpassword>
 *
 * Rewrites the 'Pass' line in the player's save file on disk.
 * The target must be OFFLINE; if the player is logged in, the
 * in-memory copy would be overwritten on next save anyway, so
 * we refuse to avoid a race condition.
 *
 * Security notes:
 *   - Caller must outrank the target (by trust level from the save file).
 *   - New password must be >=5 chars and must not contain '~' (tilde is
 *     the area-file string terminator and would corrupt the save file).
 *   - A SHA-512 crypt hash is stored (password_hash), as character
 *     creation and PASSWORD store.
 *   - The reset is logged via wizinfo so all online immortals see it.
 */
void do_resetpwd( CHAR_DATA *ch, char *argument )
{
    char arg_name[MAX_INPUT_LENGTH];
    char arg_pwd [MAX_INPUT_LENGTH];
    char fname   [MAX_INPUT_LENGTH];
    char tmpname [MAX_INPUT_LENGTH];
    char buf     [MAX_STRING_LENGTH];
    char linebuf [4096];
    FILE *fpin;
    FILE *fpout;
    char pwdhash[PASSWORD_HASH_MAX];
    const char *p;
    int  target_trust;
    bool protected_rank = false;
    bool found_pass;
    bool pass_written;

    if ( IS_NPC(ch) )
        return;

    argument = one_argument( argument, arg_name );
    /*
     * Deliberately not one_argument: it lowercases what it extracts, so
     * every password this command has ever set was silently downcased and
     * the player was handed one that could not log them in. do_password
     * hand-rolls its parser for the same reason.
     */
    {
        char *src = argument;
        char *dst = arg_pwd;
        char cEnd = ' ';
        size_t room = sizeof(arg_pwd) - 1;

        while ( isspace(*src) )
            src++;
        if ( *src == '\'' || *src == '\"' )
            cEnd = *src++;
        while ( *src != '\0' && *src != cEnd && room > 0 )
        {
            *dst++ = *src++;
            room--;
        }
        *dst = '\0';
    }

    if ( arg_name[0] == '\0' || arg_pwd[0] == '\0' )
    {
        send_to_char( "Usage: resetpwd <player> <newpassword>\n\r", ch );
        return;
    }

    /* A name a player could have, before it goes into a path: anything
       else reached the file system ("../..."). */
    if ( !prestore_name_ok( arg_name ) )
    {
        send_to_char( "No such character is saved.\n\r", ch );
        return;
    }

    /* Must be offline -- by player_in_game, never by sight: get_char_world
       asks can_see, so somebody wizinvis above the caller, or at the
       password prompt, looked offline, and their next save put the old
       password back (audit lead, 2026-10-22). */
    {
        bool logging_in = false;

        if ( player_in_game( capitalize( arg_name ), &logging_in ) != NULL )
        {
            send_to_char( logging_in
                ? "That player is logging in right now.  Try again in a moment.\n\r"
                : "That player is currently online.  Ask them to use 'password' directly.\n\r", ch );
            return;
        }
    }

    /* Validate new password before touching the file */
    if ( strlen( arg_pwd ) < 5 )
    {
        send_to_char( "New password must be at least 5 characters long.\n\r", ch );
        return;
    }

    for ( p = arg_pwd; *p != '\0'; p++ )
    {
        if ( *p == '~' )
        {
            send_to_char( "Password may not contain the '~' character.\n\r", ch );
            return;
        }
    }

    /* Open the player save file, archived or not: a new password is a
       rewrite, so an archived character comes back first. */
    player_unarchive( arg_name );
    snprintf( fname, sizeof(fname), "%s%s", PLAYER_DIR, capitalize( arg_name ) );

    if ( ( fpin = fopen( fname, "r" ) ) == NULL )
    {
        send_to_char( "No player by that name found.\n\r", ch );
        return;
    }

    /* The target's rank is get_trust on a loaded copy, as PRESTORE asks
       it: reading "Levl" alone missed a "Tru" (or "Trust") that outranks
       the level, so staff trusted above a low level were open to a reset
       by anyone below that trust (review, 2026-10-22). */
    {
        DESCRIPTOR_DATA offline_desc;
        CHAR_DATA *loaded = offline_player_load( &offline_desc, arg_name, NULL );

        if ( loaded == NULL )
        {
            fclose( fpin );
            send_to_char( "That character could not be read; nothing was changed.\n\r", ch );
            return;
        }
        target_trust = get_trust( loaded );
        /* rank_protects, asked of the loaded copy before it goes: it
           knows the founder outranks the creators he makes, which two
           trusts of 72 compared by hand do not (review, 2026-10-23). */
        protected_rank = rank_protects( ch, loaded );
        extract_char( loaded, true );
    }

    /*
     * Rank rule: you may never reset someone above you, and below
     * MAX_LEVEL you may not reset a peer either.
     *
     * Implementors are the exception, and deliberately so: they are the
     * top rank, so there is nobody above them to ask when one of them is
     * locked out. The cost is that any implementor can take over any
     * other implementor's account, which is why the reset is announced
     * to every immortal online and written to the log.
     */
    if ( protected_rank )
    {
        fclose( fpin );
        if ( target_trust == get_trust( ch ) && get_trust( ch ) < MAX_LEVEL )
            send_to_char( "Only an implementor may reset the password of someone at their own level.\n\r", ch );
        else
            send_to_char( "You cannot reset the password of someone above your level.\n\r", ch );
        return;
    }

    /* SHA-512, as every new password is (password.c): never a tilde. */
    if ( !password_hash( arg_pwd, capitalize( arg_name ), pwdhash, sizeof(pwdhash) ) )
    {
        fclose( fpin );
        send_to_char( "Password hashing failed -- password not changed.\n\r", ch );
        return;
    }

    /* Write to a temp file then rename (atomic-ish, avoids file corruption) */
    snprintf( tmpname, sizeof(tmpname), "%s%s.tmp", PLAYER_DIR, capitalize( arg_name ) );

    if ( ( fpout = fopen( tmpname, "w" ) ) == NULL )
    {
        fclose( fpin );
        send_to_char( "Failed to open temp file for writing.  Check server logs.\n\r", ch );
        bug( "do_resetpwd: could not open the temporary file to write.", 0 );
        return;
    }

    found_pass  = false;
    pass_written = false;

    while ( fgets( linebuf, (int)sizeof(linebuf), fpin ) != NULL )
    {
        /* Replace the Pass line; skip any legacy "Password" line too */
        if ( !pass_written
          && ( strncmp( linebuf, "Pass ", 5 ) == 0
            || strncmp( linebuf, "Password ", 9 ) == 0 ) )
        {
            fprintf( fpout, "Pass %s~\n", pwdhash );
            found_pass  = true;
            pass_written = true;
        }
        else
        {
            fputs( linebuf, fpout );
        }
    }

    /*
     * Both ends checked before anything replaces the file. On a full disk
     * fclose is the write that fails, and renaming what it left made a
     * 0-byte player file: "Password ... has been reset" and a character
     * nobody could log in as (audit, 2026-10-22). A read that stopped
     * early would have cut the file short the same way.
     */
    {
        bool read_ok  = !ferror( fpin );
        bool write_ok;

        fclose( fpin );
        write_ok = file_write_finished( fpout );
        if ( !read_ok || !write_ok )
        {
            remove( tmpname );
            bug( "do_resetpwd: the new player file could not be written; the old one is kept.", 0 );
            send_to_char( "Failed to write the new player file (is the disk full?).  "
                          "The password was not changed and the old file is untouched.\n\r", ch );
            return;
        }
    }

    if ( !found_pass )
    {
        /* Unusual -- player file had no Pass line; clean up and report */
        remove( tmpname );
        send_to_char( "Player save file had no password entry -- aborting.\n\r", ch );
        return;
    }

    /* Atomically replace the original file */
    if ( rename( tmpname, fname ) != 0 )
    {
        remove( tmpname );
        send_to_char( "Failed to save the new password.  Check server logs.\n\r", ch );
        bug( "do_resetpwd: the rename over the player file failed.", 0 );
        return;
    }

    /* Notify the acting immortal */
    snprintf( buf, sizeof(buf),
        "Password for %s has been reset by %s.\n\r",
        capitalize( arg_name ), ch->name );
    send_to_char( buf, ch );

    /* Broadcast to all online immortals via wizinfo */
    snprintf( buf, sizeof(buf),
        "%s reset the password for offline player %s.",
        ch->name, capitalize( arg_name ) );
    wizinfo( buf, LEVEL_IMMORTAL );

    /* Also write to the system log */
    snprintf( buf, sizeof(buf),
        "RESETPWD: %s reset password for %s",
        ch->name, capitalize( arg_name ) );
    log_string( buf );
}

