/*
 * luck.c -- luck, the sixth stat (owner, 2026-12-03: "make luck a stat
 * just like every other ... and roll what it does now into that").
 *
 * LCK sits beside STR/INT/WIS/DEX/CON: perm_stat[STAT_LCK] is trained and
 * saved like the others, gear lends it through APPLY_LCK, and the timed
 * 'luck' affect a four-leaf clover or the creator's FATE ... LUCK gives is
 * an APPLY_LCK affect too. New characters roll it low and at random
 * (LUCK_ROLL_MIN to LUCK_ROLL_MAX: "a luck level that's low and
 * completely random with new character creation"); a player file from
 * before the stat loads at LUCK_NEUTRAL, where luck does nothing either
 * way.
 *
 * What it does is read here:
 *   luck_bonus()   LCK above LUCK_NEUTRAL, held to LUCK_BONUS_MIN ..
 *                  LUCK_BONUS_MAX; 0 for anybody but a player (or a
 *                  charmed pet's or servant's master).
 *   clover_luck()  the old 0..LUCK_MAX "points" the pre-stat luck rolls
 *                  that protect or find (maps, rarities, rush contracts,
 *                  Herbie, fatality and Farslay, recall, disasters, the
 *                  dungeon lunge) multiply their step by: one a
 *                  LUCK_PER_POINT of bonus, so a character at LUCK_NEUTRAL
 *                  who eats three clovers (+9) holds exactly the three
 *                  points they held before.
 *   luck_clover_points()  the jackpots -- the casino's and the quest
 *                  gamble's second chance, and the pot of gold -- read
 *                  only the timed luck a clover or FATE gives, a point a
 *                  LUCK_PER_POINT, as they did before the stat (owner,
 *                  2026-12-03: "clover only"). Trained luck there made
 *                  every gamble pay: roulette's even bet at 51% from LCK
 *                  13, a pot of gold on a fifth of all kills at 16.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "merc.h"

/* Whose luck rolls: a charmed pet's or servant's is its master's. */
static CHAR_DATA *luck_holder( CHAR_DATA *ch )
{
    if ( ch != NULL && IS_NPC(ch) && ch->master != NULL && IS_AFFECTED(ch, AFF_CHARM) )
        ch = ch->master;
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return NULL;
    return ch;
}

/* LCK above (or below) LUCK_NEUTRAL, as the dice read it. */
int luck_bonus( CHAR_DATA *ch )
{
    CHAR_DATA *who = luck_holder( ch );

    if ( who == NULL )
        return 0;
    return URANGE( LUCK_BONUS_MIN, get_curr_stat( who, STAT_LCK ) - LUCK_NEUTRAL,
                   LUCK_BONUS_MAX );
}

/* The old luck points, 0 to LUCK_MAX: a point a LUCK_PER_POINT of bonus.
   Every luck roll from before the stat multiplies its step by this (the
   steps are in merc.h). Below neutral it is 0, never less: low luck takes
   nothing away from these rolls. */
int clover_luck( CHAR_DATA *ch )
{
    return URANGE( 0, luck_bonus( ch ) / LUCK_PER_POINT, LUCK_MAX );
}

/* The jackpots' points: the timed 'luck' affect alone (a pet's master's),
   0 to LUCK_CLOVER_POINTS, the same for a character who rolled 3 as for
   one at neutral. */
int luck_clover_points( CHAR_DATA *ch )
{
    CHAR_DATA *who = luck_holder( ch );

    if ( who == NULL )
        return 0;
    return URANGE( 0, luck_timed( who ) / LUCK_PER_POINT, LUCK_CLOVER_POINTS );
}

/* A new character's luck: low, and nothing but chance. */
int luck_creation_roll( void )
{
    return number_range( LUCK_ROLL_MIN, LUCK_ROLL_MAX );
}

/* The 'luck' affect, or NULL. */
static AFFECT_DATA *luck_affect( CHAR_DATA *ch )
{
    AFFECT_DATA *paf;

    if ( ch == NULL || gsn_luck <= 0 )
        return NULL;
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == gsn_luck )
            return paf;
    return NULL;
}

/* The LCK the 'luck' affect lends, or 0. */
int luck_timed( CHAR_DATA *ch )
{
    AFFECT_DATA *paf = luck_affect( ch );

    return paf != NULL ? paf->modifier : 0;
}

/* Gives timed luck: `amount` more LCK (add) or exactly `amount`, held to
   1 to LUCK_TIMED_MAX, for `hours` from now (held to LUCK_MAX_HOURS).
   Adding never shortens what is held: a clover's 30 hours on top of a
   creator's longer grant leaves the longer time (review, 2026-11-20);
   setting (FATE ... LUCK) is exact. It ticks down in char_update and is
   saved with the character. */
void luck_grant( CHAR_DATA *ch, int amount, int hours, bool add )
{
    AFFECT_DATA *paf;
    AFFECT_DATA af;

    if ( ch == NULL || IS_NPC(ch) || gsn_luck <= 0 )
        return;
    hours = URANGE( 1, hours, LUCK_MAX_HOURS );
    if ( ( paf = luck_affect( ch ) ) != NULL )
    {
        /* Off, changed and back on, so the stat follows the affect. */
        affect_modify( ch, paf, false );
        paf->location = APPLY_LCK;
        paf->modifier = URANGE( 1, ( add ? paf->modifier : 0 ) + amount, LUCK_TIMED_MAX );
        if ( !add || paf->duration < hours )
            paf->duration = (sh_int) hours;
        affect_modify( ch, paf, true );
        return;
    }
    memset( &af, 0, sizeof(af) );
    af.type      = gsn_luck;
    af.level     = (sh_int) UMIN( ch->level, MAX_LEVEL );
    af.duration  = (sh_int) hours;
    af.location  = APPLY_LCK;
    af.modifier  = URANGE( 1, amount, LUCK_TIMED_MAX );
    af.bitvector = 0;
    affect_to_char( ch, &af );
}

/* The hours of timed luck left, or 0. */
int luck_hours( CHAR_DATA *ch )
{
    AFFECT_DATA *paf = luck_affect( ch );

    return paf != NULL ? paf->duration : 0;
}

void luck_remove( CHAR_DATA *ch )
{
    if ( ch != NULL && gsn_luck > 0 )
        affect_strip( ch, gsn_luck );
}

/* fread_char, for each affect read: the 'luck' affect from before the
   stat had no location and held 1 to 3 points. Each point becomes
   LUCK_PER_POINT LCK, so the player holds the same luck after (reset_char
   then counts it into the stat like any other affect). */
void luck_affect_upgrade( AFFECT_DATA *paf )
{
    if ( paf == NULL || gsn_luck <= 0 || paf->type != gsn_luck
    ||   paf->location != APPLY_NONE )
        return;
    paf->location = APPLY_LCK;
    paf->modifier = URANGE( 1, paf->modifier * LUCK_PER_POINT, LUCK_TIMED_MAX );
}

/* A jackpot's luck roll (the pot of gold, the second chance at a losing
   gamble): `step` percent a point of clover luck (luck_clover_points), not
   the stat. TOC_LUCK_ROLLS=always (tests only) lands every one while there
   is any; =never, none. */
static int luck_forced( void );

bool luck_roll( CHAR_DATA *ch, int step )
{
    int luck = luck_clover_points( ch );
    int forced = luck_forced();

    if ( luck <= 0 || forced < 0 )
        return false;
    if ( forced > 0 )
        return true;
    return number_percent() <= step * luck;
}

/* A losing roll -- the quest gamble, a casino play, the old man's coin
   sign -- is played once more, LUCK_RETRY_STEP percent a point (owner,
   2026-11-20: "it's fine to let a player profit ... a rare effect"). The
   player is told; `what` names what goes again. */
bool luck_second_chance( CHAR_DATA *ch, const char *what )
{
    char buf[MAX_STRING_LENGTH];

    if ( !luck_roll( ch, LUCK_RETRY_STEP ) )
        return false;
    snprintf( buf, sizeof(buf), "{0ALuck is with you: %s goes again!{00\n\r", what );
    send_to_char( buf, ch );
    return true;
}

/* ------------------------------------------------ luck on everything else
 *
 * Owner, 2026-12-03: "luck should affect almost all things chance ...
 * including drops, resisting bad things happening", reasonably ("we need
 * elements of chance"), and told only "when it's a luck that matters".
 *
 *   luck_chance()        a good chance (a drop, a find) scaled: more by
 *                        LUCK_GOOD_STEP percent of itself a point above
 *                        neutral, less by LUCK_LOW_STEP a point below. A
 *                        sure thing stays sure; luck never makes one.
 *   luck_rescue()        something bad about to happen to a player -- a
 *                        trap, a curse, poison, blindness, sleep, a weapon
 *                        or shield breaking -- gets a second chance,
 *                        LUCK_RESCUE_STEP percent a point above neutral.
 *                        Low luck never makes it worse.
 *   luck_skill_rescue()  a player's own failed skill or spell roll:
 *                        half that, and never told.
 *   luck_tell()          "Luck is with you: ..." in luck's green, at most
 *                        once every LUCK_TELL_SECONDS.
 *
 * A fight's ordinary hits and misses (one_hit, dodge, parry) are left to
 * chance; a fighting skill that rolls through skill_roll_landed/missed
 * (kick, bash, backstab, steal ...) gets luck_skill_rescue like any skill.
 */

/* Tests: TOC_LUCK_ROLLS=always lands every luck roll while any luck is
   held (as luck_roll does); =never lands none. Read once, on the first
   roll: tests set it before the game starts and nothing changes it after
   (performance pass, Dec 4, 2026: no getenv on every roll). */
static int luck_forced( void )
{
    static int forced = 2;      /* 2: not read yet */

    if ( forced == 2 )
    {
        const char *how = getenv( "TOC_LUCK_ROLLS" );

        if ( how != NULL && !strcmp( how, "always" ) )
            forced = 1;
        else if ( how != NULL && !strcmp( how, "never" ) )
            forced = -1;
        else
            forced = 0;
    }
    return forced;
}

int luck_chance( CHAR_DATA *ch, int chance, int full )
{
    long scaled;
    int bonus = luck_bonus( ch );

    if ( chance <= 0 || chance >= full || bonus == 0 )
        return chance;
    scaled = (long) chance
           + (long) chance * ( bonus > 0 ? LUCK_GOOD_STEP : LUCK_LOW_STEP ) * bonus / 100;
    if ( bonus > 0 )
        return (int) URANGE( (long) chance, scaled, (long) full - 1 );
    return (int) URANGE( 0L, scaled, (long) chance );
}

/* A good chance in `full` rolled with luck. *by_luck, when asked, says it
   landed only for the luck (for a message). */
bool luck_chance_roll( CHAR_DATA *ch, int chance, int full, bool *by_luck )
{
    int roll = number_range( 1, UMAX( 1, full ) );
    int lucky = luck_chance( ch, chance, full );

    if ( by_luck != NULL )
        *by_luck = roll > chance && roll <= lucky;
    return roll <= lucky;
}

void luck_tell( CHAR_DATA *ch, const char *what )
{
    char buf[MAX_STRING_LENGTH];

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || what == NULL )
        return;
    if ( ch->pcdata->luck_told_at != 0
    &&   current_time - ch->pcdata->luck_told_at < LUCK_TELL_SECONDS )
        return;
    ch->pcdata->luck_told_at = current_time;
    snprintf( buf, sizeof(buf), "{0ALuck is with you: %s{00\n\r", what );
    send_to_char( buf, ch );
}

bool luck_rescue( CHAR_DATA *ch, const char *what )
{
    int bonus = luck_bonus( ch );
    int forced = luck_forced();

    if ( bonus <= 0 || forced < 0 )
        return false;
    if ( forced == 0 && number_percent() > LUCK_RESCUE_STEP * bonus )
        return false;
    if ( what != NULL )
        luck_tell( ch, what );
    return true;
}

bool luck_skill_rescue( CHAR_DATA *ch )
{
    int bonus;

    /* A player's own roll: a pet's skills are its own. The tests' forced
       luck is left out, so a lucky test character's skills still miss.
       The switch is read once, on the first call (set before boot). */
    static const char *forced = NULL;
    static bool forced_read = false;

    if ( !forced_read )
    {
        forced = getenv( "TOC_LUCK_RESCUE" );
        forced_read = true;
    }
    if ( ch == NULL || IS_NPC(ch) || luck_forced() < 0 )
        return false;
    bonus = luck_bonus( ch );
    /* Tests: TOC_LUCK_RESCUE=always rescues every failed roll of a player
       above neutral, so a test can show what luck may and may not save
       (an untrained skill never: review, Dec 4, 2026). */
    if ( bonus > 0 && forced != NULL && !strcmp( forced, "always" ) )
        return true;
    return bonus > 0 && number_range( 1, 200 ) <= LUCK_RESCUE_STEP * bonus;
}

/* raw_kill, before the corpse is made: now and then a lucky killer finds
   more coin on what they slew, LUCK_FIND_STEP in a thousand a point above
   neutral -- a kill's worth, into the purse the corpse takes its coin
   from. A charmed pet's kill is its master's luck and its master's find. */
void luck_kill_find( CHAR_DATA *ch, CHAR_DATA *victim )
{
    CHAR_DATA *who;
    int bonus, forced = luck_forced();

    if ( ch == NULL || victim == NULL || !IS_NPC(victim) || ch == victim )
        return;
    if ( ( who = luck_holder( ch ) ) == NULL || who == victim )
        return;
    bonus = luck_bonus( who );
    if ( bonus <= 0 || forced < 0 )
        return;
    if ( forced == 0 && number_range( 1, 1000 ) > LUCK_FIND_STEP * bonus )
        return;
    gain_copper( victim, black_market_kill_value( victim->level ) );
    luck_tell( who, "there is more coin on this kill than it looked." );
}
