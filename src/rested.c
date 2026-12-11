/*
 * Rested experience, after World of Warcraft's (owner's design, 2026-10-20).
 *
 * Time spent out of the game banks bonus experience -- but only if the
 * character quit somewhere a body could rest: a safe room, a room that
 * heals (hit point or mana regeneration), the Temple, the altar where the
 * pit healer stands, or the character's own recall point. Quitting in a
 * dungeon, a field or a jail banks nothing.
 *
 * Each hour away banks REST_PERCENT_PER_HOUR percent of a level's
 * experience, up to REST_CAP_PERCENT percent. While the pool lasts, every
 * kill's experience is doubled, the extra drawn from the pool, and the
 * pool is spent only where gain_exp would pay it -- never at level 50 or
 * at the remort cap, where it would be thrown away.
 *
 * Where they quit is decided at QUIT (rest_xp_on_quit, before the save); an
 * idle character the game has already moved into the void is judged by
 * the room it was taken from. What has accrued is added at the next real
 * login (rest_xp_on_login, from the nanny), never at a reconnect to a
 * character still in the game. RESTED shows the pool and whether the room
 * you stand in would count.
 */
#include <time.h>
#include "merc.h"
#include "hp_trial.h"
#include "interp.h"
#include "dungeon.h"

#define REST_PERCENT_PER_HOUR   5       /* of a level, per hour away */
#define REST_CAP_PERCENT        150     /* a level and a half at most */
#define REST_MIN_AWAY           ( 15 * 60 )  /* a relog is not a rest */

/* A level's worth of experience at this character's level. Below hero it
   is exp_per_level; a hero's levels follow next_xp_level's own steps. */
static long rest_level_span( CHAR_DATA *ch )
{
    /* next_xp_level(L) - next_xp_level(L - 1), for a hero. */
    if ( ch->level >= LEVEL_HERO )
        return 10000L + (long) HERO_STEP_XP * ( ch->level - LEVEL_HERO );
    return UMAX( 1, exp_per_level( ch, ch->pcdata->points ) );
}

/* The pool never holds more than a level and a half of the level the
   character is now: a hero's full pool carried through a remort would
   otherwise double ten levels of a level 3's kills. */
static void rest_xp_clamp( CHAR_DATA *ch )
{
    long cap = rest_level_span( ch ) * REST_CAP_PERCENT / 100;

    if ( ch->pcdata->rest_xp > cap )
        ch->pcdata->rest_xp = cap;
    if ( ch->pcdata->rest_xp < 0 )
        ch->pcdata->rest_xp = 0;
}

/* Whether experience would be paid at all: gain_exp's own refusals. */
static bool rest_xp_usable( CHAR_DATA *ch )
{
    return !IS_NPC(ch) && ch->pcdata != NULL
        && ch->level <= LEVEL_KING && ch->level != 50
        && ch->level < 54 + ch->pcdata->num_remorts;
}

/* Somewhere a body could rest. */
bool rest_room_ok( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    if ( ch == NULL || room == NULL )
        return false;
    if ( IS_SET( room->room_flags, ROOM_JAIL ) )
        return false;
    /* A dungeon's healing room heals like any other (Dec 5, 2026), but
       quitting in a dungeon still banks nothing. */
    if ( dungeon_room( room ) )
        return false;
    if ( IS_SET( room->room_flags, ROOM_SAFE )
    ||   IS_SET( room->room_flags, ROOM_HP_REGEN )
    ||   IS_SET( room->room_flags, ROOM_MANA_REGEN )
    ||   room->vnum == ROOM_VNUM_TEMPLE
    ||   room->vnum == ROOM_VNUM_ALTAR )
        return true;
    return !IS_NPC(ch) && room == recall_room( ch );
}

/* At QUIT, before the save: where are they lying down? */
void rest_xp_on_quit( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *room;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    /* The idle are moved into the void before they are purged; judge
       the room they were taken from. */
    room = ch->in_room;
    if ( room != NULL && room->vnum == ROOM_VNUM_LIMBO && ch->was_in_room != NULL )
        room = ch->was_in_room;
    ch->pcdata->rest_eligible = rest_room_ok( ch, room );
}

/* At a real login, past the password: bank the time away. */
void rest_xp_on_login( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    long away, gained, cap, span;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    away = ch->pcdata->last_logout > 0
         ? (long) current_time - ch->pcdata->last_logout : 0;
    span = rest_level_span( ch );
    cap = span * REST_CAP_PERCENT / 100;
    rest_xp_clamp( ch );

    if ( ch->pcdata->rest_eligible && away >= REST_MIN_AWAY && rest_xp_usable( ch ) )
    {
        /* Whole minutes, capped at what fills the pool from nothing, so
           a year away cannot overflow a 32-bit long. */
        long minutes = UMIN( away / 60,
                             60L * REST_CAP_PERCENT / REST_PERCENT_PER_HOUR );

        gained = span * REST_PERCENT_PER_HOUR / 100 * minutes / 60;
        if ( gained > 0 && ch->pcdata->rest_xp < cap )
        {
            ch->pcdata->rest_xp = UMIN( cap, ch->pcdata->rest_xp + gained );
            achievement_record_event( ch, ACHIEVEMENT_EVENT_WELL_RESTED, true );
            snprintf( buf, sizeof(buf), "{0BYou feel well rested.{00  Your kills "
                      "earn double experience until %ld more is spent "
                      "(%ld%% of a level).  RESTED tells you more.\n\r",
                      ch->pcdata->rest_xp, ch->pcdata->rest_xp * 100 / span );
            send_to_char( buf, ch );
        }
    }
    else if ( !ch->pcdata->rest_eligible && away >= 60 * 60 && rest_xp_usable( ch )
         &&   ch->pcdata->rest_xp < cap )
        /* Not "you slept rough": a crash, a lost link or a file from
           before rest existed land here too, and none of them chose
           where to lie down. */
        send_to_char( "You come back unrested: only QUIT somewhere safe -- "
                      "a healing room, the Temple, your recall point -- "
                      "banks rest while you are away.\n\r", ch );
    ch->pcdata->rest_eligible = false;
}

/* What a kill worth `xp` draws from the pool: as much again, while it
   lasts, and only where it would be paid. */
int rest_xp_bonus( CHAR_DATA *ch, int xp )
{
    long bonus;

    if ( xp <= 0 || IS_NPC(ch) || ch->pcdata == NULL
    ||   ch->pcdata->rest_xp <= 0 || !rest_xp_usable( ch ) )
        return 0;
    rest_xp_clamp( ch );
    bonus = UMIN( (long) xp, ch->pcdata->rest_xp );
    ch->pcdata->rest_xp -= bonus;
    if ( ch->pcdata->rest_xp < 0 )
        ch->pcdata->rest_xp = 0;
    /* group_gain says "You no longer feel rested" after the experience
       line, when the pool reads empty. */
    return (int) bonus;
}

void do_rested( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    long span;

    UNUSED_PARAM(argument);
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    span = rest_level_span( ch );
    if ( ch->pcdata->rest_xp > 0 )
        snprintf( buf, sizeof(buf), "You are rested: your kills earn double "
                  "experience until %ld more is spent (%ld%% of a level).\n\r",
                  ch->pcdata->rest_xp, ch->pcdata->rest_xp * 100 / span );
    else
        snprintf( buf, sizeof(buf), "You are not rested.\n\r" );
    send_to_char( buf, ch );
    if ( !rest_xp_usable( ch ) )
        send_to_char( "You earn no experience at your level, so rest would "
                      "be kept until you do.\n\r", ch );
    snprintf( buf, sizeof(buf), "Quitting here %s.\n\r",
              rest_room_ok( ch, ch->in_room )
                  ? "would let you rest"
                  : "would not let you rest -- try a healing room, the "
                    "Temple, the altar or your recall point" );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "Each hour away banks %d%% of a level, up to "
              "%d%%.\n\r", REST_PERCENT_PER_HOUR, REST_CAP_PERCENT );
    send_to_char( buf, ch );
}

/*
 * Immortal command: SETRESTED <player> [hours | <N>h | <N>m | <N>% | full | clear]
 * Without a second argument, shows the target's current rested pool.
 */
void do_setrested( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    long span, cap, new_xp = 0;
    long hours_max = REST_CAP_PERCENT / REST_PERCENT_PER_HOUR;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        snprintf( buf, sizeof(buf),
            "Usage: setrested <player> [hours | <N>h | <N>m | <N>%% | full | clear]\n\r"
            "Each rested hour equals %d%% of a level (max %ld hours = %d%%).\n\r",
            REST_PERCENT_PER_HOUR, hours_max, REST_CAP_PERCENT );
        send_to_char( buf, ch );
        return;
    }

    victim = get_char_world( ch, arg1 );
    if ( victim == NULL || IS_NPC( victim ) || victim->pcdata == NULL )
    {
        send_to_char( "No online player by that name.\n\r", ch );
        return;
    }

    span = rest_level_span( victim );
    cap  = span * REST_CAP_PERCENT / 100;

    if ( arg2[0] == '\0' )
    {
        long pct = span > 0 ? victim->pcdata->rest_xp * 100 / span : 0;
        long hrs = pct / REST_PERCENT_PER_HOUR;

        snprintf( buf, sizeof(buf),
            "%s currently has %ld rested XP (%ld%% of a level, ~%ldh; cap %ld XP / %ldh).\n\r",
            victim->name, victim->pcdata->rest_xp, pct, hrs, cap, hours_max );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_cmp( arg2, "clear" ) || !str_cmp( arg2, "none" ) || !str_cmp( arg2, "0" ) )
    {
        new_xp = 0;
    }
    else if ( !str_cmp( arg2, "full" ) || !str_cmp( arg2, "max" ) )
    {
        new_xp = cap;
    }
    else
    {
        size_t len = strlen( arg2 );
        char suffix = len > 0 ? (char)LOWER( (unsigned char)arg2[len - 1] ) : '\0';
        char num_buf[MAX_INPUT_LENGTH];
        long val;

        toc_strlcpy( num_buf, arg2, sizeof(num_buf) );
        if ( suffix == 'h' || suffix == 'm' || suffix == '%' )
            num_buf[len - 1] = '\0';
        else
            suffix = 'h';

        if ( num_buf[0] == '\0' || !is_number( num_buf ) )
        {
            send_to_char(
                "Amount must be hours (e.g. 10 or 10h), minutes (90m), percent (50%), full, or clear.\n\r",
                ch );
            return;
        }

        val = atol( num_buf );
        if ( val < 0 )
        {
            send_to_char( "Rested time cannot be negative.\n\r", ch );
            return;
        }

        if ( suffix == 'h' )
        {
            long clamped_h = UMIN( val, hours_max );
            new_xp = span * REST_PERCENT_PER_HOUR * clamped_h / 100;
        }
        else if ( suffix == 'm' )
        {
            long max_min = hours_max * 60L;
            long clamped_m = UMIN( val, max_min );
            new_xp = span * REST_PERCENT_PER_HOUR / 100 * clamped_m / 60;
        }
        else /* '%' */
        {
            long clamped_p = UMIN( val, (long)REST_CAP_PERCENT );
            new_xp = span * clamped_p / 100;
        }
    }

    if ( new_xp > cap )
        new_xp = cap;
    if ( new_xp < 0 )
        new_xp = 0;

    victim->pcdata->rest_xp = new_xp;
    save_char_obj( victim );

    {
        long pct = span > 0 ? new_xp * 100 / span : 0;

        if ( new_xp > 0 )
        {
            snprintf( buf, sizeof(buf),
                "Set %s's rested experience to %ld XP (%ld%% of a level).\n\r",
                victim->name, new_xp, pct );
            send_to_char( buf, ch );

            if ( victim != ch )
            {
                snprintf( buf, sizeof(buf),
                    "{0BAn immortal wave of calm washes over you -- you feel well rested!{00\n\r"
                    "Your kills earn double experience until %ld more is spent (%ld%% of a level).\n\r",
                    new_xp, pct );
                send_to_char( buf, victim );
            }
        }
        else
        {
            snprintf( buf, sizeof(buf), "Cleared %s's rested experience.\n\r", victim->name );
            send_to_char( buf, ch );

            if ( victim != ch )
                send_to_char( "Your rested bonus has been cleared.\n\r", victim );
        }

        snprintf( buf, sizeof(buf), "SETRESTED: %s set %s's rested XP to %ld (%ld%%).",
                  ch->name, victim->name, new_xp, pct );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
    }
}
