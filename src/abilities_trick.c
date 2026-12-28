/***************************************************************************
 * abilities_trick.c -- the new abilities, stage 3b (owner, 2026-12-01).
 *
 * Vesper the illusionist (mob 2410, Dresden's Dark Alley; WALKTO VESPER)
 * sells the TRICKERY group to any guild and keeps a prank shop. This file
 * holds the group's spells and the prank items (HELP NEW ABILITIES, HELP
 * PRANKS):
 *
 *  - Ventriloquate: the speaker is someone in the room the caster can
 *    see, never staff. The room hears "<Speaker> says '...'", those who
 *    save "Someone makes <Speaker> say '...'"; the speaker is always told,
 *    with their own save; staff always see who did it.
 *  - Lure: a noise thrown into a neighbouring room brings one mobile that
 *    can move. Hyrule's own and the treasure goblin pay it no heed; that
 *    is refused before any cost. A short cooldown, so a room is not pulled
 *    one by one.
 *  - Disguise: the caster's name in LOOK and the room's list only, until
 *    they leave the room (char_from_room: any way) or a fight starts
 *    (set_fighting). Staff and those fighting them see the truth; WHO,
 *    tells and channels are untouched. Never saved.
 *  - Smoke Cloud: the room fills for three combat rounds. Everyone in it,
 *    and anyone who walks in, has a lower hit roll (a free-running round
 *    affect, stripped on leaving), and a FLEE out of it always finds a way.
 *  - Pranks: smoke pellets (a smoke cloud pill), the lure whistle (a wand
 *    of lure, ZAP <direction>), cosmetic disguise pieces, a rubber chicken
 *    (attack "squeak"), a whoopee cushion (spent by the next player who
 *    sits or rests on it), sneezing powder (THROW) and a joy buzzer
 *    (HANDSHAKE). None does harm; none touches staff; none works in Hyrule
 *    or a jail; the active ones share a short cooldown ("pranks").
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "interp.h"
#include "magic.h"
#include "numparse.h"
#include "dungeon.h"
#include "dungeon_events.h"     /* a dungeon's treasure runner scorns a lure */

extern char * const dir_name[];

#define SMOKE_ROUNDS        3
#define SMOKE_ROOMS_MAX    32
#define SNEEZE_ROUNDS       3


/* ------------------------------------------------------------------ */
/* Shared                                                              */
/* ------------------------------------------------------------------ */

/* Staff, or a body staff are in (a switched immortal). */
static bool staff_body( CHAR_DATA *ch )
{
    if ( ch == NULL )
        return false;
    if ( !IS_NPC(ch) )
        return IS_IMMORTAL(ch);
    return ch->desc != NULL && ch->desc->original != NULL
        && IS_IMMORTAL(ch->desc->original);
}

/* A jail: the jail room, any room flagged ROOM_JAIL (review, stage 3b:
   only the one vnum was asked). */
static bool jail_room( const ROOM_INDEX_DATA *room )
{
    return room != NULL
        && ( room->vnum == ROOM_VNUM_JAIL || IS_SET(room->room_flags, ROOM_JAIL) );
}

/* No prank in Hyrule or a jail. Said to ch when tell; true when refused. */
static bool prank_place_refuses_said( CHAR_DATA *ch, bool tell )
{
    if ( ch->in_room == NULL )
        return true;
    if ( IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) )
    {
        if ( tell )
            send_to_char( "Hyrule is no place for tricks and pranks.\n\r", ch );
        return true;
    }
    if ( jail_room( ch->in_room ) || is_jailed( ch ) )
    {
        if ( tell )
            send_to_char( "Not in a jail.\n\r", ch );
        return true;
    }
    return false;
}

static bool prank_place_refuses( CHAR_DATA *ch )
{
    return prank_place_refuses_said( ch, true );
}

/* Whom a prank may not be played on. Said to ch; true when refused. */
static bool prank_target_refuses( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( victim == ch )
    {
        send_to_char( "Prank yourself?  Where is the fun in that?\n\r", ch );
        return true;
    }
    if ( staff_body( victim ) )
    {
        send_to_char( "Staff are not for pranking.\n\r", ch );
        return true;
    }
    if ( is_jailed( victim ) )
    {
        send_to_char( "Leave the prisoner be.\n\r", ch );
        return true;
    }
    /* Only on someone awake, at peace and at the keyboard (review, stage
       3b): a prank on a sleeper, a fighter, an AFK or link-dead player is
       just a nuisance they cannot answer. */
    if ( !IS_NPC(victim) && victim->desc == NULL )
    {
        act( "$N has lost $S link; leave $M be.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_AFK) )
    {
        act( "$N is away from the keyboard; leave $M be.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( victim->position < POS_RESTING )
    {
        act( "$N is in no state to notice.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    if ( victim->fighting != NULL || victim->position == POS_FIGHTING )
    {
        act( "Not while $N is fighting.", ch, NULL, victim, TO_CHAR );
        return true;
    }
    return false;
}

static void cap_copy( char *out, size_t size, const char *in )
{
    toc_strlcpy( out, in != NULL ? in : "someone", size );
    out[0] = UPPER( out[0] );
}

/* The name a viewer knows ch by, for staff: always the real one. */
static const char *true_name( CHAR_DATA *ch )
{
    return IS_NPC(ch) ? ch->short_descr : ch->name;
}

/* What looker calls ch here: a disguise they do not see through, else
   PERS (review, stage 3b: a ventriloquated line named a disguised
   speaker, unmasking them). */
static const char *seen_name( CHAR_DATA *ch, CHAR_DATA *looker )
{
    const char *disguise = disguise_seen( ch, looker );

    return disguise != NULL ? disguise : PERS( ch, looker );
}


/* ------------------------------------------------------------------ */
/* Ventriloquate                                                       */
/* ------------------------------------------------------------------ */

/* The speaker named at the start of `text', the rest left in *said. NULL
   (and the reason told, when tell) if there is none that may be used. */
static CHAR_DATA *ventriloquate_speaker( CHAR_DATA *ch, char *text, char **said, bool tell )
{
    char who[MAX_INPUT_LENGTH];
    CHAR_DATA *speaker;
    char *rest;

    rest = one_argument( text, who );
    while ( *rest == ' ' )
        rest++;
    if ( said != NULL )
        *said = rest;
    if ( who[0] == '\0' || rest[0] == '\0' )
    {
        if ( tell )
            send_to_char( "Make whom say what?  CAST VENTRILOQUATE <speaker> <message>\n\r", ch );
        return NULL;
    }
    if ( !IS_NPC(ch) && IS_SET(ch->comm, COMM_MUTE) )
    {
        if ( tell )
            send_to_char( "The gods have silenced you!\n\r", ch );
        return NULL;
    }
    /* Not in Hyrule -- no "Ganon says" -- nor a jail (review, stage 3b). */
    if ( prank_place_refuses_said( ch, tell ) )
        return NULL;
    if ( ( speaker = get_char_room( ch, who ) ) == NULL )
    {
        if ( tell )
            send_to_char( "They aren't here: the speaker must be someone in this room you can see.\n\r", ch );
        return NULL;
    }
    if ( speaker == ch )
    {
        if ( tell )
            send_to_char( "That is only your own voice: just SAY it.\n\r", ch );
        return NULL;
    }
    if ( staff_body( speaker ) )
    {
        if ( tell )
            send_to_char( "You cannot put words in a staff member's mouth.\n\r", ch );
        return NULL;
    }
    if ( hyrule_native( speaker ) || is_jailed( speaker ) )
    {
        if ( tell )
            act( "$N's voice is not yours to borrow.", ch, NULL, speaker, TO_CHAR );
        return NULL;
    }
    return speaker;
}

void spell_ventriloquate( int sn, int level, CHAR_DATA *ch, void *vo )
{
    char text[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char who[MAX_INPUT_LENGTH];
    char by[MAX_INPUT_LENGTH];
    CHAR_DATA *speaker, *vch;
    char *said;

    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    if ( !IS_NPC(ch) && ch->pcdata->on_quest )
    {
        send_to_char( "This spell is inactive on a Hero Quest.\n\r", ch );
        return;
    }
    if ( ch->in_room == NULL )
        return;
    toc_strlcpy( text, target_name != NULL ? target_name : "", sizeof(text) );
    if ( ( speaker = ventriloquate_speaker( ch, text, &said, true ) ) == NULL )
        return;

    for ( vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room )
    {
        if ( vch == speaker )
        {
            /* Always told, with their own save. */
            if ( saves_spell( level, vch ) )
            {
                cap_copy( by, sizeof(by), seen_name( ch, vch ) );
                snprintf( buf, sizeof(buf), "%s says '%s' in your voice.{00\n\r", by, said );
            }
            else
                snprintf( buf, sizeof(buf), "Someone says '%s' in your voice.{00\n\r", said );
            send_to_char( buf, vch );
            continue;
        }
        if ( vch->position <= POS_SLEEPING )
            continue;
        cap_copy( who, sizeof(who), seen_name( speaker, vch ) );
        if ( vch == ch )
            snprintf( buf, sizeof(buf), "You make %s say '%s'.{00\n\r", seen_name( speaker, vch ), said );
        else if ( staff_body( vch ) )
        {
            cap_copy( by, sizeof(by), true_name( ch ) );
            snprintf( buf, sizeof(buf), "(%s) {%02X%s says '%s'{00\n\r", by, COL_SAYS, who, said );
        }
        else if ( saves_spell( level, vch ) )
            snprintf( buf, sizeof(buf), "Someone makes %s say '%s'.{00\n\r", seen_name( speaker, vch ), said );
        else
            snprintf( buf, sizeof(buf), "{%02X%s says '%s'{00\n\r", COL_SAYS, who, said );
        send_to_char( buf, vch );
    }
}


/* ------------------------------------------------------------------ */
/* Lure                                                                */
/* ------------------------------------------------------------------ */

/* Who pays a lure no heed whatever: Hyrule's bosses/guardians and named
   NPCs, dungeon bosses/guardians/uniques/runners, and the treasure goblin. */
static bool lure_scorned( CHAR_DATA *rch )
{
    return hyrule_named_or_boss( rch )
        || ( dungeon_creature( rch ) && !dungeon_trash_mob( rch ) )
        || is_treasure_goblin( rch )
        || dungeon_event_runner( rch );
}

/* A room no mobile is lured into (review, stage 3b: lure moved a mobile
   by char_from_room/char_to_room, past every rule walking keeps): NO_MOB,
   safe, private or solitary, staff-only, newbies-only, a jail, the
   Temple and altar, any class's guild room. */
static bool lure_room_closed( ROOM_INDEX_DATA *here )
{
    int iClass, iGuild;

    if ( here == NULL || jail_room( here )
    ||   here->vnum == ROOM_VNUM_TEMPLE || here->vnum == ROOM_VNUM_ALTAR
    ||   IS_SET(here->room_flags, ROOM_NO_MOB | ROOM_SAFE | ROOM_PRIVATE
                                  | ROOM_SOLITARY | ROOM_IMP_ONLY | ROOM_GODS_ONLY
                                  | ROOM_NEWBIES_ONLY) )
        return true;
    for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
        for ( iGuild = 0; iGuild < MAX_GUILD; iGuild++ )
            if ( class_table[iClass].guild[iGuild] == here->vnum )
                return true;
    return false;
}

/* An aggressive mobile is not brought down on anybody but the caster and
   their group (review, stage 3b: a lure dragged one onto other players). */
static bool lure_endangers( CHAR_DATA *ch, CHAR_DATA *rch, ROOM_INDEX_DATA *here )
{
    CHAR_DATA *vch;

    if ( !IS_SET(rch->act, ACT_AGGRESSIVE) )
        return false;
    for ( vch = here->people; vch != NULL; vch = vch->next_in_room )
        if ( !IS_NPC(vch) && vch != ch && !is_same_group( ch, vch ) && !staff_body( vch ) )
            return true;
    return false;
}

/* A mobile that can move and would come: not a world sentinel (regular
   dungeon trash and non-boss Hyrule foes may still be lured to split rooms),
   not a shopkeeper, trainer or other protected mobile, a pet or charmie,
   somebody's body, ridden, fighting or lying down; never out of its own area. */
static bool lure_may_come( CHAR_DATA *rch, ROOM_INDEX_DATA *here )
{
    bool can_move = !IS_SET(rch->act, ACT_SENTINEL)
                 || dungeon_trash_mob( rch )
                 || ( hyrule_foe( rch ) && !is_hyrule_guardian( rch ) );
    return IS_NPC(rch) && rch->desc == NULL
        && can_move && !IS_SET(rch->act, ACT_PET)
        && !is_protected_npc( rch ) && !IS_AFFECTED(rch, AFF_CHARM)
        && rch->master == NULL && rch->fighting == NULL && !rch->ridden
        && rch->position == POS_STANDING
        && rch->in_room != NULL && rch->in_room->area == here->area
        && !lure_scorned( rch );
}

/* The mobile a lure to the given side would bring, or NULL with the
   reason said. */
static CHAR_DATA *lure_pick( CHAR_DATA *ch, int door )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *rch, *pick = NULL, *scorner = NULL, *menace = NULL;
    ROOM_INDEX_DATA *here = ch->in_room, *there;
    EXIT_DATA *pexit;
    int n = 0;

    if ( here == NULL || door < 0 || door > DIR_SOUTHWEST )
        return NULL;
    if ( jail_room( here ) || is_jailed( ch ) )
    {
        send_to_char( "Not in a jail.\n\r", ch );
        return NULL;
    }
    if ( lure_room_closed( here ) )
    {
        send_to_char( "Nothing would follow a noise into a room like this one.\n\r", ch );
        return NULL;
    }
    if ( ( pexit = here->exit[door] ) == NULL || ( there = pexit->u1.to_room ) == NULL
    ||   ( IS_SET(pexit->exit_info, EX_SECRET) && IS_SET(pexit->exit_info, EX_CLOSED) ) )
    {
        snprintf( buf, sizeof(buf), "There is no way %s for a noise to go.\n\r", dir_name[door] );
        send_to_char( buf, ch );
        return NULL;
    }
    if ( IS_SET(pexit->exit_info, EX_CLOSED) )
    {
        snprintf( buf, sizeof(buf), "The way %s is shut; your noise would only bounce off the door.\n\r",
                  dir_name[door] );
        send_to_char( buf, ch );
        return NULL;
    }
    for ( rch = there->people; rch != NULL; rch = rch->next_in_room )
    {
        if ( IS_NPC(rch) && lure_scorned( rch ) && scorner == NULL )
            scorner = rch;
        if ( !lure_may_come( rch, here ) )
            continue;
        if ( lure_endangers( ch, rch, here ) )
        {
            if ( menace == NULL )
                menace = rch;
            continue;
        }
        /* One of them, at random. */
        if ( number_range( 0, n ) == 0 )
            pick = rch;
        n++;
    }
    if ( pick != NULL )
        return pick;
    if ( scorner != NULL && is_treasure_goblin( scorner ) )
        act( "$N cackles at your noise: nothing draws a goblin away from gold.",
             ch, NULL, scorner, TO_CHAR );
    else if ( scorner != NULL )
        act( "$N answers to Hyrule and pays your noise no heed.", ch, NULL, scorner, TO_CHAR );
    else if ( menace != NULL )
        act( "You think better of it: $N would fall on others here.", ch, NULL, menace, TO_CHAR );
    else
    {
        snprintf( buf, sizeof(buf), "Nothing to the %s would come at a noise.\n\r", dir_name[door] );
        send_to_char( buf, ch );
    }
    return NULL;
}

static void lure_pull( CHAR_DATA *ch, CHAR_DATA *mob )
{
    ROOM_INDEX_DATA *here = ch->in_room;

    act( "$n pricks up $s ears at a noise and wanders off to investigate.", mob, NULL, NULL, TO_ROOM );
    char_from_room( mob );
    char_to_room( mob, here );
    act( "$n wanders in, looking for the source of a noise.", mob, NULL, NULL, TO_ROOM );
}

static int lure_direction( CHAR_DATA *ch, const char *text, bool tell )
{
    char arg[MAX_INPUT_LENGTH];
    char copy[MAX_INPUT_LENGTH];
    int door;

    toc_strlcpy( copy, text != NULL ? text : "", sizeof(copy) );
    one_argument( copy, arg );
    if ( arg[0] == '\0' || ( door = door_direction_word( arg ) ) < 0 )
    {
        if ( tell )
            send_to_char( "Throw the noise which way?  CAST LURE <direction>\n\r", ch );
        return -1;
    }
    return door;
}

void spell_lure( int sn, int level, CHAR_DATA *ch, void *vo )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *mob;
    int door;

    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    if ( ch->in_room == NULL || ( door = lure_direction( ch, target_name, true ) ) < 0 )
        return;
    if ( ( mob = lure_pick( ch, door ) ) == NULL )
        return;
    snprintf( buf, sizeof(buf), "You throw a small noise off to the %s.\n\r", dir_name[door] );
    send_to_char( buf, ch );
    lure_pull( ch, mob );
    if ( !IS_NPC(ch) )
        cooldown_start( ch, sn, ability_cooldown_seconds( sn ) );
}

/* ZAP <direction> with a lure whistle: a wand of lure, blown toward a
   side rather than at anybody. False for any other wand. */
bool lure_whistle_zap( CHAR_DATA *ch, OBJ_DATA *wand, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *mob;
    int door;

    if ( wand == NULL || wand->item_type != ITEM_WAND || wand->value[3] != gsn_lure )
        return false;
    if ( ( door = lure_direction( ch, argument, false ) ) < 0 )
    {
        send_to_char( "Blow it toward which way?  ZAP <direction>\n\r", ch );
        return true;
    }
    if ( jail_room( ch->in_room ) || is_jailed( ch ) )
    {
        send_to_char( "Not in a jail.\n\r", ch );
        return true;
    }
    if ( cooldown_refuses( ch, gsn_lure ) )
        return true;
    if ( wand->value[2] <= 0 )
    {
        act( "$p gives only a dry wheeze.", ch, wand, NULL, TO_CHAR );
        return true;
    }
    if ( ( mob = lure_pick( ch, door ) ) == NULL )
        return true;

    WAIT_STATE( ch, skill_table[gsn_lure].beats );
    snprintf( buf, sizeof(buf), "You blow a shrill note on $p, off to the %s.", dir_name[door] );
    act( buf, ch, wand, NULL, TO_CHAR );
    act( "$n blows a shrill note on $p.", ch, wand, NULL, TO_ROOM );
    lure_pull( ch, mob );
    if ( !IS_NPC(ch) )
        cooldown_start( ch, gsn_lure, ability_cooldown_seconds( gsn_lure ) );
    if ( --wand->value[2] <= 0 )
    {
        act( "$p cracks, and will whistle no more.", ch, wand, NULL, TO_CHAR );
        extract_obj( wand );
    }
    return true;
}


/* ------------------------------------------------------------------ */
/* Disguise                                                            */
/* ------------------------------------------------------------------ */

static const struct
{
    int         sex;        /* -1: anyone */
    const char *name;
} disguises[] =
{
    { -1,          "a hooded stranger"              },
    { SEX_MALE,    "a man in a fake mustache"       },
    { SEX_MALE,    "a man in thick glasses"         },
    { SEX_MALE,    "a stooped old man"              },
    { SEX_MALE,    "a man in a tall feathered hat"  },
    { SEX_FEMALE,  "a woman in a crooked wig"       },
    { SEX_FEMALE,  "a woman in a wide-brimmed hat"  },
    { SEX_FEMALE,  "a veiled lady"                  },
    { SEX_FEMALE,  "a stooped old woman"            },
    { SEX_NEUTRAL, "a masked figure"                },
    { SEX_NEUTRAL, "a figure in a grey cloak"       },
    { 0,           NULL                             }
};

static const char *disguise_name( CHAR_DATA *ch )
{
    int i, d;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ( d = ch->pcdata->disguise ) <= 0 )
        return NULL;
    for ( i = 0; disguises[i].name != NULL; i++ )
        if ( i == d - 1 )
            return disguises[i].name;
    return NULL;
}

/* What `looker' sees in place of victim's name in LOOK and the room's
   list, or NULL for the name: the victim themselves, staff and anyone
   fighting them see through it. */
const char *disguise_seen( CHAR_DATA *victim, CHAR_DATA *looker )
{
    const char *name = disguise_name( victim );

    if ( name == NULL || looker == NULL || looker == victim || staff_body( looker ) )
        return NULL;
    if ( looker->fighting == victim || victim->fighting == looker )
        return NULL;
    if ( !can_see( looker, victim ) )
        return NULL;
    return name;
}

/* AFFECTS' line. */
void disguise_show( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    const char *name = disguise_name( ch );

    if ( name == NULL )
        return;
    snprintf( buf, sizeof(buf), "Disguise: you pass for %s here, until you leave the room or a fight starts.\n\r",
              name );
    send_to_char( buf, ch );
}

static void disguise_drop( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char who[MAX_INPUT_LENGTH];
    CHAR_DATA *rch;

    if ( disguise_name( ch ) == NULL )
        return;
    if ( ch->in_room != NULL )
        for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        {
            const char *seen;

            if ( rch == ch || rch->position <= POS_SLEEPING || !can_see( rch, ch ) )
                continue;
            seen = disguise_seen( ch, rch );
            cap_copy( who, sizeof(who), seen != NULL ? seen : PERS( ch, rch ) );
            snprintf( buf, sizeof(buf), "%s pulls off their disguise.\n\r", who );
            send_to_char( buf, rch );
        }
    ch->pcdata->disguise = 0;
    ch->pcdata->disguise_room = 0;
    send_to_char( "You pull off your disguise.\n\r", ch );
}

void spell_disguise( int sn, int level, CHAR_DATA *ch, void *vo )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *rch;
    int i, n = 0, pick = -1;

    UNUSED_PARAM(level);
    UNUSED_PARAM(vo);
    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->in_room == NULL )
        return;
    if ( disguise_name( ch ) != NULL )
    {
        send_to_char( "You are disguised already.\n\r", ch );
        return;
    }
    for ( i = 0; disguises[i].name != NULL; i++ )
        if ( disguises[i].sex == -1 || disguises[i].sex == ch->sex )
        {
            if ( number_range( 0, n ) == 0 )
                pick = i;
            n++;
        }
    if ( pick < 0 )
        pick = 0;
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        if ( rch != ch && rch->position > POS_SLEEPING )
            send_to_char( "A puff of smoke swirls through the room and is gone.\n\r", rch );
    ch->pcdata->disguise = (sh_int) ( pick + 1 );
    ch->pcdata->disguise_room = ch->in_room->vnum;
    snprintf( buf, sizeof(buf), "You slip into a disguise: here you pass for %s, until you leave\n\r"
              "this room or a fight starts.\n\r", disguises[pick].name );
    send_to_char( buf, ch );
    cooldown_start( ch, sn, ability_cooldown_seconds( sn ) );
}

/* A fight ends a disguise (set_fighting, for both sides). */
void trick_fight_started( CHAR_DATA *ch )
{
    disguise_drop( ch );
}


/* ------------------------------------------------------------------ */
/* Smoke Cloud                                                         */
/* ------------------------------------------------------------------ */

static struct
{
    /* A pocket room (ROPE TRICK, HAVEN) is freed when it ends:
       extract_room calls smoke_room_forget first (review, 2026-12-02 --
       smoke thrown in a pocket read the freed room when it cleared). */
    ROOM_INDEX_DATA *room;
    int              rounds;
    int              penalty;
    /* Who threw it: a player's name, found again in the room by name (no
       pointer kept), "" for a mobile's. Whom the smoke hinders follows
       the ordinary PK window (smoke_may_touch). */
    char             caster[MAX_INPUT_LENGTH];
} smoke[SMOKE_ROOMS_MAX];

/* Tests only: TOC_SMOKE_ROUNDS holds a smoke cloud that many rounds, to
   flee from it more than once (tests/test_new_abilities_stage3b.py). */
static int smoke_rounds( void )
{
    static int test_rounds = -1;

    if ( test_rounds < 0 )
    {
        const char *env = getenv( "TOC_SMOKE_ROUNDS" );

        if ( env == NULL || !parse_int( env, 1, 1000, &test_rounds ) )
            test_rounds = 0;
    }
    return test_rounds > 0 ? test_rounds : SMOKE_ROUNDS;
}

static int smoke_slot( const ROOM_INDEX_DATA *room )
{
    int i;

    if ( room == NULL )
        return -1;
    for ( i = 0; i < SMOKE_ROOMS_MAX; i++ )
        if ( smoke[i].room == room && smoke[i].rounds > 0 )
            return i;
    return -1;
}

bool smoke_fills( const ROOM_INDEX_DATA *room )
{
    return smoke_slot( room ) >= 0;
}

/* Whether the smoke hinders rch (review, stage 3b: it lowered the hit
   roll of every player in the room, newbies and bystanders outside the PK
   window, with no cooldown to recast it): every mobile; the caster; staff
   never; another player only where the caster could reach them with an
   area spell (is_safe_spell: the PK window, the arena, a foe fighting the
   caster -- not the caster's group). With the caster gone, only in an
   arena.

   A player's pet or charmie is judged by its master (POLICY, owner's
   session decision 2026-12-02, which the owner may overturn: the smoke
   debuffed an unrelated player's pet despite is_safe_spell): hindered
   only where the master would be -- the caster's own, a PK-attackable
   master's, any in a mobile's smoke -- never outside the PK window, in a
   safe room, outside a DUEL's pair or inside a dungeon. */
static CHAR_DATA *smoke_caster_here( const CHAR_DATA *rch, int slot )
{
    CHAR_DATA *vch;

    for ( vch = rch->in_room->people; vch != NULL; vch = vch->next_in_room )
        if ( !IS_NPC(vch) && !str_cmp( vch->name, smoke[slot].caster ) )
            return vch;
    return NULL;
}

static bool smoke_may_touch( CHAR_DATA *rch, int slot )
{
    CHAR_DATA *caster, *owner = NULL;

    /* Never into a Frozen Tomb or a Divine Refuge, whoever threw it -- a
       mobile's smoke or a pellet's too (review, 2026-12-02). */
    if ( hero_untouchable( rch, rch, true ) )
        return false;
    if ( staff_body( rch ) || rch->in_room == NULL )
        return false;
    if ( IS_NPC(rch) )
    {
        owner = rch->master;
        if ( owner == NULL || IS_NPC(owner)
        ||   ( !IS_AFFECTED(rch, AFF_CHARM) && !IS_SET(rch->act, ACT_PET) ) )
            return true;        /* a mobile of its own */
    }
    if ( smoke[slot].caster[0] == '\0' )
        return true;            /* a mobile's smoke: no PK window to keep */
    caster = smoke_caster_here( rch, slot );
    if ( owner != NULL )
    {
        /* A player's pet or charmie: its master's protection. */
        if ( caster == owner )
            return true;
        if ( caster == NULL )
            return IS_SET(rch->in_room->room_flags, ROOM_ARENA) != 0;
        return !is_safe_spell( caster, owner, true ) && !dungeon_pk_refused( caster, rch );
    }
    if ( caster == rch )
        return true;
    if ( caster == NULL )
        return IS_SET(rch->in_room->room_flags, ROOM_ARENA) != 0;
    return !is_safe_spell( caster, rch, true );
}

static void smoke_touch( CHAR_DATA *rch, int slot )
{
    AFFECT_DATA af;

    if ( slot < 0 || is_affected( rch, gsn_smoke_cloud ) || !smoke_may_touch( rch, slot ) )
        return;
    af.type       = gsn_smoke_cloud;
    af.level      = 0;
    af.duration   = 0;
    af.location   = APPLY_HITROLL;
    af.modifier   = -smoke[slot].penalty;
    af.bitvector  = 0;
    af.bitvector2 = 0;
    affect_to_char_rounds( rch, &af, smoke[slot].rounds );
}

/* Once a combat round (violence_update, after round_effects_pulse, which
   counts the affects down in step). */
void smoke_rooms_pulse( void )
{
    CHAR_DATA *rch;
    int i;

    for ( i = 0; i < SMOKE_ROOMS_MAX; i++ )
    {
        if ( smoke[i].room == NULL || smoke[i].rounds <= 0 )
            continue;
        if ( --smoke[i].rounds > 0 )
            continue;
        for ( rch = smoke[i].room->people; rch != NULL; rch = rch->next_in_room )
        {
            if ( is_affected( rch, gsn_smoke_cloud ) )
                affect_strip( rch, gsn_smoke_cloud );
            if ( rch->position > POS_SLEEPING )
                send_to_char( "The smoke clears.\n\r", rch );
        }
        smoke[i].room = NULL;
    }
}

/* extract_room, before a pocket room is freed: its smoke goes with it,
   unannounced (whoever was inside was put out first, and trick_left_room
   took the smoke off them). */
void smoke_room_forget( const ROOM_INDEX_DATA *room )
{
    int i;

    if ( room == NULL )
        return;
    for ( i = 0; i < SMOKE_ROOMS_MAX; i++ )
        if ( smoke[i].room == room )
        {
            smoke[i].room   = NULL;
            smoke[i].rounds = 0;
        }
}

/* A FLEE's try in smoke: a real way out at random, so every try finds
   one; number_door() if there is none. */
int smoke_flee_door( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    int door, n = 0, pick = -1;

    for ( door = 0; door <= DIR_SOUTHWEST; door++ )
    {
        EXIT_DATA *pexit = room->exit[door];

        if ( pexit == NULL || pexit->u1.to_room == NULL || IS_SET(pexit->exit_info, EX_CLOSED)
        ||   ( IS_NPC(ch) && IS_SET(pexit->u1.to_room->room_flags, ROOM_NO_MOB) ) )
            continue;
        if ( number_range( 0, n ) == 0 )
            pick = door;
        n++;
    }
    return pick >= 0 ? pick : number_door( );
}

static bool smoke_refuses( CHAR_DATA *ch )
{
    if ( prank_place_refuses( ch ) )
        return true;
    if ( smoke_fills( ch->in_room ) )
    {
        send_to_char( "Smoke already fills the room.\n\r", ch );
        return true;
    }
    return false;
}

void spell_smoke_cloud( int sn, int level, CHAR_DATA *ch, void *vo )
{
    CHAR_DATA *rch;
    int i, slot = -1;

    UNUSED_PARAM(sn);
    UNUSED_PARAM(vo);
    if ( ch->in_room == NULL || smoke_refuses( ch ) )
        return;
    for ( i = 0; i < SMOKE_ROOMS_MAX && slot < 0; i++ )
        if ( smoke[i].room == NULL || smoke[i].rounds <= 0 )
            slot = i;
    if ( slot < 0 )
    {
        send_to_char( "The smoke will not gather just now.\n\r", ch );
        return;
    }
    /* A hostile act: the caster's escape grace and Vanish end, whether
       it was CAST or a smoke pellet (abilities_hero.c). */
    escape_grace_break( ch );
    smoke[slot].room    = ch->in_room;
    smoke[slot].rounds  = smoke_rounds( );
    smoke[slot].penalty = URANGE( 2, 2 + level / 10, 8 );
    toc_strlcpy( smoke[slot].caster, IS_NPC(ch) ? "" : ch->name, sizeof(smoke[slot].caster) );
    send_to_char( "You hurl down a pinch of powder, and thick grey smoke billows out to fill the room!\n\r", ch );
    act( "$n hurls something at the floor, and thick grey smoke billows out to fill the room!",
         ch, NULL, NULL, TO_ROOM );
    for ( rch = ch->in_room->people; rch != NULL; rch = rch->next_in_room )
        smoke_touch( rch, slot );
}


/* ------------------------------------------------------------------ */
/* Moving and the refusals before CAST spends anything                 */
/* ------------------------------------------------------------------ */

/* char_from_room, every way out of a room. */
void trick_left_room( CHAR_DATA *ch )
{
    disguise_drop( ch );
    if ( is_affected( ch, gsn_smoke_cloud ) )
        affect_strip( ch, gsn_smoke_cloud );
}

/* char_to_room: walking into the smoke. */
void trick_entered_room( CHAR_DATA *ch )
{
    if ( ch->in_room != NULL )
        smoke_touch( ch, smoke_slot( ch->in_room ) );
}

/* do_cast's refusals before the mana (ability_spell_refuses). */
bool trick_spell_refuses( CHAR_DATA *ch, int sn )
{
    char text[MAX_INPUT_LENGTH];

    if ( sn == gsn_ventriloquate )
    {
        toc_strlcpy( text, target_name != NULL ? target_name : "", sizeof(text) );
        return ventriloquate_speaker( ch, text, NULL, true ) == NULL;
    }
    if ( sn == gsn_lure )
    {
        int door = lure_direction( ch, target_name, true );

        return door < 0 || lure_pick( ch, door ) == NULL;
    }
    if ( sn == gsn_disguise && disguise_name( ch ) != NULL )
    {
        send_to_char( "You are disguised already.\n\r", ch );
        return true;
    }
    if ( sn == gsn_smoke_cloud )
        return smoke_refuses( ch );
    return false;
}


/* ------------------------------------------------------------------ */
/* Pranks                                                              */
/* ------------------------------------------------------------------ */

/* A sneeze a round while the powder works (round_effects_pulse). */
void trick_each_round( CHAR_DATA *ch, const AFFECT_DATA *paf )
{
    if ( paf == NULL || paf->type != gsn_sneezing || ch->in_room == NULL )
        return;
    send_to_char( "AH-CHOO!  You sneeze loudly.\n\r", ch );
    act( "$n sneezes loudly: AH-CHOO!", ch, NULL, NULL, TO_ROOM );
}

/* THROW <powder> <someone>: sneezing powder. */
void do_throw( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    AFFECT_DATA af;

    argument = one_argument( argument, arg1 );
    one_argument( argument, arg2 );
    if ( arg1[0] == '\0' )
    {
        send_to_char( "Throw what at whom?  THROW <powder> <someone>\n\r", ch );
        return;
    }
    if ( ( obj = get_obj_carry( ch, arg1 ) ) == NULL )
    {
        send_to_char( "You do not have that.\n\r", ch );
        return;
    }
    if ( obj->pIndexData == NULL || obj->pIndexData->vnum != OBJ_VNUM_SNEEZE_POWDER )
    {
        send_to_char( "Only sneezing powder is for throwing.\n\r", ch );
        return;
    }
    if ( arg2[0] == '\0' )
    {
        send_to_char( "Throw it at whom?\n\r", ch );
        return;
    }
    if ( ( victim = get_char_room( ch, arg2 ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }
    if ( prank_place_refuses( ch ) || prank_target_refuses( ch, victim )
    ||   cooldown_refuses( ch, gsn_prank ) )
        return;

    WAIT_STATE( ch, PULSE_VIOLENCE );
    if ( !IS_NPC(ch) )
        cooldown_start( ch, gsn_prank, ability_cooldown_seconds( gsn_prank ) );
    act( "You toss a pinch of sneezing powder in $N's face.", ch, NULL, victim, TO_CHAR );
    act( "$n tosses a pinch of powder in your face, and your nose starts to tickle...", ch, NULL, victim, TO_VICT );
    act( "$n tosses a pinch of powder in $N's face.", ch, NULL, victim, TO_NOTVICT );
    extract_obj( obj );
    if ( !is_affected( victim, gsn_sneezing ) )
    {
        af.type       = gsn_sneezing;
        af.level      = 0;
        af.duration   = 0;
        af.location   = APPLY_NONE;
        af.modifier   = 0;
        af.bitvector  = 0;
        af.bitvector2 = 0;
        affect_to_char_rounds( victim, &af, SNEEZE_ROUNDS );
    }
}

/* HANDSHAKE <someone>: a handshake, and with a joy buzzer worn on the
   hands, a harmless jolt. */
void do_handshake( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    OBJ_DATA *buzzer;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "Shake hands with whom?\n\r", ch );
        return;
    }
    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }
    if ( victim == ch )
    {
        send_to_char( "You shake your own hand.  Pleased to meet you.\n\r", ch );
        return;
    }
    if ( victim->position < POS_RESTING )
    {
        act( "$N is in no state to shake hands.", ch, NULL, victim, TO_CHAR );
        return;
    }
    buzzer = get_eq_char( ch, WEAR_HANDS );
    if ( buzzer == NULL || buzzer->pIndexData == NULL
    ||   buzzer->pIndexData->vnum != OBJ_VNUM_JOY_BUZZER )
    {
        act( "You shake $N's hand.", ch, NULL, victim, TO_CHAR );
        act( "$n shakes your hand.", ch, NULL, victim, TO_VICT );
        act( "$n shakes $N's hand.", ch, NULL, victim, TO_NOTVICT );
        return;
    }
    if ( prank_place_refuses( ch ) || prank_target_refuses( ch, victim )
    ||   cooldown_refuses( ch, gsn_prank ) )
        return;

    WAIT_STATE( ch, PULSE_VIOLENCE );
    if ( !IS_NPC(ch) )
        cooldown_start( ch, gsn_prank, ability_cooldown_seconds( gsn_prank ) );
    act( "You shake $N's hand -- BZZZT!  Your joy buzzer gives $M a harmless jolt.", ch, NULL, victim, TO_CHAR );
    act( "$n shakes your hand -- BZZZT!  A joy buzzer jolts you, and your hair stands on end!",
         ch, NULL, victim, TO_VICT );
    act( "$n shakes $N's hand -- BZZZT!  $N jumps as a joy buzzer jolts $M.", ch, NULL, victim, TO_NOTVICT );
}

/* SIT or REST from standing (act_move.c): a whoopee cushion on the floor
   goes off under the next player, and is spent. Never under staff, in
   Hyrule or in a jail. */
void whoopee_sat( CHAR_DATA *ch )
{
    OBJ_DATA *obj;

    if ( IS_NPC(ch) || ch->in_room == NULL || staff_body( ch ) || is_jailed( ch )
    ||   IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) || ch->in_room->vnum == ROOM_VNUM_JAIL )
        return;
    for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_WHOOPEE )
            break;
    if ( obj == NULL )
        return;
    send_to_char( "PFFFRRRBBBT!  You sat right down on a whoopee cushion.  How embarrassing!\n\r", ch );
    act( "$n sits down on a whoopee cushion: PFFFRRRBBBT!  What a rude noise!", ch, NULL, NULL, TO_ROOM );
    act( "$p is flat and spent.", ch, obj, NULL, TO_CHAR );
    act( "$p is flat and spent.", ch, obj, NULL, TO_ROOM );
    extract_obj( obj );
}
