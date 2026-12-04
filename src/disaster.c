/***************************************************************************
 * disaster.c -- area disasters and the Great Black Dragon.
 *
 * Owner, 2026-10-23: fix the disasters, rework them, and make the black
 * dragon something to meet. A disaster strikes an area somebody is in, at
 * random or from staff with DISASTER, and runs like this:
 *
 * - It is announced first. The cycle that strikes only warns the area --
 *   the ground trembles, the wind rises -- and the first blow lands on the
 *   next cycle, six or seven seconds later. Until then nothing hurt anyone
 *   who had a chance to see it coming.
 * - Each later cycle it ends half the time, or strikes again. A brush fire,
 *   a tidal wave and the dragon strike once.
 * - It never kills. A blow leaves at least one hit point, and an
 *   earthquake knocks a character off their feet for a moment instead of
 *   stunning them until the next tick.
 * - Shelter: staff, characters below DISASTER_MIN_LEVEL, and anybody in a
 *   safe room, the Temple, the altar or an arena are spared. So are Mud
 *   School and Limbo, which are never struck.
 *
 * The dragon: a vast shadow circles the area, and on the next cycle the
 * Great Black Dragon snatches one character standing outdoors, carries
 * them to another room of the same area and lands beside them, scaled to
 * their level. It is not aggressive. KILL it for its hoard, or walk away;
 * it takes off after DRAGON_WAIT seconds, or soon after its prey leaves.
 *
 * Test worlds turn the random strikes off (TOC_NO_DISASTERS, set by
 * tests/live_mud.py); DISASTER still works there.
 *
 * The giant turkey (owner, 2026-11-24: "change the dragon disaster to a
 * giant turkey for thanksgiving and make it more common ... i'd like the
 * players we have to see it", "only picking up level 40+", "without doing
 * it multiple times per player ruining their play"). In Pilgrim's Bounty
 * (holiday.c, "pilgrim") the dragon is the turkey, and it does not wait
 * on the one-in-a-hundred disaster roll: every mortal of level 40 or more
 * who has been playing TURKEY_GRACE seconds is visited once that holiday
 * -- a one in TURKEY_ODDS chance each cycle, about a quarter of an hour on
 * average -- and never again that year (pcdata->turkey_year, saved). One
 * turkey at a time, TURKEY_GAP seconds apart. It will take you from
 * indoors too (it does not knock), but not from shelter, a fight, a jail,
 * a place you cannot recall from, or while you are AFK or have not typed
 * a new command for TURKEY_IDLE seconds (owner, 2026-11-28: it carried off a
 * player who had stepped away, and their visit was spent unseen). If it
 * takes off unfought before its prey has typed a thing, the visit is
 * given back (turkey_refund_unseen). It is the dragon
 * in every other way -- scaled to you, waiting to be fought, leaving if
 * you walk off -- with two times a mobile's hit points instead of three,
 * a sense of humour in the fight (spec_giant_turkey), and a feast for a
 * hoard: coin, a plate of roast turkey, and a piece of the turkey's own
 * gear made for your level (turkey_gear) -- found nowhere else.
 * TOC_TURKEY=on runs its visits in a test world; TOC_TURKEY_ODDS,
 * TOC_TURKEY_GRACE, TOC_TURKEY_GAP and TOC_TURKEY_GAGS (percent a pulse)
 * set the numbers.
 ***************************************************************************/

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "interp.h"

extern AREA_DATA *area_first;

#define DISASTER_CHANCE      2       /* in 10,000, per occupied area per cycle */
#define DISASTER_MIN_LEVEL   10      /* below this, the gods shelter you */
#define MOB_VNUM_BLACK_DRAGON 4474
#define DRAGON_WAIT          180     /* seconds it waits to be fought */
#define DRAGON_PREY_GONE     15      /* seconds after its prey leaves */
#define DRAGON_HOARD_KILLS   40      /* its coin, in kills of the prey's level */
#define DRAGON_RARE_CHANCE   10      /* a black market rarity besides */
#define MOB_VNUM_GIANT_TURKEY 29850  /* holidays.are */
#define OBJ_VNUM_TURKEY_DRUMSTICK 29851
#define OBJ_VNUM_TURKEY_GRAVY_HELM 29852
#define OBJ_VNUM_TURKEY_FEATHERS 29853
#define OBJ_VNUM_TURKEY_WISHBONE 29854
#define OBJ_VNUM_TURKEY_WATTLE 29855
#define TURKEY_MIN_LEVEL     40      /* the turkey carries off nobody below this */
#define TURKEY_GRACE         600     /* seconds a player is on before it comes */
#define TURKEY_ODDS          150     /* one in this, each cycle, each waiting player */
#define TURKEY_GAP           90      /* seconds between one turkey and the next */
#define TURKEY_SECOND_PIECE  25      /* percent: a second piece of its gear */
#define TURKEY_IDLE          180     /* seconds since a typed command: idlers are passed over */
#define TURKEY_REACT         2       /* seconds after the snatch before a command answers it */

const char *const disaster_name[DISASTER_COUNT] =
{
    "none", "a flood", "a lightning storm", "an earthquake", "a tornado",
    "a sand storm", "a brush fire", "a tidal wave", "the black dragon"
};

/* The words staff type: DISASTER <word>. */
static const char *const disaster_word[DISASTER_COUNT] =
{
    "none", "flood", "lightning", "earthquake", "tornado",
    "sandstorm", "fire", "tidal", "dragon"
};

/* What the area hears on the cycle a disaster strikes, a cycle before it
   hurts anybody. */
static const char *const disaster_warning[DISASTER_COUNT] =
{
    "",
    "Far off, you hear a low roar of rushing water, growing louder.",
    "The sky darkens, and thunder rolls closer with every breath.",
    "The ground begins to tremble beneath your feet.",
    "The wind rises to a howl, and the sky turns a sickly green.",
    "A wall of darkness rises on the horizon, racing toward you.",
    "You smell smoke on the wind, and the air turns hot and dry.",
    "The water draws back from the shore, strangely, all at once.",
    ( "A vast shadow sweeps across the ground. Something enormous is "
      "circling overhead." )
};

/* And when it is over. */
static const char *const disaster_ending[DISASTER_COUNT] =
{
    "",
    "The flood waters drain away.",
    "The storm rumbles off into the distance.",
    "The tremors fade, and the ground is still again.",
    "The wind dies away, and the sky clears.",
    "The sand settles, and the air clears.",
    "The fire burns itself out.",
    "The sea settles back to its old shore.",
    "The shadow passes on."
};

static CHAR_DATA *dragon = NULL;        /* the one dragon in the world */
static CHAR_DATA *dragon_prey = NULL;   /* who it carried off */
static time_t dragon_leaves = 0;        /* when it takes off unfought */
static int dragon_prey_level = 0;       /* sizes the hoard, even if they quit */
/* For the dragon achievements: whether its prey ever struck it, the prey's
   death count when taken (a death since means it did not get away), and
   whether staff set it on somebody -- a demonstration earns nothing. */
static bool dragon_prey_struck = false;
static long dragon_prey_deaths = 0;
static bool dragon_by_staff = false;
/* Whether the one about is the giant turkey, and its pop-up timer. */
static bool dragon_is_turkey = false;
static bool turkey_timer_popped = false;
static time_t turkey_next = 0;          /* no turkey before this */
/* When it took its prey, and the prey's turkey_year before: a visit that
   goes unseen is given back (turkey_refund_unseen). */
/* The prey's play count when it was carried off (afk_activity): a new
   command since, or a step their own command took, moves it -- the same
   play that keeps them from auto-AFK (review, 2026-11-30). Compared rather
   than the clock, because a command typed in the same second, just
   before the snatch, read as one typed after it (CI, 2026-11-29). */
static unsigned long dragon_prey_line = 0;
/* When it took them. Play only in the first TURKEY_REACT seconds after is
   no answer: it was typed before the player could have read that a turkey
   had them, and reached the game behind the snatch (CI, 2026-11-30: a say
   sent as the turkey struck was read in the next pulse and spent the
   visit of somebody who then typed nothing). */
static time_t dragon_snatched_at = 0;
static int turkey_year_before = 0;

/* Pilgrim's Bounty, when the dragon is the giant turkey. */
static bool turkey_season( void )
{
    const char *key = holiday_key( );

    return key != NULL && !str_cmp( key, "pilgrim" );
}

/* A number from the environment, for the tests, or the default. */
static int turkey_number( const char *env, int fallback )
{
    const char *value = getenv( env );
    long n;

    if ( value == NULL || value[0] == '\0' )
        return fallback;
    n = strtol( value, NULL, 10 );
    return n >= 0 && n < 100000 ? (int) n : fallback;
}


/* The disaster type a word names, or 0. */
static int disaster_lookup( const char *word )
{
    int type;

    if ( word == NULL || word[0] == '\0' )
        return 0;
    for ( type = 1; type < DISASTER_COUNT; type++ )
        if ( !str_prefix( word, disaster_word[type] ) )
            return type;
    return 0;
}

static bool disaster_reaches( int type, int sector, bool flying );

/* Set while the creator's DISASTER <kind> <player> strikes: no saving
   throw and no dodge, so the blow lands (disaster_strike_sure). */
static bool strike_sure = false;

/* A victim's saving throw against a disaster, unless the strike is sure. */
static bool disaster_saves( CHAR_DATA *vch )
{
    /* Luck is an extra chance to come through (luck.c), and is told when
       it was the luck that did it. */
    if ( strike_sure )
        return false;
    if ( saves_spell( vch->level, vch ) )
        return true;
    if ( number_percent() <= CLOVER_DISASTER_STEP * clover_luck( vch ) )
    {
        luck_tell( vch, "the worst of it passes you by." );
        return true;
    }
    return false;
}

/* Out of the flood's path on luck alone (luck.c), and told so. */
static bool flood_lucky_dodge( CHAR_DATA *vch )
{
    if ( number_percent() > CLOVER_DISASTER_STEP * clover_luck( vch ) )
        return false;
    luck_tell( vch, "you find your feet just in time." );
    return true;
}

/* A kind by its word (or a prefix of it), 0 for none: for FATE. */
int disaster_kind_lookup( const char *word )
{
    return disaster_lookup( word );
}

/* The word DISASTER takes for a kind ("flood", "dragon"). */
const char *disaster_kind_word( int type )
{
    return type > 0 && type < DISASTER_COUNT ? disaster_word[type] : "?";
}

/* Whether an area is never struck: Mud School and Limbo. */
static bool disaster_spares_area( const AREA_DATA *area )
{
    ROOM_INDEX_DATA *school = get_room_index( ROOM_VNUM_SCHOOL );
    ROOM_INDEX_DATA *limbo = get_room_index( ROOM_VNUM_LIMBO );

    return ( school != NULL && school->area == area )
        || ( limbo != NULL && limbo->area == area );
}

/* Whether a room shelters whoever is in it. */
static bool disaster_room_shelters( const ROOM_INDEX_DATA *room )
{
    return room == NULL
        || IS_SET(room->room_flags, ROOM_SAFE)
        || IS_SET(room->room_flags, ROOM_ARENA)
        || room->vnum == ROOM_VNUM_TEMPLE
        || room->vnum == ROOM_VNUM_ALTAR;
}

/* Whether a disaster passes this character by. */
static bool disaster_spares( CHAR_DATA *vch )
{
    return IS_NPC(vch)
        || IS_IMMORTAL(vch)
        || vch->level < DISASTER_MIN_LEVEL
        || vch->in_room == NULL
        || disaster_room_shelters( vch->in_room );
}

/* A disaster's blow: never the last hit point. Hit points come off
   directly rather than through damage(), which would make the character
   their own attacker -- feeding the dark's drain and a vampiric weapon
   from their own wounds. */
static void disaster_harm( CHAR_DATA *vch, int dam )
{
    dam = UMIN( dam, vch->hit - 1 );
    if ( dam <= 0 )
        return;
    vch->hit -= dam;
    update_pos( vch );
}

/* Knocked off your feet: a moment's lag, not a stun to the next tick. */
static void disaster_knock_down( CHAR_DATA *vch )
{
    if ( !IS_NPC(vch) && vch->pcdata->mounted )
        return;
    if ( vch->position == POS_STANDING )
        vch->position = POS_SITTING;
    WAIT_STATE( vch, PULSE_VIOLENCE );
}

/* Carried along by water: up to `moves' rooms through open exits that
   lead nowhere deadly, each a real move, so guards and private rooms
   still refuse, and a blow in each. Stops if anything takes them away. */
static void disaster_sweep( CHAR_DATA *vch, int moves, int dam_dice )
{
    for ( ; moves > 0; moves-- )
    {
        ROOM_INDEX_DATA *from = vch->in_room;
        EXIT_DATA *pexit;
        int doors[10];
        int count = 0;
        int door;

        if ( from == NULL )
            return;
        for ( door = 0; door < 10; door++ )
            if ( ( pexit = from->exit[door] ) != NULL
              && !IS_SET(pexit->exit_info, EX_CLOSED)
              && pexit->u1.to_room != NULL
              && !IS_SET(pexit->u1.to_room->room_flags, ROOM_DT)
              && !disaster_room_shelters( pexit->u1.to_room ) )
                doors[count++] = door;
        if ( count == 0 )
            return;
        door = doors[number_range( 0, count - 1 )];
        send_to_char( "You struggle in vain as the water carries you along.\n\r", vch );
        move_char( vch, door, false );
        if ( vch->in_room == from || vch->in_room == NULL
          || vch->position <= POS_STUNNED )
            return;
        act( "$n arrives on a wave of water, spluttering.", vch, NULL, NULL, TO_ROOM );
        disaster_harm( vch, dice( dam_dice, 4 ) );
    }
}

/* One strike of an area's disaster on one character. */
static void disaster_strike_char( CHAR_DATA *vch, int type )
{
    int sector = vch->in_room->sector_type;
    int dam = 0;

    switch ( type )
    {
    case DISASTER_FLOOD:
        send_to_char( "You hear a rushing sound...\n\r", vch );
        if ( sector == SECT_INSIDE )
        {
            send_to_char( "and the building you're in trembles as a wall of water strikes it.\n\r", vch );
            return;
        }
        if ( IS_AFFECTED(vch, AFF_FLYING)
          || ( sector != SECT_UNDERGROUND && !strike_sure
            && ( dice( 3, 8 ) <= get_curr_stat( vch, STAT_DEX ) - 5
              || flood_lucky_dodge( vch ) ) ) )
        {
            send_to_char( "and you get yourself out of the water's path just in time!\n\r", vch );
            return;
        }
        send_to_char( sector == SECT_UNDERGROUND
                      ? "and a wall of water slams you against the tunnel walls!\n\r"
                      : "followed by a wall of water that sweeps you off your feet!\n\r", vch );
        act( "$n is carried off by the flood waters.", vch, NULL, NULL, TO_ROOM );
        disaster_sweep( vch, dice( 1, 3 ), 4 );
        return;

    case DISASTER_LIGHTNING:
        if ( sector == SECT_INSIDE || sector == SECT_UNDERGROUND
          || sector == SECT_UNDER_WATER )
        {
            send_to_char( "Thunder shakes the walls around you. Good thing you're under cover.\n\r", vch );
            return;
        }
        send_to_char( "Lightning splits the sky all around you...\n\r", vch );
        if ( disaster_saves( vch ) )
        {
            send_to_char( "<<BOOM>> That one struck close. Too close.\n\r", vch );
            return;
        }
        send_to_char( "and a bolt strikes you square! <<BOOM>>\n\r", vch );
        act( "A bolt of lightning strikes $n!", vch, NULL, NULL, TO_ROOM );
        disaster_harm( vch, dice( 4, 10 ) );
        return;

    case DISASTER_EARTHQUAKE:
        if ( sector == SECT_WATER_SWIM || sector == SECT_WATER_NOSWIM
          || sector == SECT_AIR || sector == SECT_UNDER_WATER )
            return;
        send_to_char( "The earth heaves under your feet...\n\r", vch );
        if ( disaster_saves( vch ) )
        {
            send_to_char( "but you keep your footing.\n\r", vch );
            return;
        }
        switch ( sector )
        {
        case SECT_INSIDE:
            send_to_char( "and the ceiling comes down on you!\n\r", vch );
            dam = dice( 2, 10 );
            break;
        case SECT_CITY:
            send_to_char( "and the buildings rain debris on you as they break apart!\n\r", vch );
            dam = dice( 1, 20 );
            break;
        case SECT_FOREST:
            send_to_char( "and the trees around you sway... TIMBER!\n\r", vch );
            dam = dice( 1, 20 );
            break;
        case SECT_HILLS:
            send_to_char( "and rocks break loose and bounce off your head!\n\r", vch );
            dam = dice( 1, 20 );
            break;
        case SECT_MOUNTAIN:
            send_to_char( "and boulders avalanche down on top of you!\n\r", vch );
            dam = dice( 2, 20 );
            break;
        case SECT_UNDERGROUND:
            send_to_char( "and the tunnel begins to collapse all around you!\n\r", vch );
            dam = dice( 2, 20 );
            break;
        default:
            send_to_char( "and fissures open all around you as you are thrown down!\n\r", vch );
            break;
        }
        act( "$n is thrown to the ground!", vch, NULL, NULL, TO_ROOM );
        disaster_harm( vch, dam );
        disaster_knock_down( vch );
        return;

    case DISASTER_TORNADO:
        if ( sector == SECT_UNDERGROUND )
            return;
        send_to_char( sector == SECT_INSIDE
                      ? "The wind tears the roof off the building!\n\r"
                      : "A dark funnel touches down beside you!\n\r", vch );
        if ( disaster_saves( vch ) )
        {
            send_to_char( "You grab hold of something and hang on until it passes. Phew!\n\r", vch );
            return;
        }
        {
            ROOM_INDEX_DATA *to = random_travel_room( vch, false );

            if ( to == NULL || to == vch->in_room )
                return;
            send_to_char( "OH NO! You've been sucked into the tornado!\n\r", vch );
            act( "$n is sucked into the tornado!", vch, NULL, NULL, TO_ROOM );
            if ( !IS_NPC(vch) && vch->pcdata->mounted )
                do_dismount( vch, "" );
            char_from_room( vch );
            char_to_room( vch, to );
            send_to_char( "\n\r<<<SPLAT>>>\n\rOh, ouch, that hurt!\n\r", vch );
            act( "$n drops out of the sky and lands with a <<<SPLAT>>>.", vch, NULL, NULL, TO_ROOM );
            disaster_harm( vch, vch->hit / 2 );
            do_look( vch, "auto" );
        }
        return;

    case DISASTER_SANDSTORM:
        if ( sector != SECT_DESERT )
            return;
        send_to_char( "The wall of sand reaches you...\n\r", vch );
        if ( disaster_saves( vch ) )
        {
            send_to_char( "but you find shelter and wait out the sand storm.\n\r", vch );
            return;
        }
        send_to_char( "and you are choking on sand", vch );
        /* The blindness used to land only on somebody already blind. */
        if ( !IS_AFFECTED(vch, AFF_BLIND) )
        {
            AFFECT_DATA af;

            af.type      = (sh_int)skill_lookup( "blindness" );
            af.level     = vch->level;
            af.location  = APPLY_HITROLL;
            af.modifier  = -4;
            af.duration  = (sh_int)dice( 1, 3 );
            af.bitvector = AFF_BLIND;
            af.bitvector2 = 0;
            affect_to_char( vch, &af );
            send_to_char( " and blinded!\n\r", vch );
            act( "$n appears to be blinded.", vch, NULL, NULL, TO_ROOM );
        }
        else
            send_to_char( "!\n\r", vch );
        disaster_harm( vch, dice( 2, 10 ) );
        return;

    case DISASTER_FIRE:
        if ( sector != SECT_FIELD && sector != SECT_FOREST && sector != SECT_HILLS )
            return;
        send_to_char( "A wall of fire comes racing toward you!\n\r", vch );
        if ( disaster_saves( vch ) )
        {
            send_to_char( "Good thing you're quick on your feet!\n\r", vch );
            return;
        }
        send_to_char( "Oh no! You're surrounded by fire!\n\r", vch );
        disaster_harm( vch, dice( 6, 6 ) );
        return;

    case DISASTER_TIDAL:
        if ( sector != SECT_WATER_SWIM && sector != SECT_WATER_NOSWIM )
            return;
        send_to_char( "A huge wall of water thunders down on you!\n\r", vch );
        act( "A huge wave crashes over $n!", vch, NULL, NULL, TO_ROOM );
        disaster_harm( vch, vch->hit / 3 );
        disaster_sweep( vch, 1, 2 );
        return;
    }
}


/* ------------------------------------------------------------------ */
/* The Great Black Dragon                                              */
/* ------------------------------------------------------------------ */

bool is_disaster_dragon( const CHAR_DATA *ch )
{
    return ch != NULL && ch == dragon;
}

/* From damage(): any blow, landed or missed, the prey aims at the dragon
   that took it (or that the prey's pet aims). */
void disaster_dragon_struck( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( ch == NULL || victim == NULL || victim != dragon || dragon_prey == NULL )
        return;
    if ( IS_NPC(ch) && ch->master != NULL )
        ch = ch->master;
    if ( ch == dragon_prey )
        dragon_prey_struck = true;
}

void disaster_dragon_forget( CHAR_DATA *ch )
{
    if ( ch == NULL )
        return;
    if ( ch == dragon )
    {
        dragon = NULL;
        dragon_prey = NULL;
    }
    else if ( ch == dragon_prey )
        dragon_prey = NULL;
}

/* How long the dragon waits to be fought; TOC_DRAGON_WAIT shortens it
   for the live tests. */
static int dragon_wait( void )
{
    const char *env = getenv( "TOC_DRAGON_WAIT" );
    int seconds = 0;

    if ( env == NULL || !parse_int( env, 1, INT_MAX, &seconds ) )
        seconds = 0;

    return seconds > 0 ? seconds : DRAGON_WAIT;
}

/* Whether the dragon may snatch this character: a mortal at least
   DISASTER_MIN_LEVEL, standing outdoors, not fighting, not riding,
   somewhere no flag keeps them. */
static bool dragon_can_snatch( CHAR_DATA *vch )
{
    ROOM_INDEX_DATA *room = vch->in_room;

    return !disaster_spares( vch )
        && vch->desc != NULL
        && vch->fighting == NULL
        && vch->position >= POS_RESTING
        && !IS_SET(room->room_flags, ROOM_INDOORS)
        && room->sector_type != SECT_INSIDE
        && room->sector_type != SECT_UNDERGROUND
        && room->sector_type != SECT_UNDER_WATER
        && !IS_SET(room->room_flags, ROOM_NO_RECALL)
        && !IS_SET(room->room_flags, ROOM_JAIL);
}

/* Whether the turkey may carry this character off: a mortal of level 40
   or more, out of a fight and awake enough, not sheltered, not AFK, at the
   keyboard (a new command, not an anti-idle repeat, in the last
   TURKEY_IDLE seconds: afk_playing_within), and
   somewhere they may be carried from. Indoors too: it does not knock. */
static bool turkey_can_snatch( CHAR_DATA *vch )
{
    ROOM_INDEX_DATA *room = vch->in_room;

    return !disaster_spares( vch )
        && vch->level >= TURKEY_MIN_LEVEL
        && vch->desc != NULL
        && vch->fighting == NULL
        && vch->position >= POS_RESTING
        && !IS_SET(vch->act, PLR_AFK)
        && afk_playing_within( vch, turkey_number( "TOC_TURKEY_IDLE", TURKEY_IDLE ) )
        && room->area != NULL && !disaster_spares_area( room->area )
        && !IS_SET(room->room_flags, ROOM_NO_RECALL)
        && !IS_SET(room->room_flags, ROOM_JAIL);
}

/* Where it lands with them: another outdoor room of the same area --
   whatever lives there suits the level they chose to be at -- empty of
   players, one a mobile may stand in, and one the character could have
   walked to without a guard or a gate turning them away. */
static ROOM_INDEX_DATA *dragon_landing( CHAR_DATA *vch, bool indoors )
{
    int attempts;

    for ( attempts = 0; attempts < 60; attempts++ )
    {
        ROOM_INDEX_DATA *room = random_scatter_room( vch->in_room->area );
        CHAR_DATA *rch;
        bool occupied = false;

        if ( room == NULL )
            return NULL;
        if ( room == vch->in_room
          || ( !indoors && IS_SET(room->room_flags, ROOM_INDOORS) )
          || IS_SET(room->room_flags, ROOM_NO_MOB)
          || IS_SET(room->room_flags, ROOM_SAFE)
          || IS_SET(room->room_flags, ROOM_PRIVATE)
          || IS_SET(room->room_flags, ROOM_SOLITARY)
          || IS_SET(room->room_flags, ROOM_DT)
          || IS_SET(room->room_flags, ROOM_NO_RECALL)
          || IS_SET(room->room_flags, ROOM_JAIL)
          || IS_SET(room->room_flags, ROOM_TELEPORT)
          || IS_SET(room->room_flags, ROOM_RIVER)
          || ( !indoors && room->sector_type == SECT_INSIDE )
          || room->sector_type == SECT_AIR
          || room->sector_type == SECT_WATER_NOSWIM
          || room->sector_type == SECT_UNDER_WATER
          || disaster_room_shelters( room )
          || !can_see_room( vch, room )
          || travel_spell_refuses( vch, room ) )
            continue;
        for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
            if ( !IS_NPC(rch) )
                occupied = true;
        if ( !occupied )
            return room;
    }
    return NULL;
}

/* Make the dragon a fight for this character: two levels above them,
   three times the hit points of a typical mobile of that level -- a long
   fight -- and that level's typical blow, the training dummy's curve
   (dummy.c). Its own skills -- bash, disarm, dodge, parry, a tail
   sweep, trip, and an extra attack -- make it hard. */
static void dragon_scale( CHAR_DATA *drake, int level )
{
    long blow;
    int i;

    level = URANGE( DISASTER_MIN_LEVEL, level + 2, MAX_LEVEL - 10 );
    drake->level = (sh_int)level;
    drake->max_hit = pool_scale( dummy_typical_hp( level ), 3, 1, POOL_MAX );
    drake->hit = drake->max_hit;
    drake->hitroll = (sh_int)( level / 3 + 2 );
    drake->damroll = (sh_int)( level / 5 + 1 );
    blow = (long)level * 2 + 6;
    drake->damage[0] = (sh_int)UMAX( 1, blow / 6 );
    drake->damage[1] = 6;
    drake->damage[2] = (sh_int)UMAX( 0, blow / 3 );
    for ( i = 0; i < 4; i++ )
        drake->armor[i] = (sh_int)( -level * 3 );
    drake->alignment = -1000;
}

/* The turkey in a fight: about one pulse in three, something it should
   not have done (owner, 2026-11-24: "have the turkey do some funny things
   during fight"). Two cost the one it fights a moment, one some
   movement; none hurts, and none ends the fight. */
static bool spec_giant_turkey( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    CHAR_DATA *victim;

    UNUSED_PARAM( ch );
    UNUSED_PARAM( cmd );
    UNUSED_PARAM( arg );
    if ( mob == NULL || mob->in_room == NULL || ( victim = mob->fighting ) == NULL
    ||   victim->in_room != mob->in_room || mob->position < POS_FIGHTING )
        return false;

    /* Once, when it is nearly done. */
    if ( !turkey_timer_popped && mob->hit < mob->max_hit / 4 )
    {
        turkey_timer_popped = true;
        act( "With a loud *PING*, the little pop-up timer in $n's breast pops out. "
             "$n looks down at it in absolute horror.", mob, NULL, NULL, TO_ROOM );
        return true;
    }
    if ( number_percent() > turkey_number( "TOC_TURKEY_GAGS", 35 ) )
        return false;

    switch ( number_range( 0, 9 ) )
    {
    case 0:
        act( "$n pelts you with a log of cranberry sauce. It still has the ridges from "
             "the can. You are sticky, and slower for it.", mob, NULL, victim, TO_VICT );
        act( "$n pelts $N with a log of cranberry sauce. It still has the ridges from "
             "the can.", mob, NULL, victim, TO_NOTVICT );
        victim->move -= UMIN( victim->move, victim->max_move / 20 );
        break;
    case 1:
        act( "$n flaps furiously and fills the air with feathers. You sneeze so hard you "
             "forget what you were doing.", mob, NULL, victim, TO_VICT );
        act( "$n flaps furiously and fills the air with feathers. $N sneezes violently.",
             mob, NULL, victim, TO_NOTVICT );
        WAIT_STATE( victim, PULSE_VIOLENCE );
        break;
    case 2:
        act( "$n keels over, sticks both feet in the air and plays dead. It opens one eye "
             "to check whether it worked. It did not. $n gets up, embarrassed.",
             mob, NULL, NULL, TO_ROOM );
        break;
    case 3:
        act( "$n lets out a mighty GOBBLE, calling for backup. Three chickens wander in, "
             "look at the situation, look at each other, and wander back out.",
             mob, NULL, NULL, TO_ROOM );
        break;
    case 4:
        act( "$n puts on a tiny pilgrim hat and a false moustache. 'I'm just a pilgrim,' "
             "it says. 'Gobble.' Nobody is fooled.", mob, NULL, NULL, TO_ROOM );
        break;
    case 5:
        act( "A gravy boat appears out of nowhere and $n kicks it over. The floor is very "
             "slippery now.", mob, NULL, NULL, TO_ROOM );
        if ( number_bits( 1 ) == 0 )
        {
            act( "You slip in the gravy and land on your backside!", mob, NULL, victim, TO_VICT );
            act( "$N slips in the gravy and lands on $S backside!", mob, NULL, victim, TO_NOTVICT );
            WAIT_STATE( victim, PULSE_VIOLENCE );
        }
        break;
    case 6:
        act( "$n points behind you and shouts 'LOOK! A HAM!' You look. There is no ham. "
             "There was never any ham.", mob, NULL, victim, TO_VICT );
        act( "$n points behind $N and shouts 'LOOK! A HAM!' $N looks. There is no ham.",
             mob, NULL, victim, TO_NOTVICT );
        break;
    case 7:
        act( "$n gobbles so loudly that birds fall out of trees three areas away.",
             mob, NULL, NULL, TO_ROOM );
        break;
    case 8:
        act( "$n produces a baster from somewhere and defiantly bastes itself. It smells "
             "delicious. This is a problem for it.", mob, NULL, NULL, TO_ROOM );
        break;
    default:
        act( "$n tries to flee, trips over its own wattle, and falls flat on its beak.",
             mob, NULL, NULL, TO_ROOM );
        break;
    }
    return true;
}

static void turkey_add_affect( OBJ_DATA *obj, int location, int modifier )
{
    AFFECT_DATA *paf;

    if ( modifier == 0 )
        return;
    paf = new_affect( );
    paf->type       = -1;
    paf->level      = obj->level;
    paf->duration   = -1;
    paf->location   = (sh_int) location;
    paf->modifier   = URANGE( -1000, modifier, 1000 );
    paf->bitvector  = 0;
    paf->bitvector2 = 0;
    paf->next       = obj->affected;
    obj->affected   = paf;
}

/* A piece of the turkey's own gear, made for this level: its level, its
   armour or its weapon dice, and what it adds, all grow with it (owner,
   2026-11-24: "make the gear scale also"). Into the turkey's purse until
   make_corpse empties it. */
static const char *turkey_gear( CHAR_DATA *drake, int vnum, int level )
{
    OBJ_INDEX_DATA *pObj;
    OBJ_DATA *obj;

    if ( ( pObj = get_obj_index( vnum ) ) == NULL )
        return NULL;
    level = URANGE( TURKEY_MIN_LEVEL, level, LEVEL_IMMORTAL - 1 );
    obj = create_object( pObj, level );
    obj->level = (sh_int) level;
    if ( obj->item_type == ITEM_WEAPON )
    {
        obj->value[1] = 2 + level / 8;          /* 7d8 at 40, 9d9 at 59 */
        obj->value[2] = 5 + level / 12;
    }
    else if ( obj->item_type == ITEM_ARMOR )
    {
        obj->value[0] = obj->value[1] = obj->value[2] = level / 5;
        obj->value[3] = level / 7;
    }
    switch ( vnum )
    {
    case OBJ_VNUM_TURKEY_DRUMSTICK:
        turkey_add_affect( obj, APPLY_HITROLL, level / 10 );
        turkey_add_affect( obj, APPLY_DAMROLL, level / 10 );
        break;
    case OBJ_VNUM_TURKEY_GRAVY_HELM:
        turkey_add_affect( obj, APPLY_HIT, level / 2 );
        turkey_add_affect( obj, APPLY_MANA, level / 2 );
        break;
    case OBJ_VNUM_TURKEY_FEATHERS:
        turkey_add_affect( obj, APPLY_DEX, 1 + level / 30 );
        turkey_add_affect( obj, APPLY_HIT, level / 3 );
        turkey_add_affect( obj, APPLY_SAVING_SPELL, -( level / 15 ) );
        break;
    case OBJ_VNUM_TURKEY_WISHBONE:
        turkey_add_affect( obj, APPLY_HITROLL, level / 15 );
        turkey_add_affect( obj, APPLY_DAMROLL, level / 15 );
        turkey_add_affect( obj, APPLY_HIT, level / 3 );
        break;
    default:                            /* the Golden Wattle */
        turkey_add_affect( obj, APPLY_DAMROLL, level / 12 );
        turkey_add_affect( obj, APPLY_MANA, level / 3 );
        turkey_add_affect( obj, APPLY_SAVING_SPELL, -( level / 12 ) );
        break;
    }
    obj_to_char( obj, drake );
    return obj->short_descr;
}

/* Snatch one character in the area, or the one staff named. */
static bool dragon_snatch( AREA_DATA *area, CHAR_DATA *named, CHAR_DATA *staff )
{
    bool turkey = turkey_season( );
    MOB_INDEX_DATA *pDragon = get_mob_index( turkey ? MOB_VNUM_GIANT_TURKEY
                                                    : MOB_VNUM_BLACK_DRAGON );
    bool (*can_snatch)( CHAR_DATA * ) = turkey ? turkey_can_snatch : dragon_can_snatch;
    CHAR_DATA *candidates[64];
    CHAR_DATA *vch;
    CHAR_DATA *prey = named;
    ROOM_INDEX_DATA *landing;
    ROOM_INDEX_DATA *from;
    char buf[MAX_STRING_LENGTH];
    int count = 0;
    LIST_ITERATOR iter;

    if ( dragon != NULL || pDragon == NULL )
    {
        if ( staff != NULL )
            send_to_char( dragon != NULL ? "The dragon (or the turkey) is already about.\n\r"
                          : turkey ? "There is no giant turkey mobile (29850).\n\r"
                                   : "There is no dragon mobile (4474).\n\r", staff );
        return false;
    }
    if ( prey == NULL )
    {
        FOR_EACH_CHARACTER( iter, vch )
            if ( count < 64 && vch->in_room != NULL && vch->in_room->area == area
              && can_snatch( vch ) )
                candidates[count++] = vch;
        if ( count == 0 )
            return false;
        prey = candidates[number_range( 0, count - 1 )];
    }
    else if ( !can_snatch( prey ) )
    {
        if ( staff != NULL )
            send_to_char( turkey
                ? "The turkey cannot reach them: they must be a mortal of level 40 or more, "
                  "out of a fight, not AFK, typing in the last few minutes, somewhere they "
                  "may be carried from.\n\r"
                : "The dragon cannot reach them: they must be a mortal of level 10 or "
                  "more, outdoors and out of a fight, somewhere they may be carried "
                  "from.\n\r", staff );
        return false;
    }
    if ( ( landing = dragon_landing( prey, turkey ) ) == NULL )
    {
        if ( staff != NULL )
            send_to_char( "There is nowhere in that area for it to land.\n\r", staff );
        return false;
    }

    from = prey->in_room;
    if ( turkey )
    {
        send_to_char( "\n\r{0BGOBBLE GOBBLE GOBBLE!{00 A turkey the size of a barn comes "
                      "thundering out of nowhere, wings windmilling, and scoops you up in its "
                      "enormous feet!\n\r", prey );
        act( "A turkey the size of a barn thunders in, wings windmilling, and scoops up $n. "
             "It tries to take off. It fails. It tries again. With a mighty GOBBLE it lurches "
             "into the air, $n dangling beneath it.", prey, NULL, NULL, TO_ROOM );
    }
    else
    {
        send_to_char( "\n\rWith a roar like a landslide, the Great Black Dragon swoops out of "
                      "the sky and snatches you up in its claws!\n\r", prey );
        act( "With a roar like a landslide, a huge black dragon swoops out of the sky "
             "and carries $n off in its claws!", prey, NULL, NULL, TO_ROOM );
    }
    if ( !IS_NPC(prey) && prey->pcdata->mounted )
        do_dismount( prey, "" );
    char_from_room( prey );
    char_to_room( prey, landing );
    if ( turkey )
        send_to_char( "The turkey flies about as well as you would expect a turkey to fly. "
                      "You skim the treetops, clip a chimney, are chased briefly by an "
                      "indignant goose, and come down in a tumbling heap of feathers.\n\r\n\r",
                      prey );
    else
        send_to_char( "The ground races past far below. Then the dragon drops you, and lands "
                      "beside you with a crash.\n\r\n\r", prey );
    do_look( prey, "auto" );

    dragon = create_mobile( pDragon );
    dragon->spec_fun = turkey ? spec_giant_turkey : NULL;
    REMOVE_BIT( dragon->act, ACT_AGGRESSIVE );
    SET_BIT( dragon->act, ACT_SENTINEL );
    dragon_scale( dragon, prey->level );
    if ( turkey )
    {
        /* Two times a mobile's hit points, not three: a funny fight, not a
           siege. */
        dragon->max_hit = pool_scale( dummy_typical_hp( dragon->level ), 2, 1, POOL_MAX );
        dragon->hit = dragon->max_hit;
        dragon->alignment = 0;
    }
    dragon_is_turkey = turkey;
    turkey_timer_popped = false;
    char_to_room( dragon, landing );
    dragon_prey = prey;
    dragon_prey_level = prey->level;
    dragon_leaves = current_time + dragon_wait();
    dragon_prey_struck = false;
    dragon_prey_deaths = prey->pcdata != NULL ? prey->pcdata->achievement_deaths : 0;
    dragon_prey_line = prey->pcdata != NULL ? prey->pcdata->afk_activity : 0;
    dragon_snatched_at = current_time;
    turkey_year_before = prey->pcdata != NULL ? prey->pcdata->turkey_year : 0;
    dragon_by_staff = staff != NULL || ( area != NULL && area->disaster_by_staff );
    if ( turkey )
    {
        act( "$n shakes out its feathers, fixes you with one beady eye, and mutters "
             "something that sounds a lot like 'not on the menu.'", dragon, NULL, prey, TO_VICT );
        act( "With an undignified crash-landing, $n arrives and drops $N in the dirt.",
             dragon, NULL, prey, TO_NOTVICT );
        send_to_char( "{0BIt has heard about Thanksgiving, and it has decided you are "
                      "responsible. KILL TURKEY for the feast it carries, or walk away -- it "
                      "will not wait long.{00\n\r", prey );
        /* Once a holiday (a staff demonstration does not use it up). */
        if ( staff == NULL && prey->pcdata != NULL )
        {
            int year, mon, day;

            holiday_date( &year, &mon, &day );
            prey->pcdata->turkey_year = year;
            /* On the disk now, not at the next autosave a minute or more
               away: a crash in between gave the restored character a
               second visit (review, 2026-11-24). save_char_obj writes a
               temp file, flushes it and renames it over the old one, so a
               save that fails leaves the old file as it was -- and the
               autosave tries again. */
            if ( !save_char_obj( prey ) )
            {
                snprintf( buf, sizeof(buf), "Giant turkey: %s's visit could not be saved yet; "
                          "the next save records it.", prey->name );
                log_string( buf );
            }
        }
    }
    else
    {
        act( "$n folds its wings and regards you, smoke curling from its nostrils.",
             dragon, NULL, prey, TO_VICT );
        snprintf( buf, sizeof(buf),
                  "{0BIt has not decided whether you are prey or a meal. KILL DRAGON to "
                  "fight it for its hoard, or walk away -- it will not wait long.{00\n\r" );
        send_to_char( buf, prey );
    }

    /* The log is published: it says who and from which area, never where
       the dragon is waiting. Staff online hear the room. */
    snprintf( buf, sizeof(buf), "%s: snatched %s (level %d) from %s; "
              "it is level %d.", turkey ? "Giant turkey" : "Black dragon",
              prey->name, prey->level,
              from->area != NULL && from->area->file_name != NULL
              ? from->area->file_name : "?", dragon->level );
    log_string( buf );
    snprintf( buf, sizeof(buf), "The %s carried %s from room %d to room %d.",
              turkey ? "giant turkey" : "black dragon", prey->name, from->vnum, landing->vnum );
    wizinfo_unpublished( buf, LEVEL_IMMORTAL );   /* where it waits: staff only */
    if ( staff != NULL )
        send_to_char( "Done.\n\r", staff );
    return true;
}

/* A turkey that takes off unfought, with the one it carried off still
   standing where it dropped them and no new command from them since (a
   client's anti-idle repeats do not count, nor one that reached the game
   in the first TURKEY_REACT seconds), was not seen: the visit is
   given back, so it may come again while they are at the keyboard (owner,
   2026-11-28). Walking off is an answer; so is any blow. */
static void turkey_refund_unseen( void )
{
    CHAR_DATA *prey = dragon_prey;
    char buf[MAX_STRING_LENGTH];

    if ( !dragon_is_turkey || dragon_by_staff || prey == NULL || prey->pcdata == NULL
    ||   dragon_prey_struck || prey->in_room != dragon->in_room
    ||   ( prey->pcdata->afk_activity != dragon_prey_line
        && prey->pcdata->played_at > dragon_snatched_at + TURKEY_REACT ) )
        return;
    prey->pcdata->turkey_year = turkey_year_before;
    send_to_char( "{0BWhile you were away, a giant turkey carried you off, waited, and "
                  "left in a huff. It may be back.{00\n\r", prey );
    snprintf( buf, sizeof(buf), "Giant turkey: %s never typed a thing while it waited; "
              "their visit is given back.", prey->name );
    log_string( buf );
    if ( !save_char_obj( prey ) )
    {
        snprintf( buf, sizeof(buf), "Giant turkey: %s's returned visit could not be saved yet; "
                  "the next save records it.", prey->name );
        log_string( buf );
    }
}

/* The dragon's own clock, each disaster cycle: it waits to be fought,
   and takes off once nobody does. */
static void dragon_update( void )
{
    char buf[MAX_STRING_LENGTH];

    if ( dragon == NULL || dragon->in_room == NULL )
        return;
    if ( dragon->fighting != NULL )
    {
        dragon_leaves = UMAX( dragon_leaves, current_time + DRAGON_PREY_GONE );
        return;
    }
    if ( dragon_prey == NULL || dragon_prey->in_room != dragon->in_room )
        dragon_leaves = UMIN( dragon_leaves, current_time + DRAGON_PREY_GONE );
    if ( current_time < dragon_leaves )
        return;

    /* Discretion Is an Option: the prey walked away, alive, never having
       raised a hand to it. */
    if ( dragon_prey != NULL && !dragon_by_staff && !dragon_prey_struck && !dragon_is_turkey
      && dragon_prey->pcdata != NULL
      && dragon_prey->pcdata->achievement_deaths == dragon_prey_deaths
      && dragon_prey->in_room != dragon->in_room && dragon_prey->hit > 0 )
        achievement_record_event( dragon_prey, ACHIEVEMENT_EVENT_DRAGON_DISCRETION, true );

    if ( dragon_is_turkey )
        act( "$n runs in circles, flapping and gobbling in triumph, and eventually gets "
             "airborne. Mostly. A fence post is never the same again.", dragon, NULL, NULL, TO_ROOM );
    else
        act( "$n spreads its vast wings, laughs at you all, and takes to the sky.",
             dragon, NULL, NULL, TO_ROOM );
    snprintf( buf, sizeof(buf), "%s: took off unfought%s.",
              dragon_is_turkey ? "Giant turkey" : "Black dragon",
              dragon->hit < dragon->max_hit ? " (wounded)" : "" );
    log_string( buf );
    if ( dragon_is_turkey )
    {
        turkey_refund_unseen( );
        turkey_next = current_time + turkey_number( "TOC_TURKEY_GAP", TURKEY_GAP );
    }
    extract_char( dragon, true );       /* forgets it */
}

/* Its hoard, into its purse before make_corpse, as the goblin's goes. */
/* A piece of the hoard, carried in its purse until make_corpse empties it.
   Returns the short description for the log, or NULL. */
static const char *dragon_hoard_item( CHAR_DATA *drake, int vnum )
{
    OBJ_INDEX_DATA *pObj;
    OBJ_DATA *obj;

    if ( vnum <= 0 || ( pObj = get_obj_index( vnum ) ) == NULL )
        return NULL;
    obj = create_object( pObj, -UMAX( 1, pObj->level ) );
    obj_to_char( obj, drake );
    return obj->short_descr;
}

/* Its hoard goes into its purse before make_corpse, as the goblin's goes:
   coin worth DRAGON_HOARD_KILLS kills of the level of the one it carried
   off, a good piece of gear for that level -- the black market's pick of
   the best placed piece for a random slot, within five levels below it
   (owner, 2026-10-23) -- and now and then a rarity besides. */
void disaster_dragon_slain( CHAR_DATA *ch, CHAR_DATA *drake )
{
    CHAR_DATA *who = ch;
    char buf[MAX_STRING_LENGTH];
    char price[MAX_INPUT_LENGTH];
    const char *gear, *rare = NULL;
    long per_kill, hoard;
    int level = dragon_prey_level > 0 ? dragon_prey_level : drake->level - 2;
    /* A turkey staff called up (DISASTER DRAGON <player>) uses up nobody's
       visit, so it carries nothing worth having: it could be called again
       and again for its gear (review, 2026-11-24). Dinner only. */
    bool show = drake == dragon && dragon_is_turkey && dragon_by_staff;

    if ( who != NULL && IS_NPC(who) && who->master != NULL )
        who = who->master;
    if ( show )
    {
        drake->new_platinum = drake->new_gold = drake->new_silver = drake->new_copper = 0;
        dragon_hoard_item( drake, OBJ_VNUM_ROAST_TURKEY );
        act( "$n topples over with one last, mournful GOBBLE. It was only a show: it was "
             "carrying only dinner.", drake, NULL, NULL, TO_ROOM );
        snprintf( buf, sizeof(buf), "Giant turkey: slain by %s (a staff demonstration: no feast).",
                  who == NULL ? "nothing" : IS_NPC(who) ? who->short_descr : who->name );
        log_string( buf );
        turkey_next = current_time + turkey_number( "TOC_TURKEY_GAP", TURKEY_GAP );
        return;
    }
    per_kill = black_market_kill_value( level );
    hoard = per_kill > LONG_MAX / ( 2 * DRAGON_HOARD_KILLS )
          ? LONG_MAX / 2 : DRAGON_HOARD_KILLS * per_kill;
    hoard = hoard / 4 * 3 + number_range( 0, 100 ) * ( hoard / 200 );
    hoard = UMAX( 100L, hoard );
    gain_copper( drake, hoard );
    format_price( hoard, price, sizeof(price) );

    if ( drake == dragon && dragon_is_turkey )
    {
        /* The feast: its own gear, made for the level of the one it carried
           off, now and then a second piece, and dinner. */
        static const int pieces[] = { OBJ_VNUM_TURKEY_DRUMSTICK, OBJ_VNUM_TURKEY_GRAVY_HELM,
                                      OBJ_VNUM_TURKEY_FEATHERS, OBJ_VNUM_TURKEY_WISHBONE,
                                      OBJ_VNUM_TURKEY_WATTLE };
        int first = number_range( 0, 4 );

        gear = turkey_gear( drake, pieces[first], level );
        if ( number_percent() <= TURKEY_SECOND_PIECE + CLOVER_RARE_STEP * clover_luck( ch ) )
            rare = turkey_gear( drake, pieces[( first + number_range( 1, 4 ) ) % 5], level );
        dragon_hoard_item( drake, OBJ_VNUM_ROAST_TURKEY );
        act( "$n topples over with one last, mournful GOBBLE, and a feast's worth of loot "
             "spills out from under its feathers!", drake, NULL, NULL, TO_ROOM );
        turkey_next = current_time + turkey_number( "TOC_TURKEY_GAP", TURKEY_GAP );
    }
    else
    {
        gear = dragon_hoard_item( drake, black_market_gear_for_level( level ) );
        if ( gear == NULL
        ||   number_percent() <= DRAGON_RARE_CHANCE + CLOVER_RARE_STEP * clover_luck( ch ) )
            rare = dragon_hoard_item( drake, black_market_rarity() );
        act( "$n crashes to the ground, and the hoard it carried spills across the earth!",
             drake, NULL, NULL, TO_ROOM );
    }
    snprintf( buf, sizeof(buf), "%s: slain by %s, dropping %s, %s%s%s.",
              drake == dragon && dragon_is_turkey ? "Giant turkey" : "Black dragon",
              who == NULL ? "nothing" : IS_NPC(who) ? who->short_descr : who->name,
              price, gear != NULL ? gear : "no gear",
              rare != NULL ? " and " : "", rare != NULL ? rare : "" );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );

    /* Dragon Trouble for everyone in at the kill; You Picked the Wrong
       Passenger for the one it carried off, if they struck it and are
       there for its end. A staff demonstration earns nothing. */
    if ( drake == dragon && !dragon_by_staff && !dragon_is_turkey && who != NULL
      && drake->in_room != NULL )
    {
        achievement_party_count( who, drake->in_room, ACH_CTR_DRAGON_KILLS );
        if ( dragon_prey != NULL && dragon_prey_struck
          && dragon_prey->in_room == drake->in_room && !is_staff( dragon_prey )
          && ( dragon_prey == who || is_same_group( dragon_prey, who ) ) )
            achievement_record_event( dragon_prey, ACHIEVEMENT_EVENT_DRAGON_PASSENGER, true );
    }
}


/* ------------------------------------------------------------------ */
/* Disasters                                                           */
/* ------------------------------------------------------------------ */

/* Tell everyone in an area, sheltered or not. */
static void disaster_tell_area( AREA_DATA *area, const char *text )
{
    CHAR_DATA *vch;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, vch )
        if ( !IS_NPC(vch) && vch->in_room != NULL && vch->in_room->area == area )
        {
            send_to_char( text, vch );
            send_to_char( "\n\r", vch );
        }
}

/* Start a disaster in an area: warn it, and strike on the next cycle. */
static void disaster_begin( AREA_DATA *area, int type )
{
    char buf[MAX_STRING_LENGTH];

    area->disaster_type = (sh_int)type;
    area->disaster_warned = false;
    area->disaster_by_staff = false;
    disaster_tell_area( area, disaster_warning[type] );
    snprintf( buf, sizeof(buf), "%s has been struck by %s.",
              area_shown_name( area->name ), disaster_name[type] );
    wizinfo( buf, LEVEL_IMMORTAL );
    snprintf( buf, sizeof(buf), "Disaster: %s in %s.", disaster_name[type],
              area->file_name != NULL ? area->file_name : "?" );
    log_string( buf );
}

static void disaster_end( AREA_DATA *area, bool quietly )
{
    char buf[MAX_STRING_LENGTH];
    int type = area->disaster_type;

    bool by_staff = area->disaster_by_staff;
    DESCRIPTOR_DATA *d;

    area->disaster_type = 0;
    area->disaster_warned = false;
    area->disaster_by_staff = false;
    if ( quietly || type <= 0 || type >= DISASTER_COUNT )
        return;
    disaster_tell_area( area, disaster_ending[type] );

    /* Everyone it struck who is still here, alive, at its end lived
       through it. The dragon is not one of these. */
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *fch = d->character;

        if ( d->connected != CON_PLAYING || fch == NULL || IS_NPC(fch)
          || fch->pcdata == NULL || fch->pcdata->disaster_area != area
          || fch->pcdata->disaster_kind != type )
            continue;
        fch->pcdata->disaster_area = NULL;
        fch->pcdata->disaster_kind = 0;
        /* Alive at the end, with no death since it struck: a flood or a
           tornado that carried somebody out of the area still counts. */
        if ( by_staff || type == DISASTER_DRAGON || fch->hit <= 0
          || fch->position <= POS_STUNNED
          || fch->pcdata->achievement_deaths != fch->pcdata->disaster_deaths )
            continue;
        achievement_record_event( fch,
            (achievement_event_type)( ACHIEVEMENT_EVENT_DISASTER_FIRST + type ), true );
    }
    snprintf( buf, sizeof(buf), "%s is no longer a disaster area.",
              area_shown_name( area->name ) );
    wizinfo( buf, LEVEL_IMMORTAL );
}

/* A random strike: which disaster, given the weather. 0 when the roll
   names a storm the sky is not making. */
static int disaster_roll( void )
{
    int pick = number_percent();

    if ( pick <= 15 )
        return weather_info.sky >= SKY_RAINING ? DISASTER_FLOOD : 0;
    if ( pick <= 35 )
        /* A lightning storm needs lightning; it used to need clouds. */
        return weather_info.sky == SKY_LIGHTNING ? DISASTER_LIGHTNING : 0;
    if ( pick <= 50 )
        return DISASTER_EARTHQUAKE;
    if ( pick <= 70 )
        return DISASTER_TORNADO;
    if ( pick <= 75 )
        return DISASTER_SANDSTORM;
    if ( pick <= 80 )
        return DISASTER_FIRE;
    if ( pick <= 90 )
        return DISASTER_TIDAL;
    return DISASTER_DRAGON;
}

/* Pilgrim's Bounty: the turkey visits each mortal of level 40 or more
   once, a while into their play. One player a cycle is tried at most, and
   only while no turkey (or dragon) is about. */
static void turkey_update( bool random_off )
{
    DESCRIPTOR_DATA *d;
    int year, mon, day;
    int grace = turkey_number( "TOC_TURKEY_GRACE", TURKEY_GRACE );
    int odds = UMAX( 1, turkey_number( "TOC_TURKEY_ODDS", TURKEY_ODDS ) );
    const char *on = getenv( "TOC_TURKEY" );

    if ( !turkey_season( ) || dragon != NULL || current_time < turkey_next )
        return;
    if ( random_off && ( on == NULL || str_cmp( on, "on" ) ) )
        return;
    holiday_date( &year, &mon, &day );
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *fch = d->character;

        if ( d->connected != CON_PLAYING || fch == NULL || IS_NPC(fch)
        ||   fch->pcdata == NULL || fch->pcdata->turkey_year == year
        ||   fch->pcdata->session_logon <= 0
        ||   current_time - fch->pcdata->session_logon < grace
        ||   fch->in_room == NULL || !turkey_can_snatch( fch ) )
            continue;
        if ( number_range( 1, odds ) != 1 )
            continue;
        if ( dragon_snatch( fch->in_room->area, fch, NULL ) )
            return;
    }
}

/* Every six or seven seconds, from update_handler. */
void disaster_update( void )
{
    AREA_DATA *pArea;
    CHAR_DATA *vch;
    LIST_ITERATOR iter;
    bool random_off = getenv( "TOC_NO_DISASTERS" ) != NULL;
    DESCRIPTOR_DATA *d;

    dragon_update();
    turkey_update( random_off );

    /* A disaster the creator fated (FATE <player> DISASTER, or DISASTER at
       somebody offline) strikes the first time they stand where it can:
       tried every cycle, spent when it lands. Out of a fight, so it does
       not land as one more blow in a melee. */
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *fch = d->character;
        int type;

        if ( d->connected != CON_PLAYING || fch == NULL || IS_NPC(fch)
        ||   fch->pcdata == NULL || ( type = fch->pcdata->fate_disaster ) <= 0
        ||   fch->fighting != NULL || fch->in_room == NULL
        ||   disaster_room_shelters( fch->in_room ) || IS_IMMORTAL(fch) )
            continue;
        if ( type != DISASTER_DRAGON
        &&   !disaster_reaches( type, fch->in_room->sector_type,
                                IS_AFFECTED(fch, AFF_FLYING) ) )
            continue;
        if ( disaster_strike_sure( NULL, fch, type ) )
        {
            char buf[MAX_STRING_LENGTH];

            fch->pcdata->fate_disaster = 0;
            snprintf( buf, sizeof(buf), "Fate: %s's fated %s struck.", fch->name,
                      disaster_word[type] );
            log_string( buf );
        }
    }

    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        int type;

        if ( disaster_spares_area( pArea ) )
            continue;
        if ( pArea->nplayer == 0 )
        {
            disaster_end( pArea, true );
            continue;
        }

        if ( pArea->disaster_type <= 0 )
        {
            if ( random_off || number_range( 1, 10000 ) > DISASTER_CHANCE )
                continue;
            /* In Pilgrim's Bounty the turkey comes on its own round
               (turkey_update), not out of the disaster roll. */
            if ( ( type = disaster_roll() ) > 0
              && !( type == DISASTER_DRAGON && turkey_season( ) ) )
                disaster_begin( pArea, type );
            continue;                   /* warned; it strikes next cycle */
        }

        type = pArea->disaster_type;
        if ( pArea->disaster_warned && number_percent() <= 50 )
        {
            disaster_end( pArea, false );
            continue;
        }
        pArea->disaster_warned = true;

        if ( type == DISASTER_DRAGON )
        {
            if ( !dragon_snatch( pArea, NULL, NULL ) )
                disaster_end( pArea, false );
            else
                disaster_end( pArea, true );
            continue;
        }

        FOR_EACH_CHARACTER( iter, vch )
        {
            if ( vch->in_room == NULL || vch->in_room->area != pArea
              || disaster_spares( vch ) )
                continue;
            if ( !IS_NPC(vch) && vch->pcdata != NULL )
            {
                if ( vch->pcdata->disaster_area != pArea
                  || vch->pcdata->disaster_kind != type )
                    vch->pcdata->disaster_deaths = vch->pcdata->achievement_deaths;
                vch->pcdata->disaster_area = pArea;
                vch->pcdata->disaster_kind = type;
            }
            disaster_strike_char( vch, type );
        }
        if ( type == DISASTER_FIRE || type == DISASTER_TIDAL )
            disaster_end( pArea, false );
    }
}


/* Whether a disaster of this kind can strike somebody standing in this
   sector at all -- the sector rules of disaster_strike_char, without its
   dice. A sure strike is refused where it would only make noise. */
static bool disaster_reaches( int type, int sector, bool flying )
{
    switch ( type )
    {
    case DISASTER_FLOOD:
        return sector != SECT_INSIDE && !flying;
    case DISASTER_LIGHTNING:
        return sector != SECT_INSIDE && sector != SECT_UNDERGROUND
            && sector != SECT_UNDER_WATER;
    case DISASTER_EARTHQUAKE:
        return sector != SECT_WATER_SWIM && sector != SECT_WATER_NOSWIM
            && sector != SECT_AIR && sector != SECT_UNDER_WATER;
    case DISASTER_TORNADO:
        return sector != SECT_UNDERGROUND;
    case DISASTER_SANDSTORM:
        return sector == SECT_DESERT;
    case DISASTER_FIRE:
        return sector == SECT_FIELD || sector == SECT_FOREST || sector == SECT_HILLS;
    case DISASTER_TIDAL:
        return sector == SECT_WATER_SWIM || sector == SECT_WATER_NOSWIM;
    default:
        return false;
    }
}

/*
 * The creator's DISASTER <kind> <player>: that player is struck now, with
 * no saving throw and no dodge. The rules that are not luck still hold: a
 * disaster never kills, never strikes staff, a mobile or anybody in a
 * shelter (the Temple, the altar, a safe room, an arena), and does nothing
 * a sector rules out -- the creator is told which kinds would reach the
 * room instead. No area disaster begins, so nobody else is touched and no
 * survival achievement is paid. The dragon goes through dragon_snatch.
 */
/* What a sure strike tells the creator who sent it; nothing when it came
   from a queued fate. */
static void tell_staff( CHAR_DATA *ch, const char *text )
{
    if ( ch != NULL )
        send_to_char( text, ch );
}

bool disaster_strike_sure( CHAR_DATA *ch, CHAR_DATA *victim, int type )
{
    char buf[MAX_STRING_LENGTH];
    char area_name[MAX_INPUT_LENGTH];
    int sector, kind;
    bool flying;

    if ( victim == NULL || IS_NPC(victim) || victim->pcdata == NULL
    ||   victim->in_room == NULL )
    {
        tell_staff( ch, "They aren't here.\n\r" );
        return false;
    }
    if ( IS_IMMORTAL(victim) )
    {
        tell_staff( ch, "Disasters pass staff by.\n\r" );
        return false;
    }
    if ( disaster_room_shelters( victim->in_room ) )
    {
        tell_staff( ch, "They are standing in a shelter (the Temple, the altar, a safe room\n\r"
                        "or an arena), where no disaster strikes.\n\r" );
        return false;
    }
    if ( type == DISASTER_DRAGON )
        return dragon_snatch( victim->in_room->area, victim, ch );

    sector = victim->in_room->sector_type;
    flying = IS_AFFECTED(victim, AFF_FLYING);
    if ( !disaster_reaches( type, sector, flying ) )
    {
        snprintf( buf, sizeof(buf), "%s cannot reach them where they stand%s.  Kinds that would:",
                  capitalize( disaster_name[type] ),
                  type == DISASTER_FLOOD && flying ? " (they are flying)" : "" );
        for ( kind = 1; kind < DISASTER_DRAGON; kind++ )
            if ( disaster_reaches( kind, sector, flying ) )
            {
                toc_strlcat( buf, " ", sizeof(buf) );
                toc_strlcat( buf, disaster_word[kind], sizeof(buf) );
            }
        toc_strlcat( buf, " dragon.\n\r", sizeof(buf) );
        tell_staff( ch, buf );
        return false;
    }

    send_to_char( disaster_warning[type], victim );
    send_to_char( "\n\r", victim );
    snprintf( buf, sizeof(buf), "Disaster: %s sent %s on %s in %s (a sure strike).",
              ch == NULL ? "a fate"
              : ( ch->desc != NULL && ch->desc->original != NULL ? ch->desc->original : ch )->name,
              disaster_name[type], victim->name,
              victim->in_room->area->file_name != NULL
              ? victim->in_room->area->file_name : "?" );
    log_string( buf );
    quest_area_name( victim->in_room->area->name, area_name, sizeof(area_name) );
    snprintf( buf, sizeof(buf), "%s struck %s in %s.", capitalize( disaster_name[type] ),
              victim->name, area_name );
    wizinfo( buf, LEVEL_CREATOR );

    strike_sure = true;
    disaster_strike_char( victim, type );
    strike_sure = false;

    snprintf( buf, sizeof(buf), "%s struck %s.\n\r", capitalize( disaster_name[type] ),
              victim->name );
    tell_staff( ch, buf );
    return true;
}

/* An area named by its file (with or without .are) or by a word of its
   name. NULL, with the creator told why, when none or several match. */
static AREA_DATA *disaster_find_area( CHAR_DATA *ch, const char *name )
{
    AREA_DATA *pArea, *found = NULL;
    char shown[MAX_INPUT_LENGTH];
    char file[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    int matches = 0;

    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        if ( pArea->file_name == NULL )
            continue;
        /* A built area's file is built/<name>.are: match the name. */
        toc_strlcpy( file, strrchr( pArea->file_name, '/' ) != NULL
                     ? strrchr( pArea->file_name, '/' ) + 1 : pArea->file_name,
                     sizeof(file) );
        if ( strlen( file ) > 4 && !str_cmp( file + strlen( file ) - 4, ".are" ) )
            file[strlen( file ) - 4] = '\0';
        if ( !str_cmp( name, pArea->file_name ) || !str_cmp( name, file ) )
            return pArea;
        toc_strlcat( file, ".are", sizeof(file) );
        if ( !str_cmp( name, file ) )
            return pArea;
    }
    buf[0] = '\0';
    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        quest_area_name( pArea->name, shown, sizeof(shown) );
        if ( !str_infix( name, shown ) )
        {
            found = pArea;
            if ( ++matches <= 6 )
            {
                toc_strlcat( buf, "  ", sizeof(buf) );
                toc_strlcat( buf, shown, sizeof(buf) );
                toc_strlcat( buf, " (", sizeof(buf) );
                toc_strlcat( buf, pArea->file_name != NULL ? pArea->file_name : "?", sizeof(buf) );
                toc_strlcat( buf, ")\n\r", sizeof(buf) );
            }
        }
    }
    if ( matches == 1 )
        return found;
    if ( matches == 0 )
        send_to_char( "No area by that name.  Give its file (DISASTER FLOOD AREA DRESDEN)\n\r"
                      "or a word of its name.\n\r", ch );
    else
    {
        send_to_char( "Several areas match; give the file name:\n\r", ch );
        send_to_char( buf, ch );
    }
    return NULL;
}

/*
 * DISASTER                      areas suffering one now
 * DISASTER <kind>               strike the area you stand in
 * DISASTER STOP                 end the one in your area
 * DISASTER DRAGON <player>      the dragon takes that player, now
 * DISASTER <kind> AREA <area>   (creator) strike that area, wherever it is
 * DISASTER <kind> <player>      (creator) a sure strike on that player now
 */
void do_disaster( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea;
    int type;

    argument = one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        bool any = false;

        for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
        {
            if ( pArea->disaster_type <= 0 || pArea->disaster_type >= DISASTER_COUNT )
                continue;
            snprintf( buf, sizeof(buf), "  %-40s %s%s\n\r", area_shown_name( pArea->name ),
                      disaster_name[pArea->disaster_type],
                      pArea->disaster_warned ? "" : " (warned, strikes next)" );
            send_to_char( buf, ch );
            any = true;
        }
        if ( !any )
            send_to_char( "No area is suffering a disaster.\n\r", ch );
        if ( dragon != NULL && dragon->in_room != NULL )
        {
            snprintf( buf, sizeof(buf), "The %s (level %d) waits in room %d with %s.\n\r",
                      dragon_is_turkey ? "giant turkey" : "black dragon",
                      dragon->level, dragon->in_room->vnum,
                      dragon_prey != NULL ? dragon_prey->name : "nobody" );
            send_to_char( buf, ch );
        }
        send_to_char( "Syntax: disaster <flood|lightning|earthquake|tornado|sandstorm|fire|"
                      "tidal|dragon> | disaster stop | disaster dragon <player>\n\r", ch );
        return;
    }

    if ( ch->in_room == NULL )
        return;
    pArea = ch->in_room->area;

    if ( !str_cmp( arg, "stop" ) )
    {
        if ( pArea->disaster_type <= 0 )
        {
            send_to_char( "This area is not suffering a disaster.\n\r", ch );
            return;
        }
        disaster_end( pArea, false );
        send_to_char( "Ended.\n\r", ch );
        return;
    }

    if ( ( type = disaster_lookup( arg ) ) == 0 )
    {
        send_to_char( "No such disaster. Type DISASTER for the list.\n\r", ch );
        return;
    }

    /* Aimed anywhere but the room you stand in: the creator's alone
       (owner, 2026-11-17). DISASTER DRAGON <player> is older and stays
       with the command. */
    if ( argument[0] != '\0' && ( type != DISASTER_DRAGON || get_trust( ch ) >= LEVEL_CREATOR ) )
    {
        char where[MAX_INPUT_LENGTH];
        const char *rest;

        if ( get_trust( ch ) < LEVEL_CREATOR )
        {
            send_to_char( "Aiming a disaster at another area or at a player is the creator's alone.\n\r", ch );
            return;
        }
        rest = one_argument( argument, where );
        if ( !str_cmp( where, "area" ) )
        {
            AREA_DATA *target;

            if ( rest[0] == '\0' )
            {
                send_to_char( "Strike which area?  DISASTER <kind> AREA <file or name>\n\r", ch );
                return;
            }
            if ( ( target = disaster_find_area( ch, rest ) ) == NULL )
                return;
            if ( disaster_spares_area( target ) )
            {
                send_to_char( "Mud School and Limbo are never struck.\n\r", ch );
                return;
            }
            if ( target->nplayer <= 0 )
            {
                send_to_char( "Nobody is in that area; a disaster there would end at once.\n\r", ch );
                return;
            }
            if ( target->disaster_type > 0 )
            {
                send_to_char( "That area is already suffering one.\n\r", ch );
                return;
            }
            disaster_begin( target, type );
            target->disaster_by_staff = true;
            snprintf( buf, sizeof(buf), "%s strikes %s next cycle.\n\r",
                      capitalize( disaster_name[type] ), area_shown_name( target->name ) );
            send_to_char( buf, ch );
            return;
        }
        {
            bool logging_in;
            CHAR_DATA *victim = player_in_game( argument, &logging_in );

            if ( logging_in )
            {
                send_to_char( "They are logging in; try again in a moment.\n\r", ch );
                return;
            }
            /* Offline: the strike waits for them (fate.c). */
            if ( victim == NULL || victim->in_room == NULL )
            {
                fate_queue_disaster( ch, argument, type );
                return;
            }
            if ( rank_protects( ch, victim ) )
            {
                send_to_char( "They outrank you.\n\r", ch );
                return;
            }
            disaster_strike_sure( ch, victim, type );
        }
        return;
    }

    if ( type == DISASTER_DRAGON && argument[0] != '\0' )
    {
        CHAR_DATA *victim = get_char_world( ch, argument );

        if ( victim == NULL || IS_NPC(victim) )
        {
            send_to_char( "They aren't here.\n\r", ch );
            return;
        }
        if ( rank_protects( ch, victim ) )
        {
            send_to_char( "They outrank you.\n\r", ch );
            return;
        }
        dragon_snatch( victim->in_room->area, victim, ch );
        return;
    }

    if ( disaster_spares_area( pArea ) )
    {
        send_to_char( "Mud School and Limbo are never struck.\n\r", ch );
        return;
    }
    if ( pArea->disaster_type > 0 )
    {
        send_to_char( "This area is already suffering one. DISASTER STOP first.\n\r", ch );
        return;
    }
    disaster_begin( pArea, type );
    pArea->disaster_by_staff = true;
    snprintf( buf, sizeof(buf), "%s strikes next cycle. DISASTER STOP ends it.\n\r",
              capitalize( disaster_name[type] ) );
    send_to_char( buf, ch );
}
