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
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "hp_trial.h"
#include "interp.h"
#include "dungeon_loot.h"   /* dungeon_worn_check (phase 2b) */
#include "dungeon.h"        /* dungeon_creature (mob protection) */
#include "dungeon_sets.h"   /* item sets: dungeon_set_refresh */
#include <stdlib.h>
#include <stdlib.h>

/* command procedures needed */
DECLARE_DO_FUN(do_return        );
DECLARE_DO_FUN(do_recall	);
DECLARE_DO_FUN(do_manipulate	);
DECLARE_DO_FUN(do_equipment);

int crash_prot = 0;

extern ROOM_INDEX_DATA *	room_index_hash		[MAX_KEY_HASH];

/*
 * Local functions.
 */
void    affect_modify   args( ( CHAR_DATA *ch, AFFECT_DATA *paf, bool fAdd ) );
int     get_dual_sn     args( ( CHAR_DATA *ch ) );

char *	const	material_type	[]		=
{
   "adamantite", "brass", "bronze", "cloth", "copper", "food",
   "glass", "gold", "herb", "iron", "leather", "paper", "pill",
   "silver", "spell component", "steel", "stone", "vellum", "wood",
   "unknown"
};

/* return the material name */
char* material_name(int material)
{
  if (material < 0 || material >= 20)
    return "unknown";
  return material_type[material];
}

/* returns material number */
int material_lookup (const char *name)
{
  int type;

   for( type = 0; type < 20; type++)
   {
      if(!str_prefix(name, material_type[type]) )
	return type;
   }

   return 19; /* unknown */
}

/* returns race number */
int race_lookup (const char *name)
{
   int race;

   if ( name == NULL )
       return 0;

   for ( race = 0; race_table[race].name != NULL; race++)
   {
	if (LOWER(name[0]) == LOWER(race_table[race].name[0])
	&&  !str_prefix( name,race_table[race].name))
	    return race;
   }

   return 0;
}

/* returns class number */
int class_lookup (const char *name)
{
   int class;

   if ( name == NULL )
       return -1;

   for ( class = 0; class < MAX_CLASS; class++)
   {
	if (LOWER(name[0]) == LOWER(class_table[class].name[0])
	&&  !str_prefix( name,class_table[class].name))
	    return class;
   }

   return -1;
}

/* returns guild number */
int guild_lookup (const char *name)
{
   if (!str_prefix( name, "mage"    ))  return GUILD_MAGE;
   if (!str_prefix( name, "cleric"  ))  return GUILD_CLERIC;
   if (!str_prefix( name, "warrior" ))  return GUILD_WARRIOR;
   if (!str_prefix( name, "thief"   ))  return GUILD_THIEF;
   /* Monk and necromancer are guilds you are given rather than join,
      but SET and remort still have to be able to name them. The clerk
      refuses them on its own. */
   if (!str_prefix( name, "monk"    ))  return GUILD_MONK;
   if (!str_prefix( name, "necro"   ))  return GUILD_NECRO;
   if (!str_prefix( name, "none"    ))  return GUILD_NONE;
   if (!str_prefix( name, "any"     ))  return GUILD_ANY;

   return -1;
}
/*
 * The group a guild gives its members, or NULL where there is none.
 *
 * Monk and necromancer are classes that imply a guild rather than
 * guilds anyone joins, and they have no group of their own.
 */
const char *guild_group_name( int guild )
{
    switch ( guild )
    {
    case GUILD_MAGE:    return "mage guild";
    case GUILD_CLERIC:  return "cleric guild";
    case GUILD_THIEF:   return "thief guild";
    case GUILD_WARRIOR: return "warrior guild";
    }

    return NULL;
}

/* returns string of guild name */
char* get_guildname(int guild)
{
    if (guild == GUILD_NONE)    return "none";
    if (guild == GUILD_ANY)     return "any";
    if (guild == GUILD_MAGE)    return "mage";
    if (guild == GUILD_CLERIC)  return "cleric";
    if (guild == GUILD_WARRIOR) return "warrior";
    if (guild == GUILD_THIEF)   return "thief";
    if (guild == GUILD_MONK)    return "monk";
    if (guild == GUILD_NECRO)   return "necro";

    return NULL;
}


/* Castle name routines */
int castle_lookup (const char *name)
{
   if (!str_prefix( name, "none"	))  return CASTLE_NONE;
   if (!str_prefix( name, "Valhalla"	))  return CASTLE_VALHALLA;
   if (!str_prefix( name, "Horde"	))  return CASTLE_HORDE;
   if (!str_prefix( name, "Legion"	))  return CASTLE_LEGION;
   if (!str_prefix( name, "Forsaken"	))  return CASTLE_FORSAKEN;
   if (!str_prefix( name, "Consortium"	))  return CASTLE_CONSORTIUM;
   if (!str_prefix( name, "Outcast"	))  return CASTLE_OUTCAST;
   if (!str_prefix( name, "Rogue" 	))  return CASTLE_ROGUE;
   return -1;
}

char * get_castlename(int castle)
{
    if (castle == CASTLE_NONE)		return "none";
    if (castle == CASTLE_VALHALLA)	return "Valh";
    if (castle == CASTLE_HORDE)		return "Hord";
    if (castle == CASTLE_LEGION)	return "Legi";
    if (castle == CASTLE_FORSAKEN)	return "Fors";
    if (castle == CASTLE_CONSORTIUM)	return "Cons";
    if (castle == CASTLE_OUTCAST)	return "Outc";
    if (castle == CASTLE_ROGUE)		return "Rogu";

    return NULL;
}


/* for immunity, vulnerabiltiy, and resistant
   the 'globals' (magic and weapons) may be overriden
   three other cases -- wood, silver, and iron -- are checked in fight.c */

int check_immune(CHAR_DATA *ch, int dam_type)
{
    int immune;
    int bit;

    immune = IS_NORMAL;

    if (dam_type == DAM_NONE)
	return immune;

    if (dam_type <= 3)
    {
	if (IS_SET(ch->imm_flags,IMM_WEAPON))
	    immune = IS_IMMUNE;
	else if (IS_SET(ch->res_flags,RES_WEAPON))
	    immune = IS_RESISTANT;
	else if (IS_SET(ch->vuln_flags,VULN_WEAPON))
	    immune = IS_VULNERABLE;
    }
    else /* magical attack */
    {
	if (IS_SET(ch->imm_flags,IMM_MAGIC))
	    immune = IS_IMMUNE;
	else if (IS_SET(ch->res_flags,RES_MAGIC))
	    immune = IS_RESISTANT;
	else if (IS_SET(ch->vuln_flags,VULN_MAGIC))
	    immune = IS_VULNERABLE;
    }

    /* set bits to check -- VULN etc. must ALL be the same or this will fail */
    switch (dam_type)
    {
	case(DAM_BASH):         bit = IMM_BASH;         break;
	case(DAM_PIERCE):       bit = IMM_PIERCE;       break;
	case(DAM_SLASH):        bit = IMM_SLASH;        break;
	case(DAM_FIRE):         bit = IMM_FIRE;         break;
	case(DAM_COLD):         bit = IMM_COLD;         break;
	case(DAM_LIGHTNING):    bit = IMM_LIGHTNING;    break;
	case(DAM_ACID):         bit = IMM_ACID;         break;
	case(DAM_POISON):       bit = IMM_POISON;       break;
	case(DAM_NEGATIVE):     bit = IMM_NEGATIVE;     break;
	case(DAM_HOLY):         bit = IMM_HOLY;         break;
	case(DAM_ENERGY):       bit = IMM_ENERGY;       break;
	case(DAM_MENTAL):       bit = IMM_MENTAL;       break;
	case(DAM_DISEASE):      bit = IMM_DISEASE;      break;
	case(DAM_DROWNING):     bit = IMM_DROWNING;     break;
	case(DAM_LIGHT):        bit = IMM_LIGHT;        break;
	case(DAM_WIND):         bit = IMM_WIND;         break;
	default:                return immune;
    }

    if (IS_SET(ch->imm_flags,bit))
	immune = IS_IMMUNE;
    else if (IS_SET(ch->res_flags,bit))
	immune = IS_RESISTANT;
    else if (IS_SET(ch->vuln_flags,bit))
	immune = IS_VULNERABLE;

    return immune;
}


/*
 * The immortal full kit (owner, 2026-12-01). A character whose own level
 * is LEVEL_FULL_KIT (66, the level of SET) or more holds every skill and
 * spell in skill_table at 100%, whatever their class, guild or race:
 * grant_full_kit sets learned[] at login and when ADVANCE brings them
 * there, and every gate that would stop them using one asks this. By
 * level, never trust: a lower character trusted with staff commands
 * gets nothing, and nothing changes for anyone below 66. It is undone
 * below 66: grant_full_kit remembers what each skill it raised was, and
 * full_kit_revoke (abilities.c) puts it back -- ADVANCE down, remort,
 * and the login of a file somehow left below 66 with it.
 */
bool has_full_kit( const CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
        && ch->level >= LEVEL_FULL_KIT;
}

/* Whether ch is level enough for skill sn: their class's level for it
   (or, for a LEGACY pick, the level its past class had it at --
   class_skill_level, legacy.c), or the full kit. */
bool skill_level_reached( const CHAR_DATA *ch, int sn )
{
    if ( sn < 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
	return false;
    return has_full_kit( ch )
        || ch->level >= class_skill_level( ch, sn );
}

/* Whether the kit holds sn: a named skill_table row, not the reserved
   one. Effect-only rows (petrify: -1 for every class, 2026-12-01 crash)
   are no skill to hold: SKILLS indexed its lists by that -1. */
bool full_kit_skill( int sn )
{
    int cl;

    if ( sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
	return false;
    for ( cl = 0; cl < MAX_CLASS; cl++ )
	if ( skill_table[sn].skill_level[cl] >= 0 )
	    return true;
    return false;
}

/* Every named skill and spell at 100% for a character with the kit,
   remembering what each one raised was (kit_raised, kit_prior) the first
   time it raises it, so full_kit_revoke can put it back. A skill already
   at 100 is theirs and not marked. */
void grant_full_kit( CHAR_DATA *ch )
{
    int sn;

    if ( !has_full_kit( ch ) )
	return;
    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
    {
	if ( !full_kit_skill( sn ) || ch->pcdata->learned[sn] >= 100 )
	    continue;
	if ( !ch->pcdata->kit_raised[sn] )
	{
	    ch->pcdata->kit_raised[sn] = true;
	    ch->pcdata->kit_prior[sn] = (sh_int) UMAX( 0, ch->pcdata->learned[sn] );
	}
	ch->pcdata->learned[sn] = 100;
    }
}

/* Every skill was just wiped (remort, a guild switch): there is nothing
   of the kit's left to put back. */
void full_kit_forget( CHAR_DATA *ch )
{
    int sn;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
	return;
    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
	ch->pcdata->kit_raised[sn] = false;
	ch->pcdata->kit_prior[sn] = 0;
    }
}

/* for returning skill information */
int get_skill(const CHAR_DATA *ch, int sn)
{
    int skill;

    if (sn == -1) /* shorthand for level based skills */
    {
	skill = ch->level * 5 / 2;
    }

    else if (sn < -1 || sn > MAX_SKILL)
    {
	bug("Bad sn %d in get_skill.",sn);
	skill = 0;
    }

    else if (!IS_NPC(ch))
    {
	if ( !skill_level_reached( ch, sn ) )
	    skill = 0;
	else
	    skill = ch->pcdata->learned[sn];
    }

    else /* mobiles */
    {

	if (sn == gsn_sneak)
	    skill = ch->level * 2 + 20;

	if (sn == gsn_stealth)
	    skill = ch->level * 2 + 10;

	if (sn == gsn_second_attack
	&& (IS_SET(ch->act,ACT_WARRIOR) || IS_SET(ch->act,ACT_THIEF)))
	    skill = 10 + 3 * ch->level;

	else if (sn == gsn_third_attack && IS_SET(ch->act,ACT_WARRIOR))
	    skill = 4 * ch->level - 40;

	else if (sn == gsn_hand_to_hand)
	    skill = 40 + 2 * ch->level;

	else if (sn == gsn_trip && IS_SET(ch->off_flags,OFF_TRIP))
	    skill = 10 + 3 * ch->level;

	else if (sn == gsn_bash && IS_SET(ch->off_flags,OFF_BASH))
	    skill = 10 + 3 * ch->level;

	else if (sn == gsn_disarm
	     &&  (IS_SET(ch->off_flags,OFF_DISARM)
	     ||   IS_SET(ch->act,ACT_WARRIOR)
	     ||   IS_SET(ch->act,ACT_THIEF)))
	    skill = 20 + 3 * ch->level;

	else if (sn == gsn_berserk && IS_SET(ch->off_flags,OFF_BERSERK))
	    skill = 3 * ch->level;

	else if (sn == gsn_dual_wield)
	    skill = 20 + 3 * ch->level;

        else if ( sn == gsn_fatality)
	    skill = dice(1,ch->level/10);

	else if ( sn == gsn_destruction && ch->level > 19)
	    skill = dice(1,ch->level/10);

	else if( sn == gsn_crane_dance && ch->level > 25)
	   skill = 75;

	else if (sn == gsn_sword
	||  sn == gsn_dagger
	||  sn == gsn_spear
	||  sn == gsn_mace
	||  sn == gsn_axe
	||  sn == gsn_flail
	||  sn == gsn_whip
	||  sn == gsn_polearm
	||  sn == gsn_archery)
	    skill = 40 + 5 * ch->level / 2;

	else
	   skill = 0;
    }

    if (IS_AFFECTED(ch,AFF_BERSERK))
	skill -= ch->level / 2;

    return URANGE(0,skill,100);
}

/*
 * Staff never miss a chance-based skill (owner, 2026-11-10: "immortals
 * should never fail picking a lock or stealing or any skills that are
 * chance (except things like fatality)"). Level, not trust (owner,
 * 2026-11-10: a character trusted with staff commands below an
 * immortal's level rolls like anyone) -- the one rule here that does
 * not follow AGENTS.md's Permission Helpers; a mobile counts only while
 * an immortal is switched into it, judged by their own character.
 *
 * The roll is still made where it always was and passed in, so each
 * site keeps its own arithmetic (some read "<", some "<=" or ">") and
 * nothing changes for anybody else. Only the skill's own success roll
 * goes through these: refusals ("this lock cannot be picked") come
 * before it and still refuse, and an instant kill (fatality, a death
 * roll), a victim's saving throw and combat's hit, parry and dodge
 * rolls never do.
 */
bool skill_roll_sure( CHAR_DATA *ch )
{
    CHAR_DATA *who = ch;

    if ( ch == NULL )
	return false;
    /* A switched immortal is judged by their own character. */
    if ( IS_NPC(ch) )
    {
	if ( ch->desc == NULL || ch->desc->original == NULL )
	    return false;
	who = ch->desc->original;
    }
    /* By level, not trust (owner, 2026-11-10): a character trusted with
       staff commands below an immortal's level rolls like anyone. */
    return !IS_NPC(who) && who->level >= LEVEL_IMMORTAL;
}

/* A skill roll that landed -- or would have, for staff. A lucky player's
   miss now and then lands anyway (luck_skill_rescue; never said). */
bool skill_roll_landed( CHAR_DATA *ch, bool landed )
{
    return landed || skill_roll_sure( ch ) || luck_skill_rescue( ch );
}

/* A skill roll that missed -- never, for staff; now and then not, for the
   lucky. */
bool skill_roll_missed( CHAR_DATA *ch, bool missed )
{
    return missed && !skill_roll_sure( ch ) && !luck_skill_rescue( ch );
}

/* A skill the character never trained: their luck cannot stand in for it
   (review, Dec 4, 2026), so its callers fail it before the luck-backed
   roll above. Staff are the exception -- they never miss a skill's roll,
   trained or not (owner, 2026-11-10). */
bool skill_untrained( CHAR_DATA *ch, int learned )
{
    return learned <= 0 && !skill_roll_sure( ch );
}

/* for returning weapon information */
int get_weapon_sn(CHAR_DATA *ch)
{
    OBJ_DATA *wield;
    int sn;

    wield = get_eq_char( ch, WEAR_WIELD );
    if (wield == NULL || wield->item_type != ITEM_WEAPON)
	sn = gsn_hand_to_hand;
    else switch (wield->value[0])
    {
	default :               sn = -1;                break;
	case(WEAPON_SWORD):     sn = gsn_sword;         break;
	case(WEAPON_DAGGER):    sn = gsn_dagger;        break;
	case(WEAPON_SPEAR):     sn = gsn_spear;         break;
	case(WEAPON_MACE):      sn = gsn_mace;          break;
	case(WEAPON_AXE):       sn = gsn_axe;           break;
	case(WEAPON_FLAIL):     sn = gsn_flail;         break;
	case(WEAPON_WHIP):      sn = gsn_whip;          break;
	case(WEAPON_POLEARM):   sn = gsn_polearm;       break;
	case(WEAPON_BOW):       sn = gsn_archery;       break;
   }
   return sn;
}

int get_dual_sn(CHAR_DATA *ch)
{
    OBJ_DATA *wield;
    int sn;

    wield = get_eq_char( ch, WEAR_SHIELD );
    if (wield == NULL || wield->item_type != ITEM_WEAPON)
	return -1;

    switch (wield->value[0])
    {
	default :               sn = -1;                break;
	case(WEAPON_SWORD):     sn = gsn_sword;         break;
	case(WEAPON_DAGGER):    sn = gsn_dagger;        break;
	case(WEAPON_SPEAR):     sn = gsn_spear;         break;
	case(WEAPON_MACE):      sn = gsn_mace;          break;
	case(WEAPON_AXE):       sn = gsn_axe;           break;
	case(WEAPON_FLAIL):     sn = gsn_flail;         break;
	case(WEAPON_WHIP):      sn = gsn_whip;          break;
	case(WEAPON_POLEARM):   sn = gsn_polearm;       break;
	case(WEAPON_BOW):       sn = gsn_archery;       break;
   }
   return sn;
}

int get_weapon_skill(CHAR_DATA *ch, int sn)
{
     int skill;

     /* -1 is exotic */
    if (IS_NPC(ch))
    {
	if (sn == -1)
	    skill = 3 * ch->level;
	else if (sn == gsn_hand_to_hand)
	    skill = 40 + 2 * ch->level;
	else
	    skill = 40 + 5 * ch->level / 2;
    }

    else
    {
	if (sn == -1)
	    skill = 3 * ch->level;
	else
	    skill = ch->pcdata->learned[sn];
    }

    return URANGE(0,skill,100);
}


/* used to de-screw characters */
void reset_char(CHAR_DATA *ch)
{
     int loc,mod,stat;
     OBJ_DATA *obj;
     AFFECT_DATA *af;
     int i;
     bool fix_hit = false, fix_mana = false, fix_move = false;
     /* The maxima with every bonus taken off, made wide: what an earlier
        clamp carried is part of them (pool_max_adjust). */
     long long wide_hit, wide_mana, wide_move;

     if (IS_NPC(ch))
	return;

     wide_hit  = (long long) ch->max_hit  + ch->pool_carry[POOL_CARRY_HIT];
     wide_mana = (long long) ch->max_mana + ch->pool_carry[POOL_CARRY_MANA];
     wide_move = (long long) ch->max_move + ch->pool_carry[POOL_CARRY_MOVE];

    if (ch->pcdata->perm_hit == 0
    ||  ch->pcdata->perm_mana == 0
    ||  ch->pcdata->perm_move == 0
    ||  ch->pcdata->last_level == 0)
    {
    /* do a FULL reset */
	for (loc = 0; loc < MAX_WEAR; loc++)
	{
	    obj = get_eq_char(ch,loc);
	    if (obj == NULL)
		continue;
/* BB
	    if (!obj->enchanted)
*/
	    for ( af = obj->pIndexData->affected; af != NULL; af = af->next )
	    {
		mod = af->modifier;
		switch(af->location)
		{
		    case APPLY_SEX:     ch->sex = sh_int_clamp( (long long) ch->sex - mod );
					if (ch->sex < 0 || ch->sex >2)
					    ch->sex = IS_NPC(ch) ?
						0 :
						ch->pcdata->true_sex;
									break;
		    case APPLY_MANA:    wide_mana       -= mod;         break;
		    case APPLY_HIT:     wide_hit        -= mod;         break;
		    case APPLY_MOVE:    wide_move       -= mod;         break;
		}
	    }

	    for ( af = obj->affected; af != NULL; af = af->next )
	    {
		mod = af->modifier;
		switch(af->location)
		{
		    case APPLY_SEX:     ch->sex = sh_int_clamp( (long long) ch->sex - mod );         break;
		    case APPLY_MANA:    wide_mana       -= mod;         break;
		    case APPLY_HIT:     wide_hit        -= mod;         break;
		    case APPLY_MOVE:    wide_move       -= mod;         break;
		}
	    }
	}
	    for ( af = ch->affected; af != NULL; af = af->next )
	    {
		mod = af->modifier;
		switch(af->location)
		{
		    case APPLY_MANA:    wide_mana       -= mod;         break;
		    case APPLY_HIT:     wide_hit        -= mod;         break;
		    case APPLY_MOVE:    wide_move       -= mod;         break;
		}
	    }
	/* now reset the permanent stats -- from the maxima, unless what that
	   gives is not a body anyone could have. A remort used to leave the
	   maxima thousands below zero (spells stripped after the reset), and
	   the remort's last_level of 0 sends the next login through here,
	   which wrote the wreck into the permanent stats for good. Keep a
	   stored value that is still positive; failing that, start over. */
	{
	    int floor = ch->pcdata->num_remorts > 0
		      ? 200 * ch->pcdata->num_remorts : 20;
	    /* A remorted body starts at 200 per remort and only grows, so
	       anything under that is the same wreck at a smaller scale: a
	       spell worth less than the base, stripped after the reset. */
	    int least = ch->pcdata->num_remorts > 0 ? floor : 1;

	    if ( wide_hit >= least )
		ch->pcdata->perm_hit = (int) UMIN( wide_hit, (long long) POOL_MAX );
	    else
	    {
		fix_hit = true;
		if ( ch->pcdata->perm_hit < least )
		    ch->pcdata->perm_hit = floor;
	    }
	    if ( wide_mana >= least )
		ch->pcdata->perm_mana = (int) UMIN( wide_mana, (long long) POOL_MAX );
	    else
	    {
		fix_mana = true;
		if ( ch->pcdata->perm_mana < least )
		    ch->pcdata->perm_mana = floor;
	    }
	    if ( wide_move >= least )
		ch->pcdata->perm_move = (int) UMIN( wide_move, (long long) POOL_MAX );
	    else
	    {
		fix_move = true;
		if ( ch->pcdata->perm_move < least )
		    ch->pcdata->perm_move = floor;
	    }
	}
	if (ch->pcdata->true_sex < 0 || ch->pcdata->true_sex > 2) {
		if (ch->sex > 0 && ch->sex < 3)
		    ch->pcdata->true_sex        = ch->sex;
		else
		    ch->pcdata->true_sex        = 0;
	}
    }

    /* now restore the character to his/her true condition */
    for (stat = 0; stat < MAX_STATS; stat++)
	ch->mod_stat[stat] = 0;

    if (ch->pcdata->true_sex < 0 || ch->pcdata->true_sex > 2)
	ch->pcdata->true_sex = 0;
    ch->sex             = ch->pcdata->true_sex;
    ch->max_hit         = ch->pcdata->perm_hit;
    ch->max_mana        = ch->pcdata->perm_mana;
    ch->max_move        = ch->pcdata->perm_move;
    pool_carry_clear( ch );

    for (i = 0; i < 4; i++)
	ch->armor[i]    = 100;

    ch->hitroll         = 0;
    ch->damroll         = 0;
    ch->saving_throw    = 0;

    /* now start adding back the effects */
    for (loc = 0; loc < MAX_WEAR; loc++)
    {
	obj = get_eq_char(ch,loc);
	if (obj == NULL)
	    continue;
	for (i = 0; i < 4; i++)
	    ch->armor[i] -= apply_ac( obj, loc, i );
/*
	if (!obj->enchanted)
*/
	for ( af = obj->pIndexData->affected; af != NULL; af = af->next )
	{
	    mod = af->modifier;
	    switch(af->location)
	    {
		case APPLY_STR:         ch->mod_stat[STAT_STR]  += mod; break;
		case APPLY_DEX:         ch->mod_stat[STAT_DEX]  += mod; break;
		case APPLY_INT:         ch->mod_stat[STAT_INT]  += mod; break;
		case APPLY_WIS:         ch->mod_stat[STAT_WIS]  += mod; break;
		case APPLY_CON:         ch->mod_stat[STAT_CON]  += mod; break;
		case APPLY_LCK:         ch->mod_stat[STAT_LCK]  += mod; break;

		case APPLY_SEX:         ch->sex = sh_int_clamp( (long long) ch->sex + mod ); break;
		case APPLY_MANA:
		case APPLY_HIT:
		case APPLY_MOVE:        pool_max_adjust( ch, af->location, mod ); break;

		case APPLY_AC:
		    for (i = 0; i < 4; i ++)
			ch->armor[i] += mod;
		    break;
		case APPLY_HITROLL:     ch->hitroll             += mod; break;
		case APPLY_DAMROLL:     ch->damroll             += mod; break;

		case APPLY_SAVING_PARA:         ch->saving_throw += mod; break;
		case APPLY_SAVING_ROD:          ch->saving_throw += mod; break;
		case APPLY_SAVING_PETRI:        ch->saving_throw += mod; break;
		case APPLY_SAVING_BREATH:       ch->saving_throw += mod; break;
		case APPLY_SAVING_SPELL:        ch->saving_throw += mod; break;
	    }
	}

	for ( af = obj->affected; af != NULL; af = af->next )
	{
	    mod = af->modifier;
	    switch(af->location)
	    {
		case APPLY_STR:         ch->mod_stat[STAT_STR]  += mod; break;
		case APPLY_DEX:         ch->mod_stat[STAT_DEX]  += mod; break;
		case APPLY_INT:         ch->mod_stat[STAT_INT]  += mod; break;
		case APPLY_WIS:         ch->mod_stat[STAT_WIS]  += mod; break;
		case APPLY_CON:         ch->mod_stat[STAT_CON]  += mod; break;
		case APPLY_LCK:         ch->mod_stat[STAT_LCK]  += mod; break;

		case APPLY_SEX:         ch->sex = sh_int_clamp( (long long) ch->sex + mod ); break;
		case APPLY_MANA:
		case APPLY_HIT:
		case APPLY_MOVE:        pool_max_adjust( ch, af->location, mod ); break;

		case APPLY_AC:
		    for (i = 0; i < 4; i ++)
			ch->armor[i] += mod;
		    break;
		case APPLY_HITROLL:     ch->hitroll             += mod; break;
		case APPLY_DAMROLL:     ch->damroll             += mod; break;

		case APPLY_SAVING_PARA:         ch->saving_throw += mod; break;
		case APPLY_SAVING_ROD:          ch->saving_throw += mod; break;
		case APPLY_SAVING_PETRI:        ch->saving_throw += mod; break;
		case APPLY_SAVING_BREATH:       ch->saving_throw += mod; break;
		case APPLY_SAVING_SPELL:        ch->saving_throw += mod; break;
	    }
	}
    }

    /* now add back spell effects */
    for (af = ch->affected; af != NULL; af = af->next)
    {
	mod = af->modifier;
	switch(af->location)
	{
		case APPLY_STR:         ch->mod_stat[STAT_STR]  += mod; break;
		case APPLY_DEX:         ch->mod_stat[STAT_DEX]  += mod; break;
		case APPLY_INT:         ch->mod_stat[STAT_INT]  += mod; break;
		case APPLY_WIS:         ch->mod_stat[STAT_WIS]  += mod; break;
		case APPLY_CON:         ch->mod_stat[STAT_CON]  += mod; break;
		case APPLY_LCK:         ch->mod_stat[STAT_LCK]  += mod; break;

		case APPLY_SEX:         ch->sex = sh_int_clamp( (long long) ch->sex + mod ); break;
		case APPLY_MANA:
		case APPLY_HIT:
		case APPLY_MOVE:        pool_max_adjust( ch, af->location, mod ); break;

		case APPLY_AC:
		    for (i = 0; i < 4; i ++)
			ch->armor[i] += mod;
		    break;
		case APPLY_HITROLL:     ch->hitroll             += mod; break;
		case APPLY_DAMROLL:     ch->damroll             += mod; break;

		case APPLY_SAVING_PARA:         ch->saving_throw += mod; break;
		case APPLY_SAVING_ROD:          ch->saving_throw += mod; break;
		case APPLY_SAVING_PETRI:        ch->saving_throw += mod; break;
		case APPLY_SAVING_BREATH:       ch->saving_throw += mod; break;
		case APPLY_SAVING_SPELL:        ch->saving_throw += mod; break;
	}
    }

    /* make sure sex is RIGHT!!!! */
    if (ch->sex < 0 || ch->sex > 2)
	ch->sex = ch->pcdata->true_sex;

    /* Never above the maximum at load: a file written with a round
       effect's bonus on (Last Stand, before save_char_obj took it off)
       came back above it (review, 2026-12-01). */
    if ( ch->hit > ch->max_hit )
	ch->hit = ch->max_hit;
    if ( ch->mana > ch->max_mana )
	ch->mana = ch->max_mana;

    /* A pool rebuilt from a broken maximum starts full: its current value
       was thousands below zero with the maximum, and a character standing
       at -5515 of 200 is as stuck as one whose maximum is wrong. */
    if ( fix_hit || fix_mana || fix_move )
    {
	/* The file on disk is still the broken one: keep it, as it was,
	   before anything saves over it. */
	player_snapshot_milestone( ch, "repair", false );
	if ( fix_hit )  ch->hit  = ch->max_hit;
	if ( fix_mana ) ch->mana = ch->max_mana;
	if ( fix_move ) ch->move = ch->max_move;
	snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
	    "reset_char: %s's broken maxima rebuilt to %d/%d/%d.",
	    ch->name, ch->max_hit, ch->max_mana, ch->max_move );
	log_string( log_buf );
    }
}


/*
 * A warrior who took the warrior guild as well -- "W/W".
 *
 * skill_table can gate a skill by class but not by guild, and hero's
 * grip is meant for the double warrior only.  The trainers that teach it
 * are all warrior-guild, so in practice nobody else can pick it up, but
 * SET SKILL can hand out anything, and the grip should not work for
 * someone it was never meant for.
 */
bool is_warrior_warrior( const CHAR_DATA *ch )
{
    return !IS_NPC( ch )
        && ch->pcdata != NULL
        && ch->class == CLASS_WARRIOR
        && ch->pcdata->guild == GUILD_WARRIOR;
}


/*
 * Everything a character's class, guild and race are supposed to give
 * them.
 *
 * Each piece was granted in one place and never checked again, so a
 * grant missed at creation or remort was missed for good -- remorting
 * into a guild skipped the guild's own group, and the clerk who would
 * otherwise hand it over turns away anyone already in a guild.
 *
 * group_add only fills a gap, so this is safe to call as often as you
 * like and repairs a character who is short without touching one who
 * is not. Nothing here deducts: the points charged for a default group
 * are charged once, where the player chooses it.
 */
void apply_class_and_guild_skills( CHAR_DATA *ch )
{
    const char *guild_group;
    int i;

    if ( IS_NPC( ch ) || ch->pcdata == NULL )
        return;

    if ( ch->class < 0 || ch->class >= MAX_CLASS )
        return;

    group_add( ch, "rom basics", false );
    group_add( ch, class_table[ch->class].base_group, false );
    group_add( ch, class_table[ch->class].default_group, false );

    if ( ( guild_group = guild_group_name( ch->pcdata->guild ) ) != NULL )
        group_add( ch, guild_group, false );

    if ( ch->race >= 0 && ch->race < MAX_PC_RACE )
    {
        for ( i = 0; i < 5; i++ )
        {
            if ( pc_race_table[ch->race].skills[i] == NULL )
                break;
            group_add( ch, pc_race_table[ch->race].skills[i], false );
        }
    }

    apply_class_weapon_profs( ch );
}


/*
 * Give a character the weapon proficiencies their class is written to
 * have.
 *
 * A floor, not an assignment: practising a weapon past your class's
 * competence is meant to stick, and this runs on every load. Applying
 * it twice does nothing, which is what lets it double as the repair for
 * characters made while only do_remort granted these.
 */
void apply_class_weapon_profs( CHAR_DATA *ch )
{
    /* weapon_prof is written in WEAPON_* order. */
    sh_int *const prof_gsn[8] =
    {
        &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
        &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
    };
    int i;

    if ( IS_NPC( ch ) || ch->pcdata == NULL )
        return;

    if ( ch->class < 0 || ch->class >= MAX_CLASS )
        return;

    for ( i = 0; i < 8; i++ )
    {
        int sn      = *prof_gsn[i];
        int percent = class_table[ch->class].weapon_prof[i];

        if ( sn <= 0 || percent <= 0 )
            continue;

        if ( ch->pcdata->learned[sn] < percent )
            ch->pcdata->learned[sn] = (sh_int) percent;
    }
}


/*
 * Every W/W has the grip at 1%, whether they were made before it
 * existed or joined the guild five minutes ago.  It is what the class
 * combination is, not something to go and find.
 */
void grant_heros_grip( CHAR_DATA *ch )
{
    if ( !is_warrior_warrior( ch ) )
        return;

    if ( gsn_heros_grip <= 0 )
        return;

    if ( ch->pcdata->learned[gsn_heros_grip] < 1 )
        ch->pcdata->learned[gsn_heros_grip] = 1;
}


/*
 * Turn a flag argument into a bitmask.
 *
 * Accepts the letters area files and STAT use ("AGH"), optionally led by
 * `+' to add to what is there or `-' to take away, or a plain decimal for
 * anyone who has one. Returns false if the argument is neither.
 *
 * `current' is the field's present value, so the caller gets the finished
 * answer rather than having to combine it themselves and risk getting the
 * add and remove cases the wrong way round.
 */
bool flags_from_argument( const char *argument, int current, int *result )
{
    const char *p = argument;
    long parsed = 0;
    char mode = '=';

    if ( argument == NULL || result == NULL || argument[0] == '\0' )
        return false;

    if ( *p == '+' || *p == '-' )
        mode = *p++;

    if ( *p == '\0' )
        return false;

    if ( is_number( p ) )
    {
        /* Checked: "5abc" or a number past a long is refused, not misread. */
        if ( !parse_long( p, LONG_MIN, LONG_MAX, &parsed ) )
            return false;
    }
    else
    {
        for ( ; *p != '\0'; p++ )
        {
            if ( *p == ' ' )
                continue;
            if ( !isalpha( (unsigned char) *p ) )
                return false;
            parsed += flag_convert( *p );
        }
    }

    if ( mode == '+' )
        *result = current | (int) parsed;
    else if ( mode == '-' )
        *result = current & ~(int) parsed;
    else
        *result = (int) parsed;

    return true;
}


/*
 * Is victim shielded from ch by rank?
 *
 * The usual test is `get_trust(victim) >= get_trust(ch)', which at
 * MAX_LEVEL refuses an implementor acting on another implementor, because
 * 70 >= 70. That left a whole class of command unusable on the people most
 * likely to need it, so implementors are exempt.
 *
 * This answers rank only. Commands that should not be aimed at yourself
 * keep their own `victim == ch' guard.
 */
bool rank_protects( CHAR_DATA *ch, CHAR_DATA *victim )
{
    int mine, theirs;

    if ( ch == NULL || victim == NULL )
        return false;

    /* The founder outranks the creators he makes: they share trust 72,
       and a peer's exemption would let one demote or SET him. */
    if ( is_creator_founder( victim ) && !is_creator_founder( ch ) )
        return true;

    mine = get_trust( ch );
    theirs = get_trust( victim );

    /* The exemption is for peers and below: trust 71 and the creator
       stand above every implementor, and an implementor may not act on
       them. */
    if ( mine >= MAX_LEVEL )
        return theirs > mine;

    return theirs >= mine;
}


/*
 * The creator's rank (owner, 2026-10-22): trust LEVEL_CREATOR whatever
 * the level, through a switch too. Killuminati founded it and always
 * holds it; anyone else holds it while their saved Creator flag is set,
 * which only he grants or takes away (do_creator).
 */
bool is_creator( const CHAR_DATA *ch )
{
    if ( ch == NULL )
        return false;
    /* The website's stand-in for the creator, for its one command. */
    if ( ch == web_actor && web_actor_creator )
        return true;
    if ( ch->desc != NULL && ch->desc->original != NULL )
        ch = ch->desc->original;
    if ( IS_NPC(ch) )
        return false;
    return is_killuminati( ch )
        || ( ch->pcdata != NULL && ch->pcdata->creator );
}

/* The founder: the one creator nobody can unmake, and the only one who
   grants the rank. */
bool is_creator_founder( const CHAR_DATA *ch )
{
    if ( ch == NULL )
        return false;
    if ( ch->desc != NULL && ch->desc->original != NULL )
        ch = ch->desc->original;
    return is_killuminati( ch );
}

/*
 * The creator's own body, for the protections that come with the rank
 * (owner, 2026-10-22: tied to the creator, not to a name): he cannot
 * die, SLAY and FARSLAY turn back on whoever throws them, the divine
 * ward refuses fatalities and death rites, and his deaths leave no
 * snapshot. Not a mobile he has switched into -- that body can still be
 * slain, as it always could.
 */
bool is_creator_in_person( CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && is_creator( ch );
}


/*
 * Retrieve a character's trusted level for permission checking.
 */
int get_trust( const CHAR_DATA *ch )
{
    if ( ch->desc != NULL && ch->desc->original != NULL )
	ch = ch->desc->original;

    if ( is_creator( ch ) )
	return LEVEL_CREATOR;

    if ( ch->trust != 0 )
	return UMIN( ch->trust, LEVEL_TRUST_MAX );

    if ( IS_NPC(ch) && ch->level >= LEVEL_HERO )
	return LEVEL_HERO - 1;
    else
	return ch->level;
}


/*
 * Whether somebody is staff -- an immortal by LEVEL (owner, 2026-11-12:
 * "staff-only should ONLY apply to actual immortals level 60+", "let
 * trusted players act as mortals across the board"). Trust decides which
 * commands interpret() lets a character type, and the rank comparisons
 * of who may act on whom (rank_protects, TRUST, SNOOP); nothing else. A
 * mortal given trust is a mortal everywhere else: hurt, logged, quested,
 * paid achievements, deaf to the staff channels and blind to wizinvis.
 *
 * Read as the old trust test at LEVEL_IMMORTAL was, but by level: a switched
 * immortal is asked about their own character, a mobile on its own is
 * never staff (IS_IMMORTAL would call a level 60 mobile one), and the
 * creator keeps the rank whatever their level.
 */
bool is_staff( const CHAR_DATA *ch )
{
    if ( ch == NULL )
        return false;
    /* The website's stand-in for a staff member's character (comm.c). */
    if ( ch == web_actor )
        return true;
    if ( ch->desc != NULL && ch->desc->original != NULL )
        ch = ch->desc->original;
    if ( IS_NPC(ch) )
        return false;
    return ch->level >= LEVEL_IMMORTAL || is_creator( ch );
}

/*
 * The rank a staff-only view, channel or notice compares against: staff
 * keep their trust (get_trust), anybody else counts at their level, so a
 * trusted mortal hears, reads and sees what a mortal of that level does.
 * A mobile is answered as get_trust always answered it.
 */
int staff_trust( const CHAR_DATA *ch )
{
    const CHAR_DATA *who;

    if ( ch == NULL )
        return 0;
    if ( is_staff( ch ) )
        return get_trust( ch );
    who = ( ch->desc != NULL && ch->desc->original != NULL )
        ? ch->desc->original : ch;
    if ( IS_NPC(who) )
        return get_trust( ch );
    return UMIN( who->level, LEVEL_IMMORTAL - 1 );
}


/*
 * Retrieve a character's age.
 */
int get_age( CHAR_DATA *ch )
{
    return 17 + ( ch->played + (int) (current_time - ch->logon) ) / 72000;
}

/* command for retrieving stats */
static int stat_ceiling( CHAR_DATA *ch, int stat )
{
    int max;

    if (IS_NPC(ch) || ch->level > LEVEL_IMMORTAL)
	return MAX_STAT;

    max = pc_race_table[ch->race].max_stats[stat] + 4;

    if (class_table[ch->class].attr_prime == stat)
	max += 2;

    if ( ch->race == race_lookup("human"))
	max += 1;

    return UMIN(max,MAX_STAT);
}

int get_curr_stat( CHAR_DATA *ch, int stat )
{
    return URANGE(3,ch->perm_stat[stat] + ch->mod_stat[stat], stat_ceiling( ch, stat ));
}

/*
 * The stat a level is rolled against (owner, 2026-11-11: "buffs shouldn't
 * affect leveling, but gear should" -- and "i do want empower to boost XP
 * and leveling that was the design"): the permanent stat, what worn gear
 * lends it -- each piece's prototype affects and its own, exactly as
 * equip_char and reset_char apply them -- and what EMPOWER lends, staff's
 * or crafted. Nothing any other spell or potion lends, under the same
 * ceiling get_curr_stat keeps.
 */
int get_level_stat( CHAR_DATA *ch, int stat )
{
    static const int loc_of[MAX_STATS] =
	{ APPLY_STR, APPLY_INT, APPLY_WIS, APPLY_DEX, APPLY_CON, APPLY_LCK };
    OBJ_DATA *obj;
    AFFECT_DATA *paf;
    int gear = 0;

    if ( stat < 0 || stat >= MAX_STATS )
	return 3;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE )
	    continue;
	for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
	    if ( paf->location == loc_of[stat] )
		gear += paf->modifier;
	for ( paf = obj->affected; paf != NULL; paf = paf->next )
	    if ( paf->location == loc_of[stat] )
		gear += paf->modifier;
    }
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
	if ( paf->type == gsn_empower && paf->location == loc_of[stat] )
	    gear += paf->modifier;
    return URANGE(3, ch->perm_stat[stat] + gear, stat_ceiling( ch, stat ));
}

/* command for returning max training score */
int get_max_train( CHAR_DATA *ch, int stat )
{
    int max;

    if (IS_NPC(ch) || ch->level > LEVEL_IMMORTAL)
	return MAX_STAT;

    max = pc_race_table[ch->race].max_stats[stat];
    if (class_table[ch->class].attr_prime == stat) {
	if (ch->race == race_lookup("human"))
	   max += 3;
	else
	   max += 2;
    }

    return UMIN(max,MAX_STAT);
}

/*
 * The third remort doubles what a character can haul, in slots and in
 * weight alike. It sits below the fifth-remort branches, which lift the
 * limits altogether, so the ladder stays monotonic.
 */
static int remort_carry_multiplier( CHAR_DATA *ch )
{
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return 1;

    return ch->pcdata->num_remorts >= REMORTS_FOR_BIG_PACK ? 2 : 1;
}

int can_carry_n( CHAR_DATA *ch )
{
    int mult = !IS_NPC(ch) ? 3 : 1;

    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->carry_n_override > 0 )
	return ch->pcdata->carry_n_override;

    if ( !IS_NPC(ch) && ch->level >= LEVEL_IMMORTAL )
	return 3000;

    if (!IS_NPC(ch) && ch->pcdata->num_remorts >= 5)
        return 3000;

    if(IS_SET(ch->act2,ACT2_LYCANTH) )
       return ch->were_shape.can_carry * remort_carry_multiplier( ch ) * mult;

    if ( IS_NPC(ch) && IS_SET(ch->act, ACT_PET) )
	return 0;

    return ( MAX_WEAR +  2 * get_curr_stat(ch,STAT_DEX) + ch->level )
         * remort_carry_multiplier( ch ) * mult;
}

/*
 * The carry weight both branches of can_carry_w() arrive at.
 *
 * Every player carries half again what the stock formula allows, tripled
 * across the board (Dec 15, 2026) so dungeon loot and consumables don't
 * choke player inventories.
 */
static int carry_weight_base( CHAR_DATA *ch )
{
    int weight = str_app[get_curr_stat(ch,STAT_STR)].carry + ch->level * 5 / 2;

    if ( !IS_NPC(ch) )
    {
        weight += weight / 2;
        weight *= 3;
    }

    return weight;
}

int can_carry_w( CHAR_DATA *ch )
{
    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->carry_w_override > 0 )
	return ch->pcdata->carry_w_override;

    if ( !IS_NPC(ch) && ch->level >= LEVEL_IMMORTAL )
	return 3000000;

    if (!IS_NPC(ch) && ch->pcdata->num_remorts >= 5)
        return 3000000;

    if(IS_SET(ch->act2,ACT2_LYCANTH) )
      return carry_weight_base( ch ) * remort_carry_multiplier( ch );

    if ( IS_NPC(ch) && IS_SET(ch->act, ACT_PET) )
	return 0;

    return carry_weight_base( ch ) * remort_carry_multiplier( ch );
}


/*
 * See if a string is one of the names of an object.
 */

/*
 * An object named in more than one word: DROP POT PIE, EAT POT PIE
 * (players' logs, 2026-11-13: DROP POT PIE read "pot" alone, dropped six
 * potions before the pie, and said nothing of the word it ignored). The
 * whole of what was typed, trimmed; a quoted name as one_argument reads
 * it. is_name then wants every word to match.
 */
void object_phrase( const char *argument, char *out, size_t size )
{
    size_t len;

    while ( *argument == ' ' )
        argument++;
    if ( *argument == '\'' || *argument == '"' )
    {
        one_argument_const( argument, out );
        return;
    }
    toc_strlcpy( out, argument, size );
    len = strlen( out );
    while ( len > 0 && out[len - 1] == ' ' )
        out[--len] = '\0';
}

bool is_name ( const char *str, const char *namelist )
{
    char name[MAX_INPUT_LENGTH], part[MAX_INPUT_LENGTH];
    char list[MAX_STRING_LENGTH];
    char string[MAX_STRING_LENGTH];
    char *list_ptr, *string_ptr;

    strncpy( string, str, sizeof(string) - 1 );
    string[sizeof(string) - 1] = '\0';
    strncpy( list, namelist, sizeof(list) - 1 );
    list[sizeof(list) - 1] = '\0';

    string_ptr = string;
    /* we need ALL parts of string to match part of namelist */
    for ( ; ; )  /* start parsing string */
    {
        string_ptr = one_argument(string_ptr,part);

        if (part[0] == '\0' )
            return true;

	/* check to see if this is part of namelist */
        list_ptr = list;
        for ( ; ; )  /* start parsing namelist */
        {
            list_ptr = one_argument(list_ptr,name);
            if (name[0] == '\0')  /* this name was not found */
                return false;

            if (!str_cmp(string,name))
                return true; /* full pattern match */

            if (!str_prefix(part,name))
                break;
        }
    }
}

/* where abbrs don't work */
bool is_full_name ( char *str, char *namelist )
{
    char name[MAX_INPUT_LENGTH], part[MAX_INPUT_LENGTH];
    char *list, *string;


    string = str;
    /* we need ALL parts of string to match part of namelist */
    for ( ; ; )  /* start parsing string */
    {
	str = one_argument(str,part);

	if (part[0] == '\0' )
	    return true;

	/* check to see if this is part of namelist */
	list = namelist;
	for ( ; ; )  /* start parsing namelist */
	{
	    list = one_argument(list,name);
	    if (name[0] == '\0')  /* this name was not found */
		return false;

	    if (!str_cmp(string,name))
		return true; /* full pattern match */

	    if (!str_cmp(part,name))
		break;
	}
    }
}


/* An affect a save leaves out: a round affect (it lasts seconds) and a
   worn set's bonus (the next login makes it again from what is worn, if
   the set's tier is still met; dungeon_sets.c). save.c skips writing one,
   and the bits only it gives are left out of AfBy with it -- a set's
   detect invis or flying written there came back for good (review,
   Dec 4, 2026). */
bool affect_is_unsaved( const AFFECT_DATA *paf )
{
    return paf->rounds > 0
        || ( gsn_dungeon_set > 0 && paf->type == gsn_dungeon_set );
}

/* Every affect bit the race, the spells (but unsaved affects when
   skip_rounds) and the worn gear give. */
static void granted_affect_bits( CHAR_DATA *ch, bool skip_rounds,
                                 int *primary, int *secondary )
{
    AFFECT_DATA *paf;
    OBJ_DATA *obj;
    int restore_primary = 0;
    int restore_secondary = 0;

    restore_primary |= (int)race_table[ch->race].aff;

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
    {
        if ( skip_rounds && affect_is_unsaved( paf ) )
            continue;
        restore_primary |= paf->bitvector;
        restore_secondary |= paf->bitvector2;
    }

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc == WEAR_NONE )
            continue;

        if ( obj->pIndexData != NULL )
            for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
            {
                restore_primary |= paf->bitvector;
                restore_secondary |= paf->bitvector2;
            }

        for ( paf = obj->affected; paf != NULL; paf = paf->next )
        {
            restore_primary |= paf->bitvector;
            restore_secondary |= paf->bitvector2;
        }

        if ( IS_OBJ_STAT(obj, ITEM_ADD_AFFECT) )
        {
            if ( IS_OBJ_STAT2(obj, ITEM2_ADD_INVIS) )
                restore_primary |= AFF_INVISIBLE;
            if ( IS_OBJ_STAT2(obj, ITEM2_ADD_DETECT_INVIS) )
                restore_primary |= AFF_DETECT_INVIS;
            if ( IS_OBJ_STAT2(obj, ITEM2_ADD_FLY) )
                restore_primary |= AFF_FLYING;
        }
    }

    *primary = restore_primary;
    *secondary = restore_secondary;
}

static void restore_character_affect_bits( CHAR_DATA *ch,
                                           int primary_bits,
                                           int secondary_bits )
{
    int restore_primary, restore_secondary;

    if ( ch == NULL )
        return;
    granted_affect_bits( ch, false, &restore_primary, &restore_secondary );
    SET_BIT( ch->affected_by, restore_primary & primary_bits );
    SET_BIT( ch->affected_by2, restore_secondary & secondary_bits );
}

/*
 * The affect bits a save writes (AfBy, AfBy2; players and pets). A round
 * affect is never saved (save.c), so a bit only it gives is left out too:
 * written, it came back with nothing to take it off -- a save mid-
 * hamstring left AFF2_HOLD for good, and the character never fled again
 * (review, 2026-12-01). So with a worn set's bonus (affect_is_unsaved).
 * A bit the race, the mobile's own index, the worn gear or a saved
 * affect also gives is kept.
 */
void affect_bits_for_save( CHAR_DATA *ch, int *primary, int *secondary )
{
    AFFECT_DATA *paf;
    int round_primary = 0, round_secondary = 0, keep_primary, keep_secondary;

    *primary = ch->affected_by;
    *secondary = ch->affected_by2;
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( affect_is_unsaved( paf ) )
        {
            round_primary |= paf->bitvector;
            round_secondary |= paf->bitvector2;
        }
    if ( round_primary == 0 && round_secondary == 0 )
        return;
    granted_affect_bits( ch, true, &keep_primary, &keep_secondary );
    if ( IS_NPC(ch) && ch->pIndexData != NULL )
    {
        keep_primary |= (int) ch->pIndexData->affected_by;
        keep_secondary |= (int) ch->pIndexData->affected_by2;
    }
    *primary &= ~( round_primary & ~keep_primary );
    *secondary &= ~( round_secondary & ~keep_secondary );
}

/* Every bit the race, the spells and the worn gear give, put back after
   something has cleared them all -- a death. */
void reapply_innate_affects( CHAR_DATA *ch )
{
    restore_character_affect_bits( ch, -1, -1 );
}

/*
 * A rider who is moved, or dies, where the mount does not follow is no
 * longer riding: both flags come down. Clearing only the rider's left the
 * mount "ridden" -- hidden from the room and unable to move.
 */
void release_mount( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
	return;
    if ( ch->pet != NULL )
	ch->pet->ridden = false;
    ch->pcdata->mounted = false;
}

/*
 * A maximum pool moved by a bonus (review, 2026-11-12). The sum is made
 * wide -- the stored value, what an earlier clamp carried, the change --
 * and the stored value held to [POOL_FLOOR, POOL_MAX]; whatever lies past
 * the bound is carried, so taking the bonus off later gives back exactly
 * the value before it went on, in any order. Multiplication was already
 * wide (pool_scale); additions were not, and a SET under a standing
 * TITANIC let the boost come off a base it never went on, leaving the
 * maximum hundreds of millions below zero.
 */
static long long *pool_max_slot( CHAR_DATA *ch, int location, int **max )
{
    switch ( location )
    {
    case APPLY_HIT:  *max = &ch->max_hit;  return &ch->pool_carry[POOL_CARRY_HIT];
    case APPLY_MANA: *max = &ch->max_mana; return &ch->pool_carry[POOL_CARRY_MANA];
    case APPLY_MOVE: *max = &ch->max_move; return &ch->pool_carry[POOL_CARRY_MOVE];
    }
    *max = NULL;
    return NULL;
}

void pool_max_adjust( CHAR_DATA *ch, int location, long long mod )
{
    long long *carry, wide, stored;
    int *max;

    if ( ch == NULL || ( carry = pool_max_slot( ch, location, &max ) ) == NULL )
        return;
    wide   = (long long) *max + *carry + mod;
    stored = wide > POOL_MAX ? POOL_MAX : wide < POOL_FLOOR ? POOL_FLOOR : wide;
    *max   = (int) stored;
    *carry = wide - stored;
}

/* A maximum set outright from its base: nothing earlier is carried. */
void pool_carry_clear( CHAR_DATA *ch )
{
    if ( ch == NULL )
        return;
    ch->pool_carry[POOL_CARRY_HIT]  = 0;
    ch->pool_carry[POOL_CARRY_MANA] = 0;
    ch->pool_carry[POOL_CARRY_MOVE] = 0;
}

/*
 * SET HP/MANA/END: a player's base becomes `value` and the maximum that
 * base with every bonus still on them -- worn gear, as reset_char counts
 * it, and their spells -- so a bonus that comes off later comes off what
 * it went on. It used to set the maximum alone, under the bonuses: SET
 * HP 100 under a TITANIC of 800 million, and the TITANIC's end left the
 * maximum at -799,999,900. A mobile has no base: its maximum is the value.
 */
void pool_set_base( CHAR_DATA *ch, int location, int value )
{
    long long *carry;
    AFFECT_DATA *af;
    OBJ_DATA *obj;
    int *max;
    int loc;

    if ( ch == NULL || ( carry = pool_max_slot( ch, location, &max ) ) == NULL )
        return;
    *max = value;
    *carry = 0;
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    if ( location == APPLY_HIT )       ch->pcdata->perm_hit  = value;
    else if ( location == APPLY_MANA ) ch->pcdata->perm_mana = value;
    else                               ch->pcdata->perm_move = value;
    for ( loc = 0; loc < MAX_WEAR; loc++ )
    {
        if ( ( obj = get_eq_char( ch, loc ) ) == NULL )
            continue;
        for ( af = obj->pIndexData->affected; af != NULL; af = af->next )
            if ( af->location == location )
                pool_max_adjust( ch, location, af->modifier );
        for ( af = obj->affected; af != NULL; af = af->next )
            if ( af->location == location )
                pool_max_adjust( ch, location, af->modifier );
    }
    for ( af = ch->affected; af != NULL; af = af->next )
        if ( af->location == location )
            pool_max_adjust( ch, location, af->modifier );
}

/*
 * Above zero while a player's things leave the game with them
 * (extract_obj_player): taking off a strength item then must not make
 * affect_modify drop the wielded weapon into the room. It put a copy of a
 * weapon the file still holds on the floor at a quit, and for a copy loaded
 * from a file and never placed -- a refused login, an offline command --
 * into no room at all, which crashed (fuzzing, 2026-11-12).
 */
static int unequip_leaving;

/*
 * Apply or remove an affect to a character.
 */
/*
 * An immunity an affect or a worn object gave goes when that source does --
 * but only the bits nothing else still gives (review, 2026-11-22). It was a
 * bare REMOVE_BIT, so an iron skin that drew piercing took a mobile's own
 * piercing immunity with it for good when it wore off (mobiles cast iron
 * skin too), a baura falling under a standing dominion shield took the
 * shield's magic immunity, and a ring of immunity taken off took its twin's.
 * What still gives a bit: the character's own -- a player's race (imm_flags
 * is never saved; a login is the race plus the affects), a mobile's
 * prototype -- any other affect, and anything worn, as equip_char applies
 * it, and the Hero Quest (on_quest: magic). `leaving` is the affect going:
 * affect_remove asks while it is still linked, so one occurrence of that
 * pointer is passed over; unequip_char asks after the object is off, so a
 * worn twin sharing its prototype's affect is still counted.
 * immunity_sources is that list, and immunity_rebuild sets it at load.
 */
long immunity_sources( CHAR_DATA *ch, const AFFECT_DATA *leaving )
{
    long still = 0;
    bool skipped = false;
    AFFECT_DATA *af;
    OBJ_DATA *obj;

    if ( IS_NPC(ch) )
        still |= ch->pIndexData != NULL ? ch->pIndexData->imm_flags : 0;
    else if ( ch->race >= 0 && race_table[ch->race].name != NULL )
        still |= race_table[ch->race].imm;
    /* The Hero Quest (special.c): immune to magic while it lasts. */
    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->on_quest )
        still |= IMM_MAGIC;
    for ( af = ch->affected; af != NULL; af = af->next )
    {
        if ( af == leaving && !skipped )
        {
            skipped = true;
            continue;
        }
        if ( af->location == APPLY_IMMUNITY )
            still |= (long)(unsigned short) af->modifier;
    }
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc == WEAR_NONE )
            continue;
        for ( af = obj->pIndexData->affected; af != NULL; af = af->next )
            if ( af->location == APPLY_IMMUNITY )
                still |= (long)(unsigned short) af->modifier;
        for ( af = obj->affected; af != NULL; af = af->next )
            if ( af->location == APPLY_IMMUNITY )
                still |= (long)(unsigned short) af->modifier;
    }
    return still;
}

void immunity_lift( CHAR_DATA *ch, long bits, const AFFECT_DATA *leaving )
{
    REMOVE_BIT( ch->imm_flags, bits & ~immunity_sources( ch, leaving ) );
}

/*
 * At load, every source gives its immunity again (review, 2026-11-22). A
 * player's imm_flags is never saved, and fread_char links saved affects
 * straight onto the character, never through affect_modify, and puts worn
 * objects on without equip_char -- so an iron skin that had drawn slashing
 * came back from a reconnect listed by AFFECTS and immune to nothing, and
 * the Hero Quest's magic was gone. Only adds: what the loader already set
 * (the race's) stays.
 */
void immunity_rebuild( CHAR_DATA *ch )
{
    if ( ch != NULL )
        SET_BIT( ch->imm_flags, immunity_sources( ch, NULL ) );
}

void affect_modify( CHAR_DATA *ch, AFFECT_DATA *paf, bool fAdd )
{
    OBJ_DATA *wield;
    int mod,i;

    mod = paf->modifier;

    if ( fAdd )
    {
	if(paf->bitvector != 0)
	  SET_BIT( ch->affected_by, paf->bitvector );
	else
	  SET_BIT( ch->affected_by2, paf->bitvector2 );
    }
    else
    {
	if(paf->bitvector != 0)
	  REMOVE_BIT( ch->affected_by, paf->bitvector );
	else
	  REMOVE_BIT( ch->affected_by2, paf->bitvector2 );
	mod = 0 - mod;
    }

    switch ( paf->location )
    {
    default:
	bug( "Affect_modify: unknown location %d.", paf->location );
	return;

    case APPLY_NONE:                                            break;
    case APPLY_STR:           ch->mod_stat[STAT_STR]    += mod; break;
    case APPLY_DEX:           ch->mod_stat[STAT_DEX]    += mod; break;
    case APPLY_INT:           ch->mod_stat[STAT_INT]    += mod; break;
    case APPLY_WIS:           ch->mod_stat[STAT_WIS]    += mod; break;
    case APPLY_CON:           ch->mod_stat[STAT_CON]    += mod; break;
    case APPLY_LCK:           ch->mod_stat[STAT_LCK]    += mod; break;
    case APPLY_SEX:
	ch->sex = sh_int_clamp( (long long) ch->sex + mod );
	/* An affect that wears off after the base sex was changed under
	   it lands outside 0..2; the base is the honest answer then. */
	if ( ch->sex < 0 || ch->sex > 2 )
	    ch->sex = ( IS_NPC(ch) || ch->pcdata == NULL )
	            ? 0 : ch->pcdata->true_sex;
	break;
    case APPLY_CLASS:                                           break;
    case APPLY_LEVEL:                                           break;
    case APPLY_AGE:                                             break;
    case APPLY_HEIGHT:                                          break;
    case APPLY_WEIGHT:                                          break;
    case APPLY_MANA:
    case APPLY_HIT:
    case APPLY_MOVE:
	pool_max_adjust( ch, paf->location,
	                 fAdd ? (long long) paf->modifier : -(long long) paf->modifier );
	break;
    case APPLY_GOLD:                                            break;
    case APPLY_EXP:
        if ( !IS_NPC(ch) )
            ch->pcdata->exp_bonus += mod;
        break;
    case APPLY_AC:
	for (i = 0; i < 4; i ++)
	    ch->armor[i] += mod;
	break;
    case APPLY_HITROLL:       ch->hitroll               += mod; break;
    case APPLY_DAMROLL:       ch->damroll               += mod; break;
    case APPLY_SAVING_PARA:   ch->saving_throw          += mod; break;
    case APPLY_SAVING_ROD:    ch->saving_throw          += mod; break;
    case APPLY_SAVING_PETRI:  ch->saving_throw          += mod; break;
    case APPLY_SAVING_BREATH: ch->saving_throw          += mod; break;
    case APPLY_SAVING_SPELL:  ch->saving_throw          += mod; break;
    case APPLY_IMMUNITY:
	if (fAdd) SET_BIT(ch->imm_flags, (long)(unsigned short)paf->modifier);
	else      immunity_lift( ch, (long)(unsigned short)paf->modifier, paf );
	break;
    }

    /*
     * Check for weapon wielding.
     * Guard against recursion (for weapons with affects).
     */
    if (get_curr_stat(ch,STAT_STR) < 6)
    {
    if ( !IS_NPC(ch) && ( wield = get_eq_char( ch, WEAR_WIELD ) ) != NULL
    &&   get_obj_weight(wield) > str_app[get_curr_stat(ch,STAT_STR)].wield )
    {
	static int depth;

	if ( depth == 0 && unequip_leaving == 0 && ch->in_room != NULL )
	{
	    depth++;
	    act( "You drop $p.", ch, wield, NULL, TO_CHAR );
	    act( "$n drops $p.", ch, wield, NULL, TO_ROOM );
	    obj_from_char( wield );
	    obj_to_room( wield, ch->in_room );
            log_string("Low strength drop of weapon.");
	    depth--;
	}
    }
    }
    return;
}


/*
 * Give an affect to a char.
 */
void affect_to_char( CHAR_DATA *ch, AFFECT_DATA *paf )
{
    AFFECT_DATA *paf_new;
    char buf[1000];


    paf_new             = new_affect();
    paf_new->location       =  paf->location;
    paf_new->modifier       =  paf->modifier;
    paf_new->type           =  paf->type;
    paf_new->duration       =  paf->duration;
    paf_new->bitvector      =  paf->bitvector;
    paf_new->bitvector2     =  paf->bitvector2;
    /* The caster's level too: dispel and cancellation read it, and every
       affect given this way had level 0 (review, Dec 4, 2026). */
    paf_new->level          =  paf->level;
    if ((paf_new->bitvector != 0) && (paf_new->bitvector2 != 0)) {
      snprintf(buf, sizeof(buf), "Trying to add: %s AND %s as bitvectors to %s\n\r",
               affect_bit_name(paf_new->bitvector),
               affect_bit_name(paf_new->bitvector2),
               ch->name);
      log_string(buf);
      send_to_char("Something went wrong, it got logged, report to wiz\n\r",ch);
      send_to_char("So we know we have to debug.\n\r",ch);
      free_affect( paf_new );   /* refused: not leaked */
      return;
    }
    paf_new->next       = ch->affected;
    ch->affected        = paf_new;

    affect_modify( ch, paf_new, true );
    return;
}

/* give an affect to an object */
void affect_to_obj(OBJ_DATA *obj, AFFECT_DATA *paf)
{
    AFFECT_DATA *paf_new;
    char buf[1000];


    paf_new             = new_affect();
    paf_new->location       =  paf->location;
    paf_new->modifier       =  paf->modifier;
    paf_new->type           =  paf->type;
    paf_new->duration       =  paf->duration;
    paf_new->bitvector      =  paf->bitvector;
    paf_new->bitvector2     =  paf->bitvector2;
    /* The caster's level too: dispel and cancellation read it, and every
       affect given this way had level 0 (review, Dec 4, 2026). */
    paf_new->level          =  paf->level;
    if ((paf_new->bitvector != 0) && (paf_new->bitvector2 != 0)) {
      snprintf(buf, sizeof(buf), "Trying to add: %s AND %s as bitvectors to object %s\n\r",
               affect_bit_name(paf_new->bitvector),
               affect_bit_name(paf_new->bitvector2),
               obj->name);
      log_string(buf);
      free_affect( paf_new );   /* refused: not leaked */
      return;
    }
    paf_new->next       = obj->affected;
    obj->affected       = paf_new;

    return;

}


/*
 * Remove an affect from a char.
 */
void affect_remove( CHAR_DATA *ch, AFFECT_DATA *paf )
{
    int removed_primary = paf != NULL ? paf->bitvector : 0;
    int removed_secondary = paf != NULL ? paf->bitvector2 : 0;

    if ( ch->affected == NULL )
    {

        crash_prot++;

	bug( "Affect_remove: no affect.", 0 );
        if (crash_prot > 10)
        {
            bug( "Affect remove failed 10 times, giving up.", 0 );
            crash_prot = 0;
            return;
        }
	return;
    }


    affect_modify( ch, paf, false );

    crash_prot = 0;

    if ( paf == ch->affected )
    {
	ch->affected    = paf->next;
    }
    else
    {
	AFFECT_DATA *prev;

	for ( prev = ch->affected; prev != NULL; prev = prev->next )
	{
	    if ( prev->next == paf )
	    {
		prev->next = paf->next;
		break;
	    }
	}

	if ( prev == NULL )
	{
	    bug( "Affect_remove: cannot find paf.", 0 );
	    return;
	}
    }
    free_affect(paf);
    restore_character_affect_bits( ch, removed_primary, removed_secondary );
    return;

}

void affect_remove_obj( OBJ_DATA *obj, AFFECT_DATA *paf)
{
    CHAR_DATA *wearer = obj != NULL ? obj->carried_by : NULL;
    int removed_primary = paf != NULL ? paf->bitvector : 0;
    int removed_secondary = paf != NULL ? paf->bitvector2 : 0;

    if ( obj->affected == NULL )
    {
	bug( "Affect_remove_object: no affect.", 0 );
	return;
    }

    if (obj->carried_by != NULL && obj->wear_loc != -1)
	affect_modify( obj->carried_by, paf, false );

    if ( paf == obj->affected )
    {
	obj->affected    = paf->next;
    }
    else
    {
	AFFECT_DATA *prev;

	for ( prev = obj->affected; prev != NULL; prev = prev->next )
	{
	    if ( prev->next == paf )
	    {
		prev->next = paf->next;
		break;
	    }
	}

	if ( prev == NULL )
	{
	    bug( "Affect_remove_object: cannot find paf.", 0 );
	    return;
	}
    }
    free_affect(paf);
    if ( wearer != NULL )
        restore_character_affect_bits( wearer, removed_primary,
                                       removed_secondary );
    return;

}


/*
 * Strip all affects of a given sn.
 */
void affect_strip( CHAR_DATA *ch, int sn )
{
    AFFECT_DATA *paf;
    AFFECT_DATA *paf_next;

    for ( paf = ch->affected; paf != NULL; paf = paf_next )
    {
	paf_next = paf->next;
	if ( paf->type == sn )
	    affect_remove( ch, paf );
    }

    return;
}


/*
 * Return true if a char is affected by a spell.
 */
bool is_affected( CHAR_DATA *ch, int sn )
{
    AFFECT_DATA *paf;

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
    {
	if ( paf->type == sn )
	    return true;
    }

    return false;
}


/*
 * Add or enhance an affect.
 */
void affect_join( CHAR_DATA *ch, AFFECT_DATA *paf )
{
    AFFECT_DATA *paf_old;
bool found __attribute__((unused));

    found = false;
    for ( paf_old = ch->affected; paf_old != NULL; paf_old = paf_old->next )
    {
	if ( paf_old->type == paf->type )
	{
	    paf->level = sh_int_clamp( ( paf->level + paf_old->level ) / 2 );
	    paf->duration = sh_int_clamp( paf->duration + paf_old->duration );
	    paf->modifier += paf_old->modifier;
	    affect_remove( ch, paf_old );
	    break;
	}
    }

    affect_to_char( ch, paf );
    return;
}

/*
 * Put a mob in an object!
 */
void char_to_obj( CHAR_DATA *ch, OBJ_DATA *obj)
{

   if(ch->in_room != NULL)
      char_from_room(ch);
   SET_OBJ_REF( ch, in_object, obj );
   SET_CHAR_REF( obj, trapped, ch );

}

/*
 * Is a character really standing in the room it names? One loaded from a
 * player file -- the copy a name prompt holds, an offline load -- has
 * in_room set and was never put there (see char_from_room).
 */
static bool captive_carrier_placed( CHAR_DATA *ch )
{
    CHAR_DATA *rch;

    if ( ch == NULL || ch->in_room == NULL )
        return false;
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( rch == ch )
            return true;
    return false;
}

/*
 * The room a bottle opened in play lets its creature out into: where the
 * bottle lies, or where whoever holds it -- at any depth of containers --
 * really stands. NULL for a stash, a copy loaded from a file, or anything
 * else not in the world.
 */
static ROOM_INDEX_DATA *captive_release_room( OBJ_DATA *obj )
{
    int depth;

    for ( depth = 0; obj != NULL && depth < 64; depth++ )
    {
        if ( obj->in_room != NULL )
            return obj->in_room;
        if ( obj->carried_by != NULL )
            return captive_carrier_placed( obj->carried_by )
                 ? obj->carried_by->in_room : NULL;
        obj = obj->in_obj;
    }
    return NULL;
}

/*
 * The bottle is being destroyed, not opened (review, 2026-11-12): a
 * character leaving the game, the copy a name prompt or an offline load
 * made and frees, a snapshot read aside, a bottle junked or purged. What
 * it holds goes with it and is never set loose: the file still says
 * "Trap", and letting it out made one more creature in the world every
 * time the name was typed at the prompt. Only char_from_obj, from an act
 * of play that opens the bottle, releases one.
 */
void captive_dispose( OBJ_DATA *obj )
{
    CHAR_DATA *mob;

    if ( obj == NULL || ( mob = obj->trapped ) == NULL )
        return;

    SET_CHAR_REF( obj, trapped, NULL );
    if ( mob->in_object == obj )
        SET_OBJ_REF( mob, in_object, NULL );

    if ( !IS_NPC(mob) )
    {
        /* Nothing bottles a player; if anything did, they are set down
           at the altar, as extract_char does. */
        if ( mob->in_room == NULL && get_room_index( ROOM_VNUM_ALTAR ) != NULL )
            char_to_room( mob, get_room_index( ROOM_VNUM_ALTAR ) );
        return;
    }

    if ( mob->in_room == NULL )
    {
        ROOM_INDEX_DATA *limbo = get_room_index( ROOM_VNUM_LIMBO );

        if ( limbo == NULL )
            return;
        char_to_room( mob, limbo );
    }
    extract_char( mob, true );
}

/*
 * Ok, let the poor guy out: a bottle opened in play (OPEN, a genie's
 * lever, a bottle that shatters with age). Where it cannot be let out --
 * a stash, a copy loaded from a file -- it goes with the bottle.
 */
void char_from_obj( OBJ_DATA *obj )
{
    ROOM_INDEX_DATA *room;
    CHAR_DATA *mob;

    if ( obj->trapped == NULL )
    {
        bug( "Char_from_obj: trapped is NULL.", 0 );
        return;
    }

    if ( ( room = captive_release_room( obj ) ) == NULL )
    {
        captive_dispose( obj );
        return;
    }

    mob = obj->trapped;
    SET_CHAR_REF( obj, trapped, NULL );
    SET_OBJ_REF( mob, in_object, NULL );
    char_to_room( mob, room );
}
/*
 * Move a char out of a room.
 */
void char_from_room( CHAR_DATA *ch )
{
    OBJ_DATA *obj;
    CHAR_DATA *rch;

    if ( ch->in_room == NULL )
    {
	bug( "Char_from_room: NULL.", 0 );
	return;
    }

    /* A character loaded straight from a player file -- GRANTPSI, UNDENY,
       a stash reached across linked characters -- has in_room set and was
       never put in the room. Taking them out lowered counts they never
       raised: an area's player count went below zero, and an area that
       thinks it is empty resets with players in it -- Hyrule resealed its
       bomb walls behind them (2026-10-04). Only someone really here is
       taken out. */
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
	if ( rch == ch )
	    break;
    if ( rch == NULL )
    {
	ch->in_room      = NULL;
	ch->next_in_room = NULL;
	return;
    }

    /* Moving is the one thing that breaks a meld, and this is every way
       a character leaves a room -- walking, a portal, a recall, being
       dragged. After the null check, because breaking it speaks to the
       room. */
    ch->last_room_vnum = ch->in_room->vnum;
    /* The Blue Candle flares once a room; a new room, a new flame. */
    if ( !IS_NPC(ch) && ch->pcdata != NULL )
	ch->pcdata->hyrule_candle_room = 0;

    shadowmeld_break( ch, "You step out of the shadows." );
    oracle_on_char_from_room( ch );
    /* Leaving the room ends a disguise and a smoke cloud's hold on you,
       however you go (abilities_trick.c). */
    trick_left_room( ch );

    /* Leaving the training yard mid-run abandons the run and puts
       your hit points back now, while you are still standing in it:
       a snapshot carried out of the yard could be cashed in later. */
    dummy_left_yard( ch );

    if ( !IS_NPC(ch) )
	--ch->in_room->area->nplayer;

    if ( ( obj = get_eq_char( ch, WEAR_LIGHT ) ) != NULL
    &&   obj->item_type == ITEM_LIGHT
    &&   obj->value[2] != 0
    &&   ch->in_room->light > 0 )
	--ch->in_room->light;

    if ( ch == ch->in_room->people )
    {
	ch->in_room->people = ch->next_in_room;
    }
    else
    {
	CHAR_DATA *prev;

	for ( prev = ch->in_room->people; prev; prev = prev->next_in_room )
	{
	    if ( prev->next_in_room == ch )
	    {
		prev->next_in_room = ch->next_in_room;
		break;
	    }
	}

	if ( prev == NULL )
	    bug( "Char_from_room: ch not found.", 0 );
    }

    ch->in_room      = NULL;
    ch->next_in_room = NULL;
    return;
}


/*
 * Move a char into a room.
 */
void char_to_room( CHAR_DATA *ch, ROOM_INDEX_DATA *pRoomIndex )
{
    OBJ_DATA *obj;

    if ( pRoomIndex == NULL )
    {
	bug( "Char_to_room: NULL.", 0 );
	return;
    }

    /* A jail sentence holds wherever the prisoner is placed: a death, a
       spell, a portal, a login -- every placement is here (jail.c). */
    pRoomIndex = jail_hold_room( ch, pRoomIndex );
    /* The Trial of Enchantments holds its taker (hp_trial.c). */
    pRoomIndex = hp_trial_hold_room( ch, pRoomIndex );

    ch->in_room         = pRoomIndex;
    ch->next_in_room    = pRoomIndex->people;
    pRoomIndex->people  = ch;
    dungeon_arrival_mark( ch, pRoomIndex );     /* a few seconds' grace */

    /* A portal, a teleport or a recall ring moves a character with no
       command to show for it, so every arrival is written down. After the
       move, with the room left behind named: written before it, the line's
       room read [0] every time -- char_from_room had already run. */
    /* Neither end is named when the dealer or the goblin stands there
       (room_hides_from_log): log/ is public within minutes. */
    if ( player_is_watched( ch ) )
    {
        char from[16];

        if ( room_hides_from_log( get_room_index( ch->last_room_vnum ) ) )
            snprintf( from, sizeof(from), "-" );
        else
            snprintf( from, sizeof(from), "%d", ch->last_room_vnum );
        watch_log( ch, "arrived (%s) from %s",
            room_hides_from_log( pRoomIndex ) ? "-"
            : pRoomIndex->name != NULL ? pRoomIndex->name : "?", from );
    }

    /* Crossing into, out of or within Hyrule (log/hyrule.tsv). */
    if ( !IS_NPC(ch) )
    {
        hylog_moved( ch );
        playlog_moved( ch );    /* log/play.tsv: another area */
    }

    if ( !IS_NPC(ch) )
    {
	if (ch->in_room->area->empty)
	{
	    ch->in_room->area->empty = false;
	    ch->in_room->area->age = 0;
	}
	++ch->in_room->area->nplayer;
	achievement_record_room(ch, pRoomIndex->vnum,
	    ch->desc != NULL && ch->desc->connected == CON_PLAYING);
	/* Exploration counts a room only when someone playing walks in: a
	   copy loaded offline, or a login still at its prompts, has not. */
	if ( ch->desc != NULL && ch->desc->connected == CON_PLAYING )
	    achievement_record_room_visit( ch, pRoomIndex );
    }

    /* Walking into a smoke cloud (abilities_trick.c). */
    trick_entered_room( ch );

    if ( ( obj = get_eq_char( ch, WEAR_LIGHT ) ) != NULL
    &&   obj->item_type == ITEM_LIGHT
    &&   obj->value[2] != 0 )
	++ch->in_room->light;

    /* Who sees whom for the bestiary: a player arriving, or a creature
       arriving where players are (bestiary.c). After the light. */
    bestiary_arrival( ch );

    if (IS_AFFECTED(ch,AFF_PLAGUE))
    {
	AFFECT_DATA *af, plague;
	CHAR_DATA *vch;
	int save;

	for ( af = ch->affected; af != NULL; af = af->next )
	{
	    if (af->type == gsn_plague)
		break;
	}

	if (af == NULL)
	{
	    REMOVE_BIT(ch->affected_by,AFF_PLAGUE);
	    return;
	}

	if (af->level == 1)
	    return;

	plague.type             = gsn_plague;
	plague.level            = sh_int_clamp( af->level - 1 );
	plague.duration         = (sh_int)(number_range(1,2 * plague.level));
	plague.location         = APPLY_STR;
	plague.modifier         = -5;
	plague.bitvector        = AFF_PLAGUE;
	plague.bitvector2       = 0;

	for ( vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room)
	{
	    switch(check_immune(vch,DAM_DISEASE))
	    {
		case(IS_NORMAL)         : save = af->level - 4; break;
		case(IS_IMMUNE)         : save = 0;             break;
		case(IS_RESISTANT)      : save = af->level - 8; break;
		case(IS_VULNERABLE)     : save = af->level;     break;
		default                 : save = af->level - 4; break;
	    }

	    if (save != 0 && !saves_spell(save,vch) && !IS_IMMORTAL(vch) &&
		!IS_AFFECTED(vch,AFF_PLAGUE) && number_bits(6) == 0)
	    {
		send_to_char("You feel hot and feverish.\n\r",vch);
		act("$n shivers and looks very ill.",vch,NULL,NULL,TO_ROOM);
		affect_join(vch,&plague);
	    }
	}
    }

    return;
}


/*
 * Give an obj to a char.
 */
void obj_to_char( OBJ_DATA *obj, CHAR_DATA *ch )
{
    /* Off the ground into somebody's hands (encounter.c): a player's
       pick, a mobile's or staff's clearing. */
    encounter_obj_held( obj, ch );
    /* A player's corpse picked up ends its keeping (corpses.c). */
    if ( obj->item_type == ITEM_CORPSE_PC )
    {
        char why[MAX_INPUT_LENGTH];

        snprintf( why, sizeof(why), "picked up by %s",
                  ch->name != NULL ? ch->name : "somebody" );
        corpse_registry_touched( obj, why );
    }
    /* ITEM_INVENTORY is a shopkeeper's endless stock, and make_corpse
       destroys it -- right for a shopkeeper, who must not drop his
       shelves, and wrong for a player. Hyrule's shop items, the Azeroth
       dwarf's vial and the take-any caves' potions carried it on the
       prototype, so a player's copy kept it and vanished when they died.
       Whatever reaches a player -- bought, picked up, given -- is theirs.
       (fread_obj clears it on load too: it links items in directly.) */
    if ( !IS_NPC(ch) )
    {
	REMOVE_BIT( obj->extra_flags, ITEM_INVENTORY );
	obj->dungeon_spill = false;     /* a dungeon's loot, a player's now */
    }

    obj->next_content    = ch->carrying;
    ch->carrying         = obj;
    obj->carried_by      = ch;
    obj->in_room         = NULL;
    obj->in_obj          = NULL;
    ch->carry_number    += get_obj_number( obj );
    ch->carry_weight    += get_obj_weight( obj );
    if (!IS_NPC(ch) && obj->pIndexData != NULL)
        achievement_record_object(ch, obj->pIndexData->vnum,
            ch->desc != NULL && ch->desc->connected == CON_PLAYING);

    /* A Hyrule object reaching a playing mortal (log/hyrule.tsv), and
       any object reaching any player (log/play.tsv). */
    if (!IS_NPC(ch))
    {
        hylog_got(ch, obj);
        playlog_got(ch, obj);
        tutorial_got(ch, obj);
    }
}


/*
 * Take an obj from its character.
 */
void obj_from_char( OBJ_DATA *obj )
{
    CHAR_DATA *ch;


    if ( ( ch = obj->carried_by ) == NULL )
    {
	bug( "Obj_from_char: null ch.", 0 );
	return;
    }

    if ( obj->wear_loc != WEAR_NONE )
	unequip_char( ch, obj );

    if ( ch->carrying == obj )
    {
	ch->carrying = obj->next_content;
    }
    else
    {
	OBJ_DATA *prev;

	for ( prev = ch->carrying; prev != NULL; prev = prev->next_content )
	{
	    if ( prev->next_content == obj )
	    {
		prev->next_content = obj->next_content;
		break;
	    }
	}

	if ( prev == NULL )
	    bug( "Obj_from_char: obj not in list.", 0 );
    }

    obj->carried_by      = NULL;
    obj->next_content    = NULL;
    ch->carry_number    -= get_obj_number( obj );
    ch->carry_weight    -= get_obj_weight( obj );
    return;
}


/*
 * Find the ac value of an obj, including position effect.
 */
/*
 * Damage files a piece of armour down a point on every value: heat metal,
 * acid and a shield's dent. One helper so they agree (review,
 * 2026-10-22): the worn bonus comes off at the old values (unequip_char
 * adds) and goes back at the new (equip_char subtracts); the points are
 * recorded in obj->armor_lost for REPAIR to put back; and the piece takes
 * REPAIR_DENT_WEAR condition, never below 1 -- breaking is the caller's
 * decision. wearer may be NULL for a piece nobody wears.
 */
void gear_file_armor( CHAR_DATA *wearer, OBJ_DATA *obj )
{
    int iWear = obj->wear_loc;
    bool worn = wearer != NULL && iWear != WEAR_NONE;
    int i;

    if ( worn )
        for ( i = 0; i < 4; i++ )
            wearer->armor[i] += apply_ac( obj, iWear, i );
    for ( i = 0; i < 4; i++ )
    {
        obj->value[i] -= 1;
        if ( obj->armor_lost[i] < ARMOR_LOST_MAX )
            obj->armor_lost[i]++;
    }
    obj->condition = (sh_int) UMAX( 1, obj->condition - REPAIR_DENT_WEAR );
    if ( worn )
        for ( i = 0; i < 4; i++ )
            wearer->armor[i] -= apply_ac( obj, iWear, i );
}


int apply_ac( OBJ_DATA *obj, int iWear, int type )
{
    if ( obj->item_type != ITEM_ARMOR )
	return 0;

    switch ( iWear )
    {
    case WEAR_BODY:     return 3 * obj->value[type];
    case WEAR_HEAD:     return 2 * obj->value[type];
    case WEAR_LEGS:     return 2 * obj->value[type];
    case WEAR_FEET:     return     obj->value[type];
    case WEAR_HANDS:    return     obj->value[type];
    case WEAR_ARMS:     return     obj->value[type];
    case WEAR_SHIELD:   return     obj->value[type];
    case WEAR_FINGER_L: return     obj->value[type];
    case WEAR_FINGER_R: return     obj->value[type];
    case WEAR_NECK_1:   return     obj->value[type];
    case WEAR_NECK_2:   return     obj->value[type];
    case WEAR_ABOUT:    return 2 * obj->value[type];
    case WEAR_WAIST:    return     obj->value[type];
    case WEAR_WRIST_L:  return     obj->value[type];
    case WEAR_WRIST_R:  return     obj->value[type];
    case WEAR_HOLD:     return     obj->value[type];
    }

    return 0;
}


/*
 * Find a piece of eq on a character.
 */
OBJ_DATA *get_eq_char( const CHAR_DATA *ch, int iWear )
{
    OBJ_DATA *obj;

    if (ch == NULL)
	return NULL;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == iWear )
	    return obj;
    }

    return NULL;
}

/* Check and do the obj_actions... -Graves */
static void do_obj_action(CHAR_DATA *ch, OBJ_DATA *obj)
{
    OBJ_ACTION_DATA *action;

    action = obj->pIndexData->action;

    if ( obj->action_to_room != NULL && obj->action_to_char != NULL)
    {
        act(obj->action_to_room,ch,obj,NULL,TO_ROOM);
        act(obj->action_to_char,ch,obj,NULL,TO_CHAR);
        return;
    }

    while( action != NULL )
    {
	act( action->not_vict_action,ch,obj,NULL,TO_ROOM );
	act( action->vict_action,ch,obj,NULL,TO_CHAR);
	action = action->next;
    }
}

/*
 * Equip a char with an obj.
 */
void equip_char( CHAR_DATA *ch, OBJ_DATA *obj, int iWear )
{
    AFFECT_DATA *paf;
    OBJ_DATA *shield;
    int i;


    if ( iWear == WEAR_NONE )
    {
	bug( "Equip_char: called with WEAR_NONE (-1); item not equipped.", 0 );
	return;
    }

    if ( get_eq_char( ch, iWear ) != NULL )
    {
	bug( "Equip_char: already equipped (%d).", iWear );
	return;
    }

    if ( alignment_rejects_obj( ch, obj ) )
    {
	/*
	 * Thanks to Morgenes for the bug fix here!
	 */
	act( "You are zapped by $p and drop it.", ch, obj, NULL, TO_CHAR );
	act( "$n is zapped by $p and drops it.",  ch, obj, NULL, TO_ROOM );
	obj_from_char( obj );
	if ( ch->in_room != NULL )
	    obj_to_room( obj, ch->in_room );
	else
	    bug( "Equip_char: character has no room for zap drop.", 0 );
	return;
    }

    shield = get_eq_char(ch,WEAR_SHIELD);
    if( IS_WEAPON_STAT(obj,WEAPON_TWO_HANDS)
    && shield != NULL )
    {
	send_to_char("You remove your shield to handle the massive weapon.\n\r",ch);
	unequip_char(ch,shield);
    }

    for (i = 0; i < 4; i++)
	ch->armor[i]            -= apply_ac( obj, iWear,i );
    obj->wear_loc        = (sh_int)(iWear);
/* BB
    if (!obj->enchanted)
*/
    for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
        affect_modify( ch, paf, true );
    for ( paf = obj->affected; paf != NULL; paf = paf->next )
	affect_modify( ch, paf, true );
    /* Dungeons phase 2b: the Matched Set and Set in Stone achievements
       (dungeon_loot.c). */
    dungeon_worn_check( ch );
    /* Item sets: the bonuses of the sets now worn (dungeon_sets.c). */
    dungeon_set_refresh( ch, false );

    if( IS_SET(obj->extra_flags, ITEM_ADD_AFFECT) )
    {
       if(obj->timer == 0 )
	  obj->timer = 1000;

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_INVIS) )
       {
	  if(!IS_SET(ch->affected_by, AFF_INVISIBLE) )
	  {
            send_to_char("You slowly fade out of existence.\n\r",ch);
            SET_BIT(ch->affected_by, AFF_INVISIBLE);
            act("$n fades out of existence.",ch,NULL,NULL,TO_ROOM);
          }
       }

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_DETECT_INVIS) )
       {
	  if(!IS_SET(ch->affected_by, AFF_DETECT_INVIS) )
	  {
	    send_to_char("Your eyes begin to tingle.\n\r",ch);
	    SET_BIT(ch->affected_by, AFF_DETECT_INVIS);
	    act("$n's eyes begin to glow.",ch,NULL,NULL,TO_ROOM);
	  }
       }

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_FLY) )
       {
	  if(!IS_SET(ch->affected_by, AFF_FLYING) )
	  {
	    send_to_char("You rise up into the air.\n\r",ch);
	    SET_BIT(ch->affected_by, AFF_FLYING);
	    act("$n's rises up into the air.",ch,NULL,NULL,TO_ROOM);
	  }
       }
    }
    if(obj->item_type == ITEM_ACTION)
    {
	if(obj->timer == 0)
		obj->timer = 1000;

	switch(obj->value[0])
	{
	    case 1:
		recall_char_to_temple(ch);
		extract_obj(obj);
		return;  /* obj freed; skip do_obj_action below */
	    case 2:
		/* raw_kill disposes obj via make_corpse; don't extract again */
		achievement_record_event(ch,
		    ACHIEVEMENT_EVENT_DEATH_ITEM, true);
		raw_kill(ch,ch);
		return;  /* ch and obj may be freed; skip do_obj_action below */
	    case 3:
		if(obj->value[2] != 0 && !IS_NPC(ch))
		{
		    AFFECT_DATA af;

		    act("$n turns an ugly shade of green.",ch,0,0,TO_ROOM);
		    send_to_char("You feel really bad!\n\r",ch);

		    af.type		= gsn_poison;
		    af.level		= (sh_int)(number_fuzzy(obj->value[2]));
		    af.duration		= (sh_int)(3 * obj->value[2]);
		    af.location		= APPLY_NONE;
		    af.modifier		= 0;
		    af.bitvector	= AFF_POISON;
		    af.bitvector2	= 0;
		    affect_join(ch,&af);
		    extract_obj(obj);
		    return;  /* obj freed; skip do_obj_action below */
		}
		break;
	}
    }

    if (obj->action_to_room == NULL && obj->action_to_char == NULL)
    {
    if( obj->pIndexData->action != NULL )
        do_obj_action(ch,obj);
    }
    else
    do_obj_action(ch,obj);

    if ( obj->item_type == ITEM_LIGHT
    &&   obj->value[2] != 0
    &&   ch->in_room != NULL )
	++ch->in_room->light;

    return;
}


/*
 * Unequip a char with an obj.
 */
void unequip_char( CHAR_DATA *ch, OBJ_DATA *obj )
{
    AFFECT_DATA *paf;
    int i;
    int removed_primary = 0;
    int removed_secondary = 0;

    if ( obj->wear_loc == WEAR_NONE )
    {
	bug( "Unequip_char: already unequipped.", 0 );
	return;
    }

    for (i = 0; i < 4; i++)
	ch->armor[i]    += apply_ac( obj, obj->wear_loc,i );
    obj->wear_loc        = -1;
/* BB
    if (!obj->enchanted)
*/  for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
    {
        removed_primary |= paf->bitvector;
        removed_secondary |= paf->bitvector2;
        affect_modify( ch, paf, false );
    }
    for ( paf = obj->affected; paf != NULL; paf = paf->next )
	{
	    removed_primary |= paf->bitvector;
	    removed_secondary |= paf->bitvector2;
	    affect_modify( ch, paf, false );
	}

    if( IS_SET(obj->extra_flags, ITEM_ADD_AFFECT) )
    {
       if(IS_SET(obj->extra_flags2, ITEM2_ADD_INVIS) )
       {
	  removed_primary |= AFF_INVISIBLE;
	  REMOVE_BIT(ch->affected_by, AFF_INVISIBLE);
       }

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_DETECT_INVIS) )
       {
	  removed_primary |= AFF_DETECT_INVIS;
	  REMOVE_BIT(ch->affected_by, AFF_DETECT_INVIS);
       }

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_FLY) )
       {
	  removed_primary |= AFF_FLYING;
	  REMOVE_BIT(ch->affected_by, AFF_FLYING);
       }
    }

    restore_character_affect_bits( ch, removed_primary, removed_secondary );

    if( IS_SET(obj->extra_flags, ITEM_ADD_AFFECT) )
    {
       if(IS_SET(obj->extra_flags2, ITEM2_ADD_INVIS)
       && !IS_AFFECTED(ch, AFF_INVISIBLE) )
       {
          send_to_char("You slowly fade into existence.\n\r",ch);
          act("$n fades into existence.",ch,NULL,NULL,TO_ROOM);
       }

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_DETECT_INVIS)
       && !IS_AFFECTED(ch, AFF_DETECT_INVIS) )
	  send_to_char("You lose the ability to see the invisible.\n\r",ch);

       if(IS_SET(obj->extra_flags2, ITEM2_ADD_FLY)
       && !IS_AFFECTED(ch, AFF_FLYING) )
	  send_to_char("You float back down to the ground.\n\r",ch);
    }

    if ( obj->item_type == ITEM_LIGHT
    &&   obj->value[2] != 0
    &&   ch->in_room != NULL
    &&   ch->in_room->light > 0 )
	--ch->in_room->light;

    /* Item sets: a piece off, its set's bonuses step down (dungeon_sets.c). */
    dungeon_set_refresh( ch, false );
    return;
}


/*
 * Count occurrences of an obj in a list.
 */
int count_obj_list( OBJ_INDEX_DATA *pObjIndex, OBJ_DATA *list )
{
    OBJ_DATA *obj;
    int nMatch;

    nMatch = 0;
    /* Bugfix blackbird */

    if (list == NULL) return 0;

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
	if ( obj->pIndexData == pObjIndex )
	    nMatch++;
    }

    return nMatch;
}


/*
 * Move an obj out of a room.
 */
void obj_from_room( OBJ_DATA *obj )
{
    ROOM_INDEX_DATA *in_room;

    if ( ( in_room = obj->in_room ) == NULL )
    {
	bug( "obj_from_room: NULL.", 0 );
	return;
    }

    if ( obj == in_room->contents )
    {
	in_room->contents = obj->next_content;
    }
    else
    {
	OBJ_DATA *prev;

	for ( prev = in_room->contents; prev; prev = prev->next_content )
	{
	    if ( prev->next_content == obj )
	    {
		prev->next_content = obj->next_content;
		break;
	    }
	}

	if ( prev == NULL )
	{
	    bug( "Obj_from_room: obj not found.", 0 );
	    return;
	}
    }

    obj->in_room      = NULL;
    obj->next_content = NULL;
    obj->dungeon_spill = false;     /* picked up: a player's thing now */
    return;
}


/*
 * Move an obj into a room.
 */
void obj_to_room( OBJ_DATA *obj, ROOM_INDEX_DATA *pRoomIndex )
{
    obj->next_content           = pRoomIndex->contents;
    pRoomIndex->contents        = obj;
    obj->in_room                = pRoomIndex;
    obj->carried_by             = NULL;
    obj->in_obj                 = NULL;
    corpse_registry_moved( obj );
    encounter_obj_floor( obj );         /* a stint on the ground begins */
    return;
}


/*
 * Move an object into an object.
 */
void obj_to_obj( OBJ_DATA *obj, OBJ_DATA *obj_to )
{
    corpse_note_change( obj_to, obj, true );
    corpse_registry_moved( obj );
    encounter_obj_off_floor( obj, "container" );
    obj->next_content           = obj_to->contains;
    obj_to->contains            = obj;
    obj->in_obj                 = obj_to;
    obj->in_room                = NULL;
    obj->carried_by             = NULL;
    if (obj_to->pIndexData->vnum == OBJ_VNUM_PIT)
	obj->cost = 0;

    for ( ; obj_to != NULL; obj_to = obj_to->in_obj )
    {
	if ( obj_is_extension_bag( obj_to ) )
	    break;
	if ( obj_to->carried_by != NULL )
	{
	    obj_to->carried_by->carry_number += get_obj_number( obj );
	    obj_to->carried_by->carry_weight += get_obj_weight( obj );
	}
    }

    return;
}


/*
 * Move an object out of an object.
 */
void obj_from_obj( OBJ_DATA *obj )
{
    OBJ_DATA *obj_from;

    if ( ( obj_from = obj->in_obj ) == NULL )
    {
	bug( "Obj_from_obj: null obj_from.", 0 );
	return;
    }
    /* Out of a player's corpse, at any depth: written again (corpses.c). */
    corpse_note_change( obj_from, obj, false );
    obj->dungeon_spill = false;     /* taken out of a chest: a player's now */

    if ( obj == obj_from->contains )
    {
	obj_from->contains = obj->next_content;
    }
    else
    {
	OBJ_DATA *prev;

	for ( prev = obj_from->contains; prev; prev = prev->next_content )
	{
	    if ( prev->next_content == obj )
	    {
		prev->next_content = obj->next_content;
		break;
	    }
	}

	if ( prev == NULL )
	{
	    bug( "Obj_from_obj: obj not found.", 0 );
	    return;
	}
    }

    obj->next_content = NULL;
    obj->in_obj       = NULL;

    for ( ; obj_from != NULL; obj_from = obj_from->in_obj )
    {
	if ( obj_is_extension_bag( obj_from ) )
	    break;
	if ( obj_from->carried_by != NULL )
	{
	    obj_from->carried_by->carry_number -= get_obj_number( obj );
	    obj_from->carried_by->carry_weight -= get_obj_weight( obj );
	}
    }

    return;
}

/*
 * Extract a player's object as they leave the game: unlike extract_obj
 * it writes no play-journal "item" row, since nothing was lost.
 */
void extract_obj_player( OBJ_DATA *obj )
{
    OBJ_DATA *obj_content;
    OBJ_DATA *obj_next;
    int vnum,i=0;

    if ( obj_data_released( obj ) )
    {
        bug( "Extract_obj_player: object already extracted.", 0 );
        return;
    }

    vnum = obj ->pIndexData -> vnum;

    if(vnum == 4)	i=1;
    else if(vnum == 5)	i=2;
    else if(vnum == 6)	i=3;
    else if(vnum == 7)	i=4;

    /* Leaving with its holder: what it holds goes too, never loose --
       the file still holds it (captive_dispose). */
    if(obj->trapped != NULL)
      captive_dispose(obj);

    if ( obj->in_room != NULL )
        obj_from_room( obj );
    else if ( obj->carried_by != NULL )
    {
        unequip_leaving++;
        obj_from_char( obj );
        unequip_leaving--;
    }
    else if ( obj->in_obj != NULL )
        obj_from_obj( obj );

    for ( obj_content = obj->contains; obj_content; obj_content = obj_next )
    {
        obj_next = obj_content->next_content;
        extract_obj_player( obj_content );
    }

    unregister_object( obj );
    {
        AFFECT_DATA *paf;
        AFFECT_DATA *paf_next;

        for ( paf = obj->affected; paf != NULL; paf = paf_next )
        {
            paf_next    = paf->next;

            paf->next   = NULL;
            free_affect(paf);
/* Blackbird
            paf->next   = affect_free;
            affect_free = paf;
*/
        }
        obj->affected = NULL;

    }

    {
        EXTRA_DESCR_DATA *ed;
        EXTRA_DESCR_DATA *ed_next;

        for ( ed = obj->extra_descr; ed != NULL; ed = ed_next )
        {
            ed_next             = ed->next;
            extra_descr_release( ed );
        }
        obj->extra_descr = NULL;
    }

    free_string( obj->name        );
    free_string( obj->description );
    free_string( obj->short_descr );
    free_string( obj->owner     );
    free_string( obj->action_to_char );
    free_string( obj->action_to_room );

    --obj->pIndexData->count;
    /* Freed at the top of the next pass (recycle.c). */
    resurrect_forget_corpse( obj );     /* no offer outlives its corpse */
    obj_data_release( obj );

    /* The relic globals never name a freed object (stale-pointer audit,
       2026-11-11): respawn_relic returns early when another copy exists. */
    if ( obj == RELIC_1 ) RELIC_1 = NULL;
    if ( obj == RELIC_2 ) RELIC_2 = NULL;
    if ( obj == RELIC_3 ) RELIC_3 = NULL;
    if ( obj == RELIC_4 ) RELIC_4 = NULL;
    if(i!=0)
	respawn_relic(i);

    return;
}


void extract_obj( OBJ_DATA *obj )
{
    OBJ_DATA *obj_content;
    OBJ_DATA *obj_next;
    int vnum,i=0;

    /* Twice -- a rot-death item inside a corpse that went first, once --
       would free its strings twice. */
    if ( obj_data_released( obj ) )
    {
        bug( "Extract_obj: object already extracted.", 0 );
        return;
    }

    corpse_registry_touched( obj, "it is gone" );
    encounter_obj_off_floor( obj, "gone" );     /* off the ground for good */
    /* Gone from a player's hands for good: the play journal says what
       and why (playlog_obj_gone). Quitting never comes here. */
    playlog_obj_gone( obj );
    vnum = obj ->pIndexData -> vnum;

    if(vnum == 4)	i=1;
    else if(vnum == 5)	i=2;
    else if(vnum == 6)	i=3;
    else if(vnum == 7)	i=4;

    /* Destroyed, not opened: an act of play that lets a creature out
       calls char_from_obj first (OPEN, the genie's lever, a bottle that
       shatters with age). */
    if(obj->trapped != NULL)
      captive_dispose(obj);

    if ( obj->in_room != NULL )
	obj_from_room( obj );
    else if ( obj->carried_by != NULL )
	obj_from_char( obj );
    else if ( obj->in_obj != NULL )
	obj_from_obj( obj );

    for ( obj_content = obj->contains; obj_content; obj_content = obj_next )
    {
        obj_next = obj_content->next_content;
        extract_obj( obj_content );
    }

    unregister_object( obj );

    {
	AFFECT_DATA *paf;
	AFFECT_DATA *paf_next;

	for ( paf = obj->affected; paf != NULL; paf = paf_next )
	{
	    paf_next    = paf->next;
            paf->next   = NULL;
            free_affect(paf);

/* Blackbird
	    paf->next   = affect_free;
	    affect_free = paf;
*/
	}
        obj->affected = NULL;
    }

    {
	EXTRA_DESCR_DATA *ed;
	EXTRA_DESCR_DATA *ed_next;

	for ( ed = obj->extra_descr; ed != NULL; ed = ed_next )
	{
	    ed_next             = ed->next;
	    extra_descr_release( ed );
	}
	obj->extra_descr = NULL;
    }

    free_string( obj->name        );
    free_string( obj->description );
    free_string( obj->short_descr );
    free_string( obj->owner     );
    free_string( obj->action_to_char );
    free_string( obj->action_to_room );

    --obj->pIndexData->count;
    /* Freed at the top of the next pass (recycle.c). */
    resurrect_forget_corpse( obj );     /* no offer outlives its corpse */
    obj_data_release( obj );

    /* The relic globals never name a freed object (stale-pointer audit,
       2026-11-11): respawn_relic returns early when another copy exists. */
    if ( obj == RELIC_1 ) RELIC_1 = NULL;
    if ( obj == RELIC_2 ) RELIC_2 = NULL;
    if ( obj == RELIC_3 ) RELIC_3 = NULL;
    if ( obj == RELIC_4 ) RELIC_4 = NULL;
    if(i!=0)
	respawn_relic(i);

    return;
}


/*
 * Extract a char from the world.
 */
/* True while extract_char returns a switched mobile's player to their body:
   the werewolf RETURN must not extract the beast itself then. */
bool extract_char_returning = false;

void extract_char( CHAR_DATA *ch, bool fPull )
{
    CHAR_DATA *wch;
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    LIST_ITERATOR iter;

    /* A duel ends with a duellist leaving the game (act_wiz.c). */
    duel_end( ch );
    /* Spellsurge's drain and Last Stand's end, as if they had run out
       (abilities_hero.c). */
    hero_effects_settle( ch );
    black_market_forget( ch );
    treasure_goblin_forget( ch );
    cartographer_forget( ch );
    disaster_dragon_forget( ch );
    holiday_forget( ch );
    event_boss_forget( ch );

    if(ch->in_object != NULL )
    {
      if( !IS_NPC(ch) )
      {
	char_to_room(ch,get_room_index(ROOM_VNUM_ALTAR) );
	extract_obj(ch->in_object);
      }
      else
      {
	/* Out of the bottle for good: nothing may point either way. */
	SET_CHAR_REF( ch->in_object, trapped, NULL );
	SET_OBJ_REF( ch, in_object, NULL );
	char_to_room(ch,get_room_index(1));
      }
    }

    if ( ch->in_room == NULL )
    {
	bug( "Extract_char: NULL.", 0 );
	return;
    }

    nuke_pets(ch);
    SET_CHAR_REF( ch, pet, NULL ); /* just in case */

    if ( fPull )

	die_follower( ch );

    stop_fighting( ch, true );
    do_stop_hunting( ch, "hunter is dead");

    for ( obj = ch->carrying; obj != NULL; obj = obj_next )
    {
	obj_next = obj->next_content;
/* A player's things leave quietly at a quit (extract_obj_player). */
        if (IS_NPC(ch))
	  extract_obj( obj );
        else
          extract_obj_player( obj );
    }

    /* The stash is not in ch->carrying, so the loop above never sees it.
       It has already been written to the player file by this point;
       these are the copies in memory and nothing else points at them.
       Only when the character is leaving: a death (fPull false) keeps
       them playing, and freeing the stash then let the next save write
       it empty -- every death emptied the dead player's stash. */
    if ( !IS_NPC(ch) && fPull )
        stash_extract( ch );

    char_from_room( ch );

    if ( !fPull )
    {
	char_to_room( ch, get_room_index( ROOM_VNUM_DEATH ) );
	return;
    }

    if ( IS_NPC(ch) )
	--ch->pIndexData->count;

    if ( ch->desc != NULL && ch->desc->original != NULL )
    {
	extract_char_returning = true;
	do_return( ch, "" );
	extract_char_returning = false;
    }

    list_iterator_start( &iter, &character_list );
    while ( ( wch = list_iterator_next( &iter ) ) != NULL )
    {
        if ( wch->reply == ch )
            SET_CHAR_REF( wch, reply, NULL );
        /* A hunter or a tracker keeps no pointer to somebody gone: it
           was read a second later by hunting_update and TRACK (stale-
           pointer audit, 2026-11-11). */
        if ( wch->hunting == ch )
            do_stop_hunting( wch, "the prey is gone" );
    }
    /* Nor a switched immortal's descriptor to a body that is gone. */
    {
        DESCRIPTOR_DATA *d;

        for ( d = descriptor_list; d != NULL; d = d->next )
        {
            if ( d->gmcp_last_character == ch )
                d->gmcp_last_character = NULL;  /* compared by address; never kept past it */
            if ( d->original == ch )
            {
                SET_CHAR_REF( d, original, NULL );
                if ( d->character != NULL )
                    send_to_char( "Your own body is gone; you are left where you are.\n\r",
                                  d->character );
            }
        }
    }

    unregister_character( ch );

    if ( ch->desc )
        SET_CHAR_REF( ch->desc, character, NULL );
    free_char( ch );
    return;
}


/*
 * Find a char in the room.
 */
CHAR_DATA *get_char_room( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *rch;
    int number;
    int count;

    number = number_argument( argument, arg );
    count  = 0;
    /* "self" whole, as stock ROM has it. A prefix made "kill s" mean
       you, ahead of the sailor beside you: Alaric was told "You must
       MURDER a player." (play journal, 2026-10-28). */
    if ( !str_cmp( arg, "self" ) )
	return ch;
    if ( ch->in_room == NULL )
	return NULL;
    /* Everybody else before yourself. The room's list holds the looker
       too, in arrival order, so a word that also starts your own name
       could pick you over the troll beside you: Trentlin's "kill tr"
       answered "You must MURDER a player." and "consider tr" told him
       he was no pkiller (play journal, 2026-10-24). You are the last
       match, found when nobody else answers to the word -- and "self"
       still means you. */
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
    {
	if ( rch == ch || !can_see( ch, rch ) || !is_name( arg, rch->name ) )
	    continue;
	if ( ++count == number )
	    return rch;
    }
    if ( ch->in_room != NULL && is_name( arg, ch->name ) && ++count == number )
	return ch;

    return NULL;
}


/*
 * Find a char in the world.
 */
CHAR_DATA *get_char_world( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *wch;
    int number;
    int count;
    LIST_ITERATOR iter;

    if ( ( wch = get_char_room( ch, argument ) ) != NULL )
	return wch;

    number = number_argument( argument, arg );
    count  = 0;
    FOR_EACH_CHARACTER( iter, wch )
    {
        if ( wch->in_room == NULL || !can_see( ch, wch )
        ||   !is_name( arg, wch->name ) )
            continue;
        if ( ++count == number )
            return wch;
    }

    return NULL;
}


/*
 * Find some object with a given index data.
 * Used by area-reset 'P' command.
 */
OBJ_DATA *get_obj_type( OBJ_INDEX_DATA *pObjIndex )
{
    OBJ_DATA *obj;
    LIST_ITERATOR iter;

    FOR_EACH_OBJECT( iter, obj )
    {
        if ( obj->pIndexData == pObjIndex )
            return obj;
    }

    return NULL;
}


/*
 * Find an obj in a list.
 */
OBJ_DATA *get_obj_list( CHAR_DATA *ch, char *argument, OBJ_DATA *list )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int number;
    int count;

    number = number_argument( argument, arg );
    count  = 0;
    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
	if ( can_see_obj( ch, obj ) && is_name( arg, obj->name ) )
	{
	    if ( ++count == number )
		return obj;
	}
    }

    return NULL;
}


/*
 * Find an obj in player's inventory.
 */
OBJ_DATA *get_obj_carry( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int number;
    int count;

    number = number_argument( argument, arg );
    count  = 0;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE
	&&   (can_see_obj( ch, obj ) )
	&&   is_name( arg, obj->name ) )
	{
	    if ( ++count == number )
		return obj;
	}
    }

    return NULL;
}


/*
 * Find an obj in player's equipment.
 */
OBJ_DATA *get_obj_wear( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int number;
    int count;

    number = number_argument( argument, arg );
    count  = 0;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc != WEAR_NONE
	&&   can_see_obj( ch, obj )
	&&   is_name( arg, obj->name ) )
	{
	    if ( ++count == number )
		return obj;
	}
    }

    return NULL;
}


/*
 * Find an obj in the room or in inventory.
 */
OBJ_DATA *get_obj_here( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *obj;

    if ( ch->in_room == NULL )
	return NULL;
    obj = get_obj_list( ch, argument, ch->in_room->contents );

    if ( obj != NULL )
	return obj;

    if ( ( obj = get_obj_carry( ch, argument ) ) != NULL )
	return obj;

    if ( ( obj = get_obj_wear( ch, argument ) ) != NULL )
	return obj;

    return NULL;
}


/*
 * Find an obj in the world.
 */
OBJ_DATA *get_obj_world( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int number;
    int count;
    LIST_ITERATOR iter;

    if ( ( obj = get_obj_here( ch, argument ) ) != NULL )
	return obj;

    number = number_argument( argument, arg );
    count  = 0;
    FOR_EACH_OBJECT( iter, obj )
    {
        if ( can_see_obj( ch, obj ) && is_name( arg, obj->name ) )
        {
	    if ( ++count == number )
		return obj;
	}
    }

    return NULL;
}


OBJ_DATA *create_money( int amount, int type )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;

    if ( amount <= 0 ) {
	bug( "Create_money: zero or negative money %d.", amount );
	amount = 1;
    }

    if ( amount == 1 ) {
	obj = create_object( get_obj_index( OBJ_VNUM_MONEY_ONE ), 0 );
	snprintf(buf, sizeof(buf), obj->name,
	    type == TYPE_COPPER   ? "copper"   :
	    type == TYPE_SILVER   ? "silver"   :
	    type == TYPE_GOLD     ? "gold"     :
	    type == TYPE_PLATINUM ? "platinum" : "bug_money_type");
	free_string(obj->name);
	obj->name = str_dup(buf);
	snprintf(buf, sizeof(buf), obj->short_descr,
	    type == TYPE_COPPER   ? "copper"   :
	    type == TYPE_SILVER   ? "silver"   :
	    type == TYPE_GOLD     ? "gold"     :
	    type == TYPE_PLATINUM ? "platinum" : "bug_money_type");
	free_string(obj->short_descr);
	obj->short_descr = str_dup(buf);
	snprintf(buf, sizeof(buf), obj->description,
	    type == TYPE_COPPER   ? "copper"   :
	    type == TYPE_SILVER   ? "silver"   :
	    type == TYPE_GOLD     ? "gold"     :
	    type == TYPE_PLATINUM ? "platinum" : "bug_money_type");
	free_string(obj->description);
	obj->description= str_dup(buf);
	obj->value[1]	= type;
    } else {
	obj = create_object( get_obj_index( OBJ_VNUM_MONEY_SOME ), 0 );
	snprintf(buf, sizeof(buf), obj->name,
	    type == TYPE_COPPER   ? "copper"   :
	    type == TYPE_SILVER   ? "silver"   :
	    type == TYPE_GOLD     ? "gold"     :
	    type == TYPE_PLATINUM ? "platinum" : "bug_money_type");
	free_string(obj->name);
	obj->name = str_dup(buf);
	snprintf( buf, sizeof(buf), obj->short_descr, amount,
	    type == TYPE_COPPER   ? "copper" :
	    type == TYPE_SILVER   ? "silver" :
	    type == TYPE_GOLD     ? "gold" :
	    type == TYPE_PLATINUM ? "platinum" : "bug_money_type");
	free_string( obj->short_descr );
	obj->short_descr        = str_dup( buf );
	snprintf(buf, sizeof(buf), obj->description,
	    type == TYPE_COPPER   ? "copper"   :
	    type == TYPE_SILVER   ? "silver"   :
	    type == TYPE_GOLD     ? "gold"     :
	    type == TYPE_PLATINUM ? "platinum" : "bug_money_type");
	free_string(obj->description);
	obj->description= str_dup(buf);
	obj->value[0]           = amount;
	obj->value[1]		= type;
	/* cost is copper, so a pile of platinum is not worth its count. */
	obj->cost               =
	    type == TYPE_PLATINUM ? (long)amount * COPPER_PER_PLATINUM :
	    type == TYPE_GOLD     ? (long)amount * COPPER_PER_GOLD     :
	    type == TYPE_SILVER   ? (long)amount * COPPER_PER_SILVER   :
	                            (long)amount;
    }

    return obj;
}


bool obj_is_extension_bag( const OBJ_DATA *obj )
{
    if ( obj == NULL || obj->item_type != ITEM_CONTAINER )
        return false;
    return IS_SET( obj->value[1], CONT_BOTTOMLESS )
        || ( obj->pIndexData != NULL
             && obj->pIndexData->vnum == OBJ_VNUM_EXTENSION_BAG );
}

bool obj_contains_extension_bag( const OBJ_DATA *obj )
{
    const OBJ_DATA *child;

    if ( obj == NULL )
        return false;
    if ( obj_is_extension_bag( obj ) )
        return true;
    for ( child = obj->contains; child != NULL; child = child->next_content )
    {
        if ( obj_contains_extension_bag( child ) )
            return true;
    }
    return false;
}

int obj_subtree_count( const OBJ_DATA *obj )
{
    const OBJ_DATA *child;
    int total = 0;

    if ( obj == NULL )
        return 0;
    total = 1;
    for ( child = obj->contains; child != NULL; child = child->next_content )
        total += obj_subtree_count( child );
    return total;
}

int obj_contained_count( const OBJ_DATA *container )
{
    const OBJ_DATA *child;
    int total = 0;

    if ( container == NULL )
        return 0;
    for ( child = container->contains; child != NULL; child = child->next_content )
        total += obj_subtree_count( child );
    return total;
}

OBJ_DATA *obj_extension_ancestor( OBJ_DATA *obj )
{
    OBJ_DATA *walk;

    for ( walk = obj; walk != NULL; walk = walk->in_obj )
    {
        if ( obj_is_extension_bag( walk ) )
            return walk;
    }
    return NULL;
}

/*
 * Return # of objects which an object counts as.
 * Thanks to Tony Chamberlain for the correct recursive code here.
 */
int get_obj_number( OBJ_DATA *obj )
{
    int number;

/*    if ( obj->item_type == ITEM_CONTAINER || obj->item_type == ITEM_MONEY)*/
    if (obj->item_type == ITEM_MONEY)
	number = 0;
    else
	number = 1;

    if ( obj_is_extension_bag( obj ) )
	return number;

    for ( obj = obj->contains; obj != NULL; obj = obj->next_content )
	number += get_obj_number( obj );

    return number;
}

int get_obj_weight( OBJ_DATA *obj )
{
    int weight;

    if(obj->item_type == ITEM_MONEY)
	weight = obj->value[0]/100;
    else
        weight = obj->weight;

    if ( obj_is_extension_bag( obj ) )
	return weight;

    for ( obj = obj->contains; obj; obj = obj->next_content )
	weight += get_obj_weight( obj );

    return weight;
}


/*
 * True if room is dark.
 */
bool room_is_dark( ROOM_INDEX_DATA *pRoomIndex )
{

    if ( pRoomIndex->light > 0 )
	return false;

    if ( IS_SET(pRoomIndex->room_flags, ROOM_DARK) )
	return true;

    /* Checked after ROOM_DARK, so a room deliberately made dark stays
       dark.  This only answers the question of nightfall. */
    if ( IS_SET(pRoomIndex->room_flags, ROOM_FLAGS2)
    &&   IS_SET(pRoomIndex->room_flags2, ROOM2_ALWAYS_LIT) )
	return false;

    if ( pRoomIndex->sector_type == SECT_INSIDE
    ||   pRoomIndex->sector_type == SECT_CITY )
	return false;

    if ( weather_info.sunlight == SUN_SET
    ||   weather_info.sunlight == SUN_DARK )
	return true;

    return false;
}


/*
 * True if room is private.
 */
bool room_is_private( ROOM_INDEX_DATA *pRoomIndex )
{
    CHAR_DATA *rch;
    int count;

    count = 0;
    for ( rch = pRoomIndex->people; rch != NULL; rch = rch->next_in_room)
    {
	/*
	 * Only players take up the room, and only mortal ones.
	 *
	 * A mobile that lives there filled a slot for good: the quest
	 * giver's room is ROOM_PRIVATE, so the questmaster plus one
	 * player already made two and nobody else could walk in. A
	 * solitary room with a resident mobile admitted nobody at all.
	 *
	 * Staff do not count either. An immortal standing in a solitary
	 * room -- watching, building, or simply idle -- used to fill it,
	 * and one who had wandered off shut questing down for the whole
	 * mud. The flag exists to stop players walking in on each other,
	 * not to let a mobile or a staff character close a room by
	 * standing in it. Staff by level (is_staff): a mortal given trust
	 * takes a place like any player (owner, 2026-11-12).
	 */
	if ( IS_NPC(rch) || is_staff( rch ) )
	    continue;

	if(rch->battleticks == 0)
  	    count++;
    }

    if ( IS_SET(pRoomIndex->room_flags, ROOM_PRIVATE)  && count >= 2 )
	return true;

    if ( IS_SET(pRoomIndex->room_flags, ROOM_SOLITARY) && count >= 1 )
	return true;

    if ( IS_SET(pRoomIndex->room_flags, ROOM_IMP_ONLY) )
	return true;

    return false;
}

/*
 * Whether ch may walk into a room room_is_private() has closed.
 *
 * An occupancy limit is aimed at players, so staff override it --
 * immortals by level (is_staff), never a mortal given trust (owner,
 * 2026-11-12: "let trusted players act as mortals across the board").
 * Every caller once asked for level 69 rather than immortal rank, so an
 * ordinary immortal was turned away from a room they were meant to be
 * able to reach.
 *
 * ROOM_IMP_ONLY is not an occupancy limit. It keeps its GOD bar, asked
 * of staff_trust: an immortal's trust, a mortal's level.
 */
bool can_enter_private_room( CHAR_DATA *ch, ROOM_INDEX_DATA *pRoomIndex )
{
    if ( pRoomIndex == NULL || !room_is_private( pRoomIndex ) )
	return true;

    if ( IS_SET(pRoomIndex->room_flags, ROOM_IMP_ONLY) )
	return staff_trust( ch ) >= GOD;

    return is_staff( ch );
}

/* visibility on a room -- for entering and exits */
bool can_see_room( CHAR_DATA *ch, ROOM_INDEX_DATA *pRoomIndex )
{
    if ( pRoomIndex == NULL )
        return false;

    if (IS_SET(pRoomIndex->room_flags, ROOM_IMP_ONLY)
    &&  staff_trust(ch) < MAX_LEVEL)
	return false;

    if (IS_SET(pRoomIndex->room_flags, ROOM_GODS_ONLY)
    &&  !IS_IMMORTAL(ch))
	return false;

    if (IS_SET(pRoomIndex->room_flags, ROOM_HEROES_ONLY)
    &&  !IS_HERO(ch))
	return false;

    if (IS_SET(pRoomIndex->room_flags, ROOM_CULT_ENTRANCE)
    && ch->level < 25)
	return false;

    if ( newbie_room_refuses( ch, pRoomIndex ) )
	return false;

    return true;
}

/*
 * Whether a ROOM_NEWBIES_ONLY room turns this character away: anyone past
 * LEVEL_NEWBIE but staff (by level, is_staff). The one test (review, 2026-11-12):
 * can_see_room said past level 5 while walking, ENTER, the manipulation
 * objects, the travel spells, random arrivals and WALKTO said past level
 * 10, so a level 6 to 10 was routed to Mud School and refused at its door,
 * and the "Mud School is for newbies only" refusal could never be reached.
 * Mobiles are asked too, as can_see_room always asked them, which keeps
 * the world's wanderers out of the school; callers that leave mobiles
 * free say so themselves.
 */
bool newbie_room_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    return ch != NULL && room != NULL
        && IS_SET(room->room_flags, ROOM_NEWBIES_ONLY)
        && ch->level > LEVEL_NEWBIE
        && !is_staff( ch );
}


/*
 * The Triforce, made whole and worn in the light slot, gives its wearer the
 * sight of a level TRIFORCE_SIGHT_LEVEL character with HOLYLIGHT on:
 * through darkness, blindness, invisibility, hiding, stealth and
 * shadowmeld, and through the wizinvis or incognito of anybody at or
 * below that level -- and no further. Every place holylight grants
 * sight asks this beside PLR_HOLYLIGHT, and sight_trust() is the level
 * those places compare against a wizinvis or cloak level.
 *
 * Players only. A mobile never wears its way into seeing a melded
 * character, which is the one thing shadowmeld promises.
 */
bool triforce_sight( const CHAR_DATA *ch )
{
    OBJ_DATA *light;

    if ( ch == NULL || IS_NPC(ch) )
	return false;

    light = get_eq_char( ch, WEAR_LIGHT );
    return light != NULL && light->pIndexData != NULL
	&& light->pIndexData->vnum == OBJ_VNUM_HYRULE_TRIFORCE;
}

/*
 * The trust a character's eyes count at: staff_trust -- an immortal's
 * trust, anybody else's level, so a mortal given trust sees no wizinvis
 * immortal (owner, 2026-11-12) -- raised to TRIFORCE_SIGHT_LEVEL while
 * they wear the Triforce. Only sight uses this -- commands and
 * permissions still ask get_trust().
 */
int sight_trust( const CHAR_DATA *ch )
{
    int trust = staff_trust( ch );

    if ( triforce_sight( ch ) )
	trust = UMAX( trust, TRIFORCE_SIGHT_LEVEL );
    return trust;
}

/*
 * Holy sight as AFFECTS and the Char.Affects feed show it: the level it
 * sees at (sight_trust -- what wizinvis and cloak levels are compared
 * against), or 0 when the character has none. *source is the Triforce
 * when the sight comes from wearing it, and NULL when it is the
 * character's own HOLYLIGHT, which wins when both are on (owner,
 * 2026-11-03: listed like the Red Ring's sanctuary, with the level).
 */
int holylight_level( const CHAR_DATA *ch, OBJ_DATA **source )
{
    bool own;

    if ( source != NULL )
	*source = NULL;
    if ( ch == NULL || IS_NPC(ch) )
	return 0;
    own = IS_SET( ch->act, PLR_HOLYLIGHT );
    if ( !own && !triforce_sight( ch ) )
	return 0;
    if ( !own && source != NULL )
	*source = get_eq_char( ch, WEAR_LIGHT );
    return sight_trust( ch );
}

/*
 * The first thing the character is wearing that grants this affected_by
 * bit, through an object affect's bitvector or an ITEM2_ADD_* flag, or
 * NULL.
 */
OBJ_DATA *equipment_affect_source( const CHAR_DATA *ch, int bit )
{
    OBJ_DATA *obj;
    AFFECT_DATA *paf;

    if ( ch == NULL )
	return NULL;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->wear_loc == WEAR_NONE )
	    continue;
	if ( obj->pIndexData != NULL )
	    for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
		if ( IS_SET(paf->bitvector, bit) )
		    return obj;
	for ( paf = obj->affected; paf != NULL; paf = paf->next )
	    if ( IS_SET(paf->bitvector, bit) )
		return obj;
	if ( IS_OBJ_STAT(obj, ITEM_ADD_AFFECT) )
	{
	    if ( bit == AFF_INVISIBLE && IS_OBJ_STAT2(obj, ITEM2_ADD_INVIS) )
		return obj;
	    if ( bit == AFF_DETECT_INVIS
	    &&   IS_OBJ_STAT2(obj, ITEM2_ADD_DETECT_INVIS) )
		return obj;
	    if ( bit == AFF_FLYING && IS_OBJ_STAT2(obj, ITEM2_ADD_FLY) )
		return obj;
	}
    }
    return NULL;
}

/*
 * The copy of a one-of-each ring (IS_UNIQUE_RING_VNUM) the character
 * already wears on a finger other than slot, or NULL. Pass -1 to look at
 * both fingers. WEAR refuses a second, and COMPARE never suggests one.
 */
OBJ_DATA *unique_ring_twin( CHAR_DATA *ch, OBJ_DATA *obj, int slot )
{
    static const int fingers[] = { WEAR_FINGER_L, WEAR_FINGER_R };
    OBJ_DATA *worn;
    size_t i;

    if ( ch == NULL || obj == NULL || obj->pIndexData == NULL
    ||   !IS_UNIQUE_RING_VNUM( obj->pIndexData->vnum ) )
	return NULL;

    for ( i = 0; i < sizeof(fingers) / sizeof(fingers[0]); i++ )
    {
	if ( fingers[i] == slot )
	    continue;
	worn = get_eq_char( ch, fingers[i] );
	if ( worn != NULL && worn != obj && worn->pIndexData != NULL
	&&   worn->pIndexData->vnum == obj->pIndexData->vnum )
	    return worn;
    }
    return NULL;
}

/*
 * Whether something worn grants this bit. Spells that strip a bit by
 * hand (dispel magic on sanctuary, slow on haste) ask this first, so the
 * Red Ring's sanctuary and the Master Sword's haste last exactly as long
 * as they are worn.
 */
/*
 * Why this class cannot be taken with this race, or NULL if it can.
 * HELP REMORT and do_remort said necromancers are elf or human and monks
 * dwarf or human; character creation never asked, so a new character
 * could be a saurian necro the remort would then refuse. One rule now.
 */
const char *class_race_refusal( int iClass, int race )
{
    if ( iClass == CLASS_NECRO
    &&   race != race_lookup( "elf" ) && race != race_lookup( "human" ) )
	return "A Necromancer can only have as race Elf or Human.";
    if ( iClass == CLASS_MONK
    &&   race != race_lookup( "dwarf" ) && race != race_lookup( "human" ) )
	return "A Monk can only have as race Dwarf or Human.";
    return NULL;
}

bool equipment_grants_affect( const CHAR_DATA *ch, int bit )
{
    return equipment_affect_source( ch, bit ) != NULL;
}

/*
 * The helpful bits gear can grant, under the spell a player knows each
 * by. A bit on an item is not an AFFECT_DATA on the character, so the
 * AFFECTS list and the Char.Affects feed used to say nothing about the
 * Red Ring's sanctuary or the Master Sword's haste; both now ask this.
 */
static const struct
{
    int		bit;
    const char *name;
} gear_affect_names[] =
{
    { AFF_SANCTUARY,     "sanctuary"     },
    { AFF_HASTE,         "haste"         },
    { AFF_FLYING,        "fly"           },
    { AFF_INVISIBLE,     "invis"         },
    { AFF_PASS_DOOR,     "pass door"     },
    { AFF_DETECT_INVIS,  "detect invis"  },
    { AFF_DETECT_HIDDEN, "detect hidden" },
    { AFF_DETECT_MAGIC,  "detect magic"  },
    { AFF_DETECT_EVIL,   "detect evil"   },
    { AFF_INFRARED,      "infravision"   },
    { AFF_REGENERATION,  "regeneration"  },
    { AFF_SNEAK,         "sneak"         }
};

/*
 * Fills names[] and sources[] with what the character's worn gear grants,
 * at most max of them, and returns how many.
 */
int equipment_affects( const CHAR_DATA *ch, const char **names,
		       OBJ_DATA **sources, int max )
{
    OBJ_DATA *obj;
    size_t i;
    int count = 0;

    for ( i = 0; i < sizeof(gear_affect_names) / sizeof(gear_affect_names[0])
		 && count < max; i++ )
	if ( ( obj = equipment_affect_source( ch, gear_affect_names[i].bit ) ) != NULL )
	{
	    names[count] = gear_affect_names[i].name;
	    sources[count] = obj;
	    count++;
	}
    return count;
}

/*
 * True if char can see victim.
 */
/*
 * Whether ch may see wch on the client's online roster. WHO asks
 * can_see(), which is wrong for a list redrawn constantly: it rolls
 * dice for stealth and shadowmeld, so the roster would flicker, and it
 * asks about the viewer's own eyes, so blindness or a dark room would
 * empty it. This keeps every rule about the other player and none about
 * the dice or the viewer's surroundings -- a stealthed or melded player
 * is simply never listed, rather than listed some of the time.
 */
bool online_can_list( CHAR_DATA *ch, const CHAR_DATA *wch )
{
    if ( ch == wch || IS_NPC(wch) )
	return false;

    if ( IS_SET(wch->act, PLR_WIZINVIS)
    &&   sight_trust( ch ) < wch->invis_level )
	return false;

    if ( IS_SET(wch->act, PLR_CLOAKED)
    &&   ch->in_room != wch->in_room
    &&   sight_trust( ch ) < wch->cloak_level )
	return false;

    if ( !IS_NPC(ch)
    &&   ( IS_SET(ch->act, PLR_HOLYLIGHT) || triforce_sight( ch ) ) )
	return true;

    if ( IS_AFFECTED2(wch, AFF2_STEALTH) || IS_AFFECTED2(wch, AFF2_SHADOWMELD) )
	return false;

    if ( ( IS_AFFECTED(wch, AFF_INVISIBLE) || IS_AFFECTED2(wch, AFF2_GHOST) )
    &&   !IS_AFFECTED(ch, AFF_DETECT_INVIS) )
	return false;

    if ( IS_AFFECTED(wch, AFF_HIDE) && !IS_AFFECTED(ch, AFF_DETECT_HIDDEN) )
	return false;

    return true;
}


/*
 * Whether wch's wizinvis hides them from looker: a player carrying
 * PLR_WIZINVIS at a level above the looker's sight trust. can_see asks
 * it first, and act() asks it to drop a wizinvis actor's messages to
 * the room altogether rather than deliver them as "someone" -- the
 * owner's rule (2026-10-20): nobody below the level sees anything.
 */
bool wizinvis_hides( const CHAR_DATA *wch, const CHAR_DATA *looker )
{
    if ( wch == NULL || looker == NULL || wch == looker )
        return false;
    return !IS_NPC(wch)
        && IS_SET(wch->act, PLR_WIZINVIS)
        && sight_trust( looker ) < wch->invis_level;
}

/*
 * An area's name as it is shown. Names open with a level range in
 * braces -- "{30 50} Anon The Abyss" -- and "{30" is a colour token, so
 * sent as it stands the range was eaten and the player read " 50} Anon
 * The Abyss" (2026-10-23). Shown with square brackets instead, from one
 * of a few rotating buffers so two may sit in one printf.
 */
const char *area_shown_name( const char *name )
{
    static char shown[4][MAX_INPUT_LENGTH];
    static int next = 0;
    char *out = shown[next];
    size_t i;

    next = ( next + 1 ) % 4;
    if ( name == NULL )
        name = "";
    for ( i = 0; name[i] != '\0' && i + 1 < sizeof(shown[0]); i++ )
        out[i] = name[i] == '{' ? '[' : name[i] == '}' ? ']' : name[i];
    out[i] = '\0';
    return out;
}

/*
 * How someone is named to the person they are acting on: by name if the
 * looker can see them, as "an immortal" if they cannot and are staff,
 * and "someone" otherwise (owner, 2026-10-23). For what an actor does
 * TO the looker only -- a poke, a tell, a spell aimed at them, a channel
 * line, things the immortal chose to do to that person. What a room sees
 * goes through PERS and stays "someone", or nothing at all for a
 * wizinvis actor (act() drops it), so an arrival or a poof never says
 * that an immortal is about.
 */
const char *pers_acting_on( CHAR_DATA *ch, CHAR_DATA *looker )
{
    if ( !can_see( looker, ch )
      && !IS_NPC(ch) && is_staff( ch ) )
        return "an immortal";
    return PERS( ch, looker );
}

/*
 * The trust a staff notice about ch -- connecting, entering, leaving,
 * losing link -- goes out at: at least `level', and no lower than ch's
 * WIZINVIS level, so a notice reaches only those who could see them
 * (owner, 2026-10-22). wizinfo compares it with each listener's
 * get_trust(). The log files still record every one.
 */
int staff_notice_level( const CHAR_DATA *ch, int level )
{
    if ( ch != NULL && !IS_NPC(ch) && IS_SET(ch->act, PLR_WIZINVIS) )
        return UMAX( level, ch->invis_level );
    return level;
}

/* A notice naming two people goes out at the higher of their levels, so
   neither is named to staff who could not see them (either may be NULL). */
int staff_notice_level_pair( const CHAR_DATA *a, const CHAR_DATA *b, int level )
{
    return UMAX( staff_notice_level( a, level ), staff_notice_level( b, level ) );
}
bool can_see( CHAR_DATA *ch, const CHAR_DATA *victim )
{
/* RT changed so that WIZ_INVIS has levels */
    if ( ch == victim )
	return true;

    if ( wizinvis_hides( victim, ch ) )
	return false;

    /* The black market dealer and the treasure goblin are seen in their
       own room and nowhere else (blackmarket.c, goblin.c): nothing finds
       them from afar. */
    if ( is_unfindable_mob( victim ) && !black_market_sees( ch, victim ) )
	return false;

    if ( IS_NPC(ch) && IS_AFFECTED2(victim, AFF2_GHOST))
	return false;

    if ( !IS_NPC(victim)
    &&   IS_SET(victim->act, PLR_CLOAKED)
    &&   ch->in_room != victim->in_room
    &&   sight_trust( ch ) < victim->cloak_level )
	return false;

    /*
     * Shadowmeld, checked before the shortcut below rather than after.
     * That shortcut hands every mobile of immortal level perfect sight,
     * and the whole point of melding is to be safe from exactly those
     * while away from the keyboard. aggr_update picks its victims with
     * can_see, so refusing here is what stops them being attacked.
     */
    if ( IS_AFFECTED2(victim, AFF2_SHADOWMELD) && IS_NPC(ch) )
	return false;

    if ( (!IS_NPC(ch)
          && ( IS_SET(ch->act, PLR_HOLYLIGHT) || triforce_sight( ch ) ))
    ||   (IS_NPC(ch) && IS_IMMORTAL(ch)))
	return true;

    if ( IS_AFFECTED(ch, AFF_BLIND) )
	return false;

    if ( room_is_dark( ch->in_room ) && !IS_AFFECTED(ch, AFF_INFRARED) )
	return false;

    if ( IS_AFFECTED(victim, AFF_INVISIBLE)
    &&   !IS_AFFECTED(ch, AFF_DETECT_INVIS) )
	return false;

    if ( IS_AFFECTED2(victim, AFF2_GHOST)
    &&   !IS_AFFECTED(ch, AFF_DETECT_INVIS ) )
	return false;

    /*
     * Stealth and shadowmeld are invisibility without a counter: only
     * holylight and the Triforce, in the shortcut above, see through
     * them. The owner's rule. They used to roll concealment_chance on
     * every look, so a stealthed level 20 in daylight was visible seven
     * looks in ten and blinked in and out between two LOOKs.
     *
     * Whether you get the bit at all is still a skill roll -- STEALTH and
     * SHADOWMELD roll when used -- and striking ends both (damage() for
     * stealth, the meld rules for shadowmeld). A stealthed mobile that is
     * fighting shows itself, as a hiding one does, so a player can always
     * see what is attacking them.
     */
    if ( IS_AFFECTED2(victim, AFF2_STEALTH)
    &&   !( IS_NPC(victim) && victim->fighting != NULL ) )
	return false;

    if ( IS_AFFECTED2(victim, AFF2_SHADOWMELD) )
	return false;

    if ( IS_AFFECTED(victim, AFF_HIDE)
    &&   !IS_AFFECTED(ch, AFF_DETECT_HIDDEN)
    &&   victim->fighting == NULL)
/*    &&   ( IS_NPC(ch) ? !IS_NPC(victim) : IS_NPC(victim) ) )*/
	return false;

    return true;
}


/*
 * True if char can see obj.
 */
bool can_see_obj( CHAR_DATA *ch, const OBJ_DATA *obj )
{
    /* His goods are where he is: LOCATE OBJECT and the rest find nothing. */
    if ( black_market_holds( obj ) && !black_market_sees( ch, black_market_holder( obj ) ) )
        return false;
    if ( cartographer_holds( obj ) && !black_market_sees( ch, cartographer_holder( obj ) ) )
        return false;

    if ( !IS_NPC(ch)
    &&   ( IS_SET(ch->act, PLR_HOLYLIGHT) || triforce_sight( ch ) ) )
        return true;

    if ( IS_SET(obj->extra_flags,ITEM_VIS_DEATH))
	return false;

    if ( IS_AFFECTED( ch, AFF_BLIND ) && obj->item_type != ITEM_POTION)
	return false;

    /* The dealer shows his goods by his own shuttered lantern: he wanders
       into dark rooms and night fields, where LIST would otherwise answer
       that nothing is for sale while he offers one of each. */
    if ( black_market_holds( obj ) )
	return true;
    if ( cartographer_holds( obj ) )
	return true;

    if ( obj->item_type == ITEM_LIGHT && obj->value[2] != 0 )
	return true;

    if ( IS_SET(obj->extra_flags, ITEM_INVIS)
    &&   !IS_AFFECTED(ch, AFF_DETECT_INVIS) )
	return false;

    if ( IS_OBJ_STAT(obj,ITEM_GLOW))
	return true;

    if ( room_is_dark( ch->in_room ) && !IS_AFFECTED(ch, AFF_INFRARED) )
	return false;

    return true;
}


/*
 * True if char can drop obj.
 */
bool can_drop_obj( CHAR_DATA *ch, OBJ_DATA *obj )
{
    /* A dungeon run's creature lets go of nothing while it lives -- GIVE,
       DROP, PUT, an ORDER to any of them: a guardian's vault key is won by
       its death (mob protection, dungeon.c, Dec 2, 2026). */
    if ( dungeon_creature( ch ) && !is_staff( ch ) )
	return false;

    if ( !IS_SET(obj->extra_flags, ITEM_NODROP) )
	return true;

    if ( !IS_NPC(ch) && ch->level >= LEVEL_IMMORTAL )
	return true;

    return false;
}


/*
 * Return ascii name of an item type.
 */
char *item_type_name( OBJ_DATA *obj )
{
    switch ( obj->item_type )
    {
    case ITEM_LIGHT:            return "light";
    case ITEM_SCROLL:           return "scroll";
    case ITEM_WAND:             return "wand";
    case ITEM_STAFF:            return "staff";
    case ITEM_WEAPON:           return "weapon";
    case ITEM_TREASURE:         return "treasure";
    case ITEM_ARMOR:            return "armor";
    case ITEM_POTION:           return "potion";
    case ITEM_FURNITURE:        return "furniture";
    case ITEM_TRASH:            return "trash";
    case ITEM_CLOTHING:         return "clothing";
    case ITEM_CONTAINER:        return "container";
    case ITEM_DRINK_CON:        return "drink container";
    case ITEM_KEY:              return "key";
    case ITEM_FOOD:             return "food";
    case ITEM_MONEY:            return "money";
    case ITEM_BOAT:             return "boat";
    case ITEM_CORPSE_NPC:       return "npc corpse";
    case ITEM_CORPSE_PC:        return "pc corpse";
    case ITEM_FOUNTAIN:         return "fountain";
    case ITEM_PILL:             return "pill";
    case ITEM_MAP:              return "map";
    case ITEM_SCUBA_GEAR:       return "scuba gear";
    case ITEM_PORTAL:		        return "portal";
    case ITEM_MANIPULATION:     return "manipulate";
    case ITEM_SADDLE:           return "saddle";
    case ITEM_HERB:             return "herb";
    case ITEM_SPELL_COMPONENT:  return "spell component";
    case ITEM_SOUL_CONTAINER:   return "soul container";
    case ITEM_ACTION:		return "action";
    case ITEM_CAKE:		return "training food";
    }

    bug( "Item_type_name: unknown type %d.", obj->item_type );
    return "(unknown)";
}


/*
 * Return ascii name of an affect location.
 */
char *affect_loc_name( int location )
{
    switch ( location )
    {
    case APPLY_NONE:            return "none";
    case APPLY_STR:             return "strength";
    case APPLY_DEX:             return "dexterity";
    case APPLY_INT:             return "intelligence";
    case APPLY_WIS:             return "wisdom";
    case APPLY_CON:             return "constitution";
    case APPLY_LCK:             return "luck";
    case APPLY_SEX:             return "sex";
    case APPLY_CLASS:           return "class";
    case APPLY_LEVEL:           return "level";
    case APPLY_AGE:             return "age";
    case APPLY_HEIGHT:          return "height";
    case APPLY_WEIGHT:          return "weight";
    case APPLY_MANA:            return "mana";
    case APPLY_HIT:             return "hp";
    case APPLY_MOVE:            return "moves";
    case APPLY_GOLD:            return "gold";
    case APPLY_EXP:             return "experience";
    case APPLY_AC:              return "armor class";
    case APPLY_HITROLL:         return "hit roll";
    case APPLY_DAMROLL:         return "damage roll";
    case APPLY_SAVING_PARA:     return "save vs paralysis";
    case APPLY_SAVING_ROD:      return "save vs rod";
    case APPLY_SAVING_PETRI:    return "save vs petrification";
    case APPLY_SAVING_BREATH:   return "save vs breath";
    case APPLY_SAVING_SPELL:    return "save vs spell";
    case APPLY_IMMUNITY:        return "immunity";
    }

    bug( "Affect_location_name: unknown location %d.", location );
    return "(unknown)";
}


/*
 * Return ascii name of an affect bit vector.
 */
char *affect_bit_name( long vector )
{
    static char buf[512];

    buf[0] = '\0';
    if ( vector & AFF_BLIND         ) toc_strlcat( buf, " blind", sizeof(buf) );
    if ( vector & AFF_INVISIBLE     ) toc_strlcat( buf, " invisible", sizeof(buf) );
    if ( vector & AFF_DETECT_EVIL   ) toc_strlcat( buf, " detect_evil", sizeof(buf) );
    if ( vector & AFF_DETECT_INVIS  ) toc_strlcat( buf, " detect_invis", sizeof(buf) );
    if ( vector & AFF_DETECT_MAGIC  ) toc_strlcat( buf, " detect_magic", sizeof(buf) );
    if ( vector & AFF_DETECT_HIDDEN ) toc_strlcat( buf, " detect_hidden", sizeof(buf) );
    if ( vector & AFF_SANCTUARY     ) toc_strlcat( buf, " sanctuary", sizeof(buf) );
    if ( vector & AFF_FAERIE_FIRE   ) toc_strlcat( buf, " faerie_fire", sizeof(buf) );
    if ( vector & AFF_INFRARED      ) toc_strlcat( buf, " infrared", sizeof(buf) );
    if ( vector & AFF_CURSE         ) toc_strlcat( buf, " curse", sizeof(buf) );
    if ( vector & AFF_POISON        ) toc_strlcat( buf, " poison", sizeof(buf) );
    if ( vector & AFF_PROTECT       ) toc_strlcat( buf, " protect", sizeof(buf) );
    if ( vector & AFF_SLEEP         ) toc_strlcat( buf, " sleep", sizeof(buf) );
    if ( vector & AFF_SNEAK         ) toc_strlcat( buf, " sneak", sizeof(buf) );
    if ( vector & AFF_HIDE          ) toc_strlcat( buf, " hide", sizeof(buf) );
    if ( vector & AFF_CHARM         ) toc_strlcat( buf, " charm", sizeof(buf) );
    if ( vector & AFF_FLYING        ) toc_strlcat( buf, " flying", sizeof(buf) );
    if ( vector & AFF_PASS_DOOR     ) toc_strlcat( buf, " pass_door", sizeof(buf) );
    if ( vector & AFF_BERSERK       ) toc_strlcat( buf, " berserk", sizeof(buf) );
    if ( vector & AFF_CALM          ) toc_strlcat( buf, " calm", sizeof(buf) );
    if ( vector & AFF_HASTE         ) toc_strlcat( buf, " haste", sizeof(buf) );
    if ( vector & AFF_PLAGUE        ) toc_strlcat( buf, " plague", sizeof(buf) );
    /* Shown "none" before (Dec 2026: a Cursed dungeon floor's creatures
       regenerate). */
    if ( vector & AFF_REGENERATION  ) toc_strlcat( buf, " regeneration", sizeof(buf) );
    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *affect2_bit_name( long vector )
{
    static char buf[512];

    buf[0] = '\0';
    if ( vector & AFF2_HOLD          ) toc_strlcat( buf, " hold", sizeof(buf) );
    if ( vector & AFF2_FLAMING_HOT   ) toc_strlcat( buf, " hot flames", sizeof(buf) );
    if ( vector & AFF2_FLAMING_COLD  ) toc_strlcat( buf, " cold flames", sizeof(buf) );
    if ( vector & AFF2_PARALYSIS     ) toc_strlcat( buf, " paralysis", sizeof(buf) );
    if ( vector & AFF2_DARK_VISION   ) toc_strlcat( buf, " dark_vision", sizeof(buf) );
    if ( vector & AFF2_DETECT_GOOD   ) toc_strlcat( buf, " detect_good", sizeof(buf) );
    if ( vector & AFF2_STEALTH       ) toc_strlcat( buf, " stealth", sizeof(buf) );
    if ( vector & AFF2_SHADOWMELD    ) toc_strlcat( buf, " shadowmeld", sizeof(buf) );
    if ( vector & AFF2_STUNNED       ) toc_strlcat( buf, " stunned", sizeof(buf) );
    if ( vector & AFF2_NO_RECOVER   ) toc_strlcat( buf,  " sleepless", sizeof(buf) );
    if ( vector & AFF2_FORCE_SWORD  ) toc_strlcat( buf,  " force_sword", sizeof(buf) );
    if ( vector & AFF2_GHOST	    ) toc_strlcat( buf,  " ghostly_presence", sizeof(buf) );
    if ( vector & AFF2_DIVINE_PROT  ) toc_strlcat( buf,  " divine protection", sizeof(buf) );
    return (buf[0] != '\0' ) ? buf+1 : "none";
}
/*
 * Return ascii name of extra flags vector.
 */
char *extra_bit_name( int extra_flags )
{
    static char buf[512];

    buf[0] = '\0';
    if ( extra_flags & ITEM_GLOW         ) toc_strlcat( buf, " glow", sizeof(buf) );
    if ( extra_flags & ITEM_HUM          ) toc_strlcat( buf, " hum", sizeof(buf) );
    if ( extra_flags & ITEM_DARK         ) toc_strlcat( buf, " dark", sizeof(buf) );
    if ( extra_flags & ITEM_LOCK         ) toc_strlcat( buf, " lock", sizeof(buf) );
    if ( extra_flags & ITEM_EVIL         ) toc_strlcat( buf, " evil", sizeof(buf) );
    if ( extra_flags & ITEM_INVIS        ) toc_strlcat( buf, " invis", sizeof(buf) );
    if ( extra_flags & ITEM_MAGIC        ) toc_strlcat( buf, " magic", sizeof(buf) );
    if ( extra_flags & ITEM_NODROP       ) toc_strlcat( buf, " nodrop", sizeof(buf) );
    if ( extra_flags & ITEM_BLESS        ) toc_strlcat( buf, " bless", sizeof(buf) );
    if ( extra_flags & ITEM_DAMAGED        ) toc_strlcat( buf, " damaged", sizeof(buf) );
    if ( extra_flags & ITEM_HEATED         ) toc_strlcat( buf, " heated", sizeof(buf) );
    if ( extra_flags & ITEM_ANTI_GOOD    ) toc_strlcat( buf, " anti-good", sizeof(buf) );
    if ( extra_flags & ITEM_ANTI_EVIL    ) toc_strlcat( buf, " anti-evil", sizeof(buf) );
    if ( extra_flags & ITEM_ANTI_NEUTRAL ) toc_strlcat( buf, " anti-neutral", sizeof(buf) );
    if ( extra_flags & ITEM_NOREMOVE     ) toc_strlcat( buf, " noremove", sizeof(buf) );
    if ( extra_flags & ITEM_INVENTORY    ) toc_strlcat( buf, " inventory", sizeof(buf) );
    if ( extra_flags & ITEM_NOPURGE      ) toc_strlcat( buf, " nopurge", sizeof(buf) );
    if ( extra_flags & ITEM_VIS_DEATH    ) toc_strlcat( buf, " vis_death", sizeof(buf) );
    if ( extra_flags & ITEM_ROT_DEATH    ) toc_strlcat( buf, " rot_death", sizeof(buf) );
    if ( extra_flags & ITEM_METAL        ) toc_strlcat( buf, " metal", sizeof(buf) );
    if ( extra_flags & ITEM_BOUNCE       ) toc_strlcat( buf, " bounce", sizeof(buf) );
    if ( extra_flags & ITEM_TPORT        ) toc_strlcat( buf, " Tport", sizeof(buf) );
    if ( extra_flags & ITEM_NOIDENTIFY   ) toc_strlcat( buf, " no_identify", sizeof(buf) );
    if ( extra_flags & ITEM_NOLOCATE     ) toc_strlcat( buf, " no_locate", sizeof(buf) );
    if ( extra_flags & ITEM_RACE_RESTRICTED) toc_strlcat( buf, " race_restrict", sizeof(buf) );
    if ( extra_flags & ITEM_ADD_AFFECT   ) toc_strlcat( buf, " aff_wearer", sizeof(buf) );
    if ( extra_flags & ITEM_EMBALMED	 ) toc_strlcat( buf, " embalmed", sizeof(buf) );
    if ( extra_flags & ITEM_FLAGS2       ) toc_strlcat( buf, " flags2", sizeof(buf) );
    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *extra2_bit_name( int extra_flags )
{
 static char buf[512];

  buf[0] = '\0';
  if ( extra_flags & ITEM2_HUMAN_ONLY        ) toc_strlcat( buf, " humans only", sizeof(buf) );
  if ( extra_flags & ITEM2_ELF_ONLY          ) toc_strlcat( buf, " elves only", sizeof(buf) );
  if ( extra_flags & ITEM2_DWARF_ONLY        ) toc_strlcat( buf, " dwarves only", sizeof(buf) );
  if ( extra_flags & ITEM2_HALFLING_ONLY     ) toc_strlcat( buf, " halflings only", sizeof(buf) );
  if ( extra_flags & ITEM2_ADD_INVIS         ) toc_strlcat( buf, " add_invis", sizeof(buf) );
  if ( extra_flags & ITEM2_ADD_DETECT_INVIS  ) toc_strlcat( buf, " detect_invis", sizeof(buf) );
  if ( extra_flags & ITEM2_ADD_FLY           ) toc_strlcat( buf, " add_flying", sizeof(buf) );
  if ( extra_flags & ITEM2_NO_CAN_SEE        ) toc_strlcat( buf, " no_can_see", sizeof(buf) );
  if ( extra_flags & ITEM2_NOSTEAL	     ) toc_strlcat( buf, " no_steal", sizeof(buf) );
  return ( buf[0] != '\0' ) ? buf+1 : "none";

}
/* return ascii name of an act vector */
char *act_bit_name( long act_flags )
{
    static char buf[512];

    buf[0] = '\0';

    if (IS_SET(act_flags,ACT_IS_NPC))
    {
	toc_strlcat( buf, " npc", sizeof(buf) );
	if (act_flags & ACT_SENTINEL    ) toc_strlcat( buf, " sentinel", sizeof(buf) );
	if (act_flags & ACT_SCAVENGER   ) toc_strlcat( buf, " scavenger", sizeof(buf) );
	if (act_flags & ACT_AGGRESSIVE  ) toc_strlcat( buf, " aggressive", sizeof(buf) );
	if (act_flags & ACT_STAY_AREA   ) toc_strlcat( buf, " stay_area", sizeof(buf) );
	if (act_flags & ACT_WIMPY       ) toc_strlcat( buf, " wimpy", sizeof(buf) );
	if (act_flags & ACT_PET         ) toc_strlcat( buf, " pet", sizeof(buf) );
	if (act_flags & ACT_TRAIN       ) toc_strlcat( buf, " train", sizeof(buf) );
	if (act_flags & ACT_PRACTICE    ) toc_strlcat( buf, " practice", sizeof(buf) );
	if (act_flags & ACT_UNDEAD      ) toc_strlcat( buf, " undead", sizeof(buf) );
	if (act_flags & ACT_CLERIC      ) toc_strlcat( buf, " cleric", sizeof(buf) );
	if (act_flags & ACT_MAGE        ) toc_strlcat( buf, " mage", sizeof(buf) );
	if (act_flags & ACT_THIEF       ) toc_strlcat( buf, " thief", sizeof(buf) );
	if (act_flags & ACT_WARRIOR     ) toc_strlcat( buf, " warrior", sizeof(buf) );
	if (act_flags & ACT_NOALIGN     ) toc_strlcat( buf, " no_align", sizeof(buf) );
	if (act_flags & ACT_NOPURGE     ) toc_strlcat( buf, " no_purge", sizeof(buf) );
	if (act_flags & ACT_IS_HEALER   ) toc_strlcat( buf, " healer", sizeof(buf) );
	if (act_flags & ACT_GAIN        ) toc_strlcat( buf, " skill_train", sizeof(buf) );
	if (act_flags & ACT_UPDATE_ALWAYS) toc_strlcat( buf, " update_always", sizeof(buf) );
	if (act_flags & ACT_NOSHOVE     ) toc_strlcat( buf, " no_shove", sizeof(buf) );
	if (act_flags & ACT_MOUNTABLE   ) toc_strlcat( buf, " mountable", sizeof(buf) );
        if (act_flags & ACT_NOKILL	) toc_strlcat( buf, " nokill", sizeof(buf) );
    }
    else
    {
	toc_strlcat( buf, " player", sizeof(buf) );
	if (act_flags & PLR_BOUGHT_PET  ) toc_strlcat( buf, " owner", sizeof(buf) );
	if (act_flags & PLR_AUTOASSIST  ) toc_strlcat( buf, " autoassist", sizeof(buf) );
	if (act_flags & PLR_AUTOEXIT    ) toc_strlcat( buf, " autoexit", sizeof(buf) );
	if (act_flags & PLR_AUTOLOOT    ) toc_strlcat( buf, " autoloot", sizeof(buf) );
	if (act_flags & PLR_AUTOSAC     ) toc_strlcat( buf, " autosac", sizeof(buf) );
	if (act_flags & PLR_AUTOGOLD    ) toc_strlcat( buf, " autogold", sizeof(buf) );
	if (act_flags & PLR_AUTOSPLIT   ) toc_strlcat( buf, " autosplit", sizeof(buf) );
	if (act_flags & PLR_HOLYLIGHT   ) toc_strlcat( buf, " holy_light", sizeof(buf) );
	if (act_flags & PLR_WIZINVIS    ) toc_strlcat( buf, " wizinvis", sizeof(buf) );
	if (act_flags & PLR_CANLOOT     ) toc_strlcat( buf, " loot_corpse", sizeof(buf) );
	if (act_flags & PLR_NOSUMMON    ) toc_strlcat( buf, " no_summon", sizeof(buf) );
	if (act_flags & PLR_NOFOLLOW    ) toc_strlcat( buf, " no_follow", sizeof(buf) );
	if (act_flags & PLR_FREEZE      ) toc_strlcat( buf, " frozen", sizeof(buf) );
	if (act_flags & PLR_WANTED      ) toc_strlcat( buf, " wanted", sizeof(buf) );
    }
    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *act2_bit_name( long act_flags, long act_flags2 )
{
    static char buf[512];

    buf[0] = '\0';

    if (IS_SET(act_flags,ACT_IS_NPC))
    {
	if (act_flags2 & ACT2_LYCANTH      ) toc_strlcat( buf, " lycanthropy", sizeof(buf) );
	if (act_flags2 & ACT2_NO_TPORT      ) toc_strlcat( buf, " YES!", sizeof(buf) );

    }
    else
    {                 /*PLR_*/
	if (act_flags2 & ACT2_NO_TPORT ) toc_strlcat( buf, " YES!", sizeof(buf) );
    }
    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *comm_bit_name(long comm_flags)
{
    static char buf[512];

    buf[0] = '\0';

    if (comm_flags & COMM_QUIET         ) toc_strlcat( buf, " quiet", sizeof(buf) );
    if (comm_flags & COMM_DEAF          ) toc_strlcat( buf, " deaf", sizeof(buf) );
    if (comm_flags & COMM_NOWIZ         ) toc_strlcat( buf, " no_wiz", sizeof(buf) );
    if (comm_flags & COMM_NOGRATZ       ) toc_strlcat( buf, " no_gratz", sizeof(buf) );
    if (comm_flags & COMM_NOGOSSIP      ) toc_strlcat( buf, " no_gossip", sizeof(buf) );
    if (comm_flags & COMM_NOQUESTION    ) toc_strlcat( buf, " no_question", sizeof(buf) );
    if (comm_flags & COMM_NOMUSIC       ) toc_strlcat( buf, " no_music", sizeof(buf) );
    if (comm_flags & COMM_COMPACT       ) toc_strlcat( buf, " compact", sizeof(buf) );
    if (comm_flags & COMM_BRIEF         ) toc_strlcat( buf, " brief", sizeof(buf) );
    if (comm_flags & COMM_PROMPT        ) toc_strlcat( buf, " prompt", sizeof(buf) );
    if (comm_flags & COMM_COMBINE       ) toc_strlcat( buf, " combine", sizeof(buf) );
    if (comm_flags & COMM_NOEMOTE       ) toc_strlcat( buf, " no_emote", sizeof(buf) );
    if (comm_flags & COMM_NOSHOUT       ) toc_strlcat( buf, " no_shout", sizeof(buf) );
    if (comm_flags & COMM_SHOUTBAN      ) toc_strlcat( buf, " shout_ban", sizeof(buf) );
    if (comm_flags & COMM_NOTELL        ) toc_strlcat( buf, " no_tell", sizeof(buf) );
    if (comm_flags & COMM_NOCHANNELS    ) toc_strlcat( buf, " no_channels", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *imm_bit_name(long imm_flags)
{
    static char buf[512];

    buf[0] = '\0';

    if (imm_flags & IMM_SUMMON          ) toc_strlcat( buf, " summon", sizeof(buf) );
    if (imm_flags & IMM_CHARM           ) toc_strlcat( buf, " charm", sizeof(buf) );
    if (imm_flags & IMM_MAGIC           ) toc_strlcat( buf, " magic", sizeof(buf) );
    if (imm_flags & IMM_WEAPON          ) toc_strlcat( buf, " weapon", sizeof(buf) );
    if (imm_flags & IMM_BASH            ) toc_strlcat( buf, " blunt", sizeof(buf) );
    if (imm_flags & IMM_PIERCE          ) toc_strlcat( buf, " piercing", sizeof(buf) );
    if (imm_flags & IMM_SLASH           ) toc_strlcat( buf, " slashing", sizeof(buf) );
    if (imm_flags & IMM_FIRE            ) toc_strlcat( buf, " fire", sizeof(buf) );
    if (imm_flags & IMM_COLD            ) toc_strlcat( buf, " cold", sizeof(buf) );
    if (imm_flags & IMM_LIGHTNING       ) toc_strlcat( buf, " lightning", sizeof(buf) );
    if (imm_flags & IMM_ACID            ) toc_strlcat( buf, " acid", sizeof(buf) );
    if (imm_flags & IMM_POISON          ) toc_strlcat( buf, " poison", sizeof(buf) );
    if (imm_flags & IMM_NEGATIVE        ) toc_strlcat( buf, " negative", sizeof(buf) );
    if (imm_flags & IMM_HOLY            ) toc_strlcat( buf, " holy", sizeof(buf) );
    if (imm_flags & IMM_ENERGY          ) toc_strlcat( buf, " energy", sizeof(buf) );
    if (imm_flags & IMM_MENTAL          ) toc_strlcat( buf, " mental", sizeof(buf) );
    if (imm_flags & IMM_DISEASE         ) toc_strlcat( buf, " disease", sizeof(buf) );
    if (imm_flags & IMM_DROWNING        ) toc_strlcat( buf, " drowning", sizeof(buf) );
    if (imm_flags & IMM_LIGHT           ) toc_strlcat( buf, " light", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *res_bit_name(long res_flags)
{
    static char buf[512];

    buf[0] = '\0';

    if (res_flags & RES_CHARM         ) toc_strlcat( buf, " charm", sizeof(buf) );
    if (res_flags & RES_MAGIC         ) toc_strlcat( buf, " magic", sizeof(buf) );
    if (res_flags & RES_WEAPON        ) toc_strlcat( buf, " weapon", sizeof(buf) );
    if (res_flags & RES_BASH          ) toc_strlcat( buf, " bash", sizeof(buf) );
    if (res_flags & RES_PIERCE        ) toc_strlcat( buf, " pierce", sizeof(buf) );
    if (res_flags & RES_SLASH         ) toc_strlcat( buf, " slash", sizeof(buf) );
    if (res_flags & RES_FIRE          ) toc_strlcat( buf, " fire", sizeof(buf) );
    if (res_flags & RES_COLD          ) toc_strlcat( buf, " cold", sizeof(buf) );
    if (res_flags & RES_LIGHTNING     ) toc_strlcat( buf, " lightning", sizeof(buf) );
    if (res_flags & RES_ACID          ) toc_strlcat( buf, " acid", sizeof(buf) );
    if (res_flags & RES_POISON        ) toc_strlcat( buf, " poison", sizeof(buf) );
    if (res_flags & RES_NEGATIVE      ) toc_strlcat( buf, " negative", sizeof(buf) );
    if (res_flags & RES_HOLY          ) toc_strlcat( buf, " holy", sizeof(buf) );
    if (res_flags & RES_ENERGY        ) toc_strlcat( buf, " energy", sizeof(buf) );
    if (res_flags & RES_MENTAL        ) toc_strlcat( buf, " mental", sizeof(buf) );
    if (res_flags & RES_DISEASE       ) toc_strlcat( buf, " disease", sizeof(buf) );
    if (res_flags & RES_DROWNING      ) toc_strlcat( buf, " drowning", sizeof(buf) );
    if (res_flags & RES_LIGHT         ) toc_strlcat( buf, " light", sizeof(buf) );
    if (res_flags & RES_WIND          ) toc_strlcat( buf, " wind", sizeof(buf) );
    if (res_flags & RES_FLAGS2        ) toc_strlcat( buf, " flags2", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";

}
char *vuln_bit_name(long vuln_flags)
{
    static char buf[512];

    buf[0] = '\0';

    if (vuln_flags & VULN_MAGIC          ) toc_strlcat( buf, " magic", sizeof(buf) );
    if (vuln_flags & VULN_WEAPON         ) toc_strlcat( buf, " weapon", sizeof(buf) );
    if (vuln_flags & VULN_BASH           ) toc_strlcat( buf, " bash", sizeof(buf) );
    if (vuln_flags & VULN_PIERCE         ) toc_strlcat( buf, " pierce", sizeof(buf) );
    if (vuln_flags & VULN_SLASH          ) toc_strlcat( buf, " slash", sizeof(buf) );
    if (vuln_flags & VULN_FIRE           ) toc_strlcat( buf, " fire", sizeof(buf) );
    if (vuln_flags & VULN_COLD           ) toc_strlcat( buf, " cold", sizeof(buf) );
    if (vuln_flags & VULN_LIGHTNING      ) toc_strlcat( buf, " lightning", sizeof(buf) );
    if (vuln_flags & VULN_ACID           ) toc_strlcat( buf, " acid", sizeof(buf) );
    if (vuln_flags & VULN_POISON         ) toc_strlcat( buf, " poison", sizeof(buf) );
    if (vuln_flags & VULN_NEGATIVE       ) toc_strlcat( buf, " negative", sizeof(buf) );
    if (vuln_flags & VULN_HOLY           ) toc_strlcat( buf, " holy", sizeof(buf) );
    if (vuln_flags & VULN_ENERGY         ) toc_strlcat( buf, " energy", sizeof(buf) );
    if (vuln_flags & VULN_MENTAL         ) toc_strlcat( buf, " mental", sizeof(buf) );
    if (vuln_flags & VULN_DISEASE        ) toc_strlcat( buf, " disease", sizeof(buf) );
    if (vuln_flags & VULN_DROWNING       ) toc_strlcat( buf, " drowning", sizeof(buf) );
    if (vuln_flags & VULN_LIGHT          ) toc_strlcat( buf, " light", sizeof(buf) );
    if (vuln_flags & VULN_WIND           ) toc_strlcat( buf, " wind", sizeof(buf) );
    if (vuln_flags & VULN_IRON           ) toc_strlcat( buf, " iron", sizeof(buf) );
    if (vuln_flags & VULN_WOOD           ) toc_strlcat( buf, " wood", sizeof(buf) );
    if (vuln_flags & VULN_SILVER         ) toc_strlcat( buf, " silver", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";

}

char *imm2_bit_name(long imm_flags)
{
    static char buf[512];

    UNUSED_PARAM(imm_flags);
    buf[0] = '\0';

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}
char *wear_bit_name(int wear_flags)
{
    static char buf[512];

    buf [0] = '\0';
    if (wear_flags & ITEM_TAKE          ) toc_strlcat( buf, " take", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_FINGER   ) toc_strlcat( buf, " finger", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_NECK     ) toc_strlcat( buf, " neck", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_BODY     ) toc_strlcat( buf, " torso", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_HEAD     ) toc_strlcat( buf, " head", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_LEGS     ) toc_strlcat( buf, " legs", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_FEET     ) toc_strlcat( buf, " feet", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_HANDS    ) toc_strlcat( buf, " hands", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_ARMS     ) toc_strlcat( buf, " arms", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_SHIELD   ) toc_strlcat( buf, " shield", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_ABOUT    ) toc_strlcat( buf, " body", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_WAIST    ) toc_strlcat( buf, " waist", sizeof(buf) );
    if (wear_flags & ITEM_WEAR_WRIST    ) toc_strlcat( buf, " wrist", sizeof(buf) );
    if (wear_flags & ITEM_WIELD         ) toc_strlcat( buf, " wield", sizeof(buf) );
    if (wear_flags & ITEM_HOLD          ) toc_strlcat( buf, " hold", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *form_bit_name(long form_flags)
{
    static char buf[512];

    buf[0] = '\0';
    if (form_flags & FORM_POISON        ) toc_strlcat( buf, " poison", sizeof(buf) );
    else if (form_flags & FORM_EDIBLE   ) toc_strlcat( buf, " edible", sizeof(buf) );
    if (form_flags & FORM_MAGICAL       ) toc_strlcat( buf, " magical", sizeof(buf) );
    if (form_flags & FORM_INSTANT_DECAY ) toc_strlcat( buf, " instant_rot", sizeof(buf) );
    if (form_flags & FORM_OTHER         ) toc_strlcat( buf, " other", sizeof(buf) );
    if (form_flags & FORM_ANIMAL        ) toc_strlcat( buf, " animal", sizeof(buf) );
    if (form_flags & FORM_SENTIENT      ) toc_strlcat( buf, " sentient", sizeof(buf) );
    if (form_flags & FORM_UNDEAD        ) toc_strlcat( buf, " undead", sizeof(buf) );
    if (form_flags & FORM_CONSTRUCT     ) toc_strlcat( buf, " construct", sizeof(buf) );
    if (form_flags & FORM_MIST          ) toc_strlcat( buf, " mist", sizeof(buf) );
    if (form_flags & FORM_INTANGIBLE    ) toc_strlcat( buf, " intangible", sizeof(buf) );
    if (form_flags & FORM_BIPED         ) toc_strlcat( buf, " biped", sizeof(buf) );
    if (form_flags & FORM_CENTAUR       ) toc_strlcat( buf, " centaur", sizeof(buf) );
    if (form_flags & FORM_INSECT        ) toc_strlcat( buf, " insect", sizeof(buf) );
    if (form_flags & FORM_SPIDER        ) toc_strlcat( buf, " spider", sizeof(buf) );
    if (form_flags & FORM_CRUSTACEAN    ) toc_strlcat( buf, " crustacean", sizeof(buf) );
    if (form_flags & FORM_WORM          ) toc_strlcat( buf, " worm", sizeof(buf) );
    if (form_flags & FORM_BLOB          ) toc_strlcat( buf, " blob", sizeof(buf) );
    if (form_flags & FORM_MAMMAL        ) toc_strlcat( buf, " mammal", sizeof(buf) );
    if (form_flags & FORM_BIRD          ) toc_strlcat( buf, " bird", sizeof(buf) );
    if (form_flags & FORM_REPTILE       ) toc_strlcat( buf, " reptile", sizeof(buf) );
    if (form_flags & FORM_SNAKE         ) toc_strlcat( buf, " snake", sizeof(buf) );
    if (form_flags & FORM_DRAGON        ) toc_strlcat( buf, " dragon", sizeof(buf) );
    if (form_flags & FORM_AMPHIBIAN     ) toc_strlcat( buf, " amphibian", sizeof(buf) );
    if (form_flags & FORM_FISH          ) toc_strlcat( buf, " fish", sizeof(buf) );
    if (form_flags & FORM_COLD_BLOOD    ) toc_strlcat( buf, " cold_blooded", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *part_bit_name(long part_flags)
{
    static char buf[512];

    buf[0] = '\0';
    if (part_flags & PART_HEAD          ) toc_strlcat( buf, " head", sizeof(buf) );
    if (part_flags & PART_ARMS          ) toc_strlcat( buf, " arms", sizeof(buf) );
    if (part_flags & PART_LEGS          ) toc_strlcat( buf, " legs", sizeof(buf) );
    if (part_flags & PART_HEART         ) toc_strlcat( buf, " heart", sizeof(buf) );
    if (part_flags & PART_BRAINS        ) toc_strlcat( buf, " brains", sizeof(buf) );
    if (part_flags & PART_GUTS          ) toc_strlcat( buf, " guts", sizeof(buf) );
    if (part_flags & PART_HANDS         ) toc_strlcat( buf, " hands", sizeof(buf) );
    if (part_flags & PART_FEET          ) toc_strlcat( buf, " feet", sizeof(buf) );
    if (part_flags & PART_FINGERS       ) toc_strlcat( buf, " fingers", sizeof(buf) );
    if (part_flags & PART_EAR           ) toc_strlcat( buf, " ears", sizeof(buf) );
    if (part_flags & PART_EYE           ) toc_strlcat( buf, " eyes", sizeof(buf) );
    if (part_flags & PART_LONG_TONGUE   ) toc_strlcat( buf, " long_tongue", sizeof(buf) );
    if (part_flags & PART_EYESTALKS     ) toc_strlcat( buf, " eyestalks", sizeof(buf) );
    if (part_flags & PART_TENTACLES     ) toc_strlcat( buf, " tentacles", sizeof(buf) );
    if (part_flags & PART_FINS          ) toc_strlcat( buf, " fins", sizeof(buf) );
    if (part_flags & PART_WINGS         ) toc_strlcat( buf, " wings", sizeof(buf) );
    if (part_flags & PART_TAIL          ) toc_strlcat( buf, " tail", sizeof(buf) );
    if (part_flags & PART_CLAWS         ) toc_strlcat( buf, " claws", sizeof(buf) );
    if (part_flags & PART_FANGS         ) toc_strlcat( buf, " fangs", sizeof(buf) );
    if (part_flags & PART_HORNS         ) toc_strlcat( buf, " horns", sizeof(buf) );
    if (part_flags & PART_SCALES        ) toc_strlcat( buf, " scales", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *weapon_bit_name(int weapon_flags)
{
    static char buf[512];

    buf[0] = '\0';
    if (weapon_flags & WEAPON_FLAMING   ) toc_strlcat( buf, " flaming", sizeof(buf) );
    if (weapon_flags & WEAPON_FROST     ) toc_strlcat( buf, " frost", sizeof(buf) );
    if (weapon_flags & WEAPON_VAMPIRIC  ) toc_strlcat( buf, " vampiric", sizeof(buf) );
    if (weapon_flags & WEAPON_SHARP     ) toc_strlcat( buf, " sharp", sizeof(buf) );
    if (weapon_flags & WEAPON_VORPAL    ) toc_strlcat( buf, " vorpal", sizeof(buf) );
    if (weapon_flags & WEAPON_TWO_HANDS ) toc_strlcat( buf, " two-handed", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *off_bit_name(long off_flags)
{
    static char buf[512];

    buf[0] = '\0';

    if (off_flags & OFF_AREA_ATTACK       ) toc_strlcat( buf, " area attack", sizeof(buf) );
    if (off_flags & OFF_BACKSTAB          ) toc_strlcat( buf, " backstab", sizeof(buf) );
    if (off_flags & OFF_BASH              ) toc_strlcat( buf, " bash", sizeof(buf) );
    if (off_flags & OFF_BERSERK           ) toc_strlcat( buf, " berserk", sizeof(buf) );
    if (off_flags & OFF_DISARM            ) toc_strlcat( buf, " disarm", sizeof(buf) );
    if (off_flags & OFF_DODGE             ) toc_strlcat( buf, " dodge", sizeof(buf) );
    if (off_flags & OFF_FADE              ) toc_strlcat( buf, " fade", sizeof(buf) );
    if (off_flags & OFF_FAST              ) toc_strlcat( buf, " fast", sizeof(buf) );
    if (off_flags & OFF_KICK              ) toc_strlcat( buf, " kick", sizeof(buf) );
    if (off_flags & OFF_KICK_DIRT         ) toc_strlcat( buf, " kick_dirt", sizeof(buf) );
    if (off_flags & OFF_PARRY             ) toc_strlcat( buf, " parry", sizeof(buf) );
    if (off_flags & OFF_RESCUE            ) toc_strlcat( buf, " rescue", sizeof(buf) );
    if (off_flags & OFF_TAIL              ) toc_strlcat( buf, " tail", sizeof(buf) );
    if (off_flags & OFF_TRIP              ) toc_strlcat( buf, " trip", sizeof(buf) );
    if (off_flags & OFF_CRUSH             ) toc_strlcat( buf, " crush", sizeof(buf) );
    if (off_flags & ASSIST_ALL            ) toc_strlcat( buf, " assist_all", sizeof(buf) );
    if (off_flags & ASSIST_ALIGN          ) toc_strlcat( buf, " assist_align", sizeof(buf) );
    if (off_flags & ASSIST_RACE           ) toc_strlcat( buf, " assist_race", sizeof(buf) );
    if (off_flags & ASSIST_PLAYERS        ) toc_strlcat( buf, " assist_players", sizeof(buf) );
    if (off_flags & ASSIST_GUARD          ) toc_strlcat( buf, " assist_guard", sizeof(buf) );
    if (off_flags & ASSIST_VNUM           ) toc_strlcat( buf, " assist_vnum", sizeof(buf) );
    if (off_flags & OFF_SUMMONER          ) toc_strlcat( buf, " off_summoner", sizeof(buf) );
    if (off_flags & NEEDS_MASTER          ) toc_strlcat( buf, " needs_master", sizeof(buf) );
    if (off_flags & OFF_ATTACK_DOOR_OPENER) toc_strlcat( buf, " attack_opener", sizeof(buf) );
    if (off_flags & OFF_FLAGS2            ) toc_strlcat( buf, " off_flags2", sizeof(buf) );
    return ( buf[0] != '\0' ) ? buf+1 : "none";
}


char *off2_bit_name(long off_flags)
{
    static char buf[512];

    buf[0] = '\0';

    if (off_flags & OFF2_HUNTER        ) toc_strlcat( buf, " hunter", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

char *room_flag_name(int room_flag)
{
    static char buf[512];

    buf[0] = '\0';
    if (room_flag & ROOM_DARK         ) toc_strlcat( buf, " Dark", sizeof(buf) );
    if (room_flag & ROOM_JAIL         ) toc_strlcat( buf, " Jail", sizeof(buf) );
    if (room_flag & ROOM_NO_MOB       ) toc_strlcat( buf, " No_Mob", sizeof(buf) );
    if (room_flag & ROOM_INDOORS      ) toc_strlcat( buf, " Indoors", sizeof(buf) );
    if (room_flag & ROOM_RIVER        ) toc_strlcat( buf, " River", sizeof(buf) );
    if (room_flag & ROOM_TELEPORT     ) toc_strlcat( buf, " Tport", sizeof(buf) );
    if (room_flag & ROOM_CULT_ENTRANCE) toc_strlcat( buf, " Cult_ent", sizeof(buf) );
    if (room_flag & ROOM_AFFECTED_BY  ) toc_strlcat( buf, " affected_by", sizeof(buf) );
    if (room_flag & ROOM_DT	      ) toc_strlcat( buf, " death_trap", sizeof(buf) );
    if (room_flag & ROOM_PRIVATE      ) toc_strlcat( buf, " Private", sizeof(buf) );
    if (room_flag & ROOM_SAFE         ) toc_strlcat( buf, " Safe", sizeof(buf) );
    if (room_flag & ROOM_SOLITARY     ) toc_strlcat( buf, " Solitary", sizeof(buf) );
    if (room_flag & ROOM_PET_SHOP     ) toc_strlcat( buf, " Pet_Shop", sizeof(buf) );
    if (room_flag & ROOM_NO_RECALL    ) toc_strlcat( buf, " No_Recall", sizeof(buf) );
    if (room_flag & ROOM_IMP_ONLY     ) toc_strlcat( buf, " Imp_Only", sizeof(buf) );
    if (room_flag & ROOM_GODS_ONLY    ) toc_strlcat( buf, " Gods_Only", sizeof(buf) );
    if (room_flag & ROOM_HEROES_ONLY  ) toc_strlcat( buf, " Heroes_Only", sizeof(buf) );
    if (room_flag & ROOM_NEWBIES_ONLY ) toc_strlcat( buf, " Newbies_Only", sizeof(buf) );
    if (room_flag & ROOM_LAW          ) toc_strlcat( buf, " Law", sizeof(buf) );
    if (room_flag & ROOM_HP_REGEN     ) toc_strlcat( buf, " Hp_Regen", sizeof(buf) );
    if (room_flag & ROOM_MANA_REGEN   ) toc_strlcat( buf, " Mana_Regen", sizeof(buf) );
    if (room_flag & ROOM_ARENA        ) toc_strlcat( buf, " Arena", sizeof(buf) );
    if (room_flag & ROOM_CASTLE_JOIN  ) toc_strlcat( buf, " Castle_Join", sizeof(buf) );
    if (room_flag & ROOM_SILENT       ) toc_strlcat( buf, " Silent", sizeof(buf) );
    if (room_flag & ROOM_BFS_MARK     ) toc_strlcat( buf, " hunt mark", sizeof(buf) );
    if (room_flag & ROOM_FLAGS2       ) toc_strlcat( buf, " Flags2", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";


}

char *room_flag2_name(int room_flag)
{
    static char buf[512];

    buf[0] = '\0';
    if (room_flag & ROOM2_NO_TPORT         ) toc_strlcat( buf, " No_Tport", sizeof(buf) );
    if (room_flag & ROOM2_BANK             ) toc_strlcat( buf, " Bank", sizeof(buf) );

    return ( buf[0] != '\0' ) ? buf+1 : "none";
}

/*
 * Give an affect to a room.
 */
void affect_to_room( ROOM_INDEX_DATA *pRoom, ROOM_AFF_DATA *raf )
{
    raf->next   = room_aff_list;
    room_aff_list   = raf;

    SET_BIT(pRoom->room_flags, ROOM_AFFECTED_BY);
    return;
}

/*
 * Remove an affect from a room.
 */
void remove_room_affect( ROOM_INDEX_DATA *pRoom, ROOM_AFF_DATA *raf )
{
  ROOM_AFF_DATA *aff, *affNext, *affPrev;

    if ( pRoom->affected == NULL )
    {
	bug( "Room_Aff_remove: no affect.", 0 );
	return;
    }

    if( raf->room != pRoom)
    {
      bug("Room_Aff_Remove: Affect does not go with room.",0 );
      return;
    }


    for ( aff = room_aff_list, affPrev = NULL; aff != NULL; aff = affNext )
    {

       affNext = aff->next;
       if( aff == raf )
          break;
       affPrev = aff;
    }

    if( aff != NULL)
    {
	if(affPrev == NULL)
	   room_aff_list = affNext;
	else
	   affPrev->next = affNext;
    }

    REMOVE_BIT(pRoom->room_flags, ROOM_AFFECTED_BY);
    free_mem( pRoom->affected, sizeof(*raf) );

    pRoom->affected = NULL;
    return;
}

void room_affect(CHAR_DATA *ch, ROOM_INDEX_DATA *pRoom, int door)
{
    ROOM_AFF_DATA *raf;
    AFFECT_DATA   af;
    int dam;

    raf = pRoom->affected;

    if ( raf == NULL )
        return;   /* room flag set but no affect data */

    if(raf->aff_exit != 10 && raf->aff_exit != door)
      return;

/*    if(raf->dam_dice == 0 &&
      (raf->bitvector == NULL || raf->bitvector2 == NULL) )*/

/* Above if statement commented out because it gives 2 pointer errors
   and replaced with the if statement shown below - Rico */

    if (raf->dam_dice == 0 &&
        (!raf->bitvector || !raf->bitvector2))
        return;

    switch(raf->type)
    {
      case STINKING_CLOUD:

	 if(ch->level < raf->level || !saves_spell(raf->level, ch) )
	 {
	   af.type        = gsn_poison;
	   af.level       = raf->level;
	   af.duration    = raf->duration;
	   af.location    = raf->location;
	   af.modifier    = raf->modifier;
	   af.bitvector   = raf->bitvector;
	   af.bitvector2  = raf->bitvector2;
	   affect_to_char(ch,&af);

	   send_to_char("Poison gas! <cough> <cough> <choke>\n\r",ch);
	   dam = dice(raf->dam_dice,raf->dam_number);
	   damage( ch, ch, dam, gsn_poison, DAM_POISON );
	 }
	 else
	 {
	   send_to_char("You choke and gag on noxious fumes that fill the air.\n\r",ch);
	 }
      break;
      case VOLCANIC:
	   send_to_char("You sweat profusely, and your skin burns.\n\r",ch);
	   act("$n sweats profusely, and $m skin is very red.",ch,NULL,NULL,TO_ROOM);
	   dam = dice(raf->dam_dice,raf->dam_number);
	   damage(ch, ch, dam, TYPE_UNDEFINED, DAM_FIRE);
      break;
      case SHOCKER:
	   send_to_char("A metal rod pops out of the floor.\n\r",ch);
	   send_to_char("BBBBBZZZZZZZZZTTTTTTTTTTTT!!!!!!!!",ch);
	   act("$n's hair stands straight up!.",ch,NULL,NULL,TO_ROOM);
	   dam = dice(raf->dam_dice,raf->dam_number);
	   damage(ch, ch, dam, TYPE_UNDEFINED, DAM_LIGHTNING);
      break;
    }


   return;

}

/*
 * A pocket room (ROPE TRICK, HAVEN: magic2.c pocket_room_new) leaves the
 * world, and only one does: room_aff_update has moved out whoever and
 * whatever was in it. It owns its name, its description and its exits --
 * the exits were only cleared before (review, 2026-11-27), leaking one a
 * cast -- whose keyword and description are empty literals.
 */
void extract_room( ROOM_INDEX_DATA *pRoom )
{
    ROOM_INDEX_DATA *pRoomIndex, *pPrev, *pNext;
    EXIT_DATA *exits[10];
    int iHash, door;

    for ( door = 0; door <= 9; door++ )
	exits[door] = pRoom->exit[door];
    free_string( pRoom->name);
    free_string( pRoom->description);
    for ( door = 0; door <= 9; door++ )
	pRoom->exit[door] = NULL;

    iHash		     = pRoom->vnum % MAX_KEY_HASH;
    for( pRoomIndex = room_index_hash[iHash], pPrev = NULL;
         pRoomIndex != NULL;
         pRoomIndex = pNext )
    {
       pNext = pRoomIndex->next;

       if( pRoomIndex == pRoom )
	  break;

       pPrev = pRoomIndex;
    }

    if ( pRoomIndex == NULL )
      return;

    if ( pPrev == NULL )
       room_index_hash[iHash] = pRoomIndex->next;
    else
      pPrev->next = pRoomIndex->next;
    room_index_forget( pRoom );
    smoke_room_forget( pRoom );     /* no smoke left pointing at it */

    /* The exits the pocket owns, once it is out of every list. */
    for ( door = 0; door <= 9; door++ )
	if ( exits[door] != NULL )
	    free_mem( exits[door], sizeof(*exits[door]) );
    free_mem( pRoom, sizeof(*pRoom) );

    return;
}

/*
 * The thing a manipulation verb (FLIP, MOVE, PULL, PUSH, TURN, CLIMB,
 * CRAWL, JUMP and do_manipulate itself) acts on. A manipulable object in
 * the room whose keyword is exactly the word typed wins over any prefix
 * match: the Battleground's ten levers answer to their numbers as well as
 * their names, and "1" is the start of "10", so PULL 1 found lever ten
 * whenever it came first in the room (play journal, 2026-11-02: PULL 5
 * was refused three times, the levers answering only to "five").
 * Anything else -- a numbered "2.lever", a word nothing has exactly --
 * is found as get_obj_here always found it.
 */
/*
 * The word a manipulation verb is aimed at: PULL LEVER 5 is PULL 5, as
 * PUSH BUTTON RED is PUSH RED (players' logs, 2026-11-13: room 29217's
 * levers answered only to their numbers). A lone LEVER is still a lever.
 */
void manipulation_argument( const char *argument, char *arg )
{
    const char *rest = one_argument_const( argument, arg );

    if ( ( !str_cmp( arg, "lever" ) || !str_cmp( arg, "switch" ) || !str_cmp( arg, "button" ) )
    &&   rest[0] != '\0' )
        one_argument_const( rest, arg );
}

OBJ_DATA *get_manipulation_here( CHAR_DATA *ch, char *arg )
{
    OBJ_DATA *obj;

    if ( ch != NULL && ch->in_room != NULL && arg != NULL && arg[0] != '\0'
    &&   strchr( arg, '.' ) == NULL && strchr( arg, ' ' ) == NULL )
    {
        for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
            if ( obj->item_type == ITEM_MANIPULATION
            &&   can_see_obj( ch, obj )
            &&   is_full_name( arg, obj->name ) )
                return obj;
    }
    return get_obj_here( ch, arg );
}

void do_flip( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];
   bool check_social args( ( CHAR_DATA *ch, char *command, char *argument ) );

   manipulation_argument( argument, arg );

   /*
    * FLIP is a switch you throw and a social you do, and the command
    * has the same name as the social, so the social could never be
    * reached: FLIP alone said "I see no  here." Anything that is not
    * an object here -- nothing at all, or a person -- is the social.
    */
   if( arg[0] == '\0' || ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   {
      char social[] = "flip";

      if ( ( arg[0] == '\0' || get_char_room( ch, arg ) != NULL )
      &&   check_social( ch, social, argument ) )
         return;
      act("I see no $T here.",ch, NULL, arg, TO_CHAR);
      return;
   }

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 1 )
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_move( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 2 )
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_pull( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };


   if( obj->value[0] == 3 )
/*     do_manipulate(ch, obj->name);*/
       do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_push( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 4 )
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_turn( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 5 )
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_climb( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 6 || obj->value[0] == 7)
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_crawl( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if ( arg[0] == '\0' )
   { send_to_char( "Crawl through what?\n\r", ch ); return; }

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 8 )
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void do_jump( CHAR_DATA *ch, char *argument )
{
   OBJ_DATA *obj = NULL;
   char arg[MAX_INPUT_LENGTH];

   manipulation_argument( argument, arg );

   if ( arg[0] == '\0' )
   { send_to_char( "Jump where?\n\r", ch ); return; }

   if( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
   { act("I see no $T here.",ch, NULL, arg, TO_CHAR); return;}

   if( obj->item_type != ITEM_MANIPULATION )
   { act("You can't do that to the $T.",ch, NULL, arg, TO_CHAR); return;}

   if(obj->value[0] == 10)
   { do_manipulate(ch,arg); return; };

   if( obj->value[0] == 9 )
     do_manipulate(ch, arg);
   else
     send_to_char("Nothing seems to happen. Try something else?\n\r",ch);

   return;
}

void show_obj_condition(OBJ_DATA *obj, CHAR_DATA *ch)
{
    char buf[MAX_STRING_LENGTH];

    switch(obj->condition/10)
    {
        case 10: snprintf(buf, sizeof(buf), "The %s is in perfect condition.\n\r",
                         obj->short_descr);	break;
        case  9:
        case  8: snprintf(buf, sizeof(buf), "The %s is in great condition.\n\r",
                         obj->short_descr);	break;
        case  7:
        case  6: snprintf(buf, sizeof(buf), "The %s is in good condition.\n\r",
                         obj->short_descr);	break;
        case  5:
        case  4:
        case  3: snprintf(buf, sizeof(buf), "The %s is in average condition.\n\r",
                         obj->short_descr);	break;
        case  2:
        case  1: snprintf(buf, sizeof(buf), "The %s is in bad condition.\n\r",
                         obj->short_descr);	break;
        case  0: snprintf(buf, sizeof(buf), "The %s is falling apart.\n\r",
                         obj->short_descr);	break;
        default: snprintf(buf, sizeof(buf), "The %s is in perfect condition.\n\r",
                         obj->short_descr);	break;
    }

    send_to_char(buf,ch);
    return;
}
