/* skills.c  1.2  1/8/95 */
/* Code specifically for the new skill system */

#if defined(macintosh)
#include <types.h>
#include <time.h>
#else
#include <sys/types.h>
#include <sys/time.h>
#endif
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <stdlib.h>
#include "merc.h"
#include "interp.h"
#include "magic.h"

/* command procedures needed */
DECLARE_DO_FUN(do_groups	);
DECLARE_DO_FUN(do_help		);
DECLARE_DO_FUN(do_say		);


/* used to get new skills */
/* GAIN refused for want of training sessions: say so, with the numbers,
   and how to get more. It used to say "You are not yet ready for that
   skill", which reads as a level gate -- a level 10 monk with no trains
   left took it to mean parry and second attack were closed to them and
   filed a BUG (2026-11-29). */
static void gain_short_of_trains( CHAR_DATA *ch, CHAR_DATA *trainer, int cost )
{
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "$N tells you 'That costs %d training session%s, "
              "and you have %d.'", cost, cost == 1 ? "" : "s", ch->train );
    act( buf, ch, NULL, trainer, TO_CHAR );
    if ( ch->practice >= 10 )
        snprintf( buf, sizeof(buf), "You have %d practices: GAIN CONVERT here turns 10 of "
                  "them into one training session.\n\r", ch->practice );
    else
        snprintf( buf, sizeof(buf), "Training sessions come with each level; GAIN CONVERT "
                  "turns 10 practices into one (you have %d).\n\r", ch->practice );
    send_to_char( buf, ch );
}

void do_gain(CHAR_DATA *ch, char *argument)
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    char *rest;
    CHAR_DATA *trainer;
    bool foundgm, isgroup; 
    struct guildmaster_type gmdata;
    int gn = 0, sn = 0;
    int i;

    if (IS_NPC(ch))
	return;

    if (ch->in_room == NULL)
	return;

    /* find a trainer */
    for ( trainer = ch->in_room->people; 
	  trainer != NULL; 
	  trainer = trainer->next_in_room)
	if (IS_NPC(trainer) && IS_SET(trainer->act,ACT_PRACTICE))
	    break;

    foundgm = false;
    if (trainer != NULL) 
        for (i=0; guildmaster_table[i].vnum != 0; i++)
        {
            gmdata = guildmaster_table[i];
            if (gmdata.vnum == trainer->pIndexData->vnum)
            {
		foundgm = true;
		break;
	    }
	}


    if (!foundgm)
    {
	CHAR_DATA *stat_trainer;

	for ( stat_trainer = ch->in_room->people; stat_trainer != NULL;
	      stat_trainer = stat_trainer->next_in_room )
	    if ( IS_NPC(stat_trainer) && IS_SET(stat_trainer->act, ACT_TRAIN) )
		break;
	if ( stat_trainer != NULL )
	    send_to_char("This trainer raises stats (TRAIN), not skills.  Visit a guildmaster to GAIN skills (GAINLIST TRAINERS).\n\r",ch);
	else
	    send_to_char("You can't do that here -- there is no guildmaster or trainer.  WALKTO TRAINERS lists them.\n\r",ch);
	return;
    }

    if(gmdata.class == CLASS_OTHER && ch->class == gmdata.guild)
    {
      act("$n tells you, 'Your knowledge is beyond mine. I can't teach you.'",
	      trainer, NULL, ch, TO_VICT);
      return;
    }

    if ( (gmdata.class != CLASS_ANY && gmdata.class != CLASS_OTHER)
      && (ch->class != gmdata.class) )
    {
	send_to_char("You are the wrong class to train with this guildmaster.\n\r",ch);
	return;
    }

    if ((gmdata.guild != GUILD_ANY)
    && (ch->pcdata->guild != gmdata.guild))
    {
	act("$n tells you 'I only train members of my guild.'",
		      trainer, NULL, ch, TO_VICT);
	return;
    }

    /* As at PRACTICE: a guildmaster sells nothing to a traitor. */
    if ( IS_SET(ch->act, PLR_TRAITOR) )
    {
	act("$n tells you 'I don't train TRAITORS!!!'", trainer, NULL, ch, TO_VICT);
	return;
    }

    /* Freddy the training guru teaches heroes only (abilities_hero.c). */
    if ( hero_trainer_refuses( ch, trainer, gmdata.vnum ) )
	return;

    rest = one_argument(argument,arg);

    feature_hint( ch, FEAT_GAINLIST, false );

    if ((arg[0] == '\0') || (!str_prefix(arg,"list")))
    {
	int col;
	
	col = 0;

        snprintf(buf, sizeof(buf), "%-18s %-5s %-18s %-5s %-18s %-5s\n\r",
                     "group","cost","group","cost","group","cost");
	send_to_char(buf,ch);

	for (i = 0; i < MAX_GAIN; i++)
	{
	    if (gmdata.can_gain[i] == NULL)
	        break;

	    gn = group_lookup(gmdata.can_gain[i]);

	    isgroup = true;
	    if ((gn < 0) || (group_table[gn].name == NULL))
	    {
	        gn = skill_lookup(gmdata.can_teach[i]);
		isgroup = false;

                if (gn < 0 || skill_table[gn].name == NULL)
                {
                    snprintf( buf, sizeof(buf),
                           "[*****] BUG: Group/Skill lookup failed for %s.",
                           gmdata.can_gain[i] );
                    log_string( buf );
                    continue;
		}
            }

	    if (isgroup && !ch->pcdata->group_known[gn]
	    &&  group_table[gn].rating[ch->class] > 0)
	    {
                snprintf(buf, sizeof(buf), "%-18s %-5d ",
                    group_table[gn].name,group_table[gn].rating[ch->class]);
		send_to_char(buf,ch);
		if (++col % 3 == 0)
		    send_to_char("\n\r",ch);
	    }
	}
	if (col % 3 != 0)
	    send_to_char("\n\r",ch);
	
	send_to_char("\n\r",ch);		

	col = 0;

        snprintf(buf, sizeof(buf), "%-18s %-5s %-18s %-5s %-18s %-5s\n\r",
                     "skill","cost","skill","cost","skill","cost");
        send_to_char(buf,ch);
 
        for (i = 0; i < MAX_GAIN; i++)
        {
	    if (gmdata.can_gain[i] == NULL)
	        break;

	    sn = skill_lookup(gmdata.can_gain[i]);

            if ((sn < 0) || (skill_table[sn].name == NULL))
	        continue;

            if (!ch->pcdata->learned[sn]
            &&  skill_table[sn].rating[ch->class] > 0
	    &&  skill_table[sn].spell_fun == spell_null)
            {
                snprintf(buf, sizeof(buf), "%-18s %-5d ",
                    skill_table[sn].name,skill_table[sn].rating[ch->class]);
                send_to_char(buf,ch);
                if (++col % 3 == 0)
                    send_to_char("\n\r",ch);
            }
        }
        if (col % 3 != 0)
            send_to_char("\n\r",ch);
        snprintf( buf, sizeof(buf), "\n\rYou have %d training session%s and %d practices "
                  "(GAIN CONVERT: 10 practices for one session).\n\r",
                  ch->train, ch->train == 1 ? "" : "s", ch->practice );
        send_to_char( buf, ch );
	return;
    }

    if (!str_prefix(arg,"convert"))
    {
	char arg2[MAX_INPUT_LENGTH];
	char arg3[MAX_INPUT_LENGTH];
	int avail = ch->practice / 10;
	int trains = 1;

	if (avail <= 0)
	{
	    snprintf( buf, sizeof(buf), "$N tells you 'That takes 10 practices, and you "
	              "have %d.'", ch->practice );
	    act( buf, ch, NULL, trainer, TO_CHAR );
	    return;
	}

	rest = one_argument( rest, arg2 );
	one_argument( rest, arg3 );
	if ( !str_cmp( arg2, "all" ) )
	{
	    trains = avail;
	}
	else if ( arg2[0] != '\0' )
	{
	    int num = 0;

	    if ( !parse_int( arg2, 1, 10000, &num ) )
	    {
		send_to_char( "Syntax: GAIN CONVERT [count|all]  (10 practices per training session).\n\r", ch );
		return;
	    }
	    if ( ( arg3[0] != '\0' && !str_prefix( arg3, "practices" ) )
	      || ( arg3[0] == '\0' && num >= 10 && num % 10 == 0
	           && ch->practice >= num && ch->practice < num * 10 ) )
	    {
		trains = num / 10;
		if ( trains <= 0 )
		{
		    snprintf( buf, sizeof(buf), "$N tells you 'That takes 10 practices per session.'" );
		    act( buf, ch, NULL, trainer, TO_CHAR );
		    return;
		}
	    }
	    else
	    {
		trains = num;
	    }
	    if ( trains > avail )
		trains = avail;
	}

	ch->practice = sh_int_clamp( ch->practice - trains * 10 );
	ch->train = sh_int_clamp( ch->train + trains );
	if ( trains == 1 )
	    act("$N helps you apply your practice to training",
		ch,NULL,trainer,TO_CHAR);
	else
	{
	    snprintf( buf, sizeof(buf),
	              "$N helps you convert %d practices into %d training sessions.",
	              trains * 10, trains );
	    act( buf, ch, NULL, trainer, TO_CHAR );
	}
	return;
    }

    /* Creation points no longer set the experience a level takes
       (exp_per_level ignores them), so this spent two trains and reset
       experience to the level's start for nothing (code review,
       2026-12-01). It refuses and changes nothing. */
    if (!str_prefix(arg,"points"))
    {
	act("$N tells you 'Points no longer change anything; keep your training.'",
	    ch,NULL,trainer,TO_CHAR);
	return;
    }

    /* else add a group/skill */
    for ( i = 0, gn = -1 ; (i < MAX_GAIN) && (gn < 0); i++ )
    {
        if ((gmdata.can_gain[i] != NULL) 
        && !str_prefix(argument,gmdata.can_gain[i]))
            gn = group_lookup(gmdata.can_gain[i]);
    }

    if (gn > 0)
    {
	if (ch->pcdata->group_known[gn])
	{
	    act("$N tells you 'You already know that group!'",
		ch,NULL,trainer,TO_CHAR);
	    return;
	}

	if (group_table[gn].rating[ch->class] <= 0)
	{
	    act("$N tells you 'That group is beyond your powers.'",
		ch,NULL,trainer,TO_CHAR);
	    return;
	}

	if (ch->train < group_table[gn].rating[ch->class])
	{
	    gain_short_of_trains( ch, trainer, group_table[gn].rating[ch->class] );
	    return;
	}

	/* add the group */
	gn_add(ch,gn);
	act("$N trains you in the art of $t",
	    ch,group_table[gn].name,trainer,TO_CHAR);
	ch->train = sh_int_clamp( ch->train - group_table[gn].rating[ch->class] );
	return;
    }

    for ( i = 0, sn = -1; (i < MAX_GAIN) && (sn < 0); i++ )
    {
        if ((gmdata.can_gain[i] != NULL) 
        && !str_prefix(argument,gmdata.can_gain[i]))
            sn = skill_lookup(gmdata.can_gain[i]);
    }

    if (sn > -1)
    {
	if (skill_table[sn].spell_fun != spell_null)
	{
	    act("$N tells you 'You must learn the full group.'",
		ch,NULL,trainer,TO_CHAR);
	    return;
	}
	    

        if (ch->pcdata->learned[sn])
        {
            act("$N tells you 'You already know that skill!'",
                ch,NULL,trainer,TO_CHAR);
            return;
        }
 
        if (skill_table[sn].rating[ch->class] <= 0)
        {
            act("$N tells you 'That skill is beyond your powers.'",
                ch,NULL,trainer,TO_CHAR);
            return;
        }
 
        if (ch->train < skill_table[sn].rating[ch->class])
        {
            gain_short_of_trains( ch, trainer, skill_table[sn].rating[ch->class] );
            return;
        }
 
        /* add the skill */
	ch->pcdata->learned[sn] = 1;
        act("$N trains you in the art of $t.",
            ch,skill_table[sn].name,trainer,TO_CHAR);
        ch->train = sh_int_clamp( ch->train - skill_table[sn].rating[ch->class] );
        return;
    }

    act("$N tells you 'I do not know that skill.'",ch,NULL,trainer,TO_CHAR);
}
    



/* RT spells and skills show the players spells (or skills) */

/* The SKILLS and SPELLS lists are by level, every level a mortal can learn
   at: 0 to 59 (LEVEL_IMMORTAL - 1). They stopped below LEVEL_HERO1 (52)
   and hid the hero abilities (review, 2026-12-01); a staff-only row at 60
   or more stays out. */
#define SKILL_LIST_LEVELS   LEVEL_IMMORTAL
/* One more list after the levels: what a full-kit immortal holds that no
   class learns below 60 (staff rows). */
#define SKILL_LIST_SLOTS    ( SKILL_LIST_LEVELS + 1 )

/* Where sn is listed for ch, or -1 to leave it out. Their class's level
   for it (or a LEGACY pick's); for an immortal with the full kit
   (has_full_kit), whose class may learn almost none of what they hold,
   the lowest level any class has it at, and the last list for rows no
   class learns below 60 -- SPELLS showed a level-70 immortal only
   RESURRECTION (2026-12-02). Effect-only rows (petrify) stay out. */
static int skill_list_slot( CHAR_DATA *ch, int sn )
{
    int lev = class_skill_level( ch, sn );
    int cl, best = -1;

    if ( lev >= 0 && lev < SKILL_LIST_LEVELS )
        return lev;
    if ( !has_full_kit( ch ) || !full_kit_skill( sn ) )
        return -1;
    for ( cl = 0; cl < MAX_CLASS; cl++ )
    {
        int l = skill_table[sn].skill_level[cl];

        if ( l >= 0 && ( best < 0 || l < best ) )
            best = l;
    }
    if ( best < 0 )
        return -1;
    return best < SKILL_LIST_LEVELS ? best : SKILL_LIST_LEVELS;
}

/* The heading of list slot lev. */
static void skill_list_head( char *out, size_t size, int lev, const char *buf )
{
    if ( lev >= SKILL_LIST_LEVELS )
        snprintf( out, size, "\n\rStaff:    %.4000s", buf );
    else
        snprintf( out, size, "\n\rLevel %2d: %.4000s", lev, buf );
}

void do_spells(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);
    char spell_list[SKILL_LIST_SLOTS][MAX_STRING_LENGTH];
    char spell_columns[SKILL_LIST_SLOTS];
    int sn,lev,mana;
    bool found = false;
    char buf[MAX_STRING_LENGTH];

    if (IS_NPC(ch))
      return;

    /* initilize data */
    for (lev = 0; lev < SKILL_LIST_SLOTS; lev++)
    {
	spell_columns[lev] = 0;
	spell_list[lev][0] = '\0';
    }

    for (sn = 0; sn < MAX_SKILL; sn++)
    {
      if (skill_table[sn].name == NULL)
	break;

      if (skill_table[sn].spell_fun != spell_null &&
	  ch->pcdata->learned[sn] > 0)
      {
	lev = skill_list_slot( ch, sn );
	/* The lists are indexed by level: a row with no level for this class
	   (petrify's -1) wrote before the array -- SKILLS aborted the game
	   for an immortal holding every skill (2026-12-01). */
	if ( lev < 0 || lev >= SKILL_LIST_SLOTS )
	    continue;
	found = true;
	if (!skill_level_reached( ch, sn ))
          snprintf(buf, sizeof(buf), "%-18s  n/a      ", skill_table[sn].name);
        else
        {
          /* What CAST charges (magic.c), not a sum from the list's level:
             a full-kit immortal's spell is listed at the lowest level any
             class has it, and paid at their own class's (2026-12-02). */
          mana = spell_mana_cost( ch, sn );
          snprintf(buf, sizeof(buf), "%-18s  %3d mana  ",skill_table[sn].name,mana);
        }

        if (spell_list[lev][0] == '\0')
          skill_list_head(spell_list[lev], sizeof(spell_list[lev]), lev, buf);
        else /* append */
        {
          if ( ++spell_columns[lev] % 2 == 0)
            toc_strlcat(spell_list[lev],"\n\r          ",sizeof(spell_list[lev]));
          toc_strlcat(spell_list[lev],buf,sizeof(spell_list[lev]));
        }
      }
    }

    /* return results */

    if (!found)
    {
      send_to_char("You know no spells.\n\r",ch);
      return;
    }

    for (lev = 0; lev < SKILL_LIST_SLOTS; lev++)
      if (spell_list[lev][0] != '\0') {
	 if(ch->lines)
	   page_to_char(spell_list[lev],ch);
	 else
	   send_to_char(spell_list[lev],ch);
    }

    send_to_char("\n\r",ch);
}

void do_skills(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);
    char skill_list[SKILL_LIST_SLOTS][MAX_STRING_LENGTH];
    char skill_columns[SKILL_LIST_SLOTS];
    int sn,lev;
    bool found = false;
    char buf[MAX_STRING_LENGTH];

    if (IS_NPC(ch))
      return;

    /* initilize data */
    for (lev = 0; lev < SKILL_LIST_SLOTS; lev++)
    {
	skill_columns[lev] = 0;
	skill_list[lev][0] = '\0';
    }

    for (sn = 0; sn < MAX_SKILL; sn++)
    {
      if (skill_table[sn].name == NULL )
	break;


      if (skill_table[sn].spell_fun == spell_null &&
	  ch->pcdata->learned[sn] > 0)
      {
	lev = skill_list_slot( ch, sn );
	/* The lists are indexed by level: a row with no level for this class
	   (petrify's -1) wrote before the array -- SKILLS aborted the game
	   for an immortal holding every skill (2026-12-01). */
	if ( lev < 0 || lev >= SKILL_LIST_SLOTS )
	    continue;
	found = true;
        if (!skill_level_reached( ch, sn ))
          snprintf(buf, sizeof(buf), "%-18s n/a      ", skill_table[sn].name);
        else
          snprintf(buf, sizeof(buf), "%-18s %3d%%      ",skill_table[sn].name,
                                         ch->pcdata->learned[sn]);

        if (skill_list[lev][0] == '\0')
          skill_list_head(skill_list[lev], sizeof(skill_list[lev]), lev, buf);
        else /* append */
        {
          if ( ++skill_columns[lev] % 2 == 0)
            toc_strlcat(skill_list[lev],"\n\r          ",sizeof(skill_list[lev]));
          toc_strlcat(skill_list[lev],buf,sizeof(skill_list[lev]));
        }
      }
    }

    /* return results */

    if (!found)
    {
      send_to_char("You know no skills.\n\r",ch);
      return;
    }

    for (lev = 0; lev < SKILL_LIST_SLOTS; lev++)
      if (skill_list[lev][0] != '\0')
	send_to_char(skill_list[lev],ch);
    send_to_char("\n\r",ch);
}


/* shows skills, groups and costs (only if not bought) */
void list_group_costs(CHAR_DATA *ch)
{
    char buf[100];
    int gn,sn,col;

    if (IS_NPC(ch))
	return;

    col = 0;

    snprintf(buf, sizeof(buf), "%-18s %-5s %-18s %-5s %-18s %-5s\n\r","group","cp","group","cp","group","cp");
    send_to_char(buf,ch);

    for (gn = 0; gn < MAX_GROUP; gn++)
    {
	if (group_table[gn].name == NULL)
	    break;

        if (!ch->gen_data->group_chosen[gn] 
	&&  !ch->pcdata->group_known[gn]
	&&  group_table[gn].rating[ch->class] > 0)
	{
            snprintf(buf, sizeof(buf), "%-18s %-5d ",group_table[gn].name,
                                    group_table[gn].rating[ch->class]);
	    send_to_char(buf,ch);
	    if (++col % 3 == 0)
		send_to_char("\n\r",ch);
	}
    }
    if ( col % 3 != 0 )
        send_to_char( "\n\r", ch );
    send_to_char("\n\r",ch);

    col = 0;
 
    snprintf(buf, sizeof(buf), "%-18s %-5s %-18s %-5s %-18s %-5s\n\r","skill","cp","skill","cp","skill","cp");
    send_to_char(buf,ch);
 
    for (sn = 0; sn < MAX_SKILL; sn++)
    {
        if (skill_table[sn].name == NULL)
            break;
 
        if (!ch->gen_data->skill_chosen[sn] 
	&&  ch->pcdata->learned[sn] == 0
	&&  skill_table[sn].spell_fun == spell_null
	&&  skill_table[sn].rating[ch->class] > 0)
        {
            snprintf(buf, sizeof(buf), "%-18s %-5d ",skill_table[sn].name,
                                    skill_table[sn].rating[ch->class]);
            send_to_char(buf,ch);
            if (++col % 3 == 0)
                send_to_char("\n\r",ch);
        }
    }
    if ( col % 3 != 0 )
        send_to_char( "\n\r", ch );
    send_to_char("\n\r",ch);

    snprintf(buf, sizeof(buf), "Creation points: %d\n\r",ch->pcdata->points);
    send_to_char(buf,ch);
    snprintf(buf, sizeof(buf), "Experience per level: %d\n\r",
            exp_per_level(ch,ch->gen_data->points_chosen));
    send_to_char(buf,ch);
    return;
}


static void list_group_chosen(CHAR_DATA *ch)
{
    char buf[100];
    int gn,sn,col;
 
    if (IS_NPC(ch))
        return;
 
    col = 0;
 
    snprintf(buf, sizeof(buf), "%-18s %-5s %-18s %-5s %-18s %-5s","group","cp","group","cp","group","cp\n\r");
    send_to_char(buf,ch);
 
    for (gn = 0; gn < MAX_GROUP; gn++)
    {
        if (group_table[gn].name == NULL)
            break;
 
        if (ch->gen_data->group_chosen[gn] 
	&&  group_table[gn].rating[ch->class] > 0)
        {
            snprintf(buf, sizeof(buf), "%-18s %-5d ",group_table[gn].name,
                                    group_table[gn].rating[ch->class]);
            send_to_char(buf,ch);
            if (++col % 3 == 0)
                send_to_char("\n\r",ch);
        }
    }
    if ( col % 3 != 0 )
        send_to_char( "\n\r", ch );
    send_to_char("\n\r",ch);
 
    col = 0;
 
    snprintf(buf, sizeof(buf), "%-18s %-5s %-18s %-5s %-18s %-5s","skill","cp","skill","cp","skill","cp\n\r");
    send_to_char(buf,ch);
 
    for (sn = 0; sn < MAX_SKILL; sn++)
    {
        if (skill_table[sn].name == NULL)
            break;
 
        if (ch->gen_data->skill_chosen[sn] 
	&&  skill_table[sn].rating[ch->class] > 0)
        {
            snprintf(buf, sizeof(buf), "%-18s %-5d ",skill_table[sn].name,
                                    skill_table[sn].rating[ch->class]);
            send_to_char(buf,ch);
            if (++col % 3 == 0)
                send_to_char("\n\r",ch);
        }
    }
    if ( col % 3 != 0 )
        send_to_char( "\n\r", ch );
    send_to_char("\n\r",ch);
 
    snprintf(buf, sizeof(buf), "Creation points: %d\n\r",ch->gen_data->points_chosen);
    send_to_char(buf,ch);
    snprintf(buf, sizeof(buf), "Experience per level: %d\n\r",
            exp_per_level(ch,ch->gen_data->points_chosen));
    send_to_char(buf,ch);
    return;
}
int exp_per_level(CHAR_DATA *ch, int points)
{
    UNUSED_PARAM(points);
    int inc;

    if (IS_NPC(ch))
	return 1000;

    if(ch->pcdata->guild != GUILD_NONE)
      inc = pc_race_table[ch->race].class_mult2[ch->pcdata->guild];
    else
      inc = 0;

    return 2000 + pc_race_table[ch->race].class_mult[ch->class]
		+ inc ;

}

/* this procedure handles the input parsing for the skill generator */
bool parse_gen_groups(CHAR_DATA *ch,char *argument)
{
    char arg[MAX_INPUT_LENGTH];
    char buf[100];
    int gn,sn,i;

    if (argument[0] == '\0')
	return false;

    argument = one_argument(argument,arg);

    if (!str_prefix(arg,"help"))
    {
	if (argument[0] == '\0')
	{
	    do_help(ch,"group help");
	    return true;
	}

        do_help(ch,argument);
	return true;
    }

    if (!str_prefix(arg,"add"))
    {
	if (argument[0] == '\0')
	{
	    send_to_char("You must provide a skill name.\n\r",ch);
	    return true;
	}

	gn = group_lookup(argument);
	if (gn != -1)
	{
	    if (ch->gen_data->group_chosen[gn]
	    ||  ch->pcdata->group_known[gn])
	    {
		send_to_char("You already know that group!\n\r",ch);
		return true;
	    }

	    if (group_table[gn].rating[ch->class] < 1)
	    {
	  	send_to_char("That group is not available.\n\r",ch);
	 	return true;
	    }

        snprintf(buf, sizeof(buf), "%s group added\n\r",group_table[gn].name);
        send_to_char(buf,ch);
	    ch->gen_data->group_chosen[gn] = true;
	    ch->gen_data->points_chosen += group_table[gn].rating[ch->class];
	    gn_add(ch,gn);
	    ch->pcdata->points = sh_int_clamp( ch->pcdata->points + group_table[gn].rating[ch->class] );
	    return true;
	}

	sn = skill_lookup(argument);
	if (sn != -1)
	{
	    if (ch->gen_data->skill_chosen[sn]
	    ||  ch->pcdata->learned[sn] > 0)
	    {
		send_to_char("You already know that skill!\n\r",ch);
		return true;
	    }

	    if (skill_table[sn].rating[ch->class] < 1
	    ||  skill_table[sn].spell_fun != spell_null)
	    {
		send_to_char("That skill is not available.\n\r",ch);
		return true;
	    }
        snprintf(buf, sizeof(buf), "%s skill added\n\r",skill_table[sn].name);
        send_to_char(buf,ch);
	    ch->gen_data->skill_chosen[sn] = true;
	    ch->gen_data->points_chosen += skill_table[sn].rating[ch->class];
	    ch->pcdata->learned[sn] = 1;
	    ch->pcdata->points = sh_int_clamp( ch->pcdata->points + skill_table[sn].rating[ch->class] );
	    return true;
	}

	send_to_char("No skills or groups by that name...\n\r",ch);
	return true;
    }

    if (!strcmp(arg,"drop"))
    {
	if (argument[0] == '\0')
  	{
	    send_to_char("You must provide a skill to drop.\n\r",ch);
	    return true;
	}

	gn = group_lookup(argument);
	if (gn != -1 && ch->gen_data->group_chosen[gn])
	{
	    send_to_char("Group dropped.\n\r",ch);
	    ch->gen_data->group_chosen[gn] = false;
	    ch->gen_data->points_chosen -= group_table[gn].rating[ch->class];
	    gn_remove(ch,gn);
	    for (i = 0; i < MAX_GROUP; i++)
	    {
		if (ch->gen_data->group_chosen[i])
		    gn_add(ch,i);
	    }
	    ch->pcdata->points = sh_int_clamp( ch->pcdata->points - group_table[gn].rating[ch->class] );
	    return true;
	}

	sn = skill_lookup(argument);
	if (sn != -1 && ch->gen_data->skill_chosen[sn])
	{
	    send_to_char("Skill dropped.\n\r",ch);
	    ch->gen_data->skill_chosen[sn] = false;
	    ch->gen_data->points_chosen -= skill_table[sn].rating[ch->class];
	    ch->pcdata->learned[sn] = 0;
	    ch->pcdata->points = sh_int_clamp( ch->pcdata->points - skill_table[sn].rating[ch->class] );
	    return true;
	}

	send_to_char("You haven't bought any such skill or group.\n\r",ch);
	return true;
    }

    if (!str_prefix(arg,"premise"))
    {
	do_help(ch,"premise");
	return true;
    }

    if (!str_prefix(arg,"list"))
    {
	list_group_costs(ch);
	return true;
    }

    if (!str_prefix(arg,"learned"))
    {
	list_group_chosen(ch);
	return true;
    }

    if (!str_prefix(arg,"info"))
    {
	do_groups(ch,argument);
	return true;
    }

    return false;
}
	    
	


        

/* shows all groups, or the sub-members of a group */
void do_groups(CHAR_DATA *ch, char *argument)
{
    char buf[100];
    int gn,sn,col;

    if (IS_NPC(ch))
	return;

    col = 0;

    if (argument[0] == '\0')
    {   /* show all groups */
	
	for (gn = 0; gn < MAX_GROUP; gn++)
        {
	    if (group_table[gn].name == NULL)
		break;
	    if (ch->pcdata->group_known[gn])
	    {
                snprintf(buf, sizeof(buf), "%-20s ",group_table[gn].name);
                send_to_char(buf,ch);
                if (++col % 3 == 0)
                    send_to_char("\n\r",ch);
	    }
        }
        if ( col % 3 != 0 )
            send_to_char( "\n\r", ch );
        snprintf(buf, sizeof(buf), "Creation points: %d\n\r",ch->pcdata->points);
        send_to_char(buf,ch);
        return;
     }

     if (!str_cmp(argument,"all"))    /* show all groups */
     {
        for (gn = 0; gn < MAX_GROUP; gn++)
        {
            if (group_table[gn].name == NULL)
                break;
            snprintf(buf, sizeof(buf), "%-20s ",group_table[gn].name);
            send_to_char(buf,ch);
            if (++col % 3 == 0)
                send_to_char("\n\r",ch);
        }
        if ( col % 3 != 0 )
            send_to_char( "\n\r", ch );
	return;
     }
	
     
     /* show the sub-members of a group */
     gn = group_lookup(argument);
     if (gn == -1)
     {
	send_to_char("No group of that name exist.\n\r",ch);
	send_to_char(
	    "Type 'groups all' for a full listing.\n\r",ch);
	return;
     }

     for (sn = 0; sn < MAX_IN_GROUP; sn++)
     {
	if (group_table[gn].spells[sn] == NULL)
	    break;
        snprintf(buf, sizeof(buf), "%-20s ",group_table[gn].spells[sn]);
        send_to_char(buf,ch);
	if (++col % 3 == 0)
	    send_to_char("\n\r",ch);
     }
    if ( col % 3 != 0 )
        send_to_char( "\n\r", ch );
}

/* checks for skill improvement */
void check_improve( CHAR_DATA *ch, int sn, bool success, int multiplier )
{
    int chance;
    char buf[100];

    if (IS_NPC(ch))
	return;

    /* Nothing is learned in the training yard.  A dummy that cannot
       die and cannot kill you is a free practice room otherwise, and
       the yard is for measuring what you have, not for building it. */
    if ( dummy_blocks_improve( ch ) )
	return;

    /* A psionic power that worked counts toward Four Corners of the Mind
       even at 100%, where nothing below is reached. */
    if ( success && ch->pcdata->learned[sn] > 0 )
	achievement_record_psionic( ch, sn );

    /* A LEGACY pick counts as the class's own, at its past class's level
       and rating (legacy.c). */
    if (ch->level < class_skill_level( ch, sn )
    ||  class_skill_rating( ch, sn ) == 0
    ||  ch->pcdata->learned[sn] == 0
    ||  ch->pcdata->learned[sn] == 100)
	return;  /* skill is not known */ 

    /* check to see if the character has a chance to learn */
    chance = 10 * int_app[get_curr_stat(ch,STAT_INT)].learn;
    chance /= (		multiplier
		*	class_skill_rating( ch, sn )
		*	4);
    chance += ch->level;

    if (number_range(1,1000) > chance)
	return;

    /* now that the character has a CHANCE to learn, see if they really have */	

    if (success)
    {
	chance = URANGE(5,100 - ch->pcdata->learned[sn], 95);
	if (number_percent() < chance)
	{
            snprintf(buf, sizeof(buf), "You have become better at %s!\n\r",
                    skill_table[sn].name);
	    send_to_char(buf,ch);
	    ch->pcdata->learned[sn]++;
	    playlog_skill( ch, sn, ch->pcdata->learned[sn] - 1, true );
	    playlog_exp_as( "skill use" );
	    gain_exp(ch,2 * class_skill_rating( ch, sn ));
	    if ( ch->pcdata->learned[sn] >= 100 )
		achievement_check_state( ch, true );
	}
    }

    else
    {
	chance = URANGE(5,ch->pcdata->learned[sn]/2,30);
	if (number_percent() < chance)
	{
            snprintf(buf, sizeof(buf),
                "You learn from your mistakes, and your %s skill improves.\n\r",
                skill_table[sn].name);
	    send_to_char(buf,ch);
	    {
		int before = ch->pcdata->learned[sn];

		/* At most 100, and above before: fits a sh_int. */
		ch->pcdata->learned[sn] = (sh_int) UMIN( before + number_range(1,3), 100 );
		playlog_skill( ch, sn, before, false );
	    }
	    playlog_exp_as( "skill use" );
	    gain_exp(ch,2 * class_skill_rating( ch, sn ));
	    if ( ch->pcdata->learned[sn] >= 100 )
		achievement_check_state( ch, true );
	}
    }
}

/* returns a group index number given the name */
int group_lookup( const char *name )
{
    int gn;
 
    for ( gn = 0; gn < MAX_GROUP; gn++ )
    {
        if ( group_table[gn].name == NULL )
            break;
        if ( LOWER(name[0]) == LOWER(group_table[gn].name[0])
        &&   !str_prefix( name, group_table[gn].name ) )
            return gn;
    }
 
    return -1;
}

/* recursively adds a group given its number -- uses group_add */
void gn_add( CHAR_DATA *ch, int gn)
{
    int i;
    
    ch->pcdata->group_known[gn] = true;
    for ( i = 0; i < MAX_IN_GROUP; i++)
    {
        if (group_table[gn].spells[i] == NULL)
            break;
        group_add(ch,group_table[gn].spells[i],false);
    }
}

/* recusively removes a group given its number -- uses group_remove */
void gn_remove( CHAR_DATA *ch, int gn)
{
    int i;

    ch->pcdata->group_known[gn] = false;

    for ( i = 0; i < MAX_IN_GROUP; i ++)
    {
	if (group_table[gn].spells[i] == NULL)
	    break;
	group_remove(ch,group_table[gn].spells[i]);
    }
}
	
/* use for processing a skill or group for addition  */
void group_add( CHAR_DATA *ch, const char *name, bool deduct)
{
    int sn,gn;

    if (IS_NPC(ch)) /* NPCs do not have skills */
	return;

    sn = skill_lookup(name);

    if (sn != -1)
    {
	if (ch->pcdata->learned[sn] == 0) /* i.e. not known */
	{
	    ch->pcdata->learned[sn] = 1;
	    if (deduct)
		ch->pcdata->points = sh_int_clamp( ch->pcdata->points + skill_table[sn].rating[ch->class] );
	}
	return;
    }
	
    /* now check groups */

    gn = group_lookup(name);

    if (gn != -1)
    {
	if (ch->pcdata->group_known[gn] == false)  
	{
	    ch->pcdata->group_known[gn] = true;
	    if (deduct)
		ch->pcdata->points = sh_int_clamp( ch->pcdata->points + group_table[gn].rating[ch->class] );
	}
	gn_add(ch,gn); /* make sure all skills in the group are known */
    }
}

/*
 * Undo the creation bug of 2026-09-19 to 2026-10-21 (owner, 2026-10-21:
 * remove the mage spells from anyone who should not have them and refund
 * the practices). load_char_obj filled in class groups for the empty
 * character a new name starts from, whose class was still 0 -- mage --
 * so every new warrior, thief, cleric and monk also held mage basics and
 * mage default. A remort wipes every group, so a mortal who is not a mage
 * and holds either one has it from that bug and nothing else.
 *
 * What goes is whatever only those two groups gave: anything the class,
 * guild, race or another group the character holds still owes them comes
 * straight back at the percentage it had (the dagger every class wields,
 * faerie fire through the weather group). Each spell removed refunds the
 * practice sessions its percentage above the 1% it was handed out at
 * would have cost at the character's intelligence now -- some of it came
 * from use rather than practice, and the refund errs the player's way.
 * The first login fix (fixes.c), which runs it once per character and
 * saves; it does nothing for anyone without the groups.
 */
bool rescind_stray_mage_groups( CHAR_DATA *ch )
{
    static const char *const stray[] = { "mage basics", "mage default" };
    int old[MAX_SKILL];
    bool member[MAX_SKILL];
    char removed[MAX_STRING_LENGTH];
    char buf[MAX_STRING_LENGTH * 2];
    int i, j, sn, gn, refund = 0, count = 0;
    bool any = false;

    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->class == CLASS_MAGE
    ||   is_staff( ch ) )
        return false;
    for ( i = 0; i < 2; i++ )
        if ( ( gn = group_lookup( stray[i] ) ) != -1 && ch->pcdata->group_known[gn] )
            any = true;
    if ( !any )
        return false;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        old[sn] = ch->pcdata->learned[sn];
        member[sn] = false;
    }

    /* Take the two groups and everything in them away... */
    for ( i = 0; i < 2; i++ )
    {
        if ( ( gn = group_lookup( stray[i] ) ) == -1 )
            continue;
        ch->pcdata->group_known[gn] = false;
        for ( j = 0; j < MAX_IN_GROUP && group_table[gn].spells[j] != NULL; j++ )
            if ( ( sn = skill_lookup( group_table[gn].spells[j] ) ) > 0 )
            {
                member[sn] = true;
                ch->pcdata->learned[sn] = 0;
            }
    }

    /* ...then give back everything still owed by another road. */
    apply_class_and_guild_skills( ch );
    for ( gn = 0; gn < MAX_GROUP && group_table[gn].name != NULL; gn++ )
        if ( ch->pcdata->group_known[gn] )
            gn_add( ch, gn );

    removed[0] = '\0';
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        int gain;

        if ( !member[sn] || old[sn] <= 0 )
            continue;
        if ( ch->pcdata->learned[sn] > 0 )
        {
            /* Owed anyway: keep what was trained. */
            ch->pcdata->learned[sn] = (int16_t) UMAX( ch->pcdata->learned[sn], old[sn] );
            continue;
        }
        gain = UMAX( 1, int_app[get_curr_stat( ch, STAT_INT )].learn
                        / UMAX( 1, skill_table[sn].rating[ch->class] ) );
        if ( old[sn] > 1 )
            refund += ( old[sn] - 1 + gain - 1 ) / gain;
        count++;
        if ( removed[0] != '\0' )
            toc_strlcat( removed, ", ", sizeof(removed) );
        snprintf( buf, sizeof(buf), "%s %d%%", skill_table[sn].name, old[sn] );
        toc_strlcat( removed, buf, sizeof(removed) );
    }

    ch->practice = (sh_int) URANGE( 0, ch->practice + refund, 32000 );
    snprintf( buf, sizeof(buf), "Stray mage groups: took %s's %s; refunded %d "
              "practice%s.", ch->name, removed[0] != '\0' ? removed : "nothing",
              refund, refund == 1 ? "" : "s" );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
    if ( count > 0 )
    {
        snprintf( buf, sizeof(buf), "{0BA correction:{00 a mistake when you were made "
                  "gave you the mage's starting spells. They have been taken back "
                  "(%s)%s.\n\r", removed,
                  refund > 0 ? "" : "; you had spent no practices on them" );
        send_to_char( buf, ch );
        if ( refund > 0 )
        {
            snprintf( buf, sizeof(buf), "The %d practice session%s you spent on them "
                      "%s been returned to you.\n\r", refund,
                      refund == 1 ? "" : "s", refund == 1 ? "has" : "have" );
            send_to_char( buf, ch );
        }
    }
    return true;
}

/* used for processing a skill or group for deletion -- no points back! */

void group_remove(CHAR_DATA *ch, const char *name)
{
    int sn, gn;
    
     sn = skill_lookup(name);

    if (sn != -1)
    {
	ch->pcdata->learned[sn] = 0;
	return;
    }
 
    /* now check groups */
 
    gn = group_lookup(name);
 
    if (gn != -1 && ch->pcdata->group_known[gn] == true)
    {
	ch->pcdata->group_known[gn] = false;
	gn_remove(ch,gn);  /* be sure to call gn_add on all remaining groups */
    }
}
