/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/

/***************************************************************************
*  Automated Quest code written by Vassago of MOONGATE, moongate.ams.com   *
*  4000. Copyright (c) 1996 Ryan Addams, All Rights Reserved. Use of this  *
*  code is allowed provided you add a credit line to the effect of:        *
*  "Quest Code (c) 1996 Ryan Addams" to your logon screen with the rest    *
*  of the standard diku/rom credits. If you use this or a modified version *
*  of this code, let me know via email: moongate@moongate.ams.com. Further *
*  updates will be posted to the rom mailing list. If you'd like to get    *
*  the latest version of quest.c, please send a request to the above add-  *
*  ress. Quest Code v2.00.                                                 *
***************************************************************************/
/***************************************************************************
 * Just to toot my own horn *grin* some of the quest code was modified by  *
 * Me Gravestone to work with Times of Chaos MUD.		           *
 ***************************************************************************/

#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <ctype.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "interp.h"
#include "dungeon.h"

DECLARE_DO_FUN( do_say );
/* Object vnums for Quest Rewards */

#define QUEST_ITEM2 4639
#define QUEST_ITEM3 24
#define QUEST_ITEM4 3081
#define QUEST_ITEM5 20306
#define QUEST_ITEM_POWER 20303
#define QUEST_ITEM_GIANT 20304
#define QUEST_ITEM_FARSLAY 20305
#define QUEST_HERO_COST_BASE 7000
#define QUEST_HERO_COST_REMORT 5000
#define QUEST_ENDGAME_BOON_COST 750
#define QUEST_ENDGAME_TROPHY_COST 600
#define QUEST_ENDGAME_CACHE_COST 500

/* Object vnums for object quest 'tokens'. In Moongate, the tokens are
   things like 'the Shield of Moongate', 'the Sceptre of Moongate'. These
   items are worthless and have the rot-death flag, as they are placed
   into the world when a player receives an object quest. */

#define QUEST_OBJQUEST1 OBJ_VNUM_QUEST_TOKEN_FIRST
#define QUEST_OBJQUEST2 (OBJ_VNUM_QUEST_TOKEN_FIRST + 1)
#define QUEST_OBJQUEST3 (OBJ_VNUM_QUEST_TOKEN_FIRST + 2)
#define QUEST_OBJQUEST4 (OBJ_VNUM_QUEST_TOKEN_FIRST + 3)
#define QUEST_OBJQUEST5 (OBJ_VNUM_QUEST_TOKEN_FIRST + 4)
#define QUEST_OBJQUEST6 OBJ_VNUM_QUEST_TOKEN_LAST

/* Local functions */

void generate_quest	args(( CHAR_DATA *ch, CHAR_DATA *questman ));
static void quest_log_assigned args(( CHAR_DATA *ch ));
static void quest_log_failed args(( CHAR_DATA *ch, const char *how ));
void quest_update	args(( void ));
bool chance		args(( int num ));
void advance_level	args(( CHAR_DATA *ch, bool is_advance ));

/* CHANCE function. I use this everywhere in my code, very handy :> */

bool chance(int num)
{
    if (number_range(1,100) <= num) return true;
    else return false;
}

static bool is_automatic_quest_token( const OBJ_DATA *obj )
{
    int vnum;

    if ( obj == NULL || obj->pIndexData == NULL )
        return false;

    vnum = obj->pIndexData->vnum;
    return vnum >= OBJ_VNUM_QUEST_TOKEN_FIRST
        && vnum <= OBJ_VNUM_QUEST_TOKEN_LAST;
}

/*
 * Whose a quest's recovery token is (review, 2026-11-12). value[4] held
 * the questor's file Id plus one, with obj->owner naming them -- but the
 * Id is number_range( 0, 65535 ) and was never unique, and the name went
 * with RENAME and was never saved, so a token in a corpse made again at
 * boot was nobody's. It is bound to the character's serial now
 * (player_serial, unique and kept across a rename), written negative so
 * it can never be read for an old tag:
 *
 *    value[4] <  0   the serial -value[4], and only that character;
 *    value[4] >  0   a token tagged before (Id + 1): its questor only,
 *                    by that Id AND the name it carries, as it always
 *                    was -- somebody who merely shares the Id, or holds
 *                    one whose name is lost, cannot use it. The login
 *                    fix 20261112-quest-serial binds the ones a character
 *                    carries or keeps to their serial;
 *    value[4] == 0   bound to nobody.
 */
static int quest_token_owner_tag( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return 0;
    return -player_serial( ch );
}

bool quest_token_bound( const OBJ_DATA *obj )
{
    return is_automatic_quest_token( obj ) && obj->value[4] != 0;
}

bool quest_token_owned_by( const OBJ_DATA *obj, CHAR_DATA *ch )
{
    if ( !quest_token_bound( obj ) || ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return false;
    if ( obj->value[4] < 0 )
        return obj->value[4] == quest_token_owner_tag( ch );
    return obj->value[4] == ch->pcdata->id + 1
        && obj->owner != NULL && obj->owner[0] != '\0'
        && !str_cmp( obj->owner, ch->name );
}

static bool quest_token_belongs_to( const OBJ_DATA *obj, CHAR_DATA *ch )
{
    return quest_token_owned_by( obj, ch );
}

/* Old-Id tokens a character carries, wears or keeps in the stash, at any
   depth, bound to their serial. One whose holder's Id is not its tag, or
   that names somebody else, is left as it was: it stays unusable to the
   holder, and is never handed to somebody who merely shares the Id. A
   token's owner name is never saved, so one read from a file names
   nobody, and the file holding it is the only word on whose it is. */
static int quest_token_rebind_list( OBJ_DATA *list, CHAR_DATA *ch, int depth )
{
    OBJ_DATA *obj;
    int count = 0;

    if ( depth > 64 )
        return 0;
    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( quest_token_bound( obj ) && obj->value[4] > 0
        &&   obj->value[4] == ch->pcdata->id + 1
        &&   ( obj->owner == NULL || obj->owner[0] == '\0'
            || !str_cmp( obj->owner, ch->name ) ) )
        {
            obj->value[4] = quest_token_owner_tag( ch );
            count++;
        }
        count += quest_token_rebind_list( obj->contains, ch, depth + 1 );
    }
    return count;
}

int quest_token_rebind_legacy( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || quest_token_owner_tag( ch ) >= 0 )
        return 0;
    return quest_token_rebind_list( ch->carrying, ch, 0 )
         + quest_token_rebind_list( ch->pcdata->stash, ch, 0 );
}

static void remove_automatic_quest_tokens( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    OBJ_DATA *obj;

    FOR_EACH_OBJECT( iter, obj )
        if ( quest_token_belongs_to(obj, ch) )
            extract_obj(obj);
}

static OBJ_DATA *find_automatic_quest_token( OBJ_DATA *objects,
                                             CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;
    OBJ_DATA *found;

    for ( obj = objects; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL
        &&   obj->pIndexData->vnum == vnum
        &&   quest_token_belongs_to(obj, ch) )
            return obj;

        found = find_automatic_quest_token(obj->contains, ch, vnum);
        if ( found != NULL )
            return found;
    }

    return NULL;
}

static int add_quest_points( CHAR_DATA *ch, int amount )
{
    int granted;

    if ( ch == NULL || amount <= 0 )
        return 0;
    if ( ch->questpoints < 0 )
        ch->questpoints = 0;
    if ( ch->questpoints >= INT_MAX )
        return 0;

    granted = UMIN(amount, INT_MAX - ch->questpoints);
    ch->questpoints += granted;
    return granted;
}

/*
 * The streak bonus: +10% for each ordinary quest completed in a row, at
 * most +50% (five in a row), as the AQUEST INFO screen and HELP AQUEST
 * say.  A 2026 change let it keep climbing to +300% in shallower steps;
 * the owner set it back to +50% (Dec 3, 2026).  queststreak still counts
 * past five (WIN STREAK shows it); only the bonus stops there.
 */
static int quest_streak_bonus( const CHAR_DATA *ch )
{
    if ( ch == NULL || ch->queststreak <= 0 )
        return 0;
    return UMIN( ch->queststreak, 5 ) * 10;
}

/* ------------------------------------------------------------------ */
/*
 * Daily quests (owner's design, 2026-10-20, after World of Warcraft's).
 * AQUEST DAILY REQUEST hands out the same kind of quest as AQUEST REQUEST,
 * DAILY_QUESTS_PER_DAY of them a day (the day is UTC, time / 86400), with
 * no rush or emergency roll and DAILY_MINUTES to do it in. A daily pays
 * daily points -- apart from quest points, kept in pcdata->daily_points
 * and saved as "Daily <points> <day> <done>" -- and the usual coin, and
 * AQUEST DAILY BUY PRACTICE or TRAIN spends them. A daily stands apart from
 * the ordinary quest: it neither needs nor sets the cooldown, never touches
 * the quest streak, and losing one costs only the try.
 *
 * The daily streak is days in a row with all three done, and the day's
 * set pays more the longer it runs (daily_streak_bonus). The prices are
 * set so that a month of every daily, from a standing start, buys one
 * train (owner, 2026-10-20): 6 days at 4, 7 at 5, 16 at 6 and one at 7 is
 * 162 against a train's 160; a streak past thirty days earns about 1.3 a
 * month. A practice is a tenth of a train.
 */
#define DAILY_QUESTS_PER_DAY    3
#define DAILY_MINUTES           30
/* Giving a daily up -- abandoning it, or leaving the game with it --
   means this long before the next: otherwise a player could abandon
   and ask again until the target stood next door. Never the ordinary
   cooldown. */
#define DAILY_POINTS_PER_QUEST  1
#define DAILY_SET_BONUS         1   /* for the last of the day's three */
#define DAILY_PRACTICE_COST     16
#define DAILY_TRAIN_COST        160

/* What a set pays on top, by how many days running it makes. */
static int daily_streak_bonus( int streak )
{
    if ( streak >= 100 ) return 4;
    if ( streak >= 30 )  return 3;
    if ( streak >= 14 )  return 2;
    if ( streak >= 7 )   return 1;
    return 0;
}

/* The streak as it stands today: a day missed has ended it, even before
   the next set says so. */
static int daily_streak_now( CHAR_DATA *ch )
{
    long today = (long) ( current_time / 86400 );

    return ch->pcdata->daily_last_full >= today - 1 ? ch->pcdata->daily_streak : 0;
}

/*
 * At login: the cooldown runs while you are away too (2026-10-21).
 * quest_update counts it down only for characters in the game, so
 * Trentlin, back nine hours after his last quest, was told to wait
 * fourteen minutes; the daily's give-up wait already ran by the clock.
 */
void quest_login_cooldown( CHAR_DATA *ch )
{
    long away;

    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->nextquest <= 0
    ||   ch->pcdata->last_logout <= 0 )
        return;
    away = ( (long) current_time - ch->pcdata->last_logout ) / 60;
    if ( away <= 0 )
        return;
    ch->nextquest = (sh_int) UMAX( 0L, (long) ch->nextquest - UMIN( away, 32000L ) );
}

/* A new UTC day starts a new count. */
static void quest_daily_rollover( CHAR_DATA *ch )
{
    long today = (long) ( current_time / 86400 );

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    /* A daily taken before midnight belongs to the day it was taken:
       rolling over under it counted it toward the new day, and a third
       finished at five past midnight cost yesterday's set -- and the
       streak with it. The day turns once nothing is out. */
    if ( ch->questdaily )
        return;
    if ( ch->pcdata->daily_day != today )
    {
        ch->pcdata->daily_day = today;
        ch->pcdata->daily_done = 0;
    }
}

/*
 * Why a quest request would be refused, decided once for AQUEST REQUEST,
 * AQUEST DAILY REQUEST, AQUEST INFO, AQUEST DAILY STATUS and the staff's
 * QUESTDIAG, so what the panels say is what the questmaster does. Read
 * only: today's daily count is worked out, not rolled over. The order is
 * the handlers' own.
 */
#define QREFUSE_NONE        0
#define QREFUSE_GAMBLE      1       /* a double-or-nothing offer is pending */
#define QREFUSE_ON_QUEST    2       /* a quest is out */
#define QREFUSE_COOLDOWN    3       /* ordinary: nextquest minutes to wait */
#define QREFUSE_DAILY_DONE  4       /* daily: three done this UTC day */
#define QREFUSE_DAILY_WAIT  5       /* daily: one given up, wait it out */

/* The rest an ordinary quest given up costs: AQUEST ABORT sets it and
   AQUEST INFO quotes it, so the two cannot differ. */
static int quest_abort_rest( CHAR_DATA *ch )
{
    return ch->level >= 50 ? 7 : 15;
}

/* One toss of the questmaster's coin. TOC_GAMBLE_TOSSES (tests only) is a
   string of W and L read one toss at a time, so a test can play a loss, a
   lucky retoss and its outcome; past its end, or unset, the coin is fair. */
static bool quest_gamble_toss( void )
{
    static int next = 0;
    const char *tosses = getenv( "TOC_GAMBLE_TOSSES" );

    if ( tosses != NULL && tosses[next] != '\0' )
        return tosses[next++] == 'W';
    return chance( 50 );
}

/* An ordinary quest's points before rush, emergency and streak. */
#define QUEST_POINTS_MIN    20
#define QUEST_POINTS_MAX    30

/* Whether a quest asks for an item: 40%. TOC_QUEST_KIND (tests only),
   "item" or "kill", picks it, so a test can have a recovery quest. */
static bool quest_item_roll( void )
{
    const char *kind = getenv( "TOC_QUEST_KIND" );

    if ( kind != NULL && !str_cmp( kind, "item" ) )
        return true;
    if ( kind != NULL && !str_cmp( kind, "kill" ) )
        return false;
    return chance( 40 );
}

/* The points a gamble offer holds, collected safely: AQUEST GAMBLE NO, or
   at once for a player who said AQUEST GAMBLE NEVER. */
static void quest_gamble_collect( CHAR_DATA *ch, bool save )
{
    char buf[MAX_STRING_LENGTH];
    int claimed = ch->questgamble_pts;
    int awarded;

    if ( claimed <= 0 )
        return;
    ch->questgamble_pts = 0;
    awarded = add_quest_points( ch, claimed );
    diary_quest_points( ch, awarded );
    snprintf( buf, sizeof(buf),
        "{06You safely collect {0D%d{00{06 quest points.{00\n\r", awarded );
    send_to_char( buf, ch );
    if ( save )
        save_char_obj( ch );
}

static int quest_dailies_today( CHAR_DATA *ch )
{
    if ( ch->questdaily || ch->pcdata->daily_day == (long) ( current_time / 86400 ) )
        return ch->pcdata->daily_done;
    return 0;                       /* the day has turned; the count will too */
}

static int quest_request_refusal( CHAR_DATA *ch, bool daily )
{
    if ( ch->questgamble_pts > 0 )
        return QREFUSE_GAMBLE;
    if ( IS_SET(ch->act, PLR_QUESTOR) )
        return QREFUSE_ON_QUEST;
    if ( !daily )
        return ch->nextquest > 0 ? QREFUSE_COOLDOWN : QREFUSE_NONE;
    if ( quest_dailies_today( ch ) >= DAILY_QUESTS_PER_DAY )
        return QREFUSE_DAILY_DONE;
    if ( ch->pcdata->daily_wait_until > (long) current_time )
        return QREFUSE_DAILY_WAIT;
    return QREFUSE_NONE;
}

/* The refusal in a phrase, for the panels: "ready now" when there is none. */
static void quest_refusal_text( CHAR_DATA *ch, bool daily, char *buf, size_t size )
{
    long left;

    switch ( quest_request_refusal( ch, daily ) )
    {
    case QREFUSE_GAMBLE:
        snprintf( buf, size, "not until AQUEST GAMBLE YES or NO settles %d points",
                  ch->questgamble_pts );
        break;
    case QREFUSE_ON_QUEST:
        snprintf( buf, size, "not while a quest is out (finish it, or AQUEST ABORT)" );
        break;
    case QREFUSE_COOLDOWN:
        snprintf( buf, size, "in %d minute%s (it counts down logged out too)",
                  ch->nextquest, ch->nextquest == 1 ? "" : "s" );
        break;
    case QREFUSE_DAILY_DONE:
        left = ( (long) ( current_time / 86400 ) + 1 ) * 86400 - (long) current_time;
        snprintf( buf, size, "all %d done today; the next at 00:00 UTC, in %ldh %02ldm",
                  DAILY_QUESTS_PER_DAY, left / 3600, ( left % 3600 ) / 60 );
        break;
    case QREFUSE_DAILY_WAIT:
        left = ( ch->pcdata->daily_wait_until - (long) current_time + 59 ) / 60;
        snprintf( buf, size, "in %ld minute%s (a daily was given up)",
                  left, left == 1 ? "" : "s" );
        break;
    default:
        snprintf( buf, size, "ready now, at a questmaster" );
        break;
    }
}

/* For ADVENTURE (adventure.c): the panels' phrase, and whether a quest
   (or a daily) may be asked for now -- the same refusal, never a copy. */
bool quest_ready_phrase( CHAR_DATA *ch, bool daily, char *buf, size_t size )
{
    quest_refusal_text( ch, daily, buf, size );
    return quest_request_refusal( ch, daily ) == QREFUSE_NONE;
}

/* Work Takes Me Places: the area the quest master named, from the room
   the target stood in at assignment (questroom is never cleared). */
static void quest_note_area( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *room;

    if ( IS_NPC(ch) || is_staff( ch ) || ch->questroom <= 0
    ||   ( room = get_room_index( ch->questroom ) ) == NULL )
        return;
    achievement_note( ch, ACH_SET_QUEST_AREAS, achievement_area_id( room->area ) );
}

static void complete_daily_quest( CHAR_DATA *ch, CHAR_DATA *questman,
                                  int kills_min, int kills_max )
{
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    long reward = number_range(kills_min, kills_max)
                * black_market_kill_value( ch->level );
    int points = DAILY_POINTS_PER_QUEST;

    int streak_bonus = 0;
    bool paid;
    /* A hunt ends with the quarry dead (questmob -1); a recovery with the
       thing in hand. A Complete Assignment wants one of each. */
    int kind = ch->questobj > 0 ? 2 : 1;

    quest_daily_rollover(ch);
    if ( ch->pcdata->daily_done < 100 )
        ch->pcdata->daily_done++;
    if ( ch->pcdata->daily_done == DAILY_QUESTS_PER_DAY )
    {
        /* The set's own day, which is the day its quests were taken. */
        long set_day = ch->pcdata->daily_day;

        /* A set finished the day after the last one carries the streak
           on; any gap starts it again at one. */
        if ( ch->pcdata->daily_last_full == set_day - 1 )
            ch->pcdata->daily_streak = UMIN( ch->pcdata->daily_streak + 1, 100000 );
        else if ( ch->pcdata->daily_last_full != set_day )
            ch->pcdata->daily_streak = 1;
        ch->pcdata->daily_last_full = set_day;
        streak_bonus = daily_streak_bonus( ch->pcdata->daily_streak );
        points += DAILY_SET_BONUS + streak_bonus;
    }
    if ( ch->pcdata->daily_points <= INT_MAX - points )
        ch->pcdata->daily_points += points;

    REMOVE_BIT(ch->act, PLR_QUESTOR);
    SET_CHAR_REF( ch, questgiver, NULL );
    ch->countdown = 0;
    ch->questmob = 0;
    ch->questobj = 0;
    ch->questrush = false;
    ch->questemergency = false;
    ch->questdaily = false;
    if ( ch->pcdata->session_quests < INT_MAX )
        ch->pcdata->session_quests++;
    diary_quest_done( ch, true, points );           /* diary.c */
    quest_note_area( ch );
    achievement_record_quest(ch);
    achievement_record_event(ch, ACHIEVEMENT_EVENT_DAILY_QUEST, true);
    if ( !is_staff( ch ) )
    {
        achievement_count( ch, ACH_CTR_DAILY_QUESTS, 1 );
        achievement_note( ch, ACH_SET_DAILY_KINDS, kind );
    }
    if ( ch->pcdata->daily_done == DAILY_QUESTS_PER_DAY )
    {
        achievement_record_event(ch, ACHIEVEMENT_EVENT_DAILY_SET, true);
        if ( ch->pcdata->daily_streak >= 7 )
            achievement_record_event(ch, ACHIEVEMENT_EVENT_DAILY_STREAK_WEEK, true);
        if ( ch->pcdata->daily_streak >= 30 )
            achievement_record_event(ch, ACHIEVEMENT_EVENT_DAILY_STREAK_MONTH, true);
        if ( ch->pcdata->daily_streak >= 100 )
            achievement_record_event(ch, ACHIEVEMENT_EVENT_DAILY_STREAK_HUNDRED, true);
    }

    playlog_coin_as( "dailies" );
    paid = gain_copper(ch, UMAX(1L, reward));
    playlog_coin_as( NULL );
    format_price( UMAX(1L, reward), price, sizeof(price) );
    do_say(questman, "Your daily task is done. Well worked!");
    /* A purse at the ceiling refuses the coin; say so rather than
       announce a payment that never landed. */
    if ( paid )
        snprintf(buf, sizeof(buf), "Here's your %s - and %d daily point%s.",
            price, points, points == 1 ? "" : "s");
    else
    {
        bug( "Daily reward not paid: purse full (%d).", (int)UMIN(reward, INT_MAX) );
        snprintf(buf, sizeof(buf), "Your purse can hold no more coin - but here are %d daily point%s.",
            points, points == 1 ? "" : "s");
    }
    do_say(questman, buf);
    if ( ch->pcdata->daily_done == DAILY_QUESTS_PER_DAY )
    {
        if ( streak_bonus > 0 )
            snprintf(buf, sizeof(buf),
                "That's all three for today - day %d of your streak, %d points extra!",
                ch->pcdata->daily_streak, DAILY_SET_BONUS + streak_bonus);
        else
            snprintf(buf, sizeof(buf),
                "That's all three for today - day %d of your streak, a point extra!",
                ch->pcdata->daily_streak);
        do_say(questman, buf);
    }
    snprintf(buf, sizeof(buf),
        "You have %d daily point%s. AQUEST DAILY BUY PRACTICE (%d) or TRAIN (%d) spends them.\n\r",
        ch->pcdata->daily_points, ch->pcdata->daily_points == 1 ? "" : "s",
        DAILY_PRACTICE_COST, DAILY_TRAIN_COST);
    send_to_char(buf, ch);
    watch_log( ch, "daily quest complete: %s, %d daily points (%d today)",
        price, points, ch->pcdata->daily_done );
    save_char_obj(ch);
}

static void quest_daily_status( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    long next_day = ( (long) ( current_time / 86400 ) + 1 ) * 86400;
    long left = next_day - (long) current_time;

    int streak = daily_streak_now( ch );
    char next[200];

    quest_refusal_text( ch, true, next, sizeof(next) );
    snprintf(buf, sizeof(buf),
        "{09.-[ Daily Quests ]-------------------------------------------.{00\n\r"
        "{09|{00 Done today:   {0D%d{00 of %d   (a new day at 00:00 UTC, in %ldh %02ldm)\n\r"
        "{09|{00 Next daily:   %s\n\r"
        "{09|{00 Daily points: {0D%d{00\n\r"
        "{09|{00 Daily streak: {0D%d{00 day%s; a full day now pays {0D%d{00 extra\n\r"
        "{09|{00 Each daily pays %d point and coin; all three in a day pay %d more,\n\r"
        "{09|{00 and more again at 7, 14, 30 and 100 days running.\n\r"
        "{09|{00 A daily taken before midnight counts for the day it was taken.\n\r"
        "{09|{00 AQUEST DAILY REQUEST  take one, at a questmaster\n\r"
        "{09|{00 AQUEST DAILY BUY PRACTICE [n]  %d points each\n\r"
        "{09|{00 AQUEST DAILY BUY TRAIN [n]     %d points each\n\r"
        "{09'-------------------------------------------------------------'{00\n\r",
        quest_dailies_today( ch ), DAILY_QUESTS_PER_DAY, left / 3600, ( left % 3600 ) / 60,
        next,
        ch->pcdata->daily_points, streak, streak == 1 ? "" : "s",
        DAILY_SET_BONUS + daily_streak_bonus( streak + 1 ),
        DAILY_POINTS_PER_QUEST, DAILY_SET_BONUS,
        DAILY_PRACTICE_COST, DAILY_TRAIN_COST);
    send_to_char(buf, ch);
}

static void quest_daily_buy( CHAR_DATA *ch, char *argument )
{
    char what[MAX_INPUT_LENGTH], count[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    bool train;
    int n = 1, cost, have;

    argument = one_argument( argument, what );
    one_argument( argument, count );
    if ( what[0] != '\0' && !str_prefix( what, "practices" ) )
        train = false;
    else if ( what[0] != '\0' && !str_prefix( what, "trains" ) )
        train = true;
    else
    {
        send_to_char("Buy what? AQUEST DAILY BUY PRACTICE [n] or AQUEST DAILY BUY TRAIN [n].\n\r", ch);
        return;
    }
    if ( count[0] != '\0' )
    {
        if ( !is_number( count ) || strlen( count ) > 4
        ||   !parse_int( count, 1, 100, &n ) )
        {
            send_to_char("Buy how many? From 1 to 100.\n\r", ch);
            return;
        }
    }
    cost = n * ( train ? DAILY_TRAIN_COST : DAILY_PRACTICE_COST );
    if ( cost > ch->pcdata->daily_points )
    {
        snprintf(buf, sizeof(buf),
            "That costs %d daily points, and you have %d.\n\r",
            cost, ch->pcdata->daily_points);
        send_to_char(buf, ch);
        return;
    }
    have = train ? ch->train : ch->practice;
    if ( have > SHRT_MAX - n )
    {
        send_to_char("You cannot hold that many.\n\r", ch);
        return;
    }
    ch->pcdata->daily_points -= cost;
    if ( train )
        ch->train = (sh_int) ( ch->train + n );
    else
        ch->practice = (sh_int) ( ch->practice + n );
    snprintf(buf, sizeof(buf),
        "You trade %d daily point%s for %d %s%s. %d point%s left.\n\r",
        cost, cost == 1 ? "" : "s", n, train ? "train" : "practice",
        n == 1 ? "" : "s", ch->pcdata->daily_points,
        ch->pcdata->daily_points == 1 ? "" : "s");
    send_to_char(buf, ch);
    watch_log( ch, "daily points: %d spent on %d %s", cost, n, train ? "trains" : "practices" );
    if ( train )
        achievement_record_event( ch, ACHIEVEMENT_EVENT_DAILY_TRAIN, true );
    save_char_obj(ch);
}

static void quest_daily_request( CHAR_DATA *ch )
{
    CHAR_DATA *questman;
    char buf[MAX_STRING_LENGTH];
    int refusal;

    for ( questman = ch->in_room != NULL ? ch->in_room->people : NULL;
          questman != NULL; questman = questman->next_in_room )
        if ( IS_NPC(questman) && IS_SET(questman->act, ACT_QUESTM) )
            break;
    if ( questman == NULL )
    {
        send_to_char("Daily quests are handed out by a questmaster.\n\r", ch);
        return;
    }
    if ( questman->fighting != NULL )
    {
        send_to_char("Wait until the fighting stops.\n\r", ch);
        return;
    }
    refusal = quest_request_refusal( ch, true );
    if ( refusal == QREFUSE_GAMBLE )
    {
        send_to_char(
            "Resolve your pending AQUEST GAMBLE offer before requesting another quest.\n\r", ch);
        return;
    }
    act( "$n asks $N for the day's work.", ch, NULL, questman, TO_ROOM );
    act( "You ask $N for the day's work.", ch, NULL, questman, TO_CHAR );
    if ( refusal == QREFUSE_ON_QUEST )
    {
        snprintf(buf, sizeof(buf), "Finish the quest you have first, %s.", ch->name);
        do_say(questman, buf);
        return;
    }
    if ( refusal == QREFUSE_DAILY_DONE )
    {
        do_say(questman, "You've done your three for today. Come back tomorrow!");
        return;
    }
    if ( refusal == QREFUSE_DAILY_WAIT )
    {
        long minutes = ( ch->pcdata->daily_wait_until - (long) current_time + 59 ) / 60;

        snprintf(buf, sizeof(buf),
            "You gave the last one up, %s. Come back in %ld minute%s.",
            ch->name, minutes, minutes == 1 ? "" : "s");
        do_say(questman, buf);
        return;
    }

    {
        /* generate_quest sets the ordinary cooldown when it finds nothing;
           a daily never touches it. */
        sh_int nextquest = ch->nextquest;

        remove_automatic_quest_tokens(ch);
        SET_CHAR_REF( ch, questgiver, NULL );
        ch->questmob = 0;
        ch->questobj = 0;
        ch->countdown = 0;
        ch->questrush = false;
        ch->questemergency = false;
        ch->questdaily = false;
        generate_quest(ch, questman);
        ch->nextquest = nextquest;
    }
    if ( ch->questmob > 0 || ch->questobj > 0 )
    {
        ch->countdown = (sh_int) DAILY_MINUTES;
        ch->questdaily = true;
        SET_BIT(ch->act, PLR_QUESTOR);
        quest_log_assigned(ch);
        snprintf(buf, sizeof(buf),
            "That's daily task %d of %d. You have %d minutes.",
            ch->pcdata->daily_done + 1, DAILY_QUESTS_PER_DAY, ch->countdown);
        do_say(questman, buf);
    }
    save_char_obj(ch);
}

/* AQUEST DAILY [REQUEST | BUY PRACTICE|TRAIN [n]] */
static void quest_daily( CHAR_DATA *ch, char *arg2, char *argument )
{
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    /* STATUS is a view and changes nothing (review, 2026-10-22): it
       works today's count out with quest_dailies_today. Only the paths
       that act roll the day over. */
    if ( arg2[0] == '\0' || !str_prefix( arg2, "status" ) )
        quest_daily_status(ch);
    else if ( !str_prefix( arg2, "request" ) )
    {
        quest_daily_rollover(ch);
        quest_daily_request(ch);
    }
    else if ( !str_prefix( arg2, "buy" ) )
    {
        quest_daily_rollover(ch);
        quest_daily_buy(ch, argument);
    }
    else
        send_to_char("Syntax: AQUEST DAILY [REQUEST | BUY PRACTICE [n] | BUY TRAIN [n]]\n\r", ch);
}

/*
 * The coin is counted in kills at the questor's level (the same measure
 * the black market prices by), kills_min to kill_max of them. It was a
 * flat one to thirty gold at every level, so a level 50 -- whose every
 * kill drops some thirteen platinum -- was told "Here's your 3 gold -
 * well earned!" (2026-10-20 channel log). A rush doubles the coin and an
 * emergency multiplies it as it does the points: the quest master
 * promises "double your reward", not double the points.
 *
 * Halved on 2026-11-22 (owner: "tweak down the platinum"): a level 53
 * on a long streak was paid 4-12 and 6-12 kills a quest, twice that on a
 * rush, and quests had become two thirds of his income -- 1,370 platinum
 * against 780 from everything he killed in the same hours. The coin is a
 * side of a quest; the quest points, which the streak raises, are its pay.
 */
static void complete_automatic_quest_body( CHAR_DATA *ch, CHAR_DATA *questman,
                                           int kills_min, int kills_max )
{
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    bool completed_rush = ch->questrush;
    bool completed_emergency = ch->questemergency;
    bool completed_last_minute = ch->countdown == 1;
    /* 20 to 30 (owner, Dec 11, 2026, after Alaric: "the randomness of
       qps is odd. I'm at like 50-60 percent bonus and I think I got like
       18qps"). It was 10 to 40: the same 25 on average, but a quest could
       pay a quarter of the next, and a 50% streak bonus on a 12 read as
       nothing. The sum is shown, so the bonus is seen to count. */
    int base_points = number_range( QUEST_POINTS_MIN, QUEST_POINTS_MAX );
    int pointreward = base_points;
    long reward = number_range(kills_min, kills_max)
                * black_market_kill_value( ch->level );
    int streak_bonus = quest_streak_bonus(ch);
    char sum[MAX_INPUT_LENGTH];
    bool paid;

    /* A daily is paid in daily points, apart from all of this. */
    if ( ch->questdaily )
    {
        complete_daily_quest( ch, questman, kills_min, kills_max );
        return;
    }

    /* An emergency replaces the rush multiplier rather than stacking
       with it: the two are alternatives at request time and a quest is
       never both. The streak bonus applies on top of whichever landed,
       the same as it always has. */
    if ( completed_emergency )
        pointreward *= QUEST_EMERGENCY_MULTIPLIER;
    else if ( completed_rush )
        pointreward *= 2;
    pointreward += (pointreward * streak_bonus) / 100;
    {
        char mult[32] = "", streak[32] = "";

        if ( completed_emergency || completed_rush )
            snprintf( mult, sizeof(mult), ", x%d %s",
                      completed_emergency ? QUEST_EMERGENCY_MULTIPLIER : 2,
                      completed_emergency ? "emergency" : "rush" );
        if ( streak_bonus > 0 )
            snprintf( streak, sizeof(streak), ", +%d%% streak", streak_bonus );
        snprintf( sum, sizeof(sum), "Quest points: %d for the quest%s%s = %d.\n\r",
                  base_points, mult, streak, pointreward );
    }
    if ( completed_emergency )
        reward *= QUEST_EMERGENCY_MULTIPLIER;
    else if ( completed_rush )
        reward *= 2;
    reward = UMAX( 1L, reward );

    switch (number_range(0, 2))
    {
        case 0: do_say(questman, "Excellent work! The realm is in your debt!"); break;
        case 1: do_say(questman, "Splendid - you've returned victorious!"); break;
        default: do_say(questman, "Well done! I knew you were right for the job."); break;
    }

    if ( !IS_NPC(ch) && ch->pcdata->session_quests < INT_MAX )
        ch->pcdata->session_quests++;
    diary_quest_done( ch, false, 0 );           /* diary.c: points at the gamble */
    if ( completed_emergency )
        do_say(questman,
            "You answered the emergency in time - the realm will not "
            "forget this!");
    else if ( completed_rush )
        do_say(questman,
            "Rush contract fulfilled - your double reward is well earned!");
    if ( ch->queststreak > 0 )
    {
        snprintf(buf, sizeof(buf),
            "Streak of %d in a row! A +%d%% bonus has been added!",
            ch->queststreak + 1, streak_bonus);
        do_say(questman, buf);
    }

    REMOVE_BIT(ch->act, PLR_QUESTOR);
    SET_CHAR_REF( ch, questgiver, NULL );
    ch->countdown = 0;
    ch->questmob = 0;
    ch->questobj = 0;
    ch->questrush = false;
    ch->questemergency = false;
    ch->questdaily = false;
    if ( ch->queststreak < 0 )
        ch->queststreak = 0;
    if ( ch->queststreak < SHRT_MAX )
        ch->queststreak++;

    quest_note_area( ch );
    achievement_record_quest(ch);
    if ( completed_rush )
        achievement_record_event(ch, ACHIEVEMENT_EVENT_QUEST_RUSH, true);
    if ( completed_emergency )
        achievement_record_event(ch, ACHIEVEMENT_EVENT_QUEST_EMERGENCY, true);
    if ( !is_staff( ch ) )
    {
        if ( completed_rush )
            achievement_count( ch, ACH_CTR_RUSH_QUESTS, 1 );
        if ( completed_emergency )
            achievement_count( ch, ACH_CTR_EMERGENCY_QUESTS, 1 );
    }
    if ( completed_last_minute )
        achievement_record_event(ch, ACHIEVEMENT_EVENT_QUEST_LAST_MINUTE, true);

    paid = gain_copper(ch, reward);
    ch->questgamble_pts = (sh_int)pointreward;
    format_price( reward, price, sizeof(price) );
    watch_log( ch, "quest complete: %s%s, %d quest points%s%s (streak bonus %d%%)",
        price, paid ? "" : " (not paid: purse full)", pointreward,
        completed_rush ? ", rush" : "",
        completed_emergency ? ", emergency" : "", streak_bonus );
    if ( paid )
        snprintf(buf, sizeof(buf), "Here's your %s - well earned!", price);
    else
    {
        bug( "Quest reward not paid: purse full (%d).", (int)UMIN(reward, INT_MAX) );
        snprintf(buf, sizeof(buf), "Your purse can hold no more coin - but the points are yours.");
    }
    do_say(questman, buf);
    send_to_char( sum, ch );
    /* AQUEST GAMBLE NEVER: collected at once, no offer (players' logs,
       2026-11-13: declined 37 times of 37). */
    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_NOGAMBLE) )
        quest_gamble_collect( ch, false );
    else
    {
    send_to_char(
        "{09.-[ Double-or-Nothing Gamble Offer ]-------------------------.{00\n\r", ch);
    snprintf(buf, sizeof(buf),
        "{09|{00 {04Earned :{00 {0D%d{00 quest points\n\r"
        "{09|{00 {06Win     :{00 50%% chance to earn {0D%d{00 pts\n\r"
        "{09|{00 {07Lose    :{00 50%% chance to earn {0D0{00 pts\n\r"
        "{09|{00  Type {0DAQUEST GAMBLE YES{00 or {0DAQUEST GAMBLE NO{00\n\r"
        "{09|{00  ({0DAQUEST GAMBLE NEVER{00 always collects, no offer.)\n\r"
        "{09'---------------------------------------------------------------'{00\n\r",
        pointreward, pointreward * 2);
    send_to_char(buf, ch);
    }

    ch->nextquest = ch->level >= 50 ? 5 : 15;
    save_char_obj(ch);
}

/* A quest (ordinary or daily) paid out is a restore point (owner,
   2026-10-23): the character as the reward left them. */
static void complete_automatic_quest( CHAR_DATA *ch, CHAR_DATA *questman,
                                      int kills_min, int kills_max )
{
    bool was_questor = !IS_NPC(ch) && IS_SET( ch->act, PLR_QUESTOR );
    bool daily = ch->questdaily;
    int qp = ch->questpoints;
    int dp = ch->pcdata != NULL ? ch->pcdata->daily_points : 0;
    long coin = coins_to_copper( ch );
    const char *kind = daily ? "daily" : ch->questemergency ? "emergency"
                     : ch->questrush ? "rush" : "ordinary";
    int streak = ch->queststreak;
    int target = ch->questmob;
    int level = ch->level;

    complete_automatic_quest_body( ch, questman, kills_min, kills_max );
    if ( !IS_NPC(ch) )
    {
        char detail[200];
        bool done = was_questor && !IS_SET( ch->act, PLR_QUESTOR );

        if ( done )
            gmcp_play_sound( ch, "quest" );

        /* What the reward came to, for the play journal (review,
           2026-11-03). Done means the quest is no longer held. The
           points an ordinary quest pays are offered to the gamble and
           reach questpoints only after it, so "offered" is what was
           earned (2026-11-05); the kind, streak, level and target let
           the coin be held against what the contract promised. */
        snprintf( detail, sizeof(detail),
                  "%s qp=%d->%d offered=%d daily=%d->%d coin=%+ld kill=%ld"
                  " streak=%d level=%d target=%d",
                  kind, qp, ch->questpoints,
                  daily || !done ? 0 : ch->questgamble_pts,
                  dp, ch->pcdata != NULL ? ch->pcdata->daily_points : 0,
                  coins_to_copper( ch ) - coin, black_market_kill_value( level ),
                  streak, level, target );
        playlog_outcome( ch, "quest-complete",
                         done ? "success" : "refusal",
                         "-", NULL, detail );
        player_snapshot_milestone( ch, "quest", true );
    }
}

static void credit_automatic_quest_kill( CHAR_DATA *ch, int target_vnum )
{
    if ( ch == NULL || IS_NPC(ch)
    ||   !IS_SET(ch->act, PLR_QUESTOR)
    ||   ch->questmob != target_vnum )
        return;

    send_to_char("You have almost finished your QUEST!\n\r", ch);
    send_to_char(
        "Return to any questmaster before it is too late!\n\r", ch);
    alignment_quest_kill(ch, get_mob_index(target_vnum));
    ch->questmob = -1;
    save_char_obj(ch);
}

void quest_record_kill( CHAR_DATA *killer, CHAR_DATA *victim )
{
    CHAR_DATA *credit;
    CHAR_DATA *member;
    int target_vnum;

    if ( victim == NULL || !IS_NPC(victim) || victim->pIndexData == NULL
    ||   victim->in_room == NULL )
        return;

    credit = killer;
    if ( credit != NULL && IS_NPC(credit) && credit->master != NULL
    &&   !IS_NPC(credit->master) )
        credit = credit->master;
    if ( credit == NULL || IS_NPC(credit) )
        return;

    target_vnum = victim->pIndexData->vnum;
    credit_automatic_quest_kill(credit, target_vnum);
    for ( member = victim->in_room->people; member != NULL;
          member = member->next_in_room )
    {
        if ( IS_NPC(member)
	||   member == credit
	||   !is_same_group(member, credit) )
            continue;

	credit_automatic_quest_kill(member, target_vnum);
    }
}

void quest_handle_logout( CHAR_DATA *ch )
{
    bool daily;

    if ( ch == NULL || IS_NPC(ch) || !IS_SET(ch->act, PLR_QUESTOR) )
        return;
    daily = ch->questdaily;

    remove_automatic_quest_tokens(ch);
    REMOVE_BIT(ch->act, PLR_QUESTOR);
    SET_CHAR_REF( ch, questgiver, NULL );
    ch->countdown = 0;
    ch->questmob = 0;
    ch->questobj = 0;
    ch->questrush = false;
    ch->questemergency = false;
    ch->questdaily = false;
    if ( daily )
    {
        if ( ch->pcdata != NULL )
            ch->pcdata->daily_wait_until = (long) current_time + DAILY_GIVE_UP_WAIT;
        send_to_char( "Leaving the game abandons your daily quest.\n\r", ch );
        return;
    }
    ch->queststreak = 0;
    ch->nextquest = ch->level >= 50 ? 5 : 15;
    send_to_char(
        "Leaving the game abandons your active quest and breaks its streak.\n\r",
        ch);
}

static void quest_show_commands( CHAR_DATA *ch )
{
    send_to_char(
	"{09.-[ AQUEST Commands ]-----------------------------------------.{00\n\r"
	"{09|{00  {04INFO     {00 View quest status or summary\n\r"
	"{09|{00  {04POINTS   {00 Check your quest point balance\n\r"
	"{09|{00  {04TIME     {00 Check your quest timer\n\r"
	"{09|{00  {04GAMBLE   {00 Double-or-nothing your pending points\n\r"
	"{09|{00  {04DAILY    {00 Daily quests and their points (DAILY REQUEST, BUY)\n\r"
	"{09|{00\n\r"
	"{09|{00  {01At a questmaster:{00\n\r"
	"{09|{00  {04REQUEST  {00 Seek a quest from the questmaster\n\r"
	"{09|{00  {04COMPLETE {00 Turn in a finished quest\n\r"
	"{09|{00  {04LIST     {00 Browse the quest shop\n\r"
	"{09|{00  {04BUY      {00 Purchase a quest reward\n\r"
	"{09|{00  {04ABORT    {00 Give up your current quest\n\r"
	"{09'---------------------------------------------------------------'{00\n\r",
	ch);
}

/* The main quest function */

void do_quest(CHAR_DATA *ch, char *argument)
{
    CHAR_DATA *questman;
    OBJ_DATA *obj=NULL;
    OBJ_INDEX_DATA *questinfoobj;
    OBJ_INDEX_DATA *reward_index;
    MOB_INDEX_DATA *questinfo;
    char buf [MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];

    feature_used( ch, FEAT_QUEST );
    argument = one_argument(argument, arg1);
    argument = one_argument(argument, arg2);

    if (!str_prefix(arg1, "info") && arg1[0] != '\0')
    {
	if (IS_SET(ch->act, PLR_QUESTOR))
	{
	    /* Active quest status panel */
	    send_to_char(
		"{09.-[ Quest Status ]--------------------------------------------.{00\n\r", ch);
	    if (ch->questmob == -1)
	    {
		snprintf(buf, sizeof(buf),
		    "{09|{00 {04Type  :{00 Quest nearly done!\n\r"
		    "{09|{00 {04Return:{00 {06Report to any questmaster right away!{00\n\r");
		send_to_char(buf, ch);
	    }
	    else if (ch->questobj > 0)
	    {
		questinfoobj = get_obj_index(ch->questobj);
		if (questinfoobj != NULL)
		{
		    snprintf(buf, sizeof(buf),
			"{09|{00 {04Type  :{00 Recovery Quest\n\r"
			"{09|{00 {04Target:{00 {0DRecover {01%s{00\n\r",
			questinfoobj->short_descr);
		    send_to_char(buf, ch);
		}
	    }
	    else if (ch->questmob > 0)
	    {
		questinfo = get_mob_index(ch->questmob);
		if (questinfo != NULL)
		{
		    snprintf(buf, sizeof(buf),
			"{09|{00 {04Type  :{00 Kill Quest\n\r"
			"{09|{00 {04Target:{00 {07Slay %s{00\n\r",
			questinfo->short_descr);
		    send_to_char(buf, ch);
		}
	    }
	    if (ch->countdown > 0)
	    {
		const char *tcol = (ch->countdown <= 3) ? "{0C" : "{0D";
		snprintf(buf, sizeof(buf),
		    "{09|{00 {04Timer :{00 %s%d minute%s remaining{00\n\r",
		    tcol, ch->countdown,
		    ch->countdown == 1 ? "" : "s");
		send_to_char(buf, ch);
	    }
	    if (ch->questdaily)
		send_to_char(
		    "{09|{00 {0BDaily task - pays coin and daily points, not quest points.{00\n\r", ch);
	    else if (ch->questemergency)
		send_to_char(
		    "{09|{00 {0C** EMERGENCY CONTRACT - five times the reward if you make it! **{00\n\r", ch);
	    else if (ch->questrush)
		send_to_char(
		    "{09|{00 {0C** RUSH CONTRACT - double reward for finishing on time! **{00\n\r", ch);
	    /* A daily neither pays nor costs the streak. */
	    if (ch->queststreak > 0 && !ch->questdaily)
	    {
		int bonus_pct = quest_streak_bonus(ch);
		snprintf(buf, sizeof(buf),
		    "{09|{00 {06Streak:{00 {0D%d{00 win%s in a row"
		    " ({0D+%d%%{00 bonus on completion)\n\r",
		    ch->queststreak,
		    ch->queststreak == 1 ? "" : "s",
		    bonus_pct);
		send_to_char(buf, ch);
	    }
	    /* What another request needs, and what giving up costs -- the
	       same rules AQUEST ABORT applies. */
	    if (ch->questdaily)
		snprintf(buf, sizeof(buf),
		    "{09|{00 {04Abort :{00 AQUEST ABORT gives it up; the next daily waits %d minutes\n\r",
		    DAILY_GIVE_UP_WAIT / 60);
	    else
		snprintf(buf, sizeof(buf),
		    "{09|{00 {04Abort :{00 AQUEST ABORT gives it up, ends your streak and rests you %d minutes\n\r",
		    quest_abort_rest( ch ));
	    send_to_char(buf, ch);
	    send_to_char(
		"{09'------------------------------------------------------'{00\n\r", ch);
	    return;
	}

	/* Not currently questing - summary panel */
	send_to_char(
	    "{09.-[ Quest Summary ]-------------------------------------------.{00\n\r", ch);
	snprintf(buf, sizeof(buf),
	    "{09|{00 {04Quest Points:{00 {0D%d{00\n\r", ch->questpoints);
	send_to_char(buf, ch);
	if (ch->nextquest > 1)
	{
	    snprintf(buf, sizeof(buf),
		"{09|{00 {04Next Quest  :{00 {07%d{00 minutes before you may quest again\n\r",
		ch->nextquest);
	    send_to_char(buf, ch);
	}
	else if (ch->nextquest == 1)
	    send_to_char(
		"{09|{00 {04Next Quest  :{00 {07Less than 1 minute{00 remaining\n\r", ch);
	else
	    send_to_char(
		"{09|{00 {04Next Quest  :{00 {06Ready!{00 Find a questmaster and type"
		" {0DAQUEST REQUEST{00.\n\r", ch);
	if (ch->questgamble_pts > 0)
	{
	    snprintf(buf, sizeof(buf),
		"{09|{00 {0CGamble Offer:{00 {0D%d{00 pts pending -"
		" type {0DAQUEST GAMBLE YES{00 or {0DAQUEST GAMBLE NO{00\n\r"
		"{09|{00 {0CNo quest of either kind until it is settled.{00\n\r",
		ch->questgamble_pts);
	    send_to_char(buf, ch);
	}
	if (!IS_NPC(ch) && ch->pcdata != NULL)
	{
	    char why[200];

	    quest_refusal_text( ch, true, why, sizeof(why) );
	    snprintf(buf, sizeof(buf),
		"{09|{00 {04Daily Quest :{00 %d of %d today; next %s\n\r",
		quest_dailies_today( ch ), DAILY_QUESTS_PER_DAY, why);
	    send_to_char(buf, ch);
	}
	if (ch->queststreak > 0)
	{
	    int bonus_pct = quest_streak_bonus(ch);
	    snprintf(buf, sizeof(buf),
		"{09|{00 {06Win Streak  :{00 {0D%d{00 win%s in a row"
		" (next quest earns {0D+%d%%{00 bonus)\n\r",
		ch->queststreak,
		ch->queststreak == 1 ? "" : "s",
		bonus_pct);
	    send_to_char(buf, ch);
	}
	send_to_char(
	    "{09'-------------------------------------------------------'{00\n\r", ch);
	return;
    }
    if (!str_prefix(arg1, "points") && arg1[0] != '\0')
    {
	snprintf(buf, sizeof(buf),
	    "Quest Points: {0D%d{00\n\r", ch->questpoints);
	send_to_char(buf, ch);
	return;
    }
    else if (!str_prefix(arg1, "time") && arg1[0] != '\0')
    {
	if (!IS_SET(ch->act, PLR_QUESTOR))
	{
	    if (ch->nextquest > 1)
	    {
		snprintf(buf, sizeof(buf),
		    "Not on a quest. {07%d{00 minute%s before you may quest again.\n\r",
		    ch->nextquest, ch->nextquest == 1 ? "" : "s");
		send_to_char(buf, ch);
	    }
	    else if (ch->nextquest == 1)
		send_to_char(
		    "Not on a quest. {07Under 1 minute{00 before you may quest again.\n\r", ch);
	    else
		send_to_char(
		    "Not on a quest. {06Ready to quest!{00 Find a questmaster.\n\r", ch);
	}
	else if (ch->countdown > 0)
	{
	    const char *tcol = (ch->countdown <= 3) ? "{0C" : "{0D";
	    snprintf(buf, sizeof(buf),
		"Quest timer: %s%d minute%s remaining.{00\n\r",
		tcol, ch->countdown, ch->countdown == 1 ? "" : "s");
	    send_to_char(buf, ch);
	}
	else
	{
	    if (ch->nextquest > 0)
	    {
		snprintf(buf, sizeof(buf),
		    "Quest complete. {07%d{00 minute%s before you may quest again.\n\r",
		    ch->nextquest, ch->nextquest == 1 ? "" : "s");
		send_to_char(buf, ch);
	    }
	    else
		send_to_char(
		    "{06Ready to start a new quest!{00 Find a questmaster.\n\r", ch);
	}
	return;
    }
    else if (!str_prefix(arg1, "gamble") && arg1[0] != '\0')
    {
        if (IS_NPC(ch)) return;
        /* NEVER: every offer collected at once; ASK: offered again. */
        if (!str_cmp(arg2, "never") || !str_cmp(arg2, "ask"))
        {
            if (!str_cmp(arg2, "never"))
            {
                SET_BIT(ch->act, PLR_NOGAMBLE);
                send_to_char("From now on your quest points are collected at once, with no "
                             "double-or-nothing offer.  AQUEST GAMBLE ASK brings it back.\n\r", ch);
                if (ch->questgamble_pts > 0)
                    quest_gamble_collect(ch, true);
            }
            else
            {
                REMOVE_BIT(ch->act, PLR_NOGAMBLE);
                send_to_char("The questmaster will offer double-or-nothing again.\n\r", ch);
            }
            save_char_obj(ch);
            return;
        }
        if (ch->questgamble_pts <= 0)
        {
            send_to_char("{07You have no pending double-or-nothing offer.{00\n\r", ch);
            return;
        }
        if (arg2[0] == '\0'
        || (str_cmp(arg2,"yes") && str_cmp(arg2,"y") && str_cmp(arg2,"no") && str_cmp(arg2,"n")))
        {
            send_to_char(
		"{09.-[ Double-or-Nothing Gamble ]-------------------------------.{00\n\r", ch);
            /* Clover luck tosses a lost gamble once more (luck.c): a
               loss (half) is retossed at LUCK_RETRY_STEP a point, and the
               retoss wins half the time -- in tenths of a percent. */
            int win = 500 + 25 * LUCK_RETRY_STEP * luck_clover_points(ch) / 10;

            snprintf(buf, sizeof(buf),
                "{09|{00 {04Wager:{00 {0D%d{00 quest points\n\r"
                "{09|{00 {06Win  :{00 {0D%d{00 quest points  {01(%d.%d%% chance%s){00\n\r"
                "{09|{00 {07Lose :{00 {0D0{00 quest points  {01(%d.%d%% chance){00\n\r"
                "{09|{00\n\r"
		"{09|{00  Type {0DAQUEST GAMBLE YES{00 to risk it all!\n\r"
		"{09|{00  Type {0DAQUEST GAMBLE NO{00  to collect {0D%d{00 pts safely.\n\r"
		"{09'---------------------------------------------------------------'{00\n\r",
                ch->questgamble_pts, ch->questgamble_pts * 2, win / 10, win % 10,
                win > 500 ? ", with your luck" : "", ( 1000 - win ) / 10, ( 1000 - win ) % 10,
                ch->questgamble_pts);
            send_to_char(buf, ch);
            return;
        }
        if (!str_cmp(arg2, "yes") || !str_cmp(arg2, "y"))
        {
            int wagered = ch->questgamble_pts;
            ch->questgamble_pts = 0;
            /* A loss, if luck holds, is tossed once more: a second 50/50,
               not a win (review, 2026-11-20). */
            bool won = quest_gamble_toss();

            if (!won && luck_second_chance(ch, "the questmaster's coin"))
                won = quest_gamble_toss();
            if (won)
            {
		int awarded = add_quest_points(ch, wagered * 2);

		diary_quest_points(ch, awarded);

                snprintf(buf, sizeof(buf),
		    "\n\r{0D** Fortune SMILES upon you!"
		    " You WIN %d quest points! **{00\n\r\n\r",
		    awarded);
                send_to_char(buf, ch);
                act("{0DFortune{00 shines on $n - they won the gamble!",
		    ch, NULL, NULL, TO_ROOM);
		achievement_record_event(
		    ch, ACHIEVEMENT_EVENT_QUEST_GAMBLE_WIN, true);
            }
            else
            {
                snprintf(buf, sizeof(buf),
		    "\n\r{0AThe dice BETRAY you!"
		    " Your %d quest points are lost.{00\n\r\n\r",
		    wagered);
                send_to_char(buf, ch);
                act("$n curses their luck and slams a fist on the table.",
		    ch, NULL, NULL, TO_ROOM);
            }
            save_char_obj(ch);
            return;
        }
        /* arg2 == "no" or "n" */
        quest_gamble_collect(ch, true);
        return;
    }

    if ( !str_prefix(arg1, "daily") && arg1[0] != '\0' )
    {
        quest_daily( ch, arg2, argument );
        return;
    }

    if ( arg1[0] == '\0'
    ||   ( str_prefix(arg1, "list")
        && str_prefix(arg1, "buy")
        && str_prefix(arg1, "request")
        && str_prefix(arg1, "complete")
        && str_prefix(arg1, "abort") ) )
    {
	quest_show_commands(ch);
	return;
    }

/* Checks for a character in the room with ACT_QUESTM set. Everything from
   here on is a transaction with that mob, so it is the only part of the
   command that needs one present. */

    if ( ch->in_room == NULL )
    {
        send_to_char("You can't do that here.\n\r",ch);
        return;
    }

    for ( questman = ch->in_room->people; questman != NULL; questman = questman->next_in_room )
    {
	if (!IS_NPC(questman)) continue;
        if (IS_SET(questman->act, ACT_QUESTM)) break;
    }

    if (questman == NULL || (!IS_SET(questman->act, ACT_QUESTM)))
    {
        /* Say where, not just no: players typed AQUEST COMPLETE again and
           again one room short of him (play journal, 2026-10-28). */
        /* From the top branch he is one climb away (players' logs,
           2026-11-13: five refusals there, one room short). */
        if ( ch->in_room->vnum == ROOM_VNUM_OAK_TOP )
            send_to_char("There is no questmaster here.  Questor Thews is one more climb "
                         "UP, in the globe above you.\n\r", ch);
        else
            send_to_char("There is no questmaster here.  Questor Thews waits at the very "
                         "top of the great oak:\n\rfrom the Oak Tree Square go UP four times.  "
                         "AQUEST INFO works anywhere.\n\r", ch);
        return;
    }

    if ( questman->fighting != NULL)
    {
	send_to_char("Wait until the fighting stops.\n\r",ch);
        return;
    }

/* And, of course, you will need to change the following lines for YOUR
   quest item information. Quest items on Moongate are unbalanced, very
   very nice items, and no one has one yet, because it takes awhile to
   build up quest points :> Make the item worth their while. */

/* The shop listing below replaced a 1996 original in 1999 - Forrest */

    if (!str_prefix(arg1, "list"))
    {
        act( "$n asks $N for a list of quest items.", ch, NULL, questman, TO_ROOM);
        act ("You ask $N for a list of quest items.",ch, NULL, questman, TO_CHAR);
        send_to_char(
	    "{09.-[ Quest Shop ]-----------------------------------------------.{00\n\r"
	    "{09|{00\n\r"
	    "{09|{00  {04Item                               Cost{00\n\r"
	    "{09|{00  {01------------------------------------------{00\n\r"
	    "{09|{00  Potion of Sanctuary              {0D150 qp{00\n\r"
	    "{09|{00  Potion of Extra Heal             {0D450 qp{00\n\r"
	    "{09|{00  Jug O' Moonshine                 {0D450 qp{00\n\r"
	    "{09|{00  Potion of Power                  {0D450 qp{00\n\r"
	    "{09|{00  Potion of the Giant              {0D450 qp{00\n\r"
	    "{09|{00  Scroll of Farslay                {0D600 qp{00\n\r"
	    "{09|{00  1-3 Practices                    {0D500 qp{00\n\r"
	    "{09|{00  Level 51 Hero  (non-remort)     {0D7000 qp{00\n\r"
	    "{09|{00  Level 51 Hero  (remort)         {0D5000 qp{00\n\r"
	    "{09|{00\n\r"
	    "{09|{00  {04Automatic Bonus Systems:{00\n\r"
	    "{09|{00  {06Win Streak     {00+10% per quest in a row (max +50%)\n\r"
	    "{09|{00  {0CRush Contract  {0020% chance: 2x reward, 5-8 minute timer\n\r"
	    "{09|{00  {0DGamble Offer   {00Double-or-nothing after every completion\n\r"
	    "{09|{00\n\r"
	    "{09|{00  Type {0DAQUEST BUY <item>{00 to purchase.\n\r"
	    "{09'---------------------------------------------------------------'{00\n\r",
	    ch);

        if (ch->level >= LEVEL_HERO)
        {
            send_to_char(
		"{09.-[ End-Game Rewards (Heroes Only) ]-------------------------.{00\n\r"
		"{09|{00  Legendary Boon  (gold + practices)   {0D750 qp{00\n\r"
		"{09|{00  Keepsake Trophy                      {0D600 qp{00\n\r"
		"{09|{00  Surprise Cache  (potion bundle)      {0D500 qp{00\n\r"
		"{09'---------------------------------------------------------------'{00\n\r",
		ch);
        }
        return;
    }

    else if (!str_prefix(arg1, "buy"))
    {
	if (arg2[0] == '\0')
	{
	    send_to_char("To buy an item, type 'AQUEST BUY <item>'.\n\r",ch);
	    return;
	}
        if (IS_NPC(ch))
           return;
        if (is_name(arg2, "hero"))
        {
            int hero_cost = ch->pcdata->num_remorts >= 1 ? QUEST_HERO_COST_REMORT : QUEST_HERO_COST_BASE;

            if( ch->level != 50 ) {
                snprintf(buf, sizeof(buf),"Sorry %s you need to be level 50 to buy that.",ch->name);
                do_say( questman,buf );
                return;
            }

            if (ch->questpoints >= hero_cost)
            {
                ch->questpoints -= hero_cost;
                ch->level = sh_int_clamp( ch->level + 1 );
                ch->exp = exp_per_level(ch,ch->pcdata->points) * ch->level;
                send_to_char("You raise a level!  ", ch );
                advance_level(ch,false);
                gmcp_play_sound( ch, "levelup" );
                save_char_obj(ch);
            }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
	else if (is_name(arg2, "power empower"))
	{
	    reward_index = get_obj_index(QUEST_ITEM_POWER);
	    if ( reward_index == NULL )
	    {
		bug("Do_quest: missing Potion of Power vnum %d.", QUEST_ITEM_POWER);
		do_say(questman,"That reward is temporarily unavailable.");
		return;
	    }
	    if (ch->questpoints >= 450)
	    {
		ch->questpoints -= 450;
		obj = create_object(reward_index,ch->level);
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
	else if (is_name(arg2, "giant strength"))
	{
	    reward_index = get_obj_index(QUEST_ITEM_GIANT);
	    if ( reward_index == NULL )
	    {
		bug("Do_quest: missing Potion of the Giant vnum %d.", QUEST_ITEM_GIANT);
		do_say(questman,"That reward is temporarily unavailable.");
		return;
	    }
	    if (ch->questpoints >= 450)
	    {
		ch->questpoints -= 450;
		obj = create_object(reward_index,ch->level);
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
	else if (is_name(arg2, "farslay scroll"))
	{
	    reward_index = get_obj_index(QUEST_ITEM_FARSLAY);
	    if ( reward_index == NULL )
	    {
		bug("Do_quest: missing Scroll of Farslay vnum %d.", QUEST_ITEM_FARSLAY);
		do_say(questman,"That reward is temporarily unavailable.");
		return;
	    }
	    if (ch->questpoints >= 600)
	    {
		ch->questpoints -= 600;
		obj = create_object(reward_index,ch->level);
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
	else if (is_name(arg2, "heal"))
	{
	    reward_index = get_obj_index(QUEST_ITEM2);
	    if ( reward_index == NULL )
	    {
		bug("Do_quest: missing extra-heal reward vnum %d.", QUEST_ITEM2);
		do_say(questman, "That reward is temporarily unavailable.");
		return;
	    }
	    if (ch->questpoints >= 450)
	    {
		ch->questpoints -= 450;
	        obj = create_object(reward_index,ch->level);
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
	else if (is_name(arg2, "moonshine"))
	{
	    reward_index = get_obj_index(QUEST_ITEM3);
	    if ( reward_index == NULL )
	    {
		bug("Do_quest: missing moonshine reward vnum %d.", QUEST_ITEM3);
		do_say(questman, "That reward is temporarily unavailable.");
		return;
	    }
	    if (ch->questpoints >= 450)
	    {
		ch->questpoints -= 450;
	        obj = create_object(reward_index,ch->level);
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
	else if (is_name(arg2, "sanctuary"))
	{
	    reward_index = get_obj_index(QUEST_ITEM4);
	    if ( reward_index == NULL )
	    {
		bug("Do_quest: missing sanctuary reward vnum %d.", QUEST_ITEM4);
		do_say(questman, "That reward is temporarily unavailable.");
		return;
	    }
	    if (ch->questpoints >= 150)
	    {
		ch->questpoints -= 150;
	        obj = create_object(reward_index,ch->level);
	    }
	    else
	    {
		snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
		do_say(questman,buf);
		return;
	    }
	}
        else if (is_name(arg2, "practices pracs prac practice"))
        {
            if (ch->questpoints >= 500)
            {
                int gained;

                if ( ch->practice >= SHRT_MAX )
                {
                    do_say(questman, "You cannot retain any more practices.");
                    return;
                }

                gained = UMIN(number_range(1,3), SHRT_MAX - ch->practice);
                ch->questpoints -= 500;
                ch->practice = (sh_int)(ch->practice + gained);
                act( "$N gives some practices to $n.", ch, NULL, questman, TO_ROOM );
                act( "$N gives you some practices.",   ch, NULL, questman, TO_CHAR );
                snprintf(log_buf, 2 * MAX_INPUT_LENGTH, "%s gained pracs from quest.", ch->name);
                log_string(log_buf);
                save_char_obj(ch);
                return;
            }
            else
            {
                snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
                do_say(questman,buf);
                return;
            }
        }
        else if (is_name(arg2, "boon"))
        {
            if (ch->level < LEVEL_HERO)
            {
                snprintf(buf, sizeof(buf),
		    "That favor is reserved for heroes, %s.", ch->name);
                do_say(questman, buf);
                return;
            }

	    if ( ch->practice >= SHRT_MAX )
	    {
		do_say(questman,
		    "You cannot retain the practices included in that boon.");
		return;
	    }

            if (ch->questpoints >= QUEST_ENDGAME_BOON_COST)
            {
                int boon_pracs = number_range(2,4);
                int boon_gold = number_range(8000,15000);

                boon_pracs = UMIN(boon_pracs, SHRT_MAX - ch->practice);
                ch->questpoints -= QUEST_ENDGAME_BOON_COST;
                ch->practice = (sh_int)(ch->practice + boon_pracs);
                add_money(ch, boon_gold);

                snprintf(buf, sizeof(buf), "$N calls in favors and grants you %d practices and %d gold!", boon_pracs, boon_gold);
                act(buf, ch, NULL, questman, TO_CHAR);
                act("$N whispers ancient secrets to $n and hands over a hefty purse.", ch, NULL, questman, TO_ROOM);
                save_char_obj(ch);
                return;
            }

            snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
            do_say(questman,buf);
            return;
        }
        else if (is_name(arg2, "trophy"))
        {
            OBJ_INDEX_DATA *trophy_index;

            if (ch->level < LEVEL_HERO)
            {
                snprintf(buf, sizeof(buf), "Keepsakes are only for legendary heroes, %s.", ch->name);
                do_say(questman, buf);
                return;
            }

            trophy_index = get_obj_index(QUEST_ITEM5);
            if (trophy_index == NULL)
            {
                snprintf(buf, sizeof(buf), "I'm afraid we're out of trophies right now, %s.", ch->name);
                do_say(questman, buf);
                return;
            }

            if (ch->questpoints >= QUEST_ENDGAME_TROPHY_COST)
            {
                obj = create_object(trophy_index, ch->level);
                ch->questpoints -= QUEST_ENDGAME_TROPHY_COST;
            }
            else
            {
                snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
                do_say(questman,buf);
                return;
            }
        }
        else if (is_name(arg2, "cache"))
        {
	    OBJ_INDEX_DATA *cache_rewards[3];
	    int cache_index;

            if (ch->level < LEVEL_HERO)
            {
                snprintf(buf, sizeof(buf), "That cache is sealed to all but the greatest heroes, %s.", ch->name);
                do_say(questman, buf);
                return;
            }

	    cache_rewards[0] = get_obj_index(QUEST_ITEM2);
	    cache_rewards[1] = get_obj_index(QUEST_ITEM3);
	    cache_rewards[2] = get_obj_index(QUEST_ITEM4);
	    for ( cache_index = 0; cache_index < 3; cache_index++ )
	    {
		if ( cache_rewards[cache_index] != NULL )
		    continue;
		bug("Do_quest: missing surprise-cache reward index %d.",
		    cache_index);
		do_say(questman, "That reward is temporarily unavailable.");
		return;
	    }

            if (ch->questpoints >= QUEST_ENDGAME_CACHE_COST)
            {
                int reward_count = number_range(2,3);
                int choice;

                ch->questpoints -= QUEST_ENDGAME_CACHE_COST;

                for (choice = 0; choice < reward_count; choice++)
                {
                    switch(number_range(0,2))
                    {
                        case 0:
			    obj = create_object(cache_rewards[0], ch->level);
                            break;
                        case 1:
			    obj = create_object(cache_rewards[1], ch->level);
                            break;
                        default:
			    obj = create_object(cache_rewards[2], ch->level);
                            break;
                    }

                    if (obj != NULL)
                    {
                        act( "$N slides $p into your surprise cache.", ch, obj, questman, TO_CHAR );
                        obj_to_char(obj, ch);
                    }
                }

                act("$N seals a chest and hands it to $n with a knowing grin.", ch, NULL, questman, TO_ROOM);
                save_char_obj(ch);
                return;
            }

            snprintf(buf, sizeof(buf), "Sorry, %s, but you don't have enough quest points for that.",ch->name);
            do_say(questman,buf);
            return;
        }
        else
        {
            snprintf(buf, sizeof(buf), "I don't have that item, %s.",ch->name);
            do_say(questman, buf);
        }
	if (obj != NULL)
	{
    	    act( "$N gives $p to $n.", ch, obj, questman, TO_ROOM );
    	    act( "$N gives you $p.",   ch, obj, questman, TO_CHAR );
	    obj_to_char(obj, ch);
	    save_char_obj(ch);
	}
	return;
    }
    else if (!str_prefix(arg1, "request"))
    {
        int refusal = quest_request_refusal( ch, false );

        if ( refusal == QREFUSE_GAMBLE )
        {
            send_to_char(
                "Resolve your pending AQUEST GAMBLE offer before requesting another quest.\n\r",
                ch);
            return;
        }

        act( "$n approaches $N seeking a quest.", ch, NULL, questman, TO_ROOM);
	act ("You approach $N and ask for a quest.",ch, NULL, questman, TO_CHAR);
	if (refusal == QREFUSE_ON_QUEST)
	{
	    snprintf(buf, sizeof(buf),
		"You're already on a quest, %s! Finish it first.", ch->name);
	    do_say(questman, buf);
	    return;
	}
	if (refusal == QREFUSE_COOLDOWN)
	{
	    snprintf(buf, sizeof(buf),
		"You've earned a rest, %s. Return in %d minute%s.",
		ch->name, ch->nextquest, ch->nextquest == 1 ? "" : "s");
	    do_say(questman, buf);
	    return;
	}

	remove_automatic_quest_tokens(ch);
	SET_CHAR_REF( ch, questgiver, NULL );
	ch->questmob = 0;
	ch->questobj = 0;
	ch->countdown = 0;
	ch->questrush = false;
	ch->questemergency = false;
	ch->questdaily = false;

	switch (number_range(0, 3))
	{
	    case 0:
		snprintf(buf, sizeof(buf), "Ah, a brave soul! Well met, %s.", ch->name);
		break;
	    case 1:
		snprintf(buf, sizeof(buf),
		    "Your timing is perfect, %s. I have just the task for you.", ch->name);
		break;
	    case 2:
		snprintf(buf, sizeof(buf),
		    "Welcome, %s. The realm needs someone of your skill.", ch->name);
		break;
	    default:
		snprintf(buf, sizeof(buf),
		    "Thank you for answering the call, brave %s!", ch->name);
		break;
	}
	do_say(questman, buf);

	generate_quest(ch, questman);

        if (ch->questmob > 0 || ch->questobj > 0)
	{
	    /* The creator's FATE spends here; a clover's luck tilts the
	       rolls (CLOVER_*_STEP). */
	    int fated = fate_take_contract(ch);
	    int luck = clover_luck(ch);

	    /* Rolled ahead of the rush contract, so an emergency is the
	       rarer of the two and the rush chance reads against what is
	       left. A quest is one or the other, never both. */
	    if (fated == FATE_CONTRACT_EMERGENCY
	    ||  (fated == FATE_CONTRACT_NONE
	      && chance(QUEST_EMERGENCY_CHANCE + CLOVER_EMERGENCY_STEP * luck)))
	    {
		ch->countdown = (sh_int)QUEST_EMERGENCY_MINUTES;
		ch->questrush = false;
		ch->questemergency = true;
		send_to_char(
		    "\n\r{0C** EMERGENCY CONTRACT! Five times the reward - "
		    "and almost no time! **{00\n\r\n\r",
		    ch);
		do_say(questman,
		    "This cannot wait - it is an EMERGENCY, and I will pay "
		    "five times over for it!");
		snprintf(buf, sizeof(buf),
		    "You have %d minutes. Go now!", ch->countdown);
		do_say(questman, buf);
	    }
	    else if (fated == FATE_CONTRACT_RUSH
	         || (fated == FATE_CONTRACT_NONE && chance(20 + CLOVER_RUSH_STEP * luck)))
	    {
		ch->countdown = (sh_int)(number_range(5, 8));
		ch->questrush = true;
		ch->questemergency = false;
		ch->questdaily = false;
		send_to_char(
		    "\n\r{0C** RUSH CONTRACT! Double reward - finish before time runs out! **{00\n\r\n\r",
		    ch);
		do_say(questman,
		    "This is a RUSH CONTRACT - finish fast and I'll double your reward!");
		snprintf(buf, sizeof(buf),
		    "You have only %d minutes. Don't waste a second!", ch->countdown);
		do_say(questman, buf);
	    }
	    else
	    {
		ch->countdown = (sh_int)(number_range(10,30));
		ch->questrush = false;
		ch->questemergency = false;
		ch->questdaily = false;
		snprintf(buf, sizeof(buf),
		    "You have %d minutes to complete this quest.", ch->countdown);
		do_say(questman, buf);
		switch (number_range(0, 2))
		{
		    case 0: do_say(questman, "May the gods guide your blade!"); break;
		    case 1: do_say(questman, "The realm is counting on you!"); break;
		    case 2: do_say(questman, "Fortune favors the bold - good luck!"); break;
		}
	    }
	    SET_BIT(ch->act, PLR_QUESTOR);
	    quest_log_assigned(ch);
	}
	save_char_obj(ch);
	return;
    }
    else if (!str_prefix(arg1, "complete"))
    {
        act( "$n informs $N $e has completed $s quest.", ch, NULL, questman, TO_ROOM);
	act ("You inform $N you have completed $s quest.",ch, NULL, questman, TO_CHAR);

	if (IS_SET(ch->act, PLR_QUESTOR))
	{
	    if (ch->questmob == -1 && ch->countdown > 0)
	    {
		complete_automatic_quest(ch, questman, QUEST_COIN_HUNT_MIN, QUEST_COIN_HUNT_MAX);
	        return;
	    }
	    else if (ch->questobj > 0 && ch->countdown > 0)
	    {
		obj = find_automatic_quest_token(
		    ch->carrying, ch, ch->questobj);
		if (obj != NULL)
		{
		    act("You hand $p to $N.",ch, obj, questman, TO_CHAR);
		    act("$n hands $p to $N.",ch, obj, questman, TO_ROOM);
		    remove_automatic_quest_tokens(ch);
		    complete_automatic_quest(ch, questman, QUEST_COIN_RECOVER_MIN, QUEST_COIN_RECOVER_MAX);
		    return;
		}
		else
		{
		    do_say(questman,
			"You haven't finished the quest, but there is still time!");
		    return;
		}
	    }
	    else if ((ch->questmob > 0 || ch->questobj > 0) && ch->countdown > 0)
	    {
		do_say(questman, "You haven't finished the quest, but there is still time!");
		return;
	    }
	}
	if (ch->nextquest > 0)
	    snprintf(buf, sizeof(buf),
		"Alas, %s - your quest has already timed out.", ch->name);
	else
	    snprintf(buf, sizeof(buf),
		"You have no active quest, %s. Try AQUEST REQUEST first.", ch->name);
	do_say(questman, buf);
	return;
    }
    else if (!str_prefix(arg1, "abort"))
    {
	act( "$n approaches $N to abandon $s quest.",ch,NULL,questman,TO_ROOM );
	act( "You tell $N that you are abandoning your quest.",ch,NULL,questman,TO_CHAR);

        if( IS_SET(ch->act, PLR_QUESTOR) )
        {
            bool daily = ch->questdaily;

            quest_log_failed(ch, "abandoned");
            snprintf(buf, sizeof(buf),
		"Very well, %s. Your quest obligation is lifted.", ch->name);
	    do_say(questman,buf);
	    /* A daily is apart from the streak and the cooldown: dropping
	       one costs only that day's chance at it. */
	    if (daily)
		;
	    else if (ch->queststreak > 0)
	    {
		snprintf(buf, sizeof(buf),
		    "You had a streak of %d in a row - all gone now!", ch->queststreak);
		do_say(questman, buf);
		send_to_char("{07Your winning streak has been broken!{00\n\r", ch);
	    }
	    if (!daily)
		ch->queststreak = 0;
	    switch (number_range(0, 2))
	    {
		case 0: do_say(questman,
		    "Perhaps fortune will favor you more next time."); break;
		case 1: do_say(questman,
		    "Come back when you're ready. The work won't do itself."); break;
		case 2: do_say(questman,
		    "May your next quest go better!"); break;
	    }

	    remove_automatic_quest_tokens(ch);
	    REMOVE_BIT(ch->act, PLR_QUESTOR);
	    SET_CHAR_REF( ch, questgiver, NULL );
	    ch->countdown  = 0;
	    ch->questmob   = 0;
	    ch->questobj   = 0;
	    ch->questrush  = false;
	    ch->questemergency = false;
	    ch->questdaily = false;
	    if (daily)
		ch->pcdata->daily_wait_until = (long) current_time + DAILY_GIVE_UP_WAIT;
	    else
		ch->nextquest = (sh_int) quest_abort_rest( ch );
	    save_char_obj(ch);
	    return;
	}

	snprintf(buf, sizeof(buf),
	    "You have no quest to abandon, %s.", ch->name);
	do_say(questman, buf);
	return;
    }

    quest_show_commands(ch);
    return;
}

/* An area's name is the #AREA line as written: "{10 35} Anon    New
   Thalos". The level range and the builder's handle are bookkeeping, and
   a questmaster reading them aloud -- "in the {1 70} Killum Hyrule
   region" -- is not. GMCP deliberately keeps the fuller form, because the
   Mudlet map package ships area names and is looked up by them, so this
   stays local rather than becoming a shared helper. */
void quest_area_name( const char *raw, char *out, size_t size )
{
    const char *name;
    const char *brace;
    const char *after_author;
    size_t len;

    toc_strlcpy( out, "unknown lands", size );
    if ( raw == NULL )
        return;

    name = raw;
    while ( isspace((unsigned char)*name) )
        name++;
    if ( *name == '{' && (brace = strchr(name, '}')) != NULL )
    {
        name = brace + 1;
        while ( isspace((unsigned char)*name) )
            name++;
    }

    /* Drop the builder's handle -- the first word -- but never the whole
       thing: an area credited to nobody keeps the name it has. */
    after_author = name;
    while ( *after_author != '\0' && !isspace((unsigned char)*after_author) )
        after_author++;
    while ( isspace((unsigned char)*after_author) )
        after_author++;
    if ( *after_author != '\0' )
        name = after_author;

    if ( *name == '\0' )
        return;

    toc_strlcpy( out, name, size );
    len = strlen(out);
    while ( len > 0 && isspace((unsigned char)out[len - 1]) )
        out[--len] = '\0';
    if ( out[0] == '\0' )
        toc_strlcpy( out, "unknown lands", size );
}

/*
 * Whether an area is off limits to the quest master.
 *
 * Hyrule is 443 rooms, most of them generated, and its dungeons are
 * deliberately no-recall -- a quest that points a player at a mobile
 * seven floors down is a half-hour march through content they may
 * never have seen, for a quest reward. It stays out of the pool until
 * somebody decides otherwise.
 *
 * Matched on the file rather than a vnum range: the area is generated
 * and its vnums are the generator's business, but the file it is
 * written to is fixed.
 */
/*
 * Areas players turn quests down in (owner, 2026-11-15: "remove the quests
 * in areas players consistently abandoned"). From the logs, 2026-09-17 to
 * 2026-11-15, 290 quests assigned and about one in seventeen abandoned:
 * Azeroth's four abandons were all within twenty seconds of the quest
 * being given, out of seventeen sent there -- refused on sight -- and
 * Descent to Hell lost three of its four, two abandoned and one timed
 * out. No other area lost more than two. Add an area here only on that
 * kind of evidence: tools/log_report.py's quests section, and the
 * quest-failed outcome rows, which name the area.
 *
 * 2026-11-23, from the journal since 2026-11-02 (92 quests): the Keep of
 * Mahn-Tor lost all three sent there (two abandoned, a rush timed out with
 * its questor searching inside, behind the keep's coloured-key doors), and
 * the Voyage Across Sea both of its two (one abandoned; one timed out with
 * its questor ten minutes in the ship's maze, where a wrong heading puts
 * you back on the dock -- a streak of 42 lost).
 */
static const char *const quest_unwanted_areas[] =
{
    "azeroth.are",
    "hell.are",
    "mahntor.are",
    "voyage.are",
    /* The dungeons: their creatures live and die with a run. */
    DUNGEON_AREA_FILE,
    NULL
};

static bool quest_area_is_excluded( const ROOM_INDEX_DATA *room )
{
    int i;

    if ( room == NULL || room->area == NULL
    ||   room->area->file_name == NULL )
        return false;

    if ( !str_cmp( room->area->file_name, QUEST_EXCLUDED_AREA )
    ||   !str_cmp( room->area->file_name, QUEST_EXCLUDED_YARD ) )
        return true;
    for ( i = 0; quest_unwanted_areas[i] != NULL; i++ )
        if ( !str_cmp( room->area->file_name, quest_unwanted_areas[i] ) )
            return true;
    return false;
}

#define QUEST_CLOSED_ROOMS_MAX 512

static bool automatic_quest_target_is_suitable( CHAR_DATA *ch,
                                                CHAR_DATA *questman,
                                                CHAR_DATA *victim,
                                                ROOM_INDEX_DATA **closed,
                                                int closed_count )
{
    MOB_INDEX_DATA *index;
    ROOM_INDEX_DATA *room;
    int i;

    if ( victim == NULL || !IS_NPC(victim) || victim == questman
    ||   victim->pIndexData == NULL || victim->in_room == NULL )
        return false;

    index = victim->pIndexData;
    room = victim->in_room;

    /*
     * Every level may quest, immortals included. This used to stop at
     * 59 -- a flat `ch->level > 59` above -- so a staff character was
     * told there were no suitable quests, which was not true: the
     * pool had never been looked at. Nothing about questing needs a
     * mortal, and being unable to try the feature is a poor position
     * to judge it from.
     *
     * The ceiling is the character's own level, so for somebody above
     * the mortal cap it stops binding and the whole world is fair
     * game. That is the right answer for a level 70 and it needs no
     * special case.
     *
     * Vermin are not a quest for anyone who has left Mud School, but
     * for somebody who has not they are the only quest there is.
     */
    /*
     * Summon immunity is not a reason. It was: stock ROM's quest code
     * skipped summon-immune mobiles, and in this world "AB" is every
     * builder's default -- 1,696 of the 1,849 mobile kinds from level 3
     * to 43 carry it. The pool was left with the five areas that happen
     * not to, and a level 43 was sent to Gang Land eleven quests in
     * twenty-two ("starting to wonder if its bugged", Trentlin,
     * 2026-10-20). The black market dealer and the treasure goblin are
     * never anybody's quest: they cannot be found from afar. Nor is a
     * holiday boss, which is everybody's fight and announced as one.
     *
     * Summon immunity had also been the only thing keeping out mobiles
     * nobody may attack: The Watcher stands in the Temple, where is_safe
     * refuses every fight, at level 55. Anything is_protected_npc names,
     * anything standing in the Temple or at the altar, and Hermie are no
     * quest either.
     */
    if ( index->level < (ch->level < 6 ? 1 : 3) || index->level > ch->level
    ||   is_protected_npc(victim)
    ||   room->vnum == ROOM_VNUM_TEMPLE || room->vnum == ROOM_VNUM_ALTAR
    ||   index->vnum == MOB_VNUM_SPELLUP
    ||   is_unfindable_mob(victim)
    ||   is_disaster_dragon(victim)       /* gone in three minutes */
    ||   index->vnum == MOB_VNUM_EVENT_HORSEMAN
    ||   index->vnum == MOB_VNUM_EVENT_FATHER
    ||   index->pShop != NULL
    ||   IS_SET(index->act, ACT_GAIN)
    ||   IS_SET(index->act, ACT_TRAIN)
    ||   IS_SET(index->act, ACT_PRACTICE)
    ||   IS_SET(index->act, ACT_IS_HEALER)
    ||   IS_SET(index->act, ACT_NOKILL)
    ||   IS_SET(index->act, ACT_QUESTM)
    ||   IS_SET(index->act, ACT_PET)
    /* A pet shop's stock is flagged on the copy, not the index: the
       reset that loads it into the storage room sets ACT_PET there.
       Asking only the index sent players to kill an unbought pet in a
       room nobody can walk into. */
    ||   IS_SET(victim->act, ACT_PET)
    ||   IS_SET(index->affected_by, AFF_CHARM)
    ||   IS_SET(index->affected_by2, AFF2_GHOST)
    ||   IS_AFFECTED(victim, AFF_CHARM)
    ||   IS_AFFECTED2(victim, AFF2_GHOST)
    ||   !can_see(ch, victim)
    ||   !can_see_room(ch, room)
    ||   room_is_private(room)
    ||   quest_area_is_excluded(room)
    ||   IS_SET(room->room_flags, ROOM_SAFE)
    ||   IS_SET(room->room_flags, ROOM_DT)
    ||   IS_SET(room->room_flags, ROOM_JAIL) )
        return false;

    /* Inside a guild hall whose guard would turn this character away. */
    for ( i = 0; i < closed_count; i++ )
        if ( closed[i] == room )
            return false;

    return true;
}

/*
 * What a quest is, told to the one character it is for. The assignment
 * used to be SAID, so everyone in the questmaster's room heard another
 * player's target and where to find it, and went after it: "the mud just
 * forces the quest on the whole room" (Alaric, 2026-10-01).
 */
static void quest_tell( CHAR_DATA *questman, CHAR_DATA *ch, const char *text )
{
    act( "$n tells you '$t'", questman, text, ch, TO_VICT );
}

/*
 * One watch-log line for every quest handed out: what, where and how
 * long. Without it the only way to ask whether the pool is skewed --
 * "it keeps sending me to Gang Land" (2026-10-20) -- was to guess each
 * target's area from where the player walked afterwards. The area is
 * named, never the room.
 */
static void quest_log_assigned( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *room = get_room_index( ch->questroom );
    const char *area = room != NULL && room->area != NULL
                     ? room->area->file_name : "?";
    const char *kind = ch->questdaily     ? "daily"
                     : ch->questemergency ? "emergency"
                     : ch->questrush      ? "rush" : "ordinary";

    if ( ch->questmob > 0 )
    {
        MOB_INDEX_DATA *mob = get_mob_index( ch->questmob );

        watch_log( ch, "quest assigned: kill %s (mob %d, level %d) in %s, %d minutes, %s",
                   mob != NULL ? mob->short_descr : "?", ch->questmob,
                   mob != NULL ? mob->level : 0, area, ch->countdown, kind );
        playlog_quest( ch, kind, "kill", ch->questmob,
                       mob != NULL ? mob->short_descr : "?",
                       mob != NULL ? mob->level : 0, area, ch->countdown );
    }
    else if ( ch->questobj > 0 )
    {
        OBJ_INDEX_DATA *obj = get_obj_index( ch->questobj );

        watch_log( ch, "quest assigned: recover %s (obj %d) in %s, %d minutes, %s",
                   obj != NULL ? obj->short_descr : "?", ch->questobj,
                   area, ch->countdown, kind );
        playlog_quest( ch, kind, "recover", ch->questobj,
                       obj != NULL ? obj->short_descr : "?",
                       obj != NULL ? obj->level : 0, area, ch->countdown );
    }
}

/*
 * A quest lost to the clock or given up, for the play journal (2026-11-05):
 * which target, how many of it the world still holds -- none means the
 * quest could never be finished, a target nobody can reach or one that
 * died to somebody else -- its level and area, whether the questor was in
 * that area at the end, and the streak it cost. The area file, never the
 * room, as quest_log_assigned writes it.
 */
static void quest_log_failed( CHAR_DATA *ch, const char *how )
{
    char detail[200];
    ROOM_INDEX_DATA *room = get_room_index( ch->questroom );
    const char *area = room != NULL && room->area != NULL ? room->area->file_name : "?";
    const char *kind = ch->questdaily     ? "daily"
                     : ch->questemergency ? "emergency"
                     : ch->questrush      ? "rush" : "ordinary";
    bool there = room != NULL && ch->in_room != NULL && ch->in_room->area == room->area;

    if ( IS_NPC(ch) )
        return;
    if ( ch->questmob > 0 )
    {
        MOB_INDEX_DATA *mob = get_mob_index( ch->questmob );

        snprintf( detail, sizeof(detail),
                  "%s target=mob:%d level=%d alive=%d area=%s there=%d streak=%d",
                  kind, ch->questmob, mob != NULL ? mob->level : 0,
                  mob != NULL ? mob->count : 0, area, there ? 1 : 0, ch->queststreak );
    }
    else
    {
        OBJ_INDEX_DATA *obj = get_obj_index( ch->questobj );

        snprintf( detail, sizeof(detail),
                  "%s target=obj:%d level=%d alive=%d area=%s there=%d streak=%d",
                  kind, ch->questobj, obj != NULL ? obj->level : 0,
                  obj != NULL ? obj->count : 0, area, there ? 1 : 0, ch->queststreak );
    }
    playlog_outcome( ch, "quest-failed", "failure", how, NULL, detail );
}

void generate_quest(CHAR_DATA *ch, CHAR_DATA *questman)
{
    CHAR_DATA *victim;
    CHAR_DATA *candidate;
    ROOM_INDEX_DATA *room;
    OBJ_DATA *questitem;
    char buf [MAX_STRING_LENGTH];
    char area_name [MAX_INPUT_LENGTH];
    LIST_ITERATOR iter;
    int candidate_count = 0;
    ROOM_INDEX_DATA *closed[QUEST_CLOSED_ROOMS_MAX];
    int closed_count;

    /* Choose uniformly from suitable live mobiles. The same target pool is
       used for kill and recovery quests so the destination remains level-
       appropriate and accessible to the requesting player. */

    closed_count = guild_closed_rooms( ch, closed, QUEST_CLOSED_ROOMS_MAX );
    /* Only a target this character could walk to from here, by WALKTO's
       own rules, so WALKTO QUEST (immortals only) and WALKTO <area> always
       find the way. */
    walkto_mark_reachable( ch );
    victim = NULL;
    FOR_EACH_CHARACTER( iter, candidate )
    {
	if ( !automatic_quest_target_is_suitable(ch, questman, candidate,
	                                         closed, closed_count) )
	    continue;
	if ( !walkto_reached( candidate->in_room ) )
	    continue;
	if ( number_range(1, ++candidate_count) == 1 )
	    victim = candidate;
    }

    if ( victim == NULL )
    {
	snprintf(buf, sizeof(buf),
	    "My apologies, %s - there are no suitable quests at the moment.",
	    ch->name);
	quest_tell(questman, ch, buf);
	quest_tell(questman, ch, "Ask me again in a minute.");
	ch->nextquest = 1;
        return;
    }

    room = victim->in_room;
    quest_area_name( room->area != NULL ? room->area->name : NULL,
        area_name, sizeof(area_name) );
    /* The room the quest master is about to name aloud, kept so the
       client can show it too. */
    ch->questroom = room->vnum;

    /*  40% chance it will send the player on a 'recover item' quest. */

    if (quest_item_roll())
    {
	int objvnum = 0;

	switch(number_range(0,5))
	{
	    case 0:
	    objvnum = QUEST_OBJQUEST1;
	    break;

	    case 1:
	    objvnum = QUEST_OBJQUEST2;
	    break;

	    case 2:
	    objvnum = QUEST_OBJQUEST3;
	    break;

	    case 3:
	    objvnum = QUEST_OBJQUEST4;
	    break;

	    case 4:
	    objvnum = QUEST_OBJQUEST5;
	    break;

	    case 5:
	    objvnum = QUEST_OBJQUEST6;
	    break;
	}

	/* Q3: guard against missing quest object vnum */
	{
	    OBJ_INDEX_DATA *qidx = get_obj_index(objvnum);
	    if (qidx == NULL)
	    {
		snprintf(buf, sizeof(buf),
		    "My apologies, %s - the quest item is unavailable right now.",
		    ch->name);
		quest_tell(questman, ch, buf);
		ch->nextquest = 5;
		return;
	    }
	    questitem = create_object(qidx, ch->level);
	}
	questitem->value[4] = quest_token_owner_tag(ch);
	questitem->timer = 120;
	questitem->owner = str_dup(ch->name);
	obj_to_room(questitem, room);
	ch->questobj = questitem->pIndexData->vnum;

	switch (number_range(0, 2))
	{
	    case 0:
		snprintf(buf, sizeof(buf),
		    "Bandits have made off with %s!", questitem->short_descr);
		quest_tell(questman, ch, buf);
		quest_tell(questman, ch, "Recover it and you'll be rewarded with quest points!");
		break;
	    case 1:
		snprintf(buf, sizeof(buf),
		    "Raiders stole %s from the realm!", questitem->short_descr);
		quest_tell(questman, ch, buf);
		quest_tell(questman, ch, "Bring it back and I'll make it worth your while!");
		break;
	    case 2:
		snprintf(buf, sizeof(buf),
		    "A prized artifact - %s - has gone missing!", questitem->short_descr);
		quest_tell(questman, ch, buf);
		quest_tell(questman, ch, "Find it and I'll reward you handsomely in quest points!");
		break;
	}

	snprintf(buf, sizeof(buf),
	    "It was last spotted near %s, in the %s region.",
	    room->name, area_name);
	quest_tell(questman, ch, buf);
	return;
    }

    /* Quest to kill a mob */

    else
    {
    switch(number_range(0,3))
    {
	case 0:
        snprintf(buf, sizeof(buf), "%s has been declared an outlaw!",victim->short_descr);
	quest_tell(questman, ch, buf);
        quest_tell(questman, ch, "Hunt them down before they cause more trouble!");
	break;

	case 1:
	snprintf(buf, sizeof(buf), "The criminal known as %s has escaped from prison!",victim->short_descr);
	quest_tell(questman, ch, buf);
	snprintf(buf, sizeof(buf), "Since the escape, they've slain %d innocent people!",number_range(2,20));
	quest_tell(questman, ch, buf);
	quest_tell(questman, ch, "You must find and stop them!");
	break;

	case 2:
	snprintf(buf, sizeof(buf), "A bounty has been posted on %s.",victim->short_descr);
	quest_tell(questman, ch, buf);
	quest_tell(questman, ch, "Eliminate this threat and collect your reward!");
	break;

	case 3:
	snprintf(buf, sizeof(buf), "%s threatens the peace of the realm!",victim->short_descr);
	quest_tell(questman, ch, buf);
	snprintf(buf, sizeof(buf), "Deal with them before %d more innocents suffer!",number_range(3,15));
	quest_tell(questman, ch, buf);
	break;
    }

    if (room->name != NULL)
    {
	snprintf(buf, sizeof(buf),
	    "Your quarry was last spotted near %s, in the %s region.",
	    room->name, area_name);
	quest_tell(questman, ch, buf);
    }
    if ( alignment_quest_side( victim->pIndexData ) != 0 )
	quest_tell(questman, ch,
	    alignment_quest_side( victim->pIndexData ) > 0
		? "Its death will serve the light."
		: "Its death will serve the dark.");

  /* Guard: vnum must be positive and within hash range. */

       if (victim->pIndexData->vnum > 0)
       ch->questmob = victim->pIndexData->vnum;
       else
       {
       bug("Questman messed up on the mob's vnum",0);
       ch->questmob = 0;
       quest_tell(questman, ch, "OOOPS. I've somehow messed up your quest, just type aquest complete.");

       }
    }
    return;
}

/* Called from update_handler() by pulse_area */

void quest_update(void)
{
    CHAR_DATA *ch;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, ch )
    {
        if (IS_NPC(ch)) continue;

        /* The cooldown and a quest's own countdown run side by side: a
           daily may be taken while the ordinary cooldown runs, and its
           clock used to stand still until the cooldown was over. An
           ordinary questor never has a cooldown running. */
        if (ch->nextquest > 0)
        {
            ch->nextquest--;

            if (ch->nextquest == 0)
            {
                send_to_char("You may now quest again.\n\r",ch);
		save_char_obj(ch);
            }
        }
        if (IS_SET(ch->act,PLR_QUESTOR))
        {
            if (--ch->countdown <= 0 && ch->questdaily)
            {
                /* A daily lost to the clock costs nothing but the try. */
                send_to_char("You have run out of time for your daily quest.\n\r", ch);
		quest_log_failed(ch, "timeout");
		remove_automatic_quest_tokens(ch);
                REMOVE_BIT(ch->act, PLR_QUESTOR);
                SET_CHAR_REF( ch, questgiver, NULL );
                ch->countdown = 0;
                ch->questmob = 0;
                ch->questobj = 0;
		ch->questrush = false;
		ch->questemergency = false;
		ch->questdaily = false;
		save_char_obj(ch);
            }
            else if (ch->countdown <= 0)
	    {
    	        char buf [MAX_STRING_LENGTH];

	        if(ch->level >= 50)
                    ch->nextquest = 5;
                else
                    ch->nextquest = 15;
                snprintf(buf, sizeof(buf), "You have run out of time for your quest!\n\rYou may quest again in %d minutes.\n\r",ch->nextquest);
                send_to_char(buf, ch);
                quest_log_failed(ch, "timeout");
                /* An emergency contract's five minutes run from Dresden to
                   wherever the target lies, which may be past reach: losing
                   one to the clock spares the streak (owner, 2026-11-13: a
                   streak of 45 was lost to an emergency in the sewers,
                   reached with 21 seconds left). Giving one up still costs it. */
                if (ch->questemergency)
                {
                    if (ch->queststreak > 0)
                    {
                        snprintf(buf, sizeof(buf),
                            "An emergency contract is a long shot; your winning streak of %d is kept.\n\r",
                            ch->queststreak);
                        send_to_char(buf, ch);
                    }
                }
                else
                {
                    if (ch->queststreak > 0)
                    {
                        snprintf(buf, sizeof(buf),
                            "Your winning streak of %d is lost from failing to complete in time!\n\r",
                            ch->queststreak);
                        send_to_char(buf, ch);
                    }
                    ch->queststreak = 0;
                }
		remove_automatic_quest_tokens(ch);
                REMOVE_BIT(ch->act, PLR_QUESTOR);
                SET_CHAR_REF( ch, questgiver, NULL );
                ch->countdown = 0;
                ch->questmob = 0;
                ch->questobj = 0;
		ch->questrush = false;
		ch->questemergency = false;
		ch->questdaily = false;
		save_char_obj(ch);
            }
            if (ch->countdown > 0 && ch->countdown < 6)
            {
		switch (ch->countdown)
		{
		    case 5:
			send_to_char(
			    "{0AQuest Warning:{00 Only 5 minutes remaining!\n\r", ch);
			break;
		    case 4:
		    case 3:
			send_to_char(
			    "{0C** Quest Warning: Time is running out! **{00\n\r", ch);
			break;
		    case 2:
			send_to_char(
			    "{0C** Quest Warning: 2 minutes left - hurry! **{00\n\r", ch);
			if (ch->questrush)
			    send_to_char(
				"{0C** RUSH CONTRACT: Don't lose that double reward! **{00\n\r", ch);
			break;
		    case 1:
			send_to_char(
			    "{07** FINAL MINUTE! Complete your quest NOW! **{00\n\r", ch);
			break;
		    default:
			break;
		}
                continue;
            }
        }
    }
}


/*
 * QUESTDIAG <player>: staff, read-only. The whole of a character's quest
 * state, the same refusals AQUEST REQUEST would give, and the target as it
 * stands now -- how many are alive, and whether the first few would still
 * be picked (automatic_quest_target_is_suitable, the request's own test).
 * Nothing is changed; the daily day is shown as it is saved, beside today.
 */
void do_questdiag( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char why[200];
    CHAR_DATA *victim, *candidate;
    LIST_ITERATOR iter;
    ROOM_INDEX_DATA *closed[QUEST_CLOSED_ROOMS_MAX];
    int closed_count, alive = 0, suitable = 0, checked = 0;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "QUESTDIAG <player>: quest state and refusals, changing nothing.\n\r", ch );
        return;
    }
    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC(victim)
    ||   victim->pcdata == NULL )
    {
        send_to_char( "No player by that name is in the game.\n\r", ch );
        return;
    }
    if ( victim != ch && rank_protects( ch, victim ) )
    {
        send_to_char( "They outrank you.\n\r", ch );
        return;
    }

    snprintf( buf, sizeof(buf), "Quest state of %s (level %d):\n\r", victim->name, victim->level );
    send_to_char( buf, ch );
    if ( IS_SET(victim->act, PLR_QUESTOR) )
    {
        snprintf( buf, sizeof(buf),
            "  On a %s quest: mob %d, object %d, %d minute%s left.\n\r",
            victim->questdaily ? "daily" : victim->questemergency ? "emergency"
                : victim->questrush ? "rush" : "ordinary",
            victim->questmob, victim->questobj, victim->countdown,
            victim->countdown == 1 ? "" : "s" );
        send_to_char( buf, ch );
    }
    else
        send_to_char( "  No quest out.\n\r", ch );
    snprintf( buf, sizeof(buf),
        "  Flags: rush %s, emergency %s, daily %s. Points %d, streak %d (+%d%%), gamble %d pending.\n\r",
        victim->questrush ? "yes" : "no", victim->questemergency ? "yes" : "no",
        victim->questdaily ? "yes" : "no", victim->questpoints, victim->queststreak,
        quest_streak_bonus( victim ), victim->questgamble_pts );
    send_to_char( buf, ch );
    quest_refusal_text( victim, false, why, sizeof(why) );
    snprintf( buf, sizeof(buf), "  Ordinary request: %s.\n\r", why );
    send_to_char( buf, ch );
    quest_refusal_text( victim, true, why, sizeof(why) );
    snprintf( buf, sizeof(buf),
        "  Daily request: %s.\n\r"
        "  Daily: points %d, saved day %ld (today %ld), done %d (counts as %d today), streak %d.\n\r",
        why, victim->pcdata->daily_points, victim->pcdata->daily_day,
        (long) ( current_time / 86400 ), victim->pcdata->daily_done,
        quest_dailies_today( victim ), victim->pcdata->daily_streak );
    send_to_char( buf, ch );

    if ( !IS_SET(victim->act, PLR_QUESTOR) || victim->questmob <= 0 )
        return;
    closed_count = guild_closed_rooms( victim, closed, QUEST_CLOSED_ROOMS_MAX );
    FOR_EACH_CHARACTER( iter, candidate )
    {
        if ( !IS_NPC(candidate) || candidate->pIndexData == NULL
        ||   candidate->pIndexData->vnum != victim->questmob )
            continue;
        alive++;
        /* Bounded: the first ten are enough to say whether it is huntable. */
        if ( checked < 10 )
        {
            checked++;
            if ( automatic_quest_target_is_suitable( victim, NULL, candidate,
                                                     closed, closed_count ) )
                suitable++;
        }
    }
    snprintf( buf, sizeof(buf),
        "  Target mob %d: %d alive; of the first %d, %d would still be chosen as a target.\n\r",
        victim->questmob, alive, checked, suitable );
    send_to_char( buf, ch );
    if ( alive == 0 )
        send_to_char( "  It is gone: the quest can only time out or be aborted.\n\r", ch );
}
