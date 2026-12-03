/***************************************************************************
 * The dungeon herald (mob 2411, dresden.are): a crier who walks Dresden    *
 * telling players about the dungeons beneath the Hall of Heroes.           *
 *                                                                          *
 * The owner's rule: "don't get annoying, just make it clear." So:          *
 *   - a handful of plain lines, one set while the dungeons are closed      *
 *     ("open soon") and one while they are open (where, how to start,      *
 *     levels, rewards, HELP DUNGEON or the Oracle);                        *
 *   - he SAYs one line at most every 4 to 5 minutes, only to players in    *
 *     his room;                                                            *
 *   - nobody hears the same line from him twice within 30 minutes;         *
 *   - he YELLs one line to Dresden at most every 30 minutes, and only      *
 *     when somebody in Dresden has not heard a yell of his since they      *
 *     came;                                                                *
 *   - never to a player who is AFK, fighting, asleep, link-dead, or who    *
 *     is in a run or started one today (dungeon_ran_today).                *
 *   - (Dec 3, 2026, owner) He rings his handbell and hands each character  *
 *     a pamphlet (READ PAMPHLET) the first time they meet -- as they walk  *
 *     in on him, he on them, or at his next beat -- and never again: the  *
 *     gift is saved (HeraldPamphlet). Not while the dungeons are closed,  *
 *     not to staff or anyone above level 59, nor on the terms above.       *
 *                                                                          *
 * Time is counted in beats: one beat is one of his mobile updates (every   *
 * PULSE_MOBILE, 4 seconds), so the test clock's TESTCLOCK PULSE moves him  *
 * exactly as the game does. While the test clock is frozen the wall        *
 * clock's mobile updates leave him alone, as they leave wandering.         *
 * Nothing is saved: a reboot forgets who heard what.                       *
 ***************************************************************************/

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "merc.h"
#include "dungeon.h"
#include "testclock.h"

#define HERALD_SAY_MIN      60      /* beats: 4 minutes */
#define HERALD_SAY_MAX      75      /* 5 minutes */
#define HERALD_YELL_MIN     450     /* 30 minutes */
#define HERALD_YELL_MAX     480     /* 32 minutes */
#define HERALD_FIRST_YELL_MIN 75    /* 5 to 10 minutes after the first beat */
#define HERALD_FIRST_YELL_MAX 150
#define HERALD_REPEAT       450     /* the same line to the same player */
#define HERALD_EARS         256     /* players remembered, oldest forgotten */

/* Every line he has, each under 76 characters, no colour of its own (the
   say and yell colours are the player's, as anybody's speech). A line's
   place in this table is what a player's memory keeps. */
static const char *const herald_lines[] =
{
    /* Closed: says. */
    "The dungeons beneath the Hall of Heroes open soon!",
    "Their hall is down from Oak Tree Square, then east. Hollis Vane keeps it.",
    "Levels 5 to 59 may go, alone or in a group of up to four.",
    "Type HELP DUNGEON to learn more, or PRAY and ask the Oracle.",
    /* Closed: the yell. */
    "The dungeons beneath the Hall of Heroes open soon! Type HELP DUNGEON.",
    /* Open: says. */
    "The dungeons are open! From Oak Tree Square go DOWN, then EAST.",
    "In the warden's hall type DUNGEON START. Your group: DUNGEON JOIN <leader>.",
    "Levels 5 to 59, alone or in a group of up to four close in level.",
    "Each run gives gear made for your class, gems and quest points.",
    "Type HELP DUNGEON for everything, or PRAY and ask the Oracle.",
    /* Open: the yell. */
    "The dungeons are open! Oak Tree Square, DOWN then EAST. HELP DUNGEON."
};

#define HERALD_LINES        ( (int) ( sizeof(herald_lines) / sizeof(herald_lines[0]) ) )
#define HERALD_CLOSED_FIRST 0
#define HERALD_CLOSED_SAYS  4
#define HERALD_CLOSED_YELL  4
#define HERALD_OPEN_FIRST   5
#define HERALD_OPEN_SAYS    5
#define HERALD_OPEN_YELL    10

/* What he remembers of one player: the beat each line last reached them
   (0 never), and the last of his yells they heard (0 none; he counts
   them from 1). */
typedef struct herald_ear
{
    int  serial;
    long heard[sizeof(herald_lines) / sizeof(herald_lines[0])];
    long yell;
    long touched;
} HERALD_EAR;

static HERALD_EAR herald_ears[HERALD_EARS];
static int  herald_nears;
static long herald_beat;
static long herald_next_say;
static long herald_next_yell;
static long herald_yells;       /* how many he has yelled since boot */
static int  herald_cycle;       /* the next say line to try, per state */

bool spec_dungeon_herald( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg );

/* The herald himself: nobody fights him or casts at him (is_safe and
   is_safe_spell ask), as nobody fights the Oracle. */
bool dungeon_herald_mob( const CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->pIndexData != NULL
        && ch->pIndexData->vnum == MOB_VNUM_DUNGEON_HERALD;
}

static HERALD_EAR *herald_ear( CHAR_DATA *vch, bool make )
{
    int serial = player_serial( vch ), i, oldest = 0;

    if ( serial <= 0 )
        return NULL;
    for ( i = 0; i < herald_nears; i++ )
        if ( herald_ears[i].serial == serial )
            return &herald_ears[i];
    if ( !make )
        return NULL;
    if ( herald_nears < HERALD_EARS )
        i = herald_nears++;
    else
    {
        for ( i = 1; i < HERALD_EARS; i++ )
            if ( herald_ears[i].touched < herald_ears[oldest].touched )
                oldest = i;
        i = oldest;
    }
    memset( &herald_ears[i], 0, sizeof(herald_ears[i]) );
    herald_ears[i].serial = serial;
    herald_ears[i].touched = herald_beat;
    return &herald_ears[i];
}

/* A player he may speak to at all: awake, at the keyboard, not fighting,
   with no run today. */
static bool herald_may_tell( CHAR_DATA *vch )
{
    return vch != NULL && !IS_NPC(vch)
        && vch->desc != NULL && vch->desc->connected == CON_PLAYING
        && vch->in_room != NULL
        && vch->position > POS_SLEEPING
        && vch->fighting == NULL
        && !IS_SET(vch->act, PLR_AFK)
        && !dungeon_ran_today( vch );
}

/* Whether this player may hear that line now. */
static bool herald_fresh( CHAR_DATA *vch, int line )
{
    HERALD_EAR *ear = herald_ear( vch, false );

    return ear == NULL || ear->heard[line] == 0
        || herald_beat - ear->heard[line] >= HERALD_REPEAT;
}

static void herald_tell( CHAR_DATA *mob, CHAR_DATA *vch, int line, bool yell )
{
    char format[64];
    HERALD_EAR *ear;

    snprintf( format, sizeof(format), yell ? "{%02X$n yells '$t'{00" : "{%02X$n says '$t'{00",
              yell ? COL_SHOUTS : COL_SAYS );
    act_new_cstr( format, mob, herald_lines[line], vch, TO_VICT, POS_RESTING );
    if ( ( ear = herald_ear( vch, true ) ) != NULL )
    {
        ear->heard[line] = herald_beat;
        ear->touched = herald_beat;
        if ( yell )
            ear->yell = herald_yells;
    }
}

/* One say to his room: the next line in turn that somebody there may
   hear, to those who may. True when anybody heard it. */
static bool herald_say( CHAR_DATA *mob )
{
    CHAR_DATA *vch;
    bool open = dungeon_is_open();
    int first = open ? HERALD_OPEN_FIRST : HERALD_CLOSED_FIRST;
    int count = open ? HERALD_OPEN_SAYS : HERALD_CLOSED_SAYS;
    int k, line;
    bool said = false;

    for ( k = 0; k < count && !said; k++ )
    {
        line = first + ( herald_cycle + k ) % count;
        for ( vch = mob->in_room->people; vch != NULL; vch = vch->next_in_room )
            if ( herald_may_tell( vch ) && herald_fresh( vch, line ) )
            {
                herald_tell( mob, vch, line, false );
                said = true;
            }
        if ( said )
            herald_cycle = ( herald_cycle + k + 1 ) % count;
    }
    return said;
}

/* One yell to everyone in his area who may hear it -- only when one of
   them has not been in Dresden for a yell of his yet. */
static bool herald_yell( CHAR_DATA *mob )
{
    DESCRIPTOR_DATA *d;
    CHAR_DATA *vch;
    HERALD_EAR *ear;
    int line = dungeon_is_open() ? HERALD_OPEN_YELL : HERALD_CLOSED_YELL;
    bool someone_new = false;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        vch = d->character;
        if ( d->connected != CON_PLAYING || vch == NULL || vch->in_room == NULL
        ||   vch->in_room->area != mob->in_room->area
        ||   !herald_may_tell( vch ) || IS_SET(vch->comm, COMM_QUIET)
        ||   !herald_fresh( vch, line ) )
            continue;
        ear = herald_ear( vch, false );
        if ( ear == NULL || ear->yell == 0 || ear->yell != herald_yells )
            someone_new = true;
    }
    if ( !someone_new )
        return false;

    herald_yells++;
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        vch = d->character;
        if ( d->connected != CON_PLAYING || vch == NULL || vch->in_room == NULL
        ||   vch->in_room->area != mob->in_room->area
        ||   !herald_may_tell( vch ) || IS_SET(vch->comm, COMM_QUIET)
        ||   !herald_fresh( vch, line ) )
            continue;
        herald_tell( mob, vch, line, true );
    }
    return true;
}

/* Whether he may hand this player his pamphlet now: the first time, the
   dungeons open, the player one who may go (level 59 or below, not staff)
   and one he may speak to. */
static bool herald_owes_pamphlet( CHAR_DATA *mob, CHAR_DATA *vch )
{
    return mob != NULL && vch != NULL && !IS_NPC(vch) && vch->pcdata != NULL
        && !vch->pcdata->herald_pamphlet
        && vch->level <= 59 && !IS_IMMORTAL(vch)
        && mob->in_room != NULL && vch->in_room == mob->in_room
        && mob->fighting == NULL && mob->position == POS_STANDING
        && dungeon_is_open( ) && herald_may_tell( vch ) && can_see( mob, vch );
}

/* The bell, and the pamphlet into their hands (at their feet when their
   hands are full). Marked at once, so it is given once. */
static void herald_give_pamphlet( CHAR_DATA *mob, CHAR_DATA *vch )
{
    OBJ_INDEX_DATA *index = get_obj_index( OBJ_VNUM_DUNGEON_PAMPHLET );
    OBJ_DATA *pamphlet;

    if ( index == NULL || ( pamphlet = create_object( index, 0 ) ) == NULL )
        return;
    vch->pcdata->herald_pamphlet = true;
    act( "$n rings a brass handbell at you: 'The dungeons are open! Here, read this.'",
         mob, NULL, vch, TO_VICT );
    act( "$n rings a brass handbell and hands $N a pamphlet.", mob, NULL, vch, TO_NOTVICT );
    if ( vch->carry_number + get_obj_number( pamphlet ) > can_carry_n( vch ) )
    {
        obj_to_room( pamphlet, vch->in_room );
        act( "$n sets a pamphlet about the dungeons at your feet, your hands being full.",
             mob, NULL, vch, TO_VICT );
    }
    else
    {
        obj_to_char( pamphlet, vch );
        act( "$n hands you a pamphlet about the dungeons.", mob, NULL, vch, TO_VICT );
    }
    send_to_char( "READ PAMPHLET to read it, or HELP DUNGEON.\n\r", vch );
}

/* Everyone in his room he owes a pamphlet. */
static void herald_greet_room( CHAR_DATA *mob )
{
    CHAR_DATA *vch, *vnext;

    if ( mob->in_room == NULL )
        return;
    for ( vch = mob->in_room->people; vch != NULL; vch = vnext )
    {
        vnext = vch->next_in_room;
        if ( herald_owes_pamphlet( mob, vch ) )
            herald_give_pamphlet( mob, vch );
    }
}

void dungeon_herald_entered( CHAR_DATA *ch )
{
    CHAR_DATA *mob;

    if ( ch == NULL || ch->in_room == NULL )
        return;
    if ( dungeon_herald_mob( ch ) )
    {
        herald_greet_room( ch );
        return;
    }
    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->pcdata->herald_pamphlet )
        return;
    for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
        if ( dungeon_herald_mob( mob ) )
        {
            if ( herald_owes_pamphlet( mob, ch ) )
                herald_give_pamphlet( mob, ch );
            return;
        }
}

/* Only one herald counts the beats and speaks: one a staff member loads
   beside the reset one would otherwise double his pace. */
static bool herald_is_the_voice( CHAR_DATA *mob )
{
    CHAR_DATA *vch;
    LIST_ITERATOR iter;

    if ( mob->pIndexData == NULL || mob->pIndexData->count <= 1 )
        return true;
    FOR_EACH_CHARACTER( iter, vch )
        if ( IS_NPC(vch) && vch->pIndexData == mob->pIndexData && vch->in_room != NULL )
            return vch == mob;
    return true;
}

bool spec_dungeon_herald( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM( ch );
    UNUSED_PARAM( arg );

    /* A command typed in his room (interp.c) is not his beat. */
    if ( cmd != NULL || testclock_frozen() )
        return false;
    if ( mob->in_room == NULL || mob->fighting != NULL || mob->position != POS_STANDING
    ||   !herald_is_the_voice( mob ) )
        return false;

    herald_beat++;
    /* Anyone come into his room another way (a login, a transfer): the
       pamphlet, once. */
    herald_greet_room( mob );
    if ( herald_next_yell == 0 )
    {
        herald_next_say = herald_beat;
        herald_next_yell = herald_beat
                         + number_range( HERALD_FIRST_YELL_MIN, HERALD_FIRST_YELL_MAX );
    }

    if ( herald_beat >= herald_next_say && herald_say( mob ) )
        herald_next_say = herald_beat + number_range( HERALD_SAY_MIN, HERALD_SAY_MAX );
    else if ( herald_beat >= herald_next_yell && herald_yell( mob ) )
        herald_next_yell = herald_beat + number_range( HERALD_YELL_MIN, HERALD_YELL_MAX );

    /* False: he goes on to wander, as any mobile. */
    return false;
}
