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
#include <sys/time.h>
#endif
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>
#include <time.h>
#include "merc.h"
#include "hp_trial.h"
#include "marauder.h"
#include "interp.h"
#include "magic.h"
#include "dungeon.h"
#include "dungeon_loot.h"   /* jeweler_combine (phase 2b) */
#include "dungeon_events.h" /* a champion's and an elite's tag */
#pragma GCC diagnostic ignored "-Wformat-truncation"

#define HYRULE_GANON_VNUM 30225

/* command procedures needed */
DECLARE_DO_FUN(	do_exits	);
DECLARE_DO_FUN( do_look		);
DECLARE_DO_FUN( do_help		);

bool scan = false;
extern const char       *       dir_name[];
extern ROOM_INDEX_DATA  *       room_index_hash[MAX_KEY_HASH];

static bool is_red_hyrule_ganon( CHAR_DATA *victim )
{
    return victim != NULL && IS_NPC(victim) && victim->pIndexData != NULL
        && victim->pIndexData->vnum == HYRULE_GANON_VNUM
        && victim->hit == 1
        && victim->hyrule_state == HYRULE_GANON_STUNNED;
}


char *	const	where_name	[] =
{
    "<used as light>     ",
    "<worn on finger>    ",
    "<worn on finger>    ",
    "<worn around neck>  ",
    "<worn around neck>  ",
    "<worn on body>      ",
    "<worn on head>      ",
    "<worn on legs>      ",
    "<worn on feet>      ",
    "<worn on hands>     ",
    "<worn on arms>      ",
    "<worn as shield>    ",
    "<worn about body>   ",
    "<worn about waist>  ",
    "<worn around wrist> ",
    "<worn around wrist> ",
    "<wielded>           ",
    "<held>              "
};


/* for do_count */
int max_on = 0;


/*
 * Local functions.
 */
char *	format_obj_to_char	args( ( OBJ_DATA *obj, CHAR_DATA *ch,
				    bool fShort ) );
void	show_list_to_char	args( ( OBJ_DATA *list, CHAR_DATA *ch,
				    bool fShort, bool fShowNothing ) );
void    show_pit_list_to_char   args( ( OBJ_DATA *list, CHAR_DATA *ch,
                                    char *key_type, char *key_word,
                                    bool fShort, bool fShowNothing ) );
void	show_char_to_char_0	args( ( CHAR_DATA *victim, CHAR_DATA *ch ) );
void	show_char_to_char_1	args( ( CHAR_DATA *victim, CHAR_DATA *ch ) );
void	show_char_to_char	args( ( CHAR_DATA *list, CHAR_DATA *ch ) );
bool	check_blind		args( ( CHAR_DATA *ch ) );
bool    we_want_this_obj        args( ( OBJ_DATA *list, char *key_type,
                                    char *key_word ) );


char *format_obj_to_char( OBJ_DATA *obj, CHAR_DATA *ch, bool fShort )
{
    static char buf[MAX_STRING_LENGTH];

    buf[0] = '\0';
    if ( IS_OBJ_STAT(obj, ITEM_INVIS) )
        toc_strlcat( buf, "(Invis) ", sizeof(buf) );
    if ( IS_AFFECTED(ch, AFF_DETECT_EVIL)
         && IS_OBJ_STAT(obj, ITEM_EVIL) )
        toc_strlcat( buf, "(Red Aura) ", sizeof(buf) );
    if ( IS_AFFECTED(ch, AFF_DETECT_MAGIC)
         && IS_OBJ_STAT(obj, ITEM_MAGIC) )
        toc_strlcat( buf, "(Magical) ", sizeof(buf) );
    if ( IS_OBJ_STAT(obj, ITEM_GLOW) )
        toc_strlcat( buf, "(Glowing) ", sizeof(buf) );
    if ( IS_OBJ_STAT(obj, ITEM_HUM) )
        toc_strlcat( buf, "(Humming) ", sizeof(buf) );
    if ( IS_OBJ_STAT(obj, ITEM_DAMAGED) )
        toc_strlcat( buf, "(Damaged) ", sizeof(buf) );
    /* A herb or component lying in a room is tagged in the player's
       highlight colour (owner, 2026-11-15: make them easier to see; players
       had spotted a handful of the four hundred lying about). Only on the
       floor: one carried is plainly the player's own. */
    if ( !fShort && obj->in_room != NULL && is_forage_obj( obj ) )
        toc_strlcat( buf, obj->item_type == ITEM_HERB ? "{09(Herb){00 " : "{09(Component){00 ",
                     sizeof(buf) );
/*    if ( IS_OBJ_STAT(obj, ITEM_EMBALMED   )   toc_strlcat( buf, "(Embalmed) ", sizeof(buf) ); */
 /*
      if ( IS_AFFECTED(ch, AFF_DETECT_GOOD)
	    && IS_OBJ_STAT(obj, ITEM_GOOD)   )   toc_strlcat( buf, "(Silver) ", sizeof(buf) );

	 <if used, declare in merc.h for new item spec>
*/
    /* Knowing IDENTIFY: an upgrade is marked before it is taken
       (dungeon_compare.c, Dec 8, 2026). */
    if ( identify_upgrade( ch, obj ) )
        toc_strlcat( buf, "{11(Upgrade){00 ", sizeof(buf) );
    /* A dungeon piece's name in its quality's colour, or with its tag
       (dungeon_compare.c); every other item's exactly as it was. */
    {
        char named[MAX_STRING_LENGTH];
        const char *text = fShort ? obj->short_descr : obj->description;

        if ( text != NULL )
            toc_strlcat( buf, dungeon_item_list_name( ch, obj, text, named, sizeof(named) ),
                         sizeof(buf) );
    }

    return buf;
}


/*
 * Show a list to a character.
 * Can coalesce duplicated items.
 */
void show_list_to_char( OBJ_DATA *list, CHAR_DATA *ch, bool fShort, bool fShowNothing )
{
    char buf[MAX_STRING_LENGTH];
    char **prgpstrShow;
    int *prgnShow;
    char *pstrShow;
    OBJ_DATA *obj;
    int nShow;
    int iShow;
    int count;
    size_t count_size;
    bool fCombine;

    if ( ch->desc == NULL )
	return;

    /*
     * Alloc space for output lines. Use calloc/free rather than alloc_mem
     * so large containers (like Hermione's beaded handbag) never trip
     * alloc_mem's 32 KB block ceiling at 4,089 items.
     */
    count = 0;
    for ( obj = list; obj != NULL; obj = obj->next_content )
	count++;
    if ( count == 0 )
    {
	if ( fShowNothing )
	{
	    if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
		send_to_char( "     ", ch );
	    send_to_char( "Nothing.\n\r", ch );
	}
	return;
    }
    count_size  = (size_t) count;
    prgpstrShow	= calloc( count_size, sizeof(char *) );
    prgnShow    = calloc( count_size, sizeof(int) );
    if ( prgpstrShow == NULL || prgnShow == NULL )
    {
	bug( "show_list_to_char: out of memory for %d items.", count );
	free( prgpstrShow );
	free( prgnShow );
	return;
    }
    nShow	= 0;

    /*
     * Format the list of objects.
     */
    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE && can_see_obj( ch, obj ) )
	{
	    if(obj->item_type == ITEM_MANIPULATION ||
	       IS_SET( obj->extra_flags2, ITEM2_NO_CAN_SEE) )
	      continue;

	    pstrShow = format_obj_to_char( obj, ch, fShort );
	    fCombine = false;

	    if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
	    {
		/*
		 * Look for duplicates, case sensitive.
		 * Matches tend to be near end so run loop backwords.
		 */
		for ( iShow = nShow - 1; iShow >= 0; iShow-- )
		{
		    if ( !strcmp( prgpstrShow[iShow], pstrShow ) )
		    {
			prgnShow[iShow]++;
			fCombine = true;
			break;
		    }
		}
	    }

	    /*
	     * Couldn't combine, or didn't want to.
	     */
	    if ( !fCombine )
	    {
		prgpstrShow [nShow] = str_dup( pstrShow );
		prgnShow    [nShow] = 1;
		nShow++;
	    }
	}
    }

    /*
     * Output the formatted list.
     */
    for ( iShow = 0; iShow < nShow; iShow++ )
    {
	if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
	{
	    if ( prgnShow[iShow] != 1 )
	    {
		snprintf(buf, sizeof(buf), "(%2d) ", prgnShow[iShow] );
		send_to_char( buf, ch );
	    }
	    else
	    {
		send_to_char( "     ", ch );
	    }
	}
	send_to_char( prgpstrShow[iShow], ch );
	send_to_char( "\n\r", ch );
	free_string( prgpstrShow[iShow] );
    }

    if ( fShowNothing && nShow == 0 )
    {
	if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
	    send_to_char( "     ", ch );
	send_to_char( "Nothing.\n\r", ch );
    }

    /*
     * Clean up.
     */
    free( prgpstrShow );
    free( prgnShow );

    return;
}


void show_char_to_char_0( CHAR_DATA *victim, CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    bool red_ganon;
    /* A DISGUISE in the room's list: the disguise in place of the name
       and title, to all but staff and those fighting them
       (abilities_trick.c). */
    const char *disguise = disguise_seen( victim, ch );

    buf[0] = '\0';
    red_ganon = is_red_hyrule_ganon( victim );

    if(victim->ridden)
      return;

    if(IS_NPC(victim) && ch->questmob > 0 && victim->pIndexData->vnum ==
        ch->questmob )
        toc_strlcat( buf, "[TARGET] ", sizeof(buf) );

    /* The floor's guardian: kill it for the stair down (owner, Dec 3, 2026). */
    if ( dungeon_guardian_mob( victim ) )
        toc_strlcat( buf, "(Guardian) ", sizeof(buf) );

if(!scan)
  {
    if ( !IS_NPC(victim) && !victim->desc )
        toc_strlcat( buf, "(Linkdead) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_INVISIBLE) )
        toc_strlcat( buf, "(Invis) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_FLYING) )
        toc_strlcat( buf, "(Flying) ", sizeof(buf) );

    if ( IS_AFFECTED(victim, AFF_SWIM)
         && (victim->in_room->sector_type == SECT_WATER_NOSWIM
         || victim->in_room->sector_type == SECT_WATER_SWIM) )
        toc_strlcat( buf, "(Swimming) ", sizeof(buf) );

    if ( !IS_NPC(victim)
         && IS_SET(victim->act, PLR_WIZINVIS) )
        toc_strlcat( buf, "(Wizi) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_HIDE) )
        toc_strlcat( buf, "(Hide) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_CHARM) )
        toc_strlcat( buf, "(Charmed) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_PASS_DOOR) )
        toc_strlcat( buf, "(Translucent) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_FAERIE_FIRE) )
        toc_strlcat( buf, "(Pink Aura) ", sizeof(buf) );
    if ( IS_AFFECTED(victim, AFF_SANCTUARY) )
        toc_strlcat( buf, "(White Aura) ", sizeof(buf) );
    if ( IS_EVIL(victim)
    &&   IS_AFFECTED(ch, AFF_DETECT_EVIL) )
        toc_strlcat( buf, "(Red Aura) ", sizeof(buf) );
    if ( IS_GOOD(victim)
    &&   IS_AFFECTED2(ch, AFF2_DETECT_GOOD) )
        toc_strlcat( buf, "(Silver Aura) ", sizeof(buf) );
    if ( IS_AFFECTED2(victim, AFF2_STEALTH) )
        toc_strlcat( buf, "(Stealth Mode) ", sizeof(buf) );
    if ( IS_AFFECTED2(victim, AFF2_SHADOWMELD) )
        toc_strlcat( buf, "(Shadowmelded) ", sizeof(buf) );
    if ( IS_AFFECTED2(victim, AFF2_FLAMING_HOT) )
        toc_strlcat( buf, "(Flaming) ", sizeof(buf) );
    if ( IS_AFFECTED2(victim, AFF2_FLAMING_COLD) )
        toc_strlcat( buf, "(Frosty) ", sizeof(buf) );
    if ( IS_AFFECTED2(victim, AFF2_FORCE_SWORD) )
        toc_strlcat( buf, "(Guarded) ", sizeof(buf) );
    if ( IS_AFFECTED2(victim, AFF2_GHOST) )
        toc_strlcat( buf, "(Ghostly) ", sizeof(buf) );
    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_TRAITOR ) )
        toc_strlcat( buf, "(TRAITOR) ", sizeof(buf) );

  }

  if ( scan )
  {
    buf[0] = '\0';
    if ( disguise != NULL )
      snprintf(buf, sizeof(buf), "%-25s", disguise );
    else if (!IS_NPC(victim) )
      snprintf(buf, sizeof(buf), "%-25s", victim->name );
    else
      snprintf(buf, sizeof(buf), "%-25s", victim->short_descr );
    send_to_char( buf, ch );
    return;
  }
  else
  {
    if( victim->position == victim->start_pos
         && victim->long_descr[0] != '\0')
    {
      size_t end;
      char tagged[MAX_STRING_LENGTH];

      /* A dungeon champion's or rare elite's tag (dungeon_events.c). */
      toc_strlcat( buf, dungeon_event_list_name( ch, victim, victim->long_descr, tagged,
                                                 sizeof(tagged) ), sizeof(buf) );
      /* A long description is meant to end its own line, and 19 in the
         area files do not (prison.are's gangster among them): two of
         them in a room ran together on one line (owner, 2026-11-29). */
      end = strlen( buf );
      if ( end > 0 && buf[end - 1] != '\n' && buf[end - 1] != '\r' )
        toc_strlcat( buf, "\n\r", sizeof(buf) );
      send_to_char( buf, ch );
      return;
    }

  }

  if ( red_ganon )
      toc_strlcat( buf, "{0C", sizeof(buf) );
  toc_strlcat( buf, disguise != NULL ? disguise : PERS( victim, ch ), sizeof(buf) );


  if ( disguise == NULL && !IS_NPC(victim) && !IS_SET(ch->comm, COMM_BRIEF) )
  {
    if( victim->pcdata->mounted )
    {
      toc_strlcat( buf, " the ", sizeof(buf) );
      toc_strlcat( buf, title_table [victim->class] [victim->level]
                         [victim->sex == SEX_FEMALE ? 1 : 0], sizeof(buf) );
     }
     else
       toc_strlcat( buf, victim->pcdata->title, sizeof(buf) );
  }

  if(scan)
      return;

  if(!IS_NPC(victim) && victim->pet != NULL && victim->pcdata->mounted )
  {
     toc_strlcat(buf, " is here, riding on the back of ", sizeof(buf));
     if(can_see(ch,victim->pet) )
         toc_strlcat( buf, PERS( victim->pet, ch ), sizeof(buf) );
     else
       toc_strlcat( buf,"something", sizeof(buf));

     toc_strlcat( buf, ".", sizeof(buf) );
  }
  else
  {
   switch ( victim->position )
   {
    case POS_DEAD:     toc_strlcat( buf, " is DEAD!!", sizeof(buf) );              break;
    case POS_MORTAL:   toc_strlcat( buf, " is mortally wounded.", sizeof(buf) );   break;
    case POS_INCAP:    toc_strlcat( buf, " is incapacitated.", sizeof(buf) );      break;
    case POS_STUNNED:  toc_strlcat( buf, " is lying here stunned.", sizeof(buf) ); break;
    case POS_SLEEPING: toc_strlcat( buf, " is sleeping here.", sizeof(buf) );      break;
    case POS_RESTING:  toc_strlcat( buf, " is resting here.", sizeof(buf) );       break;
    case POS_SITTING:  toc_strlcat( buf, " is sitting here.", sizeof(buf) );	 break;
    case POS_STANDING: toc_strlcat( buf, " is here.", sizeof(buf) );               break;
    case POS_FIGHTING:
	toc_strlcat( buf, " is here, fighting ", sizeof(buf) );
	if ( victim->fighting == NULL )
	    toc_strlcat( buf, "thin air??", sizeof(buf) );
	else if ( victim->fighting == ch )
	    toc_strlcat( buf, "YOU!", sizeof(buf) );
	else if ( victim->in_room == victim->fighting->in_room )
	{
	    toc_strlcat( buf, PERS( victim->fighting, ch ), sizeof(buf) );
	    toc_strlcat( buf, ".", sizeof(buf) );
	}
	else
	    toc_strlcat( buf, "somone who left??", sizeof(buf) );
	break;
   }
  }
    if ( red_ganon )
        toc_strlcat( buf, "{00", sizeof(buf) );
    toc_strlcat( buf, "\n\r", sizeof(buf) );
    buf[0] = UPPER(buf[0]);
    {
        /* A dungeon champion or rare elite in a fight keeps its tag. */
        char tagged[MAX_STRING_LENGTH];

        send_to_char( dungeon_event_list_name( ch, victim, buf, tagged, sizeof(tagged) ), ch );
    }
    return;
}


void show_char_to_char_1( CHAR_DATA *victim, CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;
    int iWear;
    int percent;
    bool found;
    const char *disguise = disguise_seen( victim, ch );   /* abilities_trick.c */

    bestiary_note_seen( ch, victim );       /* looked at: bestiary.c */

    if ( can_see( victim, ch ) )
    {
	if (ch == victim)
	    act( "$n looks at $mself.",ch,NULL,NULL,TO_ROOM);
	else
	{
	    act( "$n looks at you.", ch, NULL, victim, TO_VICT    );
	    act( "$n looks at $N.",  ch, NULL, victim, TO_NOTVICT );
        }
    }

    if ( is_red_hyrule_ganon( victim ) )
    {
        send_to_char(
            "{0CGanon's body is blazing bright red, and he no longer fights back. Wield the Silver Arrow and type SHOOT GANON now!{00\n\r",
            ch );
    }

    if ( disguise != NULL )
    {
	send_to_char( "A disguise hides whoever is underneath; nothing about them looks familiar.\n\r", ch );
    }
    else if ( victim->description[0] != '\0' )
    {
	send_to_char( victim->description, ch );
    }
    else
    {
	act( "You see nothing special about $M.", ch, NULL, victim, TO_CHAR );
    }
    event_boss_show_drops( victim, ch );

    if ( victim->max_hit > 0 )
	percent = pool_percent( victim->hit, victim->max_hit );
    else
	percent = -1;

    toc_strlcpy( buf, disguise != NULL ? disguise : PERS(victim, ch), sizeof(buf) );

    if (percent >= 100)
        toc_strlcat( buf, " is in excellent condition.\n\r", sizeof(buf));
    else if (percent >= 90)
        toc_strlcat( buf, " has a few bruises.\n\r", sizeof(buf));
    else if (percent >= 80)
        toc_strlcat( buf," has been battered quite a bit.\n\r", sizeof(buf));
    else if (percent >=  70)
        toc_strlcat( buf, " is injured.\n\r", sizeof(buf));
    else if (percent >= 60)
        toc_strlcat( buf, " is wounded.\n\r", sizeof(buf));
    else if (percent >= 50)
        toc_strlcat ( buf, " has some nasty wounds.\n\r", sizeof(buf));
    else if (percent >= 40 )
        toc_strlcat (buf, " is bleeding profusely.\n\r", sizeof(buf));
    else if (percent >= 30 )
        toc_strlcat (buf, " is pretty hurt.\n\r", sizeof(buf));
    else if (percent >= 20 )
        toc_strlcat (buf, " is a bloody mess.\n\r", sizeof(buf));
    else if (percent >= 10 )
        toc_strlcat (buf, " is in critical condition.\n\r", sizeof(buf));
    else
        toc_strlcat(buf, " is dying.\n\r", sizeof(buf));

    buf[0] = UPPER(buf[0]);
    send_to_char( buf, ch );

    found = false;
    for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
    {
	if ( ( obj = get_eq_char( victim, iWear ) ) != NULL
	&&   can_see_obj( ch, obj ) )
	{
	    if ( !found )
	    {
		send_to_char( "\n\r", ch );
		if ( disguise != NULL )
		{
		    snprintf( buf, sizeof(buf), "%s is using:\n\r", disguise );
		    buf[0] = UPPER(buf[0]);
		    send_to_char( buf, ch );
		}
		else
		    act( "$N is using:", ch, NULL, victim, TO_CHAR );
		found = true;
	    }

	    if( iWear == WEAR_SHIELD
	    &&  obj->item_type == ITEM_WEAPON)
	    {
	      send_to_char("<secondary weapon>  ",ch);
	    }
	    else
	      send_to_char( where_name[iWear], ch );

	    send_to_char( format_obj_to_char( obj, ch, true ), ch );
	    send_to_char( "\n\r", ch );
	}
    }

    if ( victim != ch
    &&   !IS_NPC(ch)
    &&   ch->pcdata->learned[gsn_peek] > 0
    &&   skill_roll_landed( ch, number_percent( ) < ch->pcdata->learned[gsn_peek] ) )
    {
	send_to_char( "\n\rYou peek at the inventory:\n\r", ch );
	check_improve(ch,gsn_peek,true,4);
	show_list_to_char( victim->carrying, ch, true, true );
    }

    return;
}


void show_char_to_char( CHAR_DATA *list, CHAR_DATA *ch )
{
    CHAR_DATA *rch;

    for ( rch = list; rch != NULL; rch = rch->next_in_room )
    {
	if ( rch == ch )
	    continue;

	if ( wizinvis_hides( rch, ch ) )
	    continue;

	if ( can_see( ch, rch ) )
	{
	    show_char_to_char_0( rch, ch );
	    bestiary_note_seen( ch, rch );      /* the bestiary: bestiary.c */
	}
	else if ( room_is_dark( ch->in_room )
	&&        IS_AFFECTED(rch, AFF_INFRARED ) )
	{
	    send_to_char( "You see glowing red eyes watching YOU!\n\r", ch );
	}
    }

    return;
}


bool check_blind( CHAR_DATA *ch )
{

    if (!IS_NPC(ch)
    &&  (IS_SET(ch->act,PLR_HOLYLIGHT) || triforce_sight(ch)))
	return true;

    if ( IS_AFFECTED(ch, AFF_BLIND) )
    {
	send_to_char( "You can't see a thing!\n\r", ch );
	return false;
    }

    return true;
}

/* changes your scroll */
void do_scroll(CHAR_DATA *ch, char *argument)
{
    char arg[MAX_INPUT_LENGTH];
    char buf[100];
    int lines;

    one_argument(argument,arg);

    if (arg[0] == '\0')
    {
	if (ch->lines == 0)
	    send_to_char("You do not page long messages.\n\r",ch);
	else
	{
	    snprintf(buf, sizeof(buf),"You currently display %d lines per page.\n\r",
		    ch->lines + 2);
	    send_to_char(buf,ch);
	}

	/* Mention a client-reported window size, if we were told one. */
	if (ch->desc != NULL && ch->desc->term_height > 0)
	{
	    snprintf(buf, sizeof(buf),
		"Your client reports a %dx%d window; use SCROLL AUTO to match it.\n\r",
		ch->desc->term_width, ch->desc->term_height);
	    send_to_char(buf,ch);
	}
	return;
    }

    /*
     * Opt in to the size the client negotiated over NAWS. This is a request
     * rather than something applied automatically, because lines == 0 means
     * the player turned paging off on purpose.
     */
    if (!str_prefix(arg,"auto"))
    {
	if (ch->desc == NULL || ch->desc->term_height <= 0)
	{
	    send_to_char("Your client has not told us its window size.\n\r",ch);
	    return;
	}

	ch->lines = (sh_int)(ch->desc->term_height - 2);
	snprintf(buf, sizeof(buf),"Scroll set to %d lines to match your window.\n\r",
		ch->desc->term_height);
	send_to_char(buf,ch);
	return;
    }

    if (!parse_int(arg, INT_MIN, INT_MAX, &lines))
    {
	send_to_char("You must provide a number.\n\r",ch);
	return;
    }

    if (lines == 0)
    {
        send_to_char("Paging disabled.\n\r",ch);
        ch->lines = 0;
        return;
    }

    if (lines < 10 || lines > 100)
    {
	send_to_char("You must provide a reasonable number.\n\r",ch);
	return;
    }

    snprintf(buf, sizeof(buf),"Scroll set to %d lines.\n\r",lines);
    send_to_char(buf,ch);
    ch->lines = lines - 2;
}

/* RT does socials */
void do_socials(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    char buf[MAX_STRING_LENGTH];
    int iSocial;
    int col;

    col = 0;

    for (iSocial = 0; social_table[iSocial].name[0] != '\0'; iSocial++)
    {
	snprintf(buf, sizeof(buf), "\x02\x02%-12s\x02\x01", social_table[iSocial].name );
	send_to_char(buf,ch);
	if (++col % 6 == 0)
	    send_to_char("\n\r",ch);
    }

    if ( col % 6 != 0)
	send_to_char("\n\r",ch);
    return;
}


/* RT Commands to replace news, motd, imotd, etc from ROM */

void do_news(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    do_help(ch,"news");
}

void do_motd(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    do_help(ch,"motd");
}

void do_imotd(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    do_help(ch,"imotd");
}

void do_rules(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    do_help(ch,"rules");
}

void do_story(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    do_help(ch,"story");
}


/* RT this following section holds all the auto commands from ROM, as well as
   replacements for config */

void do_autolist(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    /* lists most player flags */
    if (IS_NPC(ch))
      return;

    send_to_char("   action     status\n\r",ch);
    send_to_char("---------------------\n\r",ch);

    send_to_char("autoassist     ",ch);
    if (IS_SET(ch->act,PLR_AUTOASSIST))
        send_to_char("ON\n\r",ch);
    else
        send_to_char("OFF\n\r",ch);

    send_to_char("autoexit       ",ch);
    if (IS_SET(ch->act,PLR_AUTOEXIT))
        send_to_char("ON\n\r",ch);
    else
        send_to_char("OFF\n\r",ch);

    send_to_char("autogold       ",ch);
    if (IS_SET(ch->act,PLR_AUTOGOLD))
        send_to_char("ON\n\r",ch);
    else
        send_to_char("OFF\n\r",ch);

    send_to_char("autoloot       ",ch);
    if (IS_SET(ch->act,PLR_AUTOLOOT))
        send_to_char("ON\n\r",ch);
    else
        send_to_char("OFF\n\r",ch);

    send_to_char("autosac        ",ch);
    if (IS_SET(ch->act,PLR_AUTOSAC))
        send_to_char("ON\n\r",ch);
    else
        send_to_char("OFF\n\r",ch);

    send_to_char("autosplit      ",ch);
    if (IS_SET(ch->act,PLR_AUTOSPLIT))
        send_to_char("ON\n\r",ch);
    else
        send_to_char("OFF\n\r",ch);

    send_to_char("prompt         ",ch);
    if (IS_SET(ch->comm,COMM_PROMPT))
	send_to_char("ON\n\r",ch);
    else
	send_to_char("OFF\n\r",ch);
    send_to_char("combine items  ",ch);
    if (IS_SET(ch->comm,COMM_COMBINE))
	send_to_char("ON\n\r",ch);
    else
	send_to_char("OFF\n\r",ch);
    if (!IS_SET(ch->act,PLR_CANLOOT))
	send_to_char("Your corpse is safe from thieves.\n\r",ch);
    else
        send_to_char("Your corpse may be looted.\n\r",ch);

    if (IS_SET(ch->act,PLR_NOSUMMON))
	send_to_char("You cannot be summoned.\n\r",ch);
    else
	send_to_char("You can be summoned.\n\r",ch);

    if (IS_SET(ch->act,PLR_NOFOLLOW))
	send_to_char("You do not welcome followers.\n\r",ch);
    else
	send_to_char("You accept followers.\n\r",ch);
}

void do_autoassist(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
        return;

    if (IS_SET(ch->act,PLR_AUTOASSIST))
    {
      send_to_char("Autoassist removed.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_AUTOASSIST);
    }
    else
    {
      send_to_char("You will now assist when needed.\n\r",ch);
      SET_BIT(ch->act,PLR_AUTOASSIST);
    }
}

void do_autoexit(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
        return;

    if (IS_SET(ch->act,PLR_AUTOEXIT))
    {
      send_to_char("Exits will no longer be displayed.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_AUTOEXIT);
    }
    else
    {
      send_to_char("Exits will now be displayed.\n\r",ch);
      SET_BIT(ch->act,PLR_AUTOEXIT);
    }
}

void do_autogold(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
        return;

    if (IS_SET(ch->act,PLR_AUTOGOLD))
    {
      send_to_char("Autogold removed.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_AUTOGOLD);
    }
    else
    {
      send_to_char("Automatic gold looting set.\n\r",ch);
      SET_BIT(ch->act,PLR_AUTOGOLD);
    }
}

void do_autoloot(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
        return;

    if (IS_SET(ch->act,PLR_AUTOLOOT))
    {
      send_to_char("Autolooting removed.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_AUTOLOOT);
    }
    else
    {
      send_to_char("Automatic corpse looting set.\n\r",ch);
      SET_BIT(ch->act,PLR_AUTOLOOT);
    }
}

void do_autosac(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
        return;

    if (IS_SET(ch->act,PLR_AUTOSAC))
    {
      send_to_char("Autosacrificing removed.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_AUTOSAC);
    }
    else
    {
      send_to_char("Automatic corpse sacrificing set.\n\r",ch);
      SET_BIT(ch->act,PLR_AUTOSAC);
    }
}

void do_autosplit(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
      return;

    if (IS_SET(ch->act,PLR_AUTOSPLIT))
    {
      send_to_char("Autosplitting removed.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_AUTOSPLIT);
    }
    else
    {
      send_to_char("Automatic gold splitting set.\n\r",ch);
      SET_BIT(ch->act,PLR_AUTOSPLIT);
    }
}

void do_brief(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_SET(ch->comm,COMM_BRIEF))
    {
      send_to_char("Full descriptions activated.\n\r",ch);
      REMOVE_BIT(ch->comm,COMM_BRIEF);
    }
    else
    {
      send_to_char("Short descriptions activated.\n\r",ch);
      SET_BIT(ch->comm,COMM_BRIEF);
    }
}

/*
 * SCREENREADER (2026-11-15): text for reading aloud. No colour, rules and
 * box borders taken out of what commands send (reader_simplify, color.c);
 * COLOR's own setting is kept for when it is turned off. Saved.
 */
/*
 * SCREENREADER COMBAT (2026-11-27): how many routine blow lines -- "Your
 * slash hits the goblin", "The goblin misses you" -- a player is sent.
 * FULL every one; BRIEF only their own blows and those at them, and only
 * those that land; QUIET none, but a blow at them that takes a tenth of
 * their health or more always comes. Nothing else is touched: deaths,
 * kills, fleeing, disarms, bleeding and dying warnings, prompts, tells,
 * says and channels come at every setting. Works with or without
 * SCREENREADER ON, and in any client (Mudlet, telnet, the website).
 */
bool combat_blow_wanted( CHAR_DATA *to, bool victim, bool attacker, int dam )
{
    int level;

    if ( to == NULL || IS_NPC(to) || to->pcdata == NULL )
        return true;
    level = to->pcdata->combat_verbosity;
    if ( level <= 0 )
        return true;
    if ( victim && dam > 0 && to->max_hit > 0 && (long) dam * 10 >= (long) to->max_hit )
        return true;
    if ( level >= 2 )
        return false;
    return ( victim || attacker ) && dam > 0;
}

static const char *const combat_verbosity_name[3] = { "full", "brief", "quiet" };

static void screenreader_combat( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    int level;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Combat lines: %s.  SCREENREADER COMBAT FULL, BRIEF or QUIET.\n\r",
                  combat_verbosity_name[URANGE( 0, ch->pcdata->combat_verbosity, 2 )] );
        send_to_char( buf, ch );
        return;
    }
    for ( level = 0; level < 3; level++ )
        if ( !str_prefix( arg, combat_verbosity_name[level] ) )
            break;
    if ( level >= 3 )
    {
        send_to_char( "Syntax: screenreader combat [full|brief|quiet]\n\r", ch );
        return;
    }
    ch->pcdata->combat_verbosity = level;
    save_char_obj( ch );
    send_to_char( level == 0 ? "Combat lines: full -- every blow.\n\r"
                : level == 1 ? "Combat lines: brief -- your blows and those at you that land.\n\r"
                : "Combat lines: quiet -- none, but a big blow at you.  Deaths, warnings,\n\r"
                  "prompts and speech always come.\n\r", ch );
}

void do_screenreader( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    bool on;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    argument = one_argument( argument, arg );
    if ( !str_cmp( arg, "combat" ) )
    {
        screenreader_combat( ch, argument );
        return;
    }
    if ( arg[0] == '\0' )
        on = !ch->pcdata->screenreader;
    else if ( !str_cmp( arg, "on" ) )
        on = true;
    else if ( !str_cmp( arg, "off" ) )
        on = false;
    else
    {
        send_to_char( "Syntax: screenreader [on|off]\n\r"
                      "        screenreader combat [full|brief|quiet]\n\r", ch );
        return;
    }
    ch->pcdata->screenreader = on;
    if ( ch->desc != NULL )
        ch->desc->gmcp_status_valid = false;
    save_char_obj( ch );
    if ( on )
        send_to_char( "Screen reader mode is on: no colour, and lines drawn only to decorate are\n\r"
                      "left out.  You may also want BRIEF (shorter rooms), SCROLL 0 (no paging)\n\r"
                      "and PROMPT to make the prompt shorter.  SCREENREADER OFF puts it back.\n\r", ch );
    else
        send_to_char( "Screen reader mode is off; colour is back to your COLOR setting.\n\r", ch );
}

void do_compact(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_SET(ch->comm,COMM_COMPACT))
    {
      send_to_char("Compact mode removed.\n\r",ch);
      REMOVE_BIT(ch->comm,COMM_COMPACT);
    }
    else
    {
      send_to_char("Compact mode set.\n\r",ch);
      SET_BIT(ch->comm,COMM_COMPACT);
    }
}

/*
 * Everything write_prompt() substitutes, so `prompt codes' can list it
 * without anyone having to read comm.c.  Keep this in step with the switch
 * in write_prompt(); it is the only copy players ever see.
 */
const struct prompt_code prompt_codes[] =
{
    { "%h", "current hit points"     }, { "%H", "maximum hit points"    },
    { "%m", "current mana"           }, { "%M", "maximum mana"          },
    { "%v", "current movement"       }, { "%V", "maximum movement"      },
    { "%e", "experience to level"    }, { "%X", "total experience"      },
    { "%g", "gold"                   }, { "%s", "silver"                },
    { "%r", "room name"              }, { "%R", "room vnum (staff)"     },
    { "%c", "your regular colour"    }, { "%C", "your highlight colour" },
    { "%%", "a literal percent sign" }, { NULL, NULL                    }
};

/* What `prompt room on' appends.  Removed verbatim by `prompt room off'. */
#define PROMPT_ROOM_TOKEN   " [%R]"

static const char *prompt_current( CHAR_DATA *ch )
{
    if ( ch->prompt != NULL && ch->prompt[0] != '\0' )
        return ch->prompt;
    return default_prompt_text();
}

/*
 * Store a format, tidying it the way the old code did: tildes smashed so
 * the string survives the player file, and a trailing %c so a colour code
 * in the prompt does not bleed into whatever prints next.
 */
void prompt_store( CHAR_DATA *ch, const char *format )
{
    char buf[MAX_INPUT_LENGTH];

    toc_strlcpy( buf, format, sizeof(buf) );
    smash_tilde( buf );
    if ( buf[0] != '\0' && str_suffix( "%c", buf ) )
        toc_strlcat( buf, "%c", sizeof(buf) );

    free_string( ch->prompt );
    ch->prompt = str_dup( buf );
}

static bool prompt_strip( char *buf, const char *token )
{
    char *at = strstr( buf, token );

    if ( at == NULL )
        return FALSE;

    memmove( at, at + strlen(token), strlen( at + strlen(token) ) + 1 );
    return TRUE;
}

static void prompt_show( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "Your prompt: %s\n\r", prompt_current( ch ) );
    send_to_char( buf, ch );

    if ( ch->prompt == NULL || ch->prompt[0] == '\0' )
        send_to_char( "  (that is the default -- you have not set one)\n\r", ch );

    snprintf( buf, sizeof(buf), "Prompt display is %s.\n\r",
              IS_SET(ch->comm, COMM_PROMPT) ? "on" : "off" );
    send_to_char( buf, ch );

    send_to_char( "\n\r", ch );
    send_to_char( "  prompt codes          list what you can put in a prompt\n\r", ch );
    send_to_char( "  prompt <format>       set it\n\r", ch );
    send_to_char( "  prompt default        back to the standard one\n\r", ch );
    send_to_char( "  prompt on | off       show or hide the prompt entirely\n\r", ch );
    if ( IS_IMMORTAL(ch) )
        send_to_char( "  prompt room on | off  show the room vnum in your prompt\n\r", ch );
}

static void prompt_show_codes( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int i;
    int col = 0;

    send_to_char( "Codes you can use in a prompt:\n\r", ch );
    for ( i = 0; prompt_codes[i].code != NULL; i++ )
    {
        snprintf( buf, sizeof(buf), "  %-4s %-24s",
                  prompt_codes[i].code, prompt_codes[i].what );
        send_to_char( buf, ch );
        if ( ++col % 2 == 0 )
            send_to_char( "\n\r", ch );
    }
    if ( col % 2 != 0 )
        send_to_char( "\n\r", ch );

    snprintf( buf, sizeof(buf), "\n\rThe default is:  %s\n\r",
              default_prompt_text() );
    send_to_char( buf, ch );
    send_to_char( "Anything else in the format is printed as you typed it.\n\r", ch );
}

/*
 * `prompt room on|off' -- a shortcut for immortals, who want the vnum far
 * more often than anyone else and should not have to retype a whole format
 * string to get it.  %R itself stays available to everybody.
 */
static void prompt_room_toggle( CHAR_DATA *ch, const char *setting )
{
    char base[MAX_INPUT_LENGTH];
    size_t length;

    if ( !IS_IMMORTAL(ch) )
    {
        send_to_char( "That shortcut is for staff.  You can still put %R in a format yourself.\n\r", ch );
        return;
    }

    toc_strlcpy( base, prompt_current( ch ), sizeof(base) );

    if ( !str_cmp( setting, "on" ) )
    {
        if ( strstr( base, "%R" ) != NULL )
        {
            send_to_char( "Your prompt already shows the room vnum.\n\r", ch );
            return;
        }

        /* Trim the trailing blank the default ends with, so the token does
           not land after a stray space. */
        length = strlen( base );
        while ( length > 0 && base[length - 1] == ' ' )
            base[--length] = '\0';

        toc_strlcat( base, PROMPT_ROOM_TOKEN, sizeof(base) );
        toc_strlcat( base, " ", sizeof(base) );
        prompt_store( ch, base );
        send_to_char( "Your prompt now shows the room vnum.\n\r", ch );
        return;
    }

    if ( !str_cmp( setting, "off" ) )
    {
        if ( !prompt_strip( base, PROMPT_ROOM_TOKEN )
          && !prompt_strip( base, "%R" ) )
        {
            send_to_char( "Your prompt does not show the room vnum.\n\r", ch );
            return;
        }

        prompt_store( ch, base );
        send_to_char( "Your prompt no longer shows the room vnum.\n\r", ch );
        return;
    }

    send_to_char( "Syntax: prompt room on   or   prompt room off\n\r", ch );
}

void do_prompt(CHAR_DATA *ch, char *argument)
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char *rest;

    /* Bare `prompt' used to switch prompts off, which made the obvious way
       to ask what your prompt is also the way to lose it.  The help file
       has always described this behaviour; now the code matches. */
    if ( argument[0] == '\0' )
    {
        prompt_show( ch );
        return;
    }

    rest = one_argument( argument, arg1 );

    if ( !str_cmp( arg1, "codes" ) || !str_cmp( arg1, "help" ) )
    {
        prompt_show_codes( ch );
        return;
    }

    if ( !str_cmp( arg1, "on" ) )
    {
        SET_BIT( ch->comm, COMM_PROMPT );
        send_to_char( "You will now see prompts.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg1, "off" ) )
    {
        REMOVE_BIT( ch->comm, COMM_PROMPT );
        send_to_char( "You will no longer see prompts.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg1, "room" ) )
    {
        one_argument( rest, arg2 );
        prompt_room_toggle( ch, arg2 );
        return;
    }

    if ( !str_cmp( arg1, "default" ) || !str_cmp( arg1, "all" ) )
    {
        free_string( ch->prompt );
        ch->prompt = str_dup( "" );
        snprintf( buf, sizeof(buf), "Prompt set back to the default: %s\n\r",
                  default_prompt_text() );
        send_to_char( buf, ch );
        return;
    }

    /* Anything else is a format string. */
    if ( strlen( argument ) > PROMPT_MAX_LENGTH )
    {
        char trimmed[PROMPT_MAX_LENGTH + 1];

        toc_strlcpy( trimmed, argument, sizeof(trimmed) );
        prompt_store( ch, trimmed );
        snprintf( buf, sizeof(buf),
            "That was longer than %d characters, so it was trimmed.\n\r",
            PROMPT_MAX_LENGTH );
        send_to_char( buf, ch );
    }
    else
    {
        prompt_store( ch, argument );
    }

    snprintf( buf, sizeof(buf), "Prompt set to %s\n\r", ch->prompt );
    send_to_char( buf, ch );
    return;
}

/*
 * Back on, 2026-10-01. The command had been commented out of the table
 * while everything it controls stayed live: new characters are created
 * with COMM_COMBINE set, every inventory and look honours it, and HELP
 * COMBINE described a command nobody could type -- so a player who
 * wanted the long list had no way to get it.
 */
/*
 * COMBINE <item>: things that are made whole from their parts. COMBINE on
 * its own is still the inventory display toggle it always was; with an
 * argument it looks for a recipe. One recipe so far: the nine Triforce
 * pieces, one from each of Hyrule's dungeon guardians, make the complete
 * Triforce. The parts must be carried -- in hand, worn or loose in the
 * inventory -- and are used up.
 */
typedef struct combine_recipe
{
    const char *name;           /* what the player types */
    int         result;
    int         parts[9];       /* 0 ends the list */
    const char *missing;        /* said, with the count, when short */
    const char *made;           /* said when it works */
    const char *made_room;
} COMBINE_RECIPE;

static const COMBINE_RECIPE combine_recipes[] =
{
    { "triforce", OBJ_VNUM_HYRULE_TRIFORCE,
      { 30400, 30401, 30402, 30403, 30404, 30405, 30406, 30407, 30408 },
      "The Triforce is made from nine pieces, one from each of Hyrule's\n\r"
      "dungeon guardians, and you are carrying %d of them.\n\r",
      "The nine pieces rise from your hands, turn, and lock together into\n\r"
      "The Triforce, blazing with golden light!\n\r",
      "Nine golden pieces rise from $n's hands and lock together into\n\r"
      "The Triforce!" },
};

static OBJ_DATA *combine_find_part( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return obj;
    return NULL;
}

static void combine_recipe( CHAR_DATA *ch, const COMBINE_RECIPE *recipe )
{
    OBJ_INDEX_DATA *result_index;
    OBJ_DATA *result;
    OBJ_DATA *part;
    char buf[MAX_STRING_LENGTH];
    int have = 0;
    int need = 0;
    int i;

    for ( i = 0; i < 9 && recipe->parts[i] != 0; i++ )
    {
        need++;
        if ( combine_find_part( ch, recipe->parts[i] ) != NULL )
            have++;
    }
    if ( have < need )
    {
        snprintf( buf, sizeof(buf), recipe->missing, have );
        send_to_char( buf, ch );
        return;
    }
    if ( ( result_index = get_obj_index( recipe->result ) ) == NULL )
    {
        bug( "Do_combine: missing result vnum %d.", recipe->result );
        send_to_char( "Nothing happens.\n\r", ch );
        return;
    }

    for ( i = 0; i < need; i++ )
        if ( ( part = combine_find_part( ch, recipe->parts[i] ) ) != NULL )
            extract_obj( part );

    result = create_object( result_index, result_index->level );
    obj_to_char( result, ch );
    send_to_char( recipe->made, ch );
    act( recipe->made_room, ch, NULL, NULL, TO_ROOM );
    achievement_record_object( ch, recipe->result, true );
    save_char_obj( ch );
}

void do_combine(CHAR_DATA *ch, char *argument)
{
    char arg[MAX_INPUT_LENGTH];
    size_t i;

    one_argument( argument, arg );
    if ( arg[0] != '\0' )
    {
        if ( IS_NPC(ch) )
            return;
        for ( i = 0; i < sizeof(combine_recipes) / sizeof(combine_recipes[0]); i++ )
            if ( !str_prefix( arg, combine_recipes[i].name ) )
            {
                /* Nine pieces become one item: keep them as they were,
                   or make nothing. */
                if ( !player_milestone_required( ch, ch, "combine" ) )
                    return;
                combine_recipe( ch, &combine_recipes[i] );
                return;
            }
        /* Dungeons phase 2b: COMBINE <gem> [count] and COMBINE ALL <type>
           at Mirabel Ashgrove's bench (jeweler.c). */
        if ( jeweler_combine( ch, argument ) )
            return;
        send_to_char( "You know of nothing to make from that.  COMBINE TRIFORCE joins\n\r"
                      "the nine Triforce pieces; COMBINE alone switches how your\n\r"
                      "inventory is listed.\n\r", ch );
        return;
    }

    if (IS_SET(ch->comm,COMM_COMBINE))
    {
      send_to_char("Long inventory selected.\n\r",ch);
      REMOVE_BIT(ch->comm,COMM_COMBINE);
    }
    else
    {
      send_to_char("Combined inventory selected.\n\r",ch);
      SET_BIT(ch->comm,COMM_COMBINE);
    }
}
void do_noloot(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
      return;

    if (IS_SET(ch->act,PLR_CANLOOT))
    {
      send_to_char("Your corpse is now safe from thieves.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_CANLOOT);
    }
    else
    {
      send_to_char("Your corpse may now be looted.\n\r",ch);
      SET_BIT(ch->act,PLR_CANLOOT);
    }
}

void do_damagenumbers(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
      return;

    if (IS_SET(ch->act,PLR_DAMAGE_NUMBERS))
    {
      send_to_char("Actual Damage Numbers will not appear.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_DAMAGE_NUMBERS);
    }
    else
    {
      send_to_char("Actual Damage Numbers will appear.\n\r",ch);
      SET_BIT(ch->act,PLR_DAMAGE_NUMBERS);
    }
}

void do_nofollow(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
      return;

    if (IS_SET(ch->act,PLR_NOFOLLOW))
    {
      send_to_char("You now accept followers.\n\r",ch);
      REMOVE_BIT(ch->act,PLR_NOFOLLOW);
    }
    else
    {
      send_to_char("You no longer accept followers.\n\r",ch);
      SET_BIT(ch->act,PLR_NOFOLLOW);
      /* Charmed, you still follow: FOLLOW SELF is refused, and this was
         the way round it -- die_follower lets go of your own master too,
         which strips the charm (review, 2026-11-14). */
      if ( IS_AFFECTED(ch, AFF_CHARM) && ch->master != NULL )
	release_followers( ch );
      else
	die_follower( ch );
    }
}

void do_nosummon(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    if (IS_NPC(ch))
    {
      if (IS_SET(ch->imm_flags,IMM_SUMMON))
      {
	send_to_char("You are no longer immune to summon.\n\r",ch);
	REMOVE_BIT(ch->imm_flags,IMM_SUMMON);
      }
      else
      {
	send_to_char("You are now immune to summoning.\n\r",ch);
	SET_BIT(ch->imm_flags,IMM_SUMMON);
      }
    }
    else
    {
      if (IS_SET(ch->act,PLR_NOSUMMON))
      {
        send_to_char("You are no longer immune to summon.\n\r",ch);
        REMOVE_BIT(ch->act,PLR_NOSUMMON);
      }
      else
      {
	send_to_char("You are now immune to summoning.\n\r",ch);
        SET_BIT(ch->act,PLR_NOSUMMON);
      }
    }
}


/* RT added back for the hell of it */
void do_read (CHAR_DATA *ch, char *argument )
{
    if ( argument[0] == '\0' )
    {
        send_to_char( "Read what?\n\r", ch );
        return;
    }

    if ( !check_blind( ch ) )
        return;

    if ( !IS_NPC(ch)
        && !IS_SET(ch->act, PLR_HOLYLIGHT)
        && !triforce_sight( ch )
        && room_is_dark( ch->in_room )
        && !IS_AFFECTED(ch, AFF_INFRARED) )
    {
        send_to_char( "It is pitch black ... \n\r", ch );
        show_char_to_char( ch->in_room->people, ch );
        return;
    }

    /* The Marauder's Map in hand first, as LOOK (marauder_map_held_named). */
    if ( marauder_map_held_named( ch, argument ) && marauder_map_look( ch, argument ) )
        return;

    /* A Hyrule dungeon map or compass (hyrule.c); LOOK says the same. */
    if ( hyrule_look_tool( ch, argument ) )
        return;

    /* An area's map: reading it teaches it (maps.c). */
    if ( map_item_read( ch, argument ) )
        return;

    /* The Marauder's Map: dynamic local map and footsteps (marauder.c). */
    if ( marauder_map_look( ch, argument ) )
        return;

    /* The trial owl's envelope reads its hint (hp_trial.c). */
    if ( hp_trial_envelope_look( ch, argument ) )
        return;

    /* The Magic Book: every recipe BREW, CONCOCT and SCRIBE know. */
    {
        char arg[MAX_INPUT_LENGTH];
        OBJ_DATA *book;

        one_argument( argument, arg );
        if ( ( book = get_obj_here( ch, arg ) ) != NULL && craft_recipe_book( ch, book ) )
            return;
    }

    do_look(ch,argument);
}

void do_examine( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Examine what?\n\r", ch );
	return;
    }

    argument = one_argument( argument, arg );
    do_look( ch, arg );

    if ( ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	switch ( obj->item_type )
	{
	default:
	    break;

	case ITEM_DRINK_CON:
	case ITEM_CONTAINER:
	case ITEM_CORPSE_NPC:
	case ITEM_CORPSE_PC:
	    send_to_char( "When you look inside, you see:\n\r", ch );
	    snprintf(buf, sizeof(buf), "in %s %s", arg, argument );
	    do_look( ch, buf );
	}
    }

    return;
}


/*
 * "Closed gate", "Closed hatch": a closed exit is named by its own first
 * keyword, the word OPEN will answer to. It always said "Closed door",
 * so Mud School's gate -- keyword "gate" -- was listed as a door that
 * OPEN DOOR could not find.
 */
static const char *closed_exit_label( const EXIT_DATA *pexit,
                                      char *label, size_t size )
{
    char word[MAX_INPUT_LENGTH];

    if ( pexit->keyword == NULL || pexit->keyword[0] == '\0' )
        return "Closed door";

    one_argument( pexit->keyword, word );
    if ( word[0] == '\0' )
        return "Closed door";

    snprintf( label, size, "Closed %s", word );
    return label;
}

/*
 * Thanks to Zrin for auto-exit part.
 */
void do_exits( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char label[MAX_INPUT_LENGTH + 8];
    EXIT_DATA *pexit;
    bool found;
    bool fAuto;
    int door;

    buf[0] = '\0';
    fAuto  = !str_cmp( argument, "auto" );

    if ( !check_blind( ch ) )
	return;

    toc_strlcpy( buf, fAuto ? "[Exits:" : "Obvious exits:\n\r", sizeof(buf) );

    found = false;
    for ( door = 0; door <= 9; door++ )
    {
	if ( ( pexit = ch->in_room->exit[door] ) != NULL
	&&   pexit->u1.to_room != NULL
	&&   can_see_room(ch,pexit->u1.to_room)
	&&   !IS_SET(pexit->exit_info, EX_SECRET) )
	{
	    found = true;
	    if ( fAuto )
	    {
                toc_strlcat( buf, " ", sizeof(buf) );
                if ( IS_SET(pexit->exit_info, EX_CLOSED) )
                    toc_strlcat(buf, "(", sizeof(buf));
                toc_strlcat( buf, dir_name[door], sizeof(buf) );
                if ( IS_SET(pexit->exit_info, EX_CLOSED) )
                    toc_strlcat(buf, ")", sizeof(buf));
            }
            else
            {
                if (ch->level < LEVEL_IMMORTAL)
                {
                    size_t len = strlen(buf);
                    snprintf( buf + len, sizeof(buf) - len, "%-5s - %s\n\r",
                        capitalize( dir_name[door] ),
                        IS_SET(pexit->exit_info, EX_CLOSED)
                            ? closed_exit_label( pexit, label, sizeof(label) )
                            : (room_is_dark( pexit->u1.to_room )
                            && (!IS_AFFECTED(ch,AFF_INFRARED)))
                                ?  "Too dark to tell"
                                : pexit->u1.to_room->name
                        );
                }
                else
                {
                    size_t len = strlen(buf);
                    snprintf( buf + len, sizeof(buf) - len, "%-5s - [%d] %s\n\r",
                        capitalize( dir_name[door] ),
                        pexit->u1.to_room->vnum,
                        IS_SET(pexit->exit_info, EX_CLOSED)
                            ? closed_exit_label( pexit, label, sizeof(label) )
                            : pexit->u1.to_room->name
                        );
                }
            }
        }
    }

    if ( !found )
        toc_strlcat( buf, fAuto ? " none" : "None.\n\r", sizeof(buf) );

    if ( fAuto )
        toc_strlcat( buf, "]\n\r", sizeof(buf) );

    send_to_char( buf, ch );
    return;
}

void do_worth( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    char buf[MAX_STRING_LENGTH];

    if (IS_NPC(ch) || (IS_IMMORTAL(ch)))
    {
	snprintf(buf, sizeof(buf),"You have %ld platinum, %ld gold, %ld silver and %ld copper.\n\r",
        ch->new_platinum, ch->new_gold, ch->new_silver, ch->new_copper);
	send_to_char(buf,ch);
	return;
    }
    snprintf(buf, sizeof(buf), "You have %ld platinum, %ld gold, %ld silver, %ld copper\n\rand %ld experience (%ld exp to level).\n\r",
       ch->new_platinum, ch->new_gold, ch->new_silver, ch->new_copper, ch->exp, next_xp_level(ch)-ch->exp);
    send_to_char(buf,ch);
    return;
}


/* How well an armour class protects, for the line under the numbers. */
static const char *score_ac_words( int ac )
{
    if ( ac >= 101 )  return "hopelessly vulnerable to";
    if ( ac >= 80 )   return "defenseless against";
    if ( ac >= 60 )   return "barely protected from";
    if ( ac >= 40 )   return "slightly armored against";
    if ( ac >= 20 )   return "somewhat armored against";
    if ( ac >= 0 )    return "armored against";
    if ( ac >= -20 )  return "well-armored against";
    if ( ac >= -40 )  return "very well-armored against";
    if ( ac >= -60 )  return "heavily armored against";
    if ( ac >= -80 )  return "superbly armored against";
    if ( ac >= -100 ) return "almost invulnerable to";
    return "divinely armored against";
}

/*
 * SCORE, one box (owner, 2026-11-02) that fits whatever is in it
 * (2026-11-24). It was a frame of fixed printf widths, 62 columns, and a
 * width is only a minimum: hit points past 99,999 in a "%5d" -- a
 * COLOSSUS, a remort tank -- pushed that row's border out past the rest,
 * and each overflow found (the bank, the casino totals) was given a row of
 * its own to stop it. Now textbox.c measures every value first and sizes
 * the columns and the frame to the widest, so any number fits and every
 * bar still lines up. The box is never narrower than the old 62.
 */
void do_score( CHAR_DATA *ch, char *argument )
{
    static const char *ac_names[4] = { "piercing", "bashing", "slashing", "magic" };
    char buf[MAX_STRING_LENGTH];
    TEXT_BOX *box;
    int i;

    UNUSED_PARAM(argument);

    if (!IS_NPC(ch))
        achievement_check_state(ch, true);

    if ( (box = tbox_new( )) == NULL )
    {
        send_to_char( "Your score sheet cannot be drawn just now.\n\r", ch );
        return;
    }

    tbox_rule( box );
    tbox_row( box );
    tbox_cell( box, "Name:", "%s", ch->name );
    tbox_cell( box, "Level:", "%d", ch->level );
    tbox_cell( box, "Class:", "%s",
               IS_NPC(ch) ? "Mobile" : capitalize(class_table[ch->class].name) );
    tbox_row( box );
    tbox_cell( box, "Played:", "%d hours",
               ( ch->played + (int) (current_time - ch->logon) ) / 3600 );
    tbox_cell( box, "Sex:", "%s", ch->sex == 0 ? "Sexless"
                                 : ch->sex == 1 ? "Male" : "Female" );
    tbox_cell( box, "Guild:", "%s",
               IS_NPC(ch) ? "None" : capitalize(get_guildname(ch->pcdata->guild)) );
    tbox_row( box );
    tbox_cell( box, "Age:", "%d years", get_age(ch) );
    tbox_cell( box, "Race:", "%s", capitalize(race_table[ch->race].name) );
    tbox_cell( box, "Castle:", "%s",
               IS_NPC(ch) ? "None" : capitalize(get_castlename(ch->pcdata->castle)) );
    tbox_rule( box );

    tbox_row( box );
    tbox_cell( box, "Exp:", "%ld", ch->exp );
    tbox_cell( box, "Pracs:", "%d", IS_NPC(ch) ? 0 : ch->practice );
    tbox_cell( box, "Given Pks:", "%ld", IS_NPC(ch) ? 0 : ch->pcdata->pkills_given );
    tbox_row( box );
    tbox_cell( box, "To Level:", "%ld", IS_NPC(ch) ? 0 : next_xp_level(ch) - ch->exp );
    tbox_cell( box, "Trains:", "%d", IS_NPC(ch) ? 0 : ch->train );
    tbox_cell( box, "Recvd Pks:", "%ld", IS_NPC(ch) ? 0 : ch->pcdata->pkills_received );
    tbox_rule( box );

    tbox_row( box );
    tbox_cell( box, "Str:", "%d (%d)", ch->perm_stat[STAT_STR], get_curr_stat(ch,STAT_STR) );
    tbox_cell( box, "Hp:", "%d (%d)", ch->hit, ch->max_hit );
    tbox_cell( box, "Platinum:", "%ld", ch->new_platinum );
    tbox_row( box );
    tbox_cell( box, "Int:", "%d (%d)", ch->perm_stat[STAT_INT], get_curr_stat(ch,STAT_INT) );
    tbox_cell( box, "Mana:", "%d (%d)", ch->mana, ch->max_mana );
    tbox_cell( box, "Gold:", "%ld", ch->new_gold );
    tbox_row( box );
    tbox_cell( box, "Wis:", "%d (%d)", ch->perm_stat[STAT_WIS], get_curr_stat(ch,STAT_WIS) );
    tbox_cell( box, "Move:", "%d (%d)", ch->move, ch->max_move );
    tbox_cell( box, "Silver:", "%ld", ch->new_silver );
    tbox_row( box );
    tbox_cell( box, "Dex:", "%d (%d)", ch->perm_stat[STAT_DEX], get_curr_stat(ch,STAT_DEX) );
    tbox_cell( box, "", "%s", "" );
    tbox_cell( box, "Copper:", "%ld", ch->new_copper );
    tbox_row( box );
    tbox_cell( box, "Con:", "%d (%d)", ch->perm_stat[STAT_CON], get_curr_stat(ch,STAT_CON) );
    tbox_cell( box, "", "%s", "" );
    tbox_cell( box, "", "%s", "" );
    tbox_row( box );
    tbox_cell( box, "Lck:", "%d (%d)", ch->perm_stat[STAT_LCK], get_curr_stat(ch,STAT_LCK) );
    tbox_cell( box, "", "%s", "" );
    tbox_cell( box, "", "%s", "" );

    /* The bank and what interest has earned, each a row of its own: all
       four denominations, and a running total, since interest lands while
       you are offline and its notice scrolls past on login. */
    {
        char earned_buf[MAX_INPUT_LENGTH];
        long bank_copper = IS_NPC(ch) ? 0 : ch->pcdata->bank;
        long bank_platinum = bank_copper / COPPER_PER_PLATINUM;

        bank_copper %= COPPER_PER_PLATINUM;
        tbox_row( box );
        tbox_cell( box, "Bank:", "%ldp %ldg %lds %ldc", bank_platinum,
                   bank_copper / COPPER_PER_GOLD,
                   (bank_copper % COPPER_PER_GOLD) / COPPER_PER_SILVER,
                   bank_copper % COPPER_PER_SILVER );
        format_coins( IS_NPC(ch) ? 0 : ch->pcdata->bank_interest_total,
                      earned_buf, sizeof(earned_buf) );
        tbox_row( box );
        tbox_cell( box, "Interest:", "%s", earned_buf );
    }
    tbox_rule( box );

    tbox_row( box );
    tbox_cell( box, "Quest Points:", "%d", ch->questpoints );
    tbox_cell( box, "Coins carried:", "%ld", ch->new_platinum + ch->new_gold
                                           + ch->new_silver + ch->new_copper );
    if (!IS_NPC(ch))
    {
        tbox_row( box );
        tbox_cell( box, "Achievements:", "%d/%d", achievement_earned_count(ch),
                   achievement_catalog_count() );
        tbox_cell( box, "Achv points:", "%d", achievement_points(ch) );
        /* Dungeon Marks (dungeon_renown.c), once any were earned. */
        if ( ch->pcdata->renown.earned > 0 || ch->pcdata->renown.marks > 0 )
        {
            tbox_row( box );
            tbox_cell( box, "Dungeon Marks:", "%ld", ch->pcdata->renown.marks );
            tbox_cell( box, "Bounties done:", "%d", ch->pcdata->renown.bounties );
        }
    }
    tbox_row( box );
    tbox_cell( box, "Wimpy Points:", "%d", ch->wimpy );
    tbox_cell( box, "Items carried:", "%d (%d)", ch->carry_number, can_carry_n(ch) );
    tbox_row( box );
    tbox_cell( box, "Alignment:", "%d", ch->alignment );
    tbox_cell( box, "Encumbrance:", "%d (%d)", query_carry_weight(ch), can_carry_w(ch) );
    tbox_rule( box );

    tbox_row( box );
    tbox_cell( box, "Piercing AC:", "%d", GET_AC(ch,AC_PIERCE) );
    tbox_cell( box, "To Hit Bonus:", "%d", GET_HITROLL(ch) );
    tbox_row( box );
    tbox_cell( box, "Bashing AC:", "%d", GET_AC(ch,AC_BASH) );
    tbox_cell( box, "To Damage Bonus:", "%d", GET_DAMROLL(ch) );
    tbox_row( box );
    tbox_cell( box, "Slashing AC:", "%d", GET_AC(ch,AC_SLASH) );
    tbox_cell( box, "", "%s", "" );
    tbox_row( box );
    tbox_cell( box, "Magical AC:", "%d", GET_AC(ch,AC_EXOTIC) );
    tbox_cell( box, "", "%s", "" );
    tbox_rule( box );

    if ( !IS_NPC(ch) )
    {
        bool drunk = ch->pcdata->condition[COND_DRUNK] > 10;
        bool thirsty = ch->pcdata->condition[COND_THIRST] == 0;
        bool hungry = ch->pcdata->condition[COND_FULL] == 0;

        if (ch->level != get_trust(ch))
            tbox_text( box, "You have been trusted by the gods at level %d.",
                       get_trust(ch) );

        if ( drunk || thirsty || hungry )
            tbox_text( box, "You are %s%s%s%s%s.",
                drunk ? "drunk" : "",
                drunk && (thirsty || hungry) ? (thirsty && hungry ? ", " : " and ") : "",
                thirsty ? "thirsty" : "",
                thirsty && hungry ? " and " : "",
                hungry ? "hungry" : "" );

        if (ch->pcdata->mounted)
            tbox_text( box, "You are mounted on a steed." );

        /* The alignment tier (alignment.c); ALIGNMENT says the rest. */
        tbox_text( box, "You are %s.", alignment_tier_name(ch->alignment) );

        for (i = 0; i < 4; i++)
            tbox_text( box, "You are %s %s.", score_ac_words( GET_AC(ch,i) ),
                       ac_names[i] );
        tbox_rule( box );

        tbox_text( box, "Pkiller: %s  Flags:%s%s%s%s",
                   ch->pcdata->pk_state == 1 ? "Yes" : "No",
                   IS_SET(ch->act, PLR_WANTED) ? " WANTED" : "",
                   IS_SET(ch->act, PLR_JAILED) ? " JAILED" : "",
                   IS_SET(ch->comm, COMM_WHINE) ? " WHINER" : "",
                   IS_SET(ch->act, PLR_WANTED) || IS_SET(ch->act, PLR_JAILED)
                   || IS_SET(ch->comm, COMM_WHINE) ? "" : " none" );

        if ( is_jailed( ch ) )
        {
            /* The release time and what is left, or "until staff release
               you": an indefinite sentence used to print the epoch. */
            jail_term_text( ch, buf, sizeof(buf) );
            tbox_text( box, "%s", buf );
        }

        /* Lined up with Quest Points: every two-cell row shares its
           columns. However many digits, it stays one row now. */
        if ( ch->pcdata->casino_winnings > 0 || ch->pcdata->casino_losses > 0 )
        {
            tbox_row( box );
            tbox_cell( box, "Casino Won:", "%ld", ch->pcdata->casino_winnings );
            tbox_cell( box, "Casino Lost:", "%ld", ch->pcdata->casino_losses );
        }

        /* The stash, and anybody sharing it: the one store a character
           owns that is not on their person, so nothing else on this sheet
           hints that it exists. */
        {
            char shared[MAX_STRING_LENGTH];

            tbox_text( box, "Stash: %d of %d used", stash_count( ch ),
                       ch->pcdata->stash_max );
            stash_link_report( ch, shared, sizeof(shared) );
            if ( shared[0] != '\0' )
                tbox_text( box, "Stash shared with: %s", shared );
        }

        if ( IS_IMMORTAL(ch) )
        {
            tbox_rule( box );
            tbox_row( box );
            tbox_cell( box, "Holy Light:", "%s",
                       IS_SET(ch->act,PLR_HOLYLIGHT) ? "On" : "Off" );
            if ( IS_SET(ch->act,PLR_WIZINVIS) )
                tbox_cell( box, "Invis level:", "%d", ch->invis_level );
            else
                tbox_cell( box, "Invis level:", "%s", "Off" );
            if ( IS_SET(ch->act,PLR_CLOAKED) )
                tbox_cell( box, "Cloak level:", "%d", ch->cloak_level );
            else
                tbox_cell( box, "Cloak level:", "%s", "Off" );
        }
        tbox_rule( box );
    }

    tbox_send( box, ch );

    /* The sheet as numbers, for the play journal: its row keeps only
       the first lines (review, 2026-11-03). */
    if ( !IS_NPC(ch) )
        playlog_state( ch );
}

/*
 * Affect and Attribute
 * By none other than Gravestone
 */

void do_attribute( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    char buf[MAX_STRING_LENGTH];

    snprintf(buf, sizeof(buf),
	"Str: %d(%d)  Int: %d(%d)  Wis: %d(%d)  Dex: %d(%d)  Con: %d(%d)  Lck: %d(%d)\n\r",
	    ch->perm_stat[STAT_STR],
	    get_curr_stat(ch,STAT_STR),
	    ch->perm_stat[STAT_INT],
	    get_curr_stat(ch,STAT_INT),
	    ch->perm_stat[STAT_WIS],
	    get_curr_stat(ch,STAT_WIS),
	    ch->perm_stat[STAT_DEX],
	    get_curr_stat(ch,STAT_DEX),
	    ch->perm_stat[STAT_CON],
	    get_curr_stat(ch,STAT_CON),
	    ch->perm_stat[STAT_LCK],
	    get_curr_stat(ch,STAT_LCK) );
	send_to_char( buf, ch);

    return;
}

void do_affect( CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    char buf[MAX_STRING_LENGTH];
    AFFECT_DATA *paf;
    int count;
    const int max_affect_nodes = 1024;
    bool melded;
    const char *gear_names[MAX_GEAR_AFFECTS];
    OBJ_DATA *gear_sources[MAX_GEAR_AFFECTS];
    int gear_count;
    int holy_level;
    OBJ_DATA *holy_source;
    int i;

    /*
     * Shadowmeld is a bare bit in affected_by2 rather than an AFFECT_DATA
     * with a duration -- it has no duration, it holds until you move --
     * so the walk below cannot see it. It is listed by hand, and it also
     * has to defeat the early return: a character whose only concealment
     * is a meld was being told they were affected by nothing at all.
     */
    melded = IS_AFFECTED2(ch, AFF2_SHADOWMELD);

    /* Gear that grants a spell -- the Red Ring's sanctuary, the Master
       Sword's haste -- sets a bit, not an AFFECT_DATA, so it is listed
       by hand as well, with what is giving it. */
    gear_count = equipment_affects( ch, gear_names, gear_sources, MAX_GEAR_AFFECTS );

    /* Holy sight is a flag or the Triforce, not an AFFECT_DATA either:
       listed by hand with the level it sees at. */
    holy_level = holylight_level( ch, &holy_source );

    if( ch->affected == NULL && !melded && gear_count == 0 && holy_level == 0 )
    {
	send_to_char( "You are not affected by any spells.\n\r",ch);
	/* A disguise (abilities_trick.c), then what is cooling down, at the
	   end (abilities_round.c). */
	disguise_show( ch );
	cooldowns_show( ch, false );
	return;
    }

    count = 0;

        for( paf = ch->affected; paf != NULL; paf = paf->next )
        {
               count++;
               if (count > max_affect_nodes)
               {
                 send_to_char("Your affect list appears corrupted; please leave a note to an immortal.\n\r",ch);
                 snprintf(buf, sizeof(buf),
                     "%s has more than %d active affects.",
                     ch->name, max_affect_nodes);
                 log_string(buf);
                 return;
               }
        }

	send_to_char( "You are affected by:\n\r",ch);

	if ( melded )
	    send_to_char( "Skill: 'shadowmeld' until you move.\n\r", ch );

	for ( i = 0; i < gear_count; i++ )
	{
	    snprintf( buf, sizeof(buf),
		"Spell: '%s' from %s, for as long as it is worn.\n\r",
		gear_names[i], gear_sources[i]->short_descr );
	    send_to_char( buf, ch );
	}

	if ( holy_level > 0 && holy_source != NULL )
	{
	    snprintf( buf, sizeof(buf),
		"Spell: 'holylight' at level %d from %s, for as long as it is worn.\n\r",
		holy_level, holy_source->short_descr );
	    send_to_char( buf, ch );
	}
	else if ( holy_level > 0 )
	{
	    snprintf( buf, sizeof(buf),
		"Power: 'holylight' at level %d, until you turn it off.\n\r",
		holy_level );
	    send_to_char( buf, ch );
	}

	for( paf = ch->affected; paf != NULL; paf = paf->next )
	{
		/*
		 * A marker affect -- no location, no modifier, no bits --
		 * is still a real affect.  Mindbar, psionic armor and
		 * psychic shield are nothing but a named duration that
		 * other code looks for by name, so skipping that shape
		 * told a player behind a mental fortress they had no such
		 * thing.  Skip only what has no name to print.
		 */
		if ( paf->type < 0 || paf->type >= MAX_SKILL
		||   skill_table[paf->type].name == NULL )
			continue;

		/* Luck says how much and how long, at any level (owner,
		   2026-11-20: it shows under AFFECTS like a spell). */
		if ( paf->type == gsn_luck )
		{
			if ( paf->duration == -1 )
				snprintf( buf, sizeof(buf),
				    "Spell: 'luck' -- %+d luck (at most %+d), for good.\n\r",
				    paf->modifier, LUCK_TIMED_MAX );
			else
				snprintf( buf, sizeof(buf),
				    "Spell: 'luck' -- %+d luck (at most %+d), for %d more hour%s.\n\r",
				    paf->modifier, LUCK_TIMED_MAX,
				    paf->duration, paf->duration == 1 ? "" : "s" );
			send_to_char( buf, ch );
			continue;
		}

		/* A round-length affect counts in combat rounds, not hours:
		   "Throat Jab: silenced, 2 more rounds." (abilities_round.c). */
		if ( ability_round_line( paf, buf, sizeof(buf) - 2 ) )
		{
			toc_strlcat( buf, "\n\r", sizeof(buf) );
			send_to_char( buf, ch );
			continue;
		}

		/* Psionics and skills are not spells, and the player who
		   went looking for one knows the difference. */
		snprintf(buf, sizeof(buf), "%s: '%s'",
			skill_table[paf->type].spell_fun == spell_null
				? "Skill" : "Spell",
			skill_table[paf->type].name);
		send_to_char( buf, ch );

		if( ch->level >= 20 )
		{
			const char *dur_str;
			char dur_buf[32];
			if ( paf->duration == -1 )
				dur_str = "permanent";
			else
			{
				snprintf( dur_buf, sizeof(dur_buf), "%d hours", paf->duration );
				dur_str = dur_buf;
			}

			/* An immunity's modifier is an IMM_ bit, not an amount
			   (iron skin, a monster's ward): name what it turns. */
			if ( ability_affect_describe( paf, dur_str, buf, sizeof(buf) ) )
			{
				/* the new abilities' own words */
			}
			else if ( paf->location == APPLY_IMMUNITY )
				snprintf(buf, sizeof(buf),
				    " grants immunity to %s for %s",
				    imm_bit_name( paf->modifier ), dur_str );
			else if ( paf->location != APPLY_NONE || paf->modifier != 0 )
				snprintf(buf, sizeof(buf),
				    " modifies %s by %d for %s",
				    affect_loc_name( paf->location ),
				    paf->modifier, dur_str );
			else
				snprintf(buf, sizeof(buf), " for %s", dur_str);
			send_to_char( buf, ch );
		}
	send_to_char( ".\n\r",ch );

	}
	/* A disguise (abilities_trick.c), then what is cooling down, at the
	   end (abilities_round.c). */
	disguise_show( ch );
	cooldowns_show( ch, false );
	return;
}


char *	const	day_name	[] =
{
    "the Moon", "the Bull", "Deception", "Thunder", "Freedom",
    "the Great Gods", "the Sun"
};

char *	const	month_name	[] =
{
    "Winter", "the Winter Wolf", "the Frost Giant", "the Old Forces",
    "the Grand Struggle", "the Spring", "Nature", "Futility", "the Dragon",
    "the Sun", "the Heat", "the Battle", "the Dark Shades", "the Shadows",
    "the Long Shadows", "the Ancient Darkness", "the Great Evil"
};

void do_time( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    extern char str_boot_time[];
    char buf[MAX_STRING_LENGTH];
    char *suf;
    int day;

    day     = time_info.day + 1;

         if ( day > 4 && day <  20 ) suf = "th";
    else if ( day % 10 ==  1       ) suf = "st";
    else if ( day % 10 ==  2       ) suf = "nd";
    else if ( day % 10 ==  3       ) suf = "rd";
    else                             suf = "th";

    snprintf(buf, sizeof(buf),
	"It is %d o'clock %s, Day of %s, %d%s the Month of %s.\n\rTOC started up at %s\rThe system time is %s\r",

	(time_info.hour % 12 == 0) ? 12 : time_info.hour % 12,
	time_info.hour >= 12 ? "pm" : "am",
	day_name[day % 7],
	day, suf,
	month_name[time_info.month],
	str_boot_time,
	(char *) ctime( &current_time )
	);

    send_to_char( buf, ch );

    if(	weather_info.moon_place == MOON_UP)
    {
       switch(weather_info.moon_phase)
       {
	 case MOON_NEW: snprintf(buf, sizeof(buf),"A New Moon is in the sky.\n\r");
	  break;
	 case MOON_WAXING: snprintf(buf, sizeof(buf),"A Crescent Moon is in the sky.\n\r");
	  break;
	 case MOON_FULL: snprintf(buf, sizeof(buf),"A Full Moon is up.\n\r");
	  break;
	 case MOON_WANING: snprintf(buf, sizeof(buf),"A Crescent Moon is in the sky.\n\r");
	  break;
       }
       send_to_char( buf,ch );
    }

    {
        const char *season = holiday_name();
        if ( season != NULL )
        {
            snprintf(buf, sizeof(buf), "The world is celebrating %s! (HOLIDAYS)\n\r", season);
            send_to_char( buf, ch );
        }
    }
    return;
}


void do_weather( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    char buf[MAX_STRING_LENGTH];

    static char * const sky_look[4] =
    {
	"cloudless",
	"cloudy",
	"rainy",
	"lit by flashes of lightning"
    };

    if ( !IS_OUTSIDE(ch) )
    {
	send_to_char( "You can't see the weather indoors.\n\r", ch );
	return;
    }

    snprintf(buf, sizeof(buf), "The sky is %s and %s.\n\r",
	sky_look[weather_info.sky],
	weather_info.change >= 0
	? "a warm southerly breeze blows"
	: "a cold northern gust blows"
	);
    send_to_char( buf, ch );
    return;
}


/*
 * Whole-word match against a help entry's space-separated keyword list.
 *
 * is_name treats the argument as a prefix, which is what makes "help sco"
 * find SCORE -- useful, but it also means a short command name can be
 * swallowed by a longer, unrelated keyword that happens to start the same
 * way. do_help uses this for a first, exact pass.
 */
static bool help_keyword_exact( const char *argument, const char *keywords )
{
    char list[MAX_STRING_LENGTH];
    char word[MAX_STRING_LENGTH];
    char *rest;

    if ( argument == NULL || keywords == NULL || argument[0] == '\0' )
        return FALSE;

    /* Read as one_argument reads it, so a quoted keyword is one word:
       HELP STONE SKIN found 'STONE SKIN' only by the prefix pass, after
       any earlier page that merely began with STONE (help review,
       2026-10-27). */
    toc_strlcpy( list, keywords, sizeof(list) );
    rest = list;
    for ( ;; )
    {
        rest = one_argument( rest, word );
        if ( word[0] == '\0' )
            return FALSE;
        if ( !str_cmp( argument, word ) )
            return TRUE;
    }
}


/*
 * Each word asked is the start of the matching word of a phrase, in order:
 * HELP DIVINE INTER finds 'DIVINE INTERVENTION', HELP STONE SK finds
 * 'STONE SKIN' (owner, 2026-10-28). is_name cannot: it asks each word to
 * begin some keyword whole, and "inter" begins no keyword. Only for two or
 * more words asked; one word is is_name's already.
 */
static bool help_words_prefix( const char *asked, const char *phrase )
{
    for ( ;; )
    {
        while ( *asked == ' ' )
            asked++;
        while ( *phrase == ' ' )
            phrase++;
        if ( *asked == '\0' )
            return TRUE;
        if ( *phrase == '\0' )
            return FALSE;
        while ( *asked != '\0' && *asked != ' ' )
        {
            if ( LOWER(*asked) != LOWER(*phrase) )
                return FALSE;
            asked++;
            phrase++;
        }
        while ( *phrase != '\0' && *phrase != ' ' )
            phrase++;
    }
}

static bool help_phrase_prefix( const char *argument, const char *keywords )
{
    char list[MAX_STRING_LENGTH];
    char phrase[MAX_STRING_LENGTH];
    char *rest;

    if ( argument == NULL || keywords == NULL || strchr( argument, ' ' ) == NULL )
        return FALSE;

    toc_strlcpy( list, keywords, sizeof(list) );
    rest = list;
    for ( ;; )
    {
        rest = one_argument( rest, phrase );
        if ( phrase[0] == '\0' )
            return FALSE;
        if ( help_words_prefix( argument, phrase ) )
            return TRUE;
    }
}


/*
 * Edit distance between two short words, capped: anything past "limit"
 * is just "too far", which is all help_suggest needs to know.
 */
static int help_word_distance( const char *a, const char *b, int limit )
{
    /* Two letters swapped is one typo, not two (owner, 2026-10-30:
       CUER for cure, LGIHT for light): the optimal string alignment
       distance, Levenshtein's with an adjacent transposition. */
    int prev2[MAX_INPUT_LENGTH + 1], prev[MAX_INPUT_LENGTH + 1], cur[MAX_INPUT_LENGTH + 1];
    int la = (int) strlen( a ), lb = (int) strlen( b );
    int i, j;

    if ( la > MAX_INPUT_LENGTH || lb > MAX_INPUT_LENGTH
    ||   la - lb > limit || lb - la > limit )
        return limit + 1;
    for ( j = 0; j <= lb; j++ )
        prev2[j] = prev[j] = j;
    for ( i = 1; i <= la; i++ )
    {
        int best;

        cur[0] = best = i;
        for ( j = 1; j <= lb; j++ )
        {
            int cost = ( LOWER(a[i-1]) == LOWER(b[j-1]) ) ? 0 : 1;
            int v = prev[j-1] + cost;

            if ( prev[j] + 1 < v ) v = prev[j] + 1;
            if ( cur[j-1] + 1 < v ) v = cur[j-1] + 1;
            if ( i > 1 && j > 1 && LOWER(a[i-1]) == LOWER(b[j-2])
            &&   LOWER(a[i-2]) == LOWER(b[j-1]) && prev2[j-2] + 1 < v )
                v = prev2[j-2] + 1;
            cur[j] = v;
            if ( v < best ) best = v;
        }
        /* A transposition reaches back two rows, so the early stop waits
           for two rows past the limit. */
        if ( best > limit + 1 )
            return limit + 1;
        memcpy( prev2, prev, sizeof(int) * (size_t)( lb + 1 ) );
        memcpy( prev, cur, sizeof(int) * (size_t)( lb + 1 ) );
    }
    return prev[lb] > limit ? limit + 1 : prev[lb];
}

/* The same measure for anybody else who needs to catch a typo: the
   command interpreter's "Huh?" (interp.c). */
int text_edit_distance( const char *a, const char *b, int limit )
{
    return help_word_distance( a, b, limit );
}

/*
 * HELP found nothing: name the readable topics within a typo of what was
 * asked. "help prayy", "help dummyy" and "help warruor" in the October
 * 2026 logs each got a flat "No help on that word." with PRAY, DUMMY and
 * WARRIOR one letter away.
 */
static void help_suggest( CHAR_DATA *ch, const char *asked )
{
    HELP_DATA *pHelp;
    char out[MAX_STRING_LENGTH];
    char seen[MAX_STRING_LENGTH];
    char keys[MAX_STRING_LENGTH];
    char word[MAX_INPUT_LENGTH];
    char *rest;
    int limit = strlen( asked ) >= 6 ? 2 : 1;
    int found = 0;

    out[0] = '\0';
    seen[0] = ' ';
    seen[1] = '\0';
    if ( strlen( asked ) >= 3 )
    {
        for ( pHelp = help_first; pHelp != NULL && found < 6; pHelp = pHelp->next )
        {
            if ( pHelp->level > get_trust( ch ) || pHelp->keyword == NULL )
                continue;
            toc_strlcpy( keys, pHelp->keyword, sizeof(keys) );
            rest = keys;
            for ( ;; )
            {
                char probe[MAX_INPUT_LENGTH + 2];

                rest = one_argument( rest, word );
                if ( word[0] == '\0' || found >= 6 )
                    break;
                if ( strlen( word ) < 3
                ||   help_word_distance( asked, word, limit ) > limit )
                    continue;
                snprintf( probe, sizeof(probe), " %s ", word );
                if ( strstr( seen, probe ) != NULL )
                    continue;
                toc_strlcat( seen, word, sizeof(seen) );
                toc_strlcat( seen, " ", sizeof(seen) );
                if ( found++ > 0 )
                    toc_strlcat( out, ", ", sizeof(out) );
                {
                    char upper[MAX_INPUT_LENGTH];
                    size_t k;

                    for ( k = 0; word[k] != '\0' && k + 1 < sizeof(upper); k++ )
                        upper[k] = (char) UPPER( word[k] );
                    upper[k] = '\0';
                    toc_strlcat( out, upper, sizeof(out) );
                }
            }
        }
    }

    if ( found == 0 )
        send_to_char( "No help on that word.\n\r", ch );
    else
    {
        char line[MAX_STRING_LENGTH];

        snprintf( line, sizeof(line),
                  "No help on that word.  Did you mean: %s?\n\r", out );
        send_to_char( line, ch );
    }
    feature_hint( ch, FEAT_ORACLE, false );
}


/*
 * A spell group's members and price, from group_table.  HELP answers a
 * group this way when no page matches, and HELP GROUP <name> asks for it
 * outright -- the one way to reach a group named like a command or a
 * topic, such as WEATHER.
 */
static void help_show_group( CHAR_DATA *ch, int gn )
{
    char line[MAX_STRING_LENGTH];
    int sn;
    int col = 0;

    snprintf( line, sizeof(line), "%s is a group of abilities:\n\r",
	      capitalize( group_table[gn].name ) );
    send_to_char( line, ch );
    for ( sn = 0; sn < MAX_IN_GROUP && group_table[gn].spells[sn] != NULL; sn++ )
    {
	snprintf( line, sizeof(line), "  %-22s", group_table[gn].spells[sn] );
	send_to_char( line, ch );
	if ( ++col % 3 == 0 )
	    send_to_char( "\n\r", ch );
    }
    if ( col % 3 != 0 )
	send_to_char( "\n\r", ch );
    if ( !IS_NPC(ch) && group_table[gn].rating[ch->class] > 0 )
	snprintf( line, sizeof(line),
		  "It costs you %d train%s.  GAINLIST shows who sells it.\n\r",
		  group_table[gn].rating[ch->class],
		  group_table[gn].rating[ch->class] == 1 ? "" : "s" );
    else
	toc_strlcpy( line, "Your class does not buy it.\n\r", sizeof(line) );
    send_to_char( line, ch );
}

/* The group named exactly, never a prefix: "group weather" must not
   become some other group that happens to start the same way. */
static int help_group_exact( const char *name )
{
    int gn;

    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
	if ( !str_cmp( name, group_table[gn].name ) )
	    return gn;
    return -1;
}

/* Standalone single-word keyword prefix: for single-word queries like
   "dun", "dung", or "area", prefer a standalone keyword ("DUNGEON", "AREAS")
   over a secondary word inside a quoted multi-word phrase ("'HYRULE DUNGEONS'",
   "'AREA MAP'"). */
static bool help_standalone_prefix( const char *asked, const char *keywords )
{
    char buf[MAX_STRING_LENGTH];
    char word[MAX_INPUT_LENGTH];
    char *p;

    if ( asked == NULL || asked[0] == '\0' || strchr( asked, ' ' ) != NULL )
        return false;
    toc_strlcpy( buf, keywords, sizeof(buf) );
    p = buf;
    while ( *p != '\0' )
    {
        p = one_argument( p, word );
        if ( word[0] == '\0' )
            break;
        if ( strchr( word, ' ' ) == NULL && !str_prefix( asked, word ) )
            return true;
    }
    return false;
}

/* The first page `asked` reaches in passes first_pass..last_pass (0 an
   exact keyword, 1 standalone keyword prefix, 2 is_name's prefix,
   3 a shortened phrase), or NULL. */
static HELP_DATA *help_find( CHAR_DATA *ch, char *asked, int first_pass, int last_pass )
{
    HELP_DATA *pHelp;
    int pass;

    for ( pass = first_pass; pass <= last_pass; pass++ )
	for ( pHelp = help_first; pHelp != NULL; pHelp = pHelp->next )
	{
	    bool hit;

	    if ( pHelp->level > get_trust( ch ) )
		continue;
	    if ( pass == 0 )
		hit = help_keyword_exact( asked, pHelp->keyword );
	    else if ( pass == 1 )
		hit = help_standalone_prefix( asked, pHelp->keyword );
	    else if ( pass == 2 )
		hit = is_name( asked, pHelp->keyword );
	    else
		hit = help_phrase_prefix( asked, pHelp->keyword );
	    if ( hit )
		return pHelp;
	}
    return NULL;
}

/* Whether `word` is the whole keyword of a help page ch may read: the
   exact pass only, never a prefix. An unknown command that is one is
   pointed at HELP (interp.c, command_not_found_hint). */
bool help_word_is_keyword( CHAR_DATA *ch, const char *word )
{
    char asked[MAX_INPUT_LENGTH];

    if ( word == NULL || word[0] == '\0' )
        return FALSE;
    toc_strlcpy( asked, word, sizeof(asked) );
    return help_find( ch, asked, 0, 0 ) != NULL;
}

static void help_show( CHAR_DATA *ch, HELP_DATA *pHelp, const char *asked )
{
    if ( pHelp->level >= 0 && str_cmp( asked, "imotd" ) )
    {
	send_to_char( pHelp->keyword, ch );
	send_to_char( "\n\r", ch );
    }

    /*
     * Strip leading '.' to allow initial blanks.
     */
    if ( pHelp->text[0] == '.' )
	page_to_char( pHelp->text+1, ch );
    else
	page_to_char( pHelp->text  , ch );
}

void do_help( CHAR_DATA *ch, char *argument )
{
    HELP_DATA *pHelp;
    char argall[MAX_INPUT_LENGTH],argone[MAX_INPUT_LENGTH];

    if ( argument[0] == '\0' )
	argument = "summary";

    /* this parts handles help a b so that it returns help 'a b' */
    argall[0] = '\0';
    while (argument[0] != '\0' )
    {
        argument = one_argument(argument,argone);
        if (argall[0] != '\0')
            toc_strlcat(argall," ", sizeof(argall));
        toc_strlcat(argall,argone, sizeof(argall));
    }

    /* HELP GROUP <name>: the group itself, before any page that shares
       its name (WEATHER is a command as well as a group). */
    if ( !str_prefix( "group ", argall ) )
    {
	int gn = help_group_exact( argall + 6 );

	if ( gn >= 0 )
	{
	    help_show_group( ch, gn );
	    return;
	}
    }

    /*
     * Two passes, because is_name matches on prefixes: "drag" matches the
     * DRAGON in "CASINO LUCKY DRAGON GAMBLING", and that entry is earlier in
     * the file than DRAG, so the exact command lost to a partial match on an
     * unrelated topic. An exact keyword wins if one exists; prefixes still
     * work for everything else. A third pass reads a shortened phrase
     * (help_phrase_prefix), only once nothing else matched.
     */
    if ( ( pHelp = help_find( ch, argall, 0, 3 ) ) != NULL )
    {
	help_show( ch, pHelp, argall );
	return;
    }

    /*
     * A spell group with no entry of its own -- 43 of the 58 have none,
     * every "necro ..." group among them -- is answered from group_table,
     * which cannot drift from what GAIN sells. Necromancers asked for
     * NECRO MALADICTIONS and the rest and were told there was no help.
     */
    {
	int gn = group_lookup( argall );

	if ( gn >= 0 )
	{
	    help_show_group( ch, gn );
	    return;
	}
    }

    /*
     * Words after a topic that has a page: HELP GAINLIST TRAINERS, typed
     * after GAINLIST's own output named GAINLIST TRAINERS, was told there
     * was no help (play journal, 2026-10-31). The first word's page is
     * the answer, said so -- by its exact keyword or, from three letters,
     * a keyword it begins, as HELP alone reads it.
     */
    if ( strchr( argall, ' ' ) != NULL )
    {
	char first[MAX_INPUT_LENGTH];

	one_argument( argall, first );
	if ( ( pHelp = help_find( ch, first, 0, strlen( first ) >= 3 ? 2 : 0 ) ) != NULL )
	{
	    char line[MAX_STRING_LENGTH];

	    snprintf( line, sizeof(line), "No help on '%s'; here is %s:\n\r", argall, first );
	    send_to_char( line, ch );
	    help_show( ch, pHelp, first );
	    return;
	}
    }

    help_suggest( ch, argall );
    return;
}


/* whois command */
void do_whois (CHAR_DATA *ch, char *argument)
{
    char arg[MAX_INPUT_LENGTH];
    char output[MAX_STRING_LENGTH];
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
    bool found = false;

    one_argument(argument,arg);

    if (arg[0] == '\0')
    {
	send_to_char("You must provide a name.\n\r",ch);
	return;
    }

    output[0] = '\0';

    for (d = descriptor_list; d != NULL; d = d->next)
    {
	CHAR_DATA *wch;
	char const *class, *guild;

 	if (d->connected != CON_PLAYING || !can_see(ch,d->character))
	    continue;

	wch = ( d->original != NULL ) ? d->original : d->character;

	if(d->original != NULL && staff_trust(ch) < 67)
	  continue;

 	if (!can_see(ch,wch))
	    continue;

	if (!str_prefix(arg,wch->name))
	{
	    found = true;

	    /* work out the printing */
	    class = class_table[wch->class].who_name;
	    switch(wch->level)
	    {
		case MAX_LEVEL - 0 : class = "IMP  "; 	break;
		case MAX_LEVEL - 1 : class = "GOD  ";	break;
		case MAX_LEVEL - 2 : class = "DEI  ";	break;
		case MAX_LEVEL - 3 : class = "DEMI ";	break;
		case MAX_LEVEL - 4 : class = "ARCH ";	break;
		case MAX_LEVEL - 5 : class = "ANG  ";	break;
		case MAX_LEVEL - 6 : class = "AVA  ";	break;
		case MAX_LEVEL - 7 : class = "IMM  ";	break;
		case MAX_LEVEL - 8 : class = "MARTR";	break;
	        case MAX_LEVEL - 9 : class = "SAINT";   break;
               case MAX_LEVEL - 10 : class = "GUEST";    break;
	             case MAX_LEVEL - 11 : class = "King";	break;
               case MAX_LEVEL - 12 : class = "Hand";   break;
               case MAX_LEVEL - 13 : class = "Emper";   break;
               case MAX_LEVEL - 14 : class = "Lord ";   break;
               case MAX_LEVEL - 15 : class = "Mastr";    break;
	       case MAX_LEVEL - 16 : class = "Kngt ";    break;
	       case MAX_LEVEL - 17 : class = "Hero ";    break;
	       case MAX_LEVEL - 18 : class = "Hero ";    break;
	       case MAX_LEVEL - 19 : class = "Hero ";    break;
	    }

	    guild = "";
	    if (wch->level < MAX_LEVEL - 19
	    && (wch->class != CLASS_MONK && wch->class != CLASS_NECRO))
		switch(wch->pcdata->guild)
		{
		    default            :
		    if(wch->class != CLASS_MONK && wch->class != CLASS_NECRO)
					  guild = "    ";
              break;
		        case GUILD_MAGE    : guild = "/M  ";
              break;
		        case GUILD_CLERIC  : guild = "/C  ";
              break;
		        case GUILD_THIEF   : guild = "/T  ";
              break;
		        case GUILD_WARRIOR : guild = "/W  ";
              break;
		}

	    /* a little formatting */
	    snprintf(buf, sizeof(buf), "[%2d %s %s%s ] %s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s\n\r",
		wch->level,
		wch->race < MAX_PC_RACE ? pc_race_table[wch->race].who_name
					: "      ",
		class, guild,
		wch->pcdata->castle == 0 ? "" : "[",
		wch->pcdata->castle == 0 ? ""
				 : get_castlename(wch->pcdata->castle),
		wch->pcdata->castle == 0 ? "" : "] ",
		IS_SET(wch->act,PLR_WIZINVIS) ? "(WIZI) " : "",
		IS_SET(wch->comm,COMM_WHINE) ? "(WHINER) " : "",
		IS_SET(wch->act,PLR_WANTED) ? "(WANTED) " : "",
		IS_SET(wch->act,PLR_WARNED) ? "(WARNED) " : "",
  	 	IS_SET(wch->act,PLR_JAILED) ? "(JAILED) " : "",
		IS_SET(wch->act,PLR_EXCON) ? "(EXCON) " : "",
		IS_SET(wch->act,PLR_QFLAG) ? "(Quest) " : "",
	 	IS_SET(wch->act,PLR_CLOAKED) ? "[CLOAKED] " : "",
		/* Only those who can see a stealthed player list them at all
		   (can_see: holylight, the Triforce, themselves); the tag tells
		   them why the others cannot (owner, Dec 3, 2026). */
		IS_AFFECTED2(wch, AFF2_STEALTH) ? "[STEALTH] " : "",
		IS_AFFECTED2(wch, AFF2_SHADOWMELD) ? "[SHADOW] " : "",
		IS_SET(wch->act,PLR_AFK) ? "[*AFK*] " : "",
		wch->name, IS_NPC(wch) ? "" : wch->pcdata->title);
            toc_strlcat(output,buf, sizeof(output));

        if( IS_IMMORTAL( ch ) ) {
        snprintf(buf, sizeof(buf),"----------------------------------------------------\n\r");
        toc_strlcat(output, buf, sizeof(output));
        if (wch->in_room != NULL)
        {
            snprintf(buf, sizeof(buf),"In Room [%d]  Played [%d hours]  Idle [%d ticks]\n\r",
                wch->in_room->vnum, ( wch->played + (int) ( current_time - wch->logon) ) / 3600, wch->timer );
        }
        else
        {
            snprintf(buf, sizeof(buf),"In Room [none]  Played [%d hours]  Idle [%d ticks]\n\r",
                ( wch->played + (int) ( current_time - wch->logon) ) / 3600, wch->timer );
        }
        toc_strlcat(output, buf, sizeof(output));
        toc_strlcat(output, wch->pcdata->pk_state == 1
                            ? "Pkill [Yes]\n\r" : "Pkill [No]\n\r",
                    sizeof(output));
    }

        }
    }

    if (!found)
    {
        send_to_char("No one of that name is playing.\n\r",ch);
        return;
    }

    page_to_char(output,ch);
}

/*
 * New 'who' command originally by Alander of Rivers of Mud.
 */
void do_who( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char buf2[MAX_STRING_LENGTH];
    DString output;     /* grown as it is written (2026-11-12) */
    DESCRIPTOR_DATA *d;
    int iClass;
    int iRace;
    int iCastle;
    int iLevelLower;
    int iLevelUpper;
    int nNumber;
    int nMatch;
    bool rgfClass[MAX_CLASS];
    bool rgfRace[MAX_PC_RACE];
    bool fClassRestrict;
    bool fRaceRestrict;
    bool fCastleRestrict;
    bool fImmortalOnly;

    /*
	* Set default arguments.
	*/
    iLevelLower    = 0;
    iLevelUpper    = MAX_LEVEL;
    iCastle	   = -1;
    fClassRestrict = false;
    fRaceRestrict = false;
    fCastleRestrict = false;
    fImmortalOnly  = false;
    for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
	rgfClass[iClass] = false;
    for ( iRace = 0; iRace < MAX_PC_RACE; iRace++ )
	rgfRace[iRace] = false;

    /*
	* Parse arguments.
     */
    nNumber = 0;
    for ( ;; )
    {
	char arg[MAX_STRING_LENGTH];

	argument = one_argument( argument, arg );
	if ( arg[0] == '\0' )
	    break;

	if ( is_number( arg ) )
	{
	    int level;

	    if ( !parse_int( arg, INT_MIN, INT_MAX, &level ) )
	    {
		send_to_char( "That is not a valid level.\n\r", ch );
		return;
	    }
	    switch ( ++nNumber )
	    {
	    case 1: iLevelLower = level; break;
	    case 2: iLevelUpper = level; break;
	    default:
		send_to_char( "Only two level numbers allowed.\n\r", ch );
		return;
	    }
	}
	else
	{

	    /*
	     * Look for classes to turn on.
	     */
	    if ( arg[0] == 'i' )
	    {
		fImmortalOnly = true;
	    }
	    else
	    {
		iCastle = castle_lookup(arg);
		if (iCastle != -1)
		{
			fCastleRestrict = true;
		} else
		{
		    iClass = class_lookup(arg);
		    if (iClass == -1)
		    {
			iRace = race_lookup(arg);

		        if (iRace == 0 || iRace >= MAX_PC_RACE)
			{
			    send_to_char(
			        "That's not a valid race or class.\n\r",ch);
			    return;
			}
		        else
			{
			    fRaceRestrict = true;
			    rgfRace[iRace] = true;
			}
		    }
		    else
		    {
			fClassRestrict = true;
		        rgfClass[iClass] = true;
		    }
		}
	    }
	}
    }

    /*
     * Now show matching chars.
     */
    nMatch = 0;
    buf[0] = '\0';
    dstring_init_limit( &output, DSTRING_OUTPUT_MAX );
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	CHAR_DATA *wch;
	char const *class, *guild;

	/*
	 * Check for match against restrictions.
	 * Don't use trust as that exposes trusted mortals.
	 */
	if ( d->connected != CON_PLAYING || !can_see( ch, d->character ) )
	    continue;

	wch   = ( d->original != NULL ) ? d->original : d->character;

	if(d->original != NULL && staff_trust(ch) < 67)
	  continue;

	/* A switched character is listed by the original's name, so the
	   original has to be visible too: the check above saw the mobile
	   (review, 2026-10-22 -- a switched creator at WIZI 72). */
	if ( wch != d->character && !can_see( ch, wch ) )
	  continue;

	if ( wch->level < iLevelLower
	||   wch->level > iLevelUpper
	|| ( fImmortalOnly  && wch->level < LEVEL_IMMORTAL )
	|| ( fClassRestrict && !rgfClass[wch->class] )
	|| ( fRaceRestrict && !rgfRace[wch->race])
	|| ( fCastleRestrict && (wch->pcdata->castle != iCastle)) )
	    continue;

	nMatch++;

	/*
	 * Figure out what to print for class and guild.
	 */
	class = class_table[wch->class].who_name;
	switch ( wch->level )
	{
	    default: break;
	    case MAX_LEVEL - 0 : class = "IMP  ";    break;
	    case MAX_LEVEL - 1 : class = "GOD  ";    break;
	    case MAX_LEVEL - 2 : class = "DEI  ";    break;
	    case MAX_LEVEL - 3 : class = "DEMI ";    break;
	    case MAX_LEVEL - 4 : class = "ARCH ";    break;
	    case MAX_LEVEL - 5 : class = "ANG  ";    break;
	    case MAX_LEVEL - 6 : class = "AVA  ";    break;
	    case MAX_LEVEL - 7 : class = "IMM  ";    break;
	    case MAX_LEVEL - 8 : class = "MARTR";    break;
	    case MAX_LEVEL - 9 : class = "SAINT";    break;
            case MAX_LEVEL - 10 : class = "GUEST";    break;
  	    case MAX_LEVEL - 11 : class = "King";     break;
            case MAX_LEVEL - 12 : class = "Hand ";   break;
            case MAX_LEVEL - 13 : class = "Emper";   break;
            case MAX_LEVEL - 14 : class = "Lord ";   break;
            case MAX_LEVEL - 15 : class = "Mastr";    break;
            case MAX_LEVEL - 16 : class = "Kngt ";    break;
	    case MAX_LEVEL - 17 : class = "Hero ";    break;
	    case MAX_LEVEL - 18 : class = "Hero ";    break;
	    case MAX_LEVEL - 19 : class = "Hero ";    break;
	}

	guild = "";
	if (wch->level < MAX_LEVEL - 19
	&& (wch->class != CLASS_MONK && wch->class != CLASS_NECRO))
	    switch(wch->pcdata->guild)
	    {
		    default            :
				       guild = "    ";	break;
		  case GUILD_MAGE    : guild = "/M  ";	break;
		  case GUILD_CLERIC  : guild = "/C  ";	break;
		  case GUILD_THIEF   : guild = "/T  ";	break;
		  case GUILD_WARRIOR : guild = "/W  ";	break;
	    }

	/*
	 * Format it up.
	 */
	snprintf(buf, sizeof(buf), "[%2d %s %s%s ] %s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s\n\r",
	    wch->level,
            (!str_cmp(wch->name,"Blackbird") ? "Bird   "
             : (!str_cmp(wch->name,"Gravestone") ? "Tomb   "
             : (!str_cmp(wch->name,"Soulcrusher") ? "Ancient"
             : (!str_cmp(wch->name,"Ungrim") ? "Slayer "
             : (!str_cmp(wch->name,"Eclipse") ? "Night  "
             : ((wch->race < MAX_PC_RACE) ?
                pc_race_table[wch->race].who_name
                : "     ")))))),
            !str_cmp(wch->name,"Ungrim") ? "King " : class, guild,
/*	    wch->race < MAX_PC_RACE ? pc_race_table[wch->race].who_name
				    : "     ",
	    class, guild, */
	    wch->pcdata->castle == 0 ? "" : "[",
	    (wch->pcdata->castle && IS_SET(wch->act,PLR_CASTLEHEAD)) ? "*" : "",
	    wch->pcdata->castle == 0 ? "" : get_castlename(wch->pcdata->castle),
	    wch->pcdata->castle == 0 ? "" : "] ",
	    IS_SET(wch->act, PLR_WIZINVIS) ? "(WIZI) " : "",
	    IS_SET(wch->comm,COMM_WHINE) ? "(WHINER) " : "",
	    IS_SET(wch->act, PLR_WANTED)  ? "(WANTED) "  : "",
	    IS_SET(wch->act, PLR_WARNED)  ? "(WARNED) "  : "",
	    IS_SET(wch->act, PLR_JAILED)  ? "(JAILED) "  : "",
	    IS_SET(wch->act, PLR_EXCON)  ? "(EXCON) "  : "",
            IS_SET(wch->act, PLR_QFLAG) ? "(Quest) " : "",
	    IS_SET(wch->act, PLR_CLOAKED) ? "[CLOAKED] " : "",
	    /* Listed only to those who can see them (can_see: holylight,
	       the Triforce, themselves): the tag says why others cannot
	       (owner, Dec 3, 2026). */
	    IS_AFFECTED2(wch, AFF2_STEALTH) ? "[STEALTH] " : "",
	    IS_AFFECTED2(wch, AFF2_SHADOWMELD) ? "[SHADOW] " : "",
	    IS_SET(wch->act, PLR_AFK)     ? "[*AFK*] " : "",
	    player_lfg( wch )             ? "(LFG) " : "",       /* lfg.c */
	    player_helper( wch )          ? "(Helper) " : "",
	    wch->name,
	    IS_NPC(wch) ? "" : wch->pcdata->title );
        dstring_append_cstr( &output, buf );
    }

    snprintf( buf2, sizeof(buf2), "\n\rPlayers found: %d\n\r", nMatch );
    dstring_append_cstr( &output, buf2 );
    page_to_char( dstring_cstr( &output ), ch );
    dstring_free( &output );
    return;
}

void do_count ( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    int count;
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];

    count = 0;

    for ( d = descriptor_list; d != NULL; d = d->next )
        if ( d->connected == CON_PLAYING && can_see( ch, d->character ) )
	    count++;

    max_on = UMAX(count,max_on);

    if (max_on == count)
        snprintf(buf, sizeof(buf),"There are %d characters on, the most so far today.\n\r",
	    count);
    else
	snprintf(buf, sizeof(buf),"There are %d characters on, the most on today was %d.\n\r",
	    count,max_on);

    send_to_char(buf,ch);
}

void do_inventory( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    send_to_char( "You are carrying:\n\r", ch );
    show_list_to_char( ch->carrying, ch, true, true );
    return;
}


void do_equipment( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    OBJ_DATA *obj;
    int iWear;
    bool found;

    send_to_char( "You are using:\n\r", ch );
    found = false;
    for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
    {
	if ( ( obj = get_eq_char( ch, iWear ) ) == NULL )
	    continue;

       if( !IS_NPC(ch)
        &&  iWear == WEAR_SHIELD
        &&  obj->item_type == ITEM_WEAPON)
       {
	 send_to_char("<secondary weapon>  ",ch);
       }
       else
	       send_to_char( where_name[iWear], ch );

	if ( can_see_obj( ch, obj ) )
	{
	    send_to_char( format_obj_to_char( obj, ch, true ), ch );
	    send_to_char( "\n\r", ch );
	}
	else
	{
	    send_to_char( "something.\n\r", ch );
	}
	found = true;
    }

    if ( !found )
	send_to_char( "Nothing.\n\r", ch );

    return;
}


void do_credits( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    do_help( ch, "diku" );
    return;
}

/* WHERE CORPSE: where each of your corpses lies (owner, Dec 6, 2026,
   after a player tried WHERE CORPSE five times on his first night in the
   dungeons and only the Oracle could tell him). */
static void where_corpses( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char mine[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    LIST_ITERATOR iter;
    int found = 0;

    if ( IS_NPC(ch) )
    {
        send_to_char( "You leave no corpse to look for.\n\r", ch );
        return;
    }
    snprintf( mine, sizeof(mine), "%s corpse", ch->name );
    FOR_EACH_OBJECT( iter, obj )
    {
        OBJ_DATA *top = obj;
        const char *dungeon;

        if ( obj->item_type != ITEM_CORPSE_PC )
            continue;
        if ( !( ( obj->owner != NULL && !str_cmp( obj->owner, ch->name ) )
             || ( obj->name != NULL && !str_cmp( obj->name, mine ) ) ) )
            continue;
        while ( top->in_obj != NULL )
            top = top->in_obj;
        if ( top->carried_by != NULL )
            snprintf( buf, sizeof(buf), "Your corpse is carried by %s.\n\r",
                      PERS( top->carried_by, ch ) );
        else if ( top->in_room != NULL )
        {
            dungeon = dungeon_room_where( top->in_room );
            if ( dungeon != NULL )
            {
                snprintf( buf, sizeof(buf), "Your corpse lies in %s, %s.\n\r",
                          top->in_room->name, dungeon );
            }
            else if ( top->in_room->area != NULL )
            {
                char walk[64];

                if ( walkto_area_walk_name( top->in_room->area, walk, sizeof(walk) ) )
                    snprintf( buf, sizeof(buf),
                              "Your corpse lies in %s.  (Area: %s; WALKTO %s)\n\r",
                              top->in_room->name,
                              area_shown_name( top->in_room->area->name ),
                              walk );
                else
                    snprintf( buf, sizeof(buf), "Your corpse lies in %s.  (Area: %s)\n\r",
                              top->in_room->name,
                              area_shown_name( top->in_room->area->name ) );
            }
            else
            {
                snprintf( buf, sizeof(buf), "Your corpse lies in %s.\n\r",
                          top->in_room->name );
            }
        }
        else
            continue;
        send_to_char( buf, ch );
        found++;
    }
    if ( found == 0 )
        send_to_char( "You have no corpse lying anywhere.\n\r", ch );
}

void do_where( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    DESCRIPTOR_DATA *d;
    bool found;
    LIST_ITERATOR iter;

    one_argument( argument, arg );

    /* "where corpse", "where corpses", "where corpse?" */
    if ( arg[0] != '\0' && !str_prefix( "corps", arg ) )
    {
        where_corpses( ch );
        return;
    }

    if ( arg[0] == '\0' )
    {
	send_to_char( "Players near you:\n\r", ch );
	found = false;
	for ( d = descriptor_list; d != NULL; d = d->next )
	{
	    if ( d->connected == CON_PLAYING
	    && ( victim = d->character ) != NULL
	    &&   !IS_NPC(victim)
	    &&   victim->in_room != NULL
	    &&   ch->in_room != NULL
	    &&   victim->in_room->area == ch->in_room->area
	    &&   victim != ch
	    &&   can_see( ch, victim )
	    &&   !dungeon_where_hidden( ch, victim ) )
	    {
		found = true;
		/* In a dungeon: which, and the floor (dungeon.c). */
		snprintf(buf, sizeof(buf), "%-28s %s\n\r",
		    victim->name, dungeon_where_text( ch, victim ) );
		send_to_char( buf, ch );
	    }
	}
	if ( !found )
	    send_to_char( "There's no one around you.\n\r", ch );
    }
    else
    {
        found = false;
        FOR_EACH_CHARACTER( iter, victim )
        {
            if ( victim->in_room != NULL
            &&   ch->in_room != NULL
            &&   victim->in_room->area == ch->in_room->area
            &&   !IS_AFFECTED(victim, AFF_HIDE)
	    &&   !IS_AFFECTED(victim, AFF_SNEAK)
	    &&   !IS_AFFECTED2(victim, AFF2_STEALTH)
	    &&   !IS_AFFECTED2(victim, AFF2_SHADOWMELD)
	    &&   can_see( ch, victim )
	    &&   victim != ch
	    &&   !dungeon_where_hidden( ch, victim )
	    &&   is_name( arg, victim->name ) )
	    {
		found = true;
		snprintf(buf, sizeof(buf), "%-28s %s\n\r",
		    PERS(victim, ch), dungeon_where_text( ch, victim ) );
		send_to_char( buf, ch );
		break;
	    }
	}
	if ( !found )
	    act( "You didn't find any $T.", ch, NULL, arg, TO_CHAR );
    }

    return;
}

void do_gwhere( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    DESCRIPTOR_DATA *d;
    bool found;
    LIST_ITERATOR iter;

    one_argument( argument, arg );

    if( arg[0] == '\0' )
    {
	send_to_char( "Mortals around the game:\n\r", ch);
	found = false;
	for( d = descriptor_list; d != NULL; d = d->next )
	{
	    if( d->connected == CON_PLAYING
	    && ( victim = d->character ) != NULL
	    &&   !IS_NPC(victim)
	    &&   victim->in_room != NULL
	    &&   victim != ch
	    &&   can_see( ch, victim ) )
	    {
		found = true;
		snprintf(buf, sizeof(buf), "%-13s  Rm [%5d]  Rm Name: %-40s\n\r",
		victim->name, victim->in_room->vnum, victim->in_room->name );
		send_to_char( buf, ch );
	    }
	}
	if (!found)
	    send_to_char( "Your the only one home.\n\r", ch );
	}
	else
        {
            found = false;
            FOR_EACH_CHARACTER( iter, victim )
            {
                if( victim->in_room != NULL
                &&  can_see( ch, victim )
                &&  victim != ch
		&&  is_name( arg, victim->name ) )
		{
		    found = true;
		    snprintf(buf, sizeof(buf), " Name: '%s'  In Room: '%d'  Room Name: '%s'\n\r",
		    victim->name, victim->in_room->vnum, victim->in_room->name );
		    send_to_char( buf, ch );
		    break;
		}
	    }
	    if (!found)
		act( "They dont seem to be here", ch, NULL, NULL, TO_CHAR);
	}

   return;
}

void do_wizcheck( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    DESCRIPTOR_DATA *d;
    bool found;
    LIST_ITERATOR iter;

    one_argument( argument, arg );

    if( arg[0] == '\0' )
    {
	send_to_char( "Immortals around the game:\n\r", ch );
	found = false;
	for( d = descriptor_list; d != NULL; d = d->next )
	{
	    if ( d->connected == CON_PLAYING
	    && ( victim = d->character ) != NULL
	    &&   !IS_NPC(victim)
	    &&   IS_IMMORTAL(victim)
	    &&   victim->in_room != NULL
	    &&   can_see( ch, victim ) )
	    {
		found = true;
	/*	snprintf(buf, sizeof(buf), "Immortal: '%-13s'    Wizi: '[%5d]'  In Room:
'%-40d'\n\r",*/
                snprintf(buf, sizeof(buf), "Immortal: [%-13s]    Wizi: [%2d]  In Room: [%-5d]\n\r",
		    victim->name, victim->invis_level, victim->in_room->vnum );
		send_to_char( buf, ch );
	    }
	}
	if ( !found )
	    send_to_char( "Your the only imm on the game.\n\r", ch );
    }
    else
    {
        found = false;
        FOR_EACH_CHARACTER( iter, victim )
        {
            if( victim->in_room != NULL
            && IS_IMMORTAL(victim)
            && can_see( ch, victim )
	    && victim != ch
	    && is_name( arg, victim->name )
	    && !IS_NPC( victim ) )
	    {
		found = true;
		snprintf(buf, sizeof(buf), " Immortal: '%s'  Wizi: '%d'  In Room: '%d'\n\r",
	 	    victim->name, victim->invis_level, victim->in_room->vnum );
		    send_to_char( buf, ch );
		break;
	    }
	}
	if ( !found )
	    act( "They dont seem to be here at the moment.", ch, NULL, NULL, TO_CHAR );
	}
    return;
}

/* "one round", "12 rounds", "over a hundred rounds" */
static void consider_rounds( double rounds, char *out, size_t size )
{
    long whole = (long) ( rounds + 0.999 );

    if ( whole <= 1 )
        toc_strlcpy( out, "a single round", size );
    else if ( whole > 100 )
        toc_strlcpy( out, "over a hundred rounds", size );
    else
        snprintf( out, size, "about %ld rounds", whole );
}

/*
 * CONSIDER's prediction without a word said: each side's damage a round
 * (gear_consider_fight), the rounds each would need, and the verdict's
 * key -- scratch, easily, win, narrow, even, lose, die. consider_fight
 * says it; the balance feed makes it at the start of every encounter, so
 * every fight can be held to what CONSIDER would have told the player
 * (owner, 2026-11-10).
 */
/*
 * CONSIDER learns how each player fights (owner, 2026-11-14: "do anything
 * you can do to improve consider"). It counts weapons, and the fights
 * showed weapons predicted well -- melee 1.13x what it said, the foe's
 * blows 1.01x -- while skills and spells, which it never counted, added
 * about half again: 47 a round over 86 of melee in 56 solo kills. Which
 * skills and spells a player uses, and how often, is theirs to choose,
 * so it is learned from their own fights: each kill alone (one player, no
 * pet, not an instant kill, two rounds or more) feeds the damage the foe
 * took from skills and spells a round into an average of about the last
 * CONSIDER_LEARN_SPAN fights. Learned at one level, it holds within
 * CONSIDER_LEARN_LEVELS of it; further away (a remort, a long climb) the
 * next fight starts it again.
 */
void consider_learn_fight( CHAR_DATA *pc, CHAR_DATA *victim, int players, int pets )
{
    PC_DATA *p;
    long tenths;
    int span;

    if ( pc == NULL || IS_NPC(pc) || ( p = pc->pcdata ) == NULL
    ||   victim == NULL || !IS_NPC(victim) )
        return;
    if ( players != 1 || pets != 0 || victim->hit > 0 || victim->enc_rounds < 2 )
        return;
    tenths = 10L * UMAX( 0L, victim->enc_by_skills ) / victim->enc_rounds;
    tenths = UMIN( tenths, (long) POOL_MAX );
    /* The melee that landed against what the gear model said at the
       engage (2026-11-15: a monk's blows landed 1.3x the model against
       easy foes and up to 3.8x against hard ones). Learned beside the
       skills, from the same fights, and started again with them. */
    if ( victim->enc_pred_melee > 0 )
    {
        long melee = victim->enc_taken - victim->enc_by_skills - victim->enc_by_pets;
        long permille = melee <= 0 ? 0
            : 10000L * melee / ( (long) victim->enc_rounds * victim->enc_pred_melee );
        bool fresh = p->fight_melee_fights <= 0 || p->fight_skill_fights <= 0
            || abs( pc->level - p->fight_skill_level ) > CONSIDER_LEARN_LEVELS;

        /* One odd fight -- a stun, a lucky crit -- moves it, but never
           past twice the range it is used in. */
        permille = URANGE( (long) CONSIDER_MELEE_LOW / 2, permille,
                           (long) CONSIDER_MELEE_HIGH * 2 );
        if ( fresh )
        {
            p->fight_melee_permille = (int) permille;
            p->fight_melee_fights = 1;
        }
        else
        {
            span = UMIN( p->fight_melee_fights + 1, CONSIDER_LEARN_SPAN );
            p->fight_melee_permille += (int) ( ( permille - p->fight_melee_permille ) / span );
            p->fight_melee_fights = UMIN( p->fight_melee_fights + 1, CONSIDER_LEARN_KEEP );
        }
    }
    else if ( abs( pc->level - p->fight_skill_level ) > CONSIDER_LEARN_LEVELS )
        p->fight_melee_fights = 0;
    if ( p->fight_skill_fights <= 0
    ||   abs( pc->level - p->fight_skill_level ) > CONSIDER_LEARN_LEVELS )
    {
        p->fight_skill_tenths = tenths;
        p->fight_skill_fights = 1;
    }
    else
    {
        span = UMIN( p->fight_skill_fights + 1, CONSIDER_LEARN_SPAN );
        p->fight_skill_tenths += ( tenths - p->fight_skill_tenths ) / span;
        p->fight_skill_fights = UMIN( p->fight_skill_fights + 1, CONSIDER_LEARN_KEEP );
    }
    p->fight_skill_level = pc->level;
}

/* Skill and spell damage a round CONSIDER adds for this player: nothing
   until CONSIDER_LEARN_MIN fights are learned, or once the level has
   moved away from where they were. */
double consider_learned_melee( CHAR_DATA *ch )
{
    PC_DATA *p;

    if ( ch == NULL || IS_NPC(ch) || ( p = ch->pcdata ) == NULL
    ||   p->fight_melee_fights < CONSIDER_LEARN_MIN
    ||   abs( ch->level - p->fight_skill_level ) > CONSIDER_LEARN_LEVELS )
        return 1.0;
    return URANGE( CONSIDER_MELEE_LOW, p->fight_melee_permille, CONSIDER_MELEE_HIGH ) / 1000.0;
}

/* Skill and spell damage a round, as above. */
double consider_learned_skills( CHAR_DATA *ch )
{
    PC_DATA *p;

    if ( ch == NULL || IS_NPC(ch) || ( p = ch->pcdata ) == NULL
    ||   p->fight_skill_fights < CONSIDER_LEARN_MIN
    ||   abs( ch->level - p->fight_skill_level ) > CONSIDER_LEARN_LEVELS )
        return 0.0;
    return (double) p->fight_skill_tenths / 10.0;
}

const char *consider_predict( CHAR_DATA *ch, CHAR_DATA *victim, double *yours,
                              double *theirs, double *your_rounds, double *their_rounds,
                              bool *caster )
{
    double edge;

    gear_consider_fight( ch, victim, yours, theirs, caster );
    /* A Hyrule creature nothing can harm just now -- a bubble or blade
       trap, a patra inside its ring, a digdogger the Recorder has not
       shrunk -- is no win at any odds (review, 2026-11-13: an unshrunk
       Digdogger was "You should win easily", and every blow bounced). */
    if ( hyrule_shrugs_off( victim ) )
    {
        *yours = 0;
        *your_rounds = 0;
        *their_rounds = *theirs >= 0.5 ? UMAX( 1, ch->hit ) / *theirs : 0;
        return "untouchable";
    }
    *your_rounds = UMAX( 1, victim->hit ) / UMAX( 0.1, *yours );
    if ( *theirs < 0.5 )
    {
        *their_rounds = 0;
        return "scratch";
    }
    *their_rounds = UMAX( 1, ch->hit ) / *theirs;
    edge = *their_rounds / *your_rounds;
    if ( edge >= 4.0  ) return "easily";
    if ( edge >= 1.5  ) return "win";
    if ( edge >= 1.0  ) return "narrow";
    if ( edge >= 0.67 ) return "even";
    if ( edge >= 0.25 ) return "lose";
    return "die";
}

/*
 * The line that says CONSIDER counted a creature's own attack beside its
 * melee: a guardian's volley, Ganon's fireballs, a patra's ring
 * (guardian_special_expected_per_round, which answers 0 for anything
 * else, and for a patra whose ring is broken).
 */
/* Rounds past which CONSIDER says a fight it expects you to win is long:
   two minutes, at a round a PULSE_VIOLENCE. */
#define CONSIDER_LONG_ROUNDS 40

static void consider_special_line( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];
    double special = guardian_special_expected_per_round( victim, ch );

    if ( special < 0.5 )
        return;
    snprintf( buf, sizeof(buf),
        hyrule_patra_eyes_left( victim ) > 0 && !is_hyrule_guardian( victim )
            ? "That counts its ring's lash too: about %ld a round of it lands on you."
            : "That counts $S own attack too: about %ld a round of it lands on you.",
        (long) ( special + 0.5 ) );
    act( buf, ch, NULL, victim, TO_CHAR );
}

/*
 * What CONSIDER says beyond the level: how the hit points compare, the
 * fight as gear_consider_fight estimates it, one verdict, and what about
 * the foe changes a fight. It replaced a hit point scale in absolute
 * points -- 200 more decided "a match" or "a wimp" at every level, a
 * difference of 2,000 to 3,000 fell through it and repeated the level's
 * line, and a level 50 was told one foe could be killed "naked and
 * weaponless" and would "roll over you like a steam shovel" in the same
 * breath (Trentlin's log, 2026-10-24). The two now answer one question.
 */
static void consider_fight( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];
    char yours_text[64];
    char theirs_text[64];
    const char *msg;
    double ratio;
    double yours;
    double theirs;
    double your_rounds;
    double their_rounds;
    double learned;
    bool caster;
    const char *verdict;

    ratio =(double) UMAX( 1, victim->max_hit ) / UMAX( 1, ch->max_hit );
         if ( ratio < 0.2  ) msg = "$N has a fraction of your hit points.";
    else if ( ratio < 0.4  ) msg = "$N has about a third of your hit points.";
    else if ( ratio < 0.75 ) msg = "$N has about half your hit points.";
    else if ( ratio < 1.34 ) msg = "$N has about as many hit points as you.";
    else if ( ratio < 2.5  ) msg = "$N has about twice your hit points.";
    else if ( ratio < 5.0  ) msg = "$N has several times your hit points.";
    else                     msg = "$N has many times your hit points.";
    act( msg, ch, NULL, victim, TO_CHAR );

    /* The goblin is no fight: he never strikes back, and every blow takes
       a share of his health and sends him running (goblin.c). */
    if ( is_treasure_goblin( victim ) )
    {
        act( "$N never fights back: every blow takes a share of $S health and sends $M running.",
            ch, NULL, victim, TO_CHAR );
        return;
    }

    verdict = consider_predict( ch, victim, &yours, &theirs, &your_rounds, &their_rounds,
                                &caster );
    if ( !strcmp( verdict, "untouchable" ) )
    {
        if ( hyrule_patra_eyes_left( victim ) > 0 )
            msg = "$N's great eye is out of reach while its ring of eyes orbits it: "
                  "each blow cuts down one of the ring first.";
        else if ( hyrule_is_digdogger( victim ) )
            msg = "$N is far too big to hurt as it is: something must make it smaller first.";
        else
            msg = "Nothing you have can harm $N: go round it.";
        act( msg, ch, NULL, victim, TO_CHAR );
        progress_consider( ch, victim, yours, theirs, your_rounds, their_rounds, verdict,
                           caster );
        /* What it does to you meanwhile, as for any guardian. */
        if ( their_rounds > 0 )
        {
            consider_rounds( their_rounds, theirs_text, sizeof(theirs_text) );
            snprintf( buf, sizeof(buf), "Meanwhile $E would need %s to bring you down.",
                      theirs_text );
            act( buf, ch, NULL, victim, TO_CHAR );
        }
        consider_special_line( ch, victim );
        return;
    }
    if ( !strcmp( verdict, "scratch" ) )
    {
        consider_rounds( your_rounds, yours_text, sizeof(yours_text) );
        snprintf( buf, sizeof(buf),
            "$N could barely scratch you; you would need %s to bring $M down.",
            yours_text );
        act( buf, ch, NULL, victim, TO_CHAR );
        msg = "You should win easily.";
    }
    else
    {
        consider_rounds( your_rounds, yours_text, sizeof(yours_text) );
        consider_rounds( their_rounds, theirs_text, sizeof(theirs_text) );
        snprintf( buf, sizeof(buf),
            "Blow for blow, you would need %s to bring $N down; $E would need %s for you.",
            yours_text, theirs_text );
        act( buf, ch, NULL, victim, TO_CHAR );
             if ( !strcmp( verdict, "easily" ) ) msg = "You should win easily.";
        else if ( !strcmp( verdict, "win" ) )    msg = "You should win.";
        else if ( !strcmp( verdict, "narrow" ) ) msg = "You should win, but not by much.";
        else if ( !strcmp( verdict, "even" ) )   msg = "It could go either way.";
        else if ( !strcmp( verdict, "lose" ) )   msg = "You would probably lose.";
        else                                     msg = "You would almost certainly die.";
    }
    act( msg, ch, NULL, victim, TO_CHAR );
    /* A win that is a slog: Mud School's educated goblin was "You should win
       easily" in 158 rounds, and a level 4 fought it for six minutes
       wondering (Ravagger's logs, 2026-11-19). Said beside the verdict,
       never instead of it. */
    if ( your_rounds >= CONSIDER_LONG_ROUNDS
    &&   ( !strcmp( verdict, "scratch" ) || !strcmp( verdict, "easily" )
        || !strcmp( verdict, "win" ) || !strcmp( verdict, "narrow" ) ) )
    {
        long minutes = (long) ( your_rounds * PULSE_VIOLENCE / PULSE_PER_SECOND / 60.0 + 0.5 );

        snprintf( buf, sizeof(buf), "It would be a long fight, though: about %ld minute%s.",
                  UMAX( 1, minutes ), minutes == 1 ? "" : "s" );
        act( buf, ch, NULL, victim, TO_CHAR );
    }
    /* The prediction, for holding it to the fight that follows. */
    progress_consider( ch, victim, yours, theirs, your_rounds, their_rounds, verdict, caster );
    if ( ( learned = consider_learned_skills( ch ) ) >= 1.0 )
    {
        snprintf( buf, sizeof(buf),
            "That counts about %ld a round from the skills and spells you used in your\n\r"
            "recent fights alone.\n\r", (long) ( learned + 0.5 ) );
        send_to_char( buf, ch );
    }
    else if ( caster )
        send_to_char( "(That counts your weapons only; after a few fights alone it counts the spells\n\r"
                      "you use too.)\n\r", ch );
    {
        double melee = consider_learned_melee( ch );
        int tenths = (int) ( melee * 10.0 + 0.5 );

        if ( tenths != 10 )
        {
            snprintf( buf, sizeof(buf),
                "Your blows have landed about %d.%d times what your gear alone suggests in\n\r"
                "your recent fights alone, and that is counted.\n\r", tenths / 10, tenths % 10 );
            send_to_char( buf, ch );
        }
    }
    consider_special_line( ch, victim );

    if ( IS_AFFECTED( victim, AFF_SANCTUARY ) )
        act( "$N is wrapped in sanctuary: your blows do half.", ch, NULL, victim, TO_CHAR );
    if ( IS_AFFECTED( victim, AFF_HASTE )
    ||   ( IS_NPC(victim) && IS_SET( victim->off_flags, OFF_FAST ) ) )
        act( "$N moves with unnatural speed.", ch, NULL, victim, TO_CHAR );
    if ( IS_NPC(victim) && IS_SET( victim->act, ACT_AGGRESSIVE ) )
        act( "$N looks ready to attack anyone who comes near.", ch, NULL, victim, TO_CHAR );
    if ( victim->fighting != NULL && victim->fighting != ch )
        act( "$N is already fighting someone else.", ch, NULL, victim, TO_CHAR );
}

void do_consider( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    char *msg;
    int diff;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Consider killing whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They're not here.\n\r", ch );
	return;
    }
    bestiary_note_seen( ch, victim );       /* considered: bestiary.c */

    /* Sizing a mobile up is not an attack: only one nobody may fight is
       not rated. It used to ask is_safe, which says its own piece first,
       so a CONSIDER in the Temple answered "Not in the temple my dear."
       and then "Don't even think about it." (play journal, 2026-10-24).
       A player is still is_safe's to answer, and it says why. */
    /* The treasure goblin is protected from the bottle and the rite, not
       from a fight: he is still rated. */
    if ( IS_NPC(victim) ? is_protected_npc( victim ) && !is_treasure_goblin( victim )
                        : ( victim != ch && is_safe( ch, victim ) ) )
    {
	if ( IS_NPC(victim) )
	    send_to_char("Don't even think about it.\n\r",ch);
	return;
    }

    diff = victim->level - ch->level;

    /* The level, and only the level: who would win is the verdict's to
       say, and a level line that promised a kill "naked and weaponless"
       sat above a fight the foe's hit points made hopeless. */
    if ( victim == ch )
        msg = "You are exactly your own level.";
    else if ( diff <= -10 ) msg = "$N is far below your level.";
    else if ( diff <=  -5 ) msg = "$N is well below your level.";
    else if ( diff <=  -2 ) msg = "$N is a little below your level.";
    else if ( diff <=   1 ) msg = "$N is about your level.";
    else if ( diff <=   4 ) msg = "$N is a little above your level.";
    else if ( diff <=   9 ) msg = "$N is well above your level.";
    else                    msg = "$N is far above your level.";

    act(msg, ch, NULL, victim, TO_CHAR);
    tutorial_learned( ch, "consider" );     /* sized something up: tutorial.c */

    if ( victim != ch )
        consider_fight( ch, victim );

    if( !IS_NPC(victim) && victim->pcdata->pk_state == 1)
    {
	send_to_char("***PKILLER***\n\r",ch);
    }
    else if(!IS_NPC(victim) && IS_SET(victim->act, PLR_WANTED ) )
    {
	send_to_char("***WANTED***\n\r",ch);
    }

    return;
}


void set_title( CHAR_DATA *ch, char *title )
{
    char buf[MAX_STRING_LENGTH];

    if ( IS_NPC(ch) )
    {
	bug( "Set_title: NPC.", 0 );
	return;
    }

    if ( title[0] != '.' && title[0] != ',' && title[0] != '!' && title[0] != '?' )
    {
        buf[0] = ' ';
        toc_strlcpy( buf+1, title, sizeof(buf) - 1 );
    }
    else
    {
        toc_strlcpy( buf, title, sizeof(buf) );
    }
    color_close( buf, sizeof(buf) );

    free_string( ch->pcdata->title );
    ch->pcdata->title = str_dup( buf );
    return;
}


/*
 * The title a character's class gives them at their level -- the one a
 * level-up hands out. A title the player chose themselves outranks it:
 * pass force to replace that too (creation, TITLE DEFAULT).
 */
void set_class_title( CHAR_DATA *ch, bool force )
{
    char buf[MAX_STRING_LENGTH];
    int level;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
	return;

    if ( ch->pcdata->title_custom && !force )
	return;

    if ( ch->class < 0 || ch->class >= MAX_CLASS )
	return;

    level = URANGE( 0, ch->level, MAX_LEVEL );
    snprintf( buf, sizeof(buf), "the %s",
        title_table [ch->class] [level] [ch->sex == SEX_FEMALE ? 1 : 0] );
    set_title( ch, buf );
    if ( force )
	ch->pcdata->title_custom = false;
}


void do_title( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    if ( IS_NPC(ch) )
	return;

    if ( argument[0] == '\0' )
    {
	snprintf( buf, sizeof(buf),
	    "Your title is:%s\n\r"
	    "%s\n\r"
	    "TITLE <text> sets your own; TITLE DEFAULT goes back to your class title.\n\r",
	    ch->pcdata->title,
	    ch->pcdata->title_custom
		? "You chose it, so it stays when you level."
		: "It is your class title, and changes as you level." );
	send_to_char( buf, ch );
	return;
    }

    if( IS_SET(ch->comm, COMM_NOTITLE ) ) {
	send_to_char("Your title command has been revoked.\n\r",ch);
	return;
    }

    if(!IS_NPC(ch) && ch->pcdata->on_quest)
    {
      send_to_char("You can't change your title while on a Hero Quest.\n\r",ch);
      return;
    }

    if ( !str_cmp( argument, "default" ) )
    {
	set_class_title( ch, true );
	snprintf( buf, sizeof(buf),
	    "Your title is your class title again:%s\n\r", ch->pcdata->title );
	send_to_char( buf, ch );
	return;
    }

    color_truncate( argument, 45 );

    smash_tilde( argument );
    set_title( ch, argument );
    /* A title you chose is yours until you say otherwise; advance_level
       only hands out the class title to characters who never picked one. */
    ch->pcdata->title_custom = true;
    send_to_char( "Ok.\n\r", ch );
}


void do_description( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    if ( argument[0] != '\0' )
    {
	if(!IS_NPC(ch) && ch->pcdata->on_quest)
	{
	  send_to_char("You can't change your description while on a Hero Quest.\n\r",ch);
	  return;
	}

        buf[0] = '\0';
        smash_tilde( argument );
        if ( argument[0] == '+' )
        {
            if ( ch->description != NULL )
                toc_strlcpy( buf, ch->description, sizeof(buf) );
            argument++;
            while ( isspace(*argument) )
                argument++;
        }

	if ( strlen(buf) + strlen(argument) >= MAX_STRING_LENGTH - 2 )
	{
	    send_to_char( "Description too long.\n\r", ch );
	    return;
	}

        toc_strlcat( buf, argument, sizeof(buf) );
        toc_strlcat( buf, "\n\r", sizeof(buf) );
	free_string( ch->description );
	ch->description = str_dup( buf );
    }

    send_to_char( "Your description is:\n\r", ch );
    send_to_char( ch->description ? ch->description : "(None).\n\r", ch );
    return;
}


void do_arrive( CHAR_DATA *ch, char *argument )
{
     char buf[MAX_STRING_LENGTH];

    if ( IS_NPC(ch) )
	return;

    if(ch->pcdata->on_quest)
    {
      send_to_char("Your arrive and depart messages are fixed on a hero quest.\n\r",ch);
      return;
    }

    if ( argument[0] == '\0' )
    {
        if (ch->pcdata->arrive[0] != '\0')
        {
	    send_to_char( "Current arrive message:\n\r", ch );
            act(ch->pcdata->arrive, ch, "south", "the south", TO_CHAR);
        }
        else
        {
            send_to_char("You don't currently have an arrive message.\n\r", ch);
        }
	return;
    }

    color_truncate( argument, 55 );

    if ( (strstr(argument,"$n") == NULL)
    || ( (strstr(argument,"$t") == NULL)
      && (strstr(argument,"$T") == NULL) ) )
    {
	send_to_char(
"Arrive messages must contain a $n where you want your name placed\n\r\
and either a $t or a $T where you want the direction placed.\n\r", ch );
	return;
    }

      if (str_counter("$", argument) > 2)
    {
        send_to_char(
"Arrive messages must contain a $n where you want your name placed\n\r\
and either a $t or a $T where you want the direction placed.\n\r", ch );
        snprintf(buf, sizeof(buf),"%s tried to use more than 2 $'s in their arrive.",ch->name);
        log_string(buf);
        return;
    }

    smash_tilde( argument );
    send_to_char( "Ok.\n\r", ch );

    free_string( ch->pcdata->arrive );
    ch->pcdata->arrive = str_dup( argument );
    if (ch->pcdata->arrive[0] != '\0')
    {
        send_to_char( "New message: ", ch );
        act(ch->pcdata->arrive, ch, "south", "the south", TO_CHAR);
        send_to_char( "\n\r", ch );
    }
    return;
}


void do_depart( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    if ( IS_NPC(ch) )
	return;

    if(ch->pcdata->on_quest)
    {
     send_to_char("Your arrive/departs are fixed on a hero quest.\n\r",ch);
     return;
    }

    if ( argument[0] == '\0' )
    {
        if (ch->pcdata->depart[0] != '\0')
        {
	    send_to_char( "Current depart message:\n\r", ch );
            act(ch->pcdata->depart, ch, "south", "the south", TO_CHAR);
        }
        else
	{
            send_to_char("You don't currently have a depart message.\n\r", ch);
        }
	return;
    }

    color_truncate( argument, 55 );

    if ( (strstr(argument,"$n") == NULL)
    || ( (strstr(argument,"$t") == NULL)
      && (strstr(argument,"$T") == NULL) ) )
    {
	send_to_char(
"Depart messages must contain a $n where you want your name placed\n\r\
and either a $t or a $T where you want the direction placed.\n\r", ch );
	return;
    }

      if (str_counter("$", argument) > 2)
    {
        send_to_char(
"Depart messages must contain a $n where you want your name placed\n\r\
and either a $t or a $T where you want the direction placed.\n\r", ch );
        snprintf(buf, sizeof(buf),"%s tried to use more than 2 $'s in their depart.",ch->name);
        log_string(buf);
        return;
    }

    smash_tilde( argument );
    send_to_char( "Ok.\n\r", ch );

    free_string( ch->pcdata->depart );
    ch->pcdata->depart = str_dup( argument );
    if (ch->pcdata->depart != NULL)
    {
        send_to_char( "New message: ", ch );
        act(ch->pcdata->depart, ch, "south", "the south", TO_CHAR);
        send_to_char( "\n\r", ch );
    }
    return;
}


void do_report( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    char buf[MAX_INPUT_LENGTH];

    snprintf(buf, sizeof(buf),
	"You say 'I have %d/%d hp %d/%d mana %d/%d end %ld xp.'\n\r",
	ch->hit,  ch->max_hit,
	ch->mana, ch->max_mana,
	ch->move, ch->max_move,
	ch->exp   );

    send_to_char( buf, ch );

    snprintf(buf, sizeof(buf), "$n says 'I have %d/%d hp %d/%d mana %d/%d end %ld xp.'",
	ch->hit,  ch->max_hit,
	ch->mana, ch->max_mana,
	ch->move, ch->max_move,
	ch->exp   );

    act( buf, ch, NULL, NULL, TO_ROOM );

    return;
}

void do_teachlist(CHAR_DATA *ch, char *argument)
{
   UNUSED_PARAM(argument);

   MOB_INDEX_DATA *pMobIndex;
   char buf[MAX_STRING_LENGTH];
   struct guildmaster_type gmdata;
   int gn = 0;
   int i,counter,col;

   if (IS_NPC(ch))
   {  send_to_char("Don't think so.\n\r",ch);
      return;
   }
   if (!ch->pcdata)
   {  send_to_char("You have no need to practice anything.\n\r", ch);
      return;
   }
   for (counter=0; guildmaster_table[counter].vnum != 0; counter++)
   {
       gmdata = guildmaster_table[counter];
       if (gmdata.class == CLASS_OTHER && ch->class == gmdata.guild)
         continue;
       if ( (gmdata.class != CLASS_ANY && gmdata.class != CLASS_OTHER)
            && (ch->class != gmdata.class) )
         continue;
       if ((gmdata.guild != GUILD_ANY)
            && (ch->pcdata->guild != gmdata.guild))
            continue;

      col = 0;
      pMobIndex = get_mob_index(gmdata.vnum);

        if (pMobIndex == NULL)
           continue;
        if (gmdata.can_teach[0] == NULL)
           continue;

        snprintf(buf, sizeof(buf), "At guildmaster %s:\n\r",
        pMobIndex->short_descr);
        send_to_char(buf,ch);

        for (i = 0; i < MAX_TEACH; i++)
        {
            if (gmdata.can_teach[i] == NULL)
                break;

            gn = skill_lookup(gmdata.can_teach[i]);

            if (gn < 0) continue;

            if (59 < skill_table[gn].skill_level[ch->class])
               continue;
            if (ch->pcdata->learned[gn] < 1)
               continue;

            snprintf(buf, sizeof(buf),"%-25s ", skill_table[gn].name);
            send_to_char(buf,ch);
            if (++col % 3 == 0)
                send_to_char("\n\r",ch);
        }
        if (col % 3 != 0)
            send_to_char("\n\r",ch);

        send_to_char("\n\r",ch);

        col = 0;
   }
}


/*
 * Where to raise the skills you already know.
 *
 * A skill sits at 1% until somebody practises you, and nothing told you
 * who. This lists, per guildmaster your class and guild allow, the skills
 * you hold that they can teach -- the set PRACTICE will accept there.
 */
void do_practicelist(CHAR_DATA *ch, char *argument)
{
    MOB_INDEX_DATA *pMobIndex;
    struct guildmaster_type gmdata;
    char buf[MAX_STRING_LENGTH];
    int counter, i, sn, col;
    int trainers = 0;

    UNUSED_PARAM(argument);

    if (IS_NPC(ch) || ch->pcdata == NULL)
    {
        send_to_char("You have no need to practice anything.\n\r", ch);
        return;
    }

    for (counter = 0; guildmaster_table[counter].vnum != 0; counter++)
    {
        gmdata = guildmaster_table[counter];

        /* The same three gates do_gain applies, so this never lists a
           trainer who would turn you away at the door. */
        if (gmdata.class == CLASS_OTHER && ch->class == gmdata.guild)
            continue;
        if ((gmdata.class != CLASS_ANY && gmdata.class != CLASS_OTHER)
         && (ch->class != gmdata.class))
            continue;
        if ((gmdata.guild != GUILD_ANY)
         && (ch->pcdata->guild != gmdata.guild))
            continue;

        pMobIndex = get_mob_index(gmdata.vnum);
        if (pMobIndex == NULL || gmdata.can_teach[0] == NULL)
            continue;

        col = 0;
        for (i = 0; i < MAX_TEACH; i++)
        {
            if (gmdata.can_teach[i] == NULL)
                break;

            sn = skill_lookup(gmdata.can_teach[i]);
            if (sn < 0)
                continue;

            /* Only what you already have: practising is raising a skill,
               not acquiring one. */
            if (ch->pcdata->learned[sn] <= 0)
                continue;

            if (col == 0)
            {
                snprintf(buf, sizeof(buf), "%s can practice you in:\n\r",
                         pMobIndex->short_descr);
                send_to_char(buf, ch);
                trainers++;
            }

            snprintf(buf, sizeof(buf), "  %-20s %3d%%",
                     skill_table[sn].name, ch->pcdata->learned[sn]);
            send_to_char(buf, ch);

            if (++col % 3 == 0)
                send_to_char("\n\r", ch);
        }

        if (col > 0)
        {
            if (col % 3 != 0)
                send_to_char("\n\r", ch);
            send_to_char("\n\r", ch);
        }
    }

    if (trainers == 0)
    {
        send_to_char("No guildmaster you can use teaches anything you know "
                     "yet.\n\r", ch);
        return;
    }

    snprintf(buf, sizeof(buf), "You have %d practice session%s left.\n\r",
             ch->practice, ch->practice == 1 ? "" : "s");
    send_to_char(buf, ch);
}


/*
 * What every guildmaster you may use will sell you, and what you already
 * hold. "have" in the cost column means you have it; a number is the
 * training cost.
 */
/* GAINLIST TRAINERS: what each trainer who serves this character sells.
   Plain GAINLIST is the ticked and crossed list in abilities.c. */
void gainlist_by_trainer(CHAR_DATA *ch, char *argument)
{
   UNUSED_PARAM(argument);

   MOB_INDEX_DATA *pMobIndex;
   char buf[MAX_STRING_LENGTH];
   DString out;
   bool cut = false;
   bool isgroup;
   struct guildmaster_type gmdata;
   int gn = 0;
   int i,counter,col;

   if (IS_NPC(ch))
   {  send_to_char("Don't think so.\n\r",ch);
      return;
   }
   if (!ch->pcdata)
   {  send_to_char("You have no need to practice anything.\n\r", ch);
      return;
   }
   /* Built in a bounded DString and paged: a list asked for by name,
      and one line of it is still a fixed buf (growable output buffers). */
   dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
   for (counter=0; guildmaster_table[counter].vnum != 0; counter++)
   {
       gmdata = guildmaster_table[counter];

       if (gmdata.class == CLASS_OTHER && ch->class == gmdata.guild)
         continue;
       if ( (gmdata.class != CLASS_ANY && gmdata.class != CLASS_OTHER)
            && (ch->class != gmdata.class) )
         continue;
       if ((gmdata.guild != GUILD_ANY)
            && (ch->pcdata->guild != gmdata.guild))
            continue;

      col = 0;
      pMobIndex = get_mob_index(gmdata.vnum);

        if (pMobIndex == NULL)
           continue;
        if (gmdata.can_gain[0] == NULL)
           continue;
        /* Whole trainers only: one that would pass the limit is left
           off with the rest, and the list says so. */
        if ( !dstring_fits( &out, 4 * MAX_STRING_LENGTH ) )
        {
            cut = true;
            break;
        }
        snprintf(buf, sizeof(buf), "At guildmaster %s:\n\r",
                     pMobIndex->short_descr);
        dstring_append_cstr( &out, buf );

        for (i = 0; i < MAX_GAIN; i++)
        {
            if (gmdata.can_gain[i] == NULL)
                break;

            gn = group_lookup(gmdata.can_gain[i]);

            isgroup = true;
            if ((gn < 0) || (group_table[gn].name == NULL))
            {   gn = skill_lookup(gmdata.can_gain[i]);
                isgroup = false;
            }
            if (gn < 0)
               continue;

            /* Whether you already have it is the thing you came to find
               out; printing only the price left you to work it out against
               GROUPS by hand. */
            {
                const char *name;
                int cost;
                bool known;

                if (isgroup)
                {
                    name  = group_table[gn].name;
                    cost  = group_table[gn].rating[ch->class];
                    known = ch->pcdata->group_known[gn];
                }
                else
                {
                    name  = skill_table[gn].name;
                    cost  = skill_table[gn].rating[ch->class];
                    known = ch->pcdata->learned[gn] > 0;
                }

                if (known)
                    snprintf(buf, sizeof(buf), "%-20s %-7s ", name, "have");
                else if (cost <= 0)
                    /* do_gain refuses a rating of 0 or less, so listing it
                       as costing nothing invites a request that is always
                       turned down. */
                    snprintf(buf, sizeof(buf), "%-20s %-7s ", name, "n/a");
                else
                    snprintf(buf, sizeof(buf), "%-20s %-7d ", name, cost);
                dstring_append_cstr( &out, buf );
            }
            if (++col % 3 == 0)
                dstring_append_cstr( &out, "\n\r" );
        }
        if (col % 3 != 0)
            dstring_append_cstr( &out, "\n\r" );

        dstring_append_cstr( &out, "\n\r" );

        col = 0;
   }
   if ( cut || out.truncated )  /* the room kept above holds this line */
       dstring_append_cstr( &out, "... and more trainers than one list holds.\n\r" );
   if ( dstring_length( &out ) > 0 )
       page_to_char( dstring_cstr( &out ), ch );
   dstring_free( &out );
}


void do_practice(CHAR_DATA *ch, char *argument)
{
    int i, counter,  sn;
    char buf[MAX_INPUT_LENGTH];
    CHAR_DATA *gm;
    struct guildmaster_type gmdata;
    bool foundgm;
    int legacy_sn = -1;     /* a LEGACY pick named: any guildmaster teaches it */
    bool gm_serves;

    if (!ch->pcdata)
    {
	send_to_char("You have no need to practice anything.\n\r", ch);
	return;
    }

    for ( gm = ch->in_room->people; gm != NULL; gm = gm->next_in_room )
    {
	if ( IS_NPC(gm) && IS_SET(gm->act, ACT_PRACTICE) && can_see(ch, gm) )
	    break;
    }

    foundgm = false;
    if (gm != NULL)
	for (counter=0; guildmaster_table[counter].vnum != 0; counter++)
	{
	    gmdata = guildmaster_table[counter];
	    if (gmdata.vnum == gm->pIndexData->vnum)
	    {
		foundgm = true;
		break;
	    }
	}

    /* Freddy the training guru teaches heroes only (abilities_hero.c);
       below that, PRACTICE alone in his room is the usual list. */
    if ( foundgm && !IS_NPC(ch) && gmdata.vnum == MOB_VNUM_TRAINING_GURU
    &&   ch->level < LEVEL_HERO )
    {
	if ( argument[0] != '\0' )
	{
	    hero_trainer_refuses( ch, gm, gmdata.vnum );
	    return;
	}
	foundgm = false;
    }

    if (!foundgm && (argument[0] == '\0'))
    {
	int col;

	col    = 0;
	for ( sn = 0; sn < MAX_SKILL; sn++ )
	{
	    if ( skill_table[sn].name == NULL )
		break;
	    if ( ch->level < class_skill_level( ch, sn )
		    || ch->pcdata->learned[sn] < 1 /* skill is not known */)
		continue;

	    snprintf(buf, sizeof(buf), "%-18s %3d%%  ",
		skill_table[sn].name, ch->pcdata->learned[sn] );
	    send_to_char( buf, ch );
	    if ( ++col % 3 == 0 )
		send_to_char( "\n\r", ch );
	}

	if ( col % 3 != 0 )
	    send_to_char( "\n\r", ch );

	snprintf(buf, sizeof(buf), "You have %d practice sessions left.\n\r",
	    ch->practice );
	send_to_char( buf, ch );
	return;
    }
    else if (!foundgm)
    {
	   send_to_char("But there is no one here to teach you!\n\r", ch);
	return;
    }

    /* A LEGACY pick is practised at any guildmaster at all, whatever the
       class or guild they teach (legacy.c, stage 4). */
    if ( argument[0] != '\0' )
	legacy_sn = legacy_practice_sn( ch, argument );
    /* Whether this guildmaster would teach this character anyway: then
       their own skills come first, and a pick only by its whole name or
       when nothing the guildmaster teaches matches (PRACTICE D for dodge
       went to a kept dirt kicking). Otherwise only a pick is taught. */
    gm_serves = !( gmdata.class == CLASS_OTHER && ch->class == gmdata.guild )
	&& !( ( gmdata.class != CLASS_ANY && gmdata.class != CLASS_OTHER )
	      && ch->class != gmdata.class )
	&& !( gmdata.guild != GUILD_ANY && ch->pcdata->guild != gmdata.guild );

    if(legacy_sn < 0 && gmdata.class == CLASS_OTHER && ch->class == gmdata.guild)
    {
      act("The $n tells you, 'Your knowledge is beyond mine. I can't teach you.'",
	      gm, NULL, ch, TO_VICT);
      return;
    }

    if ( legacy_sn < 0 && (gmdata.class != CLASS_ANY && gmdata.class != CLASS_OTHER)
      && (ch->class != gmdata.class) )
    {
	send_to_char("You are the wrong class to train with this guildmaster.\n\r",ch);
	return;
    }

    if (legacy_sn < 0 && (gmdata.guild != GUILD_ANY)
    && (ch->pcdata->guild != gmdata.guild))
    {
	act("The $n tells you 'I only train members of my guild.'",
		      gm, NULL, ch, TO_VICT);
	return;
    }


    if ( IS_SET(ch->act, PLR_TRAITOR) )
    {
	act("$n tells you 'I don't train TRAITORS!!!'",
		      gm, NULL, ch, TO_VICT);
	return;
    }

    if (argument[0]=='\0')
    {
        int col;

        col = 0;
        for ( i = 0 ; i < MAX_TEACH; i++ )
        {
            if (gmdata.can_teach[i] == NULL)
                break;

            sn = skill_lookup(gmdata.can_teach[i]);

            if ((sn < 0) || (skill_table[sn].name == NULL) )
            {
			 snprintf(buf, sizeof(buf), "[*****] BUG: Skill lookup failed for %s.",
                                        gmdata.can_teach[i] );
                log_string( buf );
                continue;
            }

	    if ( ch->level < class_skill_level( ch, sn )
              || ch->pcdata->learned[sn] < 1 /* skill is not known */)
                continue;

            snprintf(buf, sizeof(buf), "%-18s %3d%%  ",
                skill_table[sn].name, ch->pcdata->learned[sn] );
            send_to_char( buf, ch );
            if ( ++col % 3 == 0 )
                send_to_char( "\n\r", ch );
        }
        /* The LEGACY picks, which every guildmaster teaches. */
        for ( sn = 1; sn < MAX_SKILL; sn++ )
        {
            bool listed = false;

            if ( skill_table[sn].name == NULL || !legacy_kept( ch, sn )
              || ch->level < class_skill_level( ch, sn )
              || ch->pcdata->learned[sn] < 1 )
                continue;
            for ( i = 0; i < MAX_TEACH && gmdata.can_teach[i] != NULL; i++ )
                if ( skill_lookup( gmdata.can_teach[i] ) == sn )
                    listed = true;
            if ( listed )
                continue;
            snprintf(buf, sizeof(buf), "%-18s %3d%%  ",
                skill_table[sn].name, ch->pcdata->learned[sn] );
            send_to_char( buf, ch );
            if ( ++col % 3 == 0 )
                send_to_char( "\n\r", ch );
        }

        if ( col % 3 != 0 )
            send_to_char( "\n\r", ch );

	   snprintf(buf, sizeof(buf), "You have %d practice sessions left.\n\r",
            ch->practice );
        send_to_char( buf, ch );

        return;
    }

    if (argument[0]!='\0')
    {
        int adept;
        int count = 1;
        int done = 0;
        char what[MAX_INPUT_LENGTH];
        char *last;

        /*
         * PRACTICE <skill> <count|max>. One session per command meant
         * typing the same PRACTICE six to nine times at a guildmaster
         * (October 2026 logs); a trailing number, or MAX, spends that
         * many at once and stops at adept or at the last session.
         */
        toc_strlcpy( what, argument, sizeof(what) );
        while ( what[0] != '\0' && what[strlen(what) - 1] == ' ' )
            what[strlen(what) - 1] = '\0';
        if ( ( last = strrchr( what, ' ' ) ) != NULL )
        {
            if ( !str_cmp( last + 1, "max" ) || !str_cmp( last + 1, "all" ) )
            {
                count = 1000;
                *last = '\0';
            }
            else if ( is_number( last + 1 ) )
            {
                if ( strlen( last + 1 ) > 3 || !parse_int( last + 1, 1, 999, &count ) )
                {
                    send_to_char( "Practice how many times?\n\r", ch );
                    return;
                }
                *last = '\0';
            }
            while ( what[0] != '\0' && what[strlen(what) - 1] == ' ' )
                what[strlen(what) - 1] = '\0';
        }

        /* The third time running, say the count exists (players' logs,
           2026-11-13: PRACTICE SWORD seventeen times in a row). */
        if ( count == 1 && ch->desc != NULL && ch->desc->repeat == 2 )
            send_to_char( "(Tip: PRACTICE <skill> <number> or PRACTICE <skill> MAX "
                          "spends several sessions at once.)\n\r", ch );

        if ( !IS_AWAKE(ch) )
        {
            send_to_char( "In your dreams, or what?\n\r", ch );
            return;
        }

        if ( ch->practice <= 0 )
        {
            send_to_char( "You have no practice sessions left.\n\r", ch );
		  return;
        }

        sn = -1;
        for ( i = 0 ; gm_serves && (i < MAX_TEACH) && (sn < 0); i++ )
        {
	    if ((gmdata.can_teach[i] != NULL)
            && what[0] != '\0'
            && !str_prefix(what,gmdata.can_teach[i]))
                sn = skill_lookup(gmdata.can_teach[i]);
        }
        /* Secondary word-prefix fallback: e.g. "practice arm" at Salir
           matches "psionic armor" when no skill starts with "arm". */
        if ( sn < 0 && gm_serves && what[0] != '\0' && !IS_NPC(ch) )
        {
            int matched_sn = -1;
            int matches = 0;
            char choices[MAX_STRING_LENGTH];

            choices[0] = '\0';
            for ( i = 0; i < MAX_TEACH; i++ )
            {
                int cand;
                const char *sp;

                if ( gmdata.can_teach[i] == NULL )
                    continue;
                cand = skill_lookup( gmdata.can_teach[i] );
                if ( cand < 0 || ch->pcdata->learned[cand] < 1 )
                    continue;
                for ( sp = strchr( gmdata.can_teach[i], ' ' ); sp != NULL; sp = strchr( sp + 1, ' ' ) )
                {
                    if ( !str_prefix( what, sp + 1 ) )
                    {
                        matched_sn = cand;
                        if ( matches > 0 )
                            toc_strlcat( choices, ", ", sizeof(choices) );
                        toc_strlcat( choices, gmdata.can_teach[i], sizeof(choices) );
                        matches++;
                        break;
                    }
                }
            }
            if ( matches == 1 )
                sn = matched_sn;
            else if ( matches > 1 )
            {
                snprintf( buf, sizeof(buf),
                          "Be more specific -- did you mean: %s?\n\r", choices );
                send_to_char( buf, ch );
                return;
            }
        }
        if ( legacy_sn >= 0
          && ( sn < 0 || ch->pcdata->learned[sn] < 1
               || !str_cmp( what, skill_table[legacy_sn].name ) ) )
            sn = legacy_sn;


        /* Held, but not yet usable: a remort is level 3 holding psionics
           that open between 17 and 28, and the awakening sends them to
           Salir, who only said "You can't practice that." */
        if ( sn >= 0 && !IS_NPC(ch)
        &&   ch->pcdata->learned[sn] >= 1
        &&   class_skill_rating( ch, sn ) != 0
        &&   ch->level < class_skill_level( ch, sn ) )
        {
            snprintf( buf, sizeof(buf),
                "You hold %s, but cannot train it until level %d.\n\r",
                skill_table[sn].name, class_skill_level( ch, sn ) );
            send_to_char( buf, ch );
            return;
        }

        if ( sn < 0 || ( !IS_NPC(ch)
        &&   (ch->level < class_skill_level( ch, sn )
        ||    ch->pcdata->learned[sn] < 1 /* skill is not known */
        ||    class_skill_rating( ch, sn ) == 0)))
        {
            send_to_char( "You can't practice that.\n\r", ch );
            return;
        }

        adept = IS_NPC(ch) ? 100 : class_table[ch->class].skill_adept;

        if ( sn == gsn_heros_grip )
            adept = UMIN( adept, HEROS_GRIP_PRACTICE_MAX );

        if ( ch->pcdata->learned[sn] >= adept )
        {
            if ( sn == gsn_heros_grip
              && ch->pcdata->learned[sn] < 100 )
            {
                act( "$N tells you 'I have taught you all I can of that."
                     "  The rest you take from whoever tries to take your"
                     " weapon.'", ch, NULL, gm, TO_CHAR );
                return;
            }

            snprintf(buf, sizeof(buf), "You are already learned at %s.\n\r",
		skill_table[sn].name );
            send_to_char( buf, ch );
            return;
        }
        else
        {
            /* At least a point a session: a low intelligence against a
               hard skill divided down to nothing, and PRACTICE MAX then
               spent every session the character had for no gain. */
            int gain = sn == gsn_heros_grip
                ? HEROS_GRIP_PRACTICE_GAIN
                : UMAX( 1, int_app[get_curr_stat(ch,STAT_INT)].learn /
                           UMAX( 1, class_skill_rating( ch, sn ) ) );

            while ( done < count && ch->practice > 0
                 && ch->pcdata->learned[sn] < adept )
            {
                ch->practice--;
                done++;
                ch->pcdata->learned[sn] = (int16_t)(
                    ch->pcdata->learned[sn] + gain );
                if ( ch->pcdata->learned[sn] > adept )
                    ch->pcdata->learned[sn] = (int16_t)adept;
            }

            if ( ch->pcdata->learned[sn] < adept )
            {
                if ( done == 1 )
                    act( "You practice $T.",
                        ch, NULL, skill_table[sn].name, TO_CHAR );
                else
                {
                    snprintf( buf, sizeof(buf),
                        "You practice %s %d times, to %d%%.\n\r",
                        skill_table[sn].name, done, ch->pcdata->learned[sn] );
                    send_to_char( buf, ch );
                }
			 act( "$n practices $T.",
                    ch, NULL, skill_table[sn].name, TO_ROOM );
            }
            else
            {
		act( "You are now learned at $T.",
                    ch, NULL, skill_table[sn].name, TO_CHAR );
                act( "$n is now learned at $T.",
                    ch, NULL, skill_table[sn].name, TO_ROOM );
            }
            if ( done < count && count != 1000 && ch->practice <= 0 )
                send_to_char( "You have no practice sessions left.\n\r", ch );
            return;
        }
    }
    return;
}


/*
 * 'Wimpy' originally by Dionysos.
 */
/* WIMPY AFK <flee|recall|off>: what to do when attacked while AFK. */
static void wimpy_afk( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    static const char *const said[] = { "nothing", "flee", "recall" };

    if ( IS_NPC(ch) || ch->pcdata == NULL )
    {
        send_to_char( "Only players can set that.\n\r", ch );
        return;
    }
    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Attacked while AFK, you %s.\n\r"
                  "WIMPY AFK FLEE, WIMPY AFK RECALL or WIMPY AFK OFF changes it.\n\r",
                  ch->pcdata->afk_escape == 0 ? "do nothing"
                  : said[ch->pcdata->afk_escape] );
        send_to_char( buf, ch );
        return;
    }
    if ( !str_prefix( arg, "flee" ) )
    {
        ch->pcdata->afk_escape = AFK_ESCAPE_FLEE;
        send_to_char( "If anything attacks you while you are AFK, you will flee at once.\n\r", ch );
    }
    else if ( !str_prefix( arg, "recall" ) )
    {
        ch->pcdata->afk_escape = AFK_ESCAPE_RECALL;
        send_to_char( "If anything attacks you while you are AFK, you will recall at once\n\r"
                      "(from a fight that costs what RECALL costs).\n\r", ch );
    }
    else if ( !str_cmp( arg, "off" ) || !str_cmp( arg, "none" ) )
    {
        ch->pcdata->afk_escape = 0;
        send_to_char( "Attacked while AFK, you will do nothing.\n\r", ch );
    }
    else
    {
        send_to_char( "Syntax: wimpy afk <flee|recall|off>\n\r", ch );
        return;
    }
    save_char_obj( ch );
}

void do_wimpy( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    int wimpy;

    argument = one_argument( argument, arg );
    if ( !str_cmp( arg, "afk" ) )
    {
        wimpy_afk( ch, argument );
        return;
    }

    if ( arg[0] == '\0' )
	wimpy = ch->max_hit / 5;
    else if ( !parse_int( arg, INT_MIN, INT_MAX, &wimpy ) )
    {
	send_to_char( "Wimpy is a number of hit points: 'wimpy 50'.\n\r", ch );
	return;
    }

    if ( wimpy < 0 )
    {
	send_to_char( "Your courage exceeds your wisdom.\n\r", ch );
	return;
    }

    if ( wimpy > ch->max_hit/2 )
    {
	send_to_char( "Such cowardice ill becomes you.\n\r", ch );
	return;
    }

    ch->wimpy   = wimpy;
    feature_used( ch, FEAT_WIMPY );
    snprintf(buf, sizeof(buf), "Wimpy set to %d hit points.\n\r", wimpy );
    send_to_char( buf, ch );
    return;
}


void do_password( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char pwdnew[PASSWORD_HASH_MAX];

    if ( IS_NPC(ch) )
	return;

    argument = one_argument_case( argument, arg1 );
    one_argument_case( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
	send_to_char( "Syntax: password <old> <new>.\n\r", ch );
	return;
    }

    if ( !password_matches( arg1, ch->pcdata->pwd ) )
    {
	WAIT_STATE( ch, 40 );
	send_to_char( "Wrong password.  Wait 10 seconds.\n\r", ch );
	return;
    }

    if ( strlen(arg2) < 5 )
    {
	send_to_char(
	    "New password must be at least five characters long.\n\r", ch );
	return;
    }

    /*
     * SHA-512, every character counting (password.c); never a tilde,
     * which would end the string in the player file.
     */
    if ( !password_hash( arg2, ch->name, pwdnew, sizeof(pwdnew) ) )
    {
	send_to_char( "New password not acceptable, try again.\n\r", ch );
	return;
    }

    free_string( ch->pcdata->pwd );
    ch->pcdata->pwd = str_dup( pwdnew );
    save_char_obj( ch );
    send_to_char( "Ok.\n\r", ch );
    return;
}


/* Haiku added for joining guilds and castles */
/* command should be interpreted by a special procedure  for guilds */
void do_join( CHAR_DATA *ch, char *arg )
{
    if (!IS_NPC(ch) && IS_SET(ch->act, PLR_CASTLEHEAD) &&
	IS_SET(ch->in_room->room_flags, ROOM_CASTLE_JOIN) )
    {
	CHAR_DATA *victim;

	if (arg[0] == '\0')
	{
	    send_to_char("Who do you wish to join to your castle?\n\r",ch);
	    return;
	}

	if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	{
	    send_to_char("Can't seem to find that person here.\n\r", ch);
	    return;
	}

	if ( IS_NPC(victim) )
	{
	    send_to_char("Mobs can't be castle members.\n\r", ch);
	    return;
	}

	if ( victim->pcdata->castle != 0 )
	{
	    send_to_char("They are already a member of a castle!\n\r", ch);
	    return;
	}

	if ( victim->level < 30 )
	{
	    send_to_char("You can only join members who's level is 30 or greater.\n\r", ch);
	    return;
	}

        if ( victim->pcdata->pk_state != 1)
        {
            send_to_char("You can only have pkillers in your castle.\n\r", ch);
            return;
        }

	victim->pcdata->castle = ch->pcdata->castle;
	act("$N is now a member of your castle.", ch, NULL, victim, TO_CHAR);
	act("You are now a member of $n's castle.",ch,NULL, victim, TO_VICT);
	act("$N is now a member of $n's castle.", ch, NULL, victim, TO_NOTVICT);
        save_char_obj(victim);
	return;
    }

    send_to_char("There is nothing here to join.\n\r", ch);
}

void do_scan( CHAR_DATA *ch, char *argument )
{

    UNUSED_PARAM(argument);

    ROOM_INDEX_DATA *was_in_room, *scan_room;
    CHAR_DATA *rch;
    CHAR_DATA *list;
    bool found = false;
    int door, loop = 0;

    if ( ch->position < POS_SLEEPING )
    {
	send_to_char( "You're down for the count!\n\r", ch );
	return;
    }

    if ( ch->position == POS_SLEEPING )
    {
	send_to_char( "You can't scan, you're sleeping!\n\r", ch );
	return;
    }

    if ( !check_blind( ch ) )
	return;

    if ( !IS_NPC(ch)
    &&   !IS_SET(ch->act, PLR_HOLYLIGHT)
    &&   !triforce_sight( ch )
    &&   room_is_dark( ch->in_room ) && !IS_AFFECTED(ch,AFF_INFRARED))
    {
	send_to_char( "It's really dark here. You can't see much.\n\r", ch );
	show_char_to_char( ch->in_room->people, ch );
	return;
    }

    scan = true;
    was_in_room = ch->in_room;
    scan_room = ch->in_room;

	for ( door = 0; door <= 9; door++ )
	{
	  EXIT_DATA *pexit;
	  int counter = 0;

	  if(IS_IMMORTAL(ch) )
	    loop = 3;
	  else if(IS_HERO(ch) )
	    loop = 2;
	  else
	    loop = 1;

	  while( loop != 0)
	  {
	    counter += 1;
	    loop -= 1;

	    if ( ( pexit = scan_room->exit[door] ) != NULL
	    &&  !IS_SET(pexit->exit_info, EX_CLOSED)
	    &&   pexit->u1.to_room != NULL
	    &&   pexit->u1.to_room != was_in_room )
	    {
		ch->in_room = pexit->u1.to_room;
		scan_room = ch->in_room;
		list = ch->in_room->people;

		for ( rch = list; rch != NULL; rch = rch->next_in_room )
		{
		    if ( rch == ch )
			 continue;

		    if ( wizinvis_hides( rch, ch ) )
			   continue;

		    /* The black market dealer and the treasure goblin are
		       seen one room out and no further: a hero's or an
		       immortal's longer scan does not reach them (staff find
		       them with BLACKMARKET and GOBLIN). */
		    if ( is_unfindable_mob( rch ) && counter > 1 )
			continue;

		    if ( can_see( ch, rch ) )
		    {
			switch ( door )
			{
			 case 0:
			   found = true;
			   show_char_to_char_0( rch, ch );
			   if ( ch->in_room->people != NULL )
			   {
			     if( counter == 1 )
				send_to_char ("          -to the North.\n\r", ch );
			     else if( counter == 2)
				send_to_char ("          -to the far North.\n\r",ch);
			     else
				send_to_char ("          -way out North.\n\r",ch);
			   }
			   break;
			 case 1:
			   found = true;
			   show_char_to_char_0( rch, ch );
			   if ( ch->in_room->people != NULL )
			   {
			      if( counter == 1 )
				send_to_char ("          -to the East.\n\r", ch );
			      else if( counter == 2 )
				send_to_char ("          -to the far East.\n\r",ch);
			      else
				send_to_char ("          -way out East.\n\r",ch);
			   }
			   break;
			 case 2:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			      if( counter == 1 )
				send_to_char ("          -to the South.\n\r", ch );
			      else if( counter == 2)
				send_to_char ("          -to the far South.\n\r",ch);
			      else
				send_to_char ("          -way out South.\n\r",ch);
			   }
			   break;
			 case 3:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			      if( counter == 1)
				send_to_char ("          -to the West.\n\r", ch );
			      else if(counter == 2)
				send_to_char ("          -to the far West.\n\r",ch);
			      else
				send_to_char ("          -way out West.\n\r",ch);
			   }
			   break;
			 case 4:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			     if( counter == 1)
				send_to_char ("          -right above you.\n\r", ch );
			     else if(counter == 2)
				send_to_char ("          -far above you.\n\r",ch);
			     else
				send_to_char ("          -very far above you.\n\r",ch);
			   }
			   break;
			 case 5:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			     if(counter == 1)
				send_to_char ("          -right below you.\n\r", ch );
			     else if( counter == 2)
				send_to_char ("          -far below you.\n\r",ch);
			     else
				send_to_char ("          -very far below you.\n\r",ch);
			   }
			   break;
			 case 6:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			     if( counter == 1)
				send_to_char ("          -to the Northeast.\n\r", ch );
			     else if ( counter == 2)
				send_to_char ("          -to the far Northeast.\n\r",ch);
			     else
				send_to_char ("          -way off to the Northeast.\n\r",ch);
			   }
			   break;
			 case 7:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			      if(counter == 1)
				send_to_char ("          -to the Northwest.\n\r", ch );
			      else if (counter == 2)
				send_to_char ("          -to the far Northwest.\n\r",ch);
			      else
				send_to_char ("          -way off to the Northwest.\n\r",ch);
			   }
			   break;
			 case 8:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			      if( counter == 1)
				send_to_char ("          -to the Southeast.\n\r", ch );
			      else if( counter == 2)
				send_to_char ("          -to the far Southeast.\n\r",ch);
			      else
				send_to_char ("          -way off to the Southeast.\n\r",ch);
			   }
			   break;
			 case 9:
			   found = true;
			   show_char_to_char_0( rch,   ch );
			   if ( ch->in_room->people != NULL )
			   {
			      if( counter == 1 )
				send_to_char ("          -to the Southwest.\n\r", ch );
			      else if(counter == 2)
				send_to_char ("          -to the far Southwest.\n\r",ch);
			      else
				send_to_char ("          -way off to the Southwest.\n\r",ch);
			   }
			   break;
			}
		    }
		    else
		      loop = 0;
		}
	    }
	  }
	  scan_room = was_in_room;

	}
    ch->in_room = was_in_room;
    scan = false;

    if(!found)
      send_to_char("You don't see anything near you.\n\r",ch);

    return;
}


/*
 * Show numbered list of key_type & key_word items in the pit to a character
 * Can coalesce duplicated items.
 *
 * modified from show_list_to_char();
 */
void show_pit_list_to_char( OBJ_DATA *list, CHAR_DATA *ch, char *key_type, char *key_word, bool fShort, bool fShowNothing )
{
    char buf[MAX_STRING_LENGTH];
    char **prgpstrShow;
    int *prgnShow;
    char *prgUsable;
    char *pstrShow;
    OBJ_DATA *obj;
    int nShow;
    int iShow;
    int count;
    size_t count_size;
    int Adjusted_Index = 1;
    bool fCombine;

    if ( ch->desc == NULL )
	return;

    /*
     * Alloc space for output lines.
     */
    count = 0;
    for ( obj = list; obj != NULL; obj = obj->next_content )
	count++;
    count_size  = (size_t) count;
    prgpstrShow	= alloc_mem( (int)(count_size * sizeof(char *)) );
    prgnShow    = alloc_mem( (int)(count_size * sizeof(int)    ) );
    prgUsable   = alloc_mem( (int)(count_size * sizeof(char)   ) );
    nShow	= 0;


    /*
     * Format the list of objects.
     */
    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE && can_see_obj( ch, obj ) &&
             we_want_this_obj( obj, key_type, key_word ) )
	{
	    pstrShow = format_obj_to_char( obj, ch, fShort );
	    fCombine = false;

	    if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
	    {
		/*
		 * Look for duplicates, case sensitive.
		 * Matches tend to be near end so run loop backwords.
		 */
		for ( iShow = nShow - 1; iShow >= 0; iShow-- )
		{
		    if ( !strcmp( prgpstrShow[iShow], pstrShow ) )
		    {
                        if (obj->level > ch->level)
			    prgUsable[iShow] = '*';
			prgnShow[iShow]++;
			fCombine = true;
			break;
		    }
		}
	    }

	    /*
	     * Couldn't combine, or didn't want to.
	     */
	    if ( !fCombine )
	    {
		prgpstrShow [nShow] = str_dup( pstrShow );
		prgnShow    [nShow] = 1;
                if (obj->level <= ch->level)
		    prgUsable[nShow] = ' ';
                else
                    prgUsable[nShow] = '*';

		nShow++;
	    }
	}
    }

    /*
     * Output the formatted list.
     */
    for ( iShow = 0; iShow < nShow; iShow++ )
    {
	if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
	{
	    if ( prgnShow[iShow] != 1 )
	    {
		snprintf(buf, sizeof(buf), "[%3d] (%2d) ", Adjusted_Index, prgnShow[iShow] );
		send_to_char( buf, ch );
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "[%3d]      ", Adjusted_Index);
		send_to_char( buf, ch );
	    }
            Adjusted_Index += prgnShow[iShow];
	}
	send_to_char( prgpstrShow[iShow], ch );
	snprintf(buf, sizeof(buf), " %c", prgUsable[iShow]);
	send_to_char( buf, ch );
	send_to_char( "\n\r", ch );
	free_string( prgpstrShow[iShow] );
    }

    if ( fShowNothing && nShow == 0 )
    {
	if ( IS_NPC(ch) || IS_SET(ch->comm, COMM_COMBINE) )
	    send_to_char( "     ", ch );

	if (key_type[0]=='\0')
        {
	    send_to_char( "Nothing.\n\r", ch );
        }
	else
        {
            snprintf(buf, sizeof(buf), "Nothing matched itemtype/keyword: %s %s\n\r",
                          key_type, key_word);
	    send_to_char( buf, ch );
        }

    }

    /*
     * Clean up.
     */
    free_mem( prgpstrShow, (int)(count_size * sizeof(char *)) );
    free_mem( prgnShow,    (int)(count_size * sizeof(int)    ) );
    free_mem( prgUsable,   (int)(count_size * sizeof(char)   ) );

    return;
}


/*
 * find out if obj satisfies key_type and key_word.
 */
bool we_want_this_obj ( OBJ_DATA *obj, char *key_type, char *key_word)
{
    bool list_all;

    if (obj==NULL) return false;

    list_all = (!str_cmp(key_type,"all")) || (key_type[0]=='\0');

    if (!list_all)
    {
        /* if type is not weapon/armor/magic/misc,
           set key_word=key_type and treat key_type='all'  */
        if ( str_cmp(key_type,"weapon") && str_cmp(key_type,"armor") &&
	     str_cmp(key_type,"magic") && str_cmp(key_type,"misc") )
        {
            key_word = key_type;
            list_all = true;
	}
    }


    switch (obj->item_type)
    {
        case ITEM_WEAPON:
            if ( list_all || (!str_cmp(key_type,"weapon")) )
            {
                if (key_word[0]=='\0')
                    return true;
                else
                    return is_name(key_word,obj->name);
            }
            break;

	case ITEM_ARMOR:
            if ( list_all || (!str_cmp(key_type,"armor")) )
            {
                if (key_word[0]=='\0')
		    return true;
                else
                    return is_name(key_word,obj->name);
            }
            break;

        case ITEM_WAND:
        case ITEM_STAFF:
        case ITEM_SCROLL:
	case ITEM_POTION:
            if ( list_all || (!str_cmp(key_type,"magic")) )
            {
                if (key_word[0]=='\0')
                    return true;
                else
		    return is_name(key_word,obj->name);
	    }
            break;

        default:
	    if ( list_all || (!str_cmp(key_type,"misc")) )
            {
                if (key_word[0]=='\0')
                    return true;
                else
                    return is_name(key_word,obj->name);
            }
    }

    return false;
}

/* Null functions for use with certain specs */

/* Freddy Krugar, the training guru in the Chamber of Training
   (MOB_VNUM_TRAINING_GURU, merc.h). */
#define EXCHANGE_EXP_COST       5000

void do_exchange( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *guru;
    int practices;

    if ( IS_NPC( ch ) || ch->pcdata == NULL )
        return;

    if ( !IS_HERO( ch ) )
    {
        send_to_char( "Only heroes may trade experience for practice.\n\r", ch );
        return;
    }

    for ( guru = ch->in_room->people; guru != NULL; guru = guru->next_in_room )
    {
        if ( IS_NPC( guru ) && guru->pIndexData != NULL
          && guru->pIndexData->vnum == MOB_VNUM_TRAINING_GURU
          && can_see( ch, guru ) )
            break;
    }

    if ( guru == NULL )
    {
        send_to_char( "The guru in the Chamber of Training does this, "
                      "not you.\n\r", ch );
        return;
    }

    /* Against the experience held above the current level, so this cannot
       drop anyone back down one. */
    if ( ch->exp - exp_per_level( ch, ch->pcdata->points ) * ch->level
         < EXCHANGE_EXP_COST )
    {
        act( "$N tells you 'Come back with 5000 experience to spare.'",
             ch, NULL, guru, TO_CHAR );
        return;
    }

    ch->exp   -= EXCHANGE_EXP_COST;
    playlog_exp_as( "exchange" );
    playlog_exp( ch, -EXCHANGE_EXP_COST, false );
    practices  = number_range( 5, 7 );
    ch->practice = (int16_t)( ch->practice + practices );

    snprintf( buf, sizeof(buf),
              "You trade 5000 experience for %d practice%s.\n\r",
              practices, practices == 1 ? "" : "s" );
    send_to_char( buf, ch );

    act( "$N drags his claws across the slate and nods at $n.",
         ch, NULL, guru, TO_ROOM );

    return;
}

void do_heroquest( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(argument);

    return;
}

void do_retrieved( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(argument);

    return;
}

void do_endquest( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(argument);

    return;
}

void do_listclue( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(argument);

    return;
}

/* This is the old danger sense skill.  It was recoded on 12/27/97 by Ricochet
   and is now found in the hunt.c file */

/*
*/


void do_listen( CHAR_DATA *ch, char *argument )
{
   ROOM_INDEX_DATA *in_room, *to_room = NULL;
   EXIT_DATA *pexit;
   char arg[MAX_INPUT_LENGTH];
   int chance, door;

   argument = one_argument( argument, arg );

   if(IS_NPC(ch) )
      return;

   if( (chance = ch->pcdata->learned[gsn_listen_at_door] ) < 1)
   {
     send_to_char("Huh?\n\r",ch);
     return;
   }

   if(arg[0] == '\0')
   {
     send_to_char("You have to specify a direction.\n\r",ch);
     return;
   }

    /* Any start of a direction's name (door_direction_word). */
    door = door_direction_word( arg );
    if ( door < 0 )
    {
     send_to_char("That's not a valid direction.\n\r",ch);
     return;
    }

    in_room = ch->in_room;
    if ( ( pexit   = in_room->exit[door] ) != NULL
    &&   ( to_room = pexit->u1.to_room   ) != NULL
    &&   !IS_SET(pexit->exit_info, EX_SECRET)
    &&   IS_SET(pexit->exit_info, EX_CLOSED) )
    {
      /* The roll comes first, whoever is beyond the door, and a miss says
	 it was one. It used to be rolled only with somebody there, and a
	 miss read "You don't hear anything out of the ordinary." -- the
	 words of an empty room -- so a listener at a low skill was told,
	 falsely, that nothing waited behind the door (review, 2026-11-12).
	 Rolled every time, a miss gives nothing away either. */
      CHAR_DATA *rch;
      bool heard = false;

      /* Wizinvis staff leave no trace, not even a footstep. */
      for ( rch = to_room->people; rch != NULL; rch = rch->next_in_room )
	if ( !wizinvis_hides( rch, ch ) )
	{
	  heard = true;
	  break;
	}

      if( !skill_roll_landed( ch, number_percent () < chance ) )
	send_to_char("You press your ear to the door, but cannot make out "
		     "anything over the thump of your own heart.\n\r",ch);
      else if( heard )
	send_to_char("You hear someone, or something, moving around on the other side.\n\r",ch);
      else
	send_to_char("You listen carefully, and hear nothing on the other side.\n\r",ch);
    }
    else
      send_to_char("There's nothing there to listen to.\n\r",ch);

    return;
}


/* Pkill command recoded on 11/12/97 to require a password - Ricochet*/

void do_pkill( CHAR_DATA *ch, char *argument)
{
   char arg1[MAX_INPUT_LENGTH];
   char buf[MAX_STRING_LENGTH];

   if (IS_NPC(ch))
        return;

    one_argument_case( argument, arg1 );

    if ( arg1[0] == '\0' )
    {
        send_to_char( "Syntax: pkill <password>\n\r", ch);
        send_to_char("WARNING: This command is irreversable.\n\r",ch);
        send_to_char("Please make sure you have read the helps about pkilling\n\r",ch);
        send_to_char("on this mud before you make your final decision.\n\r",ch);
        send_to_char( "THIS COMMAND IS PERMANENT!!!\n\r", ch);
        return;
    }

    if(ch->pcdata->pk_state == 1)
    {
        send_to_char("You are already a pkiller!\n\r",ch);
        return;
    }

    if(ch->level < 15)
    {
        send_to_char("You can only use this command after you have reached\n\r",ch);
        send_to_char("level 15. Please consult the help for further info.\n\r",ch);
        return;
    }

    if ( !password_matches( arg1, ch->pcdata->pwd ) )
    {
        WAIT_STATE( ch, 40 );
        send_to_char( "Wrong password.  Wait 10 seconds.\n\r", ch );
        return;
    }

    if ( password_matches( arg1, ch->pcdata->pwd ) )
    {
            send_to_char("You are now a PKILLER!\n\r",ch);
            snprintf(buf, sizeof(buf),"%s is now a Pkiller!",ch->name);
            wizinfo(buf,LEVEL_IMMORTAL);
            log_string(buf);
            ch->pcdata->pk_state = 1;
            return;
    }

  return;

}


/* On remort the body drops to level 3 and can no longer wear most of
   what it had. Rather than leave that gear sitting unwearable in the pack
   -- or, before the save-time level limit was removed, lose it outright --
   it is folded into a named pack and set in the character's stash, where
   it is safe and can be reclaimed at the altar. */
static OBJ_DATA *remort_gear_bag( CHAR_DATA *ch, int old_level )
{
    OBJ_INDEX_DATA *pObjIndex = get_obj_index( OBJ_VNUM_MIRROR_PACK );
    OBJ_DATA *bag;
    char buf[MAX_INPUT_LENGTH];

    if ( pObjIndex == NULL )
        return NULL;
    bag = create_object( pObjIndex, 0 );
    bag->timer = 0;   /* stash items must never tick down and be purged */

    snprintf( buf, sizeof(buf), "pack gear %s level%d", ch->name, old_level );
    free_string( bag->name );
    bag->name = str_dup( buf );
    snprintf( buf, sizeof(buf), "%s's level %d gear", ch->name, old_level );
    free_string( bag->short_descr );
    bag->short_descr = str_dup( buf );
    snprintf( buf, sizeof(buf),
              "%s's level %d gear has been set here.", ch->name, old_level );
    free_string( bag->description );
    bag->description = str_dup( buf );
    return bag;
}


void do_remort( CHAR_DATA *ch, char *arg)
{
   char arg1[MAX_INPUT_LENGTH];
   char arg2[MAX_INPUT_LENGTH];
   char arg3[MAX_INPUT_LENGTH];
   char arg4[MAX_INPUT_LENGTH];
   char get_class[MAX_INPUT_LENGTH];
   char *to_strip;
   char buf[MAX_STRING_LENGTH];
   char saveclass[MAX_INPUT_LENGTH];
   bool had_class[MAX_CLASS];
   OBJ_DATA *worn[MAX_WEAR];
   int requested_class = -2;
   int requested_guild = -2;
   int requested_race = -2;
   int kept_meld = 0;
   int kept_legacy[LEGACY_LIVES];
   int i;
   int iWear;
   int old_level = 0;

   if (IS_NPC(ch))
        return;

   if (IS_SET(ch->act, PLR_QUESTOR))
   {
     send_to_char(
         "Finish or abort your active automatic quest before remorting.\n\r",
         ch);
     return;
   }

   to_strip = one_argument_case(arg,arg1);
   to_strip = one_argument(to_strip,arg2);
   to_strip = one_argument(to_strip,arg3);
   to_strip = one_argument(to_strip,arg4);

   if ((to_strip[0] != '\0') || (arg1[0] == '\0') ||
       (strlen(arg2) < 2) || (strlen(arg3) < 2) || (strlen(arg4) < 2)) {
     send_to_char("Syntax: remort <password> <class> <guild> <race>\n\r", ch);
     send_to_char("In case you choose a class that does not have a guild,\n\r"
                  "you have to supply the guild by typing none.\n\r", ch);
     send_to_char("The class & guild you have to supply by a minimum of 2 characters\n\r",ch);
     send_to_char("Please make sure you have read the helps about remorting\n\r",ch);
     return;
   }
   if ( !password_matches( arg1, ch->pcdata->pwd ) ) {
     WAIT_STATE( ch, 40 );
     send_to_char( "Wrong password.  Wait 10 seconds.\n\r", ch );
     return;
   }

   for (i=0;arg2[i] != '\0';i++) arg2[i] = LOWER(arg2[i]);
   for (i=0;arg3[i] != '\0';i++) arg3[i] = LOWER(arg3[i]);
   for (i=0;arg4[i] != '\0';i++) arg4[i] = LOWER(arg4[i]);

   for (i=0;i<MAX_CLASS;i++) {
     if (!str_prefix(arg2,class_table[i].name)) {
        requested_class = i;
        break;
     }
   }
   if (requested_class == -2) {
     send_to_char("The class you have supplied was not valid.\n",ch);
     return;
   }
   if ((requested_class == CLASS_MONK) ||
       (requested_class == CLASS_NECRO)) {
     if (str_cmp(arg3,"none")) {
       send_to_char("The class you have selected does not allow a guild.\n\r",ch);
       return;
     }
   }
   for (i=0;i<MAX_CLASS;i++) {
     if (!str_prefix(arg3,class_table[i].name)) {
        requested_guild = i;
        break;
     }
   }
   if ((requested_guild == -2) && (!str_prefix(arg3,"none")))
      requested_guild = -1;

   if (requested_guild == -2) {
     send_to_char("The guild you have supplied was not valid.\n\r",ch);
     return;
   }
   if ((requested_guild >= 0) &&
       (requested_guild != GUILD_MAGE) &&
       (requested_guild != GUILD_CLERIC) &&
       (requested_guild != GUILD_THIEF) &&
       (requested_guild != GUILD_WARRIOR)) {
       send_to_char("The guild selected is not valid.\n\r",ch);
       return;
   }

   requested_race = race_lookup(arg4);
   if (requested_race <= 0 || !race_table[requested_race].pc_race)
   {
     send_to_char("The race you selected was not a valid race.\n\r",ch);
     return;
   }

   {
     const char *refusal = class_race_refusal( requested_class, requested_race );

     if ( refusal != NULL )
     {
       send_to_char( refusal, ch );
       send_to_char( "\n\r", ch );
       return;
     }
   }


   /* Only at the cap. Past it -- staff advanced them beyond their
      remorts -- is past the point the game would let them level to, and
      the owner's rule (2026-10-04) is that remort does not work there.
      They used to be told to "advance till" a level below their own. */
   if (ch->level > LEVEL_HERO3 + ch->pcdata->num_remorts) {
     send_to_char("You are past the level a remort is taken at, so you cannot remort.\n\r",ch);
     return;
   }
   if (ch->level < LEVEL_HERO3 + ch->pcdata->num_remorts) {
     send_to_char("You are not yet ready to remort.\n\r",ch);
     snprintf(buf, sizeof(buf),"You need to advance till level %d.\n\r",
             LEVEL_HERO3 + ch->pcdata->num_remorts);
     send_to_char(buf,ch);
     return;
   }
   if (ch->pcdata->num_remorts >= 5 || ch->level >= LEVEL_IMMORTAL) {
     send_to_char("You are not allowed to remort anymore.\n\r",ch);
     return;
   }
   /* A remort ends in the Temple, so it must not be a way out of jail:
      the sentence refuses it wherever they stand, before anything of
      the remort is done (jail.c). */
   if (is_jailed(ch)) {
     send_to_char("Not while you are serving a jail sentence.\n\r",ch);
     return;
   }
   if (ch->in_room != NULL && IS_SET(ch->in_room->room_flags, ROOM_JAIL)) {
     send_to_char("Not from a cell. Serve your time first.\n\r",ch);
     return;
   }
   /*
    * Which classes this character has already lived as.
    *
    * The point of the rule is that levelling a new life is a different
    * game from the last, and the class is what decides that: its skills,
    * its gains, what it can wear and swing. So the class is the whole of
    * the restriction, and the guild is free -- pick any of them, or none,
    * as often as you like.
    *
    * It used to bar guilds too, out of one flat pool of numbers shared
    * with the classes. A guild is stored as its matching class index, so
    * the pool conflated the two and having been in the mage guild barred
    * you from ever living as a mage. Each non-monk life also burned two
    * of only six values, so a player who spent them badly arrived at
    * their fourth remort with nothing left to choose, was shown an empty
    * list, and could never remort again -- the fifth remort, and level 59
    * with it, out of reach for good.
    *
    * The saved history is unchanged on disk and is read back the way it
    * was written: one life at a time, "<class>" alone for a monk or a
    * necro, who have no guild, and "<class> <guild>" for everybody else.
    * Read it any other way and the pairs misalign.
    */
   for (i = 0; i < MAX_CLASS; i++)
      had_class[i] = false;

   snprintf(saveclass, sizeof(saveclass),"%d ",ch->class);
   if ((ch->class != CLASS_MONK) && (ch->class != CLASS_NECRO)) {
     {
       size_t len = strlen(saveclass);
       snprintf(saveclass+len, sizeof(saveclass)-len," %d ",ch->pcdata->guild);
     }
   }
   if (ch->pcdata->num_remorts > 0)
   {
     char saveclass_copy[MAX_INPUT_LENGTH];

     toc_strlcpy(saveclass_copy, saveclass, sizeof(saveclass_copy));
     snprintf(saveclass,sizeof(saveclass),"%s %s",ch->pcdata->list_remorts,saveclass_copy);

     to_strip = str_dup(ch->pcdata->list_remorts);
     {
       char *to_strip_base = to_strip;

       while (to_strip[0] != '\0')
       {
         int past_class;

         to_strip = one_argument(to_strip,get_class);
         /* A token that is not a number names no class, as one out of
            range never did. */
         if (!parse_int(get_class, INT_MIN, INT_MAX, &past_class))
            past_class = -1;
         if (past_class >= 0 && past_class < MAX_CLASS)
            had_class[past_class] = true;

         /* A monk or a necro wrote no guild after their class. */
         if (past_class == CLASS_MONK || past_class == CLASS_NECRO)
            continue;

         /* Step over the guild token; it restricts nothing. */
         if (to_strip[0] == '\0')
            break;
         to_strip = one_argument(to_strip,get_class);
       }
       free_string(to_strip_base);
     }
   }

   /* The life being left behind counts as well. */
   if (ch->class >= 0 && ch->class < MAX_CLASS)
      had_class[ch->class] = true;

   if (ch->pcdata->num_remorts < REMORTS_FOR_FREE_CHOICE
   &&  had_class[requested_class])
   {
      int j;
      int offered = 0;

      snprintf(buf, sizeof(buf),
        "You have already lived as a %s.  Every life before the last must be"
        " a new one.\n\r", class_table[requested_class].name);
      send_to_char(buf, ch);

      send_to_char("\n\rClasses still open to you:\n\r", ch);
      for (j = 0; j < MAX_CLASS; j++)
      {
        if (had_class[j])
          continue;
        offered++;
        if (j == CLASS_MONK || j == CLASS_NECRO)
          snprintf(buf, sizeof(buf), "  %-10s (guild must be 'none')\n\r",
                   class_table[j].name);
        else
          snprintf(buf, sizeof(buf), "  %s\n\r", class_table[j].name);
        send_to_char(buf, ch);
      }
      if (offered == 0)
        send_to_char("  (none -- tell an immortal, this should not"
                     " happen)\n\r", ch);

      send_to_char("\n\rAny guild is open to you: mage, cleric, thief,"
                   " warrior, or none.\n\r", ch);
      return;
   }
   /* HEHE, FINALLY A VALID CHOICE -- and the life being given up is
      kept on the disk first, or there is no remort. */
   if ( !player_milestone_required( ch, ch, "remort" ) )
      return;
   /* A level 3 character does not keep the undead a level 56 raised, */
   dismiss_undead_servants( ch );
   /* nor anything else they charmed: a level 50 under charm person would
      fight for the new life until the charm ran out. A pet or a mount is
      property and stays. */
   {
      LIST_ITERATOR iter;
      CHAR_DATA *fch;

      FOR_EACH_CHARACTER( iter, fch )
      {
         if ( !IS_NPC(fch) || fch->master != ch || fch == ch->pet
           || !IS_AFFECTED(fch, AFF_CHARM) )
            continue;
         if ( fch->in_room != NULL )
            act( "$n shakes off the charm and wanders away.", fch, NULL,
                 NULL, TO_ROOM );
         stop_follower( fch );
         extract_char( fch, true );
      }
   }
   watch_log( ch, "remort %d: level %d %s/%s/%s -> %s/%s/%s",
       ch->pcdata->num_remorts + 1, ch->level,
       class_table[ch->class].name, pc_race_table[ch->race].name,
       /* GUILD_NONE is 11, past the end of class_table. */
       ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS
           ? class_table[ch->pcdata->guild].name : "none",
       class_table[requested_class].name, pc_race_table[requested_race].name,
       requested_guild >= 0 ? class_table[requested_guild].name : "none" );


   send_to_char( "   ** You have remorted to level 3. **\n\r", ch );
   snprintf(buf, sizeof(buf), "%s has remorted!", ch->name);
   send_info(buf);
   wizinfo(buf,LEVEL_IMMORTAL);
   /* The backup tars the player files; what this character has done
      since the last autosave belongs in it. */
   save_char_obj(ch);
   do_backup();

   /* Items are KEPT, worn ones included -- but everything below rewrites
      armour, maxima and flags for a bare level-3 body, and worn gear had
      already added itself to all three when it went on. Writing over the
      top of that loses the contribution, and the player's next REMOVE then
      subtracts a bonus that is no longer there: five armour classes and
      whatever hit points the gear carried disappeared for good on every
      remort. unequip_char is the only thing that knows how to unwind it,
      so take it all off here and put it back at the end. */
   for (iWear = 0; iWear < MAX_WEAR; iWear++)
   {
      worn[iWear] = get_eq_char(ch, iWear);
      if (worn[iWear] != NULL)
         unequip_char(ch, worn[iWear]);
   }

   /* Spells the same way, and for the same reason. affect_remove takes
      an APPLY_HIT/MANA/MOVE bonus back off the maxima, so stripping
      empower or titanic *after* the maxima were reset to the new life's
      200 subtracted thousands from them: a level 3 at -5515 hit points,
      reported by Alaric. Off first, then the reset writes over a body
      that carries nothing. */
   while (ch->affected) affect_remove(ch,ch->affected );

   /* LEGACY (legacy.c): what this life had of each of its class's own
      abilities, written down for the pick it now gives, and what the
      kept picks are at, to hand back after the wipe below. Before the
      class, the remort count and the skills change. The immortal kit's
      skills go back to what they were first (abilities.c) before that,
      or the life's record and the kept picks were the kit's 100s
      (review, Dec 4, 2026). */
   full_kit_revoke( ch );
   legacy_remort_before( ch, kept_legacy );

   old_level    = ch->level;   /* the life being left behind, for the bag name */
   ch->level    = 3;
   ch->pcdata->points = sh_int_clamp( ch->pcdata->points + 2500 );
   /* Every stat but luck starts the new life at 13; luck is the
      character's, not the life's, and is kept (2026-12-03). */
   for (i=0;i<MAX_STATS;i++)
      if ( i != STAT_LCK )
         ch->perm_stat[i] = 13;
   ch->pcdata->num_remorts += 1;
   free_string(ch->pcdata->list_remorts);
   ch->pcdata->list_remorts = str_dup(saveclass);
    ch->pcdata->perm_hit  = 200 * UMAX(1,ch->pcdata->num_remorts);
    ch->pcdata->perm_mana = 200 * UMAX(1,ch->pcdata->num_remorts);
    ch->pcdata->perm_move = 200 * UMAX(1,ch->pcdata->num_remorts);
   ch->pcdata->psionic = 0;
   ch->pcdata->psi_notice = 0;
   ch->pcdata->pk_state = 0;
   if (ch->pcdata->num_remorts >= 1)
   {
     ch->pcdata->condition[COND_THIRST] = -1;
     ch->pcdata->condition[COND_FULL] = -1;
   }
   ch->pcdata->last_level = 0;
   ch->max_hit  = ch->pcdata->perm_hit;
   ch->max_mana = ch->pcdata->perm_mana;
   ch->max_move = ch->pcdata->perm_move;
   pool_carry_clear( ch );     /* every bonus came off above */
    /* The new life's starting practices and trains go on top of whatever
       was left unspent, which used to be thrown away (owner, 2026-10-04).
       Saturated at the field's own maximum, as quest boons and training
       food are: the cap was 30,000, so a balance above it was cut
       (31,000 practices came back as 30,000 -- remort report,
       2026-10-21). */
    ch->practice = (int16_t)URANGE(0, (long)ch->practice
                   + 15 + 2 * UMAX(1,ch->pcdata->num_remorts), SHRT_MAX);
    ch->train    = (int16_t)URANGE(0, (long)ch->train
                   + 8 + 2 * UMAX(1,ch->pcdata->num_remorts), SHRT_MAX);
   ch->hit      = ch->max_hit;
   ch->mana     = ch->max_mana;
   ch->move     = ch->max_move;
   /* do_wimpy's own cap. A level 54's wimpy of 800 against a new life's
      200 hit points fled from every blow that landed. */
   if ( ch->wimpy > ch->max_hit / 2 )
      ch->wimpy = ch->max_hit / 5;
    ch->class    = (int16_t)requested_class;
    ch->race     = (int16_t)requested_race;
   if (ch->class == CLASS_MONK)
     ch->pcdata->guild = GUILD_MONK;
   else
     if (ch->class == CLASS_NECRO)
       ch->pcdata->guild = GUILD_NECRO;
     else
       if (requested_guild >= 0)
            ch->pcdata->guild = (int16_t)requested_guild;
       else
           ch->pcdata->guild = GUILD_NONE;
   ch->size = pc_race_table[ch->race].size;
   /* After the class, race and guild swap: exp_per_level reads all three. */
   ch->exp      = 3 * exp_per_level(ch,ch->pcdata->points);

   ch->affected = NULL;
   ch->imm_flags = 0;
   ch->res_flags = 0;
   ch->vuln_flags = 0;
   ch->affected_by = 0;
   ch->affected_by2 = 0;

   for (i = 0; i < 4; i++) ch->armor[i]= 100;
   if ( ch->pcdata->mounted )
   {
      /* Clearing only the rider's half left the steed flagged as ridden,
         and a mob in that state is hidden from the room forever. */
      if ( ch->pet != NULL )
         ch->pet->ridden = false;
      ch->pcdata->mounted = false;
   }
   REMOVE_BIT(ch->act, PLR_BOUGHT_PET);
   REMOVE_BIT(ch->act, PLR_WANTED);
   /* A title the player chose survives a remort as it survives a
      level-up; only the class title is reset for the new life. */
   if ( !ch->pcdata->title_custom )
   {
      snprintf(buf, sizeof(buf), "the %s", title_table[ch->class][1][(ch->sex == SEX_FEMALE? 1 : 0)]);
      set_title(ch, buf);
   }


   /* What the character had practised shadowmeld to. Every other skill
      goes, but this one is a remort gift, and taking a later remort must
      never be the thing that costs it. */
   /* The immortal kit's skills went back above (full_kit_revoke, before
      LEGACY), so a shadowmeld only the kit gave is not kept as the remort
      gift. */
   if ( gsn_shadowmeld > 0 )
      kept_meld = ch->pcdata->learned[gsn_shadowmeld];

   for (i=0;i<MAX_SKILL;i++) ch->pcdata->learned[i] = 0;
   skill_grants_forget( ch );   /* staff grants went with them */
   for (i=0;i<MAX_GROUP;i++) ch->pcdata->group_known[i] = 0;

   ch->pcdata->learned[gsn_recall] = 100;
   group_add(ch,"rom basics",false);
   group_add(ch,class_table[ch->class].base_group,false);
   group_add(ch,class_table[ch->class].default_group,true);

   for (i = 0; i < 5; i++)
   {
      if (pc_race_table[ch->race].skills[i] == NULL)
        break;
      group_add(ch,pc_race_table[ch->race].skills[i],false);
   }

    ch->affected_by = ch->affected_by | (int)race_table[ch->race].aff;
   ch->imm_flags   = ch->imm_flags | race_table[ch->race].imm;
   ch->res_flags   = ch->res_flags | race_table[ch->race].res;
   ch->vuln_flags  = ch->vuln_flags | race_table[ch->race].vuln;
   ch->form        = race_table[ch->race].form;
   ch->parts       = race_table[ch->race].parts;

   /* Skills were wiped above, so this grant is the whole of them. The
      guild group in particular was never given here, and the clerk who
      normally hands it over refuses anyone already in a guild -- which
      a remorted character always is. */
   apply_class_and_guild_skills( ch );
   /* Only the login and the guild clerk granted it, so a warrior/warrior
      life lacked it until the next relog. */
   grant_heros_grip( ch );
   /* Grant psionic powers on 2nd remort and beyond (they are wiped with
    * all other skills and must be re-awarded each time). */
   if ( ch->pcdata->num_remorts >= 2 )
       psionic_remort_grant( ch );
   else
       /* The first remort awards none, but must not take away powers the
          character already had -- an awakening at 18-21 or a GRANTPSI.
          HELP REMORT: a later life never costs you one. */
       psionic_restore_known( ch );

   /* Shadowmeld, from the fourth remort on: half of it as the gift, or
      whatever the character had already practised it to, whichever is
      more. It holds for every remort above the one that issued it. */
   if ( ch->pcdata->num_remorts >= REMORTS_FOR_SHADOWMELD
   &&   gsn_shadowmeld > 0 )
       ch->pcdata->learned[gsn_shadowmeld] =
           (sh_int)UMAX( kept_meld, SHADOWMELD_GRANTED_AT );
   /* Before the fourth remort the skill is held only by an immortal's
      SET SKILL, and the wipe above took it: put back what was there. */
   else if ( gsn_shadowmeld > 0 && kept_meld > 0 )
       ch->pcdata->learned[gsn_shadowmeld] = (sh_int)kept_meld;

   /* Ascendance, the fifth remort's capstone (abilities_mind.c). */
   ascendance_grant( ch );
   /* The LEGACY picks come back at what they were; one the new class can
      learn reopens; the life just left gives a new pick (legacy.c). */
   legacy_remort_after( ch, kept_legacy );

   ch->position = POS_STANDING;

   /* Put back only what a level-3 body can still wear. ITEM_ACTION is
      skipped as ever -- equip_char fires those, and one recalls you while
      another kills you. Gear now too high to wear is not re-equipped; the
      sweep below folds it, and anything else too high in the pack, into a
      bag in the stash so none of it is lost or left uselessly worn.

      What goes back on is what WEAR, WIELD or SECONDARY would let this
      new body put on (wear_slot_allowed_quiet): the strength to wield
      it, dual wield for a weapon in the off hand, a free hand for a
      shield. Asking only level and race left a small axe wielded in
      hands too weak to lift it and a thief's off-hand dagger in a
      warrior's second hand (audit, 2026-10-22). Anything refused stays
      carried for the sweep below and OUTFIT. The hands go last -- the
      weapon after the armour whose strength may help lift it, and the off
      hand after the weapon its checks ask about. */
   for (i = 0; i < MAX_WEAR + 2; i++)
   {
      if (i < MAX_WEAR)
      {
         iWear = i;
         if (iWear == WEAR_WIELD || iWear == WEAR_SHIELD)
            continue;   /* the hands, below */
      }
      else
         iWear = (i == MAX_WEAR) ? WEAR_WIELD : WEAR_SHIELD;
      if (worn[iWear] == NULL || worn[iWear]->item_type == ITEM_ACTION)
         continue;
      if (worn[iWear]->level > ch->level)
         continue;   /* too high now -- left in the pack, swept below */
      if (!gear_race_allowed(ch, worn[iWear]))
         continue;   /* made for another race now -- swept below too */
      if (!wear_slot_allowed_quiet(ch, worn[iWear], iWear))
         continue;   /* WEAR would refuse it -- left carried */
      if (get_eq_char(ch, iWear) != NULL)
         continue;
      equip_char(ch, worn[iWear], iWear);
   }

   /* Everything the new level cannot wear goes into a named pack in the
      stash -- worn gear just taken off, and anything already carried that
      is over level. Wearable items and anything level 3 or under stay in
      hand. */
   {
      OBJ_DATA *bag = NULL;
      OBJ_DATA *obj;
      OBJ_DATA *obj_next;

      for (obj = ch->carrying; obj != NULL; obj = obj_next)
      {
         obj_next = obj->next_content;
         if (obj->wear_loc != WEAR_NONE)   /* still worn: keep it on */
            continue;
         /* What the new life can wear stays in hand; what it cannot --
            too high, or made for another race -- goes to the stash. */
         if (obj->level <= ch->level && gear_race_allowed(ch, obj))
            continue;
         /* Kept carried, as the stash itself would refuse them: a NODROP
            item (a Triforce piece) in a bag a linked character can TAKE
            would walk to an alt, and a timed item rots in the stash. */
         if (!can_drop_obj(ch, obj) || obj->timer > 0)
            continue;
         if (bag == NULL)
            bag = remort_gear_bag(ch, old_level);
         if (bag == NULL)
            break;   /* could not make the bag; leave the gear carried */
         obj_from_char(obj);
         obj_to_obj(obj, bag);
      }

      if (bag != NULL)
      {
         stash_receive(ch, bag);
         act("The gear you have outgrown is folded into $p, set safely in "
             "your stash.", ch, bag, NULL, TO_CHAR);
      }
   }

   /* A new life starts dressed, as a new character does: outfit fills
      only the slots left empty (light, body, shield, weapon -- a kept
      level 3 piece stays on) and floors the new class's weapon skill and
      recall, which the skill wipe above took to nothing. */
   do_outfit(ch, "");

   /* A new life starts in the Temple. Remorting was allowed anywhere, so a
      level 54 could remort in Death Mountain -- no recall, monsters of
      53 to 59 -- and be a level 3 with 200 hit points among them. */
   if ( ch->in_room != NULL && ch->in_room->vnum != ROOM_VNUM_TEMPLE
   &&   get_room_index( ROOM_VNUM_TEMPLE ) != NULL )
   {
      ROOM_INDEX_DATA *temple = get_room_index( ROOM_VNUM_TEMPLE );
      /* The pet the cleanup above kept comes too, if it was at their
         side. It was left behind, and save_char_obj writes a pet only
         from its owner's room, so the remort's own save dropped it and
         a quit made the loss final (remort report, 2026-10-21). A pet
         already somewhere else stays under the ordinary rule: one not
         with its owner at a save is not kept. */
      CHAR_DATA *pet = ( ch->pet != NULL && ch->pet->in_room == ch->in_room )
                     ? ch->pet : NULL;

      act( "$n fades away into a new life.", ch, NULL, NULL, TO_ROOM );
      char_from_room( ch );
      char_to_room( ch, temple );
      if ( pet != NULL )
      {
         act( "$n fades away after $s master.", pet, NULL, NULL, TO_ROOM );
         char_from_room( pet );
         char_to_room( pet, temple );
      }
      act( "$n appears, beginning a new life.", ch, NULL, NULL, TO_ROOM );
      do_look( ch, "auto" );
   }

   achievement_check_state(ch, true);
   hero_record_write( ch, true );      /* on the remort tablet at once */
   save_char_obj(ch);
}
