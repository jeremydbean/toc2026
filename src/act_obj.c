/* act_obj.c   1.19   3/24/95 */
/***************************************************************************
 *  Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,        *
 *  Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 *                                                                         *
 *  Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael          *
 *  Chastain, Michael Quan, and Mitchell Tse.                              *
 *                                                                         *
 *  In order to use any part of this Merc Diku Mud, you must comply with   *
 *  both the original Diku license in 'license.doc' as well the Merc       *
 *  license in 'license.txt'.  In particular, you may not remove either of *
 *  these copyright notices.                                               *
 *                                                                         *
 *  Much time and thought has gone into this software and you are          *
 *  benefitting.  We hope that you share your changes too.  What goes      *
 *  around, comes around.                                                  *
 ***************************************************************************/

#if defined(macintosh)
#include <types.h>
#include <time.h>
#include <limits.h>
#else
#include <sys/types.h>
#include <sys/time.h>
#include <limits.h>
#endif
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <stdlib.h>
#include <unistd.h>
#include "merc.h"
#include "hp_trial.h"
#include "dungeon.h"
#include "interp.h"
#include "dungeon_loot.h"
#include "dungeon_renown.h"   /* renown: the Warden's shop (LIST, BUY) */

/* command procedures needed */
DECLARE_DO_FUN(do_split		);
DECLARE_DO_FUN(do_yell		);
DECLARE_DO_FUN(do_say		);
DECLARE_DO_FUN(do_secondary     );
DECLARE_DO_FUN(do_look          );

/*
 * Local functions.
 */
#define CD CHAR_DATA
bool	remove_obj	args( ( CHAR_DATA *ch, int iWear, bool fReplace ) );
void	wear_obj	args( ( CHAR_DATA *ch, OBJ_DATA *obj, bool fReplace ) );
CD *	find_keeper	args( ( CHAR_DATA *ch ) );
long	get_cost	args( ( CHAR_DATA *keeper, OBJ_DATA *obj, bool fBuy ) );
static bool coins_to_copper_checked args( ( const CHAR_DATA *ch, long *total ) );
static void normalize_coins args( ( CHAR_DATA *ch, long total_copper ) );
extern const	int16_t	rev_dir	[];
#undef	CD

static bool parse_long_value(const char *text, long *value)
{
    char *endptr;
    long parsed;

    if (text == NULL || text[0] == '\0' || value == NULL)
        return false;

    errno = 0;
    parsed = strtol(text, &endptr, 10);
    if (errno == ERANGE || *endptr != '\0')
        return false;

    *value = parsed;
    return true;
}

static bool parse_positive_int(const char *text, int *value)
{
    long parsed;

    if (value == NULL || !parse_long_value(text, &parsed)
    ||  parsed <= 0 || parsed > INT_MAX)
        return false;

    *value = (int)parsed;
    return true;
}

static void resize_money_pile(OBJ_DATA *obj, int amount)
{
    OBJ_DATA *replacement;

    if (obj == NULL)
        return;
    if (amount <= 0)
    {
        extract_obj(obj);
        return;
    }

    replacement = create_money(amount, obj->value[1]);
    if (obj->in_obj != NULL)
        obj_to_obj(replacement, obj->in_obj);
    else if (obj->in_room != NULL)
        obj_to_room(replacement, obj->in_room);
    else if (obj->carried_by != NULL)
        obj_to_char(replacement, obj->carried_by);
    else
        extract_obj(replacement);

    extract_obj(obj);
}

/*
 * RT part of the corpse looting code.
 *
 * Who may take from a player's corpse, or take the corpse (owner,
 * 2026-11-12: "fix it all"; a review found a quit player's corpse open to
 * everybody, and every corpse in the world open after a restart):
 *
 *   - its owner, always, and staff (trust, never a mobile's level);
 *   - never a mobile -- a charmed follower ORDERed to GET, a janitor, a
 *     scavenger -- whatever the owner allows, ownerless corpses too: a
 *     creature cannot be asked to give anything back;
 *   - while the owner is in the game (a playing connection: not quit, not
 *     link-dead), what they allow: anybody if they typed NOLOOT to let
 *     others loot; their group. Having PKILL on is not leave (owner,
 *     2026-11-12: "anyone who is just attacked because they had pkill
 *     enabled should not be able to be looted");
 *   - while the owner is NOT in the game, nobody else, whatever NOLOOT
 *     said: nobody can ask them, and the corpse lasts a week;
 *   - a corpse with no owner -- a WANTED player's: make_corpse leaves a
 *     killer's corpse ownerless, before the death clears WANTED -- is
 *     anybody's, online or not (owner, 2026-11-12: "killers are lootable,
 *     which is the danger").
 *
 * A death still takes away leave to loot (make_corpse), as stock ROM
 * always did: the protection comes back, never goes.
 *
 * Returns NULL when ch may, else why not, for act() with $p the object.
 */
static CHAR_DATA *loot_owner_playing( const char *name )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	CHAR_DATA *who = CH(d);

	if ( d->connected == CON_PLAYING && who != NULL && !IS_NPC(who)
	&&   who->name != NULL && !str_cmp( who->name, name ) )
	    return who;
    }
    return NULL;
}

const char *loot_refusal( CHAR_DATA *ch, OBJ_DATA *obj )
{
    CHAR_DATA *owner, *wch;
    LIST_ITERATOR iter;
    bool corpse;

    if ( is_staff( ch ) )
	return NULL;

    corpse = obj->item_type == ITEM_CORPSE_PC;
    if ( corpse && IS_NPC(ch) )
	return "$p belongs to a fallen adventurer; no creature may take from it.";

    if ( obj->owner == NULL || obj->owner[0] == '\0' )
	return NULL;

    if ( !IS_NPC(ch) && ch->name != NULL && !str_cmp( ch->name, obj->owner ) )
	return NULL;

    if ( corpse )
    {
	owner = loot_owner_playing( obj->owner );
	if ( owner == NULL )
	    return "$p is protected while its owner is out of the game: "
		   "only they may take from it.";
    }
    else
    {
	/* Anything else with an owner (a quest's item) keeps the old rule:
	   an owner nowhere in the world protects nothing. */
	owner = NULL;
	FOR_EACH_CHARACTER( iter, wch )
	    if ( !IS_NPC(wch) && !str_cmp( wch->name, obj->owner ) )
		owner = wch;
	if ( owner == NULL )
	    return NULL;
    }

    if ( IS_SET(owner->act, PLR_CANLOOT) )
	return NULL;

    if ( is_same_group( ch, owner ) )
	return NULL;

    return corpse
	? "$p is protected: its owner has not given leave to loot it (NOLOOT)."
	: "Corpse looting is not permitted.";
}

bool can_loot(CHAR_DATA *ch, OBJ_DATA *obj)
{
    return loot_refusal( ch, obj ) == NULL;
}

/* The player's corpse an object lies in, at any depth, or the object
   itself when it is one; NULL when neither. */
static OBJ_DATA *loot_corpse_of( OBJ_DATA *obj )
{
    OBJ_DATA *top;

    for ( top = obj; top != NULL; top = top->in_obj )
	if ( top->item_type == ITEM_CORPSE_PC )
	    return top;
    return NULL;
}


static long coin_copper_value(int type);

/* What a kill really paid, for the balance feed (log/progress.tsv): obj,
   taken by ch out of container, counted when the outermost container is a
   mobile's corpse. GET from a corpse, and Corpse Burst's spill of one
   (abilities_round.c). Before obj moves. */
void progress_loot_from( CHAR_DATA *ch, OBJ_DATA *container, OBJ_DATA *obj )
{
    OBJ_DATA *top = container;
    long copper = 0;

    if ( ch == NULL || container == NULL || obj == NULL )
	return;
    while ( top->in_obj != NULL )
	top = top->in_obj;
    if ( obj->item_type == ITEM_MONEY && obj->value[0] > 0 )
    {
	long unit = coin_copper_value( obj->value[1] );

	copper = unit > 0 && obj->value[0] <= LONG_MAX / unit
	       ? (long) obj->value[0] * unit : 0;
    }
    if ( top->item_type == ITEM_CORPSE_NPC )
	progress_loot( ch, top, obj, copper );
}

void get_obj( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container )
{
    CHAR_DATA *gch;
    int members, chance;
    char buffer[100];
    bool hidden = false;

    if(!CAN_WEAR(obj,ITEM_TAKE)) {
	send_to_char("You can't take that.\n\r",ch);
	return;
    }

    /* The corpse itself, or anything in it at any depth -- a bag in the
       corpse included -- by the corpse's rule, asked of every actor, a
       mobile too (loot_refusal). */
    {
	OBJ_DATA *corpse = loot_corpse_of( container != NULL ? container : obj );
	const char *why = loot_refusal( ch, corpse != NULL ? corpse : obj );

	if ( why != NULL )
	{
	    act( why, ch, corpse != NULL ? corpse : obj, NULL, TO_CHAR );
	    return;
	}
    }

    /* A quest's token is its questor's, by serial (quest.c). */
    if ( quest_token_bound( obj )
    && ( IS_NPC(ch)
      || ( !IS_IMMORTAL(ch) && !quest_token_owned_by( obj, ch ) ) ) )
    {
	act("$p was entrusted to another adventurer and rejects your touch.",
	    ch, obj, NULL, TO_CHAR);
	return;
    }

    /* A dungeon's personal drop is its finder's until they take it
       (dungeon_loot.c). */
    if ( dungeon_loot_refused( ch, obj ) )
	return;
    if ( dloot_quality( obj ) >= 0 )
	feature_hint( ch, FEAT_SALVAGE, false );

    if(obj->item_type != ITEM_MONEY) {
        if(ch->carry_number + get_obj_number(obj) > can_carry_n(ch)) {
	    act("$d: you can't carry that many items.",
	      ch, NULL, obj->name, TO_CHAR );
	    return;
        }
    }

    if(obj->item_type != ITEM_MONEY
    && query_carry_weight(ch) + get_obj_weight(obj) > can_carry_w(ch)) {
	act( "$d: you can't carry that much weight.",
	    ch, NULL, obj->name, TO_CHAR );
	return;
    }

    /* A death not yet on its owner's disk: their file may still hold the
       same things, so nothing leaves the corpse, nor the corpse itself. */
    if ( corpse_registry_settling( container != NULL ? container : obj ) )
    {
	act( "$p is still being laid to rest; try again in a moment.",
	     ch, container != NULL ? container : obj, NULL, TO_CHAR );
	return;
    }

    /* A Hyrule cave's gift -- a sword, the Letter, a take-any cave's Heart
       Container -- is given as a copy, once or one at a time (hyrule.c). */
    if ( container == NULL && hyrule_claim( ch, obj ) )
	return;

    /* A Hyrule chest refills at every reset: a character who already
       holds this Triforce shard, or the Triforce it went into, leaves the
       copy for somebody who needs it (Trentlin took a second first shard
       replaying Level 1, 2026-10-21). */
    if ( !IS_NPC(ch) && !is_staff( ch )
    &&   obj->pIndexData != NULL
    &&   obj->pIndexData->vnum >= HYRULE_PIECE_FIRST_VNUM
    &&   obj->pIndexData->vnum <= HYRULE_PIECE_LAST_VNUM
    &&   hyrule_carries( ch, obj->pIndexData->vnum ) )
    {
	act( "You already hold $p; one is all the Triforce needs.",
	     ch, obj, NULL, TO_CHAR );
	return;
    }

    /* What binds to a character in Hyrule -- a Triforce piece, the
       Master Sword, a gift -- is the dead character's alone: nobody else
       takes it from their corpse, or the corpse holding it, or a bag in
       the corpse that holds it, whatever can_loot allows (audit,
       2026-11-10: a level 20 looted a quit player's second shard and the
       Master Sword, and their achievements with them). A mobile is never
       the owner: a charmed follower ORDERed to GET took it, and its own
       corpse, an NPC's, then held it for anybody (review, 2026-11-10). */
    if ( !is_staff( ch ) && hyrule_holds_bound( obj ) )
    {
	OBJ_DATA *top = container != NULL ? container : obj;

	while ( top->in_obj != NULL )
	    top = top->in_obj;
	/* Nor does a creature take one anywhere -- the chest, the floor, a
	   bag -- nor anybody out of a creature's corpse (review, 2026-11-10:
	   a bottled ordinary mobile, charmed, was ORDERed to GET a shard
	   from an opened chest with no key, killed, and its corpse carried
	   out through a portal for anybody to loot). make_corpse destroys
	   what a mobile dies holding; this refuses one already lying in
	   such a corpse. */
	if ( IS_NPC(ch) )
	{
	    act( "$p will not come to a creature's hand.", ch, obj, NULL, TO_CHAR );
	    return;
	}
	if ( top->item_type == ITEM_CORPSE_NPC
	||   ( top->item_type == ITEM_CORPSE_PC
	    && ( top->owner == NULL || str_cmp( top->owner, ch->name ) ) ) )
	{
	    act( "$p is bound to the one who fell; it will not come to you.",
		 ch, obj, NULL, TO_CHAR );
	    return;
	}
    }

    if ( obj->item_type == ITEM_MONEY
    &&   query_carry_coins( ch, obj->value[0] ) > can_carry_w( ch ) )
    {
        act( "$d: you can't carry that much weight.",
             ch, NULL, obj->name, TO_CHAR );
        return;
    }

    if ( obj->item_type == ITEM_MONEY
    && ( obj->value[0] <= 0
      || !can_adjust_coin_balance(ch, obj->value[0], obj->value[1]) ) )
    {
        send_to_char("You cannot safely carry any more of those coins.\n\r", ch);
        return;
    }

    /* Where it came from, for the got and coin rows (log/play.tsv). */
    playlog_from( container != NULL ? container->short_descr : "the floor" );

    /* A progression tool lying in Hyrule: a copy for each player, bound
       (hyrule.c). */
    if ( hyrule_tool_claim( ch, obj, container ) )
	return;

    chance = get_skill(ch,gsn_sleight_of_hand);
    /* Untrained is never rescued by luck (review, Dec 4, 2026). */
    if( ( !skill_untrained( ch, chance ) && skill_roll_landed( ch, number_percent () < chance - 5 ) ) || IS_IMMORTAL(ch) ) {
      check_improve( ch, gsn_sleight_of_hand, true, 8 );
      hidden = true;
    }

    if(container) {
	if (container->pIndexData != NULL
	&&  container->pIndexData->vnum == OBJ_VNUM_PIT
	&&  staff_trust(ch) < obj->level) {
	    send_to_char("You are not powerful enough to use it.\n\r",ch);
	    return;
	}

	if (container->pIndexData != NULL
	&&  container->pIndexData->vnum == OBJ_VNUM_PIT
	&&  !CAN_WEAR(container, ITEM_TAKE) && obj->timer)
	    obj->timer = 0;

	/* A mobile's potions and scrolls are given a timer in its corpse so
	   they go off if nobody loots them. Looted, they are the looter's:
	   the timer used to stay, so they crumbled in the pack and the stash,
	   shops and the donation pit all refused them meanwhile. */
	if (container->item_type == ITEM_CORPSE_NPC
	&&  (obj->item_type == ITEM_POTION || obj->item_type == ITEM_SCROLL))
	    obj->timer = 0;

	/* A dungeon's prize is claimed with its guardian's key, the
	   claimant's own, and the chest keeps a copy for the rest of the
	   party (hyrule.c). */
	if ( hyrule_chest_claim( ch, obj, container ) )
	    return;

	act( "You get $p from $P.", ch, obj, container, TO_CHAR );
	if(!hidden)
	  act( "$n gets $p from $P.", ch, obj, container, TO_ROOM );
	/* What a kill really paid, for the balance feed (log/progress.tsv):
	   anything taken out of a mobile's corpse, at any depth. */
	progress_loot_from( ch, container, obj );
	obj_from_obj( obj );
    } else {
	act( "You get $p.", ch, obj, container, TO_CHAR );
	if(!hidden)
	 act( "$n gets $p.", ch, obj, container, TO_ROOM );
	/* Picked from the ground (encounter.c); here, since coin never
	   reaches obj_to_char. */
	encounter_obj_held( obj, ch );
	obj_from_room( obj );
    }

    if(obj->item_type == ITEM_MONEY) {
	switch(obj->value[1]) {
	case TYPE_PLATINUM:
	  adjust_coin_balance(ch, obj->value[0], TYPE_PLATINUM);

	  if(IS_SET(ch->act,PLR_AUTOSPLIT)) {
	    members = 0;
	    for(gch=ch->in_room->people;gch;gch=gch->next_in_room)
	        if(is_same_group(gch,ch))
	            members++;

 	    if(members > 1 && obj->value[0] > 1) {
                snprintf(buffer, sizeof(buffer),"%d platinum",obj->value[0]);
	        do_split(ch,buffer);
	    }
	  }
	  extract_obj( obj );
	  break;
	case TYPE_GOLD:
	  adjust_coin_balance(ch, obj->value[0], TYPE_GOLD);

	  if(IS_SET(ch->act,PLR_AUTOSPLIT)) {
	    members = 0;
	    for(gch=ch->in_room->people;gch;gch=gch->next_in_room)
	        if(is_same_group(gch,ch))
	            members++;

 	    if(members > 1 && obj->value[0] > 1) {
                snprintf(buffer, sizeof(buffer),"%d gold",obj->value[0]);
	        do_split(ch,buffer);
	    }
	  }
	  extract_obj( obj );
	  break;
	case TYPE_SILVER:
	  adjust_coin_balance(ch, obj->value[0], TYPE_SILVER);

	  if(IS_SET(ch->act,PLR_AUTOSPLIT)) {
	    members = 0;
	    for(gch=ch->in_room->people;gch;gch=gch->next_in_room)
	        if(is_same_group(gch,ch))
	            members++;

 	    if(members > 1 && obj->value[0] > 1) {
                snprintf(buffer, sizeof(buffer),"%d silver",obj->value[0]);
	        do_split(ch,buffer);
	    }
	  }
	  extract_obj( obj );
	  break;
	case TYPE_COPPER:
	  adjust_coin_balance(ch, obj->value[0], TYPE_COPPER);

	  if(IS_SET(ch->act,PLR_AUTOSPLIT)) {
	    members = 0;
	    for(gch=ch->in_room->people;gch;gch=gch->next_in_room)
	        if(is_same_group(gch,ch))
	            members++;

 	    if(members > 1 && obj->value[0] > 1) {
                snprintf(buffer, sizeof(buffer),"%d copper",obj->value[0]);
	        do_split(ch,buffer);
	    }
	  }

	  extract_obj( obj );
	  break;
	}
	if ( ch->new_platinum >= 1 || ch->new_gold >= 100 )
	    feature_hint( ch, FEAT_BANK, false );
    } else {
	/* Out of their own bag or their own corpse: moving their own
	   things, which the diary does not count as gaining them. */
	OBJ_DATA *outer = container;

	bool own_bag, own_corpse;
	const char *was_reason = NULL;

	while ( outer != NULL && outer->in_obj != NULL )
	    outer = outer->in_obj;
	own_bag = outer != NULL && outer->carried_by == ch;
	own_corpse = outer != NULL && outer->item_type == ITEM_CORPSE_PC
	    && outer->owner != NULL && ch->name != NULL && !str_cmp( outer->owner, ch->name );
	diary_own_move( own_bag || own_corpse );
	/* Said in the journals' rows, so taking back one's own corpse is not
	   read as finding everything in it (2026-11-22). */
	if ( own_corpse )
	    was_reason = playlog_reason( "own-corpse" );
	else if ( own_bag )
	    was_reason = playlog_reason( "own-bag" );
	obj_to_char( obj, ch );
	if ( own_corpse || own_bag )
	    playlog_reason( was_reason );
	diary_own_move( false );
	/* A Hyrule dungeon's map fills in that dungeon on a client's map. */
	if ( hyrule_is_dungeon_tool( obj ) )
	    hyrule_send_map( ch, obj );
	/* A random dungeon's piece is the taker's now; an epic or a
	   legendary binds (dungeon_loot.c). */
	dungeon_loot_taken( ch, obj );
	if ( !own_bag && !own_corpse )
	{
	    if ( dloot_has_hidden( obj ) )
		feature_hint( ch, FEAT_IDENTIFY, false );
	    else if ( obj->item_type == ITEM_ARMOR || obj->item_type == ITEM_WEAPON )
		feature_hint( ch, FEAT_COMPARE, false );
	    if ( ch->carry_number >= 15 )
		feature_hint( ch, FEAT_STASH, false );
	}
	/* Dungeons wave B: "Upgrade: +9% damage per round over ..." for a
	   dungeon item you could wear (dungeon_compare.c). */
	dungeon_upgrade_line( ch, obj );
    }

    return;
}

/* annonymous code. Possible creators: Tohlan or Tahkus. */
/*
 * Whether this character has named that one. Half of a link: the other
 * half is the same question asked the other way round.
 */
/*
 * Add or drop a name in one of the space-separated lists.
 *
 * Rebuilt rather than spliced: shorter than cutting a name out in
 * place, and it cannot leave a stray separator behind.
 */
static char *stash_name_list( const char *list, const char *name, bool adding )
{
    char names[MAX_STRING_LENGTH];
    char kept[MAX_STRING_LENGTH];
    char *rest;

    kept[0] = '\0';
    toc_strlcpy( names, list != NULL ? list : "", sizeof(names) );

    for ( rest = names; rest != NULL && *rest != '\0'; )
    {
        char *space = strchr( rest, ' ' );
        char *word = rest;

        if ( space != NULL )
            *space = '\0';
        rest = ( space != NULL ) ? space + 1 : NULL;

        if ( word[0] == '\0' )
            continue;
        if ( !str_cmp( word, name ) )
            continue;           /* dropped, or re-added below */

        if ( kept[0] != '\0' )
            toc_strlcat( kept, " ", sizeof(kept) );
        toc_strlcat( kept, word, sizeof(kept) );
    }

    if ( adding )
    {
        if ( kept[0] != '\0' )
            toc_strlcat( kept, " ", sizeof(kept) );
        toc_strlcat( kept, capitalize( name ), sizeof(kept) );
    }

    return str_dup( kept );
}

bool stash_has_offers( CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
        && ch->pcdata->stash_offers != NULL
        && ch->pcdata->stash_offers[0] != '\0';
}

/*
 * Said at login, because an offer nobody knows about is an offer that
 * never gets answered.
 */
void stash_offer_notice( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];

    if ( !stash_has_offers( ch ) )
        return;

    snprintf( buf, sizeof(buf),
        "\n\r{0E+----------------------------------------------------+{00\n\r"
        "{0E|{00  {0FSTASH{00                                             "
        "{0E|{00\n\r"
        "{0E|{00  These want to share a stash with you:\n\r"
        "{0E|{00    {0F%s{00\n\r"
        "{0E|{00  '{0Fstash link <name>{00' to accept, '{0Fstash deny "
        "<name>{00' to refuse,\n\r"
        "{0E|{00  or '{0Fstash block <name>{00' if they will not take no.\n\r"
        "{0E+----------------------------------------------------+{00\n\r",
        ch->pcdata->stash_offers );
    send_to_char( buf, ch );
}

/*
 * Record on the target that somebody has named them. Their own list
 * only holds who they named, so without this there is no way for them
 * to learn an offer exists short of reading every player file.
 */
static bool stash_record_offer( CHAR_DATA *ch, const char *name, bool adding )
{
    DESCRIPTOR_DATA offline_desc;
    CHAR_DATA *target;
    bool offline = false;
    bool blocked = false;
    bool logging_in;

    if ( ( target = player_in_game( name, &logging_in ) ) == NULL )
    {
        if ( ( target = offline_player_load( &offline_desc, name, NULL ) ) == NULL )
            return false;
        offline = true;
    }
    else if ( logging_in )
        return false;

    if ( IS_NPC(target) || target->pcdata == NULL )
    {
        if ( offline )
            extract_char( target, true );
        return false;
    }

    if ( adding && is_name( ch->name, target->pcdata->stash_blocks ) )
        blocked = true;

    if ( !blocked )
    {
        char *updated = stash_name_list( target->pcdata->stash_offers,
            ch->name, adding );

        free_string( target->pcdata->stash_offers );
        target->pcdata->stash_offers = updated;
        save_char_obj( target );

        if ( adding && target->desc != NULL )
        {
            char buf[MAX_STRING_LENGTH];

            snprintf( buf, sizeof(buf),
                "\n\r{0E%s wants to share a stash with you.  "
                "'{0Fstash link %s{0E' to accept.{00\n\r",
                ch->name, ch->name );
            send_to_char( buf, target );
        }
    }

    if ( offline )
        extract_char( target, true );

    return !blocked;
}

bool stash_is_linked( CHAR_DATA *ch, const char *name )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
      || ch->pcdata->stash_links == NULL || name == NULL )
        return false;

    return is_name( name, ch->pcdata->stash_links );
}

/*
 * The names on somebody's list, read straight out of their save file.
 *
 * A full load_char_obj to answer one question is far too much, and the
 * file is line-oriented for exactly this -- the same reason FINGER and
 * MIRROR read it directly rather than loading the character.
 */
static void stash_links_on_file( const char *name, char *out, size_t size )
{
    char filename[MAX_INPUT_LENGTH];
    char line[MAX_STRING_LENGTH];
    FILE *fp;

    out[0] = '\0';
    if ( name == NULL || name[0] == '\0' )
        return;

    player_file_read_path( name, filename, sizeof(filename) );

    reserve_release();
    if ( ( fp = fopen( filename, "r" ) ) != NULL )
    {
        while ( fgets( line, (int)sizeof(line), fp ) != NULL )
        {
            char *tail;

            if ( str_prefix( "StashLinks ", line ) )
                continue;

            tail = line + strlen( "StashLinks " );
            toc_strlcpy( out, tail, size );
            if ( ( tail = strchr( out, '~' ) ) != NULL )
                *tail = '\0';
            if ( ( tail = strchr( out, '\n' ) ) != NULL )
                *tail = '\0';
            break;
        }
        fclose( fp );
    }
    fpReserve = fopen( NULL_FILE, "r" );
}

/* Both halves present: they named us and we named them. */
static bool stash_link_is_mutual( CHAR_DATA *ch, const char *name )
{
    CHAR_DATA *other;
    char theirs[MAX_STRING_LENGTH];
    char who[MAX_INPUT_LENGTH];

    if ( !stash_is_linked( ch, name ) )
        return false;

    /* Online, their list is in memory and current. get_char_world takes
       a writable argument (number_argument cuts at a dot and puts it
       back), so it gets a copy of the name. */
    toc_strlcpy( who, name, sizeof(who) );
    if ( ( other = get_char_world( ch, who ) ) != NULL
    &&   !IS_NPC(other) && other->pcdata != NULL )
        return stash_is_linked( other, ch->name );

    stash_links_on_file( name, theirs, sizeof(theirs) );
    return is_name( ch->name, theirs );
}

/* For SCORE and the stash listing. */
void stash_link_report( CHAR_DATA *ch, char *buf, size_t size )
{
    char names[MAX_STRING_LENGTH];
    char one[MAX_INPUT_LENGTH];
    char *rest;

    buf[0] = '\0';
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
      || ch->pcdata->stash_links == NULL
      || ch->pcdata->stash_links[0] == '\0' )
        return;

    toc_strlcpy( names, ch->pcdata->stash_links, sizeof(names) );
    rest = names;

    while ( rest != NULL && *rest != '\0' )
    {
        char *space = strchr( rest, ' ' );

        if ( space != NULL )
            *space = '\0';
        toc_strlcpy( one, rest, sizeof(one) );
        rest = ( space != NULL ) ? space + 1 : NULL;

        if ( one[0] == '\0' )
            continue;

        if ( buf[0] != '\0' )
            toc_strlcat( buf, ", ", size );
        toc_strlcat( buf, capitalize( one ), size );
        /* An offer nobody has answered is not a link, and saying so
           saves somebody wondering why they cannot see anything. */
        if ( !stash_link_is_mutual( ch, one ) )
            toc_strlcat( buf, " (waiting)", size );
    }
}

static int stash_link_count( CHAR_DATA *ch )
{
    char names[MAX_STRING_LENGTH];
    char *rest;
    int count = 0;

    if ( ch->pcdata->stash_links == NULL )
        return 0;

    toc_strlcpy( names, ch->pcdata->stash_links, sizeof(names) );
    for ( rest = names; rest != NULL && *rest != '\0'; )
    {
        char *space = strchr( rest, ' ' );

        if ( space != NULL )
            *space = '\0';
        if ( *rest != '\0' )
            count++;
        rest = ( space != NULL ) ? space + 1 : NULL;
    }

    return count;
}

/*
 * STASH: storage at the altar that outlives a reboot.
 *
 * Items go in from anywhere in the world and come out only at the
 * altar. That asymmetry is the whole design: it stores loot without
 * becoming a way to carry it, so a character cannot empty a dungeon
 * into their pocket and keep walking.
 *
 * The objects live in ch->pcdata->stash, which is not ch->carrying and
 * not any room, and are written to the player file under #STASH. They
 * weigh nothing and count against nothing the character carries.
 */
int stash_count( CHAR_DATA *ch )
{
    OBJ_DATA *obj;
    int count = 0;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;

    /* Top level only: a bag of gems is one thing put away. */
    for ( obj = ch->pcdata->stash; obj != NULL; obj = obj->next_content )
        count++;

    return count;
}

void stash_receive( CHAR_DATA *ch, OBJ_DATA *obj )
{
    obj->next_content = ch->pcdata->stash;
    ch->pcdata->stash = obj;
    obj->carried_by   = NULL;
    obj->in_room      = NULL;
    obj->in_obj       = NULL;
}

/*
 * Free the whole stash. Called when the character leaves the game, or
 * the objects sit in memory with nothing pointing at them.
 */
void stash_extract( CHAR_DATA *ch )
{
    OBJ_DATA *obj;
    OBJ_DATA *next;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;

    for ( obj = ch->pcdata->stash; obj != NULL; obj = next )
    {
        next = obj->next_content;
        obj->next_content = NULL;
        extract_obj_player( obj );
    }

    ch->pcdata->stash = NULL;
}

/* What the next twenty-five slots cost, in copper. */
/* Whether anything in obj, at any depth, is on a timer. The stash
   refused a timed object only at the top, so food or a potion in a bag
   rotted in storage where nobody saw it go. */
static bool stash_holds_timed( OBJ_DATA *obj )
{
    OBJ_DATA *in;

    for ( in = obj->contains; in != NULL; in = in->next_content )
        if ( in->timer > 0 || stash_holds_timed( in ) )
            return true;
    return false;
}

static long stash_upgrade_copper( CHAR_DATA *ch )
{
    long step = ( ch->pcdata->stash_max - STASH_SLOTS_START )
              / STASH_SLOTS_STEP + 1;

    /* The square of the purchase number, so the first is pocket change
       and the last is worth going after. Eighteen of them to reach the
       ceiling, and the whole road is 527,250 gold. */
    return STASH_UPGRADE_GOLD * step * step * COPPER_PER_GOLD;
}

static void stash_show( CHAR_DATA *ch )
{
    /* Grown as it is written: a 4,096-byte array cut a stash off near
       its 185th piece, and STASH GET <number> works by the numbers shown
       (growable output buffers, 2026-11-12). */
    DString out;
    char line[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int number = 0;
    bool full = false;

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    dstring_printf( &out, "Your stash holds %d of %d thing%s.\n\r",
        stash_count( ch ), ch->pcdata->stash_max,
        ch->pcdata->stash_max == 1 ? "" : "s" );

    for ( obj = ch->pcdata->stash; obj != NULL; obj = obj->next_content )
    {
        if ( !can_see_obj( ch, obj ) )
            continue;

        snprintf( line, sizeof(line), "  %3d) %s\n\r", ++number,
            format_obj_to_char( obj, ch, true ) );

        if ( !dstring_fits( &out, strlen( line ) + 2 * MAX_STRING_LENGTH ) )
        {
            full = true;
            break;
        }
        dstring_append_cstr( &out, line );
    }

    if ( number == 0 )
        dstring_append_cstr( &out, "  It is empty.\n\r" );
    else if ( full )
        dstring_append_cstr( &out, "  ... and more than will fit on one screen.\n\r" );

    {
        char shared[MAX_STRING_LENGTH];

        stash_link_report( ch, shared, sizeof(shared) );
        if ( shared[0] != '\0' )
        {
            /* Appended in pieces: the list can be longer than one input
               line, and staging it in `line' cut it short. */
            dstring_append_cstr( &out, "\n\rShared with: " );
            dstring_append_cstr( &out, shared );
            dstring_append_cstr( &out, "\n\r" );
        }
    }

    if ( ch->pcdata->stash_max < STASH_SLOTS_MAX )
    {
        /* format_price writes at most four short denominations, so this
           is generous, and small enough that `line' always holds it. */
        char price[64];

        format_price( stash_upgrade_copper( ch ), price, sizeof(price) );
        snprintf( line, sizeof(line),
            "\n\rAnother %d slots cost %s.  '{0Fstash buy{00' at the altar.\n\r",
            STASH_SLOTS_STEP, price );
        dstring_append_cstr( &out, line );
    }

    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

/* Put an object taken out of a stash back where it was, after `prev`
   (NULL: at the front). */
static void stash_reinsert( CHAR_DATA *owner, OBJ_DATA *obj, OBJ_DATA *prev )
{
    obj->carried_by = NULL;
    obj->in_room    = NULL;
    obj->in_obj     = NULL;
    if ( prev == NULL )
    {
        obj->next_content   = owner->pcdata->stash;
        owner->pcdata->stash = obj;
    }
    else
    {
        obj->next_content  = prev->next_content;
        prev->next_content = obj;
    }
}

/* One save of a shared-stash transfer, with its own fault point for the
   tests ("stash-owner-save", "stash-taker-save" through TOC_FAULT_FILE;
   "stash-owner-rewrite", the putting back, through TOC_FAULT, whose
   points are matched by substring and so must not hold "save"):
   "save-<Name>" can be taken first by an autosave. */
static int stash_transfer_save( CHAR_DATA *who, const char *point )
{
    if ( recovery_fault( point ) )
        return DURABLE_FAILED;
    save_char_obj( who );
    return save_char_obj_status();
}

/*
 * STASH TAKE: an object leaves the owner's stash for the taker's hands.
 * Two files change, and two saves are not one atomic write, so it is
 * done in the order that never makes a copy (review, 2026-11-03: the
 * saves were unchecked, and a frozen owner's refused save kept the
 * object in their file while the taker saved it into theirs):
 *
 *   1. a pending "transfer" receipt in the recovery ledger, naming the
 *      object, both characters and an operation id -- or nothing moves;
 *   2. the object moves in memory;
 *   3. the owner is saved without it.  FAILED: it goes back where it
 *      was and nothing happened (the old file still holds it);
 *   4. the taker is saved with it.  FAILED: it goes back to the owner
 *      and the owner is saved again; if even that fails, it stays where
 *      a later save can still write it -- the owner's memory, or the
 *      taker's when the owner is an offline copy about to be freed;
 *   5. the receipt says how it ended.
 *
 * UNCERTAIN is never undone: the file was renamed into place and may
 * already be the new one; the next save confirms it. A crash between 3
 * and 4 leaves the object in neither file, never in both, and leaves the
 * pending receipt naming it, which is what staff restore it from
 * (PRESTORE <owner> ... STASH from the snapshot taken before step 3).
 */
static void stash_take_commit( CHAR_DATA *ch, CHAR_DATA *owner, OBJ_DATA *obj,
                               OBJ_DATA *prev, bool offline )
{
    char op[64];
    char detail[MAX_STRING_LENGTH];
    char note[MAX_STRING_LENGTH];
    int owner_status, taker_status;

    snprintf( op, sizeof(op), "stash:%ld", recovery_sequence() + 1 );
    snprintf( detail, sizeof(detail), "vnum %d (%s) from %s's stash to %s",
              obj->pIndexData->vnum, obj->short_descr, owner->name, ch->name );
    if ( !recovery_record( "transfer", "pending", owner->name, op, "stash-take",
                           ch->name, detail ) )
    {
        send_to_char( "The stash will not open just now -- its ledger cannot be "
                      "written.  Nothing was taken.\n\r", ch );
        playlog_outcome( ch, "stash-take", "failure", "ledger", op, detail );
        return;
    }

    /* 2: out of the stash, into the taker's hands. */
    if ( prev == NULL )
        owner->pcdata->stash = obj->next_content;
    else
        prev->next_content = obj->next_content;
    obj->next_content = NULL;
    obj_to_char( obj, ch );

    /* 3: the owner's file without it. */
    owner_status = stash_transfer_save( owner, "stash-owner-save" );
    if ( owner_status == DURABLE_FAILED )
    {
        obj_from_char( obj );
        stash_reinsert( owner, obj, prev );
        recovery_record( "transfer", "abandoned", owner->name, op, "stash-take", ch->name,
                         "the owner's save failed; the object is back in their stash" );
        send_to_char( "Their stash could not be written, so nothing was taken.\n\r", ch );
        playlog_outcome( ch, "stash-take", "failure", "owner-save", op, detail );
        return;
    }

    /* The test of a crash between the two saves: never in both files. */
    if ( recovery_fault( "stash-crash-between" ) )
        _exit( 3 );

    /* 4: the taker's file with it. */
    taker_status = stash_transfer_save( ch, "stash-taker-save" );
    if ( taker_status == DURABLE_FAILED )
    {
        int back;

        obj_from_char( obj );
        stash_reinsert( owner, obj, prev );
        back = stash_transfer_save( owner, "stash-owner-rewrite" );
        if ( back != DURABLE_FAILED )
        {
            recovery_record( "transfer", "abandoned", owner->name, op, "stash-take", ch->name,
                             back == DURABLE_OK
                                 ? "the taker's save failed; the object went back to the owner"
                                 : "the taker's save failed; the object went back to the owner"
                                   " (that save not yet confirmed on the disk)" );
            send_to_char( "Your file could not be written, so it went back into their "
                          "stash.\n\r", ch );
            playlog_outcome( ch, "stash-take", "failure", "taker-save", op, detail );
            return;
        }
        /* Neither file holds it now. Keep it where a save can still
           write it: an offline copy is freed when this returns. */
        if ( offline )
        {
            /* Take it back off the owner's copy, which is about to go. */
            OBJ_DATA *walk;
            OBJ_DATA *before = NULL;

            for ( walk = owner->pcdata->stash; walk != NULL && walk != obj;
                  walk = walk->next_content )
                before = walk;
            if ( walk == obj )
            {
                if ( before == NULL )
                    owner->pcdata->stash = obj->next_content;
                else
                    before->next_content = obj->next_content;
                obj->next_content = NULL;
                diary_own_move( true );     /* counted when it first came */
                obj_to_char( obj, ch );
                diary_own_move( false );
            }
        }
        snprintf( note, sizeof(note),
                  "neither file could be written; the object is held in %s's memory "
                  "until their next save lands", offline ? ch->name : owner->name );
        recovery_record( "transfer", "retry", owner->name, op, "stash-take", ch->name, note );
        bug( "stash take: neither save landed; the object is only in memory", 0 );
        send_to_char( offline
            ? "Neither file could be written.  You hold it, and your next save keeps it.\n\r"
            : "Neither file could be written.  It is back in their stash, and their next "
              "save keeps it.\n\r", ch );
        playlog_outcome( ch, "stash-take", "pending", "both-saves", op, detail );
        return;
    }

    /* 5: on both files, or renamed into place and not yet confirmed. */
    {
        bool sure = owner_status == DURABLE_OK && taker_status == DURABLE_OK;

        recovery_record( "transfer", "committed", owner->name, op, "stash-take", ch->name,
                         sure ? detail : "written, not yet confirmed on the disk" );
        watch_log( ch, "took %s (vnum %d) from %s's stash",
            obj->short_descr, obj->pIndexData->vnum, owner->name );
        watch_log( owner, "%s took %s (vnum %d) from this stash",
            ch->name, obj->short_descr, obj->pIndexData->vnum );
        act( "You take $p out of their stash.", ch, obj, NULL, TO_CHAR );
        if ( !sure )
            send_to_char( "(Written, but the disk has not confirmed it yet; your next "
                          "save does.)\n\r", ch );
        playlog_outcome( ch, "stash-take", sure ? "success" : "uncertain", "-", op, detail );
    }
}

void do_stash( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;
    bool at_altar;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    feature_used( ch, FEAT_STASH );

    at_altar = ( ch->in_room != NULL
              && ch->in_room->vnum == STASH_ROOM_VNUM );

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' || !str_prefix( arg, "list" ) )
    {
        /* Readable from anywhere: knowing what you own is not the same
           as reaching it. Readable while a death is unsettled too: a
           look moves nothing (review, 2026-11-03). */
        stash_show( ch );
        return;
    }

    /* Everything below but STASH OF changes something; a character whose
       file is held still may change nothing (corpse_registry_refuses_trade).
       STASH TAKE asks again about the owner once it has found them. */
    if ( str_prefix( arg, "of" ) && corpse_registry_refuses_trade( ch, NULL ) )
        return;

    if ( !str_prefix( arg, "put" ) || !str_prefix( arg, "store" ) )
    {
        if ( argument[0] == '\0' )
        {
            send_to_char( "Put what into your stash?\n\r", ch );
            return;
        }

        if ( !str_cmp( argument, "all" ) || !str_prefix( "all.", argument )
          || !str_prefix( "all ", argument ) )
        {
            const char *want = "";
            OBJ_DATA *next;
            int put = 0;

            if ( !str_prefix( "all.", argument ) )
                want = argument + 4;
            else if ( !str_prefix( "all ", argument ) )
            {
                want = argument + 4;
                while ( *want == ' ' )
                    want++;
            }

            for ( obj = ch->carrying; obj != NULL; obj = next )
            {
                next = obj->next_content;

                /* Worn gear stays worn: "all" means what is in your
                   hands, not what is on your back. */
                if ( obj->wear_loc != WEAR_NONE )
                    continue;
                if ( !can_see_obj( ch, obj ) )
                    continue;
                if ( want[0] != '\0' && !is_name( want, obj->name ) )
                    continue;
                if ( stash_count( ch ) >= ch->pcdata->stash_max )
                    break;
                if ( obj->item_type == ITEM_CORPSE_PC
                  || obj->item_type == ITEM_CORPSE_NPC
                  || obj->timer > 0
                  || stash_holds_timed( obj )
                  || !can_drop_obj( ch, obj ) )
                    continue;

                watch_log( ch, "stashed %s (vnum %d)", obj->short_descr,
                    obj->pIndexData->vnum );
                obj_from_char( obj );
                stash_receive( ch, obj );
                put++;
            }

            if ( put == 0 )
            {
                send_to_char( want[0] != '\0'
                    ? "You are not carrying anything like that that can go in.\n\r"
                    : "Nothing you are carrying can go in.\n\r", ch );
                return;
            }
            achievement_record_event( ch, ACHIEVEMENT_EVENT_STASH_DEPOSIT, true );

            snprintf( buf, sizeof(buf),
                "You put %d thing%s away%s.\n\r", put, put == 1 ? "" : "s",
                stash_count( ch ) >= ch->pcdata->stash_max
                    ? ", and the stash is now full" : "" );
            send_to_char( buf, ch );
            act( "$n puts a few things away.", ch, NULL, NULL, TO_ROOM );
            save_char_obj( ch );
            return;
        }

        if ( ( obj = get_obj_carry( ch, argument ) ) == NULL )
        {
            send_to_char( "You are not carrying that.\n\r", ch );
            return;
        }

        if ( stash_count( ch ) >= ch->pcdata->stash_max )
        {
            snprintf( buf, sizeof(buf),
                "Your stash is full at %d.  Buy more room at the altar.\n\r",
                ch->pcdata->stash_max );
            send_to_char( buf, ch );
            return;
        }

        /* The same refusals DONATE makes, for the same reasons: a
           corpse rots, and a timed object would rot in storage. */
        if ( obj->item_type == ITEM_CORPSE_PC
          || obj->item_type == ITEM_CORPSE_NPC )
        {
            send_to_char( "That is nobody's idea of a keepsake.\n\r", ch );
            return;
        }

        if ( obj->timer > 0 )
        {
            send_to_char( "That will not last long enough to be worth "
                          "keeping.\n\r", ch );
            return;
        }

        if ( stash_holds_timed( obj ) )
        {
            act( "Something in $p will not last long enough to be worth "
                 "keeping.", ch, obj, NULL, TO_CHAR );
            return;
        }

        if ( !can_drop_obj( ch, obj ) )
        {
            act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
            return;
        }

        act( "You put $p away for safe keeping.", ch, obj, NULL, TO_CHAR );
        act( "$n puts $p away.", ch, obj, NULL, TO_ROOM );

        watch_log( ch, "stashed %s (vnum %d)", obj->short_descr,
            obj->pIndexData->vnum );
        obj_from_char( obj );
        stash_receive( ch, obj );
        achievement_record_event( ch, ACHIEVEMENT_EVENT_STASH_DEPOSIT, true );

        /* At once. A stash written only at quit is a duplication bug
           waiting for a crash. */
        save_char_obj( ch );
        return;
    }

    /* "take" is the cross-character verb below, so it cannot be an
       alias for this one. */
    if ( !str_prefix( arg, "get" ) || !str_prefix( arg, "withdraw" ) )
    {
        OBJ_DATA *prev = NULL;

        if ( !at_altar )
        {
            send_to_char( "Your stash is at the altar, and so is its "
                          "contents.\n\r", ch );
            return;
        }

        if ( argument[0] == '\0' )
        {
            send_to_char( "Take what out of your stash?\n\r", ch );
            return;
        }

        /* ALL, ALL.<name>, or ALL <name> (players' logs, 2026-11-13 & 2026-12-09). */
        if ( !str_cmp( argument, "all" ) || !str_prefix( "all.", argument )
          || !str_prefix( "all ", argument ) )
        {
            const char *want = "";
            OBJ_DATA *next;
            int taken = 0;

            if ( !str_prefix( "all.", argument ) )
                want = argument + 4;
            else if ( !str_prefix( "all ", argument ) )
            {
                want = argument + 4;
                while ( *want == ' ' )
                    want++;
            }

            for ( obj = ch->pcdata->stash; obj != NULL; obj = next )
            {
                next = obj->next_content;
                if ( !can_see_obj( ch, obj )
                ||   ( want[0] != '\0' && !is_name( want, obj->name ) ) )
                {
                    prev = obj;
                    continue;
                }
                if ( prev == NULL )
                    ch->pcdata->stash = next;
                else
                    prev->next_content = next;
                obj->next_content = NULL;
                diary_own_move( true );
                obj_to_char( obj, ch );
                diary_own_move( false );
                watch_log( ch, "withdrew %s (vnum %d) from the stash",
                    obj->short_descr, obj->pIndexData->vnum );
                taken++;
            }
            if ( taken == 0 )
            {
                send_to_char( want[0] != '\0' ? "There is nothing like that in your stash.\n\r"
                                              : "Your stash is empty.\n\r", ch );
                return;
            }
            snprintf( buf, sizeof(buf), "You take %d thing%s out of your stash.\n\r",
                      taken, taken == 1 ? "" : "s" );
            send_to_char( buf, ch );
            act( "$n takes a few things out of their stash.", ch, NULL, NULL, TO_ROOM );
            achievement_record_event( ch, ACHIEVEMENT_EVENT_STASH_WITHDRAW, true );
            save_char_obj( ch );
            return;
        }

        /* By the number STASH shows beside it, or by name. The list is
           numbered, and players typed the number (play journal,
           2026-11-05: STASH GET 57 found nothing). The count walks the
           same objects the list does, the ones the character can see. */
        if ( is_number( argument ) && argument[0] != '-' && argument[0] != '+' )
        {
            /* Six digits is past any stash; longer is never a place in it. */
            int want = -1, seen = 0;

            if ( strlen( argument ) > 6 || !parse_int( argument, INT_MIN, INT_MAX, &want ) )
                want = -1;

            for ( obj = ch->pcdata->stash; obj != NULL; obj = obj->next_content )
            {
                if ( can_see_obj( ch, obj ) && ++seen == want )
                    break;
                prev = obj;
            }
            if ( obj == NULL )
            {
                char msg[MAX_INPUT_LENGTH];

                if ( seen == 0 )
                    snprintf( msg, sizeof(msg), "Your stash is empty.\n\r" );
                else
                    snprintf( msg, sizeof(msg), "Your stash has no number %s: "
                              "STASH lists 1 to %d.\n\r", argument, seen );
                send_to_char( msg, ch );
                return;
            }
        }
        else
        {
            for ( obj = ch->pcdata->stash; obj != NULL; obj = obj->next_content )
            {
                if ( can_see_obj( ch, obj ) && is_name( argument, obj->name ) )
                    break;
                prev = obj;
            }

            if ( obj == NULL )
            {
                /* ALL.<name> takes every match at once: a player typed
                   STASH GET CRYSTALL six times for five (2026-11-20). */
                send_to_char( "There is nothing like that in your stash.  STASH "
                              "GET takes a name or the number STASH shows, and\n\r"
                              "STASH GET ALL.<name> takes every one by that name.\n\r", ch );
                return;
            }
        }

        /* No carry check (owner, 2026-10-04): what is in the stash is
           the character's, and a remort folds a whole level 54 kit into
           one bag that a level 3 could not lift -- so it stayed in the
           stash for good. The limits still apply to picking up more. */
        if ( prev == NULL )
            ch->pcdata->stash = obj->next_content;
        else
            prev->next_content = obj->next_content;
        obj->next_content = NULL;

        diary_own_move( true );     /* their own: no gain to the diary */
        obj_to_char( obj, ch );
        diary_own_move( false );
        watch_log( ch, "withdrew %s (vnum %d) from the stash",
            obj->short_descr, obj->pIndexData->vnum );
        act( "You take $p out of your stash.", ch, obj, NULL, TO_CHAR );
        act( "$n takes $p out of their stash.", ch, obj, NULL, TO_ROOM );
        achievement_record_event( ch, ACHIEVEMENT_EVENT_STASH_WITHDRAW, true );

        save_char_obj( ch );
        return;
    }

    if ( !str_prefix( arg, "link" ) || !str_prefix( arg, "unlink" ) )
    {
        bool undoing = ( arg[0] == 'u' || arg[0] == 'U' );
        char one[MAX_INPUT_LENGTH];

        one_argument( argument, one );

        if ( one[0] == '\0' )
        {
            send_to_char( undoing ? "Unlink from whom?\n\r"
                                  : "Link with which of your characters?\n\r",
                ch );
            return;
        }

        if ( !str_cmp( one, ch->name ) )
        {
            send_to_char( "You already have your own stash.\n\r", ch );
            return;
        }

        if ( !undoing && stash_is_linked( ch, one ) )
        {
            send_to_char( "You have already named them.\n\r", ch );
            return;
        }

        if ( undoing && !stash_is_linked( ch, one ) )
        {
            send_to_char( "You have not named them.\n\r", ch );
            return;
        }

        if ( !undoing && stash_link_count( ch ) >= STASH_MAX_LINKS )
        {
            snprintf( buf, sizeof(buf),
                "You cannot keep more than %d of these.\n\r",
                STASH_MAX_LINKS );
            send_to_char( buf, ch );
            return;
        }

        /* Tell the other side before committing: if they have blocked
           this character there is nothing to record, and saying so
           beats leaving an offer that can never be answered. */
        if ( !stash_record_offer( ch, one, !undoing ) && !undoing )
        {
            send_to_char( "They are not accepting stash links from you.\n\r",
                ch );
            return;
        }

        /* Build from the old list before freeing it: the pool reuses a
           freed block's first bytes, so reading it after the free put
           allocator bytes in front of every name after the first. */
        {
            char *links = stash_name_list(
                ch->pcdata->stash_links, one, !undoing );

            free_string( ch->pcdata->stash_links );
            ch->pcdata->stash_links = links;
        }

        /* Answering an offer clears it: it is no longer outstanding. */
        if ( !undoing && is_name( one, ch->pcdata->stash_offers ) )
        {
            char *left = stash_name_list( ch->pcdata->stash_offers, one, false );

            free_string( ch->pcdata->stash_offers );
            ch->pcdata->stash_offers = left;
        }

        save_char_obj( ch );

        if ( undoing )
        {
            snprintf( buf, sizeof(buf),
                "You no longer share a stash with %s.\n\r",
                capitalize( one ) );
        }
        else if ( stash_link_is_mutual( ch, one ) )
        {
            snprintf( buf, sizeof(buf),
                "Linked.  You and %s now share a stash.\n\r",
                capitalize( one ) );
        }
        else
        {
            /* Nothing is shared until the other side answers, and
               saying so is the whole point of the handshake. */
            snprintf( buf, sizeof(buf),
                "Noted.  Nothing is shared until you log in as %s and "
                "type '{0Fstash link %s{00'.\n\r",
                capitalize( one ), ch->name );
        }
        send_to_char( buf, ch );
        return;
    }

    if ( !str_prefix( arg, "deny" ) || !str_prefix( arg, "refuse" ) )
    {
        char one[MAX_INPUT_LENGTH];

        one_argument( argument, one );

        if ( one[0] == '\0' )
        {
            if ( !stash_has_offers( ch ) )
                send_to_char( "Nobody has offered.\n\r", ch );
            else
            {
                snprintf( buf, sizeof(buf), "Waiting on you: %s\n\r",
                    ch->pcdata->stash_offers );
                send_to_char( buf, ch );
            }
            return;
        }

        if ( !is_name( one, ch->pcdata->stash_offers ) )
        {
            send_to_char( "They have not offered.\n\r", ch );
            return;
        }

        {
            char *left = stash_name_list( ch->pcdata->stash_offers, one, false );

            free_string( ch->pcdata->stash_offers );
            ch->pcdata->stash_offers = left;
        }
        save_char_obj( ch );

        snprintf( buf, sizeof(buf),
            "Refused.  If %s keeps asking, '{0Fstash block %s{00'.\n\r",
            capitalize( one ), capitalize( one ) );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_prefix( arg, "block" ) || !str_prefix( arg, "unblock" ) )
    {
        bool lifting = ( !str_prefix( arg, "unblock" ) && arg[0] == 'u' );
        char one[MAX_INPUT_LENGTH];

        one_argument( argument, one );

        if ( one[0] == '\0' )
        {
            if ( ch->pcdata->stash_blocks == NULL
              || ch->pcdata->stash_blocks[0] == '\0' )
                send_to_char( "You are refusing nobody.\n\r", ch );
            else
            {
                snprintf( buf, sizeof(buf), "Refusing offers from: %s\n\r",
                    ch->pcdata->stash_blocks );
                send_to_char( buf, ch );
            }
            return;
        }

        {
            char *updated = stash_name_list( ch->pcdata->stash_blocks,
                one, !lifting );

            free_string( ch->pcdata->stash_blocks );
            ch->pcdata->stash_blocks = updated;
        }

        /* A block drops anything they have already put in front of you,
           or the notice would keep arriving from somebody you have
           just refused. */
        if ( !lifting && is_name( one, ch->pcdata->stash_offers ) )
        {
            char *left = stash_name_list( ch->pcdata->stash_offers, one, false );

            free_string( ch->pcdata->stash_offers );
            ch->pcdata->stash_offers = left;
        }

        save_char_obj( ch );

        snprintf( buf, sizeof(buf), "%s can %soffer you a stash link.\n\r",
            capitalize( one ), lifting ? "" : "no longer " );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_prefix( arg, "of" ) || !str_prefix( arg, "take" ) )
    {
        bool taking = ( arg[0] == 't' || arg[0] == 'T' );
        char who[MAX_INPUT_LENGTH];
        DESCRIPTOR_DATA offline_desc;
        CHAR_DATA *owner;
        bool offline = false;

        argument = one_argument( argument, who );

        if ( who[0] == '\0' )
        {
            send_to_char( taking ? "Syntax: stash take <character> <item>\n\r"
                                 : "Syntax: stash of <character>\n\r", ch );
            return;
        }

        if ( !stash_link_is_mutual( ch, who ) )
        {
            send_to_char( "You do not share a stash with them.\n\r", ch );
            return;
        }

        if ( taking && !at_altar )
        {
            send_to_char( "Their stash is at the altar too.\n\r", ch );
            return;
        }

        {
            /* By name, seen or not: an unseen partner who is online is
               worked on in memory, never loaded again from disk. */
            bool logging_in;
            const char *why = NULL;

            owner = player_in_game( who, &logging_in );
            if ( owner != NULL && logging_in )
            {
                send_to_char( "They are just logging in; try again in a moment.\n\r", ch );
                return;
            }
            if ( owner == NULL )
            {
                if ( ( owner = offline_player_load( &offline_desc, who, &why ) ) == NULL )
                {
                    send_to_char( why, ch );
                    return;
                }
                offline = true;
            }
        }

        if ( IS_NPC(owner) || owner->pcdata == NULL )
        {
            if ( offline )
                extract_char( owner, true );
            return;
        }

        /* The owner's file held still (an unsettled death): what leaves
           their stash in memory would come back with their file, and the
           taker would keep a copy (review, 2026-11-03). Looking is fine. */
        if ( taking && corpse_registry_holds_still( owner ) )
        {
            snprintf( buf, sizeof(buf),
                "%s's last death has not been laid to rest yet; nothing can leave "
                "their stash until it is.\n\r", capitalize( owner->name ) );
            send_to_char( buf, ch );
            if ( offline )
                extract_char( owner, true );
            return;
        }

        if ( !taking )
        {
            OBJ_DATA *item;
            int number = 0;

            snprintf( buf, sizeof(buf), "%s's stash holds %d of %d:\n\r",
                capitalize( who ), stash_count( owner ),
                owner->pcdata->stash_max );
            send_to_char( buf, ch );

            for ( item = owner->pcdata->stash; item != NULL;
                  item = item->next_content )
            {
                snprintf( buf, sizeof(buf), "  %3d) %s\n\r", ++number,
                    format_obj_to_char( item, ch, true ) );
                send_to_char( buf, ch );
            }

            if ( number == 0 )
                send_to_char( "  It is empty.\n\r", ch );
        }
        else if ( argument[0] == '\0' )
        {
            send_to_char( "Take what out of their stash?\n\r", ch );
        }
        else
        {
            OBJ_DATA *item;
            OBJ_DATA *prev = NULL;

            for ( item = owner->pcdata->stash; item != NULL;
                  item = item->next_content )
            {
                if ( can_see_obj( ch, item ) && is_name( argument, item->name ) )
                    break;
                prev = item;
            }

            if ( item == NULL )
                send_to_char( "There is nothing like that in their stash.\n\r",
                    ch );
            else
                stash_take_commit( ch, owner, item, prev, offline );
        }

        if ( offline )
            extract_char( owner, true );
        return;
    }

    if ( !str_prefix( arg, "buy" ) )
    {
        long cost, paid = 0;
        int want = 1, bought = 0;

        if ( !at_altar )
        {
            send_to_char( "Room is bought at the altar.\n\r", ch );
            return;
        }

        /* STASH BUY <n> buys that many steps at once (players' logs,
           2026-11-13: STASH BUY twelve times in a row). */
        if ( argument[0] != '\0'
        &&   ( !is_number( argument ) || strlen( argument ) > 3
            || !parse_int( argument, 1, 999, &want ) ) )
        {
            send_to_char( "Buy how many steps of room?\n\r", ch );
            return;
        }
        if ( want == 1 && ch->desc != NULL && ch->desc->repeat == 2 )
            send_to_char( "(Tip: STASH BUY <number> buys several steps at once.)\n\r", ch );

        while ( bought < want )
        {
            if ( ch->pcdata->stash_max >= STASH_SLOTS_MAX )
            {
                if ( bought == 0 )
                    send_to_char( "Your stash is already as large as it goes.\n\r", ch );
                break;
            }

            cost = stash_upgrade_copper( ch );

            if ( !has_enough_copper( ch, cost ) )
            {
                char price[MAX_INPUT_LENGTH];

                format_price( cost, price, sizeof(price) );
                snprintf( buf, sizeof(buf),
                    "%s %d slots cost %s, and you do not have it.\n\r",
                    bought == 0 ? "Another" : "The next", STASH_SLOTS_STEP, price );
                send_to_char( buf, ch );
                break;
            }

            if ( !spend_copper( ch, cost ) )
            {
                send_to_char( "Something went wrong counting your coin.\n\r", ch );
                break;
            }

            ch->pcdata->stash_max = UMIN( ch->pcdata->stash_max + STASH_SLOTS_STEP,
                                          STASH_SLOTS_MAX );
            paid += cost;
            bought++;
            achievement_record_event( ch, ACHIEVEMENT_EVENT_STASH_EXPAND, true );
        }

        if ( bought == 0 )
            return;
        {
            char price[MAX_INPUT_LENGTH];

            format_price( paid, price, sizeof(price) );
            snprintf( buf, sizeof(buf),
                "You pay %s.  Your stash now holds %d.\n\r",
                price, ch->pcdata->stash_max );
        }
        send_to_char( buf, ch );
        act( "$n pays for more room at the altar.", ch, NULL, NULL, TO_ROOM );
        achievement_check_state( ch, true );

        save_char_obj( ch );
        return;
    }

    send_to_char(
        "Syntax: stash                     -- what is in it\n\r"
        "        stash put <item>          -- from anywhere in the world\n\r"
        "        stash get <item>|all     -- at the altar only\n\r"
        "        stash buy [<number>]      -- more room, at the altar\n\r"
        "        stash link <character>    -- share with another of yours\n\r"
        "        stash unlink <character>  -- stop sharing\n\r"
        "        stash of <character>      -- what is in theirs\n\r"
        "        stash take <character> <item> -- at the altar only\n\r"
        "        stash deny <character>    -- refuse an offer\n\r"
        "        stash block <character>   -- and stop them asking\n\r",
        ch );
}

void do_donate( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    OBJ_DATA *container;
    ROOM_INDEX_DATA *curr_room;
    ROOM_INDEX_DATA *location = NULL;
    int where;

    one_argument( argument, arg );

    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if ( arg[0] == '\0' || !str_cmp( arg, ch->name ) )
    {
	send_to_char("Donate what?\n",ch);
	return;
    }

	if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	   send_to_char( "You don't have that item.\n\r", ch );
	   return;
    }
    if ( obj->item_type == ITEM_CORPSE_PC || obj->timer > 0)
    {

	   send_to_char(
		"You can't donate that.\n\r",ch);
	   return;
    }

    if ( !can_drop_obj( ch, obj ) )
	{
	    act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	    return;
	}

    curr_room=ch->in_room;
    where = dice(1,7);
    switch (where)
    {
      case 1:
        location=get_room_index(4208);
	break;
      case 2:
	location=get_room_index(4639);
	break;
      case 3:
	location=get_room_index(4511);
	break;
      case 4:
	location=get_room_index(4460);
	break;
      case 5:
	location=get_room_index(4328);
	break;
      case 6:
	location=get_room_index(4804);
	break;
      case 7:
	location=get_room_index(4721);
	break;
    }
/*
 *  I changed the next if statement to allow donating to the pit from the
 *  same room that the pit is in (4208), and squelching the double donate
 *  message that is sent to the room in that instance.
 *                                                         Stormy 5-26-94
 */

    if ((curr_room==NULL) || (location==NULL))
    {
	send_to_char("Error: Your donation failed, please inform an Immortal.\n\r",
				ch);
	return;
   }

    if (curr_room != location)
    {
	   act( "$n donates $p.", ch, obj, NULL, TO_ROOM );
    }

    act("You donate $p.",ch, obj, NULL, TO_CHAR);

    char_from_room(ch);
    char_to_room(ch, location);

    /* log_string("Char to room location\n\r"); */

    act( "$n donates $p.",ch,obj,NULL,TO_ROOM);

    if ((container=get_obj_here(ch, "pit"))==NULL)
    {
	  send_to_char ("The donation pit has been removed!.\n\r",ch);
	  send_to_char ("Please consult an immortal.\n\r",ch);
	  char_from_room(ch);
	  char_to_room(ch,curr_room);
	  return;
    }

    obj_from_char( obj );
    obj_to_obj(obj,container);
    char_from_room( ch );
    char_to_room(ch,curr_room);

    /* log_string("Char to room curr_room\n\r"); */
    return;
}


/*
 * "The stash" named where a container goes: GET X STASH, PUT X STASH,
 * LOOK IN STASH (players' logs, 2026-11-13: seven times "That's not a
 * container.", from the altar's decorative chest, which answers to
 * "stash"). Means STASH unless a real container by that name is here.
 */
bool stash_meant( CHAR_DATA *ch, const char *word, OBJ_DATA *container )
{
    if ( IS_NPC(ch) || ch->pcdata == NULL || word == NULL || str_cmp( word, "stash" ) )
        return false;
    return container == NULL
        || ( container->item_type != ITEM_CONTAINER
          && container->item_type != ITEM_CORPSE_NPC
          && container->item_type != ITEM_CORPSE_PC );
}

void do_get( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    OBJ_DATA *obj = NULL;
    OBJ_DATA *obj_next;
    OBJ_DATA *container;
    bool found;

    argument = one_argument( argument, arg1 );
    bool explicit_from = false;

    argument = one_argument( argument, arg2 );

    if (!str_cmp(arg2,"from"))
    {
	explicit_from = true;
	argument = one_argument(argument,arg2);
    }
    else if ( !str_cmp( arg1, "all" ) && arg2[0] != '\0' && argument[0] != '\0' )
    {
	/* 'get all <item> [from] <container>' -> 'get all.<item> <container>' */
	char arg3[MAX_INPUT_LENGTH];
	char combined[MAX_INPUT_LENGTH + 8];
	char *rest = one_argument( argument, arg3 );

	if ( !str_cmp( arg3, "from" ) )
	    one_argument( rest, arg3 );
	if ( arg3[0] != '\0' )
	{
	    snprintf( combined, sizeof(combined), "all.%s", arg2 );
	    toc_strlcpy( arg1, combined, sizeof(arg1) );
	    toc_strlcpy( arg2, arg3, sizeof(arg2) );
	}
    }

    /* Get type. */
    if ( arg1[0] == '\0' )
    {
	send_to_char( "Get what?\n\r", ch );
	return;
    }

    /* From the room, or from anything not carried, is into their hands
       from somebody else's: refused while their death is unsettled. */
    if ( corpse_registry_holds_still( ch ) )
    {
	OBJ_DATA *from = arg2[0] != '\0' ? get_obj_here( ch, arg2 ) : NULL;

	if ( ( arg2[0] == '\0' || ( from != NULL && from->carried_by != ch ) )
	&&   corpse_registry_refuses_trade( ch, NULL ) )
	    return;
    }

    if ( arg2[0] == '\0' )
    {
	if ( str_cmp( arg1, "all" ) && str_prefix( "all.", arg1 ) )
	{
	    /* 'get obj' */
	    obj = get_obj_list( ch, arg1, ch->in_room->contents );

	    if ( obj == NULL || obj->item_type == ITEM_MANIPULATION ||
		     IS_SET(obj->extra_flags2, ITEM2_NO_CAN_SEE) )
	    {
		act( "I see no $T here.", ch, NULL, arg1, TO_CHAR );
		return;
	    }

	    get_obj( ch, obj, NULL );
	}
	else
	{
	    /* 'get all' or 'get all.obj' */
	    found = false;
	    for ( obj = ch->in_room->contents; obj != NULL; obj = obj_next )
	    {
		obj_next = obj->next_content;

		if ( ( arg1[3] == '\0' || is_name( &arg1[4], obj->name ) )
		&&   can_see_obj( ch, obj ) )
		{
		  if(obj->item_type != ITEM_MANIPULATION &&
		     !IS_SET(obj->extra_flags2, ITEM2_NO_CAN_SEE) )
		  {
		    found = true;
		    get_obj( ch, obj, NULL );
		  }
		}
	    }

	    if ( !found )
	    {
		if ( arg1[3] == '\0' )
		    send_to_char( "I see nothing here.\n\r", ch );
		else
		    act( "I see no $T here.", ch, NULL, &arg1[4], TO_CHAR );
	    }
	}
    }
    else
    {   int amount;
        char buf[1000];

	/* 'get ... container' */
	if ( !str_cmp( arg2, "all" ) || !str_prefix( "all.", arg2 ) )
	{
	    send_to_char( "You can't do that.\n\r", ch );
	    return;
	}

	container = get_obj_here( ch, arg2 );
	if ( stash_meant( ch, arg2, container ) )
	{
	    char line[MAX_INPUT_LENGTH + 8];

	    snprintf( line, sizeof(line), "get %s", arg1 );
	    do_stash( ch, line );
	    return;
	}
	if ( container == NULL )
	{
	    act( "I see no $T here.", ch, NULL, arg2, TO_CHAR );
	    return;
	}

	/* 'get all <item>' on the floor when <item> is not a container/corpse
	   (e.g. 'get all sword' instead of 'get all.sword'). */
	if ( !explicit_from
	&&   !str_cmp( arg1, "all" )
	&&   container->item_type != ITEM_CONTAINER
	&&   container->item_type != ITEM_CORPSE_NPC
	&&   container->item_type != ITEM_CORPSE_PC
	&&   container->item_type != ITEM_MANIPULATION
	&&   !IS_SET(container->extra_flags2, ITEM2_NO_CAN_SEE)
	&&   get_obj_list( ch, arg2, ch->in_room->contents ) != NULL )
	{
	    bool got_any = false;
	    for ( obj = ch->in_room->contents; obj != NULL; obj = obj_next )
	    {
		obj_next = obj->next_content;
		if ( is_name( arg2, obj->name )
		&&   can_see_obj( ch, obj )
		&&   obj->item_type != ITEM_MANIPULATION
		&&   !IS_SET(obj->extra_flags2, ITEM2_NO_CAN_SEE) )
		{
		    got_any = true;
		    get_obj( ch, obj, NULL );
		}
	    }
	    if ( got_any )
		return;
	}

	switch ( container->item_type )
	{
	default:
	    if(IS_SET(container->extra_flags2, ITEM2_NO_CAN_SEE) )
	    {
	      send_to_char("I see nothing here.\n\r",ch);
	      return;
	    }

	    send_to_char( "That's not a container.\n\r", ch );
	    return;

	case ITEM_CONTAINER:
	case ITEM_CORPSE_NPC:
	    break;
        case ITEM_MONEY:
          if (!is_number(arg1)) {
             send_to_char("Specify a number of coins you want to get.\n\r",ch);
             return;
          }
          if (!parse_positive_int(arg1, &amount)) {
            send_to_char("How many coins do you want to get?\n\r",ch);
            return;
          }
          if (container->value[0] < amount) {
             send_to_char("But there are not that many coins.\n\r",ch);
             return;
          }
          if (query_carry_coins(ch,amount) > can_carry_w(ch)) {
             send_to_char("but you can't carry that many coins.\n\r",ch);
             return;
          }
          if (!can_adjust_coin_balance(ch, amount, container->value[1])) {
             send_to_char("You cannot safely carry any more of those coins.\n\r",ch);
             return;
          }
          switch(container->value[1]) {
             case TYPE_PLATINUM:
                adjust_coin_balance(ch, amount, TYPE_PLATINUM);
                snprintf(buf, sizeof(buf),"You get %d platinum coins.\n\r",amount);
                break;
             case TYPE_GOLD:
                adjust_coin_balance(ch, amount, TYPE_GOLD);
                snprintf(buf, sizeof(buf),"You get %d gold coins.\n\r",amount);
                break;
             case TYPE_SILVER:
                adjust_coin_balance(ch, amount, TYPE_SILVER);
                snprintf(buf, sizeof(buf),"You get %d silver coins.\n\r",amount);
                break;
             case TYPE_COPPER:
                adjust_coin_balance(ch, amount, TYPE_COPPER);
                snprintf(buf, sizeof(buf),"You get %d copper coins.\n\r",amount);
                break;
             default:
                snprintf(buf, sizeof(buf),"You get zippo.\n\r");
          }
          send_to_char(buf,ch);
          resize_money_pile(container, container->value[0] - amount);
          return;

	case ITEM_CORPSE_PC:
	    {
		const char *why = loot_refusal( ch, container );

		if ( why != NULL )
		{
		    act( why, ch, container, NULL, TO_CHAR );
		    return;
		}
	    }
	}

	if ( IS_SET(container->value[1], CONT_CLOSED) )
	{
	    act( "The $d is closed.", ch, NULL, container->name, TO_CHAR );
	    return;
	}

	if ( str_cmp( arg1, "all" ) && str_prefix( "all.", arg1 ) )
	{
	    int wanted_coin_type = -1;

	    if ( !str_cmp(arg1, "gold") )
		wanted_coin_type = TYPE_GOLD;
	    else if ( !str_cmp(arg1, "silver") )
		wanted_coin_type = TYPE_SILVER;
	    else if ( !str_cmp(arg1, "copper") )
		wanted_coin_type = TYPE_COPPER;
	    else if ( !str_cmp(arg1, "platinum") )
		wanted_coin_type = TYPE_PLATINUM;

	    if ( wanted_coin_type >= 0 )
	    {
		for ( obj = container->contains; obj != NULL; obj = obj->next_content )
		{
		    if ( obj->item_type == ITEM_MONEY && obj->value[1] == wanted_coin_type )
			break;
		}

		if ( obj != NULL )
		{
		    get_obj( ch, obj, container );
		    return;
		}
	    }

	    /* 'get obj container' */
	    obj = get_obj_list( ch, arg1, container->contains );
	    if(obj == NULL )
	    {
		act( "I see nothing like that in the $T.",
		    ch, NULL, arg2, TO_CHAR );
		return;
	    }
	    get_obj( ch, obj, container );
	}
	else
	{
	    /* 'get all container' or 'get all.obj container' */
	    found = false;
	    for ( obj = container->contains; obj != NULL; obj = obj_next )
	    {
		obj_next = obj->next_content;
		if ( ( arg1[3] == '\0' || is_name( &arg1[4], obj->name ) )
		&&   can_see_obj( ch, obj ) )
		{
		    found = true;
		    if (container->pIndexData != NULL
		    &&  container->pIndexData->vnum == OBJ_VNUM_PIT
		    &&  !IS_IMMORTAL(ch))
		    {
			send_to_char("Don't be so greedy!\n\r",ch);
			return;
		    }
		    get_obj( ch, obj, container );
		}
	    }

	    if ( !found )
	    {
		if ( arg1[3] == '\0' )
		    act( "I see nothing in the $T.",
			ch, NULL, arg2, TO_CHAR );
		else
		    act( "I see nothing like that in the $T.",
			ch, NULL, arg2, TO_CHAR );
	    }
	}
    }

    return;
}


void do_put( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    bool found = false;
    bool hidden = false;
    OBJ_DATA *container;
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    int chance;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if (!str_cmp(arg2,"in"))
	argument = one_argument(argument,arg2);
    else if ( !str_cmp( arg1, "all" ) && arg2[0] != '\0' && argument[0] != '\0' )
    {
	/* 'put all <item> [in] <container>' -> 'put all.<item> <container>' */
	char arg3[MAX_INPUT_LENGTH];
	char combined[MAX_INPUT_LENGTH + 8];
	char *rest = one_argument( argument, arg3 );

	if ( !str_cmp( arg3, "in" ) )
	    one_argument( rest, arg3 );
	if ( arg3[0] != '\0' )
	{
	    snprintf( combined, sizeof(combined), "all.%s", arg2 );
	    toc_strlcpy( arg1, combined, sizeof(arg1) );
	    toc_strlcpy( arg2, arg3, sizeof(arg2) );
	}
    }

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
	send_to_char( "Put what in what?\n\r", ch );
	return;
    }

    if ( !str_cmp( arg2, "all" ) || !str_prefix( "all.", arg2 ) )
    {
	send_to_char( "You can't do that.\n\r", ch );
	return;
    }

    container = get_obj_here( ch, arg2 );
    if ( stash_meant( ch, arg2, container ) )
    {
	char line[MAX_INPUT_LENGTH + 8];

	snprintf( line, sizeof(line), "put %s", arg1 );
	do_stash( ch, line );
	return;
    }
    if ( container == NULL
	|| container->item_type == ITEM_MANIPULATION )
    {
	act( "I see no $T here.", ch, NULL, arg2, TO_CHAR );
	return;
    }

    if ( container->item_type != ITEM_CONTAINER )
    {
	send_to_char( "That's not a container.\n\r", ch );
	return;
    }

    /* Into something not carried is out of their hands. */
    if ( container->carried_by != ch
    &&   corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if ( IS_SET(container->value[1], CONT_CLOSED) )
    {
	act( "The $d is closed.", ch, NULL, container->name, TO_CHAR );
	return;
    }

    if ( str_cmp( arg1, "all" ) && str_prefix( "all.", arg1 ) )
    {
	/* 'put obj container' */
	if ( ( obj = get_obj_carry( ch, arg1 ) ) == NULL )
	{
	    send_to_char( "You do not have that item.\n\r", ch );
	    return;
	}

	if ( obj == container )
	{
	    send_to_char( "You can't fold it into itself.\n\r", ch );
	    return;
	}

	if ( !can_drop_obj( ch, obj ) )
	{
	    act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	    return;
	}

	{
	    OBJ_DATA *ext_root = obj_extension_ancestor( container );

	    if ( ext_root != NULL )
	    {
		if ( obj_contains_extension_bag( obj ) )
		{
		    send_to_char( "An Undetectable Extension Charm refuses to fold inside another one.\n\r", ch );
		    return;
		}
		if ( obj_contained_count( ext_root ) + obj_subtree_count( obj ) > EXTENSION_BAG_MAX_ITEMS )
		{
		    send_to_char( "Even the Undetectable Extension Charm has reached its limit.\n\r", ch );
		    return;
		}
	    }

	    if ( !obj_is_extension_bag( container )
	    &&   get_obj_weight( obj ) + get_obj_weight( container )
		 > container->value[0] )
	    {
		send_to_char( "It won't fit.\n\r", ch );
		return;
	    }
	}

		if (container->pIndexData != NULL
		&&  container->pIndexData->vnum == OBJ_VNUM_PIT
	&&  !CAN_WEAR(container,ITEM_TAKE)) {
	    if (obj->timer)
	    {
		send_to_char( "Only permanent items may go in the pit.\n\r",ch);
		return;
	    }
	    else
	    {
                obj->timer = (int16_t)number_range(100,200);
	    }
	}

	chance = get_skill(ch,gsn_sleight_of_hand);
	if( ( !skill_untrained( ch, chance ) && skill_roll_landed( ch, number_percent () < chance - 5 ) ) || IS_IMMORTAL (ch) )
        {
	   hidden = true;
          check_improve(ch,gsn_sleight_of_hand,true,8);
        }

	obj_from_char( obj );
	obj_to_obj( obj, container );

	if(!hidden)
	  act( "$n puts $p in $P.", ch, obj, container, TO_ROOM );
	act( "You put $p in $P.", ch, obj, container, TO_CHAR );
    }
    else
    {
	/* 'put all container' or 'put all.obj container' */
	OBJ_DATA *ext_root = obj_extension_ancestor( container );
	int ext_count = ext_root != NULL ? obj_contained_count( ext_root ) : 0;

	for ( obj = ch->carrying; obj != NULL; obj = obj_next )
	{
	    obj_next = obj->next_content;

	    if ( ( arg1[3] == '\0' || is_name( &arg1[4], obj->name ) )
	    &&   can_see_obj( ch, obj )
	    &&   obj->wear_loc == WEAR_NONE
	    &&   obj != container
	    &&   can_drop_obj( ch, obj ) )
	    {
		int sub_count = 0;

		if ( ext_root != NULL )
		{
		    if ( obj_contains_extension_bag( obj ) )
			continue;
		    sub_count = obj_subtree_count( obj );
		    if ( ext_count + sub_count > EXTENSION_BAG_MAX_ITEMS )
			continue;
		}

		if ( !obj_is_extension_bag( container )
		&&   get_obj_weight( obj ) + get_obj_weight( container )
		     > container->value[0] )
		    continue;

                if (container->pIndexData != NULL
                &&  container->pIndexData->vnum == OBJ_VNUM_PIT
                &&  !CAN_WEAR(container, ITEM_TAKE) )
                {
                    if (obj->timer)
                        continue;
                    else
                        obj->timer = (int16_t)number_range(100,200);
                }

		found = true;
		hidden = false;
		chance = get_skill(ch,gsn_sleight_of_hand);
		if( ( !skill_untrained( ch, chance ) && skill_roll_landed( ch, number_percent () < chance - 5 ) ) || IS_IMMORTAL (ch) )
		{
		  hidden = true;
		  check_improve(ch,gsn_sleight_of_hand,true,8);
		}

		obj_from_char( obj );
		obj_to_obj( obj, container );
		if ( ext_root != NULL )
		    ext_count += sub_count;

		if(!hidden)
		   act( "$n puts $p in $P.", ch, obj, container, TO_ROOM );
		act( "You put $p in $P.", ch, obj, container, TO_CHAR );
	    }
	}

	if ( !found )
	{
	    if ( arg1[3] == '\0' )
		act( "You have nothing suitable to put in $P.",
		    ch, NULL, container, TO_CHAR );
	    else
		act( "You have nothing like that to put in $P.",
		    ch, NULL, container, TO_CHAR );
	}
    }

    return;
}


static bool room_coin_merge_total(ROOM_INDEX_DATA *room, int amount,
                                  int coin_type, int *merged_amount)
{
    OBJ_DATA *obj;
    long total = amount;

    if (room == NULL || amount <= 0 || merged_amount == NULL)
        return false;

    for (obj = room->contents; obj != NULL; obj = obj->next_content)
    {
        int pile_amount;
        int vnum = obj->pIndexData != NULL ? obj->pIndexData->vnum : -1;

        if (obj->item_type != ITEM_MONEY || obj->value[1] != coin_type
        || (vnum != OBJ_VNUM_MONEY_ONE && vnum != OBJ_VNUM_MONEY_SOME))
            continue;

        pile_amount = vnum == OBJ_VNUM_MONEY_ONE ? 1 : obj->value[0];
        if (pile_amount <= 0 || total > INT_MAX - pile_amount)
            return false;
        total += pile_amount;
    }

    *merged_amount = (int)total;
    return true;
}

static void extract_room_coin_type(ROOM_INDEX_DATA *room, int coin_type)
{
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;

    if (room == NULL)
        return;

    for (obj = room->contents; obj != NULL; obj = obj_next)
    {
        int vnum = obj->pIndexData != NULL ? obj->pIndexData->vnum : -1;

        obj_next = obj->next_content;
        if (obj->item_type == ITEM_MONEY && obj->value[1] == coin_type
        && (vnum == OBJ_VNUM_MONEY_ONE || vnum == OBJ_VNUM_MONEY_SOME))
            extract_obj(obj);
    }
}

void do_drop( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    bool found;
    int count;

    argument = one_argument( argument, arg );

    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if ( arg[0] == '\0' )
    {
	send_to_char( "Drop what?\n\r", ch );
	return;
    }

    if(is_number(arg)) {
	int amount;

	if(!parse_positive_int(arg, &amount)) {
	    send_to_char("Drop a valid positive number of coins.\n\r",ch);
	    return;
	}
	argument = one_argument(argument,arg);

	if(!str_cmp(arg,"coins") || !str_cmp(arg, "coin" )) {
	    send_to_char("With the new monetary system, you need to "
		 "specify which type of coin.\n"
		 "Options are: copper, silver, gold or platinum\n\r",ch);
	    return;
	}

	if(!str_cmp(arg,"platinum")) {
	    if(amount > ch->new_platinum) {
		send_to_char("You don't have enough platinum.\n\r",ch);
		return;
	} else {
		int original_amount = amount;
		if (!room_coin_merge_total(ch->in_room, amount, TYPE_PLATINUM,
		                           &amount)) {
		    send_to_char("There are too many coins here to merge safely.\n\r", ch);
		    return;
		}
		extract_room_coin_type(ch->in_room, TYPE_PLATINUM);

		obj_to_room( create_money(amount,TYPE_PLATINUM),
			ch->in_room);
		act( "$n drops some platinum.", ch, NULL, NULL, TO_ROOM );
		adjust_coin_balance(ch, -original_amount, TYPE_PLATINUM);

                if(original_amount >= 5000) {
                    snprintf( buf, sizeof(buf), "%s dropped %d platinum. [Room: %d]",
                        ch->name, original_amount, ch->in_room->vnum);
                    wizinfo(buf,LEVEL_IMMORTAL);
                }

		send_to_char( "OK.\n\r", ch );
		return;
    	    }
	} else if(!str_cmp(arg,"gold")) {
	    if(amount > ch->new_gold) {
		send_to_char("You don't have enough gold.\n\r",ch);
		return;
	} else {
		int original_amount = amount;
		if (!room_coin_merge_total(ch->in_room, amount, TYPE_GOLD,
		                           &amount)) {
		    send_to_char("There are too many coins here to merge safely.\n\r", ch);
		    return;
		}
		extract_room_coin_type(ch->in_room, TYPE_GOLD);

		obj_to_room( create_money(amount,TYPE_GOLD),
			ch->in_room);
		act( "$n drops some gold.", ch, NULL, NULL, TO_ROOM );
		adjust_coin_balance(ch, -original_amount, TYPE_GOLD);

                if(original_amount >= 25000) {
                    snprintf( buf, sizeof(buf), "%s dropped %d gold. [Room: %d]",
                        ch->name, original_amount, ch->in_room->vnum);
                    wizinfo(buf,LEVEL_IMMORTAL);
                }

		send_to_char( "OK.\n\r", ch );
		return;
    	    }
	} else if(!str_cmp(arg,"silver")) {
	    if(amount > ch->new_silver) {
		send_to_char("You don't have enough silver.\n\r",ch);
		return;
	} else {
		int original_amount = amount;
		if (!room_coin_merge_total(ch->in_room, amount, TYPE_SILVER,
		                           &amount)) {
		    send_to_char("There are too many coins here to merge safely.\n\r", ch);
		    return;
		}
		extract_room_coin_type(ch->in_room, TYPE_SILVER);

		obj_to_room( create_money(amount,TYPE_SILVER),
			ch->in_room);
		act( "$n drops some silver.", ch, NULL, NULL, TO_ROOM );
		adjust_coin_balance(ch, -original_amount, TYPE_SILVER);
		send_to_char( "OK.\n\r", ch );
		return;
    	    }
	} else if(!str_cmp(arg,"copper")) {
	    if(amount > ch->new_copper) {
		send_to_char("You don't have enough copper.\n\r",ch);
		return;
	} else {
		int original_amount = amount;
		if (!room_coin_merge_total(ch->in_room, amount, TYPE_COPPER,
		                           &amount)) {
		    send_to_char("There are too many coins here to merge safely.\n\r", ch);
		    return;
		}
		extract_room_coin_type(ch->in_room, TYPE_COPPER);

		obj_to_room( create_money(amount,TYPE_COPPER),
			ch->in_room);
		act( "$n drops some copper.", ch, NULL, NULL, TO_ROOM );
		adjust_coin_balance(ch, -original_amount, TYPE_COPPER);
		send_to_char( "OK.\n\r", ch );
		return;
    	    }
	} else {
	    send_to_char("With the new monetary system, you need to "
		 "specify which type of coin.\n"
		 "Options are: copper, silver, gold or platinum\n\r",ch);
	    return;
	}
    }

    count = 0;

    /* 'drop all <item>' means 'drop all.<item>', never drop the whole pack
       (players' logs, 2026-12-09). */
    if ( !str_cmp( arg, "all" ) && argument[0] != '\0' )
    {
	char filter[MAX_INPUT_LENGTH];
	char combined[MAX_INPUT_LENGTH + 8];

	one_argument( argument, filter );
	if ( filter[0] != '\0' )
	{
	    snprintf( combined, sizeof(combined), "all.%s", filter );
	    toc_strlcpy( arg, combined, sizeof(arg) );
	}
    }

    if ( str_cmp( arg, "all" ) && str_prefix( "all.", arg ) )
    {
	/* 'drop obj', in as many words as were typed */
	if ( argument[0] != '\0' )
	{
	    char whole[MAX_INPUT_LENGTH * 2 + 2];

	    snprintf( whole, sizeof(whole), "%s %s", arg, argument );
	    object_phrase( whole, arg, sizeof(arg) );
	}
	if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
	{
	    OBJ_DATA *worn = get_obj_wear( ch, arg );

	    if ( worn != NULL )
		act( "You are wearing $p; REMOVE it first.", ch, worn, NULL, TO_CHAR );
	    else
		send_to_char( "You do not have that item.\n\r", ch );
	    return;
	}

	if ( !can_drop_obj( ch, obj ) )
	{
	    act( "You can't let go of $p (it is bound or cursed; REMOVE CURSE lifts a curse).",
		ch, obj, NULL, TO_CHAR );
	    return;
	}

	obj_from_char( obj );
	obj_to_room( obj, ch->in_room );

	act( "$n drops $p.", ch, obj, NULL, TO_ROOM );
	act( "You drop $p.", ch, obj, NULL, TO_CHAR );
	if ( dloot_quality( obj ) >= 0 )
	    feature_hint( ch, FEAT_SALVAGE, false );

	/* A festival firework goes up (holiday.c). */
	if ( holiday_dropped( ch, obj ) )
	    return;

	/* Get rid of sub issue stuff *HAIKU*/
	if ( obj->pIndexData != NULL
	&&   (obj->pIndexData->vnum >= 3700)
	&&   (obj->pIndexData->vnum <= 3713) )
	{
	    act( "$p burst into flames as it hits the ground.",
		ch, obj, NULL, TO_ROOM);
	    act( "$p burst into flames as it hits the ground.",
		ch, obj, NULL, TO_CHAR);
	    extract_obj( obj );
	}

    }
    else
    {
	/* 'drop all' or 'drop all.obj' */
	found = false;
	for ( obj = ch->carrying; obj != NULL; obj = obj_next )
	{
	    obj_next = obj->next_content;

	    if ( ( arg[3] == '\0' || is_name( &arg[4], obj->name ) )
	    &&   can_see_obj( ch, obj )
	    &&   obj->wear_loc == WEAR_NONE
	    &&   can_drop_obj( ch, obj ) )
	    {
		found = true;
        /* Limit drop-all to 20 items per command to prevent lag spikes */
                if (count >= 20)
                    continue;
                count++;
		obj_from_char( obj );
		obj_to_room( obj, ch->in_room );
		act( "$n drops $p.", ch, obj, NULL, TO_ROOM );
		act( "You drop $p.", ch, obj, NULL, TO_CHAR );

		/* Get rid of sub issue stuff *HAIKU*/
		if ( obj->pIndexData != NULL
		&&   (obj->pIndexData->vnum >= 3700)
		&&   (obj->pIndexData->vnum <= 3713) )
		{
		    act( "$p burst into flames as it hits the ground.",
			ch, obj, NULL, TO_ROOM);
		    act( "$p burst into flames as it hits the ground.",
			ch, obj, NULL, TO_CHAR);
		    extract_obj( obj );
                }

            }
        }

        if ( !found )
	{
	    if ( arg[3] == '\0' )
		act( "You are not carrying anything.",
		    ch, NULL, arg, TO_CHAR );
	    else
		act( "You are not carrying any $T.",
		    ch, NULL, &arg[4], TO_CHAR );
	}
    }

    return;
}

void do_give( CHAR_DATA *ch, char *argument )
{
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA  *obj;
    int type;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' || arg2[0] == '\0' ) {
	send_to_char( "Give what to whom?\n\r", ch );
	return;
    }

    if(is_number(arg1)) {
	int amount;

	if(!parse_positive_int(arg1, &amount)) {
	    send_to_char("Give a negative amount?"
		" Put that bottle down.\n\r",ch);
	    return;
	}

	if(!str_cmp(arg2,"coins") || !str_cmp(arg2,"coin")) {
            send_to_char("With the new monetary system, you need to "
                 "specify which type of coin.\n"
                 "Options are: copper, silver, gold or platinum\n\r",ch);
            return;
	}

	     if(!str_cmp(arg2,"platinum"))	type = TYPE_PLATINUM;
	else if(!str_cmp(arg2,"gold"))		type = TYPE_GOLD;
	else if(!str_cmp(arg2,"silver"))	type = TYPE_SILVER;
	else if(!str_cmp(arg2,"copper"))	type = TYPE_COPPER;
	else {
            send_to_char("With the new monetary system, you need to "
                 "specify which type of coin.\n"
                 "Options are: copper, silver, gold or platinum\n\r",ch);
            return;
 	}

	argument = one_argument( argument, arg2 );
	if(arg2[0] == '\0') {
	    send_to_char( "Give what to whom?\n\r", ch );
	    return;
	}

	if(!(victim = get_char_room(ch,arg2))) {
	    send_to_char( "They aren't here.\n\r", ch );
	    return;
	}

	/* Nothing changes hands while either side's death is unsettled. */
	if ( corpse_registry_refuses_trade( ch, victim ) )
	    return;

        if (query_carry_coins(victim,amount) > can_carry_w(victim))
        {   act("$N wouldn't survive this extra weight.",ch,NULL,victim,TO_CHAR);
            return;
        }

        if (!can_adjust_coin_balance(victim, amount, type))
        {
            act("$N cannot safely carry any more of those coins.",
                ch, NULL, victim, TO_CHAR);
            return;
        }

	switch(type) {
	case TYPE_PLATINUM:
	    if(ch->new_platinum < amount) {
		send_to_char("You don't have enough platinum.\n\r",ch);
		return;
	    } else {
		adjust_coin_balance(ch, -amount, TYPE_PLATINUM);
		adjust_coin_balance(victim, amount, TYPE_PLATINUM);
                snprintf(buf, sizeof(buf),"$n gives you %d platinum.",amount);
                act(buf,ch,NULL,victim,TO_VICT);
                act("$n gives $N some platinum.",
                        ch,NULL,victim,TO_NOTVICT);
                snprintf(buf, sizeof(buf),"You give $N %d platinum.",amount);
                act(buf,ch,NULL,victim,TO_CHAR);

                if(amount >= 5000) {
                    snprintf(buf, sizeof(buf),"%s gave %s %d platinum",
                        ch->name,victim->name,amount);
                    wizinfo(buf, LEVEL_IMMORTAL);
                }
	    } break;
	case TYPE_GOLD:
	    if(ch->new_gold < amount) {
		send_to_char("You don't have enough gold.\n\r",ch);
		return;
	    } else if ( hyrule_paid_to_talk( ch, victim, amount ) ) {
		/* "Pay me and I'll talk": a rupee is a gold coin (hyrule.c). */
		return;
	    } else {
		adjust_coin_balance(ch, -amount, TYPE_GOLD);
		adjust_coin_balance(victim, amount, TYPE_GOLD);
                snprintf(buf, sizeof(buf),"$n gives you %d gold.",amount);
                act(buf,ch,NULL,victim,TO_VICT);
                act("$n gives $N some gold.",
                        ch,NULL,victim,TO_NOTVICT);
                snprintf(buf, sizeof(buf),"You give $N %d gold.",amount);
                act(buf,ch,NULL,victim,TO_CHAR);

                if(amount >= 25000) {
                    snprintf(buf, sizeof(buf),"%s gave %s %d gold",
                        ch->name,victim->name,amount);
                    wizinfo(buf, LEVEL_IMMORTAL);
                }
	    } break;
	case TYPE_SILVER:
	    if(ch->new_silver < amount) {
		send_to_char("You don't have enough silver.\n\r",ch);
		return;
	    } else {
		adjust_coin_balance(ch, -amount, TYPE_SILVER);
		adjust_coin_balance(victim, amount, TYPE_SILVER);
                snprintf(buf, sizeof(buf),"$n gives you %d silver.",amount);
                act(buf,ch,NULL,victim,TO_VICT);
                act("$n gives $N some silver.",
                        ch,NULL,victim,TO_NOTVICT);
                snprintf(buf, sizeof(buf),"You give $N %d silver.",amount);
                act(buf,ch,NULL,victim,TO_CHAR);
            } break;
        case TYPE_COPPER:
	    if(ch->new_copper < amount) {
		send_to_char("You don't have enough copper.\n\r",ch);
		return;
	    } else {
		adjust_coin_balance(ch, -amount, TYPE_COPPER);
		adjust_coin_balance(victim, amount, TYPE_COPPER);
                snprintf(buf, sizeof(buf),"$n gives you %d copper.",amount);
                act(buf,ch,NULL,victim,TO_VICT);
                act("$n gives $N some copper.",
                        ch,NULL,victim,TO_NOTVICT);
                snprintf(buf, sizeof(buf),"You give $N %d copper.",amount);
                act(buf,ch,NULL,victim,TO_CHAR);
            } break;
        }
	return;
    }

    if ( ( obj = get_obj_carry( ch, arg1 ) ) == NULL )
    {
	send_to_char( "You do not have that item.\n\r", ch );
	return;
    }

    if ( obj->wear_loc != WEAR_NONE )
    {
	send_to_char( "You must remove it first.\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg2 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    /* Nothing changes hands while either side's death is unsettled. */
    if ( corpse_registry_refuses_trade( ch, victim ) )
	return;

    if ( !can_drop_obj( ch, obj ) )
    {
	act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	return;
    }

    if ( victim->carry_number + get_obj_number( obj ) > can_carry_n( victim ) )
    {
	act( "$N has $S hands full.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( query_carry_weight(victim) + get_obj_weight( obj ) > can_carry_w( victim ) )
    {
	act( "$N can't carry that much weight.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( !can_see_obj( victim, obj ) )
    {
	act( "$N can't see it.", ch, NULL, victim, TO_CHAR );
	return;
    }

    obj_from_char( obj );
    /* Given by whom, for the recipient's got row (log/play.tsv); never
       a wizinvis giver's name. */
    playlog_from( IS_NPC(ch) ? ch->short_descr
                  : IS_SET(ch->act, PLR_WIZINVIS) ? "someone" : ch->name );
    obj_to_char( obj, victim );
    watch_log( ch, "gave %s (vnum %d) to %s", obj->short_descr,
        obj->pIndexData->vnum, IS_NPC(victim) ? victim->short_descr : victim->name );
    watch_log( victim, "received %s (vnum %d) from %s", obj->short_descr,
        obj->pIndexData->vnum, IS_NPC(ch) ? ch->short_descr : ch->name );
    act( "$n gives $p to $N.", ch, obj, victim, TO_NOTVICT );
    act( "$n gives you $p.",   ch, obj, victim, TO_VICT    );
    act( "You give $p to $N.", ch, obj, victim, TO_CHAR    );
    /* A red rose blesses giver and taker and is spent (holiday.c). */
    holiday_given( ch, victim, obj );
    return;
}
/*
 * First bank of TOC code
 * Written by Gravestone.
 * Adapted by Ungrim to work with monetary system.
 */
static long coin_copper_value(int type)
{
    switch (type)
    {
        case TYPE_COPPER:    return 1;
        case TYPE_SILVER:    return COPPER_PER_SILVER;
        case TYPE_GOLD:      return COPPER_PER_GOLD;
        case TYPE_PLATINUM:  return COPPER_PER_PLATINUM;
        default:             return 0;
    }
}

static bool add_coin_copper_value(long amount, long multiplier, long *total)
{
    if (amount < 0 || multiplier <= 0 || total == NULL || *total < 0)
        return false;

    if (amount > (LONG_MAX - *total) / multiplier)
        return false;

    *total += amount * multiplier;
    return true;
}

static void copper_to_breakdown(long total_copper, long *platinum, long *gold,
    long *silver, long *copper)
{
    if (total_copper < 0)
        total_copper = 0;

    if (platinum != NULL)
    {
        *platinum = total_copper / COPPER_PER_PLATINUM;
        total_copper %= COPPER_PER_PLATINUM;
    }

    if (gold != NULL)
    {
        *gold = total_copper / COPPER_PER_GOLD;
        total_copper %= COPPER_PER_GOLD;
    }

    if (silver != NULL)
        *silver = total_copper / COPPER_PER_SILVER;

    if (copper != NULL)
        *copper = total_copper % COPPER_PER_SILVER;
}

static bool coins_to_copper_checked(const CHAR_DATA *ch, long *total)
{
    long value = 0;

    if (ch == NULL || total == NULL)
        return false;

    if (!add_coin_copper_value(ch->new_copper, 1, &value)
        || !add_coin_copper_value(ch->new_silver, COPPER_PER_SILVER, &value)
        || !add_coin_copper_value(ch->new_gold, COPPER_PER_GOLD, &value)
        || !add_coin_copper_value(ch->new_platinum, COPPER_PER_PLATINUM,
                                  &value))
        return false;

    *total = value;
    return true;
}

long coins_to_copper(const CHAR_DATA *ch)
{
    long total;

    return coins_to_copper_checked(ch, &total) ? total : 0;
}

static void normalize_coins(CHAR_DATA *ch, long total_copper)
{
    if (ch == NULL)
        return;

    copper_to_breakdown(total_copper, &ch->new_platinum, &ch->new_gold,
        &ch->new_silver, &ch->new_copper);
}

void sanitize_carried_money(CHAR_DATA *ch)
{
    long total;

    if (ch == NULL)
        return;

    if (ch->new_platinum < 0)
        ch->new_platinum = 0;
    if (ch->new_gold < 0)
        ch->new_gold = 0;
    if (ch->new_silver < 0)
        ch->new_silver = 0;
    if (ch->new_copper < 0)
        ch->new_copper = 0;

    if (!coins_to_copper_checked(ch, &total))
        normalize_coins(ch, LONG_MAX);
}

static long coin_balance(const CHAR_DATA *ch, int coin_type)
{
    if (ch == NULL)
        return -1;

    switch (coin_type)
    {
        case TYPE_COPPER:   return ch->new_copper;
        case TYPE_SILVER:   return ch->new_silver;
        case TYPE_GOLD:     return ch->new_gold;
        case TYPE_PLATINUM: return ch->new_platinum;
    }

    return -1;
}

bool can_adjust_coin_balance(const CHAR_DATA *ch, long amount, int coin_type)
{
    long balance = coin_balance(ch, coin_type);
    long multiplier;
    long total;

    if (balance < 0 || amount == LONG_MIN)
        return false;
    if (amount > 0)
    {
        multiplier = coin_copper_value(coin_type);
        if (multiplier <= 0 || balance > LONG_MAX - amount
        ||  amount > LONG_MAX / multiplier
        ||  !coins_to_copper_checked(ch, &total))
            return false;
        return amount * multiplier <= LONG_MAX - total;
    }
    if (amount < 0)
        return balance >= -amount;
    return coin_copper_value(coin_type) > 0;
}

bool adjust_coin_balance(CHAR_DATA *ch, long amount, int coin_type)
{
    long *balance;

    if (!can_adjust_coin_balance(ch, amount, coin_type))
        return false;

    switch (coin_type)
    {
        case TYPE_COPPER:   balance = &ch->new_copper; break;
        case TYPE_SILVER:   balance = &ch->new_silver; break;
        case TYPE_GOLD:     balance = &ch->new_gold; break;
        case TYPE_PLATINUM: balance = &ch->new_platinum; break;
        default:            return false;
    }

    *balance += amount;
    if (amount != 0)
    {
        /* One pile: picking coins up, looting, splitting, giving. Only
           gain_copper was watched, and nothing players do much goes
           through it -- three weeks of watched play logged no coin at all
           (2026-10-08), which is the exploit this log is for. */
        watch_log(ch, "coin %+ld %s", amount,
                  coin_type == TYPE_PLATINUM ? "platinum" :
                  coin_type == TYPE_GOLD     ? "gold" :
                  coin_type == TYPE_SILVER   ? "silver" : "copper");
        playlog_coin(ch, amount, coin_copper_value(coin_type), true);
        achievement_check_economy(ch, true);
    }
    return true;
}

/*
 * Paying out of the whole purse.
 *
 * A price is quoted in copper, and the obvious way to charge it was
 * can_adjust_coin_balance(ch, -cost, TYPE_COPPER). That reads one field:
 * ch->new_copper. So a character carrying two and a half million platinum
 * was told they could not afford a twenty-two silver loaf, because they
 * had a hundred and seventy-five loose coppers on them and the baker
 * would not break anything larger. Nobody could buy anything they did not
 * happen to be carrying exact change for.
 *
 * add_money() has always done this correctly, and could not be used here
 * because it is denominated in gold and cannot express a price of twenty-
 * two silver.
 */
bool has_enough_copper( const CHAR_DATA *ch, long copper )
{
    long total;

    if ( copper <= 0 )
        return true;

    return coins_to_copper_checked( ch, &total ) && total >= copper;
}

bool spend_copper( CHAR_DATA *ch, long copper )
{
    long total;

    if ( copper < 0 )
        return false;
    if ( copper == 0 )
        return true;
    if ( !coins_to_copper_checked( ch, &total ) || total < copper )
        return false;

    normalize_coins( ch, total - copper );
    watch_log( ch, "copper -%ld", copper );
    playlog_coin( ch, -copper, 1, false );
    achievement_check_economy( ch, true );
    return true;
}

bool gain_copper( CHAR_DATA *ch, long copper )
{
    /* Coin appearing from nowhere is the oldest exploit there is. */
    if ( copper != 0 )
        watch_log( ch, "copper %+ld", copper );

    long total;

    if ( copper < 0 )
        return false;
    if ( copper == 0 )
        return true;
    if ( !coins_to_copper_checked( ch, &total )
    ||   copper > LONG_MAX - total )
        return false;

    normalize_coins( ch, total + copper );
    playlog_coin( ch, copper, 1, false );
    achievement_check_economy( ch, true );
    return true;
}

/*
 * What a payment weighs once it is broken into the largest coins that
 * will carry it: thirteen gold pieces, not a hundred and thirty thousand
 * coppers. query_carry_coins() counts coins, so handing it a price in
 * copper priced the weight of the smallest possible change.
 */
int query_carry_copper( CHAR_DATA *ch, long copper )
{
    long platinum, gold, silver, coppers;

    if ( copper < 0 )
        return INT_MAX;

    copper_to_breakdown( copper, &platinum, &gold, &silver, &coppers );
    return query_carry_coins( ch, platinum + gold + silver + coppers );
}

bool has_enough_gold( const CHAR_DATA *ch, long gold_cost )
{
    long total_copper;
    long required_copper;

    if (ch == NULL)
        return false;

    if (gold_cost <= 0)
        return true;

    if (gold_cost > LONG_MAX / COPPER_PER_GOLD)
        return false;

    if (!coins_to_copper_checked(ch, &total_copper))
        return false;
    required_copper = gold_cost * COPPER_PER_GOLD;

    return total_copper >= required_copper;
}

static bool coin_amount_to_copper(long amount, int coin_type, long *copper)
{
    long multiplier = coin_copper_value(coin_type);

    if (amount <= 0 || multiplier <= 0)
        return false;

    if (amount > LONG_MAX / multiplier)
        return false;

    *copper = amount * multiplier;
    return true;
}

static bool can_carry_copper(CHAR_DATA *ch, long copper_amount)
{
    long total_copper;
    long platinum, gold, silver, copper;
    long total_coins;
    long total_weight;

    if (ch == NULL || copper_amount < 0)
        return false;

    if (!coins_to_copper_checked(ch, &total_copper)
        || total_copper > LONG_MAX - copper_amount)
        return false;
    total_copper += copper_amount;

    copper_to_breakdown(total_copper, &platinum, &gold, &silver, &copper);
    total_coins = platinum + gold + silver + copper;
    total_weight = ch->carry_weight + (total_coins / 5000);

    return total_weight <= can_carry_w(ch);
}

static bool parse_coin_amount(char *argument, long *amount, int *coin_type)
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char arg3[MAX_INPUT_LENGTH];
    char *endptr;
    long parsed_amount;
    int parsed_type;

    argument = one_argument(argument, arg1);
    argument = one_argument(argument, arg2);
    one_argument(argument, arg3);

    if (arg1[0] == '\0' || arg3[0] != '\0')
        return false;

    errno = 0;
    parsed_amount = strtol(arg1, &endptr, 10);
    if (errno == ERANGE || *endptr != '\0' || parsed_amount <= 0)
        return false;

    parsed_type = TYPE_PLATINUM;
    if (arg2[0] != '\0')
    {
        if (!str_prefix(arg2, "platinum"))
            parsed_type = TYPE_PLATINUM;
        else if (!str_prefix(arg2, "gold"))
            parsed_type = TYPE_GOLD;
        else if (!str_prefix(arg2, "silver"))
            parsed_type = TYPE_SILVER;
        else if (!str_prefix(arg2, "copper"))
            parsed_type = TYPE_COPPER;
        else
            return false;
    }

    *amount = parsed_amount;
    *coin_type = parsed_type;
    return true;
}

/*
 * A price, short enough to sit in a column.
 *
 * format_coins below writes all four denominations because a purse has all
 * four. A shop line wants "1 gold", not "0 platinum, 1 gold, 0 silver,
 * 0 copper" forty times over.
 */
void format_price(long copper_amount, char *buf, size_t buf_size)
{
    /* Each denomination in a piece of its own and the whole in a buffer
       that holds all four at any value (four of "%ld" and two bytes is
       under 96), so no piece is ever cut short in the middle of a number;
       only then copied to the caller's (format-truncation review,
       2026-11-12: a price cut at the caller's size could read 12p 3). */
    long platinum, gold, silver, copper;
    long amounts[4];
    static const char marks[4] = { 'p', 'g', 's', 'c' };
    char text[96], piece[24];
    int i;

    if (buf == NULL || buf_size == 0)
        return;
    copper_to_breakdown(copper_amount, &platinum, &gold, &silver, &copper);
    amounts[0] = platinum;
    amounts[1] = gold;
    amounts[2] = silver;
    amounts[3] = copper;
    text[0] = '\0';
    for (i = 0; i < 4; i++)
        if (amounts[i] > 0)
        {
            snprintf(piece, sizeof(piece), "%s%ld%c", text[0] != '\0' ? " " : "",
                     amounts[i], marks[i]);
            toc_strlcat(text, piece, sizeof(text));
        }
    toc_strlcpy(buf, text[0] != '\0' ? text : "free", buf_size);
}


void format_coins(long copper_amount, char *buf, size_t buf_size)
{
    long platinum, gold, silver, copper;

    copper_to_breakdown(copper_amount, &platinum, &gold, &silver, &copper);
    snprintf(buf, buf_size, "%ld platinum, %ld gold, %ld silver, %ld copper",
        platinum, gold, silver, copper);
}

void do_deposit( CHAR_DATA *ch, char *argument )
{
    char coins_buf[MAX_STRING_LENGTH];
    long amount;
    long amount_copper;
    long carried_copper;
    int coin_type;

    if ( IS_NPC(ch) )
        return;
    feature_used( ch, FEAT_BANK );
    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if (!parse_coin_amount(argument, &amount, &coin_type))
    {
        send_to_char("Syntax is: deposit <amount> [platinum|gold|silver|copper].\n\r", ch);
        return;
    }

    if (!coin_amount_to_copper(amount, coin_type, &amount_copper))
    {
        send_to_char("That amount is too large to handle.\n\r", ch);
        return;
    }

    if(ch->in_room == NULL
    || !IS_SET(ch->in_room->room_flags2, ROOM2_BANK)) {
        send_to_char( "You're not in the bank!\n\r", ch );
        return;
    }

    if (!coins_to_copper_checked(ch, &carried_copper)) {
        send_to_char("Your carried money cannot be safely counted. Contact an immortal.\n\r", ch);
        return;
    }

    if (carried_copper < amount_copper) {
        send_to_char( "You don't have that much money.\n\r", ch );
        return;
    }

    if (ch->pcdata->bank < 0
    ||  amount_copper > LONG_MAX - ch->pcdata->bank) {
        send_to_char("Your account cannot hold that deposit.\n\r", ch);
        return;
    }

    normalize_coins(ch, carried_copper - amount_copper);
    ch->pcdata->bank += amount_copper;

    format_coins(amount_copper, coins_buf, sizeof(coins_buf));
    send_to_char("You deposit your coins into the bank.\n\r", ch);
    send_to_char("Deposited: ", ch);
    send_to_char(coins_buf, ch);
    send_to_char(".\n\r", ch);

    format_coins(ch->pcdata->bank, coins_buf, sizeof(coins_buf));
    send_to_char("New balance: ", ch);
    send_to_char(coins_buf, ch);
    send_to_char(".\n\r", ch);
    achievement_record_event(ch, ACHIEVEMENT_EVENT_BANK_DEPOSIT, true);
    achievement_check_economy(ch, true);
    save_char_obj(ch);
}

void do_withdraw( CHAR_DATA *ch, char *argument )
{
    char coins_buf[MAX_STRING_LENGTH];
    long amount;
    long amount_copper;
    long carried_copper;
    int coin_type;

    if ( IS_NPC(ch) )
        return;
    feature_used( ch, FEAT_BANK );
    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if (!parse_coin_amount(argument, &amount, &coin_type))
    {
        send_to_char("Syntax is: withdraw <amount> [platinum|gold|silver|copper].\n\r", ch);
        return;
    }

    if (!coin_amount_to_copper(amount, coin_type, &amount_copper))
    {
        send_to_char("That amount is too large to handle.\n\r", ch);
        return;
    }

    if(ch->in_room == NULL
    || !IS_SET(ch->in_room->room_flags2, ROOM2_BANK)) {
        send_to_char("You're not in the bank!\n\r",ch);
        return;
    }

    if(ch->pcdata->bank < amount_copper) {
        send_to_char ( "You don't have that much in the bank.\n\r", ch);
        return;
    }

    if (!coins_to_copper_checked(ch, &carried_copper)
    ||  carried_copper > LONG_MAX - amount_copper)
    {
        send_to_char("You cannot safely carry that much money.\n\r", ch);
        return;
    }

    if (!can_carry_copper(ch, amount_copper))
    {
        send_to_char("You can't carry that many coins.\n\r",ch);
        return;
    }

    ch->pcdata->bank -= amount_copper;
    normalize_coins(ch, carried_copper + amount_copper);

    format_coins(amount_copper, coins_buf, sizeof(coins_buf));
    send_to_char("You withdraw ", ch);
    send_to_char(coins_buf, ch);
    send_to_char(" from your account.\n\r", ch);

    format_coins(ch->pcdata->bank, coins_buf, sizeof(coins_buf));
    send_to_char("New balance: ", ch);
    send_to_char(coins_buf, ch);
    send_to_char(".\n\r", ch);
    if (ch->pcdata->bank == 0)
        achievement_record_event(ch, ACHIEVEMENT_EVENT_BANK_EMPTIED, true);
    achievement_check_economy(ch, true);
    save_char_obj(ch);
}

void do_convert(CHAR_DATA *ch, char *argument)
{
    long total_copper;

    UNUSED_PARAM(argument);

    if(ch->in_room == NULL
    || !IS_SET(ch->in_room->room_flags2, ROOM2_BANK)) {
        send_to_char("You're not in the bank!\n\r",ch);
        return;
    }

    if (!coins_to_copper_checked(ch, &total_copper))
    {
        send_to_char("Your carried money cannot be safely converted. Contact an immortal.\n\r", ch);
        return;
    }

    normalize_coins(ch, total_copper);
    send_to_char("Your money has been converted into platinum as much as possible.\n\r",ch);
    save_char_obj(ch);
    return;
}

void do_balance( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    char coins_buf[MAX_STRING_LENGTH];

    if(IS_NPC(ch))
        return;

    feature_used( ch, FEAT_BANK );

    if(ch->in_room == NULL
    || !IS_SET(ch->in_room->room_flags2, ROOM2_BANK)) {
        send_to_char("You need to be in the bank!\n\r",ch);
        return;
    }

    format_coins(ch->pcdata->bank, coins_buf, sizeof(coins_buf));
    send_to_char("Your current balance is ", ch);
    send_to_char(coins_buf, ch);
    send_to_char(".\n\r", ch);
    /* bank_interest() in update.c pays balance / 400 a day. */
    send_to_char("Interest pays 0.25% per real day on balances of at least 1 platinum, with up to 7 days of catch-up.\n\r", ch);
    achievement_check_economy(ch, true);
    return;
}

/*
 * End of TOC Bank Code
 * By Gravestone.
 */


void do_fill( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    OBJ_DATA *fountain;
    bool found;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Fill what?\n\r", ch );
	return;
    }

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	send_to_char( "You do not have that item.\n\r", ch );
	return;
    }

    found = false;
    for ( fountain = ch->in_room->contents; fountain != NULL;
	fountain = fountain->next_content )
    {
	if ( fountain->item_type == ITEM_FOUNTAIN )
	{
	    found = true;
	    break;
	}
    }

    if ( !found )
    {
	send_to_char( "There is no fountain here!\n\r", ch );
	return;
    }

    if ( obj->item_type != ITEM_DRINK_CON )
    {
	send_to_char( "You can't fill that.\n\r", ch );
	return;
    }

    if ( obj->value[1] != 0 && obj->value[2] != 0 )
    {
	send_to_char( "There is already another liquid in it.\n\r", ch );
	return;
    }

    if ( obj->value[1] >= obj->value[0] )
    {
	send_to_char( "Your container is full.\n\r", ch );
	return;
    }

    act( "You fill $p.", ch, obj, NULL, TO_CHAR );
    obj->value[2] = 0;
    obj->value[1] = obj->value[0];
    return;
}


void do_drink( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int amount;
    int liquid;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	for ( obj = ch->in_room->contents; obj; obj = obj->next_content )
	{
	    if ( obj->item_type == ITEM_FOUNTAIN )
		break;
	}

	if ( obj == NULL )
	{
	    /* Where water is: a new character with no drink to hand typed
	       DRINK, met this, and looked for seven minutes (Ravagger,
	       2026-11-19). */
	    send_to_char( "Drink what?  There is no fountain here.  " DRINK_WHERE "\n\r", ch );
	    return;
	}
    }
    else
    {
	if ( ( obj = get_obj_here( ch, arg ) ) == NULL )
	{
	    send_to_char( "You can't find it.\n\r", ch );
	    return;
	}
    }

    if ( !IS_NPC(ch) && ch->pcdata->condition[COND_DRUNK] > 10 )
    {
	send_to_char( "You fail to reach your mouth.  *Hic*\n\r", ch );
	return;
    }


    if (IS_NPC(ch))
    {
       act("$n drinks from $p.",ch,obj,NULL,TO_ROOM);
       return;
    }


    switch ( obj->item_type )
    {
    default:
	/* A crafted tea is a potion: "drink tea" was refused in words that
	   did not say what would work (players' logs, 2026-11-16). */
	if ( obj->item_type == ITEM_POTION )
	    act( "$p is a potion: QUAFF it.", ch, obj, NULL, TO_CHAR );
	else if ( obj->item_type == ITEM_FOOD || obj->item_type == ITEM_PILL )
	    act( "$p is eaten, not drunk: EAT it.", ch, obj, NULL, TO_CHAR );
	else
	    send_to_char( "You can't drink from that.\n\r", ch );
	break;

    case ITEM_FOUNTAIN:
	/* One drink fills you; it said "no longer thirsty" at every sip, so a
	   player drank six times to be sure (Ravagger, 2026-11-19). */
	act( "$n drinks from $p.", ch, obj, NULL, TO_ROOM );
	if ( ch->pcdata->condition[COND_THIRST] >= 40 )
	    act( "You take a sip from $p, but your thirst is already quenched.",
		 ch, obj, NULL, TO_CHAR );
	else
	    act( "You drink your fill from $p.  You are no longer thirsty.",
		 ch, obj, NULL, TO_CHAR );
	ch->pcdata->condition[COND_THIRST] = 48;
	break;

    case ITEM_DRINK_CON:
	if ( obj->value[1] <= 0 )
	{
	    send_to_char( "It is already empty.\n\r", ch );
	    return;
	}

	if ( ( liquid = obj->value[2] ) < 0 || liquid >= LIQ_MAX )
	{
	    bug( "Do_drink: bad liquid number %d.", liquid );
	    liquid = obj->value[2] = 0;
	}

	act( "$n drinks $T from $p.",
	    ch, obj, liq_table[liquid].liq_name, TO_ROOM );
	act( "You drink $T from $p.",
	    ch, obj, liq_table[liquid].liq_name, TO_CHAR );

	amount = number_range(3, 10);
	amount = UMIN(amount, obj->value[1]);

	gain_condition( ch, COND_DRUNK,
	    amount * liq_table[liquid].liq_affect[COND_DRUNK  ] );

	gain_condition( ch, COND_THIRST,
	    amount * liq_table[liquid].liq_affect[COND_THIRST ] );

	if ( !IS_NPC(ch) && ch->pcdata->condition[COND_DRUNK]  > 10 )
	    send_to_char( "You feel drunk.\n\r", ch );

        if ( !IS_NPC(ch) && ch->pcdata->condition[COND_DRUNK]  > 25 )
        {
            send_to_char("Suddenly you feel dizzy, a nice rest would clear your head.\n\r",ch);
            ch->position = POS_RESTING;
            act("$n slumps against the wall.",ch,NULL,NULL,TO_ROOM);
        }

        if (ch->pcdata->condition[COND_DRUNK] > 30)
        ch->pcdata->condition[COND_DRUNK] = 30;

	if ( !IS_NPC(ch) && ch->pcdata->condition[COND_THIRST] > 40 )
	    send_to_char( "You do not feel thirsty.\n\r", ch );

	if ( obj->value[3] != 0 )
	{
	    /* It was poisoned ! */
	    AFFECT_DATA af;

	    act( "$n chokes and gags.", ch, NULL, NULL, TO_ROOM );
	    send_to_char( "You choke and gag.\n\r", ch );
	    af.type      = gsn_poison;
	    af.level     = (int16_t)number_fuzzy(amount);
            af.duration  = (int16_t)(3 * amount);
	    af.location  = APPLY_NONE;
	    af.modifier  = 0;
	    af.bitvector = AFF_POISON;
	    af.bitvector2 = 0;
	    affect_join( ch, &af );
	}

	/* An endless vessel refills as fast as it is drunk. */
	if ( obj->value[VAL_ENDLESS_SLOT] != VAL_ENDLESS )
	    obj->value[1] -= amount;
	break;
    }

    return;
}


void do_eat( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    bool save_reward = false;
    int eaten_vnum;

    object_phrase( argument, arg, sizeof(arg) );
    if ( arg[0] == '\0' )
    {
	send_to_char( "Eat what?\n\r", ch );
	return;
    }

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	send_to_char( "You do not have that item.\n\r", ch );
	return;
    }

    /* Staff can eat anything, which is how an item is destroyed on the
       spot. Staff by level (is_staff): a mortal given trust eats what
       anybody may (owner, 2026-11-12). */
    if ( !is_staff( ch ) )
    {
	if ( obj->item_type != ITEM_FOOD && obj->item_type != ITEM_PILL &&
		obj->item_type != ITEM_CAKE )
	{
	    send_to_char( "That's not edible.\n\r", ch );
	    return;
	}

	/* Heroes never fill (gain_condition), so they are never too
	   full: a pill or a training cake is not a meal. */
	if ( !IS_NPC(ch) && ch->level < LEVEL_HERO
	&&   ch->pcdata->condition[COND_FULL] > 40
	&&   !holiday_snack( obj )
	/* A smoke pellet is crushed, not eaten (abilities_trick.c). */
	&&   !( obj->pIndexData != NULL
	     && obj->pIndexData->vnum == OBJ_VNUM_SMOKE_PELLETS ) )
	{
	    send_to_char( "You are too full to eat more.\n\r", ch );
	    return;
	}
    }

    /* A smoke pellet (any pill of a hostile room spell) from a Divine
       Refuge: refused and kept (abilities_hero.c). */
    if ( obj->item_type == ITEM_PILL && hero_item_spell_refuses( ch, obj ) )
	return;

    if ( obj->item_type == ITEM_CAKE )
    {
	if ( IS_NPC(ch) )
	{
	    send_to_char( "Only players can benefit from training food.\n\r", ch );
	    return;
	}

	if ( ch->train >= SHRT_MAX )
	{
	    send_to_char( "You cannot hold any more training sessions.\n\r", ch );
	    return;
	}
    }

    act( "$n eats $p.",  ch, obj, NULL, TO_ROOM );
    act( "You eat $p.", ch, obj, NULL, TO_CHAR );
    eaten_vnum = obj->pIndexData != NULL ? obj->pIndexData->vnum : 0;

    switch ( obj->item_type )
    {

    case ITEM_FOOD:
	if ( !IS_NPC(ch) )
	{
	    int condition;

	    condition = ch->pcdata->condition[COND_FULL];
	    gain_condition( ch, COND_FULL, obj->value[0] );
	    if ( condition == 0 && ch->pcdata->condition[COND_FULL] > 0 )
		send_to_char( "You are no longer hungry.\n\r", ch );
	    else if ( ch->pcdata->condition[COND_FULL] > 40 )
		send_to_char( "You are full.\n\r", ch );
	}

	if ( obj->value[3] != 0 )
	{
	    /* It was poisoned! */
	    AFFECT_DATA af;

	    act( "$n chokes and gags.", ch, 0, 0, TO_ROOM );
	    send_to_char( "You choke and gag.\n\r", ch );

	    af.type      = gsn_poison;
	    af.level     = (int16_t)number_fuzzy(obj->value[0]);
            af.duration  = (int16_t)(2 * obj->value[0]);
	    af.location  = APPLY_NONE;
	    af.modifier  = 0;
	    af.bitvector = AFF_POISON;
	    af.bitvector2 = 0;
	    affect_join( ch, &af );
	}
	break;

    case ITEM_PILL:
	{
	    int sn1    = obj->value[1];
	    int sn2    = obj->value[2];
	    int sn3    = obj->value[3];
	    int plevel = obj->value[0];
	    extract_obj( obj );
	    obj = NULL;
	    obj_cast_spell( sn1, plevel, ch, ch, NULL );
	    if ( ch->in_room == NULL ) return;
	    obj_cast_spell( sn2, plevel, ch, ch, NULL );
	    if ( ch->in_room == NULL ) return;
	    obj_cast_spell( sn3, plevel, ch, ch, NULL );
	    holiday_eaten( ch, eaten_vnum );
	}
	return;

    case ITEM_CAKE:
	send_to_char("Your stomach is filled with a warm feeling.\n\r",ch);
	send_to_char("You are awarded 1 train.\n\r",ch);
	ch->train = (sh_int)(ch->train + 1);
	save_reward = true;
	/* Seasoned Appetite, and A Slice of Progress for Valhalla's cake. */
	if ( !is_staff( ch ) )
	{
	    achievement_count( ch, ACH_CTR_TRAINING_FOODS, 1 );
	    if ( obj->pIndexData != NULL && obj->pIndexData->vnum == 9955 )
		achievement_record_event( ch, ACHIEVEMENT_EVENT_WEDDING_CAKE, true );
	}
	break;
    }

    /* An endless meal feeds without being consumed. */
    if ( !( obj->item_type == ITEM_FOOD
         && obj->value[VAL_ENDLESS_SLOT] == VAL_ENDLESS ) )
	extract_obj( obj );
    holiday_eaten( ch, eaten_vnum );
    if ( save_reward )
	save_char_obj( ch );
    return;
}


/*
 * Remove an object.
 */
bool remove_obj( CHAR_DATA *ch, int iWear, bool fReplace )
{
    OBJ_DATA *obj;

    if ( ( obj = get_eq_char( ch, iWear ) ) == NULL )
        return true;

    if ( !IS_IMMORTAL( ch ) )
    {
        if ( !fReplace )
            return false;

        if ( IS_SET(obj->extra_flags, ITEM_NOREMOVE) )
        {
            act( "You can't remove $p.", ch, obj, NULL, TO_CHAR );
            return false;
        }
    }

    unequip_char( ch, obj );
    act( "$n stops using $p.", ch, obj, NULL, TO_ROOM );
    act( "You stop using $p.", ch, obj, NULL, TO_CHAR );
    return true;
}

/*
 * Whether ch may put obj on: hot, over level, broken, the wrong side or
 * the wrong race. `speak` says why not; OUTFIT asks quietly
 * (wear_requirements_quiet), so the two cannot disagree -- OUTFIT once put
 * a broken vest on without the repair WEAR demands (remort review,
 * 2026-10-21).
 */
static bool wear_requirements_check( CHAR_DATA *ch, OBJ_DATA *obj, bool speak )
{
    char buf[MAX_STRING_LENGTH];
    int allowed_races;
    int wearer_race_flag;

    /* Normalize copies saved before the Silver Arrow requirement became 54. */
    if ( obj->pIndexData != NULL
    &&   obj->pIndexData->vnum == OBJ_VNUM_HYRULE_SILVER_ARROW )
        obj->level = HYRULE_SILVER_ARROW_LEVEL;

    if ( IS_OBJ_STAT(obj, ITEM_HEATED) )
    {
        if ( speak )
            act( "$p is still scorching hot -- you can't wear it yet!", ch, obj, NULL, TO_CHAR );
        return false;
    }

    if ( ch->level < obj->level )
    {
        if ( speak )
        {
            /* Named: WEAR ALL used to say only "this object", and a player
               typed it six times to learn which (Ravagger, 2026-11-19). */
            snprintf( buf, sizeof(buf), "You must be level %d to use $p.", obj->level );
            act( buf, ch, obj, NULL, TO_CHAR );
            act( "$n tries to use $p, but is too inexperienced.",
                ch, obj, NULL, TO_ROOM );
        }
        return false;
    }

    if ( IS_OBJ_STAT(obj, ITEM_DAMAGED) )
    {
        if ( speak )
            send_to_char( "This item is damaged and cannot be used again until repaired.\n\r", ch );
        return false;
    }

    if ( alignment_rejects_obj( ch, obj ) )
    {
        if ( speak )
        {
            snprintf( buf, sizeof(buf), "$p rejects you: it is for %s, and you are %s.",
                      alignment_obj_requirement( obj ), alignment_tier_name( ch->alignment ) );
            act( buf, ch, obj, NULL, TO_CHAR );
        }
        return false;
    }

    if ( !IS_SET(obj->extra_flags, ITEM_RACE_RESTRICTED) )
        return true;

    allowed_races = obj->extra_flags2
        & ( ITEM2_HUMAN_ONLY | ITEM2_ELF_ONLY | ITEM2_DWARF_ONLY
          | ITEM2_HALFLING_ONLY | ITEM2_SAURIAN_ONLY );
    wearer_race_flag = 0;
    switch ( ch->race )
    {
        case 1: wearer_race_flag = ITEM2_HUMAN_ONLY; break;
        case 2: wearer_race_flag = ITEM2_ELF_ONLY; break;
        case 3: wearer_race_flag = ITEM2_DWARF_ONLY; break;
        case 4: wearer_race_flag = ITEM2_HALFLING_ONLY; break;
        case 5: wearer_race_flag = ITEM2_SAURIAN_ONLY; break;
        default: break;
    }

    if ( allowed_races != 0
    && ( wearer_race_flag == 0
      || !IS_SET(allowed_races, wearer_race_flag) ) )
    {
        if ( speak )
        {
            snprintf( buf, sizeof(buf), "%s was not fashioned for your race.\n\r",
                      capitalize(obj->short_descr) );
            send_to_char( buf, ch );
        }
        return false;
    }

    return true;
}

static bool wear_requirements_met( CHAR_DATA *ch, OBJ_DATA *obj )
{
    return wear_requirements_check( ch, obj, true );
}

bool wear_requirements_quiet( CHAR_DATA *ch, OBJ_DATA *obj )
{
    return wear_requirements_check( ch, obj, false );
}

/*
 * Whether ch has a hand for a shield: not while wielding a two-handed
 * weapon, unless large enough to hold it in one. WEAR asks it, and so
 * does OUTFIT, which calls equip_char itself -- it put a school shield
 * beside a remort's two-handed sword that WEAR refused (review,
 * 2026-10-22). equip_char takes a shield off for a two-hander, never the
 * other way round, so every path that adds a shield must ask.
 */
bool shield_hand_free( CHAR_DATA *ch )
{
    OBJ_DATA *weapon = get_eq_char( ch, WEAR_WIELD );

    return weapon == NULL || ch->size >= SIZE_LARGE
        || !IS_WEAPON_STAT( weapon, WEAPON_TWO_HANDS );
}

/*
 * Why ch may not take obj as a second weapon, or NULL if they may. The
 * second weapon goes in the shield slot. SECONDARY says the reason, and
 * the remort's re-equip asks it in silence (wear_slot_allowed_quiet), so
 * the two agree.
 *
 * "Too powerful" reads the instance's own affects as well as the
 * prototype's, and "enchanted" means the instance carries a hit or damage
 * bonus of its own -- what ENCHANT WEAPON adds. obj->enchanted was the
 * only test before, and no enchanting spell sets it, so a dagger carrying
 * +8/+8 of its own was taken as the second weapon (audit, 2026-10-22).
 */
const char *secondary_weapon_refusal( CHAR_DATA *ch, OBJ_DATA *obj )
{
    OBJ_DATA *wield;
    AFFECT_DATA *paf;
    int pass;

    if ( get_skill( ch, gsn_dual_wield ) < 1 )
	return "You can only wield one weapon.\n\r";

    if ( ( wield = get_eq_char( ch, WEAR_WIELD ) ) == NULL )
	return "Try wielding a weapon first.\n\r";

    if ( !CAN_WEAR( obj, ITEM_WIELD ) )
	return "That item is not wieldable.\n\r";

    if ( get_obj_weight( obj ) > str_app[get_curr_stat(ch,STAT_STR)].wield )
	return "It is too heavy for you to wield.\n\r";

    if ( IS_WEAPON_STAT( obj, WEAPON_TWO_HANDS ) )
	return "You don't have enough free hands for that weapon.\n\r";

    if ( IS_WEAPON_STAT( wield, WEAPON_TWO_HANDS ) )
	return "Your hands are already occupied.\n\r";

    /* reduce the power of dual wield by restricting weapons usable */
    if ( IS_IMMORTAL(ch) )
	return NULL;

    for ( pass = 0; pass < 2; pass++ )
    {
	paf = pass == 0
	    ? ( obj->pIndexData != NULL ? obj->pIndexData->affected : NULL )
	    : obj->affected;
	for ( ; paf != NULL; paf = paf->next )
	    if ( ( paf->location == APPLY_DAMROLL
		|| paf->location == APPLY_HITROLL )
	    &&   paf->modifier > 5 )
		return "That item is too powerful to dual wield.\n\r";
    }

    /* Enchanted is what the enchant spells say it is. A bonus of the
       weapon's own is not proof: create_object rolls random applies onto
       some weapons, and those were never enchanted. Any bonus counts
       toward "too powerful" above, whatever put it there. */
    if ( obj->enchanted )
	return "You can't dual wield an enchanted weapon.\n\r";

    return NULL;
}

/*
 * Whether ch could put obj into slot iWear through WEAR, WIELD or
 * SECONDARY: the item's own requirements, the strength to wield it, a
 * free hand for a shield, and everything SECONDARY asks of a weapon in
 * the shield slot. Silent. The remort puts the old kit back on through
 * this, and used to ask only level and race, so a small axe stayed
 * wielded in hands too weak to lift it and a thief's off-hand dagger
 * stayed in a warrior's second hand with no dual wield (audit,
 * 2026-10-22).
 */
bool wear_slot_allowed_quiet( CHAR_DATA *ch, OBJ_DATA *obj, int iWear )
{
    if ( !wear_requirements_quiet( ch, obj ) )
	return false;

    switch ( iWear )
    {
    case WEAR_WIELD:
	return IS_NPC(ch)
	    || get_obj_weight( obj ) <= str_app[get_curr_stat(ch,STAT_STR)].wield;
    case WEAR_SHIELD:
	if ( CAN_WEAR( obj, ITEM_WIELD ) )
	    return !IS_NPC(ch) && secondary_weapon_refusal( ch, obj ) == NULL;
	return shield_hand_free( ch );
    default:
	return true;
    }
}

/* function for use with dual wield skill */
void do_secondary( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    bool fReplace = true;

    one_argument( argument, arg );

    if(IS_NPC(ch) )
      return;

    if(get_skill(ch,gsn_dual_wield) < 1 )
    {
      send_to_char("You can only wield one weapon.\n\r",ch);
      return;
    }

    if ( arg[0] == '\0' )
    {
	send_to_char( "Wear, wield, or hold what?\n\r", ch );
	return;
    }

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	send_to_char( "You do not have that item.\n\r", ch );
	return;
    }

    if ( !wear_requirements_met( ch, obj ) )
        return;

    if (get_eq_char( ch, WEAR_WIELD ) == NULL)
    {
        send_to_char("Try wielding a weapon first.\n\r",ch);
        return;
    }

    if ( CAN_WEAR( obj, ITEM_WIELD ) )
    {
	const char *refusal = secondary_weapon_refusal( ch, obj );

	if ( refusal != NULL )
	{
	    send_to_char( refusal, ch );
	    return;
	}

	if ( !remove_obj( ch, WEAR_SHIELD, fReplace ) )
	    return;

	act( "$n wields $p as a second weapon.", ch, obj, NULL, TO_ROOM );
	act( "You wield $p as your second weapon.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_SHIELD );

    }
    else
      send_to_char("That item is not wieldable.\n\r",ch);

  return;
}

/* function for obj actions - Graves */

/*
 * Wear one object.
 * Optional replacement of existing objects.
 * Big repetitive code, ick.
 */
void wear_obj( CHAR_DATA *ch, OBJ_DATA *obj, bool fReplace )
{
    if ( !wear_requirements_met( ch, obj ) )
        return;


    if ( obj->item_type == ITEM_LIGHT )
    {
	if ( !remove_obj( ch, WEAR_LIGHT, fReplace ) )
	    return;
	act( "$n lights $p and holds it.", ch, obj, NULL, TO_ROOM );
	act( "You light $p and hold it.",  ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_LIGHT );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_FINGER ) )
    {
	OBJ_DATA *twin;

	if ( ( twin = unique_ring_twin( ch, obj, -1 ) ) != NULL )
	{
	    act( "You already wear $p, and only one may be worn.",
		 ch, twin, NULL, TO_CHAR );
	    return;
	}

	if ( get_eq_char( ch, WEAR_FINGER_L ) != NULL
	&&   get_eq_char( ch, WEAR_FINGER_R ) != NULL
	&&   !remove_obj( ch, WEAR_FINGER_L, fReplace )
	&&   !remove_obj( ch, WEAR_FINGER_R, fReplace ) )
	    return;

	if ( get_eq_char( ch, WEAR_FINGER_L ) == NULL )
	{
	    act( "$n wears $p on $s left finger.",    ch, obj, NULL, TO_ROOM );
	    act( "You wear $p on your left finger.",  ch, obj, NULL, TO_CHAR );
	    equip_char( ch, obj, WEAR_FINGER_L );
	    return;
	}

	if ( get_eq_char( ch, WEAR_FINGER_R ) == NULL )
	{
	    act( "$n wears $p on $s right finger.",   ch, obj, NULL, TO_ROOM );
	    act( "You wear $p on your right finger.", ch, obj, NULL, TO_CHAR );
	    equip_char( ch, obj, WEAR_FINGER_R );
	    return;
	}

	bug( "Wear_obj: no free finger.", 0 );
	send_to_char( "You already wear two rings.\n\r", ch );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_NECK ) )
    {
	if ( get_eq_char( ch, WEAR_NECK_1 ) != NULL
	&&   get_eq_char( ch, WEAR_NECK_2 ) != NULL
	&&   !remove_obj( ch, WEAR_NECK_1, fReplace )
	&&   !remove_obj( ch, WEAR_NECK_2, fReplace ) )
	    return;

	if ( get_eq_char( ch, WEAR_NECK_1 ) == NULL )
	{
	    act( "$n wears $p around $s neck.",   ch, obj, NULL, TO_ROOM );
	    act( "You wear $p around your neck.", ch, obj, NULL, TO_CHAR );
	    equip_char( ch, obj, WEAR_NECK_1 );
	    return;
	}

	if ( get_eq_char( ch, WEAR_NECK_2 ) == NULL )
	{
	    act( "$n wears $p around $s neck.",   ch, obj, NULL, TO_ROOM );
	    act( "You wear $p around your neck.", ch, obj, NULL, TO_CHAR );
	    equip_char( ch, obj, WEAR_NECK_2 );
	    return;
	}

	bug( "Wear_obj: no free neck.", 0 );
	send_to_char( "You already wear two neck items.\n\r", ch );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_BODY ) )
    {
	if( obj->item_type == ITEM_SADDLE && !IS_NPC(ch) )
	{
	  send_to_char("You'd sure look silly wearing a saddle.\n\r",ch);
	  return;
	}
	if ( !remove_obj( ch, WEAR_BODY, fReplace ) )
	    return;
	act( "$n wears $p on $s body.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p on your body.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_BODY );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_HEAD ) )
    {
	if ( !remove_obj( ch, WEAR_HEAD, fReplace ) )
	    return;
	act( "$n wears $p on $s head.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p on your head.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_HEAD );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_LEGS ) )
    {
	if ( !remove_obj( ch, WEAR_LEGS, fReplace ) )
	    return;
	act( "$n wears $p on $s legs.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p on your legs.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_LEGS );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_FEET ) )
    {
	if ( !remove_obj( ch, WEAR_FEET, fReplace ) )
	    return;
	act( "$n wears $p on $s feet.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p on your feet.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_FEET );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_HANDS ) )
    {
	if ( !remove_obj( ch, WEAR_HANDS, fReplace ) )
	    return;
	act( "$n wears $p on $s hands.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p on your hands.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_HANDS );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_ARMS ) )
    {
	if ( !remove_obj( ch, WEAR_ARMS, fReplace ) )
	    return;
	act( "$n wears $p on $s arms.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p on your arms.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_ARMS );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_ABOUT ) )
    {
	if ( !remove_obj( ch, WEAR_ABOUT, fReplace ) )
	    return;
	act( "$n wears $p about $s body.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p about your body.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_ABOUT );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_WAIST ) )
    {
	if ( !remove_obj( ch, WEAR_WAIST, fReplace ) )
	    return;
	act( "$n wears $p about $s waist.",   ch, obj, NULL, TO_ROOM );
	act( "You wear $p about your waist.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_WAIST );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_WRIST ) )
    {
	if ( get_eq_char( ch, WEAR_WRIST_L ) != NULL
	&&   get_eq_char( ch, WEAR_WRIST_R ) != NULL
	&&   !remove_obj( ch, WEAR_WRIST_L, fReplace )
	&&   !remove_obj( ch, WEAR_WRIST_R, fReplace ) )
	    return;

	if ( get_eq_char( ch, WEAR_WRIST_L ) == NULL )
	{
	    act( "$n wears $p around $s left wrist.",
		ch, obj, NULL, TO_ROOM );
	    act( "You wear $p around your left wrist.",
		ch, obj, NULL, TO_CHAR );
	    equip_char( ch, obj, WEAR_WRIST_L );
	    return;
	}

	if ( get_eq_char( ch, WEAR_WRIST_R ) == NULL )
	{
	    act( "$n wears $p around $s right wrist.",
		ch, obj, NULL, TO_ROOM );
	    act( "You wear $p around your right wrist.",
		ch, obj, NULL, TO_CHAR );
	    equip_char( ch, obj, WEAR_WRIST_R );
	    return;
	}

	bug( "Wear_obj: no free wrist.", 0 );
	send_to_char( "You already wear two wrist items.\n\r", ch );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WEAR_SHIELD ) )
    {
	if ( !shield_hand_free( ch ) )
	{
	    send_to_char("Not gonna happen. Find a smaller weapon.\n\r",ch);
	    return;
	}

	if ( !remove_obj( ch, WEAR_SHIELD, fReplace ) )
	    return;

	act( "$n wears $p as a shield.", ch, obj, NULL, TO_ROOM );
	act( "You wear $p as a shield.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_SHIELD );
	return;
    }

    if ( CAN_WEAR( obj, ITEM_WIELD ) )
    {
	int sn,skill;
	OBJ_DATA *offhand;

	if ( !IS_NPC(ch)
	&& get_obj_weight( obj ) > str_app[get_curr_stat(ch,STAT_STR)].wield )
	{
	    send_to_char( "It is too heavy for you to wield.\n\r", ch );
	    return;
	}

	offhand = get_eq_char(ch,WEAR_SHIELD);
	if ( IS_WEAPON_STAT(obj,WEAPON_TWO_HANDS)
	&&   offhand != NULL
	&&   !IS_IMMORTAL(ch)
	&&   IS_OBJ_STAT(offhand,ITEM_NOREMOVE) )
	{
	    act( "You can't free both hands while using $p.",
	         ch, offhand, NULL, TO_CHAR );
	    return;
	}

	if ( !remove_obj( ch, WEAR_WIELD, fReplace ) )
	    return;

	act( "$n wields $p.", ch, obj, NULL, TO_ROOM );
	act( "You wield $p.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_WIELD );

        sn = get_weapon_sn(ch);

	if (sn == gsn_hand_to_hand)
	   return;

        skill = get_weapon_skill(ch,sn);

        if (skill >= 100)
	    act("$p feels like a part of you!",ch,obj,NULL,TO_CHAR);
        else if (skill > 85)
            act("You feel quite confident with $p.",ch,obj,NULL,TO_CHAR);
        else if (skill > 70)
            act("You are skilled with $p.",ch,obj,NULL,TO_CHAR);
	else if (skill > 50)
            act("Your skill with $p is adequate.",ch,obj,NULL,TO_CHAR);
        else if (skill > 25)
            act("$p feels a little clumsy in your hands.",ch,obj,NULL,TO_CHAR);
        else if (skill > 1)
            act("You fumble and almost drop $p.",ch,obj,NULL,TO_CHAR);
	else
	    act("$p is a mystery to you. Better ask someone how to use it.",
		ch,obj,NULL,TO_CHAR);

	return;
    }

    if ( CAN_WEAR( obj, ITEM_HOLD ) )
    {
	if ( !remove_obj( ch, WEAR_HOLD, fReplace ) )
	    return;
	act( "$n holds $p in $s hands.",   ch, obj, NULL, TO_ROOM );
	act( "You hold $p in your hands.", ch, obj, NULL, TO_CHAR );
	equip_char( ch, obj, WEAR_HOLD );
	return;
    }

    if ( fReplace )
	send_to_char( "You can't wear, wield, or hold that.\n\r", ch );

    return;
}

void do_wear( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Wear, wield, or hold what?\n\r", ch );
	return;
    }

    if ( !str_cmp( arg, "all" ) )
    {
	OBJ_DATA *obj_next;
	bool recheck = false;

	for ( obj = ch->carrying; obj != NULL; obj = obj_next )
	{
	    obj_next = obj->next_content;

	     if(ch->class == CLASS_MONK
	     && is_affected(ch,skill_lookup("steel fist") )
	     && obj->item_type == ITEM_WEAPON)
	     {
	       send_to_char("You can't wield a weapon right now.\n\r",ch);
	       return;
	     }

	    if ( obj->wear_loc == WEAR_NONE && can_see_obj( ch, obj ) )
	    {
		/* Read before wearing: an action item may destroy itself. */
		bool metal = IS_SET(obj->extra_flags, ITEM_METAL);

		wear_obj( ch, obj, false );

		/* An action item can kill the wearer -- the pack is then a
		   corpse, and the rest of this loop was putting the corpse's
		   contents "on" a dead character -- or recall them. Stop
		   as soon as the next item is no longer theirs. */
		if ( obj_next != NULL && obj_next->carried_by != ch )
		    break;

		if (IS_AFFECTED(ch, AFF_SNEAK) && metal)
		{
		    send_to_char("But it sure will make it hard to sneak!\n\r",ch );
		    recheck = true;
		}
	    }
	}
	if (recheck)
	    recheck_sneak(ch);

	return;
    }
    else if ( !IS_NPC(ch)
         &&   ( !str_cmp( arg, "upgrade" ) || !str_cmp( arg, "upgrades" ) )
         &&   get_obj_carry( ch, arg ) == NULL )
    {
	OBJ_DATA *tried[64];
	int ntried = 0;
	int equipped = 0;
	bool recheck = false;
	bool steel_fist = ( ch->class == CLASS_MONK
	    && is_affected( ch, skill_lookup( "steel fist" ) ) );
	int pass;

	for ( pass = 0; pass < 30; pass++ )
	{
	    OBJ_DATA *best = NULL;
	    double best_score = 0.0;
	    int best_q = -2;

	    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
	    {
		double sc = 0.0;
		int q, t;
		bool skip = false;

		if ( obj->wear_loc != WEAR_NONE || !can_see_obj( ch, obj ) )
		    continue;
		if ( steel_fist && obj->item_type == ITEM_WEAPON )
		    continue;
		for ( t = 0; t < ntried; t++ )
		    if ( tried[t] == obj )
		    {
			skip = true;
			break;
		    }
		if ( skip )
		    continue;
		if ( !gear_item_is_upgrade( ch, obj, &sc ) )
		    continue;
		q = dungeon_item_quality( obj );
		if ( best == NULL || sc > best_score
		||   ( sc == best_score && q > best_q ) )
		{
		    best = obj;
		    best_score = sc;
		    best_q = q;
		}
	    }
	    if ( best == NULL )
		break;
	    if ( ntried < (int)(sizeof(tried) / sizeof(tried[0])) )
		tried[ntried++] = best;
	    {
		bool metal = IS_SET( best->extra_flags, ITEM_METAL );

		wear_obj( ch, best, true );
		if ( best->carried_by != ch )
		    break;
		if ( best->wear_loc != WEAR_NONE )
		{
		    equipped++;
		    if ( IS_AFFECTED( ch, AFF_SNEAK ) && metal )
		    {
			send_to_char( "But it sure will make it hard to sneak!\n\r", ch );
			recheck = true;
		    }
		}
	    }
	}
	if ( recheck )
	    recheck_sneak( ch );
	if ( equipped == 0 )
	    send_to_char( "You are not carrying any gear upgrades.\n\r", ch );
	return;
    }
    else
    {
	if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
	{
	    send_to_char( "You do not have that item.\n\r", ch );
	    return;
	}

	if(ch->class == CLASS_MONK
	&& is_affected(ch,skill_lookup("steel fist") )
	&& obj->item_type == ITEM_WEAPON)
	{
	  send_to_char("You can't wield a weapon right now.\n\r",ch);
	  return;
	}
	{
	    bool metal = IS_SET(obj->extra_flags, ITEM_METAL);

	    wear_obj( ch, obj, true );
	    if ( !metal )
		return;
	}

	if (IS_AFFECTED(ch, AFF_SNEAK))
	{
	    send_to_char( "But it sure will make it hard to sneak!\n\r", ch );
	    recheck_sneak(ch);
	}


    }

    return;
}


void do_remove( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;

    if(ch->position == POS_FIGHTING) {
        snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "Do_remove: %s : %s", ch->name, argument);
	log_string(log_buf);
    }

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Remove what?\n\r", ch );
	return;
    }

    if ( !str_cmp( arg, "all" ) )
    {
	OBJ_DATA *obj_next;
          snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s did a remove all.", ch->name);
	log_string(log_buf);

	for ( obj = ch->carrying; obj != NULL; obj = obj_next )
	{
	    obj_next = obj->next_content;
	    if ( obj->wear_loc != WEAR_NONE && can_see_obj( ch, obj ) )
	      remove_obj( ch, obj->wear_loc, true );
	}
    }
    else
    {
       if ( ( obj = get_obj_wear( ch, arg ) ) == NULL )
       {
	 send_to_char( "You do not have that item.\n\r", ch );
	 return;
       }
       remove_obj( ch, obj->wear_loc, true );
    }

    return;
}

void do_sacrifice( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;
    int copper;

    CHAR_DATA *gch;
    int members;
    char buffer[100];

    one_argument( one_argument( argument, arg ), arg2 );

    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if ( arg[0] == '\0' || !str_cmp(arg,ch->name)) {
	act( "$n offers $mself to the Gods, who graciously decline.",
	    ch, NULL, NULL, TO_ROOM );
	send_to_char(
	    "The Gods appreciate your offer and may accept it later.\n\r", ch );
	return;
    }

    /* 'sacrifice all', 'sacrifice all.<item>', or 'sacrifice all <item>'
       (players' logs, 2026-12-09). Never touches player corpses, non-empty
       containers/corpses, or another player's personal dungeon drop. */
    if ( !str_cmp( arg, "all" ) || !str_prefix( "all.", arg ) )
    {
	char *want = !str_prefix( "all.", arg ) ? arg + 4 : arg2;
	OBJ_DATA *obj_next;
	int sac_count = 0;
	int total_copper = 0;

	for ( obj = ch->in_room->contents; obj != NULL; obj = obj_next )
	{
	    int item_copper;

	    obj_next = obj->next_content;
	    if ( sac_count >= 20 )
		break;
	    if ( !can_see_obj( ch, obj ) || !CAN_WEAR( obj, ITEM_TAKE ) )
		continue;
	    if ( want[0] != '\0' && !is_name( want, obj->name ) )
		continue;
	    if ( obj->item_type == ITEM_CORPSE_PC || obj->contains != NULL )
		continue;
	    if ( dungeon_loot_refused( ch, obj ) || dungeon_holds_personal( ch, obj ) )
		continue;

	    item_copper = UMAX( 1, obj->level * 2 );
	    if ( obj->item_type != ITEM_CORPSE_NPC )
		item_copper = obj->cost < item_copper
		    ? (int) UMAX( obj->cost, (long) INT_MIN ) : item_copper;
	    if ( item_copper < 0 )
		item_copper = 0;
	    if ( !can_adjust_coin_balance( ch, total_copper + item_copper, TYPE_COPPER )
	    ||   query_carry_coins( ch, total_copper + item_copper ) > can_carry_w( ch ) )
		break;

	    total_copper += item_copper;
	    sac_count++;
	    extract_obj( obj );
	}

	if ( sac_count == 0 )
	{
	    OBJ_DATA *carried = want[0] != '\0' ? get_obj_carry( ch, want ) : NULL;

	    if ( carried != NULL )
		act( "SACRIFICE takes only what lies on the floor, and you are carrying $p: "
		     "DROP it first.", ch, carried, NULL, TO_CHAR );
	    else
		send_to_char( "There is nothing like that on the floor here.  (SACRIFICE takes only "
		              "what lies on the floor.)\n\r", ch );
	    return;
	}

	if ( total_copper > 0 )
	    adjust_coin_balance( ch, total_copper, TYPE_COPPER );
	snprintf( buf, sizeof(buf),
	    "You sacrifice %d item%s to the Gods for %d copper coin%s.\n\r",
	    sac_count, sac_count == 1 ? "" : "s",
	    total_copper, total_copper == 1 ? "" : "s" );
	send_to_char( buf, ch );
	act( "$n sacrifices several items to the Gods.", ch, NULL, NULL, TO_ROOM );

	if ( IS_SET(ch->act, PLR_AUTOSPLIT) && total_copper > 1 )
	{
	    members = 0;
	    for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
		if ( is_same_group( gch, ch ) )
		    members++;
	    if ( members > 1 )
	    {
		snprintf( buffer, sizeof(buffer), "%d copper", total_copper );
		do_split( ch, buffer );
	    }
	}
	return;
    }

    /* Only what lies on the floor (review, 2026-11-27: fifteen tries at one
       target, six "You can't find it" -- it was in the pack). Said so, and
       what to do when the thing is carried. */
    obj = get_obj_list( ch, arg, ch->in_room->contents );
    if(!obj) {
	OBJ_DATA *carried = get_obj_carry( ch, arg );

	if ( carried != NULL )
	    act( "SACRIFICE takes only what lies on the floor, and you are carrying $p: "
	         "DROP it first.", ch, carried, NULL, TO_CHAR );
	else
	    send_to_char( "There is nothing like that on the floor here.  (SACRIFICE takes only "
	                  "what lies on the floor.)\n\r", ch );
	return;
    }

    /* An empty corpse is still its owner's: RESURRECTION and RAISE DEAD
       need it, and its record ends when it does. */
    if ( obj->item_type == ITEM_CORPSE_PC )
    {
	const char *why = loot_refusal( ch, obj );

	if ( why != NULL )
	{
	    act( why, ch, obj, NULL, TO_CHAR );
	    return;
	}
    }

    if(obj->item_type == ITEM_CORPSE_PC && obj->contains) {
	send_to_char("The Gods wouldn't like that.\n\r",ch);
	return;
    }

    if(!CAN_WEAR(obj,ITEM_TAKE)) {
	act( "$p is not an acceptable sacrifice.", ch, obj, 0, TO_CHAR );
	return;
    }

    /* Another member's personal dungeon drop lying loose (a corpse-consuming
       spell spills a corpse onto the floor) is theirs alone: only its
       finder (or staff) may give it to the Gods. Nor anything with such a
       drop in it, at any depth (dungeon_loot.c). */
    if ( dungeon_loot_refused( ch, obj ) )
	return;
    if ( dloot_quality( obj ) >= 0 )
	feature_hint( ch, FEAT_SALVAGE, false );
    if ( dungeon_holds_personal( ch, obj ) )
    {
	act( "$p holds something found for someone else; they take it first.",
	     ch, obj, NULL, TO_CHAR );
	return;
    }

    /* A corpse or container that still holds things goes with all of it.
       AUTOSAC leaves such a corpse; by hand it is only done on purpose:
       SACRIFICE <it> ALL (review, 2026-11-27). */
    if ( obj->contains != NULL && str_cmp( arg2, "all" ) )
    {
	int held = 0;
	OBJ_DATA *in;

	for ( in = obj->contains; in != NULL; in = in->next_content )
	    held++;
	snprintf( buf, sizeof(buf), "$p still holds %d thing%s, which would go with it.  "
	          "GET ALL from it first, or SACRIFICE %s ALL to give the Gods the lot.",
	          held, held == 1 ? "" : "s", arg );
	act( buf, ch, obj, NULL, TO_CHAR );
	return;
    }

    copper = UMAX(1,obj->level * 2);

    if(obj->item_type != ITEM_CORPSE_NPC && obj->item_type != ITEM_CORPSE_PC)
	copper = obj->cost < copper	/* below copper, so it fits an int */
	       ? (int) UMAX( obj->cost, (long) INT_MIN ) : copper;

    if (!can_adjust_coin_balance(ch, copper, TYPE_COPPER)
    ||  query_carry_coins(ch, copper) > can_carry_w(ch))
    {
	send_to_char("You cannot safely carry the sacrificial reward.\n\r", ch);
	return;
    }

    if(copper == 1)
        send_to_char("The Gods give you one "
		"copper coin for your sacrifice.\n\r",ch);
    else {
        snprintf(buf, sizeof(buf), "The Gods give you %d copper coins for your sacrifice.\n\r", copper);
	send_to_char(buf,ch);
    }

    adjust_coin_balance(ch, copper, TYPE_COPPER);

    if (IS_SET(ch->act,PLR_AUTOSPLIT) ) {
    	members = 0;
	for (gch = ch->in_room->people;gch;gch = gch->next_in_room)
	    if ( is_same_group( gch, ch ) )
                members++;

	if ( members > 1 && copper > 1) {
            snprintf(buffer, sizeof(buffer), "%d copper", copper);
	    do_split(ch,buffer);
	}
    }

    act( "$n sacrifices $p to the Gods.", ch, obj, NULL, TO_ROOM );
    extract_obj( obj );
    return;
}


void do_quaff( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;

    object_phrase( argument, arg, sizeof(arg) );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Quaff what?\n\r", ch );
	return;
    }

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	send_to_char( "You do not have that potion.\n\r", ch );
	return;
    }

    if ( obj->item_type != ITEM_POTION )
    {
	send_to_char( "You can quaff only potions.\n\r", ch );
	return;
    }

    if (ch->level < obj->level)
    {
	send_to_char("This liquid is too powerful for you to drink.\n\r",ch);
	return;
    }

    /* Refused and kept from a Divine Refuge (abilities_hero.c). */
    if ( hero_item_spell_refuses( ch, obj ) )
	return;

    /* Dungeon healing and mana draughts work only inside a dungeon. */
    if ( obj->pIndexData != NULL
    &&   obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_POTION
    &&   ( obj->value[4] == DRAUGHT_HEAL || obj->value[4] == DRAUGHT_MANA )
    &&   !dungeon_room( ch->in_room ) )
    {
	send_to_char( "Dungeon draughts only work inside a dungeon.\n\r", ch );
	return;
    }

    act( "$n quaffs $p.", ch, obj, NULL, TO_ROOM );
    act( "You quaff $p.", ch, obj, NULL ,TO_CHAR );

    /* Save spell values before extracting to avoid double-free if ch dies */
    {
	int sn1    = obj->value[1];
	int sn2    = obj->value[2];
	int sn3    = obj->value[3];
	int olevel = obj->value[0];
	int vnum   = obj->pIndexData != NULL ? obj->pIndexData->vnum : 0;
	int kind   = obj->value[4];

	extract_obj( obj );

	/* A dungeon's healing or mana draught: its share first (dungeon.h). */
	if ( vnum == OBJ_VNUM_DUNGEON_POTION )
	    dungeon_draught_quaffed( ch, kind );

	obj_cast_spell( sn1, olevel, ch, ch, NULL );
	if ( ch->in_room == NULL ) return;
	obj_cast_spell( sn2, olevel, ch, ch, NULL );
	if ( ch->in_room == NULL ) return;
	obj_cast_spell( sn3, olevel, ch, ch, NULL );
	if ( ch->in_room == NULL ) return;
	/* Hyrule's red potion turns blue when drunk. */
	hyrule_after_quaff( ch, vnum );
    }
    return;
}


/* Whether `obj` is still something `ch` carries: walked, not trusted --
   an extracted object's memory is freed at the next pass (recycle.c). */
static bool recite_still_carried( CHAR_DATA *ch, OBJ_DATA *obj )
{
    OBJ_DATA *o;

    for ( o = ch->carrying; o != NULL; o = o->next_content )
	if ( o == obj )
	    return true;
    return false;
}

void do_recite( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *scroll;
    OBJ_DATA *obj;
    int farslay_sn;
    bool farslay_scroll;
    bool added_holylight;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( ( scroll = get_obj_carry( ch, arg1 ) ) == NULL )
    {
	send_to_char( "You do not have that scroll.\n\r", ch );
	return;
    }

    if ( scroll->item_type != ITEM_SCROLL )
    {
	send_to_char( "You can recite only scrolls.\n\r", ch );
	return;
    }

    if ( ch->level < scroll->level)
    {
	send_to_char(
		"This scroll is too complex for you to comprehend.\n\r",ch);
	return;
    }

    /* Refused and kept from a Divine Refuge (abilities_hero.c). */
    if ( hero_item_spell_refuses( ch, scroll ) )
	return;

    farslay_sn = skill_lookup("vengence");
    farslay_scroll = farslay_sn >= 0
        && ( scroll->value[1] == farslay_sn
          || scroll->value[2] == farslay_sn
          || scroll->value[3] == farslay_sn );
    added_holylight = false;

    /* Farslay is a player's own vengeance, and its price theirs: a
       mobile or a charmed one ordered to read it is refused before the
       scroll is spent (review, Dec 4, 2026). */
    if ( farslay_scroll && ( IS_NPC(ch) || IS_AFFECTED(ch, AFF_CHARM) ) )
    {
	send_to_char( "The words of the Farslay scroll will not come to you.\n\r", ch );
	return;
    }

    obj = NULL;
    if ( farslay_scroll && arg2[0] == '\0' )
    {
	send_to_char( "Recite the Farslay scroll at whom?\n\r", ch );
	return;
    }
    else if ( arg2[0] == '\0' )
    {
	victim = ch;
    }
    else if ( farslay_scroll )
    {
      if ( !IS_NPC(ch) && !IS_SET(ch->act, PLR_HOLYLIGHT) )
      {
	SET_BIT(ch->act, PLR_HOLYLIGHT);
	added_holylight = true;
      }

      if ( ( victim = get_char_world( ch, arg2 ) ) == NULL )
      {
	send_to_char( "They aren't here.\n\r", ch );
	if ( added_holylight )
	  REMOVE_BIT(ch->act, PLR_HOLYLIGHT);
	return;
      }
	if ( added_holylight )
	  REMOVE_BIT(ch->act, PLR_HOLYLIGHT);
	/* Refused, and the scroll kept, at a dungeon's creature from
	   outside its run (mob protection, Dec 2, 2026). */
	if ( dungeon_farslay_refused( ch, victim ) )
	  return;
    }
    else
    {
	if ( ( victim = get_char_room ( ch, arg2 ) ) == NULL
	&&   ( obj    = get_obj_here  ( ch, arg2 ) ) == NULL )
	{
	    send_to_char( "You can't find it.\n\r", ch );
	    return;
	}
    }

    /* The scroll being read cannot also be what it is read at: it is gone
       before the spell lands, and remove-align's explosion extracted it a
       second time (review, 2026-10-27: "recite blank blank"). And a spell
       that works on an object works on one the reader carries: TAR_OBJ_INV
       is the inventory, but get_obj_here also found the floor. Both are
       refused here, before any lag, roll or reading. */
    if ( obj != NULL && obj == scroll )
    {
	act( "You cannot read $p at itself.", ch, scroll, NULL, TO_CHAR );
	return;
    }
    if ( obj != NULL && obj->carried_by != ch )
    {
	act( "You must be carrying $p to read a scroll at it.", ch, obj, NULL, TO_CHAR );
	return;
    }

    /* A scroll whose spell works on an object -- the remove-align scroll
       SCRIBE makes -- read at nobody, or at a person, used to say "You
       can't do that." and crumble anyway. Ask for the object first. */
    if ( obj == NULL )
    {
	int slot;

	for ( slot = 1; slot <= 3; slot++ )
	{
	    int sn = (int) scroll->value[slot];

	    if ( sn > 0 && sn < MAX_SKILL && skill_table[sn].name != NULL
	    &&   skill_table[sn].target == TAR_OBJ_INV )
	    {
		act( "$p works on an object: RECITE it at something you carry.",
		     ch, scroll, NULL, TO_CHAR );
		return;
	    }
	}
    }

    act( "$n recites $p.", ch, scroll, NULL, TO_ROOM );
    act( "You recite $p.", ch, scroll, NULL, TO_CHAR );

    /* As ZAP and BRANDISH do. Without it a damage scroll could be read as
       fast as it could be typed (Damage Costs Lag, AGENTS.md). */
    WAIT_STATE( ch, 2 * PULSE_VIOLENCE );

    /* Identify-only scrolls (including dungeon Scrolls of Plain Sight)
       always succeed even when the reader has no SCROLLS skill. */
    {
	int id_sn = skill_lookup( "identify" );
	bool identify_only = ( id_sn > 0
	    && scroll->value[1] == id_sn
	    && scroll->value[2] <= 0
	    && scroll->value[3] <= 0 );

	if ( !identify_only && skill_roll_missed( ch,
	         number_percent() >= 20 + get_skill(ch,gsn_scrolls) * 4/5 ) )
	{
	    send_to_char("You mispronounce a syllable.\n\r",ch);
	    check_improve(ch,gsn_scrolls,false,2);
	    extract_obj( scroll );
	    return;
	}
    }

    {
	/* Save scroll values before extracting; victim may die mid-cast */
	int sn1    = scroll->value[1];
	int sn2    = scroll->value[2];
	int sn3    = scroll->value[3];
	int slevel = scroll->value[0];

	extract_obj( scroll );
	scroll = NULL;

	/* Farslay resolves a complete kill-or-backfire event in one cast. */
	if ( farslay_scroll )
	{
	    obj_cast_spell( farslay_sn, slevel, ch, victim, NULL );
	    if ( ch->in_room != NULL )
		check_improve(ch,gsn_scrolls,true,2);
	    return;
	}

	/* Each slot is cast at what is still there: an earlier slot can
	   destroy the object (remove align's explosion), kill or move the
	   reader or the one it was read at. A target that is gone is not
	   cast at -- never a pointer to something extracted. */
	{
	    int slots[3];
	    int k;
	    int deaths = IS_NPC(ch) ? 0 : ch->pcdata->session_deaths;
	    bool aimed = victim != NULL && victim != ch;
	    ROOM_INDEX_DATA *victim_room = victim != NULL ? victim->in_room : NULL;

	    slots[0] = sn1;
	    slots[1] = sn2;
	    slots[2] = sn3;
	    for ( k = 0; k < 3; k++ )
	    {
		int sn = slots[k];

		if ( sn <= 0 || sn >= MAX_SKILL )
		    continue;
		if ( ch->in_room == NULL
		||   ( !IS_NPC(ch) && ch->pcdata->session_deaths != deaths ) )
		    return;
		if ( obj != NULL && !recite_still_carried( ch, obj ) )
		    obj = NULL;
		if ( aimed && victim != NULL
		&&   ( victim->in_room == NULL || victim->in_room != victim_room ) )
		    victim = NULL;
		if ( skill_table[sn].target == TAR_OBJ_INV && obj == NULL )
		{
		    send_to_char( "What you read it at is no longer in your hands.\n\r", ch );
		    continue;
		}
		if ( aimed && victim == NULL
		&&   ( skill_table[sn].target == TAR_CHAR_OFFENSIVE
		    || skill_table[sn].target == TAR_CHAR_DEFENSIVE ) )
		    continue;
		obj_cast_spell( sn, slevel, ch, victim, obj );
	    }
	    if ( ch->in_room == NULL ) return;
	}

	check_improve(ch,gsn_scrolls,true,2);
    }

    if ( scroll != NULL )
	extract_obj( scroll );
    return;
}


void do_brandish( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    CHAR_DATA *vch;
    CHAR_DATA *vch_next;
    OBJ_DATA *staff;
    ROOM_INDEX_DATA *room;
    int sn;
    int chance;

    if ( ( staff = get_eq_char( ch, WEAR_HOLD ) ) == NULL )
    {
	send_to_char( "You hold nothing in your hand.\n\r", ch );
	return;
    }

    if ( staff->item_type != ITEM_STAFF )
    {
	send_to_char( "You can brandish only with a staff.\n\r", ch );
	return;
    }

    if ( ( sn = staff->value[3] ) < 0
    ||   sn >= MAX_SKILL
    ||   skill_table[sn].spell_fun == 0 )
    {
	bug( "Do_brandish: bad sn %d.", sn );
	return;
    }

    /* Refused from a Divine Refuge before the lag or a charge
       (abilities_hero.c). */
    if ( hero_item_spell_refuses( ch, staff ) )
	return;

    chance = ( 20 + get_skill(ch,gsn_staves) * 4/5);

    if ( staff->pIndexData != NULL && staff->pIndexData->vnum == 4513 )
        chance = 100;


    WAIT_STATE( ch, 2 * PULSE_VIOLENCE );

    room = ch->in_room;
    if ( staff->value[2] > 0 )
    {
	act( "$n brandishes $p.", ch, staff, NULL, TO_ROOM );
	act( "You brandish $p.",  ch, staff, NULL, TO_CHAR );
	/* number_percent() is 1..100: a miss is a roll above the chance, or
	   the 100 granted to staff 4513 fails one brandish in a hundred. */
	if ( ch->level < staff->level
	||   skill_roll_missed( ch, number_percent() > chance ) )
 	{
	    act ("You fail to invoke $p.",ch,staff,NULL,TO_CHAR);
	    act ("...and nothing happens.",ch,NULL,NULL,TO_ROOM);
	    check_improve(ch,gsn_staves,false,2);
	}

	else for ( vch = ch->in_room->people; vch; vch = vch_next )
	{
	    vch_next	= vch->next_in_room;

	    if ((!IS_IMMORTAL(ch)) && (IS_IMMORTAL(vch)))
	      continue;

	    switch ( skill_table[sn].target )
	    {
	    default:
		bug( "Do_brandish: bad target for sn %d.", sn );
		return;

	    case TAR_IGNORE:
		if ( vch != ch )
		    continue;
		break;

	    case TAR_CHAR_OFFENSIVE:
		if ( IS_NPC(ch) ? IS_NPC(vch) : !IS_NPC(vch) )
		    continue;
		break;

	    case TAR_CHAR_DEFENSIVE:
		if ( IS_NPC(ch) ? !IS_NPC(vch) : IS_NPC(vch) )
		    continue;
		break;

	    case TAR_CHAR_SELF:
		if ( vch != ch )
		    continue;
		break;
	    }

	    obj_cast_spell( staff->value[3], staff->value[0], ch, vch, NULL );
	    /* ch died or was moved (a reflection, a teleport), or the staff
	       is no longer in hand (burnt, shattered, disarmed): stop before
	       reading it or the room again (review, Dec 4, 2026). The next
	       in the room may have gone with the blow too. */
	    if ( gone_after_blow( ch, room ) )
		return;
	    if ( get_eq_char( ch, WEAR_HOLD ) != staff )
		return;
	    check_improve(ch,gsn_staves,true,2);
	    if ( vch_next != NULL )
	    {
		CHAR_DATA *here;

		for ( here = room->people; here != NULL; here = here->next_in_room )
		    if ( here == vch_next )
			break;
		if ( here == NULL )
		    vch_next = NULL;
	    }
	}
    }

    if ( --staff->value[2] <= 0 )
    {
	act( "$n's $p blazes bright and is gone.", ch, staff, NULL, TO_ROOM );
	act( "Your $p blazes bright and is gone.", ch, staff, NULL, TO_CHAR );
	extract_obj( staff );
    }

    return;
}


void do_zap( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *wand;
    OBJ_DATA *obj;
    ROOM_INDEX_DATA *room;

    one_argument( argument, arg );

    /* The Trial of Enchantments' prize wands: unlimited, on a cooldown
       (hp_trial.c). */
    if ( hp_wand_zap( ch, arg ) )
	return;

    if ( arg[0] == '\0' && ch->fighting == NULL )
    {
	send_to_char( "Zap whom or what?\n\r", ch );
	return;
    }

    if ( ( wand = get_eq_char( ch, WEAR_HOLD ) ) == NULL )
    {
	send_to_char( "You hold nothing in your hand.\n\r", ch );
	return;
    }

    if ( wand->item_type != ITEM_WAND )
    {
	send_to_char( "You can zap only with a wand.\n\r", ch );
	return;
    }

    /* A lure whistle is blown toward a direction, not at anybody
       (abilities_trick.c). */
    if ( lure_whistle_zap( ch, wand, argument ) )
	return;

    obj = NULL;
    victim = NULL;
    if ( arg[0] == '\0' )
    {
	if ( ch->fighting != NULL )
	{
	    victim = ch->fighting;
	}
	else
	{
	    send_to_char( "Zap whom or what?\n\r", ch );
	    return;
	}
    }
    else
    {
	if ( ( victim = get_char_room ( ch, arg ) ) == NULL
	&&   ( obj    = get_obj_here  ( ch, arg ) ) == NULL )
	{
	    send_to_char( "You can't find it.\n\r", ch );
	    return;
	}
    }

    /* A wand turned on itself would be freed by the spell it is casting
       (review, Dec 4, 2026). */
    if ( obj == wand )
    {
	send_to_char( "You cannot zap a wand with itself.\n\r", ch );
	return;
    }

    /* Refused from a Divine Refuge before the lag or a charge
       (abilities_hero.c). */
    if ( hero_item_spell_refuses( ch, wand ) )
	return;

    WAIT_STATE( ch, 2 * PULSE_VIOLENCE );

    room = ch->in_room;
    if ( wand->value[2] > 0 )
    {
	if ( victim != NULL )
	{
	    act( "$n zaps $N with $p.", ch, wand, victim, TO_ROOM );
	    act( "You zap $N with $p.", ch, wand, victim, TO_CHAR );
	}
	else
	{
	    act( "$n zaps $P with $p.", ch, wand, obj, TO_ROOM );
	    act( "You zap $P with $p.", ch, wand, obj, TO_CHAR );
	}

 	if (ch->level < wand->level
	||  skill_roll_missed( ch,
	        number_percent() >= 20 + get_skill(ch,gsn_wands) * 4/5 ) )
	{
	    act( "Your efforts with $p produce only smoke and sparks.",
		 ch,wand,NULL,TO_CHAR);
	    act( "$n's efforts with $p produce only smoke and sparks.",
		 ch,wand,NULL,TO_ROOM);
	    check_improve(ch,gsn_wands,false,2);
	}
	else
	{
	    obj_cast_spell( wand->value[3], wand->value[0], ch, victim, obj );
	    /* ch died or was moved, or the wand left the hand (burnt,
	       shattered, disarmed): nothing more of it is read. */
	    if ( gone_after_blow( ch, room ) )
		return;
	    if ( get_eq_char( ch, WEAR_HOLD ) != wand )
		return;
	    check_improve(ch,gsn_wands,true,2);
	    /* Hyrule's Rod, with the Magic Book: the blast bursts into flame. */
	    hyrule_after_zap( ch, victim, wand );
	    /* The flame may kill or move its user, or take the rod. */
	    if ( gone_after_blow( ch, room )
	    ||   get_eq_char( ch, WEAR_HOLD ) != wand )
		return;
	}
    }

    /* The Magical Rod is the NES's, and never runs dry. */
    if ( hyrule_rod_is_endless( wand ) )
	return;

    if ( --wand->value[2] <= 0 )
    {
	act( "$n's $p explodes into fragments.", ch, wand, NULL, TO_ROOM );
	act( "Your $p explodes into fragments.", ch, wand, NULL, TO_CHAR );
	extract_obj( wand );
    }

    return;
}


void do_steal( CHAR_DATA *ch, char *argument )
{
    char buf  [MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    int percent, chance;
    int count;

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if(IS_AFFECTED2(ch,AFF2_STEALTH)) {
      send_to_char("You can't steal, your too busy being stealthful!\n\r",ch);
      return;
    }

    if ( arg1[0] == '\0' || arg2[0] == '\0' )
    {
	send_to_char( "Steal what from whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg2 ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    /* Nothing changes hands while either side's death is unsettled. */
    if ( corpse_registry_refuses_trade( ch, victim ) )
	return;

    if ( victim == ch )
    {
	send_to_char( "That's pointless.\n\r", ch );
	return;
    }

    if (is_safe(ch,victim))
	return;

    /* A charmie or a pet ordered to steal never failed its roll, and one
       stolen from was robbing its master (review, Dec 4, 2026). */
    if ( IS_AFFECTED(ch, AFF_CHARM) || ( IS_NPC(ch) && IS_SET(ch->act, ACT_PET) ) )
    {
	send_to_char( "You are in no state to steal from anybody.\n\r", ch );
	return;
    }
    if ( IS_NPC(victim)
    &&   ( IS_AFFECTED(victim, AFF_CHARM) || IS_SET(victim->act, ACT_PET) ) )
    {
	act( "$N's things are $S master's; leave them be.", ch, NULL, victim, TO_CHAR );
	return;
    }

    /* Hyrule's keys and treasure are won, not lifted: a guardian's key
       stolen opened its treasure door and chest with the guardian alive
       (audit, 2026-11-10). A refusal, before the roll, costing nothing. */
    if ( hyrule_native( victim ) && !is_staff( ch ) )
    {
	act( "$N holds what $E carries too close to lift: in Hyrule, you win it.",
	     ch, NULL, victim, TO_CHAR );
	return;
    }
    /* Nor a dungeon run's creature (mob protection, Dec 2, 2026): a
       guardian's vault key and the tattered map are won by its death. */
    if ( dungeon_steal_refused( ch, victim, arg1 ) )
	return;

    if (victim->position == POS_FIGHTING)
    {
	send_to_char("You'd better not -- you might get hit.\n\r",ch);
	return;
    }

    WAIT_STATE( ch, skill_table[gsn_steal].beats );
    percent  = number_percent( ) + ( IS_AWAKE(victim) ? 5 : -50 );

    if ( !IS_NPC(ch))
    {
      chance = ch->pcdata->learned[gsn_steal];
      if ( chance > 85)
        chance = 85;
    }
    else
      chance = 50;

    if ( ch->level + 5 < victim->level
    ||   victim->position == POS_FIGHTING
    /* A mobile's roll counts too: behind !IS_NPC(ch) it never failed. */
    ||   skill_untrained( ch, chance )
    ||   skill_roll_missed( ch, percent > chance ) )
    {
	/* A victim too far above you is never a matter of luck: say so,
	   rather than a fumble that invites another try. The attempt still
	   costs what an attempt costs -- they noticed. */
	if ( ch->level + 5 < victim->level )
	    act( "$N is far too wary for someone of your experience; $E catches your hand at once.",
		 ch, NULL, victim, TO_CHAR );
	else
	/* A fumble, said a different way each time (owner, 2026-10-13). */
	switch ( number_range( 0, 3 ) )
	{
	case 0:  act( "Your fingers close on nothing, and $N feels the tug.", ch, NULL, victim, TO_CHAR ); break;
	case 1:  act( "Your hand brushes $N's belongings and comes away empty.", ch, NULL, victim, TO_CHAR ); break;
	case 2:  act( "You fumble the lift, and $N turns at the rustle.", ch, NULL, victim, TO_CHAR ); break;
	default: act( "You get your hand in -- and $N's hand closes on your wrist.", ch, NULL, victim, TO_CHAR ); break;
	}
	act( "$n tried to steal from you.\n\r", ch, NULL, victim, TO_VICT    );
	act( "$n tried to steal from $N.\n\r",  ch, NULL, victim, TO_NOTVICT );
	switch(number_range(0,3))
	{
        case 0 :
           snprintf( buf, sizeof(buf), "%s is a lousy thief!", ch->name );
            break;
        case 1 :
           snprintf( buf, sizeof(buf), "%s couldn't rob %s way out of a paper bag!",
                    ch->name,(ch->sex == 2) ? "her" : "his");
            break;
        case 2 :
            snprintf( buf, sizeof(buf), "%s tried to rob me!", ch->name );
            break;
        case 3 :
            snprintf(buf, sizeof(buf), "Keep your hands out of there, %s!", ch->name);
            break;
        }
	do_yell( victim, buf );
	if ( !IS_NPC(ch) )
	{
	    if ( IS_NPC(victim) )
	    {
	        check_improve(ch,gsn_steal,false,2);
		multi_hit( victim, ch, TYPE_UNDEFINED );
	    }
	    else
	    {
		log_string( buf );
		if ( !IS_SET(ch->act, PLR_WANTED) )
		{
		    SET_BIT(ch->act, PLR_WANTED);
		    send_to_char( "*** You are now WANTED!! ***\n\r", ch );
		    save_char_obj( ch );
		}
	    }
	}

	return;
    }

    if(!str_cmp(arg1,"platinum")) {
        long amount;

        amount = victim->new_platinum * number_range(1, 10) / 100;

	if ((amount <= 0) || (query_carry_coins(ch,amount) > can_carry_w(ch))
	||  !can_adjust_coin_balance(ch, amount, TYPE_PLATINUM)) {
	    send_to_char( "You couldn't get any platinum.\n\r", ch );
	    return;
	}

	adjust_coin_balance(ch, amount, TYPE_PLATINUM);
	adjust_coin_balance(victim, -amount, TYPE_PLATINUM);
        snprintf(buf, sizeof(buf), "Bingo! You got %ld platinum coins.\n\r", amount);
	send_to_char(buf,ch);
	check_improve(ch,gsn_steal,true,2);
	return;
    }

    if(!str_cmp(arg1,"gold")) {
        long amount;

        amount = victim->new_gold * number_range(1, 10) / 100;

	if ((amount <= 0) || (query_carry_coins(ch,amount) > can_carry_w(ch))
	||  !can_adjust_coin_balance(ch, amount, TYPE_GOLD)) {
	    send_to_char( "You couldn't get any gold.\n\r", ch );
	    return;
	}

	adjust_coin_balance(ch, amount, TYPE_GOLD);
	adjust_coin_balance(victim, -amount, TYPE_GOLD);
        snprintf(buf, sizeof(buf), "Bingo! You got %ld gold coins.\n\r", amount);
	send_to_char(buf,ch);
	check_improve(ch,gsn_steal,true,2);
	return;
    }

    if(!str_cmp(arg1,"silver")) {
        long amount;

        amount = victim->new_silver * number_range(1, 10) / 100;

	if ((amount <= 0) || (query_carry_coins(ch,amount) > can_carry_w(ch))
	||  !can_adjust_coin_balance(ch, amount, TYPE_SILVER)) {
	    send_to_char( "You couldn't get any silver.\n\r", ch );
	    return;
	}

	adjust_coin_balance(ch, amount, TYPE_SILVER);
	adjust_coin_balance(victim, -amount, TYPE_SILVER);
        snprintf(buf, sizeof(buf), "Bingo! You got %ld silver coins.\n\r", amount);
	send_to_char(buf,ch);
	check_improve(ch,gsn_steal,true,2);
	return;
    }

    if(!str_cmp(arg1,"copper")) {
        long amount;

        amount = victim->new_copper * number_range(1, 10) / 100;

	if ((amount <= 0) || (query_carry_coins(ch,amount) > can_carry_w(ch))
	||  !can_adjust_coin_balance(ch, amount, TYPE_COPPER)) {
	    send_to_char( "You couldn't get any copper.\n\r", ch );
	    return;
	}

	adjust_coin_balance(ch, amount, TYPE_COPPER);
	adjust_coin_balance(victim, -amount, TYPE_COPPER);
        snprintf(buf, sizeof(buf), "Bingo! You got %ld copper coins.\n\r", amount);
	send_to_char(buf,ch);
	check_improve(ch,gsn_steal,true,2);
	return;
    }

    count = 0;
    for(obj = victim->carrying;obj;obj = obj->next_content) {
        if(obj->wear_loc == WEAR_NONE
        && (can_see_obj(ch,obj))
        && is_name(arg1,obj->name)) {
           count = 1;
           break;
        }
    }

    if (count == 0) {
        send_to_char( "You can't find it.\n\r", ch );
        return;
    }

    if(!can_drop_obj( ch, obj )
    ||   IS_SET(obj->extra_flags, ITEM_INVENTORY)
    ||   obj->level > ch->level
    ||   IS_SET(obj->extra_flags2, ITEM2_NOSTEAL ) )
    {
	send_to_char( "You can't pry it away.\n\r", ch );
	return;
    }

    if ( ch->carry_number + get_obj_number( obj ) > can_carry_n( ch ) )
    {
	send_to_char( "You have your hands full.\n\r", ch );
	return;
    }

    if ( query_carry_weight(ch) + get_obj_weight( obj ) > can_carry_w( ch ) )
    {
	send_to_char( "You can't carry that much weight.\n\r", ch );
	return;
    }

    obj_from_char( obj );
    obj_to_char( obj, ch );
    act( "You steal $p from $N.", ch, obj, victim, TO_CHAR );
    check_improve(ch,gsn_steal,true,2);
    return;
}


/*
 * Shopping commands.
 */
static bool object_list_has_vnum( OBJ_DATA *list, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return true;
        if ( obj->contains != NULL && object_list_has_vnum( obj->contains, vnum ) )
            return true;
    }

    return false;
}

CHAR_DATA *find_keeper( CHAR_DATA *ch )
{
    CHAR_DATA *keeper;
    SHOP_DATA *pShop;

    pShop = NULL;
    for ( keeper = ch->in_room->people; keeper; keeper = keeper->next_in_room )
    {
	if ( IS_NPC(keeper) && (pShop = keeper->pIndexData->pShop) != NULL )
	    break;
    }

    if ( pShop == NULL )
    {
	CHAR_DATA *healer;

	for ( healer = ch->in_room->people; healer; healer = healer->next_in_room )
	    if ( IS_NPC(healer) && IS_SET(healer->act, ACT_IS_HEALER) )
		break;
	if ( healer != NULL )
	    send_to_char( "This is a healer, not a shopkeeper -- type HEAL to see their spells.\n\r", ch );
	else
	    send_to_char( "You can't do that here -- there is no shopkeeper.\n\r", ch );
	return NULL;
    }

    /* Hyrule's potion sellers want Princess Zelda's Letter (hyrule.c). */
    if ( hyrule_keeper_refuses( keeper, ch ) )
        return NULL;


    /*
     * Shop hours.
     */
    if ( time_info.hour < pShop->open_hour )
    {
	do_say( keeper, "Sorry, I am closed. Come back later." );
	return NULL;
    }

    if ( time_info.hour > pShop->close_hour )
    {
	do_say( keeper, "Sorry, I am closed. Come back tomorrow." );
	return NULL;
    }

    /*
     * Invisible or hidden people.
     */
    if ( !can_see( keeper, ch ) )
    {
	do_say( keeper, "I don't trade with folks I can't see." );
	/* Say why, or the player checks AFFECTS and guesses (two did, in
	   October 2026). Each is something they can undo. */
	/* In can_see's order, and only a flag the keeper cannot see through:
	   an invisible player in a dark shop was told VISIBLE would fix it,
	   typed VISIBLE, and was refused again. A mobile never sees a ghost
	   or a shadowmeld, whatever its level; a keeper of immortal level
	   sees through the dark and invisibility (can_see's shortcut). */
	if ( IS_AFFECTED2(ch, AFF2_GHOST) )
	    send_to_char( "(You are a ghost. VISIBLE will fix that.)\n\r", ch );
	else if ( IS_AFFECTED2(ch, AFF2_SHADOWMELD) )
	    send_to_char( "(You are melded with the shadows. VISIBLE will fix that.)\n\r", ch );
	else if ( ch->in_room != NULL && room_is_dark( ch->in_room )
	     &&   !IS_IMMORTAL(keeper) && !IS_AFFECTED(keeper, AFF_INFRARED) )
	    send_to_char( "(It is too dark here for the keeper to make you out.)\n\r", ch );
	else if ( IS_AFFECTED(ch, AFF_INVISIBLE) && !IS_IMMORTAL(keeper)
	     &&   !IS_AFFECTED(keeper, AFF_DETECT_INVIS) )
	    send_to_char( "(You are invisible. VISIBLE will fix that.)\n\r", ch );
	else if ( IS_AFFECTED(ch, AFF_HIDE) || IS_AFFECTED2(ch, AFF2_STEALTH) )
	    send_to_char( "(You are hidden. VISIBLE will fix that.)\n\r", ch );
	return NULL;
    }

    return keeper;
}


long get_cost( CHAR_DATA *keeper, OBJ_DATA *obj, bool fBuy )
{
    SHOP_DATA *pShop;
    long cost;
    int num_found;

    if ( obj == NULL || ( pShop = keeper->pIndexData->pShop ) == NULL )
	return 0;

    if ( fBuy )
    {
	cost = obj->cost * pShop->profit_buy  / 100;
    }
    else
    {
	OBJ_DATA *obj2;
	int itype;

	cost = 0;
	for ( itype = 0; itype < MAX_TRADE; itype++ )
	{
	    if ( obj->item_type == pShop->buy_type[itype] )
	    {
		cost = obj->cost * pShop->profit_sell / 100;
		break;
	    }
	}

	/* A broken piece fetches a third. Damage used to cut obj->cost
	   itself, and repair then had to guess what to put back. */
	if ( IS_OBJ_STAT(obj, ITEM_DAMAGED) )
	    cost /= 3;

	num_found = 0;
	for ( obj2 = keeper->carrying; obj2; obj2 = obj2->next_content )
	{
	    if ( obj->pIndexData == obj2->pIndexData )
            {
		num_found++;
            }
	}
	cost /= (num_found+1);
    }

    if ( ( obj->item_type == ITEM_STAFF || obj->item_type == ITEM_WAND )
    &&   obj->value[1] > 0 )
	cost = cost * obj->value[2] / obj->value[1];

    return cost;
}


/*
 * BUY <n> <item> buys up to n, one at a time, through buy_one -- every
 * purchase takes every check a single BUY does, and the first refusal
 * (cannot afford it, cannot carry it, sold out) stops the run. Players
 * bought potions by typing BUY FLY thirteen times running.
 */
#define BUY_MAX_COUNT 50

static bool buy_one( CHAR_DATA *ch, CHAR_DATA *keeper, char *argument );

void do_buy( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char *rest;
    CHAR_DATA *keeper;
    int count = 1;
    int bought = 0;

    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if(argument[0] == '\0') {
	CHAR_DATA *mob;
	bool has_shop = false;
	bool has_healer = false;

	for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
	{
	    if ( !IS_NPC(mob) )
		continue;
	    if ( mob->pIndexData->pShop != NULL )
		has_shop = true;
	    if ( IS_SET(mob->act, ACT_IS_HEALER) )
		has_healer = true;
	}
	if ( !has_shop && has_healer )
	    send_to_char( "This is a healer, not a shopkeeper -- type HEAL to see their spells.\n\r", ch );
	else
	    send_to_char( "Buy what?\n\r", ch );
	return;
    }

    rest = one_argument( argument, arg );
    if ( is_number( arg ) && rest[0] != '\0' )
    {
	/* Bound before converting: is_number takes any run of digits. */
	if ( strlen( arg ) > 3 || !parse_int( arg, 1, 999, &count ) )
	{
	    send_to_char( "Buy how many?\n\r", ch );
	    return;
	}
	count = UMIN( count, BUY_MAX_COUNT );
	argument = rest;
    }

    /* Dungeons phase 2b: Mirabel's gem tray (jeweler.c). */
    if ( dungeon_renown_shop_buy( ch, argument, count ) )  /* renown: Hollis Vane's wares */
	return;
    if ( jeweler_shop_buy( ch, argument, count ) )
	return;

    if(!(keeper = find_keeper(ch)))
	return;

    /* Bought of whom, for the got and coin rows (log/play.tsv). */
    playlog_from( keeper->short_descr );

    while ( bought < count && buy_one( ch, keeper, argument ) )
	bought++;

    /* Trentlin bought twelve potions one BUY at a time (2026-11-21): the
       count BUY takes is said on the third identical purchase, as STASH
       BUY and PRACTICE say theirs. */
    if ( bought == 1 && count == 1 && ch->desc != NULL && ch->desc->repeat == 2 )
	send_to_char( "(Tip: BUY <number> <item> buys several at once.)\n\r", ch );

    if ( bought > 0 && bought < count )
    {
	char buf[MAX_INPUT_LENGTH];

	snprintf( buf, sizeof(buf), "You bought %d of the %d you asked for.\n\r",
		  bought, count );
	send_to_char( buf, ch );
    }
}

/* One purchase. True when something changed hands. */
static bool buy_one( CHAR_DATA *ch, CHAR_DATA *keeper, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    OBJ_DATA *obj;

    long cost;
    int roll;

    obj  = get_obj_carry( keeper, argument );
    cost = alignment_price( ch, keeper, get_cost( keeper, obj, true ), true );

    if(cost <= 0 || !can_see_obj(ch,obj)) {
	act( "$n tells you 'I don't sell that -- try 'list''.",
	    keeper, NULL, ch, TO_VICT );
	return false;
    }

    /* One of each from a black market stock, and one customer at a time
       (blackmarket.c) -- asked first, so a second customer hears he is
       busy rather than what they cannot afford. */
    if ( black_market_buy_refuses( ch, keeper, obj )
    ||   cartographer_buy_refuses( ch, keeper, obj ) )
	return false;

     if(!has_enough_copper(ch, cost)) {
         act( "$n tells you 'You can't afford to buy $p'.",
             keeper, obj, ch, TO_VICT );
         return false;
    }

    if(obj->level > ch->level) {
	act( "$n tells you 'You can't use $p yet'.",
	    keeper, obj, ch, TO_VICT );
        return false;
    }

    if(ch->carry_number + get_obj_number(obj) > can_carry_n(ch)) {
	send_to_char( "You can't carry that many items.\n\r", ch );
	return false;
    }

    if(query_carry_weight(ch) + get_obj_weight(obj) > can_carry_w(ch)) {
	send_to_char( "You can't carry that much weight.\n\r",ch);
	return false;
    }

    /* A full bomb bag, or a bigger bag already bought (hyrule.c). */
    if ( hyrule_buy_refuses( ch, obj ) )
	return false;


    roll = number_percent();
    /* The black market's and cartographer's price is the price. */
    if ( !IS_NPC(ch) && !is_black_market_dealer( keeper )
    &&   !is_cartographer( keeper )
    &&   roll < ch->pcdata->learned[gsn_haggle]) {
	/* Off the price being asked, never off the item's full worth:
	   get_cost has already scaled a part-used wand or staff by its
	   charges, and half the full worth taken off a fraction of it
	   left a negative price -- the purse refused to pay it, the
	   item was handed over anyway, and obj->cost went negative
	   (audit, 2026-10-22). Nothing is ever free. */
	cost -= cost / 2 * roll / 100;
	cost = UMAX( cost, 1L );
    {
        char price_buf[MAX_INPUT_LENGTH];

        format_price( cost, price_buf, sizeof(price_buf) );
        snprintf(buf, sizeof(buf), "You haggle the price down to %s.\n\r",
                 price_buf);
    }
	send_to_char(buf,ch);
	check_improve(ch,gsn_haggle,true,4);
    }

    /* Paid before anything moves: a payment the purse refuses is no sale.
       has_enough_copper above asked the same question of the full price,
       so this refuses only what could not be paid at all. */
    if ( !spend_copper( ch, cost ) )
    {
	act( "$n tells you 'You can't afford to buy $p'.",
	    keeper, obj, ch, TO_VICT );
	return false;
    }
    /* A keeper's purse already at the ceiling cannot hold more; the
       coin is spent either way, so the buyer still gets the item. */
    gain_copper( keeper, cost );

    act( "$n buys $p.", ch, obj, NULL, TO_ROOM );
    act( "You buy $p.", ch, obj, NULL, TO_CHAR );

    if(IS_SET( obj->extra_flags, ITEM_INVENTORY ) )
    {
        if ( obj->item_type == ITEM_MAP && obj->value[0] == MAP_ITEM_AREA )
        {
            OBJ_DATA *copy = map_item_create( get_room_index( obj->value[1] ) );
            if ( copy != NULL )
                obj = copy;
            else
                obj = create_object( obj->pIndexData, -1 * obj->level );
        }
        else
            obj = create_object( obj->pIndexData, -1 * obj->level );
        /* The copy is the buyer's: obj_to_char below clears the shop's
           ITEM_INVENTORY, and a bought item does not crumble when its
           owner dies -- the prison weaponmaster's short sword carries
           ROT_DEATH for the gatekeeper who wields it, not for a buyer. */
        REMOVE_BIT( obj->extra_flags, ITEM_ROT_DEATH );
    }
    else
        obj_from_char( obj );

    if (obj->timer > 0)
        obj-> timer = 0;

    obj_to_char( obj, ch );
    if(cost < obj->cost)
	obj->cost = cost;
    watch_log( ch, "bought %s (vnum %d) for %ld copper from %s",
        obj->short_descr, obj->pIndexData->vnum, cost, keeper->short_descr );
    /* A bigger bomb bag becomes room in yours; bombs join your bombs. */
    hyrule_bought( ch, obj );
    black_market_record( ch, keeper, obj );
    cartographer_record( ch, keeper, obj );
    return true;
}


void do_list( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    {
	CHAR_DATA *keeper;
	OBJ_DATA *obj;
	long cost;
	bool found;
	char arg[MAX_INPUT_LENGTH];
	char price_buf[MAX_INPUT_LENGTH];
	char name_buf[MAX_INPUT_LENGTH];

	/* A Hyrule cave whose keeper keeps no shop says what it offers
	   instead of "You can't do that here" (hyrule.c). */
	if ( hyrule_list_cave( ch ) )
	    return;
	/* Dungeons phase 2b: Mirabel's gem tray (jeweler.c). */
	if ( dungeon_renown_shop_list( ch, argument ) )  /* renown: Hollis Vane's wares */
	    return;
	if ( jeweler_shop_list( ch, argument ) )
	{
	    dungeon_renown_shop_hint( ch );
	    return;
	}
	if ( ( keeper = find_keeper( ch ) ) == NULL )
	    return;
        one_argument(argument,arg);

	found = false;
	for ( obj = keeper->carrying; obj; obj = obj->next_content )
	{
	    if ( obj->wear_loc == WEAR_NONE
	    &&   can_see_obj( ch, obj )
	    &&   ( cost = alignment_price( ch, keeper, get_cost( keeper, obj, true ), true ) ) > 0
	    &&   ( arg[0] == '\0'
 	       ||  is_name(arg,obj->name) ))
	    {
		if ( !found )
		{
		    found = true;
		    send_to_char( "[Lv Price] Item\n\r", ch );
		}

                /* cost is gold; the purse is copper. Say which. */
                format_price( cost, price_buf, sizeof(price_buf) );
                snprintf( buf, sizeof(buf), "[%2d %10s] %s.%s\n\r",
                    obj->level, price_buf,
                    dungeon_item_list_name( ch, obj, obj->short_descr, name_buf,
                                            sizeof(name_buf) ),
                    black_market_bought( ch, keeper, obj )
                        ? "  (you have had yours)"
                        : cartographer_known( ch, keeper, obj )
                            ? "  (already known)" : "");
		send_to_char( buf, ch );
	    }
	}

	if ( !found )
	    send_to_char( "You can't buy anything here.\n\r", ch );

	if ( is_black_market_dealer( keeper ) )
	{
	    act( "$n murmurs, 'One of each to a customer. I won't be here long.'",
		 keeper, NULL, ch, TO_VICT );
	    return;
	}

	if ( is_cartographer( keeper ) )
	{
	    act( "$n taps his folio. 'Fresh charts from across the realm. Pick what you need -- I never stay long.'",
		 keeper, NULL, ch, TO_VICT );
	    return;
	}

	/* The holiday's word from every shopkeeper (holiday.c). */
	holiday_shop_flavour( keeper, ch );
	return;
    }
}


void do_sell( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *keeper;
    OBJ_DATA *obj;
    long cost;
    int roll;

    one_argument( argument, arg );

    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if ( arg[0] == '\0' )
    {
	send_to_char( "Sell what?\n\r", ch );
	return;
    }

    if ( ( keeper = find_keeper( ch ) ) == NULL )
	return;

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	act( "$n tells you 'You don't have that item'.",
	    keeper, NULL, ch, TO_VICT );
	SET_CHAR_REF( ch, reply, keeper );
	return;
    }

    if ( !can_drop_obj( ch, obj ) )
    {
	act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	return;
    }

    /* Gems come out first: a shop never buys them set in a piece. */
    if ( dungeon_has_gems( obj ) )
    {
	act( "$n tells you 'There are stones set in $p: have the jeweler unsocket "
	     "them first.'", keeper, obj, ch, TO_VICT );
	return;
    }

    if (!can_see_obj(keeper,obj))
    {
	act("$n doesn't see what you are offering.",keeper,NULL,ch,TO_VICT);
	return;
    }

    /* won't buy rotting goods */
    if ( obj->timer || ( cost = alignment_price( ch, keeper, get_cost( keeper, obj, false ), false ) ) <= 0 )
    {
	act( "$n looks uninterested in $p.", keeper, obj, ch, TO_VICT );
	return;
    }

    /* cost is copper and new_gold is a count of gold coins, so this
       compared two different units and read only one pile of the
       keeper's purse. */
    if ( !has_enough_copper( keeper, cost ) )
    {
	act("$n tells you 'I'm afraid I don't have enough gold to buy $p.",
	    keeper,obj,ch,TO_VICT);
	return;
    }

    /* haggle */
    roll = number_percent();
    if (!IS_NPC(ch) && roll < ch->pcdata->learned[gsn_haggle])
    {
        /* What it is worth now: a part-used wand or staff by the charges
           left, as get_cost prices it. The haggle's gain is a share of
           that, not of the full worth, the same rule BUY keeps (audit,
           2026-10-22). */
        long worth = obj->cost;

        if ( ( obj->item_type == ITEM_STAFF || obj->item_type == ITEM_WAND )
        &&   obj->value[1] > 0 )
            worth = worth * obj->value[2] / obj->value[1];

        send_to_char("You haggle with the shopkeeper.\n\r",ch);
        cost += worth / 2 * roll / 100;
        cost = UMIN(cost,95 * get_cost(keeper,obj,true) / 100);
        /* Never above what the thing is worth. Every shop sells at its
           worth or more, so a sale above it was a loop: buy at one shop,
           haggle at a dearer one, repeat (found in review, 2026-10-21 --
           the alignment discount added shops selling at worth). */
        cost = UMIN( cost, worth );
        {
            /* What the keeper can actually pay, across every
               denomination -- this compared against his gold coins
               alone, which ignored the rest of his purse. */
            long purse;

            if ( !coins_to_copper_checked( keeper, &purse ) )
                purse = 0;
            cost = UMAX( 0L, UMIN( cost, purse ) );
        }
        check_improve(ch,gsn_haggle,true,4);
    }
    if (query_carry_copper(ch, cost) > can_carry_w(ch))
    {
	act("$n tells you 'You cannot safely carry that many coins.'",
	    keeper, NULL, ch, TO_VICT);
	return;
    }

    /* The coin changes hands before the item does, and either refusal
       ends the sale with nothing moved. */
    if ( !spend_copper( keeper, cost ) )
    {
	act("$n tells you 'I'm afraid I don't have enough gold to buy $p.",
	    keeper,obj,ch,TO_VICT);
	return;
    }
    if ( !gain_copper( ch, cost ) )
    {
	gain_copper( keeper, cost );
	act("$n tells you 'You cannot safely carry that many coins.'",
	    keeper, NULL, ch, TO_VICT);
	return;
    }

    act( "$n sells $p.", ch, obj, NULL, TO_ROOM );
    {
        char price_buf[MAX_INPUT_LENGTH];

        format_price( cost, price_buf, sizeof(price_buf) );
        snprintf( buf, sizeof(buf), "You sell $p for %s.", price_buf );
    }
    act( buf, ch, obj, NULL, TO_CHAR );
    watch_log( ch, "sold %s (vnum %d) for %ld copper to %s",
        obj->short_descr, obj->pIndexData->vnum, (long)cost, keeper->short_descr );

    if ( obj->item_type == ITEM_TRASH )
    {
	extract_obj( obj );
    }
    else
    {
	obj_from_char( obj );
        obj->timer = (int16_t)number_range(50,100);
	obj_to_char( obj, keeper );
    }

    return;
}


void do_value( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *keeper;
    OBJ_DATA *obj;
    long cost;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Value what?\n\r", ch );
	return;
    }

    if ( ( keeper = find_keeper( ch ) ) == NULL )
	return;

    if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
    {
	act( "$n tells you 'You don't have that item'.",
	    keeper, NULL, ch, TO_VICT );
	SET_CHAR_REF( ch, reply, keeper );
	return;
    }

    if (!can_see_obj(keeper,obj))
    {
        act("$n doesn't see what you are offering.",keeper,NULL,ch,TO_VICT);
        return;
    }

    if ( !can_drop_obj( ch, obj ) )
    {
	act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	return;
    }

    if ( ( cost = alignment_price( ch, keeper, get_cost( keeper, obj, false ), false ) ) <= 0 )
    {
	act( "$n looks uninterested in $p.", keeper, obj, ch, TO_VICT );
	return;
    }

    {
        char price_buf[MAX_INPUT_LENGTH];

        format_price( cost, price_buf, sizeof(price_buf) );
        snprintf( buf, sizeof(buf),
                  "$n tells you 'I'll give you %s for $p'.", price_buf );
    }
    act( buf, keeper, obj, ch, TO_VICT );
    SET_CHAR_REF( ch, reply, keeper );

    return;
}
/* code be Eclipse <chuckle> */
void do_bounce( OBJ_DATA *obj )
{

    bool found = false;
    CHAR_DATA *victim;
    CHAR_DATA *rch;
    char *message;
    MOB_INDEX_DATA *pMobIndex;
    ROOM_INDEX_DATA *pRoomIndex;
    char buf[MAX_STRING_LENGTH];
    LIST_ITERATOR iter;

	if( obj->carried_by != NULL )
	  {
	   message = "$p vanishes into another plane!";
	   act( message, obj->carried_by, obj, NULL, TO_CHAR );
	  }

	if ( obj->in_room != NULL
	&& ( rch = obj->in_room->people ) != NULL )
	 {
		message = "$p vanishes into another plane!";
		act( message, rch, obj, NULL, TO_ROOM );
		act( message, rch, obj, NULL, TO_CHAR );
	 }


    if ( number_percent () < 90 )
	 {
            {
                int do_attempts;
                for ( do_attempts = 0; do_attempts < 200 && !found; do_attempts++ )
                {
                    int mob_attempts;
                    for ( mob_attempts = 0; mob_attempts < 200; mob_attempts++ )
                    {
                        pMobIndex = random_mob_index( );
                        if ( pMobIndex != NULL )
                            break;
                    }
                    if ( pMobIndex == NULL )
                        break;

                    FOR_EACH_CHARACTER( iter, victim )
                    {
                        /* Not into a dungeon run (its floor is freed with
                           the run), a pet's or a charmie's pack (a
                           master's), or a protected mobile's -- a
                           shopkeeper sells it, a wanderer carries it out
                           of reach (review, Dec 4, 2026). */
                        if ( IS_NPC(victim)
                        &&   victim->in_room != NULL
                        &&   (pMobIndex == victim->pIndexData )
                        &&   !dungeon_creature( victim )
                        &&   !dungeon_room( victim->in_room )
                        &&   !IS_SET(victim->act, ACT_PET)
                        &&   !IS_AFFECTED(victim, AFF_CHARM)
                        &&   !is_protected_npc( victim ) )
                        {
                            found = true;
                            break;
                        }
                    }
                }
            }

/* Bug fix (Eclipse): if no matching mob found, victim is uninitialized;
   fall through to random-room drop instead of using garbage pointer. */
	   if ( found )
	   {
		   if ( obj->carried_by != NULL )
		   { obj_from_char( obj ); obj_to_char(obj, victim); }
		   else if ( obj->in_obj != NULL )
		   { obj_from_obj( obj ); obj_to_char( obj, victim ); }
		   else if ( obj->in_room != NULL )
		   { obj_from_room( obj ); obj_to_char( obj, victim ); }
		   obj->level = victim->level;
	   }
	   else
	   {
		   /* random_scatter_room: never a private, staff or pocket
		      room, as random_room_index could give (review, Dec 4,
		      2026). */
		   ROOM_INDEX_DATA *fb_room = random_scatter_room( NULL );
		   if (fb_room == NULL) fb_room = get_room_index(ROOM_VNUM_TEMPLE);
		   if (obj->carried_by != NULL) obj_from_char(obj);
		   else if (obj->in_obj != NULL) obj_from_obj(obj);
		   else if (obj->in_room != NULL) obj_from_room(obj);
		   obj_to_room(obj, fb_room);
		   obj->level = 0;
	   }
	 }
    else
	 {
	  /* As above: random_scatter_room's rooms only. */
	  pRoomIndex = random_scatter_room( NULL );
	  if ( pRoomIndex == NULL )
	      pRoomIndex = get_room_index( ROOM_VNUM_TEMPLE );

		if( obj->in_obj != NULL )
		{
		obj_from_obj ( obj );
		obj_to_room( obj, pRoomIndex );
		}
	   else if ( obj->carried_by != NULL )
		{
		obj_from_char( obj );
		obj_to_room(obj, pRoomIndex);
		}
	   else if( obj->in_room != NULL)
		{
		obj_from_room( obj );
		obj_to_room( obj, pRoomIndex );
		}
            snprintf(buf, sizeof(buf), "A %s materializes from out of nowhere!", obj->short_descr);
            send_to_room(buf,pRoomIndex->vnum);
	   obj->level = 0;
	 }

	 if(IS_SET(obj->extra_flags, ITEM_TPORT) )
           obj->timer = (int16_t)(20 + dice(2,10));
	 else
	   obj->timer = 150;
return;
}


enum puzzle_manipulation_type
{
    PUZZLE_BURN = 11,
    PUZZLE_BOMB = 12,
    PUZZLE_PLAY = 13,
    PUZZLE_FEED = 14
};

#define PUZZLE_CURRENT_ROOM 9

/*
 * is_name matches keyword prefixes, so asking it for "bomb" also accepts
 * anything keyworded "bomber" -- Trinidad's Boob Bomber, for one.  A puzzle
 * tool has to own the whole keyword, not merely start with it.
 */
static bool puzzle_tool_has_keyword( const OBJ_DATA *obj, const char *keyword )
{
    char list[MAX_STRING_LENGTH];
    char name[MAX_INPUT_LENGTH];
    char *list_ptr;

    if ( obj->name == NULL )
        return false;

    toc_strlcpy( list, obj->name, sizeof(list) );
    list_ptr = list;
    for ( ; ; )
    {
        list_ptr = one_argument( list_ptr, name );
        if ( name[0] == '\0' )
            return false;
        if ( !str_cmp( keyword, name ) )
            return true;
    }
}

static OBJ_DATA *find_carried_puzzle_tool( CHAR_DATA *ch, const char *keyword,
                                           int item_type )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( puzzle_tool_has_keyword( obj, keyword )
        &&   ( item_type < 0 || obj->item_type == item_type ) )
            return obj;
    }

    return NULL;
}

/* The exit a puzzle opens, or NULL. */
static EXIT_DATA *puzzle_exit( CHAR_DATA *ch, OBJ_DATA *obj, ROOM_INDEX_DATA **room_out )
{
    ROOM_INDEX_DATA *room;
    EXIT_DATA *pexit;

    room = obj->value[4] == PUZZLE_CURRENT_ROOM
         ? ch->in_room : get_room_index( obj->value[1] );
    if ( room == NULL || obj->value[2] < 0 || obj->value[2] > 5
    ||   ( pexit = room->exit[obj->value[2]] ) == NULL
    ||   pexit->u1.to_room == NULL )
        return NULL;
    *room_out = room;
    return pexit;
}

/* Whether a creature in the room is one a sound puzzle (value[4] 1) acts on. */
static bool puzzle_sound_victim( CHAR_DATA *ch, OBJ_DATA *obj, CHAR_DATA *victim )
{
    if ( !IS_NPC(victim) || victim == ch )
        return false;
    if ( obj->value[1] == 0 && obj->value[2] > 0
    &&   (victim->pIndexData == NULL
       || victim->pIndexData->vnum != obj->value[2]) )
        return false;
    return true;
}

/*
 * Whether the puzzle would do something, saying why not when it would
 * not, and changing nothing. BOMB asks this before it spends a bomb, so a
 * solved or broken puzzle costs nothing, and opens it only once a bomb is
 * spent (review, 2026-10-22: it opened the wall first and never checked
 * the bomb was there to spend).
 */
static bool puzzle_manipulation_ready( CHAR_DATA *ch, OBJ_DATA *obj )
{
    ROOM_INDEX_DATA *room;
    CHAR_DATA *victim;

    if ( obj->value[3] == 2 )
    {
        send_to_char( "That puzzle has already been solved.\n\r", ch );
        return false;
    }
    if ( obj->value[1] != 0 || obj->value[4] == PUZZLE_CURRENT_ROOM )
    {
        if ( puzzle_exit( ch, obj, &room ) == NULL )
        {
            send_to_char( "Nothing seems to happen.\n\r", ch );
            return false;
        }
        return true;
    }
    if ( obj->value[4] == 1 )
        for ( victim = ch->in_room->people; victim != NULL; victim = victim->next_in_room )
            if ( puzzle_sound_victim( ch, obj, victim ) )
                return true;
    send_to_char( "Nothing seems to happen.\n\r", ch );
    return false;
}

static bool trigger_puzzle_manipulation( CHAR_DATA *ch, OBJ_DATA *obj )
{
    ROOM_INDEX_DATA *room;
    EXIT_DATA *pexit;
    EXIT_DATA *reverse;
    CHAR_DATA *victim;
    bool changed = false;
    int shrink;

    if ( !puzzle_manipulation_ready( ch, obj ) )
        return false;

    if ( obj->value[1] != 0 || obj->value[4] == PUZZLE_CURRENT_ROOM )
    {
        pexit = puzzle_exit( ch, obj, &room );

        REMOVE_BIT( pexit->exit_info, EX_CLOSED );
        REMOVE_BIT( pexit->exit_info, EX_LOCKED );
        REMOVE_BIT( pexit->exit_info, EX_SECRET );

        reverse = pexit->u1.to_room->exit[rev_dir[obj->value[2]]];
        if ( reverse != NULL && reverse->u1.to_room == room )
        {
            REMOVE_BIT( reverse->exit_info, EX_CLOSED );
            REMOVE_BIT( reverse->exit_info, EX_LOCKED );
            REMOVE_BIT( reverse->exit_info, EX_SECRET );
        }
        changed = true;
        hylog_seal( ch, obj );          /* log/hyrule.tsv */
    }

    if ( obj->value[4] == 1 )
    {
        for ( victim = ch->in_room->people; victim != NULL;
              victim = victim->next_in_room )
        {
            if ( !puzzle_sound_victim( ch, obj, victim ) )
                continue;

            /* A digdogger shrinks as the Recorder makes it, marked so a
               blade can bite; this branch used to take its third and
               leave every blow bouncing (playtest, 2026-11-13). */
            shrink = hyrule_digdogger_shrink( victim );
            if ( shrink != 0 )
            {
                if ( shrink > 0 )
                    changed = true;
                continue;
            }
            victim->hit = UMAX( 1, victim->hit / 3 );
            act( "$n shudders as the sound tears through $s defenses!",
                 victim, NULL, NULL, TO_ROOM );
            act( "The sound tears through your defenses!",
                 victim, NULL, NULL, TO_CHAR );
            changed = true;
        }
    }

    if ( !changed )
    {
        send_to_char( "Nothing seems to happen.\n\r", ch );
        return false;
    }

    obj->value[3] = 2;
    return true;
}

static OBJ_DATA *get_puzzle_target( CHAR_DATA *ch, char *argument,
                                    int puzzle_type )
{
    OBJ_DATA *obj;

    if ( argument[0] == '\0' )
        return NULL;

    obj = get_obj_here( ch, argument );
    if ( obj == NULL || obj->item_type != ITEM_MANIPULATION
    ||   obj->value[0] != puzzle_type )
        return NULL;

    return obj;
}

void do_burn( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *target;
    OBJ_DATA *candle;
    CHAR_DATA *victim;

    if ( argument[0] == '\0' )
    {
        send_to_char( "Burn what?\n\r", ch );
        return;
    }

    target = get_puzzle_target( ch, argument, PUZZLE_BURN );
    victim = target == NULL ? get_char_room( ch, argument ) : NULL;
    if ( target == NULL && victim == NULL )
    {
        send_to_char( "You find nothing there that a candle can burn.\n\r", ch );
        return;
    }

    /*
     * The help text promises a *lit* candle, which means one held in the
     * light slot with fuel left -- not merely a candle somewhere in the pack.
     */
    candle = get_eq_char( ch, WEAR_LIGHT );
    if ( candle == NULL
    ||   candle->item_type != ITEM_LIGHT
    ||   !puzzle_tool_has_keyword( candle, "candle" )
    ||   candle->value[2] == 0 )
    {
        send_to_char( "You need a lit candle in hand to do that.\n\r", ch );
        return;
    }

    /* BURN <enemy>: the candle's flame as a weapon (hyrule.c). */
    if ( victim != NULL )
    {
        hyrule_burn_creature( ch, victim, candle );
        return;
    }

    if ( trigger_puzzle_manipulation( ch, target ) )
    {
        act( "You touch $p with the candle flame, revealing a hidden passage!",
             ch, target, NULL, TO_CHAR );
        act( "$n burns away $p, revealing a hidden passage!",
             ch, target, NULL, TO_ROOM );
        if ( IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_BURN_BUSH, true );
        extract_obj( target );
    }
}

/*
 * The bomb puzzle in the room whose sealed way `argument` names, by its
 * direction or by a word of the way's keyword: BOMB ROCK at Spectacle
 * Rock, whose way down answers to rock, boulder, left and the rest (play
 * log, 2026-11-13: twenty tries at the left rock found nothing). The
 * generator gives an overworld seal the words its room describes it by.
 * Changes nothing; NULL when no seal answers.
 */
static OBJ_DATA *bomb_puzzle_for_way( CHAR_DATA *ch, const char *argument )
{
    OBJ_DATA *obj;
    ROOM_INDEX_DATA *room;
    EXIT_DATA *pexit;
    int door;

    if ( ch->in_room == NULL || argument[0] == '\0' )
        return NULL;
    door = door_direction_word( argument );
    for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
    {
        if ( obj->item_type != ITEM_MANIPULATION || obj->value[0] != PUZZLE_BOMB
        ||   !can_see_obj( ch, obj ) )
            continue;
        if ( ( pexit = puzzle_exit( ch, obj, &room ) ) == NULL || room != ch->in_room )
            continue;
        if ( door == obj->value[2]
        ||   ( pexit->keyword != NULL && pexit->keyword[0] != '\0'
            && is_name( argument, pexit->keyword ) ) )
            return obj;
    }
    return NULL;
}

/*
 * BOMB. Bombs are Hyrule's (four to a purchase, hyrule.c) and each blast
 * uses one, as on the NES: a cracked wall or rock opens to one, and at a
 * creature it is a blast of fire -- Dodongo swallows it and loses a
 * quarter of his health, and the fourth finishes him. The lag is paid inside hyrule_bomb_creature, before the
 * blow; the puzzle path deals no damage.
 */
void do_bomb( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *target;
    CHAR_DATA *victim;

    if ( argument[0] == '\0' )
    {
        send_to_char( "Bomb what?\n\r", ch );
        return;
    }

    target = get_puzzle_target( ch, argument, PUZZLE_BOMB );
    if ( target == NULL )
    {
        victim = get_char_room( ch, argument );
        if ( victim != NULL )
        {
            hyrule_bomb_creature( ch, victim );
            return;
        }
        /* Then the sealed way itself, by what the room calls it. */
        target = bomb_puzzle_for_way( ch, argument );
    }
    if ( target == NULL )
    {
        send_to_char( "You find no cracked surface to bomb there.\n\r", ch );
        return;
    }

    /* The puzzle first, changing nothing; then a bomb, spent; only then
       the wall. A refused puzzle costs no bomb, and no bomb opens nothing. */
    if ( !puzzle_manipulation_ready( ch, target ) )
        return;
    if ( hyrule_no_bomb_to_use( ch ) )
        return;
    if ( !hyrule_use_bomb( ch ) )
    {
        send_to_char( "You fumble for a bomb and find none.\n\r", ch );
        return;
    }

    if ( trigger_puzzle_manipulation( ch, target ) )
    {
        if ( IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_BOMB_WALL, true );
        act( "You set a bomb beside $p and dive aside. The blast opens a passage!",
             ch, target, NULL, TO_CHAR );
        act( "$n bombs $p, and the blast opens a passage!",
             ch, target, NULL, TO_ROOM );
        extract_obj( target );
    }
}

/*
 * USE <item> [target]: the verb for whatever it is. Players coming from
 * other games type USE first -- "use bomb" in a Hyrule dungeon, October
 * 2026 -- and every one of these verbs already exists; USE only finds the
 * item and hands the line to the right one, so nothing here can do what
 * the verb itself would refuse.
 */
void do_use( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char line[MAX_INPUT_LENGTH * 2];
    char *rest;
    OBJ_DATA *obj = NULL;

    rest = one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "Use what?  USE <item> [target] eats, drinks, quaffs, recites, "
                      "zaps, wears or plays it, whichever it is.\n\r", ch );
        return;
    }

    /* Bombs are counted, not carried one by one -- but USE BOMB BAG is
       the bag, not a bomb thrown at something called "bag", and the bag
       is what the whole line names, not whatever "bomb" finds first. */
    if ( !str_prefix( arg, "bombs" ) && strlen( arg ) >= 3 && rest[0] != '\0'
    &&   ( ( obj = get_obj_carry( ch, argument ) ) != NULL
    ||     ( obj = get_obj_wear( ch, argument ) ) != NULL ) )   /* a held bag too */
    {
        toc_strlcpy( arg, argument, sizeof(arg) );
        rest = arg + strlen( arg );     /* nothing after the whole name */
    }
    else if ( !str_prefix( arg, "bombs" ) && strlen( arg ) >= 3 )
    {
        if ( rest[0] == '\0' )
        {
            send_to_char( "Bomb what?  BOMB <a cracked wall, or a foe>.\n\r", ch );
            return;
        }
        do_bomb( ch, rest );
        return;
    }

    if ( obj == NULL
    &&   ( obj = get_obj_carry( ch, arg ) ) == NULL
    &&   ( obj = get_obj_wear( ch, arg ) ) == NULL )
    {
        /* Something in the room: a fountain to drink from, a portal. */
        if ( ( obj = get_obj_list( ch, arg, ch->in_room->contents ) ) != NULL )
        {
            if ( obj->item_type == ITEM_FOUNTAIN )
            {
                do_drink( ch, arg );
                return;
            }
            if ( obj->item_type == ITEM_PORTAL )
            {
                /* ENTER is a standing command and USE is a resting one:
                   without this, USE PORTAL was a flee with no roll. */
                if ( ch->position == POS_FIGHTING || ch->fighting != NULL )
                {
                    send_to_char( "No way!  You are still fighting!\n\r", ch );
                    return;
                }
                if ( ch->position < POS_STANDING )
                {
                    send_to_char( "Better stand up first.\n\r", ch );
                    return;
                }
                do_enter( ch, arg );
                return;
            }
            act( "You can't think how to use $p.  LOOK at it, or at the room, for a clue.",
                 ch, obj, NULL, TO_CHAR );
            return;
        }
        send_to_char( "You don't have that.\n\r", ch );
        return;
    }

    if ( is_name( "recorder", obj->name ) || is_name( "whistle", obj->name )
    ||   is_name( "ocarina", obj->name ) )
    {
        do_play( ch, argument );
        return;
    }
    if ( obj->item_type == ITEM_LIGHT && is_name( "candle", obj->name )
    &&   rest[0] != '\0' )
    {
        do_burn( ch, rest );
        return;
    }

    switch ( obj->item_type )
    {
    case ITEM_POTION:
        do_quaff( ch, arg );
        return;
    case ITEM_SCROLL:
        do_recite( ch, argument );
        return;
    case ITEM_PILL:
    case ITEM_FOOD:
        do_eat( ch, arg );
        return;
    case ITEM_DRINK_CON:
        do_drink( ch, arg );
        return;
    case ITEM_WAND:
    case ITEM_STAFF:
        /* A spare in the pack is found before the one held: use that one. */
        if ( obj->wear_loc != WEAR_HOLD )
        {
            OBJ_DATA *held = get_eq_char( ch, WEAR_HOLD );

            if ( held != NULL && held->item_type == obj->item_type
            &&   is_name( arg, held->name ) )
                obj = held;
        }
        if ( obj->wear_loc != WEAR_HOLD )
        {
            act( "Hold $p first, then use it.", ch, obj, NULL, TO_CHAR );
            return;
        }
        if ( obj->item_type == ITEM_WAND )
            do_zap( ch, rest );
        else
            do_brandish( ch, "" );
        return;
    case ITEM_KEY:
        send_to_char( "A key works by itself: UNLOCK the door or chest it fits.\n\r", ch );
        return;
    case ITEM_CONTAINER:
        snprintf( line, sizeof(line), "in %s", arg );
        do_look( ch, line );
        return;
    default:
        break;
    }

    if ( obj->wear_loc == WEAR_NONE
    &&   ( obj->wear_flags & ~ITEM_TAKE ) != 0 )
    {
        do_wear( ch, arg );
        return;
    }
    act( "You can't think how to use $p.  LOOK at it for a clue.", ch, obj, NULL, TO_CHAR );
}

void do_play( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *instrument;
    OBJ_DATA *target;
    char arg[MAX_INPUT_LENGTH];

    /* PLAY RECORDER [level]: the instrument, then where the whirlwind
       should go (hyrule_play_recorder). BLOW is the same command. */
    argument = one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "Play what?\n\r", ch );
        return;
    }

    instrument = get_obj_carry( ch, arg );
    if ( instrument == NULL )
        instrument = get_obj_wear( ch, arg );
    if ( instrument == NULL
    || ( !is_name( "recorder", instrument->name )
      && !is_name( "whistle", instrument->name )
      && !is_name( "ocarina", instrument->name ) ) )
    {
        send_to_char( "You are not carrying an instrument that can play that melody.\n\r", ch );
        return;
    }

    /* In Hyrule the tune is the Recorder's own, from Level 5's cellar: any
       whistle with "recorder" in its name will not drain the lake. */
    if ( IS_HYRULE_ROOM_VNUM(ch->in_room->vnum)
    &&   ( instrument->pIndexData == NULL
        || instrument->pIndexData->vnum != OBJ_VNUM_HYRULE_RECORDER ) )
    {
        send_to_char( "Nothing in Hyrule answers that tune. It wants the Recorder itself.\n\r", ch );
        return;
    }

    for ( target = ch->in_room->contents; target != NULL;
          target = target->next_content )
    {
        if ( target->item_type == ITEM_MANIPULATION
        &&   target->value[0] == PUZZLE_PLAY )
            break;
    }

    /* A puzzle that wants the tune always gets it, PLAY RECORDER <level>
       included; anywhere else the level picks the whirlwind's dungeon
       (owner, 2026-10-04). */
    act( "You play $p, and an ancient melody fills the room.",
         ch, instrument, NULL, TO_CHAR );
    act( "$n plays $p, and an ancient melody fills the room.",
         ch, instrument, NULL, TO_ROOM );

    if ( target == NULL )
    {
        /* No lake: it shrinks Digdogger, or calls the whirlwind. */
        if ( !IS_HYRULE_ROOM_VNUM(ch->in_room->vnum) || !hyrule_play_recorder( ch, argument ) )
            send_to_char( "The melody fades without an answer.\n\r", ch );
        return;
    }

    if ( trigger_puzzle_manipulation( ch, target ) )
    {
        /* The lake's puzzle opens a way (value[1] names the room); the
           den's shrinks Digdogger and opens nothing (review, 2026-11-13:
           playing in the den earned "Drain the lake"). */
        if ( IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) && target->value[1] != 0 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_DRAIN_LAKE, true );
        extract_obj( target );
    }
}

void do_feed( CHAR_DATA *ch, char *argument )
{
    OBJ_DATA *target;
    OBJ_DATA *bait;

    if ( argument[0] == '\0' )
    {
        send_to_char( "Feed whom?\n\r", ch );
        return;
    }

    target = get_puzzle_target( ch, argument, PUZZLE_FEED );
    bait = find_carried_puzzle_tool( ch, "bait", ITEM_FOOD );
    if ( target == NULL )
    {
        /* FEED BAIT with no hungry Goriya: set it down and the room's
           enemies turn to it (hyrule.c). The bait is kept. */
        if ( bait != NULL && is_name( argument, "bait" ) )
        {
            if ( hyrule_set_bait( ch, bait ) )
                achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_BAIT_CALM, true );
            return;
        }
        send_to_char( "Nobody here seems interested in your provisions.\n\r", ch );
        return;
    }

    if ( bait == NULL )
    {
        send_to_char( "You need food suitable for bait.\n\r", ch );
        return;
    }

    if ( trigger_puzzle_manipulation( ch, target ) )
    {
        if ( IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_FEED_GORIYA, true );
        act( "You offer $p. The hungry guardian devours it and steps aside.",
             ch, bait, NULL, TO_CHAR );
        act( "$n feeds the hungry guardian, who steps aside.",
             ch, NULL, NULL, TO_ROOM );
        extract_obj( bait );
        extract_obj( target );
    }
}

/*
 * Whether a CLIMB, CRAWL or JUMP that carries ch into dest is refused,
 * saying why. They are ways into a room like any other, and they asked
 * nothing: a ladder made a third person in a private room, and a crawl
 * escaped a fight that NORTH had just refused (audit, 2026-10-22). These
 * are the questions ENTER asks of a portal, plus the fight, asked before
 * anything is said or moved.
 */
static bool manipulate_move_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *dest )
{
    if ( dest == NULL )
    {
	send_to_char( "The way seems to lead nowhere.\n\r", ch );
	return true;
    }

    if ( dest->vnum != ROOM_VNUM_JAIL && jail_refuses( ch ) )
	return true;

    if ( ch->fighting != NULL )
    {
	send_to_char( "No way!  You are still fighting!\n\r", ch );
	return true;
    }

    if ( !can_enter_private_room( ch, dest ) )
    {
	send_to_char( "That room is private right now.\n\r", ch );
	return true;
    }

    if ( hyrule_gate_refuses( ch, ch->in_room, dest ) )
	return true;

    if ( !IS_NPC(ch) && !is_staff( ch )
    &&   ( !can_see_room( ch, dest ) || travel_spell_refuses( ch, dest )
	 || newbie_room_refuses( ch, dest ) ) )
    {
	send_to_char( "Something on the far side turns you back.\n\r", ch );
	return true;
    }

    return false;
}

void do_manipulate( CHAR_DATA *ch, char *argument )
{

  char arg[MAX_INPUT_LENGTH];
  char buf[MAX_STRING_LENGTH];
  ROOM_INDEX_DATA *to_room = NULL;
  CHAR_DATA *gch = NULL;
  CHAR_DATA *gch_next = NULL;
  EXIT_DATA *pexit;
  EXIT_DATA *pexit_rev;
  CHAR_DATA *rch = NULL;
  CHAR_DATA *bottled = NULL;
  OBJ_DATA *obj, *find_obj;
  bool found = false;
  int which_trap = 0;
  LIST_ITERATOR iter;

   manipulation_argument( argument, arg );

   if ( arg[0] == '\0' )
   {
     send_to_char( "Huh?\n\r", ch );
     return;
   }

   if ( ( obj = get_manipulation_here( ch, arg ) ) == NULL )
	{ act( "I see no $T here.", ch, NULL, arg, TO_CHAR ); return; }

   if( obj->item_type != ITEM_MANIPULATION )
   {
      act( "You can't do that to the $T.", ch, NULL, arg, TO_CHAR );
      return;
   }

   if ( obj->pIndexData != NULL && obj->pIndexData->vnum == 30564
   &&   !object_list_has_vnum( ch->carrying, 30276 ) )
   {
      send_to_char( "The stone will not move without the Power Bracelet.\n\r", ch );
      return;
   }

   /* Climbing, crawling and jumping carry the character to value[1]:
      the room rules come first, before any "You climb up..." is said. */
   if ( ( obj->value[0] >= 6 && obj->value[0] <= 8 )
   ||   ( obj->value[0] == 9 && obj->value[2] >= 1 && obj->value[2] <= 5 ) )
   {
      if ( manipulate_move_refuses( ch, get_room_index( obj->value[1] ) ) )
         return;
   }

   switch( obj->value[0] )
   {
      case 1:    /* flip */

	if( obj->value[3] == 1)
	{
	  act("You flip $T into the down position.",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n flips $T into the down posiiton.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  obj->value[3] = 2;
	}
	else if( obj->value[3] == 2)
	{
	  act("You flip $T into the up position.",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n flips $T into the up posiiton.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  obj->value[3] = 1;
	}
      break;
      case 2:    /* Move */

	  act("You move $T.",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n moves $T.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	break;
      case 3:    /* Pull */

	if( obj->value[3] == 1)
	{
	  act("You pull up on $T.",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n pull up on $T.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  obj->value[3] = 2;
	}
	else if( obj->value[3] == 2)
	{
	  act("You push down on $T.",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n pushes $T down.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  obj->value[3] = 1;
	}
      break;
      case 4:    /* Push */

	  act("You push $T.",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n pushes $T.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
      break;
      case 5:    /* Turn */

	if( obj->value[3] == 1)
	{
	  act("You turn $T to the on position.",ch,NULL,
	       obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n turns $T to the on position.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  obj->value[3] = 2;
	}
	else if( obj->value[3] == 2)
	{
	  act("You turn $T to the off position.",ch,NULL,
	       obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n turn $T to the off position.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  obj->value[3] = 1;
	}
      break;
      case 6:  /* up */
	  act("You climb up $T, and find yourself in another room.",ch,
	    NULL,  obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n climbs up $T and disappears into darkness.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  {
	    ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	    if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	    char_from_room( ch );
	    char_to_room( ch, dest );
	    do_look(ch,"auto");
	  }
	  act("$n climbs up a $T and stands before you.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
      return;
      case 7:  /* down */
	  act("You climb down $T, and find yourself in another room.",ch,
	    NULL,  obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n climbs down $T and disappears into darkness.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	  {
	    ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	    if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	    char_from_room( ch );
	    char_to_room( ch, dest );
	    do_look(ch,"auto");
	  }
	  act("$n climbs down $T and stands before you.", ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
      return;
      case 8: /* crawl */
	  act("You crawl thru $T, and find yourself in another room.",ch,
	   NULL, obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	  act("$n crawls thru $T, and dissapears into darkness.",ch, NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM);
	  {
	    ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	    if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	    char_from_room( ch );
	    char_to_room( ch, dest );
	    do_look(ch,"auto");
	  }
	  act("$n crawls out of $T, gets up and dusts themself off",ch,NULL,
	      obj->short_descr ? obj->short_descr : obj->name, TO_ROOM);
	  return;
      case 9: /* jump */

	if( obj->value[2] == 1 ) /* down */
	{
	    act("You jump down $T, and find yourself in another room.",ch,
		 NULL, obj->short_descr ? obj->short_descr : obj->name, TO_CHAR);
	    act("$n jumps down $T and dissapears below.",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	    {
	        ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	        if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	        char_from_room( ch );
	        char_to_room( ch, dest );
	        do_look(ch,"auto");
	    }
	    act("$n plummets in from above and lands with a WHUMP!.",ch,
		 NULL, NULL, TO_ROOM );
	}
	else if( obj->value[2] == 2 ) /* up */
	{
	    act("With a mighty leap you jump up $T!",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_CHAR );
	    act("$n takes a running start and jumps high into the air up $T.",
		 ch,NULL, obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	    {
	        ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	        if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	        char_from_room( ch );
	        char_to_room( ch, dest );
	        do_look(ch,"auto");
	    }
	    act("$n jumps up $T from below!",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM);
	}
	else if( obj->value[2] == 3 ) /* over */
	{
	    act("You take a running start and jump over $T!",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_CHAR );
	    act("$n takes a running start and jumps over $T!",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	    {
	        ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	        if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	        char_from_room( ch );
	        char_to_room( ch, dest );
	        do_look(ch,"auto");
	    }
	    act("$n lands in the room after diving across $T!",ch,NULL,
	  	 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	}
	else if( obj->value[2] == 4 ) /* off */
	{
	    act("You take a deep breath and jump off $T.",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_CHAR );
	    act("$n takes a deep breath and jumps off $T.",ch,NULL,
	 	 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	    {
	        ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	        if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	        char_from_room( ch );
	        char_to_room( ch, dest );
	        do_look(ch,"auto");
	    }
	    act("$n lands in the room after jumping off $T.",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	}
	else if( obj->value[2] == 5 ) /* on */
	{
	    act("You take a deep breath and jump on $T.",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_CHAR );
	    act("$n takes a deep breath and jumps on $T.",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	    {
	        ROOM_INDEX_DATA *dest = get_room_index( obj->value[1] );
	        if ( dest == NULL ) { send_to_char("The way seems to lead nowhere.\n\r",ch); return; }
	        char_from_room( ch );
	        char_to_room( ch, dest );
	        do_look(ch,"auto");
	    }
	    act("$n lands in the room after jumping on $T.",ch,NULL,
		 obj->short_descr ? obj->short_descr : obj->name, TO_ROOM );
	}
	return;

     case 10: /* obj has special proc */
     break;
   }

   if( ( obj->value[1] != 0 || obj->value[4] == PUZZLE_CURRENT_ROOM )
   &&  obj->value[0] != 10)
   {

     to_room = obj->value[4] == PUZZLE_CURRENT_ROOM
             ? ch->in_room : get_room_index( obj->value[1] );
     if ( to_room == NULL )
     {
       send_to_char( "Nothing seems to happen.\n\r", ch );
       return;
     }
     pexit   = to_room->exit[ obj->value[2] ];
     if ( pexit == NULL )
     {
       send_to_char( "Nothing seems to happen.\n\r", ch );
       return;
     }

     REMOVE_BIT( pexit->exit_info, EX_CLOSED );
     if ( obj->value[4] == PUZZLE_CURRENT_ROOM )
     {
       REMOVE_BIT( pexit->exit_info, EX_LOCKED );
       found = true;
     }

     if ( IS_SET(pexit->exit_info, EX_SECRET) )
     {
       for ( rch = to_room->people; rch != NULL; rch = rch->next_in_room )
	 act( "A previously hidden door mysteriously opens.", rch, NULL, NULL, TO_CHAR );

	if ( IS_SET(pexit->exit_info, EX_SECRET) )
	    REMOVE_BIT( pexit->exit_info, EX_SECRET );

	found = true;
     }

    to_room   = pexit->u1.to_room;
    if ( to_room == NULL )
    {
      send_to_char( "Nothing seems to happen.\n\r", ch );
      return;
    }
    pexit_rev = to_room->exit[rev_dir[obj->value[2]]];

    if ( pexit_rev == NULL )
    {
      send_to_char( "Nothing seems to happen.\n\r", ch );
      return;
    }
    REMOVE_BIT( pexit_rev->exit_info, EX_CLOSED );
    if ( obj->value[4] == PUZZLE_CURRENT_ROOM )
      REMOVE_BIT( pexit_rev->exit_info, EX_LOCKED );

    if ( IS_SET(pexit_rev->exit_info, EX_SECRET) )
    {

     for ( rch = to_room->people; rch != NULL; rch = rch->next_in_room )
	 act( "A previously hidden door mysteriously opens.", rch, NULL, NULL, TO_CHAR );

       if ( IS_SET(pexit_rev->exit_info, EX_SECRET) )
	  REMOVE_BIT( pexit_rev->exit_info, EX_SECRET );

       found = true;
    }

   }

   if(found)
   {
     act( "You hear a strange noise off in the distance.",
       ch, NULL, NULL, TO_CHAR );
     act( "You hear a strange noise off in the distance.",
       ch, NULL, NULL, TO_ROOM );
     /* Hyrule's push puzzles: a block over the stairs, a sleeping Armos. */
     if ( obj->pIndexData != NULL && obj->pIndexData->vnum == 30513 )
       achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_PUSH_BLOCK, true );
     else if ( obj->pIndexData != NULL && obj->pIndexData->vnum == 30514 )
       achievement_record_event( ch, ACHIEVEMENT_EVENT_HYRULE_MOVE_ARMOS, true );
   }
   else
     send_to_char("Nothing seems to happen.\n\r",ch);

   if ( obj->value[4] == PUZZLE_CURRENT_ROOM )
   {
     extract_obj( obj );
     return;
   }

   switch(obj->value[4])   /* special procedures */
   {
     default: return;

     case 1:  /* open a container with no key */
        found = false;   /* reset stale flag from door mechanism */
        FOR_EACH_OBJECT( iter, find_obj )
        {
          if ( find_obj->pIndexData == get_obj_index(obj->value[1])  )
          {
            found = true;
            break;
          }
        }
	 if(!found)
	   return;

	 if(find_obj->value[1] > 1)
	    find_obj->value[1] = 1;
	 if(find_obj->value[4] > 0)
	    find_obj->value[4] = 0;

          snprintf(buf, sizeof(buf), "%s mysteriously opens.\n\r", capitalize(find_obj->short_descr) );
          if ( find_obj->in_room != NULL )
              send_to_room(buf,find_obj->in_room->vnum);
     break;
     case 2:    /* let the genie out of the bottle */

        found = false;   /* reset stale flag from door mechanism */
        FOR_EACH_OBJECT( iter, find_obj )
        {
          if ( find_obj->pIndexData == get_obj_index( obj->value[1])  )
          {
	     found = true;
	     break;
	   }
	 }
	 if(!found)
	   return;

	 if(ch->in_room == find_obj->in_room)
	 {
	   /* The bottle's captive, not the lever's: reading obj->trapped
	      (the lever, which never holds one) let nothing out whenever
	      the puller stood beside the bottle (review, 2026-11-12). */
	   bottled = find_obj->trapped;
	   if ( bottled == NULL )
	     break;

	   char_from_obj(find_obj);

	   /* The bottle lies in this room, so it was let out here. */
	   if ( bottled->in_room == ch->in_room )
	   {
	     act( "$N bursts out of $p!", ch, find_obj, bottled, TO_CHAR );
	     act( "$N bursts out of $p!", ch, find_obj, bottled, TO_ROOM );
	     if( IS_NPC(bottled) && IS_SET(bottled->act, ACT_AGGRESSIVE) )
	       one_hit(bottled,ch, TYPE_UNDEFINED);
	   }
	 }
	 else if(find_obj->trapped != NULL)
	   char_from_obj(find_obj);

     break;
     case 3:      /* kill everyone in the room! What fun!!!*/
     {
       /* The journal's death rows say what killed them: there is no
          killer but themselves (players' logs, 2026-11-23). */
       const char *was_reason = playlog_reason( "puzzle-trap" );

       which_trap = number_percent ();

       /* Send trap trigger message once to the whole room before the kill loop */
       if(which_trap < 33)
       act("All the exits seal themselves off, and the room fills with water!",
	   ch, NULL, NULL, TO_ROOM);
       else if( which_trap < 66)
       act("All the exits seal themselves off, and the room fills with poison gas!",
	   ch, NULL, NULL, TO_ROOM);
       else
       act("All the exits seal themselves off, and the walls close in on you!",
	   ch, NULL, NULL, TO_ROOM);

       for ( gch = ch->in_room->people; gch; gch = gch_next )
       {
	  gch_next = gch->next_in_room;
	  if(gch != ch && !IS_NPC(gch) )
	  {
	    act( "$n just killed you. $e obviously doesn't pay attention to warnings.",
		ch, NULL, gch, TO_VICT );
	    send_to_char("You have been KILLED!\n\r",gch);
	    act("$n has been KILLED!",gch,NULL,NULL,TO_ROOM);
	    achievement_record_event(gch,
	        ACHIEVEMENT_EVENT_PUZZLE_TRAP, true);
	    raw_kill(gch, gch);
	  }
       }
	    if(which_trap < 33)
	    act("All the exits seal themselves off, and the room fills with water!",
		ch, NULL, NULL, TO_CHAR);
	    else if( which_trap < 66)
	    act("All the exits seal themselves off, and the room fills with poison gas!",
		ch, NULL, NULL, TO_CHAR);
	    else
	    act("All the exits seal themselves off, and the walls close in on you!",
		ch, NULL, NULL, TO_CHAR);
	send_to_char("Obviously you don't pay attention to warnings.\n\r",ch);
	send_to_char("You have been KILLED!\n\r",ch);
	achievement_record_event(ch, ACHIEVEMENT_EVENT_PUZZLE_TRAP, true);
	raw_kill(ch, ch);
       playlog_reason( was_reason );
     }
     break;
   }
     return;
}

/*
 * What one kill of a mobile at this level pays, on average, in copper:
 * the expected value of the coin load_mobiles rolls for a mobile with no
 * wealth of its own (number_range(1, n) averages (1 + n) / 2). Keep it in
 * step with those tiers in src/db.c.
 */
static double coin_per_kill_copper( int level )
{
    double l = (double)UMAX( 1, level );
    double cs = (double)COPPER_PER_SILVER;
    double cg = (double)COPPER_PER_GOLD;
    double cp = (double)COPPER_PER_PLATINUM;

    if ( level < 5 )
        return (1 + 2 * l) / 2;
    if ( level < 10 )
        return (1 + 2 * l) / 2 * cs + (1 + 4 * l) / 2;
    if ( level < 20 )
        return (1 + l) / 2 * cg + (1 + 2 * l) / 2 * cs + (1 + 8 * l) / 2;
    if ( level < 30 )
        return (1 + 2 * l) / 2 * cg + (1 + 4 * l) / 2 * cs + (1 + 16 * l) / 2;
    if ( level < 50 )
        return (1 + 3 * l) / 2 * cg + (1 + 6 * l) / 2 * cs + (1 + 12 * l) / 2;
    return (1 + (double)(level / 2)) / 2 * cp + (1 + 4 * l) / 2 * cg
        + (1 + 8 * l) / 2 * cs + (1 + 4 * l) / 2;
}

/*
 * What REPAIR charges, in copper: REPAIR_KILLS kills' worth of coin at the
 * item's level for a full repair from nothing, in proportion to the damage.
 *
 * It used to be (100 - condition) * level * 5 gold, which ignores how coin
 * is actually earned: a level 46 shield broken past zero cost 265
 * platinum -- three hundred and seventy-odd kills at that level, for one
 * piece, and a reported reason the game felt unplayable at the top. A
 * repair is upkeep, not a purchase: AGENTS.md prices a new piece at about
 * forty kills, so mending one should be a few.
 */
#define REPAIR_KILLS 4.0

static long repair_cost_copper( OBJ_DATA *obj )
{
    double damage;
    double cost;

    damage = ( 100.0 - (double)obj->condition ) / 100.0;
    /* Flagged damaged but still reading full condition, or a dent too
       small to count, still costs something; a piece broken far past zero
       costs at most half again a full repair. */
    damage = URANGE( 0.1, damage, 1.5 );
    cost = coin_per_kill_copper( obj->level ) * REPAIR_KILLS * damage;
    if ( cost < 10.0 )
        cost = 10.0;
    /* An immortal can set a level to anything: keep it inside a long. */
    if ( cost > (double)(LONG_MAX / 2) )
        cost = (double)(LONG_MAX / 2);
    return (long)cost;
}

/*
 * The armour value REPAIR puts a piece back up to, and below which it
 * counts as filed down. A fixed-level prototype's piece is made with the
 * prototype's values, so that is its ceiling. A level -1 prototype's is
 * not: create_object rolls its first three values as
 * number_fuzzy(level / 5 + 3), whatever the prototype says, so measuring
 * one against the prototype read nearly every new piece as dented --
 * REPAIR charged for brand-new kit and raised it past what the game
 * rolled, 5 5 4 to 10 20 15 on a new kraken shell (audit, 2026-10-22).
 * For those values the floor is the least the roll can make, so a repair
 * never lifts a piece above the values it was created with; the fourth
 * value is copied from the prototype, as it is for every piece.
 */
static int repair_armor_floor( OBJ_DATA *obj, int i )
{
    if ( obj->pIndexData == NULL )
        return obj->value[i];
    if ( obj->pIndexData->level == -1 && i < 3 )
        return UMAX( 1, obj->level / 5 + 3 - 1 );
    return obj->pIndexData->value[i];
}

/*
 * What REPAIR makes an armour piece's four values: each with the points
 * damage filed off it put back (obj->armor_lost, recorded by
 * gear_file_armor), and never below repair_armor_floor -- which is all a
 * piece damaged before the ledger existed (2026-10-22) has to go on, so
 * old kit repairs exactly as it did, with no free upgrade (review,
 * 2026-10-22: a randomized 6/6/6/1 etched to 5/5/5/0 came back 5/5/5/1).
 * Returns whether anything would change. Non-armour pieces are never
 * filed and are left alone.
 */
static bool repair_armor_target( OBJ_DATA *obj, int target[4] )
{
    bool change = false;
    int i;

    for ( i = 0; i < 4; i++ )
        target[i] = obj->value[i];
    if ( obj->item_type != ITEM_ARMOR || obj->pIndexData == NULL )
        return false;
    for ( i = 0; i < 4; i++ )
    {
        target[i] = obj->value[i] + obj->armor_lost[i];
        if ( target[i] < repair_armor_floor( obj, i ) )
            target[i] = repair_armor_floor( obj, i );
        if ( target[i] != obj->value[i] )
            change = true;
    }
    return change;
}

/* Mend one item the character has already been charged for (REPAIR). */
static void repair_mend( CHAR_DATA *ch, CHAR_DATA *rpr, OBJ_DATA *obj, long cost )
{
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    char before[96];

    format_price( cost, price, sizeof(price) );
    snprintf( before, sizeof(before), "cond=%d ac=%ld/%ld/%ld/%ld",
              obj->condition, (long) obj->value[0], (long) obj->value[1],
              (long) obj->value[2], (long) obj->value[3] );
    obj->number_repair++;
    /* Repairs never destroy a piece and never leave it short of new.  An
       item can be battered to where it must be repaired before it can be
       worn again, but it is always repairable all the way back -- the
       owner's rule.  The old "breaks it on the 25th repair" path, which
       extracted the object outright, is gone. */
    {
	/* Good as New: a paid repair of something that needed it (both
	   callers ask repair_needed first). */
	if ( spend_copper( ch, cost ) && cost > 0 && !is_staff( ch ) )
	    achievement_count( ch, ACH_CTR_REPAIRS, 1 );
        obj->condition = 100;

        /* check_shield_block, heat metal and acid breath file armour
           values down a point, and nothing ever put them back: a
           "repaired" shield stayed permanently weaker than the one that
           was bought. Undo that, but never raise a piece above the
           prototype it was made from, so an immortal's deliberate tuning
           and an enchanter's work are left alone.

           Worth is not touched. Repair used to raise obj->cost to the
           prototype's, which undid the cap a discounted purchase puts on
           it: buy at 1,305,000, wear one point off, repair for 224 and
           sell at 1,500,000 elsewhere (audit, 2026-10-21). Damage no
           longer cuts worth, so there is nothing to give back. */
        if ( obj->pIndexData != NULL )
        {
            int  slot    = obj->wear_loc;
            bool worn    = slot != WEAR_NONE;
            int  target[4];
            int  i;

            if ( repair_armor_target( obj, target ) )
            {
                /* Re-seat it so the wearer's armour is recomputed from
                   the restored values rather than the filed-down ones. */
                if ( worn )
                    unequip_char( ch, obj );
                for ( i = 0; i < 4; i++ )
                    obj->value[i] = target[i];
                if ( worn )
                    equip_char( ch, obj, slot );
            }
            for ( i = 0; i < 4; i++ )
                obj->armor_lost[i] = 0;
        }

        act( "$N repairs your $p.", ch, obj, rpr, TO_CHAR );
        act( "$N repairs $n's $p.", ch, obj, rpr, TO_ROOM );
        snprintf(buf, sizeof(buf), "It cost you %s to repair %s.  It's been repaired %d times now.\n\r",
                price, obj->short_descr, obj->number_repair);
        send_to_char(buf,ch);
        if (IS_OBJ_STAT(obj,ITEM_DAMAGED))
        {
        REMOVE_BIT(obj->extra_flags, ITEM_DAMAGED);
        }
        /* Before and after, for the play journal. */
        snprintf( buf, sizeof(buf), "vnum=%d %s -> cond=%d ac=%ld/%ld/%ld/%ld cost=%ld",
                  obj->pIndexData != NULL ? obj->pIndexData->vnum : 0, before,
                  obj->condition, (long) obj->value[0], (long) obj->value[1],
                  (long) obj->value[2], (long) obj->value[3], cost );
        playlog_outcome( ch, "repair", "success", "-", NULL, buf );
    }
}

/* Whether REPAIR has anything to do for this item: worn, broken, or
   armour filed below its prototype -- which is how a shield dented
   before dents lowered condition still reads (condition 100). REPAIR and
   REPAIR ALL both ask this. */
static bool repair_needed( OBJ_DATA *obj )
{
    int target[4];

    if ( obj->condition < 100 || IS_OBJ_STAT(obj, ITEM_DAMAGED) )
        return true;
    return repair_armor_target( obj, target );
}

/*
 * REPAIR ALL: everything worn or carried (not inside containers) that is
 * worn down, cheapest first so a short purse mends the most it can.
 * Trentlin repaired ten pieces one at a time on 2026-10-20 and tried
 * REPAIR ALL in the middle of it.
 */
static void repair_all( CHAR_DATA *ch, CHAR_DATA *rpr )
{
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    long total = 0;
    int mended = 0, skipped = 0;

    for ( ;; )
    {
        OBJ_DATA *best = NULL;
        long best_cost = 0;

        for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        {
            long cost;

            /* By touch: it is your own kit, and the smith can see it
               even when you cannot -- in the dark this used to report
               everything in perfect condition (review, 2026-10-21). */
            if ( !repair_needed( obj ) )
                continue;
            cost = repair_cost_copper( obj );
            if ( !has_enough_copper( ch, cost ) )
                continue;
            if ( best == NULL || cost < best_cost )
            {
                best = obj;
                best_cost = cost;
            }
        }
        if ( best == NULL )
            break;
        repair_mend( ch, rpr, best, best_cost );    /* charges and mends */
        total += best_cost;
        mended++;
        if ( mended >= 100 )
            break;
    }
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( repair_needed( obj ) )
            skipped++;
    if ( mended == 0 && skipped == 0 )
    {
        send_to_char( "Everything you carry and wear is in perfect condition.\n\r", ch );
        return;
    }
    format_price( total, price, sizeof(price) );
    if ( mended > 0 )
    {
        snprintf( buf, sizeof(buf), "%d item%s repaired for %s in all.\n\r",
                  mended, mended == 1 ? "" : "s", price );
        send_to_char( buf, ch );
    }
    if ( skipped > 0 )
    {
        snprintf( buf, sizeof(buf), "%d more need%s repair, and you cannot afford %s.\n\r",
                  skipped, skipped == 1 ? "s" : "", skipped == 1 ? "it" : "them" );
        send_to_char( buf, ch );
    }
}

/* One line of a quote: what REPAIR would cost and put back. */
static void repair_quote_line( CHAR_DATA *ch, OBJ_DATA *obj, char *buf, size_t size )
{
    char price[MAX_INPUT_LENGTH];
    char armour[MAX_INPUT_LENGTH];
    int target[4];

    format_price( repair_cost_copper( obj ), price, sizeof(price) );
    armour[0] = '\0';
    if ( repair_armor_target( obj, target ) )
        snprintf( armour, sizeof(armour), "; armour %d %d %d %d -> %d %d %d %d",
                  obj->value[0], obj->value[1], obj->value[2], obj->value[3],
                  target[0], target[1], target[2], target[3] );
    snprintf( buf, size, "  %-28.28s %s: condition %d%% -> 100%%%s%s\n\r",
              obj->short_descr, price, obj->condition, armour,
              IS_OBJ_STAT(obj, ITEM_DAMAGED) ? "; mended so it can be worn" : "" );
    UNUSED_PARAM(ch);
}

/*
 * REPAIR QUOTE <item | ALL>: what REPAIR would cost and restore, changing
 * nothing, anywhere -- the price is the smith's formula, not the smith's.
 * ALL is quoted the way REPAIR ALL works, cheapest first as far as the
 * purse goes, so the quote says which pieces the coin carried now covers.
 */
static void repair_quote( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    OBJ_DATA *list[100];
    long purse, total = 0, covered = 0;
    int count = 0, i, j, afford = 0;

    if ( argument[0] == '\0' )
    {
        send_to_char( "REPAIR QUOTE <item> or REPAIR QUOTE ALL: the price, and what comes back.\n\r", ch );
        return;
    }
    if ( str_cmp( argument, "all" ) )
    {
        if ( ( obj = get_obj_carry( ch, argument ) ) == NULL
        &&   ( obj = get_obj_wear( ch, argument ) ) == NULL )
        {
            send_to_char( "You aren't carrying or wearing that.\n\r", ch );
            return;
        }
        if ( !repair_needed( obj ) )
        {
            snprintf( buf, sizeof(buf), "%s is in perfect condition: nothing to pay.\n\r",
                      obj->short_descr );
            send_to_char( buf, ch );
            return;
        }
        repair_quote_line( ch, obj, buf, sizeof(buf) );
        send_to_char( "A smith would charge:\n\r", ch );
        send_to_char( buf, ch );
        send_to_char( has_enough_copper( ch, repair_cost_copper( obj ) )
                      ? "You carry enough.\n\r" : "That is more than you carry.\n\r", ch );
        return;
    }

    for ( obj = ch->carrying; obj != NULL && count < 100; obj = obj->next_content )
        if ( repair_needed( obj ) )
            list[count++] = obj;
    if ( count == 0 )
    {
        send_to_char( "Everything you carry and wear is in perfect condition.\n\r", ch );
        return;
    }
    /* Cheapest first, as REPAIR ALL mends. */
    for ( i = 1; i < count; i++ )
        for ( j = i; j > 0 && repair_cost_copper( list[j] ) < repair_cost_copper( list[j - 1] ); j-- )
        {
            OBJ_DATA *swap = list[j];

            list[j] = list[j - 1];
            list[j - 1] = swap;
        }
    if ( !coins_to_copper_checked( ch, &purse ) )
        purse = 0;
    send_to_char( "A smith would mend, cheapest first:\n\r", ch );
    for ( i = 0; i < count; i++ )
    {
        long cost = repair_cost_copper( list[i] );

        repair_quote_line( ch, list[i], buf, sizeof(buf) );
        send_to_char( buf, ch );
        total += cost;
        if ( cost <= purse - covered )
        {
            covered += cost;
            afford++;
        }
    }
    format_price( total, price, sizeof(price) );
    snprintf( buf, sizeof(buf), "%d item%s, %s in all. ", count, count == 1 ? "" : "s", price );
    send_to_char( buf, ch );
    if ( afford == count )
        send_to_char( "You carry enough for every one.\n\r", ch );
    else
    {
        format_price( covered, price, sizeof(price) );
        snprintf( buf, sizeof(buf), "What you carry covers %d of them, for %s.\n\r", afford, price );
        send_to_char( buf, ch );
    }
}

/*
 * GEARDIAG <player> [item]: staff, read-only. Each worn piece (or the one
 * named, carried or worn): slot, level, condition and damage, its armour
 * values beside the prototype's, the damage ledger REPAIR will put back,
 * what REPAIR would cost, whether the enchant spells have worked on it,
 * and whether WEAR would take it now (wear_requirements_quiet).
 */
void do_geardiag( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    int shown = 0;

    argument = one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "GEARDIAG <player> [item]: worn gear, damage and repair, changing nothing.\n\r", ch );
        return;
    }
    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC(victim) )
    {
        send_to_char( "No player by that name is in the game.\n\r", ch );
        return;
    }
    if ( victim != ch && rank_protects( ch, victim ) )
    {
        send_to_char( "They outrank you.\n\r", ch );
        return;
    }
    for ( obj = victim->carrying; obj != NULL; obj = obj->next_content )
    {
        int target[4];

        if ( argument[0] != '\0' ? !is_name( argument, obj->name ) : obj->wear_loc == WEAR_NONE )
            continue;
        format_price( repair_cost_copper( obj ), price, sizeof(price) );
        snprintf( buf, sizeof(buf),
            "%s [%d] slot %d, level %d%s: condition %d%%%s%s.\n\r",
            obj->short_descr, obj->pIndexData != NULL ? obj->pIndexData->vnum : 0,
            obj->wear_loc, obj->level,
            obj->pIndexData != NULL && obj->pIndexData->level == -1 ? " (rolled)" : "",
            obj->condition, IS_OBJ_STAT(obj, ITEM_DAMAGED) ? ", broken" : "",
            obj->enchanted ? ", enchanted" : "" );
        send_to_char( buf, ch );
        if ( obj->item_type == ITEM_ARMOR && obj->pIndexData != NULL )
        {
            repair_armor_target( obj, target );
            snprintf( buf, sizeof(buf),
                "    armour %d %d %d %d (prototype %d %d %d %d), damage ledger %d %d %d %d,"
                " repairs to %d %d %d %d\n\r",
                obj->value[0], obj->value[1], obj->value[2], obj->value[3],
                obj->pIndexData->value[0], obj->pIndexData->value[1],
                obj->pIndexData->value[2], obj->pIndexData->value[3],
                obj->armor_lost[0], obj->armor_lost[1], obj->armor_lost[2], obj->armor_lost[3],
                target[0], target[1], target[2], target[3] );
            send_to_char( buf, ch );
        }
        snprintf( buf, sizeof(buf), "    repair: %s; repaired %d time%s; WEAR would %s it now.\n\r",
                  repair_needed( obj ) ? price : "nothing to do",
                  obj->number_repair, obj->number_repair == 1 ? "" : "s",
                  wear_requirements_quiet( victim, obj ) ? "accept" : "refuse" );
        send_to_char( buf, ch );
        /* Bounded output: a slot per line group, or the pieces named. */
        if ( ++shown >= 30 )
            break;
    }
    if ( shown == 0 )
        send_to_char( argument[0] != '\0' ? "They carry nothing by that name.\n\r"
                                           : "They wear nothing.\n\r", ch );
}

void do_repair( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    CHAR_DATA *rpr;
    OBJ_DATA *obj;
    long cost;

    if(IS_NPC(ch))
	return;

    if(argument[0] == '\0') {
	send_to_char("Repair what?  REPAIR <item>, REPAIR ALL, or REPAIR QUOTE <item|ALL> to see first.\n\r",ch);
	return;
    }

    {
        char word[MAX_INPUT_LENGTH];
        char *rest = one_argument( argument, word );

        /* Only with something after it: an item called "quote" can still
           be repaired by name alone. */
        if ( !str_cmp( word, "quote" ) && rest[0] != '\0' )
        {
            repair_quote( ch, rest );
            return;
        }
    }

    if ( !str_cmp( argument, "all" ) )
    {
	for(rpr = ch->in_room->people; rpr; rpr = rpr->next_in_room)
	    if ( IS_NPC(rpr) && IS_SET(rpr->act2, ACT2_REPAIR) )
		break;
	if ( rpr == NULL )
	{
	    send_to_char( "There's nobody here to repair that.\n\r", ch );
	    return;
	}
	repair_all( ch, rpr );
	return;
    }

    /* The help says repairs are done "on worn equipment", and that is
       where damaged gear normally is: damage_eq only strips a piece off
       once its condition goes below zero, so anything merely dented is
       still being worn. Looking in the pack alone answered "You aren't
       carrying that!" about a sword the character was holding. */
    if((obj=get_obj_carry(ch,argument)) == NULL
    && (obj=get_obj_wear(ch,argument)) == NULL) {
        send_to_char("You aren't carrying or wearing that.\n\r",ch);
        return;
    }

    /* A flagged item always needs repairing, whatever the number says.
       Testing condition alone once left items that combat had flagged but
       not decremented both unwearable and unrepairable. */
    if ( !repair_needed( obj ) ) {
        snprintf(buf, sizeof(buf), "But %s is already in perfect condition!\n\r",
                obj->short_descr);
        send_to_char(buf,ch);
        return;
    }

    for(rpr = ch->in_room->people; rpr; rpr = rpr->next_in_room) {
	if ( IS_NPC(rpr) && IS_SET(rpr->act2, ACT2_REPAIR) )
	    break;
    }

    if(!rpr) {
	send_to_char( "There's nobody here to repair that.\n\r", ch );
	return;
    }

    cost = repair_cost_copper( obj );

    format_price( cost, price, sizeof(price) );

    if(!has_enough_copper(ch, cost)) {
        snprintf(buf, sizeof(buf),
                "Repairing %s costs %s, which is more than you are carrying.  "
                "It has been repaired %d times now.\n\r",
                obj->short_descr, price, obj->number_repair);
      send_to_char(buf,ch);
      return;
    }

    repair_mend( ch, rpr, obj, cost );      /* charges and mends */
}

long query_gold(CHAR_DATA *ch){
  long total_copper;

  if (ch == NULL) return 0;
  if (!coins_to_copper_checked(ch, &total_copper)) return 0;
  return total_copper / COPPER_PER_GOLD;
}

int query_carry_coins(CHAR_DATA *ch, long amount)
{
  long coin_count;
  long total_weight;

  if (ch == NULL || amount < 0) return INT_MAX;

  coin_count = 0;
  if (!add_coin_copper_value(ch->new_platinum, 1, &coin_count)
  ||  !add_coin_copper_value(ch->new_gold, 1, &coin_count)
  ||  !add_coin_copper_value(ch->new_silver, 1, &coin_count)
  ||  !add_coin_copper_value(ch->new_copper, 1, &coin_count)
  ||  !add_coin_copper_value(amount, 1, &coin_count))
    return INT_MAX;

  if (coin_count / 5000 > LONG_MAX - ch->carry_weight)
    return INT_MAX;
  total_weight = ch->carry_weight + (coin_count / 5000);

  if (total_weight > INT_MAX || total_weight < 0)
    return INT_MAX;

  return (int)total_weight;
}

int query_carry_weight(CHAR_DATA *ch)
{
  if (ch == NULL) return 0;
  return query_carry_coins(ch, 0);
}

void add_money(CHAR_DATA *ch, long amount)
{
  char buf[1000];
  long total_copper;
  long delta_copper;

  if (ch == NULL || amount == 0)
    return;

  if (!coins_to_copper_checked(ch, &total_copper))
  {
    log_string("[ADD_MONEY] Refusing to alter an unrepresentable coin balance.");
    return;
  }

  if (amount > 0)
  {
    if (amount > LONG_MAX / COPPER_PER_GOLD)
      total_copper = LONG_MAX;
    else
    {
      delta_copper = amount * COPPER_PER_GOLD;
      if (delta_copper > LONG_MAX - total_copper)
        total_copper = LONG_MAX;
      else
        total_copper += delta_copper;
    }
  }
  else
  {
    long requested_gold;
    long required;

    requested_gold = amount == LONG_MIN ? LONG_MAX : -amount;
    if (amount < -(LONG_MAX / COPPER_PER_GOLD))
      required = LONG_MAX;
    else
      required = (-amount) * COPPER_PER_GOLD;

    if (total_copper < required)
      { snprintf(buf, sizeof(buf), "[ADD_MONEY] Trying to subtract %ld money while char %s has only %ld.\n\r",
                requested_gold, ch->name, total_copper / COPPER_PER_GOLD);
        log_string(buf);
      ch->new_gold = 0;
      ch->new_platinum = 0;
      ch->new_silver = 0;
      ch->new_copper = 0;
      return;
    }

    total_copper -= required;
  }

  normalize_coins(ch, total_copper);
  watch_log(ch, "gold %+ld", amount);
  playlog_coin(ch, amount, COPPER_PER_GOLD, false);
  achievement_check_economy(ch, true);
}


/* ============================================================
 * Casino commands:  SLOTS  and  BET
 * Both require the player to be in the casino vnum range.
 * ============================================================*/

#define CASINO_VNUM_LOW  4810
#define CASINO_VNUM_HIGH 4829
#define CASINO_BET_MIN   1L
#define CASINO_BET_MAX   100000L
#define CASINO_CONFIRM_THRESHOLD 500L
#define CASINO_PENDING_BET      1
#define CASINO_PENDING_ROULETTE 2
#define CASINO_PENDING_POKER    3

/* SEVEN occupies two virtual stops (indices 0 and 1) to double its hit
 * frequency on each reel.  All payout comparisons MUST use SYM_NORM so
 * that both stops are treated as the same symbol. */
#define SYM_NORM(r)  ((r) < 2 ? 0 : (r))
#define IS_SEVEN(r)  ((r) < 2)

/* Whether a pull pays anything (the coin back counts): the table in
   do_slots, read before it pays. */
static bool slots_pays( int r1, int r2, int r3 )
{
    return ( r1 == r2 && r2 == r3 )
        || ( IS_SEVEN(r1) && IS_SEVEN(r2) && IS_SEVEN(r3) )
        || SYM_NORM(r1) == SYM_NORM(r2) || SYM_NORM(r2) == SYM_NORM(r3)
        || SYM_NORM(r1) == SYM_NORM(r3);
}

static bool in_casino( CHAR_DATA *ch )
{
    if ( ch->in_room == NULL ) return false;
    return ( ch->in_room->vnum >= CASINO_VNUM_LOW
          && ch->in_room->vnum <= CASINO_VNUM_HIGH );
}

static void casino_record_total( CHAR_DATA *ch, bool winnings, long amount )
{
    long *total;

    if ( ch == NULL || ch->pcdata == NULL || amount <= 0 )
        return;

    total = winnings ? &ch->pcdata->casino_winnings
                     : &ch->pcdata->casino_losses;
    if ( *total < 0 )
        *total = 0;
    if ( amount > LONG_MAX - *total )
        *total = LONG_MAX;
    else
        *total += amount;

    achievement_check_economy( ch, true );
}

/*
 * "Let's play money making game." The NES game, as the NES played it:
 * you need 10 rupees, and of the old man's three rupee signs one wins 20
 * or 50, one loses 10, and the third loses 10 or 40, laid out at random.
 * Its expectation is nothing either way -- (35 - 10 - 25) / 3 -- and a
 * game wins at most 50 and loses at most 40, so there is nothing to farm.
 * That holds only if every loss is paid in full, so a game wants the
 * worst sign's 40 gold in the purse, where the NES asked for 10: it made
 * you leave the screen between games, and this replays in place, so a
 * loss capped at a purse kept near 10 gold paid up to five gold a game
 * (audit, 2026-10-25).
 * It is not the casino and does not count toward the casino's
 * achievements, whose totals are gross and would reward sheer volume. Each
 * game costs a round of lag.
 */

void do_gamble( CHAR_DATA *ch, char *argument )
{
    static const char *const sides[3] = { "left", "middle", "right" };
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    int signs[3];
    int winner;
    int loser;
    int pick;
    int value;
    int round;
    int i;

    if ( IS_NPC(ch) )
    {
        send_to_char( "NPCs cannot gamble.\n\r", ch );
        return;
    }
    if ( ch->in_room == NULL
    ||   ch->in_room->vnum < HYRULE_GAMBLE_LOW
    ||   ch->in_room->vnum > HYRULE_GAMBLE_HIGH )
    {
        send_to_char( "There is no Hyrule money-making game here.\n\r", ch );
        return;
    }

    one_argument( argument, arg );
    pick = -1;
    for ( i = 0; i < 3; i++ )
        if ( arg[0] != '\0' && !str_prefix( arg, sides[i] ) )
            pick = i;
    if ( pick < 0 )
    {
        send_to_char( "\"Let's play money making game.\" Three coin signs lie face down:\n\r"
                      "GAMBLE LEFT, GAMBLE MIDDLE or GAMBLE RIGHT. One wins 20 or 50 gold,\n\r"
                      "one loses 10, and one loses 10 or 40. You need 40 gold to play.\n\r", ch );
        return;
    }
    if ( !has_enough_gold( ch, HYRULE_GAMBLE_STAKE ) )
    {
        send_to_char( "You need 40 gold to play: the worst sign takes 40.\n\r", ch );
        return;
    }

    WAIT_STATE( ch, PULSE_VIOLENCE );
    for ( round = 0; ; round++ )
    {
        winner = number_range( 0, 2 );
        loser = ( winner + number_range( 1, 2 ) ) % 3;
        for ( i = 0; i < 3; i++ )
            signs[i] = -10;
        signs[winner] = number_bits( 1 ) ? 50 : 20;
        signs[3 - winner - loser] = number_bits( 1 ) ? -40 : -10;
        value = signs[pick];

        snprintf( buf, sizeof(buf),
                  "You turn the %s sign. The three read: %+d   %+d   %+d.\n\r",
                  sides[pick], signs[0], signs[1], signs[2] );
        send_to_char( buf, ch );
        /* Luck turns a losing sign over once more (luck_second_chance). */
        if ( value > 0 || round > 0 || !luck_second_chance( ch, "the old man's game" ) )
            break;
    }
    if ( value > 0 )
    {
        add_money( ch, value );
        snprintf( buf, sizeof(buf), "You win %d gold.\n\r", value );
    }
    else
    {
        /* Paid in full: the purse held the worst sign's 40 above. */
        add_money( ch, value );
        snprintf( buf, sizeof(buf), "You lose %d gold.\n\r", -value );
    }
    send_to_char( buf, ch );
    act( "$n turns one of the old man's coin signs.", ch, NULL, NULL, TO_ROOM );
}

void do_slots( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    static const char * const symbols[] =
        { "SEVEN", "SEVEN", "BAR", "CHERRY", "LEMON", "ORANGE", "GRAPE" };
    static const int NUM_SYM = 7;

    char buf[MAX_STRING_LENGTH];
    int r1, r2, r3;
    int round;
    long payout = 0;
    bool jackpot = false;
    const char *result_msg;

    if ( IS_NPC(ch) )
    {
        send_to_char( "NPCs cannot gamble.\n\r", ch );
        return;
    }

    if ( !in_casino(ch) )
    {
        send_to_char( "You need to be at a slot machine in the casino to play.\n\r", ch );
        return;
    }

    if ( !has_enough_gold( ch, CASINO_BET_MIN ) )
    {
        send_to_char( "You need at least 1 gold to play the slots.\n\r", ch );
        return;
    }

    /* Deduct 1 gold before spinning */
    add_money( ch, -CASINO_BET_MIN );
    /* A pull takes a moment: with none, an alias pulled as fast as the
       input loop ran. */
    WAIT_STATE( ch, PULSE_VIOLENCE );

    /* Luck spins a losing pull once more (luck_second_chance). */
    for ( round = 0; ; round++ )
    {
        r1 = number_range( 0, NUM_SYM - 1 );
        r2 = number_range( 0, NUM_SYM - 1 );
        r3 = number_range( 0, NUM_SYM - 1 );

        snprintf( buf, sizeof(buf),
            "The reels spin... [ %-6s | %-6s | %-6s ]\n\r",
            symbols[r1], symbols[r2], symbols[r3] );
        send_to_char( buf, ch );
        if ( round > 0 || slots_pays( r1, r2, r3 )
        ||   !luck_second_chance( ch, "the slot machine" ) )
            break;
    }

    if ( IS_SEVEN(r1) && IS_SEVEN(r2) && IS_SEVEN(r3) )
    {
        /* Three sevens (either stop): jackpot.
         *
         * The table paid 1464 for every 343 coins played -- about 4.27 back
         * on each 1 -- so the casino minted money (2026-10-04). With seven
         * stops, two of them SEVEN, it now returns 320 per 343, about 93%:
         *   three sevens  8/343 x 10     three BARs  1/343 x 50
         *   other three   4/343 x 10     two alike 150/343 x 1 (the coin back)
         * Change one and recompute the rest. */
        payout = 10;
        jackpot = true;
        result_msg = "*** JACKPOT! THREE SEVENS! ***\n\r";
    }
    else if ( r1 == 2 && r2 == 2 && r3 == 2 )
    {
        /* Three bars */
        payout = 50;
        result_msg = "Three BARs!  Nice win!\n\r";
    }
    else if ( r1 == r2 && r2 == r3 )
    {
        /* Any other three of a kind (CHERRY/LEMON/ORANGE/GRAPE) */
        payout = 10;
        result_msg = "Three of a kind!  You win!\n\r";
    }
    else if (   SYM_NORM(r1) == SYM_NORM(r2)
             || SYM_NORM(r2) == SYM_NORM(r3)
             || SYM_NORM(r1) == SYM_NORM(r3) )
    {
        /* Two matching symbols (correctly handles cross-index SEVEN pairs) */
        payout = 1;
        result_msg = "Two of a kind -- you get your coin back.\n\r";
    }
    else
    {
        payout = 0;
        result_msg = "No match.  Better luck next time.\n\r";
    }

    send_to_char( result_msg, ch );

    if ( payout > 0 )
    {
        add_money( ch, payout );
        if ( payout > 1 )
        {
            /* Net win: received payout, paid 1 coin in */
            casino_record_total( ch, true, payout - 1 );
            snprintf( buf, sizeof(buf),
                "You receive %ld gold coins.  Your new total is %ld gold.\n\r",
                payout, query_gold(ch) );
            send_to_char( buf, ch );
        }
        /* payout == 1: cherry break-even, no net win/loss */
    }
    else
    {
        /* No match: lost the 1-coin stake */
        casino_record_total( ch, false, 1 );
    }

    if ( jackpot )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_SLOTS_JACKPOT,
                                  true );

    act( "$n pulls the handle on a slot machine.", ch, NULL, NULL, TO_ROOM );
    return;
}

void do_bet( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    long amount;
    int die1, die2, total;
    int round;
    bool pick_hi = false;
    bool confirming = false;

    if ( IS_NPC(ch) )
    {
        send_to_char( "NPCs cannot gamble.\n\r", ch );
        return;
    }

    if ( !in_casino(ch) )
    {
        send_to_char( "You need to be at the dice table in the casino to bet.\n\r", ch );
        return;
    }

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    /* --- cancel branch --- */
    if ( !str_cmp( arg1, "cancel" ) )
    {
        if ( ch->pcdata->casino_pending_game == CASINO_PENDING_BET )
        {
            ch->pcdata->casino_pending_game   = 0;
            ch->pcdata->casino_pending_amount = 0;
            ch->pcdata->casino_pending_arg[0] = '\0';
            send_to_char( "Bet cancelled.\n\r", ch );
        }
        else
            send_to_char( "You have no pending bet to cancel.\n\r", ch );
        return;
    }

    /* --- confirm branch: execute a previously staged large bet --- */
    if ( !str_cmp( arg1, "confirm" ) )
    {
        if ( ch->pcdata->casino_pending_game != CASINO_PENDING_BET
          || ch->pcdata->casino_pending_amount <= 0 )
        {
            send_to_char( "You have no pending bet to confirm.\n\r", ch );
            return;
        }
        amount    = ch->pcdata->casino_pending_amount;
        toc_strlcpy( arg2, ch->pcdata->casino_pending_arg, sizeof(arg2) );
        ch->pcdata->casino_pending_game        = 0;
        ch->pcdata->casino_pending_amount      = 0;
        ch->pcdata->casino_pending_arg[0]      = '\0';
        confirming = true;
    }
    else
    {
        if ( arg1[0] == '\0' || arg2[0] == '\0' )
        {
            send_to_char( "Syntax: bet <amount> hi   or   bet <amount> lo\n\r", ch );
            send_to_char( "  HI wins if the two dice total MORE than 7.\n\r", ch );
            send_to_char( "  LO wins if the two dice total LESS than 7.\n\r", ch );
            send_to_char( "  A total of exactly 7 means the HOUSE wins.\n\r", ch );
            return;
        }

        if ( !parse_long_value(arg1, &amount) )
        {
            send_to_char( "Specify a numeric amount.  Syntax: bet <amount> hi/lo\n\r", ch );
            return;
        }

        if ( amount < CASINO_BET_MIN )
        {
            snprintf( buf, sizeof(buf), "Minimum bet is %ld gold.\n\r", CASINO_BET_MIN );
            send_to_char( buf, ch );
            return;
        }

        if ( amount > CASINO_BET_MAX )
        {
            snprintf( buf, sizeof(buf), "Maximum bet is %ld gold.\n\r", CASINO_BET_MAX );
            send_to_char( buf, ch );
            return;
        }
    }

    if ( !str_prefix( arg2, "high" ) || !str_cmp( arg2, "hi" ) )
        pick_hi = true;
    else if ( !str_prefix( arg2, "low" ) || !str_cmp( arg2, "lo" ) )
        pick_hi = false;
    else
    {
        send_to_char( "Choose: bet <amount> hi   or   bet <amount> lo\n\r", ch );
        return;
    }

    if ( !has_enough_gold( ch, amount ) )
    {
        send_to_char( "You don't have enough gold for that bet.\n\r", ch );
        return;
    }

    /* --- confirmation prompt for large bets --- */
    if ( !confirming && amount > CASINO_CONFIRM_THRESHOLD )
    {
        ch->pcdata->casino_pending_amount = amount;
        ch->pcdata->casino_pending_game   = CASINO_PENDING_BET;
        toc_strlcpy( ch->pcdata->casino_pending_arg, arg2,
                 sizeof(ch->pcdata->casino_pending_arg) );
        snprintf( buf, sizeof(buf),
            "That's a big bet!  You want to wager %ld gold on %s?\n\r"
            "Type 'bet confirm' to proceed, or 'bet cancel' to back out.\n\r",
            amount, pick_hi ? "HI" : "LO" );
        send_to_char( buf, ch );
        return;
    }

    /* Luck rolls a losing throw once more (luck_second_chance). */
    for ( round = 0; ; round++ )
    {
        die1 = number_range( 1, 6 );
        die2 = number_range( 1, 6 );
        total = die1 + die2;

        snprintf( buf, sizeof(buf),
            "The croupier rolls... [ %d + %d = %d ]\n\r", die1, die2, total );
        send_to_char( buf, ch );
        if ( round > 0 || ( total > 7 && pick_hi ) || ( total < 7 && !pick_hi )
        ||   !luck_second_chance( ch, "the throw" ) )
            break;
    }

    act( "$n places a bet at the dice table.", ch, NULL, NULL, TO_ROOM );

    if ( total == 7 )
    {
        /* House wins on a 7 */
        add_money( ch, -amount );
        casino_record_total( ch, false, amount );
        snprintf( buf, sizeof(buf),
            "Seven -- the house wins.  You lose %ld gold.  (Balance: %ld gold)\n\r",
            amount, query_gold(ch) );
        send_to_char( buf, ch );
    }
    else if ( ( total > 7 && pick_hi ) || ( total < 7 && !pick_hi ) )
    {
        /* Player wins -- pays 1:1 */
        add_money( ch, amount );
        casino_record_total( ch, true, amount );
        snprintf( buf, sizeof(buf),
            "You called it!  You win %ld gold.  (Balance: %ld gold)\n\r",
            amount, query_gold(ch) );
        send_to_char( buf, ch );
    }
    else
    {
        /* Player loses */
        add_money( ch, -amount );
        casino_record_total( ch, false, amount );
        snprintf( buf, sizeof(buf),
            "Wrong call.  You lose %ld gold.  (Balance: %ld gold)\n\r",
            amount, query_gold(ch) );
        send_to_char( buf, ch );
    }

    return;
}

/* -----------------------------------------------------------------------
 * do_roulette -- single-zero European roulette
 *   Usage: roulette <amount> <bet>
 *   Bets: red black even odd low high first second third <number 0-36>
 * ----------------------------------------------------------------------- */

void do_roulette( CHAR_DATA *ch, char *argument )
{
    /* European single-zero layout: red numbers */
    static const bool IS_RED[37] = {
        0,1,0,1,0,1,0,1,0,1, /* 0-9  */
        0,0,1,0,1,0,1,0,1,1, /* 10-19 */
        0,1,0,1,0,1,0,1,0,0, /* 20-29 */
        1,0,1,0,1,0,1         /* 30-36 */
    };

    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    long amount, net;
    long straight_pick = -1;
    int  spin;
    int  round;
    bool wins;
    bool straight_bet = false;
    bool confirming = false;
    const char *color;

    if ( IS_NPC(ch) )
    {
        send_to_char( "NPCs cannot gamble.\n\r", ch );
        return;
    }

    if ( !in_casino(ch) )
    {
        send_to_char( "You need to be in the casino to play roulette.\n\r", ch );
        return;
    }

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    /* --- cancel branch --- */
    if ( !str_cmp( arg1, "cancel" ) )
    {
        if ( ch->pcdata->casino_pending_game == CASINO_PENDING_ROULETTE )
        {
            ch->pcdata->casino_pending_game   = 0;
            ch->pcdata->casino_pending_amount = 0;
            ch->pcdata->casino_pending_arg[0] = '\0';
            send_to_char( "Roulette bet cancelled.\n\r", ch );
        }
        else
            send_to_char( "You have no pending roulette bet to cancel.\n\r", ch );
        return;
    }

    /* --- confirm branch --- */
    if ( !str_cmp( arg1, "confirm" ) )
    {
        if ( ch->pcdata->casino_pending_game != CASINO_PENDING_ROULETTE
          || ch->pcdata->casino_pending_amount <= 0 )
        {
            send_to_char( "You have no pending roulette bet to confirm.\n\r", ch );
            return;
        }
        amount    = ch->pcdata->casino_pending_amount;
        toc_strlcpy( arg2, ch->pcdata->casino_pending_arg, sizeof(arg2) );
        ch->pcdata->casino_pending_game        = 0;
        ch->pcdata->casino_pending_amount      = 0;
        ch->pcdata->casino_pending_arg[0]      = '\0';
        confirming = true;
    }
    else
    {
        if ( arg1[0] == '\0' || arg2[0] == '\0' )
        {
            send_to_char( "Syntax: roulette <amount> <bet>\n\r", ch );
            send_to_char( "  Even-money bets  (1:1): red  black  even  odd  low(1-18)  high(19-36)\n\r", ch );
            send_to_char( "  Dozen bets       (2:1): first(1-12)  second(13-24)  third(25-36)\n\r", ch );
            send_to_char( "  Straight-up     (35:1): 0  1  2  ...  36\n\r", ch );
            send_to_char( "  Zero (0) loses all even-money and dozen bets.\n\r", ch );
            return;
        }

        if ( !parse_long_value(arg1, &amount) )
        {
            send_to_char( "Specify a numeric amount.  Syntax: roulette <amount> <bet>\n\r", ch );
            return;
        }

        if ( amount < CASINO_BET_MIN )
        {
            snprintf( buf, sizeof(buf), "Minimum bet is %ld gold.\n\r", CASINO_BET_MIN );
            send_to_char( buf, ch );
            return;
        }

        if ( amount > CASINO_BET_MAX )
        {
            snprintf( buf, sizeof(buf), "Maximum bet is %ld gold.\n\r", CASINO_BET_MAX );
            send_to_char( buf, ch );
            return;
        }
    }

    if ( !has_enough_gold( ch, amount ) )
    {
        send_to_char( "You don't have enough gold for that bet.\n\r", ch );
        return;
    }

    /* --- validate bet type --- */
    wins = false;
    net  = amount;

    if ( is_number(arg2) )
    {
        if ( !parse_long_value(arg2, &straight_pick)
        ||   straight_pick < 0 || straight_pick > 36 )
        {
            send_to_char( "Straight-up bets must be a number from 0 to 36.\n\r", ch );
            return;
        }
        straight_bet = true;
        /* Validated OK -- spin and evaluate below */
    }
    else if ( str_cmp(arg2,"red")  && str_cmp(arg2,"black") &&
              str_cmp(arg2,"even") && str_cmp(arg2,"odd")   &&
              str_cmp(arg2,"low")  && str_cmp(arg2,"high")  &&
              str_prefix(arg2,"first")  && str_cmp(arg2,"1st") &&
              str_prefix(arg2,"second") && str_cmp(arg2,"2nd") &&
              str_prefix(arg2,"third")  && str_cmp(arg2,"3rd") )
    {
        send_to_char( "Valid bets: red black even odd low high first second third 0-36\n\r", ch );
        return;
    }

    /* --- confirmation prompt for large bets --- */
    if ( !confirming && amount > CASINO_CONFIRM_THRESHOLD )
    {
        ch->pcdata->casino_pending_amount = amount;
        ch->pcdata->casino_pending_game   = CASINO_PENDING_ROULETTE;
        toc_strlcpy( ch->pcdata->casino_pending_arg, arg2,
                 sizeof(ch->pcdata->casino_pending_arg) );
        snprintf( buf, sizeof(buf),
            "That's a big bet!  You want to wager %ld gold on %s?\n\r"
            "Type 'roulette confirm' to proceed, or 'roulette cancel' to back out.\n\r",
            amount, arg2 );
        send_to_char( buf, ch );
        return;
    }

    /* --- spin the wheel --- (luck spins a losing bet once more) */
    for ( round = 0; ; round++ )
    {
        wins = false;
        net  = amount;
        spin  = number_range( 0, 36 );
        color = ( spin == 0 ) ? "green" : IS_RED[spin] ? "red" : "black";

        snprintf( buf, sizeof(buf),
            "The wheel spins... the ball settles on %d (%s).\n\r", spin, color );
        send_to_char( buf, ch );

        /* --- evaluate --- */
        if ( straight_bet )
        {
            if ( spin == straight_pick ) { wins = true; net = 35 * amount; }
        }
        else if ( !str_cmp(arg2, "red") )
        {
            if ( spin != 0 && IS_RED[spin] ) { wins = true; }
        }
        else if ( !str_cmp(arg2, "black") )
        {
            if ( spin != 0 && !IS_RED[spin] ) { wins = true; }
        }
        else if ( !str_cmp(arg2, "even") )
        {
            if ( spin != 0 && spin % 2 == 0 ) { wins = true; }
        }
        else if ( !str_cmp(arg2, "odd") )
        {
            if ( spin != 0 && spin % 2 != 0 ) { wins = true; }
        }
        else if ( !str_cmp(arg2, "low") )
        {
            if ( spin >= 1 && spin <= 18 ) { wins = true; }
        }
        else if ( !str_cmp(arg2, "high") )
        {
            if ( spin >= 19 && spin <= 36 ) { wins = true; }
        }
        else if ( !str_prefix(arg2, "first")  || !str_cmp(arg2, "1st") )
        {
            if ( spin >= 1 && spin <= 12 ) { wins = true; net = 2 * amount; }
        }
        else if ( !str_prefix(arg2, "second") || !str_cmp(arg2, "2nd") )
        {
            if ( spin >= 13 && spin <= 24 ) { wins = true; net = 2 * amount; }
        }
        else /* third / 3rd */
        {
            if ( spin >= 25 && spin <= 36 ) { wins = true; net = 2 * amount; }
        }
        if ( wins || round > 0 || !luck_second_chance( ch, "the wheel" ) )
            break;
    }

    /* --- settle --- */
    add_money( ch, -amount );

    if ( wins )
    {
        add_money( ch, amount + net );
        casino_record_total( ch, true, net );
        if ( straight_bet )
            achievement_record_event(
                ch, ACHIEVEMENT_EVENT_ROULETTE_STRAIGHT, true );
        snprintf( buf, sizeof(buf),
            "You win!  Net gain: %ld gold.  (Balance: %ld gold)\n\r",
            net, query_gold(ch) );
    }
    else
    {
        casino_record_total( ch, false, amount );
        snprintf( buf, sizeof(buf),
            "You lose %ld gold.  (Balance: %ld gold)\n\r",
            amount, query_gold(ch) );
    }
    send_to_char( buf, ch );

    act( "$n places a bet on the roulette wheel.", ch, NULL, NULL, TO_ROOM );
    return;
}

/* -----------------------------------------------------------------------
 * do_poker -- no-hold video poker (dealt once, pays on hand rank)
 *   Usage: poker <amount>  (min 5 gold, max 200 gold)
 * ----------------------------------------------------------------------- */

/* NOTE: POKER_BET_MAX (200) is intentionally below CASINO_CONFIRM_THRESHOLD (500).
 * This means the confirm/cancel prompt will never fire for poker.
 * If the poker limit is raised above 500, confirm will engage automatically. */
#define POKER_BET_MIN  5L
#define POKER_BET_MAX  200L

typedef struct { int rank; int suit; } PokerCard;

static const char * const PRANK[13] =
    { "2","3","4","5","6","7","8","9","10","J","Q","K","A" };
static const char PSUIT[4] = { 'c', 'd', 'h', 's' };

static void poker_deal( PokerCard hand[5] )
{
    int deck[52], i, j, tmp;
    for ( i = 0; i < 52; i++ ) deck[i] = i;
    for ( i = 0; i < 5; i++ )
    {
        j = number_range( i, 51 );
        tmp = deck[i]; deck[i] = deck[j]; deck[j] = tmp;
        hand[i].rank = deck[i] % 13;
        hand[i].suit = deck[i] / 13;
    }
}

/* Returns: 8=royal 7=str.flush 6=quads 5=full 4=flush 3=straight
 *          2=trips 1=two-pair  0=jacks+ -1=nothing              */
static int poker_eval( PokerCard h[5] )
{
    int cnt[13] = {0};
    int scnt[4] = {0};
    int i, pairs, trips, quads, ph;
    bool fl, str;

    for ( i = 0; i < 5; i++ ) { cnt[h[i].rank]++; scnt[h[i].suit]++; }

    fl = false;
    for ( i = 0; i < 4; i++ ) if ( scnt[i] == 5 ) { fl = true; break; }

    str = false;
    {
        int uniq = 0, mn = 0, k;
        for ( k = 0; k < 13; k++ ) if ( cnt[k] ) uniq++;
        if ( uniq == 5 )
        {
            /* wheel: A-2-3-4-5 */
            if ( cnt[12] && cnt[0] && cnt[1] && cnt[2] && cnt[3] )
                str = true;
            else
            {
                bool ok = true;
                while ( !cnt[mn] ) mn++;
                for ( k = mn; k < mn + 5; k++ )
                    if ( k >= 13 || !cnt[k] ) { ok = false; break; }
                if ( ok ) str = true;
            }
        }
    }

    pairs = trips = quads = 0; ph = -1;
    for ( i = 0; i < 13; i++ )
    {
        if      ( cnt[i] == 2 ) { pairs++; ph = i; }
        else if ( cnt[i] == 3 ) trips++;
        else if ( cnt[i] == 4 ) quads++;
    }

    /* Royal flush: 10-J-Q-K-A of same suit */
    if ( fl && cnt[8] && cnt[9] && cnt[10] && cnt[11] && cnt[12] ) return 8;
    if ( fl && str )      return 7;
    if ( quads )          return 6;
    if ( trips && pairs ) return 5;
    if ( fl )             return 4;
    if ( str )            return 3;
    if ( trips )          return 2;
    if ( pairs >= 2 )     return 1;
    if ( pairs == 1 && ph >= 9 ) return 0;  /* jacks or better */
    return -1;
}

void do_poker( CHAR_DATA *ch, char *argument )
{
    static const char * const HAND_NAME[9] = {
        "Jacks or Better", "Two Pair",   "Three of a Kind", "Straight",
        "Flush",           "Full House",  "Four of a Kind",
        "Straight Flush",  "Royal Flush"
    };
    /* Net multiplier on the wagered amount (return = stake + mult*stake) */
    static const int PAYOUT[9] = { 0, 1, 2, 3, 5, 7, 10, 20, 100 };

    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char hand_str[64];
    long amount;
    PokerCard hand[5];
    int rank, i;
    int round;
    bool confirming = false;

    if ( IS_NPC(ch) )
    {
        send_to_char( "NPCs cannot gamble.\n\r", ch );
        return;
    }

    if ( !in_casino(ch) )
    {
        send_to_char( "You need to be in the casino to play video poker.\n\r", ch );
        return;
    }

    one_argument( argument, arg );

    /* --- cancel branch --- */
    if ( !str_cmp( arg, "cancel" ) )
    {
        if ( ch->pcdata->casino_pending_game == CASINO_PENDING_POKER )
        {
            ch->pcdata->casino_pending_game   = 0;
            ch->pcdata->casino_pending_amount = 0;
            ch->pcdata->casino_pending_arg[0] = '\0';
            send_to_char( "Poker bet cancelled.\n\r", ch );
        }
        else
            send_to_char( "You have no pending poker bet to cancel.\n\r", ch );
        return;
    }

    /* --- confirm branch --- */
    if ( !str_cmp( arg, "confirm" ) )
    {
        if ( ch->pcdata->casino_pending_game != CASINO_PENDING_POKER
          || ch->pcdata->casino_pending_amount <= 0 )
        {
            send_to_char( "You have no pending poker bet to confirm.\n\r", ch );
            return;
        }
        amount    = ch->pcdata->casino_pending_amount;
        ch->pcdata->casino_pending_game        = 0;
        ch->pcdata->casino_pending_amount      = 0;
        ch->pcdata->casino_pending_arg[0]      = '\0';
        confirming = true;
    }
    else
    {
        if ( arg[0] == '\0' )
        {
            snprintf( buf, sizeof(buf),
                "Syntax: poker <amount>  (min %ld gold, max %ld gold)\n\r",
                POKER_BET_MIN, POKER_BET_MAX );
            send_to_char( buf, ch );
            send_to_char( "Payouts (net multiple of wager):\n\r", ch );
            send_to_char( "  Royal Flush    -- 100x\n\r", ch );
            send_to_char( "  Straight Flush --  20x\n\r", ch );
            send_to_char( "  Four of a Kind --  10x\n\r", ch );
            send_to_char( "  Full House     --   7x\n\r", ch );
            send_to_char( "  Flush          --   5x\n\r", ch );
            send_to_char( "  Straight       --   3x\n\r", ch );
            send_to_char( "  Three of a Kind --  2x\n\r", ch );
            send_to_char( "  Two Pair       --   1x\n\r", ch );
            send_to_char( "  Jacks or Better -- push\n\r", ch );
            return;
        }

        if ( !parse_long_value(arg, &amount) )
        {
            send_to_char( "Specify a numeric amount.  Syntax: poker <amount>\n\r", ch );
            return;
        }

        if ( amount < POKER_BET_MIN )
        {
            snprintf( buf, sizeof(buf), "Minimum bet is %ld gold.\n\r", POKER_BET_MIN );
            send_to_char( buf, ch );
            return;
        }

        if ( amount > POKER_BET_MAX )
        {
            snprintf( buf, sizeof(buf), "Maximum bet is %ld gold.\n\r", POKER_BET_MAX );
            send_to_char( buf, ch );
            return;
        }
    }

    if ( !has_enough_gold( ch, amount ) )
    {
        send_to_char( "You don't have enough gold for that bet.\n\r", ch );
        return;
    }

    /* --- confirmation prompt for large bets --- */
    if ( !confirming && amount > CASINO_CONFIRM_THRESHOLD )
    {
        ch->pcdata->casino_pending_amount = amount;
        ch->pcdata->casino_pending_game   = CASINO_PENDING_POKER;
        ch->pcdata->casino_pending_arg[0] = '\0';
        snprintf( buf, sizeof(buf),
            "That's a big bet!  You want to wager %ld gold on video poker?\n\r"
            "Type 'poker confirm' to proceed, or 'poker cancel' to back out.\n\r",
            amount );
        send_to_char( buf, ch );
        return;
    }

    add_money( ch, -amount );

    /* Luck deals a losing hand once more (luck_second_chance); the first
       hand is shown. */
    for ( round = 0; ; round++ )
    {
        poker_deal( hand );
        rank = poker_eval( hand );
        if ( rank != -1 || round > 0 )
            break;
        {
            char first[64];

            first[0] = '\0';
            for ( i = 0; i < 5; i++ )
            {
                char card[8];
                snprintf( card, sizeof(card), "%s%c", PRANK[hand[i].rank], PSUIT[hand[i].suit] );
                toc_strlcat( first, card, sizeof(first) );
                if ( i < 4 ) toc_strlcat( first, " ", sizeof(first) );
            }
            if ( !luck_roll( ch, LUCK_RETRY_STEP ) )
                break;
            snprintf( buf, sizeof(buf), "Your hand: [ %s ] -- nothing.\n\r", first );
            send_to_char( buf, ch );
            send_to_char( "{0ALuck is with you: the dealer deals again!{00\n\r", ch );
        }
    }

    /* Build a readable hand string: "Ac Kc Qc Jc 10c" */
    hand_str[0] = '\0';
    for ( i = 0; i < 5; i++ )
    {
        char card[8];
        snprintf( card, sizeof(card), "%s%c", PRANK[hand[i].rank], PSUIT[hand[i].suit] );
        toc_strlcat( hand_str, card, sizeof(hand_str) );
        if ( i < 4 ) toc_strlcat( hand_str, " ", sizeof(hand_str) );
    }

    snprintf( buf, sizeof(buf), "Your hand: [ %s ]\n\r", hand_str );
    send_to_char( buf, ch );

    if ( rank == -1 )
    {
        casino_record_total( ch, false, amount );
        snprintf( buf, sizeof(buf),
            "No winning hand.  You lose %ld gold.  (Balance: %ld gold)\n\r",
            amount, query_gold(ch) );
        send_to_char( buf, ch );
    }
    else if ( rank == 0 )
    {
        /* Push: return the stake -- no win, no loss */
        add_money( ch, amount );
        snprintf( buf, sizeof(buf),
            "%s -- push!  Your %ld gold is returned.  (Balance: %ld gold)\n\r",
            HAND_NAME[rank], amount, query_gold(ch) );
        send_to_char( buf, ch );
    }
    else
    {
        long winnings = (long)PAYOUT[rank] * amount;
        add_money( ch, amount + winnings );
        casino_record_total( ch, true, winnings );
        if ( rank == 8 )
            achievement_record_event(
                ch, ACHIEVEMENT_EVENT_POKER_ROYAL_FLUSH, true );
        snprintf( buf, sizeof(buf),
            "%s!  You win %ld gold.  (Balance: %ld gold)\n\r",
            HAND_NAME[rank], winnings, query_gold(ch) );
        send_to_char( buf, ch );
    }

    act( "$n studies a video poker terminal intently.", ch, NULL, NULL, TO_ROOM );
    return;
}



/* Old money code, left here just in case. Ungrim. | do_give*/
