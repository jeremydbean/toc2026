/*
 * dungeon_events.c -- what else waits in a random dungeon: champion packs,
 * rare elites, patrols, ambushes, mimic and cursed chests, the treasure
 * runner, shrines' blessings, corridor traps, the wandering merchant, lore
 * books and the challenge room (HELP DUNGEON EVENTS).
 *
 * Each floor's events are rolled when the floor is made, from the run's
 * seed on a stream of their own (DEVENT_STREAM), so they never move the
 * layout or the floor's ordinary creatures. Their chances, sizes, powers,
 * timers and rewards are the tuning's event.* rows, checked whole with
 * the rest of the table (dungeon_events_tune_check) and read as they
 * stand when a floor is made, as the loot rows are.
 *
 * Nothing here keeps a pointer to a character or an object past one call:
 * a floor's state is plain numbers (DEV_FLOOR), and its creatures are
 * found by walking its rooms for their mark (CHAR_DATA.dungeon_event:
 * kind, group, affixes). dungeon.c frees a floor as always -- its
 * creatures and the dungeon's own objects extracted -- and tells this
 * file, which forgets the floor.
 *
 * Every creature made here is a floor's creature (dungeon_event_mob):
 * scaled by party, gear and Hard mode, and an ordinary one (trash) shares
 * the floor's trash experience, so events never add experience to a run.
 * The runner and the merchant are tagged as adds (no experience, no
 * ordinary drop, not counted). Rewards are the loot code's own rolls
 * (dungeon_drop) and coin in kills' worth at the floor's level.
 */
#include <sys/types.h>
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_loot.h"
#include "dungeon_events.h"
#include "dungeon_renown.h"     /* the champions-or-elites bounty */
#include "dungeon_tiers.h"      /* Nightmare tiers: Normal's solo rules skip them */

extern char * const dir_name[];      /* act_move.c */

#define DEVENT_LORE_FILE    "../area/dungeon/lore.dat"
#define DEV_MAX_GROUPS      24
#define DEV_ROUNDS_A_TICK   ( PULSE_TICK / PULSE_VIOLENCE )

/* Group kinds that are not creatures: a floor's chests, runes and books. */
#define DEVG_CHEST      20
#define DEVG_MIMIC      21
#define DEVG_CURSED     22
#define DEVG_RUNES      23
#define DEVG_LORE       24

/* A group's state. */
#define DEVS_WAITING    0       /* not found, not opened, not begun */
#define DEVS_RUNNING    1       /* noticed, a wave or a challenge going */
#define DEVS_DONE       2       /* won, opened, slain, gone */
#define DEVS_LOST       3       /* a wave or a challenge failed */

/* Corridor traps. */
#define DTRAP_DART      1
#define DTRAP_FIRE      2
#define DTRAP_PIT       3
#define DTRAP_ALARM     4

/* Shrine blessings (the shrine's value[1]; 0 is the warden's old bless). */
#define DBLESS_BLESS        0
#define DBLESS_SPEED        1
#define DBLESS_PROTECTION   2
#define DBLESS_POWER        3
#define DBLESS_FORTUNE      4
#define DBLESS_N            5

static const char *const dev_kind_word[DEV_KINDS] =
{
    "none", "champion", "elite", "minion", "patrol", "ambush", "mimic", "runner",
    "merchant", "wave", "challenger", "alarm"
};
static const char *const dev_trap_word[] = { "none", "dart", "fire", "pit", "alarm" };
/* "a dart trap", "an alarm trap". */
static const char *const dev_trap_a[] = { "a", "a", "a", "a", "an" };
static const char *const dev_bless_word[DBLESS_N] =
    { "bless", "speed", "protection", "power", "fortune" };

/* ============================================================ tuning */

/* The event rows as tuning.dat ships them (a test holds them equal): the
   numbers a table without them -- the built-in fallback -- uses. */
static const char devent_builtin_rows[] =
    "event.floor       champion 35 elite 15 patrol 40 runner 8 merchant 12 challenge 15 lore 40 chest 35\n"
    "event.room        ambush 10 trap 10 ambush_max 2 ambush_near 3 trap_max 2 chest_mimic 35 chest_cursed 30 trap_damage 10 trap_floor 30 trap_spot 50\n"
    "event.size        champion 3 5 champion_first 2 3 elite 2 4 patrol 2 3 ambush 2 4 ambush_solo 1 2 solo 1 2 wave 3 4 challenge 5 5 alarm 2 2 merchant 3 4\n"
    "event.power       lesser 0.5 elite 0.75 champion_hp 1.5 champion_dmg 0.85 elite_hp 3 elite_dmg 1.2 elite_affixes 2 3 mimic_hp 2.5 runner_hp 2 challenge_hp 0.6\n"
    "event.timers      runner 8 merchant 100 challenge 30 wave 20 patrol 4 blessing 10\n"
    "event.reward      champion 35 runner 6 mimic 3 chest 2 challenge 3 price 2\n"
    "event.shrine      bless 2 speed 1 protection 1 power 1 fortune 1 fortune_kills 1\n";

typedef struct devent_tuning
{
    /* event.floor: the percent chance a floor has one */
    double champion, elite, patrol, runner, merchant, challenge, lore, chest;
    /* event.room */
    double ambush, trap, ambush_max, ambush_near, trap_max, chest_mimic, chest_cursed;
    double trap_damage, trap_floor, trap_spot;
    /* event.size: least and most */
    double s_champion[2], s_champion_first[2], s_elite[2], s_patrol[2], s_ambush[2], s_wave[2];
    double s_ambush_solo[2];
    double s_solo[2];       /* Normal, a member alone: a group's size at most (Dec 6, 2026) */
    double s_challenge[2], s_alarm[2], s_merchant[2];
    /* event.power */
    double lesser, elite_strength, champion_hp, champion_dmg, elite_hp, elite_dmg;
    double elite_affixes[2], mimic_hp, runner_hp, challenge_hp;
    /* event.timers: rounds, but blessing in ticks */
    double t_runner, t_merchant, t_challenge, t_wave, t_patrol, t_blessing;
    /* event.reward: champion is a percent, the rest kills' worth */
    double r_champion, r_runner, r_mimic, r_chest, r_challenge, r_price;
    /* event.shrine */
    double w_bless[DBLESS_N], fortune_kills;
} DEVENT_TUNING;

typedef struct dev_field
{
    const char *row, *name;
    int    n;               /* numbers after the name */
    double lo, hi;
    bool   whole;
    size_t off;
} DEV_FIELD;

#define DF( row, name, n, lo, hi, whole, member ) \
    { row, name, n, lo, hi, whole, offsetof( DEVENT_TUNING, member ) }

static const DEV_FIELD dev_fields[] =
{
    DF( "event.floor", "champion", 1, 0, 100, false, champion ),
    DF( "event.floor", "elite", 1, 0, 100, false, elite ),
    DF( "event.floor", "patrol", 1, 0, 100, false, patrol ),
    DF( "event.floor", "runner", 1, 0, 100, false, runner ),
    DF( "event.floor", "merchant", 1, 0, 100, false, merchant ),
    DF( "event.floor", "challenge", 1, 0, 100, false, challenge ),
    DF( "event.floor", "lore", 1, 0, 100, false, lore ),
    DF( "event.floor", "chest", 1, 0, 100, false, chest ),
    DF( "event.room", "ambush", 1, 0, 100, false, ambush ),
    DF( "event.room", "trap", 1, 0, 100, false, trap ),
    DF( "event.room", "ambush_max", 1, 0, 10, true, ambush_max ),
    DF( "event.room", "ambush_near", 1, 0, 10, true, ambush_near ),
    DF( "event.room", "trap_max", 1, 0, 10, true, trap_max ),
    DF( "event.room", "chest_mimic", 1, 0, 100, false, chest_mimic ),
    DF( "event.room", "chest_cursed", 1, 0, 100, false, chest_cursed ),
    DF( "event.room", "trap_damage", 1, 0, 50, false, trap_damage ),
    DF( "event.room", "trap_floor", 1, 1, 100, false, trap_floor ),
    DF( "event.room", "trap_spot", 1, 0, 100, false, trap_spot ),
    DF( "event.size", "champion", 2, 1, 8, true, s_champion ),
    DF( "event.size", "champion_first", 2, 1, 8, true, s_champion_first ),
    DF( "event.size", "elite", 2, 0, 8, true, s_elite ),
    DF( "event.size", "patrol", 2, 1, 8, true, s_patrol ),
    DF( "event.size", "ambush", 2, 1, 8, true, s_ambush ),
    DF( "event.size", "ambush_solo", 2, 1, 8, true, s_ambush_solo ),
    DF( "event.size", "solo", 2, 1, 8, true, s_solo ),
    DF( "event.size", "wave", 2, 1, 8, true, s_wave ),
    DF( "event.size", "challenge", 2, 1, 12, true, s_challenge ),
    DF( "event.size", "alarm", 2, 1, 8, true, s_alarm ),
    DF( "event.size", "merchant", 2, 1, 8, true, s_merchant ),
    DF( "event.power", "lesser", 1, 0, 1, false, lesser ),
    DF( "event.power", "elite", 1, 0, 1, false, elite_strength ),
    DF( "event.power", "champion_hp", 1, 0.1, 10, false, champion_hp ),
    DF( "event.power", "champion_dmg", 1, 0.1, 5, false, champion_dmg ),
    DF( "event.power", "elite_hp", 1, 0.1, 20, false, elite_hp ),
    DF( "event.power", "elite_dmg", 1, 0.1, 5, false, elite_dmg ),
    DF( "event.power", "elite_affixes", 2, 0, DAFFIX_N, true, elite_affixes ),
    DF( "event.power", "mimic_hp", 1, 0.1, 20, false, mimic_hp ),
    DF( "event.power", "runner_hp", 1, 0.1, 20, false, runner_hp ),
    DF( "event.power", "challenge_hp", 1, 0.1, 10, false, challenge_hp ),
    DF( "event.timers", "runner", 1, 1, 100, true, t_runner ),
    DF( "event.timers", "merchant", 1, 1, 2000, true, t_merchant ),
    DF( "event.timers", "challenge", 1, 1, 500, true, t_challenge ),
    DF( "event.timers", "wave", 1, 1, 500, true, t_wave ),
    DF( "event.timers", "patrol", 1, 1, 100, true, t_patrol ),
    DF( "event.timers", "blessing", 1, 1, 60, true, t_blessing ),
    DF( "event.reward", "champion", 1, 0, 100, false, r_champion ),
    DF( "event.reward", "runner", 1, 0, 50, false, r_runner ),
    DF( "event.reward", "mimic", 1, 0, 50, false, r_mimic ),
    DF( "event.reward", "chest", 1, 0, 50, false, r_chest ),
    DF( "event.reward", "challenge", 1, 0, 50, false, r_challenge ),
    DF( "event.reward", "price", 1, 0.1, 100, false, r_price ),
    DF( "event.shrine", "bless", 1, 0, 1000, false, w_bless[DBLESS_BLESS] ),
    DF( "event.shrine", "speed", 1, 0, 1000, false, w_bless[DBLESS_SPEED] ),
    DF( "event.shrine", "protection", 1, 0, 1000, false, w_bless[DBLESS_PROTECTION] ),
    DF( "event.shrine", "power", 1, 0, 1000, false, w_bless[DBLESS_POWER] ),
    DF( "event.shrine", "fortune", 1, 0, 1000, false, w_bless[DBLESS_FORTUNE] ),
    DF( "event.shrine", "fortune_kills", 1, 0, 50, false, fortune_kills ),
};
#define DEV_NFIELDS ( (int) ( sizeof(dev_fields) / sizeof(dev_fields[0]) ) )

static const char *const dev_rows[] =
    { "event.floor", "event.room", "event.size", "event.power", "event.timers",
      "event.reward", "event.shrine" };
#define DEV_NROWS ( (int) ( sizeof(dev_rows) / sizeof(dev_rows[0]) ) )

static bool dev_number( const char *text, double *out )
{
    char *end;
    double v;

    if ( text == NULL || *text == '\0' )
        return false;
    v = strtod( text, &end );
    if ( end == text || *end != '\0' || !isfinite( v ) )
        return false;
    *out = v;
    return true;
}

/* The event rows of a table read and checked into tu: every field of
   every row present once, each number finite, in its range and whole
   where it must be, a pair's least no more than its most, no field the
   rows do not have; the chests' mimic and cursed shares together at most
   100, a blessing with a weight. False, with why in err. */
static bool dev_read( const DTUNE_TABLE *t, DEVENT_TUNING *tu, char *err, size_t errsz )
{
    bool seen[DEV_NFIELDS];
    int r, i, k;

    memset( tu, 0, sizeof(*tu) );
    memset( seen, 0, sizeof(seen) );
    for ( r = 0; r < DEV_NROWS; r++ )
    {
        const DTUNE_ROW *row = dtune_find( t, dev_rows[r] );

        if ( row == NULL )
        {
            snprintf( err, errsz, "%s: the row is missing", dev_rows[r] );
            return false;
        }
        for ( i = 0; i < row->ntok; )
        {
            const DEV_FIELD *fd = NULL;
            int which = -1;

            for ( k = 0; k < DEV_NFIELDS; k++ )
                if ( !strcmp( dev_fields[k].row, dev_rows[r] )
                &&   !strcmp( dev_fields[k].name, row->tok[i] ) )
                {
                    fd = &dev_fields[k];
                    which = k;
                    break;
                }
            if ( fd == NULL )
            {
                snprintf( err, errsz, "%s: no field %.31s", dev_rows[r], row->tok[i] );
                return false;
            }
            if ( seen[which] )
            {
                snprintf( err, errsz, "%s: %s twice", dev_rows[r], fd->name );
                return false;
            }
            seen[which] = true;
            if ( i + fd->n >= row->ntok )
            {
                snprintf( err, errsz, "%s: %s wants %d number%s", dev_rows[r], fd->name, fd->n,
                          fd->n == 1 ? "" : "s" );
                return false;
            }
            for ( k = 0; k < fd->n; k++ )
            {
                double v;

                if ( !dev_number( row->tok[i + 1 + k], &v ) || v < fd->lo || v > fd->hi
                ||   ( fd->whole && v != floor( v ) ) )
                {
                    snprintf( err, errsz, "%s: %s must be %s %g to %g, not %.31s", dev_rows[r],
                              fd->name, fd->whole ? "a whole number" : "a number", fd->lo,
                              fd->hi, row->tok[i + 1 + k] );
                    return false;
                }
                ( (double *) ( (char *) tu + fd->off ) )[k] = v;
            }
            if ( fd->n == 2 )
            {
                const double *pair = (const double *) ( (const char *) tu + fd->off );

                if ( pair[0] > pair[1] )
                {
                    snprintf( err, errsz, "%s: %s's least is above its most", dev_rows[r],
                              fd->name );
                    return false;
                }
            }
            i += 1 + fd->n;
        }
    }
    for ( k = 0; k < DEV_NFIELDS; k++ )
        if ( !seen[k] )
        {
            snprintf( err, errsz, "%s: %s is missing", dev_fields[k].row, dev_fields[k].name );
            return false;
        }
    if ( tu->chest_mimic + tu->chest_cursed > 100.0 )
    {
        snprintf( err, errsz, "event.room: chest_mimic and chest_cursed come to over 100" );
        return false;
    }
    {
        double sum = 0.0;

        for ( k = 0; k < DBLESS_N; k++ )
            sum += tu->w_bless[k];
        if ( sum <= 0.0 )
        {
            snprintf( err, errsz, "event.shrine: no blessing has a weight" );
            return false;
        }
    }
    return true;
}

bool dungeon_events_tune_check( const DTUNE_TABLE *t, char *err, size_t errsz )
{
    DEVENT_TUNING tu;

    return t != NULL && dev_read( t, &tu, err, errsz );
}

/* The numbers in force: the tuning's, or the built-in rows when the table
   has none (a broken defaults file at boot). */
static const DEVENT_TUNING *dev_tuning( void )
{
    static DEVENT_TUNING now, builtin;
    static bool have_builtin;
    char err[200];
    const DTUNE_TABLE *t = dungeon_tuning_table();

    if ( t != NULL && dev_read( t, &now, err, sizeof(err) ) )
        return &now;
    if ( !have_builtin )
    {
        DTUNE_TABLE *bt = calloc( 1, sizeof(DTUNE_TABLE) );

        memset( &builtin, 0, sizeof(builtin) );
        if ( bt == NULL || !dtune_parse( bt, devent_builtin_rows, err, sizeof(err) )
        ||   !dev_read( bt, &builtin, err, sizeof(err) ) )
            bug( "dungeon events: the built-in rows do not read.", 0 );
        free( bt );
        have_builtin = true;
    }
    return &builtin;
}

/* ===================================================== a floor's state */

typedef struct dev_group
{
    int kind;           /* DEV_ for creatures, DEVG_ for chests, runes, books */
    int room;           /* layout index it began in */
    int state;          /* DEVS_ */
    int clock;          /* rounds left; -1 none */
    int step;           /* a patrol's rounds to its next step */
    int made;           /* creatures made */
    int affixes;        /* a champion pack's or an elite's, as a mask */
} DEV_GROUP;

typedef struct dev_floor
{
    bool      used;
    int       run_id, floor, ngroups;
    DEV_GROUP group[DEV_MAX_GROUPS];
    uint32_t  ambush, trap, trap_seen;          /* by layout index */
    unsigned char trap_kind[DLAYOUT_MAX_ROOMS];
} DEV_FLOOR;

static DEV_FLOOR dev_floors[DUNGEON_MAX_RUNS][DUNGEON_MAX_FLOORS];

/* A shrine of fortune's favour: members of a run by serial, until a round. */
typedef struct dev_fortune
{
    int  run_id;
    int  serial[DUNGEON_MAX_PARTY];
    long until[DUNGEON_MAX_PARTY];
} DEV_FORTUNE;

static DEV_FORTUNE dev_fortunes[DUNGEON_MAX_RUNS];
static long dev_round;          /* rounds since boot (update_round) */

static DEV_FLOOR *dev_floor_of( const DEVENT_FLOOR *fi, bool make )
{
    DEV_FLOOR *df;

    if ( fi->slot < 0 || fi->slot >= DUNGEON_MAX_RUNS || fi->floor < 0
    ||   fi->floor >= DUNGEON_MAX_FLOORS )
        return NULL;
    df = &dev_floors[fi->slot][fi->floor];
    if ( df->used && df->run_id == fi->run_id )
        return df;
    if ( !make )
        return NULL;
    memset( df, 0, sizeof(*df) );
    df->used = true;
    df->run_id = fi->run_id;
    df->floor = fi->floor;
    return df;
}

static int dev_group_new( DEV_FLOOR *df, int kind, int room )
{
    DEV_GROUP *g;

    if ( df->ngroups >= DEV_MAX_GROUPS )
        return -1;
    g = &df->group[df->ngroups];
    memset( g, 0, sizeof(*g) );
    g->kind = kind;
    g->room = room;
    g->clock = -1;
    return df->ngroups++;
}

/* The group of a kind that began in a room (a chest's, the runes'): the
   newest one still waiting or going, else the newest. */
static int dev_group_at( const DEV_FLOOR *df, int kind, int room )
{
    int g, any = -1;

    for ( g = df->ngroups - 1; g >= 0; g-- )
        if ( df->group[g].kind == kind && df->group[g].room == room )
        {
            if ( df->group[g].state == DEVS_WAITING || df->group[g].state == DEVS_RUNNING )
                return g;
            if ( any < 0 )
                any = g;
        }
    return any;
}

static int dev_bits( uint32_t mask )
{
    int n = 0;

    for ( ; mask != 0; mask &= mask - 1 )
        n++;
    return n;
}

static void dev_row( int run_id, const char *fields )
{
    dungeon_log_event( run_id, "event", fields );
}

/* A line to everyone in a room ($p the object). */
static void dev_tell_room( ROOM_INDEX_DATA *room, const char *text, OBJ_DATA *obj )
{
    CHAR_DATA *rch;

    if ( room == NULL )
        return;
    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( !IS_NPC(rch) )
            act( text, rch, obj, NULL, TO_CHAR );
}

/* ====================================================== rooms and ways */

static int dev_room_index( const DEVENT_FLOOR *fi, const ROOM_INDEX_DATA *room )
{
    int i;

    if ( room == NULL )
        return -1;
    for ( i = 0; i < fi->count; i++ )
        if ( fi->room[i] == room )
            return i;
    return -1;
}

/* An ordinary room: no entry, stair, guardian's room, vault or shrine
   (nor any feature a later layout adds). */
static bool dev_plain_room( const DEVENT_FLOOR *fi, int i )
{
    return i >= 0 && i < fi->count && fi->room[i] != NULL && fi->feature[i] == DFEAT_NONE
        && i != fi->entry && i != fi->stairs && i != fi->guard;
}

/* Where a creature of an event may walk: an ordinary room, a shrine or a
   trapped corridor -- never the entry, the stair, the guardian's or the
   boss's room or a vault. */
static bool dev_walkable( const DEVENT_FLOOR *fi, int i )
{
    return i >= 0 && i < fi->count && fi->room[i] != NULL && i != fi->entry && i != fi->stairs
        && i != fi->guard && ( fi->feature[i] == DFEAT_NONE || fi->feature[i] == DFEAT_SHRINE
                               || fi->feature[i] == DFEAT_TRAP );
}

static int dev_ways( const DEVENT_FLOOR *fi, int i )
{
    int d, n = 0;

    for ( d = 0; d < 4; d++ )
        if ( fi->room[i]->exit[d] != NULL && fi->room[i]->exit[d]->u1.to_room != NULL )
            n++;
    return n;
}

/* Each room's steps from the floor's entry by its compass ways, breadth
   first; -1 for a room no way reaches. */
static void dev_steps( const DEVENT_FLOOR *fi, int *dist )
{
    int queue[DLAYOUT_MAX_ROOMS], head = 0, tail = 0, i, d, k;

    for ( i = 0; i < DLAYOUT_MAX_ROOMS; i++ )
        dist[i] = -1;
    if ( fi->entry < 0 || fi->entry >= fi->count || fi->room[fi->entry] == NULL )
        return;
    dist[fi->entry] = 0;
    queue[tail++] = fi->entry;
    while ( head < tail )
    {
        int at = queue[head++];

        for ( d = 0; d < 4; d++ )
        {
            const ROOM_INDEX_DATA *to;

            if ( fi->room[at]->exit[d] == NULL || ( to = fi->room[at]->exit[d]->u1.to_room ) == NULL )
                continue;
            for ( k = 0; k < fi->count; k++ )
                if ( fi->room[k] == to )
                    break;
            if ( k < fi->count && dist[k] < 0 && tail < DLAYOUT_MAX_ROOMS )
            {
                dist[k] = dist[at] + 1;
                queue[tail++] = k;
            }
        }
    }
}

/* A way out of room i to a walkable room of the floor through no shut
   door, at random; -1 when there is none. *to is its index. */
static int dev_way_out( const DEVENT_FLOOR *fi, int i, int *to )
{
    int ways[4], dest[4], n = 0, d, k;

    for ( d = 0; d < 4; d++ )
    {
        EXIT_DATA *pexit = fi->room[i]->exit[d];

        if ( pexit == NULL || IS_SET(pexit->exit_info, EX_CLOSED) )
            continue;
        if ( ( k = dev_room_index( fi, pexit->u1.to_room ) ) < 0 || !dev_walkable( fi, k ) )
            continue;
        ways[n] = d;
        dest[n++] = k;
    }
    if ( n == 0 )
        return -1;
    k = number_range( 0, n - 1 );
    *to = dest[k];
    return ways[k];
}

/* An ordinary room not yet taken, a dead end first when `dead_end`; -1
   when none is left. */
static int dev_pick_room( const DEVENT_FLOOR *fi, DRNG *r, uint32_t *used, bool dead_end )
{
    int cand[DLAYOUT_MAX_ROOMS], n = 0, i, pass;

    for ( pass = dead_end ? 0 : 1; pass < 2 && n == 0; pass++ )
        for ( i = 0; i < fi->count; i++ )
            if ( dev_plain_room( fi, i ) && !( *used & ( 1u << i ) )
            &&   ( pass == 1 || dev_ways( fi, i ) == 1 ) )
                cand[n++] = i;
    if ( n == 0 )
        return -1;
    i = cand[drng_range( r, 0, n - 1 )];
    *used |= 1u << i;
    return i;
}

/* ====================================================== the creatures */

static bool dev_is_event( const CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->dungeon_tag != 0 && ch->dungeon_event != 0;
}

/* A creature of this floor: its tag is the run's and the floor's. */
static bool dev_of_floor( const DEVENT_FLOOR *fi, const CHAR_DATA *ch )
{
    return dev_is_event( ch )
        && ( ch->dungeon_tag == dungeon_event_tag( fi->run_id, fi->floor, DROLE_TRASH )
          || ch->dungeon_tag == dungeon_event_tag( fi->run_id, fi->floor, DROLE_ADD ) );
}

/* The living creatures of a group, wherever they stand on the floor. */
static int dev_members( const DEVENT_FLOOR *fi, int g, CHAR_DATA **out, int max )
{
    int i, n = 0;

    for ( i = 0; i < fi->count; i++ )
    {
        CHAR_DATA *rch;

        if ( fi->room[i] == NULL )
            continue;
        for ( rch = fi->room[i]->people; rch != NULL; rch = rch->next_in_room )
            if ( dev_of_floor( fi, rch ) && DEV_GROUP( rch->dungeon_event ) == g
            &&   rch->position > POS_DEAD && n < max )
                out[n++] = rch;
    }
    return n;
}

/* A member of the run here (not staff passing through). */
static bool dev_member_here( const DEVENT_FLOOR *fi, const ROOM_INDEX_DATA *room )
{
    CHAR_DATA *rch;

    if ( room == NULL )
        return false;
    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( !IS_NPC(rch) && dungeon_event_member( fi->run_id, rch ) )
            return true;
    return false;
}

/* "a skeletal warrior" -> "skeletal warrior" (for "a champion ..."). */
static const char *dev_bare( const char *text )
{
    if ( text == NULL )
        return "creature";
    if ( !str_prefix( "a ", text ) )
        return text + 2;
    if ( !str_prefix( "an ", text ) )
        return text + 3;
    if ( !str_prefix( "the ", text ) )
        return text + 4;
    return text;
}

static void dev_set( char **field, const char *text )
{
    free_string( *field );
    *field = str_dup( text );
}

static void dev_scale( CHAR_DATA *mob, double hp, double dmg )
{
    double h = (double) mob->max_hit * hp;

    mob->max_hit = (int) URANGE( 10.0, h, (double) POOL_MAX );
    mob->hit = mob->max_hit;
    mob->damage[DICE_BONUS] = sh_int_clamp( (long long) ( mob->damage[DICE_BONUS] * dmg ) );
    /* one_hit adds damroll, not damage[DICE_BONUS] (dungeon_mob_scale): a rare elite hit no
       harder for it (review, Dec 4, 2026). */
    mob->damroll = mob->damage[DICE_BONUS];
}

/* Strong and Stoneskin are set when a creature is made, as the boss's are,
   at a strength: the blow by part of the boss's multiplier, the armour by
   part of its amount, weapons resisted only at full strength. */
static void dev_affixes_made( CHAR_DATA *mob, int mask, double strength )
{
    const DUNGEON_TUNING *tu = dungeon_tuning_now();
    int i;

    if ( mask & ( 1 << DAFFIX_STRONG ) )
    {
        mob->damage[DICE_BONUS] = sh_int_clamp( (long long) ( mob->damage[DICE_BONUS]
                                  * ( 1.0 + ( tu->affix_strong_dmg - 1.0 ) * strength ) ) );
        mob->damroll = mob->damage[DICE_BONUS];     /* as dev_scale */
    }
    if ( mask & ( 1 << DAFFIX_STONESKIN ) )
    {
        for ( i = 0; i < 4; i++ )
            mob->armor[i] = (int) UMAX( -32000.0, mob->armor[i]
                                        - tu->affix_stone_ac * mob->level * strength );
        if ( tu->affix_stone_resist && strength >= 1.0 )
            SET_BIT( mob->res_flags, RES_WEAPON );
    }
}

static void dev_affix_words( int mask, char *out, size_t size )
{
    int k;

    out[0] = '\0';
    for ( k = 0; k < DAFFIX_N; k++ )
        if ( mask & ( 1 << k ) )
        {
            if ( out[0] != '\0' )
                toc_strlcat( out, ", ", size );
            toc_strlcat( out, daffix_name( k ), size );
        }
    if ( out[0] == '\0' )
        toc_strlcpy( out, "none", size );
}

static void dev_affix_keys( int mask, char *out, size_t size )
{
    int k;

    out[0] = '\0';
    for ( k = 0; k < DAFFIX_N; k++ )
        if ( mask & ( 1 << k ) )
        {
            if ( out[0] != '\0' )
                toc_strlcat( out, ",", size );
            toc_strlcat( out, daffix_key( k ), size );
        }
    if ( out[0] == '\0' )
        toc_strlcpy( out, "-", size );
}

/* `count` distinct affixes drawn from those allowed, as a mask. */
static int dev_roll_affixes( DRNG *r, int count, int allowed )
{
    int mask = 0, pool[DAFFIX_N], n, k;

    while ( count-- > 0 )
    {
        n = 0;
        for ( k = 0; k < DAFFIX_N; k++ )
            if ( ( allowed & ( 1 << k ) ) && !( mask & ( 1 << k ) ) )
                pool[n++] = k;
        if ( n == 0 )
            break;
        mask |= 1 << pool[drng_range( r, 0, n - 1 )];
    }
    return mask;
}

/* One creature of an event: a floor's creature, marked and named. */
static CHAR_DATA *dev_spawn( const DEVENT_FLOOR *fi, int kind, int g, int level,
                             MOB_INDEX_DATA *look, int room, int affixes )
{
    CHAR_DATA *mob;
    char buf[MAX_STRING_LENGTH], plainname[200];
    const char *bare;

    if ( room < 0 || room >= fi->count || fi->room[room] == NULL )
        return NULL;
    mob = dungeon_event_mob( fi->run_id, fi->floor, DROLE_TRASH, level, look, fi->room[room] );
    if ( mob == NULL )
        return NULL;
    mob->dungeon_event = DEV_MAKE( kind, g, affixes );
    /* A copy: the short description is freed as it is replaced. */
    toc_strlcpy( plainname, dev_bare( mob->short_descr ), sizeof(plainname) );
    bare = plainname;
    switch ( kind )
    {
    case DEV_CHAMPION:
    {
        char words[160], desc[MAX_STRING_LENGTH];

        /* "a champion bear", never "a champion champion bear". */
        if ( !str_prefix( "champion ", bare ) )
            bare += 9;
        snprintf( buf, sizeof(buf), "champion %s", mob->name );
        dev_set( &mob->name, buf );
        snprintf( buf, sizeof(buf), "a champion %.200s", bare );
        dev_set( &mob->short_descr, buf );
        snprintf( buf, sizeof(buf), "A champion %.200s stands here with its pack.\n\r", bare );
        dev_set( &mob->long_descr, buf );
        dev_affix_words( affixes, words, sizeof(words) );
        snprintf( desc, sizeof(desc), "One of a champion pack, sharing one power: %s.\n\r%s",
                  words, mob->description != NULL ? mob->description : "" );
        dev_set( &mob->description, desc );
        break;
    }
    case DEV_MINION:
        snprintf( buf, sizeof(buf), "minion %s", mob->name );
        dev_set( &mob->name, buf );
        snprintf( buf, sizeof(buf), "%s follows its leader here.\n\r", mob->short_descr );
        buf[0] = UPPER( buf[0] );
        dev_set( &mob->long_descr, buf );
        break;
    case DEV_PATROL:
        snprintf( buf, sizeof(buf), "patrol %s", mob->name );
        dev_set( &mob->name, buf );
        snprintf( buf, sizeof(buf), "%s is here on patrol.\n\r", mob->short_descr );
        buf[0] = UPPER( buf[0] );
        dev_set( &mob->long_descr, buf );
        break;
    case DEV_WAVE:
        snprintf( buf, sizeof(buf), "%s rises out of the chest's shadow.\n\r", mob->short_descr );
        buf[0] = UPPER( buf[0] );
        dev_set( &mob->long_descr, buf );
        break;
    case DEV_CHALLENGER:
        snprintf( buf, sizeof(buf), "challenger %s", mob->name );
        dev_set( &mob->name, buf );
        snprintf( buf, sizeof(buf), "%s answers the runes' call here.\n\r", mob->short_descr );
        buf[0] = UPPER( buf[0] );
        dev_set( &mob->long_descr, buf );
        break;
    case DEV_MIMIC:
        dev_set( &mob->name, "mimic chest foe" );
        dev_set( &mob->short_descr, "a mimic" );
        dev_set( &mob->long_descr, "A mimic gnashes its lid of a jaw here, all teeth and iron.\n\r" );
        dev_set( &mob->description, "What looked like an old chest has a tongue, and teeth set\n\r"
                 "in its lid.  It has been waiting for somebody greedy.\n\r" );
        break;
    default:
        break;
    }
    if ( affixes != 0 )
        dev_affixes_made( mob, affixes, kind == DEV_ELITE ? dev_tuning()->elite_strength
                                                          : dev_tuning()->lesser );
    return mob;
}

/* ================================================== the names of elites */

static const char *const dev_elite_names[] =
{
    "Vargath", "Selune", "Brannoch", "Ishkar", "Morvayne", "Tolgrim", "Ezrith", "Halvard",
    "Quillon", "Drasque", "Ombrel", "Kestrin", "Yzolde", "Garrow", "Thessaly", "Urvane",
    "Corvath", "Belisande", "Ruukh", "Ansel", "Mirevel", "Skarn", "Odile", "Zephrine"
};
static const char *const dev_elite_titles[] =
{
    "the Flayer", "the Unbowed", "the Gravewalker", "the Hungering", "the Ashen",
    "the Pale", "the Many-Scarred", "the Oathless", "the Grim", "the Hollow-Eyed",
    "the Bonecutter", "the Deathless", "the Venomous", "the Ironhide", "the Lantern-Eater",
    "the Whisperer"
};

/* ============================================================ making */

/* A Normal run (not Hard, no Nightmare tier) with one member in it: no
   ambushes, and every group smaller (owner, Dec 6, 2026: "Just figure out
   why people keep dying so bad and fix that", "maybe no ambushes unless in
   a group?", "or ambushes can happen in hard or nightmare"). Every death
   in Normal since Dec 3 was to two or three creatures at once. A staff
   test run (DUNGEON START TEST) still rolls every event at full size. */
static bool dev_solo_normal( const DEVENT_FLOOR *fi )
{
    CHAR_DATA *who[DUNGEON_MAX_PARTY];

    return !fi->hard && !fi->test && dungeon_run_tier( fi->run_id ) == 0
        && dungeon_event_members( fi->run_id, who, DUNGEON_MAX_PARTY ) <= 1;
}

/* A group's size from its event.size row: for a member alone in Normal
   held to event.size solo, less `less` (an elite counts in his band) --
   its least on floors 1-3, and its most only from floor
   DEV_SOLO_PAIR_FLOOR (owner, Dec 6, 2026: "the 2 creatures should only
   start appearing on floor 4"). One draw either way, so the floor's other
   rolls are unchanged. */
#define DEV_SOLO_PAIR_FLOOR     4

static int dev_size( const DEVENT_FLOOR *fi, DRNG *r, const double *size, int less )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int lo = (int) size[0], hi = (int) size[1];

    if ( dev_solo_normal( fi ) )
    {
        int top = (int) ( fi->floor + 1 >= DEV_SOLO_PAIR_FLOOR ? tu->s_solo[1] : tu->s_solo[0] );

        hi = UMIN( hi, UMAX( 0, top - less ) );
        lo = UMIN( lo, UMAX( 0, (int) tu->s_solo[0] - less ) );
        lo = UMIN( lo, hi );
    }
    return drng_range( r, lo, hi );
}

/* A champion pack; `force` an affix staff named, or -1. */
static void dev_make_pack( const DEVENT_FLOOR *fi, DEV_FLOOR *df, DRNG *r, int room, int force )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int g = dev_group_new( df, DEV_CHAMPION, room ), n, i, level, affix;
    MOB_INDEX_DATA *look;
    char fields[200], keys[80];

    if ( g < 0 )
        return;
    /* A run's first floor meets a smaller pack (owner, 2026-12-04: three
       at full strength nearly killed a well-geared thief on floor 1). */
    if ( fi->floor == 0 )
        n = dev_size( fi, r, tu->s_champion_first, 0 );
    else
        n = dev_size( fi, r, tu->s_champion, 0 );
    level = fi->foe + drng_range( r, -2, 0 );
    look = dungeon_event_look( fi->run_id, r, level );
    /* One affix the pack shares: never the summoner's (four of them). */
    affix = dev_roll_affixes( r, 1, ( ( 1 << DAFFIX_N ) - 1 ) & ~( 1 << DAFFIX_SUMMONER ) );
    if ( force >= 0 && force < DAFFIX_N )
        affix = 1 << force;
    df->group[g].affixes = affix;
    for ( i = 0; i < n; i++ )
        if ( dev_spawn( fi, DEV_CHAMPION, g, level, look, room, affix ) != NULL )
        {
            df->group[g].made++;
        }
    {
        CHAR_DATA *pack[8];
        int k, got = dev_members( fi, g, pack, 8 );

        for ( k = 0; k < got; k++ )
            dev_scale( pack[k], tu->champion_hp, tu->champion_dmg );
    }
    dev_affix_keys( affix, keys, sizeof(keys) );
    snprintf( fields, sizeof(fields), "kind=champion floor=%d room=%d n=%d level=%d affixes=%s",
              fi->floor + 1, fi->room[room]->vnum, df->group[g].made, level, keys );
    dev_row( fi->run_id, fields );
}

static void dev_make_elite( const DEVENT_FLOOR *fi, DEV_FLOOR *df, DRNG *r, int room )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int g = dev_group_new( df, DEV_ELITE, room ), n, i, level, mask;
    MOB_INDEX_DATA *look;
    CHAR_DATA *elite;
    char buf[MAX_STRING_LENGTH], name[96], keys[80], words[160], fields[300];

    if ( g < 0 )
        return;
    level = fi->foe;     /* the floor's top: never above a guardian */
    look = dungeon_event_look( fi->run_id, r, level );
    mask = dev_roll_affixes( r, drng_range( r, (int) tu->elite_affixes[0],
                                            (int) tu->elite_affixes[1] ), ( 1 << DAFFIX_N ) - 1 );
    df->group[g].affixes = mask;
    snprintf( name, sizeof(name), "%s %s",
              dev_elite_names[drng_range( r, 0, (int) ( sizeof(dev_elite_names)
                                                         / sizeof(dev_elite_names[0]) ) - 1 )],
              dev_elite_titles[drng_range( r, 0, (int) ( sizeof(dev_elite_titles)
                                                          / sizeof(dev_elite_titles[0]) ) - 1 )] );
    if ( ( elite = dev_spawn( fi, DEV_ELITE, g, level, look, room, mask ) ) != NULL )
    {
        char bare[200], first[40];

        df->group[g].made++;
        toc_strlcpy( bare, dev_bare( elite->short_descr ), sizeof(bare) );
        dev_scale( elite, tu->elite_hp, tu->elite_dmg );
        one_argument( name, first );
        snprintf( buf, sizeof(buf), "%s elite %s", first, elite->name );
        dev_set( &elite->name, buf );
        snprintf( buf, sizeof(buf), "%s, a rare %.200s, leads a band here.\n\r", name, bare );
        dev_set( &elite->long_descr, buf );
        dev_set( &elite->short_descr, name );
        dev_affix_words( mask, words, sizeof(words) );
        snprintf( buf, sizeof(buf), "A rare elite of the deep: %s.\n\r%s", words,
                  elite->description != NULL ? elite->description : "" );
        dev_set( &elite->description, buf );
    }
    n = dev_size( fi, r, tu->s_elite, 1 );     /* the elite and his band */
    for ( i = 0; i < n; i++ )
    {
        int ml = fi->foe + drng_range( r, -3, -1 );

        if ( dev_spawn( fi, DEV_MINION, g, ml, dungeon_event_look( fi->run_id, r, ml ), room, 0 )
             != NULL )
            df->group[g].made++;
    }
    dev_affix_keys( mask, keys, sizeof(keys) );
    snprintf( fields, sizeof(fields), "kind=elite floor=%d room=%d n=%d level=%d name=%.60s "
              "affixes=%s", fi->floor + 1, fi->room[room]->vnum, df->group[g].made, level, name,
              keys );
    dev_row( fi->run_id, fields );
}

static void dev_make_patrol( const DEVENT_FLOOR *fi, DEV_FLOOR *df, DRNG *r, int room )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int g = dev_group_new( df, DEV_PATROL, room ), n, i, level;
    MOB_INDEX_DATA *look;
    char fields[160];

    if ( g < 0 )
        return;
    n = dev_size( fi, r, tu->s_patrol, 0 );
    level = fi->foe + drng_range( r, -2, 0 );
    look = dungeon_event_look( fi->run_id, r, level );
    for ( i = 0; i < n; i++ )
        if ( dev_spawn( fi, DEV_PATROL, g, level, look, room, 0 ) != NULL )
            df->group[g].made++;
    df->group[g].step = (int) tu->t_patrol;
    snprintf( fields, sizeof(fields), "kind=patrol floor=%d room=%d n=%d level=%d", fi->floor + 1,
              fi->room[room]->vnum, df->group[g].made, level );
    dev_row( fi->run_id, fields );
}

/* A creature of its own template (the runner, the merchant), tagged as an
   add: no experience, no ordinary drop, not counted. */
static CHAR_DATA *dev_own_mob( const DEVENT_FLOOR *fi, int vnum, int kind, int g, int room )
{
    MOB_INDEX_DATA *idx = get_mob_index( vnum );
    CHAR_DATA *mob;

    if ( idx == NULL || room < 0 || fi->room[room] == NULL )
        return NULL;
    mob = create_mobile( idx );
    mob->level = (sh_int) URANGE( 1, fi->foe, LEVEL_HERO + 8 );
    mob->dungeon_tag = dungeon_event_tag( fi->run_id, fi->floor, DROLE_ADD );
    mob->dungeon_event = DEV_MAKE( kind, g, 0 );
    SET_BIT( mob->imm_flags, IMM_SUMMON | IMM_CHARM );
    char_to_room( mob, fi->room[room] );
    return mob;
}

static void dev_make_runner( const DEVENT_FLOOR *fi, DEV_FLOOR *df, int room )
{
    int g = dev_group_new( df, DEV_RUNNER, room );
    CHAR_DATA *mob;
    char fields[160];

    if ( g < 0 || ( mob = dev_own_mob( fi, MOB_VNUM_DEVENT_RUNNER, DEV_RUNNER, g, room ) ) == NULL )
        return;
    mob->max_hit = (int) URANGE( 10.0, (double) dummy_typical_hp( mob->level ) * 0.8
                                 * dev_tuning()->runner_hp
                                 * dscale_level_taper( mob->level, DROLE_TRASH ),
                                 (double) POOL_MAX );
    mob->hit = mob->max_hit;
    mob->armor[0] = mob->armor[1] = mob->armor[2] = mob->armor[3] = 100 - 6 * mob->level;
    df->group[g].made = 1;
    snprintf( fields, sizeof(fields), "kind=runner floor=%d room=%d level=%d hp=%d", fi->floor + 1,
              fi->room[room]->vnum, mob->level, mob->max_hit );
    dev_row( fi->run_id, fields );
}

/* A consumable for the merchant's pack: a healing draught by level, a
   draught of second wind, a scroll of plain sight or a draught of iron
   skin, priced at `price` kills' worth of the floor. */
static OBJ_DATA *dev_consumable( int what, int level, double price )
{
    static const char *const spell[] = { NULL, "refresh", "identify", "stone skin" };
    static const char *const names[] =
        { NULL, "a draught of second wind", "a scroll of plain sight", "a draught of iron skin" };
    static const char *const keys[] =
        { NULL, "draught potion second wind", "scroll plain sight", "draught potion iron skin" };
    OBJ_INDEX_DATA *p;
    OBJ_DATA *obj;
    const char *sp, *nm, *ky;
    char buf[160];
    int sn;

    if ( what == 0 )
    {
        sp = level < 15 ? "cure light" : level < 30 ? "cure serious"
           : level < 45 ? "cure critical" : "heal";
        nm = level < 15 ? "a pale healing draught" : level < 30 ? "a healing draught"
           : level < 45 ? "a strong healing draught" : "a draught of deep healing";
        ky = "draught potion healing";
    }
    else
    {
        what = URANGE( 1, what, 3 );
        sp = spell[what];
        nm = names[what];
        ky = keys[what];
    }
    if ( ( sn = skill_lookup( sp ) ) <= 0
    ||   ( p = get_obj_index( what == 2 ? OBJ_VNUM_DUNGEON_SCROLL : OBJ_VNUM_DUNGEON_POTION ) )
         == NULL )
        return NULL;
    obj = create_object( p, -UMAX( 1, level ) );
    obj->level = (sh_int) URANGE( 1, level, LEVEL_HERO + 8 );
    obj->value[0] = URANGE( 1, level, LEVEL_HERO + 8 );
    obj->value[1] = sn;
    obj->value[2] = -1;
    obj->value[3] = -1;
    obj->value[4] = what == 0 ? DRAUGHT_HEAL : 0;
    dev_set( &obj->name, ky );
    dev_set( &obj->short_descr, nm );
    snprintf( buf, sizeof(buf), "%s lies here.", nm );
    buf[0] = UPPER( buf[0] );
    dev_set( &obj->description, buf );
    obj->cost = (int) URANGE( 1.0, (double) black_market_kill_value( URANGE( 1, level, 60 ) )
                              * price, (double) INT_MAX / 4 );
    return obj;
}

static void dev_make_merchant( const DEVENT_FLOOR *fi, DEV_FLOOR *df, DRNG *r, int room )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int g = dev_group_new( df, DEV_MERCHANT, room ), n, i;
    CHAR_DATA *mob;
    char fields[160];

    if ( g < 0 || ( mob = dev_own_mob( fi, MOB_VNUM_DEVENT_MERCHANT, DEV_MERCHANT, g, room ) )
                  == NULL )
        return;
    df->group[g].made = 1;
    /* A healing draught always, then what the pack happens to hold. Their
       level is the party's (the floor's) less five, so everyone in the
       band may buy. */
    n = drng_range( r, (int) tu->s_merchant[0], (int) tu->s_merchant[1] );
    for ( i = 0; i < n; i++ )
    {
        OBJ_DATA *obj = dev_consumable( i == 0 ? 0 : drng_range( r, 0, 3 ),
                                        UMAX( 1, fi->level - 5 ), tu->r_price );

        if ( obj != NULL )
        {
            obj_to_char( obj, mob );
            obj->dungeon_spill = true;  /* stock, not a player's: goes with the floor */
        }
    }
    snprintf( fields, sizeof(fields), "kind=merchant floor=%d room=%d stock=%d", fi->floor + 1,
              fi->room[room]->vnum, n );
    dev_row( fi->run_id, fields );
}

static OBJ_DATA *dev_object( int vnum, int level, ROOM_INDEX_DATA *room )
{
    OBJ_INDEX_DATA *p = get_obj_index( vnum );
    OBJ_DATA *obj;

    if ( p == NULL || room == NULL )
        return NULL;
    obj = create_object( p, -UMAX( 1, level ) );
    obj_to_room( obj, room );
    return obj;
}

static void dev_make_chest( const DEVENT_FLOOR *fi, DEV_FLOOR *df, DRNG *r, int room, int kind )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int roll, g;
    char fields[160];

    if ( kind == 0 )
    {
        roll = drng_range( r, 1, 100 );
        kind = roll <= (int) tu->chest_mimic ? DEVG_MIMIC
             : roll <= (int) ( tu->chest_mimic + tu->chest_cursed ) ? DEVG_CURSED : DEVG_CHEST;
    }
    if ( ( g = dev_group_new( df, kind, room ) ) < 0 )
        return;
    dev_object( kind == DEVG_MIMIC ? OBJ_VNUM_DEVENT_MIMIC : kind == DEVG_CURSED
                ? OBJ_VNUM_DEVENT_CURSED : OBJ_VNUM_DEVENT_CHEST, fi->level, fi->room[room] );
    snprintf( fields, sizeof(fields), "kind=%s floor=%d room=%d", kind == DEVG_MIMIC ? "mimic-chest"
              : kind == DEVG_CURSED ? "cursed-chest" : "chest", fi->floor + 1, fi->room[room]->vnum );
    dev_row( fi->run_id, fields );
}

/* ---------------------------------------------------------- lore books */

#define DEV_LORE_MAX   96
typedef struct dev_lore
{
    char key[DTHEME_KEY];
    char *text;
} DEV_LORE;

static DEV_LORE dev_lore[DEV_LORE_MAX];
static int dev_nlore = -1;

/* area/dungeon/lore.dat, read at the first book: "#<theme key>" (or
   "#any") begins a theme's pages; a page is the lines up to one holding
   only "~". Boot-long strings: never freed. */
static void dev_lore_load( void )
{
    FILE *fp;
    char line[256], key[DTHEME_KEY] = "any", page[2048];

    dev_nlore = 0;
    page[0] = '\0';
    if ( ( fp = fopen( DEVENT_LORE_FILE, "r" ) ) == NULL )
    {
        bug( "dungeon events: no lore file.", 0 );
        return;
    }
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        size_t len = strlen( line );

        while ( len > 0 && ( line[len - 1] == '\n' || line[len - 1] == '\r' ) )
            line[--len] = '\0';
        if ( line[0] == '#' && line[1] != ' ' && line[1] != '\0' )
        {
            if ( strlen( line + 1 ) < sizeof(key) )
                toc_strlcpy( key, line + 1, sizeof(key) );
            page[0] = '\0';
            continue;
        }
        if ( line[0] == '#' )
            continue;       /* a comment */
        if ( !strcmp( line, "~" ) )
        {
            if ( page[0] != '\0' && dev_nlore < DEV_LORE_MAX )
            {
                toc_strlcpy( dev_lore[dev_nlore].key, key, sizeof(dev_lore[dev_nlore].key) );
                dev_lore[dev_nlore].text = str_dup( page );
                dev_nlore++;
            }
            page[0] = '\0';
            continue;
        }
        if ( line[0] == '\0' && page[0] == '\0' )
            continue;
        toc_strlcat( page, line, sizeof(page) );
        toc_strlcat( page, "\n\r", sizeof(page) );
    }
    fclose( fp );
}

/* A page for a theme: its own first, then any theme's. */
static const char *dev_lore_page( const char *theme, DRNG *r )
{
    int own[DEV_LORE_MAX], any[DEV_LORE_MAX], nown = 0, nany = 0, i;

    if ( dev_nlore < 0 )
        dev_lore_load();
    for ( i = 0; i < dev_nlore; i++ )
    {
        if ( !strcmp( dev_lore[i].key, theme ) )
            own[nown++] = i;
        else if ( !strcmp( dev_lore[i].key, "any" ) )
            any[nany++] = i;
    }
    if ( nown > 0 && ( nany == 0 || drng_range( r, 1, 3 ) > 1 ) )
        return dev_lore[own[drng_range( r, 0, nown - 1 )]].text;
    if ( nany > 0 )
        return dev_lore[any[drng_range( r, 0, nany - 1 )]].text;
    return "The pages have rotted past reading.\n\r";
}

/* A lore book's margin: who holds the way on, and the first step towards
   it from the book's own room (owner, Dec 3, 2026: "make them have a
   hint or something"). The floor's walk, as DUNGEON's (compass ways, no
   secret ones); the keeper read from the room it stands in, so a named
   guardian or boss is named as the room shows it. Empty if none. */
static void dev_lore_hint( const DEVENT_FLOOR *fi, int from, char *buf, size_t size )
{
    int dist[DLAYOUT_MAX_ROOMS], step[DLAYOUT_MAX_ROOMS], queue[DLAYOUT_MAX_ROOMS];
    int head = 0, tail = 0, i, d, j, n = -1, first = -1;
    bool last = fi->floor >= fi->floors - 1;
    const char *keeper = NULL;
    CHAR_DATA *mob;

    buf[0] = '\0';
    if ( from < 0 || fi->stairs < 0 || fi->stairs >= fi->count || fi->room[fi->stairs] == NULL )
        return;
    for ( i = 0; i < fi->count; i++ )
        dist[i] = -1;
    dist[from] = 0;
    step[from] = -1;
    queue[tail++] = from;
    while ( head < tail )
    {
        i = queue[head++];
        if ( i == fi->stairs )
        {
            n = dist[i];
            first = step[i];
            break;
        }
        for ( d = 0; d < 4; d++ )
        {
            const EXIT_DATA *ex = fi->room[i] != NULL ? fi->room[i]->exit[d] : NULL;

            if ( ex == NULL || ex->u1.to_room == NULL || IS_SET(ex->exit_info, EX_SECRET)
            ||   ( j = dev_room_index( fi, ex->u1.to_room ) ) < 0 || dist[j] >= 0 )
                continue;
            dist[j] = dist[i] + 1;
            step[j] = i == from ? d : step[i];
            queue[tail++] = j;
        }
    }
    for ( mob = fi->room[fi->stairs]->people; mob != NULL; mob = mob->next_in_room )
        if ( IS_NPC(mob) && mob->dungeon_tag != 0
        &&   ( last ? !dungeon_guardian_mob( mob ) : dungeon_guardian_mob( mob ) ) )
        {
            keeper = mob->short_descr;
            break;
        }
    if ( n < 0 )
        return;
    if ( last )
    {
        if ( n == 0 )
            snprintf( buf, size, "\"%s waits right here, at the bottom of it all.\"",
                      keeper != NULL ? keeper : "The last of them" );
        else
            snprintf( buf, size, "\"%s waits at the bottom of it all.  From this page go %s: "
                      "%d room%s on.  Go carefully.\"", keeper != NULL ? keeper : "The last of them",
                      first >= 0 ? dir_name[first] : "on", n, n == 1 ? "" : "s" );
    }
    else if ( n == 0 )
        snprintf( buf, size, "\"%s holds the stair down, and it is right here.\"",
                  keeper != NULL ? keeper : "Its guardian" );
    else
        snprintf( buf, size, "\"%s holds the stair down.  From this page go %s: it is %d "
                  "room%s on.\"", keeper != NULL ? keeper : "Its guardian",
                  first >= 0 ? dir_name[first] : "on", n, n == 1 ? "" : "s" );
}

static void dev_make_lore( const DEVENT_FLOOR *fi, DEV_FLOOR *df, DRNG *r, int room )
{
    OBJ_DATA *book = dev_object( OBJ_VNUM_DEVENT_LORE, fi->level, fi->room[room] );
    EXTRA_DESCR_DATA *ed;
    char fields[120], hint[400], text[MAX_STRING_LENGTH];
    const char *page;

    if ( book == NULL )
        return;
    dev_group_new( df, DEVG_LORE, room );
    ed = extra_descr_new();
    ed->keyword = str_dup( "book lore crumbling pages" );
    page = dev_lore_page( fi->theme, r );
    dev_lore_hint( fi, room, hint, sizeof(hint) );
    if ( hint[0] != '\0' )
    {
        size_t len = strlen( page );

        snprintf( text, sizeof(text), "%s%s\n\rScrawled in the margin, in a hurried hand:\n\r"
                  "  %s\n\r", page, len > 0 && page[len - 1] == '\n' ? "" : "\n\r", hint );
        ed->description = str_dup( text );
    }
    else
        ed->description = str_dup( page );
    ed->next = book->extra_descr;
    book->extra_descr = ed;
    snprintf( fields, sizeof(fields), "kind=lore floor=%d room=%d", fi->floor + 1,
              fi->room[room]->vnum );
    dev_row( fi->run_id, fields );
}

static void dev_make_runes( const DEVENT_FLOOR *fi, DEV_FLOOR *df, int room )
{
    char fields[120];

    if ( dev_group_new( df, DEVG_RUNES, room ) < 0 )
        return;
    dev_object( OBJ_VNUM_DEVENT_RUNES, fi->level, fi->room[room] );
    snprintf( fields, sizeof(fields), "kind=challenge floor=%d room=%d", fi->floor + 1,
              fi->room[room]->vnum );
    dev_row( fi->run_id, fields );
}

static int dev_shrine_kind( const DEVENT_TUNING *tu, DRNG *r )
{
    double sum = 0.0, at;
    int k;

    for ( k = 0; k < DBLESS_N; k++ )
        sum += tu->w_bless[k];
    if ( sum <= 0.0 )
        return DBLESS_BLESS;
    at = drng_range( r, 0, 999999 ) / 1000000.0 * sum;
    for ( k = 0; k < DBLESS_N; k++ )
    {
        if ( at < tu->w_bless[k] )
            return k;
        at -= tu->w_bless[k];
    }
    return DBLESS_BLESS;
}

static void dev_shrine_set( OBJ_DATA *shrine, int kind )
{
    static const char *const glow[DBLESS_N] =
    {
        "A shrine of pale stone glows faintly here.",
        "A shrine of pale stone flickers with a quick silver light here.",
        "A shrine of pale stone glows a steady blue here.",
        "A shrine of pale stone glows a deep, angry red here.",
        "A shrine of pale stone glitters with gold light here."
    };

    kind = URANGE( 0, kind, DBLESS_N - 1 );
    shrine->value[1] = kind;
    dev_set( &shrine->description, glow[kind] );
}

/* Boot: champion packs and rare elites exist, so the Warden may set the
   "slay N champions or elites" bounty (dungeon_renown.c). */
void dungeon_events_boot( void )
{
    dungeon_renown_enable_elites();
}

/* Each member of the run inside it gets a champion's or an elite's kill
   towards that bounty (as dungeon.c's own renown line does for the rest;
   never in a staff test run). */
static void dev_bounty_kill( const DEVENT_FLOOR *fi )
{
    CHAR_DATA *who[DUNGEON_MAX_PARTY];
    int n, i;

    if ( fi->test )
        return;
    n = dungeon_event_members( fi->run_id, who, DUNGEON_MAX_PARTY );
    for ( i = 0; i < n; i++ )
        dungeon_renown_kill( who[i], DRENOWN_KILL_ELITE );
}

/* =================================================== a floor is made */

void dungeon_events_floor_made( int run_id, int f )
{
    const DEVENT_TUNING *tu = dev_tuning();
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    DRNG r;
    uint32_t used = 0;
    int i, room, n, dist[DLAYOUT_MAX_ROOMS];
    bool solo;

    if ( !dungeon_event_floor( run_id, f, &fi ) || ( df = dev_floor_of( &fi, true ) ) == NULL )
        return;
    drng_seed( &r, fi.seed, DEVENT_STREAM, (uint32_t) f );

    /* Shrines' blessings first: they move no room. */
    for ( i = 0; i < fi.count; i++ )
        if ( fi.feature[i] == DFEAT_SHRINE && fi.room[i] != NULL )
        {
            OBJ_DATA *obj;

            for ( obj = fi.room[i]->contents; obj != NULL; obj = obj->next_content )
                if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_SHRINE )
                {
                    dev_shrine_set( obj, dev_shrine_kind( tu, &r ) );
                    break;
                }
        }
    /* Each event's chance in its order, from the seed: the same seed and
       tuning give the same events. */
    if ( drng_range( &r, 1, 100 ) <= tu->champion && ( room = dev_pick_room( &fi, &r, &used, false ) ) >= 0 )
        dev_make_pack( &fi, df, &r, room, -1 );
    if ( drng_range( &r, 1, 100 ) <= tu->elite && ( room = dev_pick_room( &fi, &r, &used, false ) ) >= 0 )
        dev_make_elite( &fi, df, &r, room );
    if ( drng_range( &r, 1, 100 ) <= tu->patrol && ( room = dev_pick_room( &fi, &r, &used, false ) ) >= 0 )
        dev_make_patrol( &fi, df, &r, room );
    if ( drng_range( &r, 1, 100 ) <= tu->runner && ( room = dev_pick_room( &fi, &r, &used, false ) ) >= 0 )
        dev_make_runner( &fi, df, room );
    if ( drng_range( &r, 1, 100 ) <= tu->merchant && ( room = dev_pick_room( &fi, &r, &used, false ) ) >= 0 )
        dev_make_merchant( &fi, df, &r, room );
    if ( drng_range( &r, 1, 100 ) <= tu->challenge && ( room = dev_pick_room( &fi, &r, &used, true ) ) >= 0 )
        dev_make_runes( &fi, df, room );
    if ( drng_range( &r, 1, 100 ) <= tu->lore && ( room = dev_pick_room( &fi, &r, &used, true ) ) >= 0 )
        dev_make_lore( &fi, df, &r, room );
    if ( drng_range( &r, 1, 100 ) <= tu->chest && ( room = dev_pick_room( &fi, &r, &used, true ) ) >= 0 )
        dev_make_chest( &fi, df, &r, room, 0 );

    /* Ambushes and corridor traps: ordinary rooms nothing else took, a
       trap only in a corridor (two ways), each at its chance, up to the
       most a floor has. No ambush within event.room ambush_near steps of
       the entry (owner, Dec 5, 2026: a solo level 51 thief met four
       ambushers in his run's first seconds, and Hermie had to come). */
    dev_steps( &fi, dist );
    n = 0;
    solo = dev_solo_normal( &fi );  /* Normal alone: none (Dec 6, 2026); the draws still made */
    for ( i = 0; i < fi.count; i++ )
        if ( drng_range( &r, 1, 100 ) <= tu->ambush && n < (int) tu->ambush_max
        &&   dev_plain_room( &fi, i ) && !( used & ( 1u << i ) )
        &&   dist[i] > (int) tu->ambush_near && !solo )
        {
            df->ambush |= 1u << i;
            used |= 1u << i;
            n++;
        }
    n = 0;
    for ( i = 0; i < fi.count; i++ )
    {
        int kind = drng_range( &r, DTRAP_DART, DTRAP_ALARM );

        if ( drng_range( &r, 1, 100 ) <= tu->trap && n < (int) tu->trap_max
        &&   dev_plain_room( &fi, i ) && !( used & ( 1u << i ) ) && dev_ways( &fi, i ) == 2 )
        {
            df->trap |= 1u << i;
            df->trap_kind[i] = (unsigned char) kind;
            used |= 1u << i;
            n++;
        }
    }
    if ( df->ambush != 0 || df->trap != 0 )
    {
        char fields[160];

        snprintf( fields, sizeof(fields), "kind=rooms floor=%d ambushes=%d traps=%d", f + 1,
                  dev_bits( df->ambush ), dev_bits( df->trap ) );
        dev_row( run_id, fields );
    }
}

void dungeon_events_floor_freed( int run_id, int f )
{
    int s;

    if ( f < 0 || f >= DUNGEON_MAX_FLOORS )
        return;
    for ( s = 0; s < DUNGEON_MAX_RUNS; s++ )
        if ( dev_floors[s][f].used && dev_floors[s][f].run_id == run_id )
            memset( &dev_floors[s][f], 0, sizeof(dev_floors[s][f]) );
}

void dungeon_events_cleared( int run_id, int f )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;

    if ( !dungeon_event_floor( run_id, f, &fi ) || ( df = dev_floor_of( &fi, false ) ) == NULL )
        return;
    df->ambush = 0;
    df->trap = 0;
}

/* ============================================================ rewards */

/* Coin worth `kills` kills at a level, in silver as a vault's is. */
static void dev_coin( CHAR_DATA *to_char, OBJ_DATA *to_obj, int level, double kills )
{
    double copper = (double) black_market_kill_value( URANGE( 1, level, 60 ) ) * kills;
    OBJ_DATA *coins;

    if ( kills <= 0.0 || copper <= 0.0 )
        return;
    /* In the largest coin that counts it (dungeon.c), not silver capped
       at 100000: a level 50+ kill is worth more than that alone. */
    if ( ( coins = dungeon_coin_object( (long) UMIN( copper, 1e15 ) ) ) == NULL )
        coins = create_money( 1, TYPE_SILVER );
    if ( to_char != NULL )
        obj_to_char( coins, to_char );
    else if ( to_obj != NULL )
        obj_to_obj( coins, to_obj );
    else
        extract_obj( coins );
}

/* Everyone of the run in a room, for an achievement of being in at it. */
static void dev_witnesses( const DEVENT_FLOOR *fi, ROOM_INDEX_DATA *room, int event )
{
    CHAR_DATA *rch;

    if ( room == NULL )
        return;
    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( !IS_NPC(rch) && dungeon_event_member( fi->run_id, rch ) )
            achievement_record_event( rch, (achievement_event_type) event, true );
}

/* A drop for each member of the run in the room, into a container. */
static int dev_member_drops( const DEVENT_FLOOR *fi, ROOM_INDEX_DATA *room, int source,
                             OBJ_DATA *into )
{
    CHAR_DATA *who[DUNGEON_MAX_PARTY];
    int n = dungeon_event_members( fi->run_id, who, DUNGEON_MAX_PARTY ), i, given = 0;

    for ( i = 0; i < n; i++ )
        if ( who[i]->in_room == room )
        {
            dungeon_drop( who[i], who[i]->level, fi->level, source, NULL, into );
            given++;
        }
    return given;
}

static OBJ_DATA *dev_find_obj( ROOM_INDEX_DATA *room, int vnum )
{
    OBJ_DATA *obj;

    if ( room == NULL )
        return NULL;
    for ( obj = room->contents; obj != NULL; obj = obj->next_content )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return obj;
    return NULL;
}

/* A fortune shrine's favour (DUNGEON SHRINE): coin on every kill until a
   round. */
static bool dev_fortunate( const DEVENT_FLOOR *fi, CHAR_DATA *ch )
{
    const DEV_FORTUNE *df;
    int serial = player_serial( ch ), i;

    if ( fi->slot < 0 || fi->slot >= DUNGEON_MAX_RUNS || serial <= 0 )
        return false;
    df = &dev_fortunes[fi->slot];
    if ( df->run_id != fi->run_id )
        return false;
    for ( i = 0; i < DUNGEON_MAX_PARTY; i++ )
        if ( df->serial[i] == serial && df->until[i] > dev_round )
            return true;
    return false;
}

static long dev_fortune_left( const DEVENT_FLOOR *fi, CHAR_DATA *ch )
{
    const DEV_FORTUNE *df;
    int serial = player_serial( ch ), i;

    if ( fi->slot < 0 || fi->slot >= DUNGEON_MAX_RUNS || serial <= 0 )
        return 0;
    df = &dev_fortunes[fi->slot];
    if ( df->run_id != fi->run_id )
        return 0;
    for ( i = 0; i < DUNGEON_MAX_PARTY; i++ )
        if ( df->serial[i] == serial && df->until[i] > dev_round )
            return df->until[i] - dev_round;
    return 0;
}

static void dev_wave_won( const DEVENT_FLOOR *fi, DEV_FLOOR *df, int g )
{
    DEV_GROUP *gr = &df->group[g];
    ROOM_INDEX_DATA *room = fi->room[gr->room];
    OBJ_DATA *chest = dev_find_obj( room, OBJ_VNUM_DEVENT_CURSED );
    char fields[160];
    int given = 0;

    gr->state = DEVS_DONE;
    if ( chest == NULL )
        return;
    given = dev_member_drops( fi, room, DLOOT_MINI, chest );
    dev_coin( NULL, chest, fi->level, dev_tuning()->r_chest * 2.0 );
    REMOVE_BIT( chest->value[1], CONT_CLOSED );
    dev_tell_room( room, "{0CThe curse breaks, and the lid of $p falls open.{00", chest );
    snprintf( fields, sizeof(fields), "kind=cursed-chest action=won floor=%d room=%d drops=%d",
              fi->floor + 1, room->vnum, given );
    dev_row( fi->run_id, fields );
}

static void dev_challenge_won( const DEVENT_FLOOR *fi, DEV_FLOOR *df, int g )
{
    DEV_GROUP *gr = &df->group[g];
    ROOM_INDEX_DATA *room = fi->room[gr->room];
    OBJ_DATA *prize;
    char fields[160];
    int given = 0;

    gr->state = DEVS_DONE;
    if ( ( prize = dev_object( OBJ_VNUM_DEVENT_PRIZE, fi->level, room ) ) != NULL )
    {
        given = dev_member_drops( fi, room, DLOOT_VAULT, prize );
        dev_coin( NULL, prize, fi->level, dev_tuning()->r_challenge );
        dev_tell_room( room, "{0CThe runes blaze and go quiet: the challenge is won, and $p "
                       "rises from the floor.{00", prize );
    }
    snprintf( fields, sizeof(fields), "kind=challenge action=won floor=%d room=%d rounds_left=%d "
              "drops=%d", fi->floor + 1, room->vnum, gr->clock, given );
    dev_row( fi->run_id, fields );
}

void dungeon_events_death( CHAR_DATA *victim, CHAR_DATA *receiver, int run_id, int f )
{
    const DEVENT_TUNING *tu;
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    CHAR_DATA *left[2];
    char fields[240];
    int ev, kind, g, serial;
    bool pc = receiver != NULL && !IS_NPC(receiver);
    /* A find for a player's kill; staff's (DUNGEON CLEAR, SLAY) earns none,
       as a staff kill pays no experience. */
    bool finds = pc && !is_staff( receiver );

    if ( victim == NULL || !IS_NPC(victim) || !dungeon_event_floor( run_id, f, &fi ) )
        return;
    tu = dev_tuning();
    serial = pc && !is_staff( receiver ) ? player_serial( receiver ) : 0;
    if ( pc && tu->fortune_kills > 0.0 && dev_fortunate( &fi, receiver ) )
    {
        dev_coin( victim, NULL, fi.level, tu->fortune_kills );
        snprintf( fields, sizeof(fields), "kind=fortune action=coin floor=%d member=%d", f + 1,
                  serial );
        dev_row( run_id, fields );
    }
    if ( ( ev = victim->dungeon_event ) == 0 )
        return;
    victim->dungeon_event = 0;          /* counted once */
    kind = DEV_KIND( ev );
    g = DEV_GROUP( ev );
    df = dev_floor_of( &fi, false );
    if ( df != NULL && g >= df->ngroups )
        df = NULL;
    dungeon_loot_context( run_id, f + 1, fi.name );
    switch ( kind )
    {
    case DEV_CHAMPION:
        dev_bounty_kill( &fi );
        if ( finds && number_range( 1, 100 ) <= (int) tu->r_champion )
            dungeon_drop( receiver, receiver->level, fi.level, DLOOT_MINI, victim, NULL );
        if ( df != NULL && dev_members( &fi, g, left, 1 ) == 0 && df->group[g].state != DEVS_DONE )
        {
            df->group[g].state = DEVS_DONE;
            dev_witnesses( &fi, victim->in_room, ACHIEVEMENT_EVENT_DUNGEON_CHAMPIONS );
            snprintf( fields, sizeof(fields), "kind=champion action=slain floor=%d killer=%d",
                      f + 1, serial );
            dev_row( run_id, fields );
        }
        break;
    case DEV_ELITE:
        dev_bounty_kill( &fi );
        if ( finds )
            dungeon_drop( receiver, receiver->level, fi.level, DLOOT_MINI, victim, NULL );
        dev_coin( victim, NULL, fi.level, tu->r_chest );
        dev_witnesses( &fi, victim->in_room, ACHIEVEMENT_EVENT_DUNGEON_ELITE );
        snprintf( fields, sizeof(fields), "kind=elite action=slain floor=%d killer=%d", f + 1,
                  serial );
        dev_row( run_id, fields );
        break;
    case DEV_MIMIC:
        if ( finds )
            dungeon_drop( receiver, receiver->level, fi.level, DLOOT_VAULT, victim, NULL );
        dev_coin( victim, NULL, fi.level, tu->r_mimic );
        dev_witnesses( &fi, victim->in_room, ACHIEVEMENT_EVENT_DUNGEON_MIMIC );
        snprintf( fields, sizeof(fields), "kind=mimic action=slain floor=%d killer=%d", f + 1,
                  serial );
        dev_row( run_id, fields );
        break;
    case DEV_RUNNER:
        act( "{0C$n's sack bursts as $e falls, and treasure spills everywhere!{00", victim, NULL,
             NULL, TO_ROOM );
        dev_coin( victim, NULL, fi.level, tu->r_runner );
        if ( finds )
        {
            dungeon_drop( receiver, receiver->level, fi.level, DLOOT_MINI, victim, NULL );
            dungeon_drop( receiver, receiver->level, fi.level, DLOOT_MINI, victim, NULL );
        }
        if ( df != NULL )
            df->group[g].state = DEVS_DONE;
        dev_witnesses( &fi, victim->in_room, ACHIEVEMENT_EVENT_DUNGEON_RUNNER );
        snprintf( fields, sizeof(fields), "kind=runner action=slain floor=%d killer=%d", f + 1,
                  serial );
        dev_row( run_id, fields );
        break;
    case DEV_WAVE:
        if ( df != NULL && df->group[g].state == DEVS_RUNNING && dev_members( &fi, g, left, 1 ) == 0 )
            dev_wave_won( &fi, df, g );
        break;
    case DEV_CHALLENGER:
        if ( df != NULL && df->group[g].state == DEVS_RUNNING && dev_members( &fi, g, left, 1 ) == 0 )
            dev_challenge_won( &fi, df, g );
        break;
    case DEV_MERCHANT:
        if ( df != NULL )
            df->group[g].state = DEVS_DONE;
        snprintf( fields, sizeof(fields), "kind=merchant action=slain floor=%d", f + 1 );
        dev_row( run_id, fields );
        break;
    default:
        break;
    }
    dungeon_loot_context( 0, 0, NULL );
}

/* ================================================== rounds and fights */

void dungeon_events_fight_round( CHAR_DATA *ch )
{
    int mask, affix[DAFFIX_N], n = 0, k;
    const DEVENT_TUNING *tu;

    if ( !dev_is_event( ch ) || ( mask = DEV_AFFIXES( ch->dungeon_event ) ) == 0
    ||   ch->fighting == NULL )
        return;
    tu = dev_tuning();
    for ( k = 0; k < DAFFIX_N; k++ )
        if ( mask & ( 1 << k ) )
            affix[n++] = k;
    dungeon_event_affixes( ch, affix, n, (int) ( dev_round % 1000000L ),
                           DEV_KIND( ch->dungeon_event ) == DEV_ELITE ? tu->elite_strength
                                                                     : tu->lesser );
}

/* A group's creatures moved together to room `to` through `door`. */
static void dev_move_group( const DEVENT_FLOOR *fi, CHAR_DATA **m, int n, int door, int to,
                            const char *leave, const char *arrive )
{
    int i;

    act( leave, m[0], NULL, dir_name[door], TO_ROOM );
    for ( i = 0; i < n; i++ )
    {
        if ( m[i]->fighting != NULL )
            stop_fighting( m[i], true );
        char_from_room( m[i] );
        char_to_room( m[i], fi->room[to] );
    }
    act( arrive, m[0], NULL, NULL, TO_ROOM );
}

static void dev_patrol_round( const DEVENT_FLOOR *fi, DEV_GROUP *gr, int g )
{
    CHAR_DATA *m[8];
    int n, i, from, to, door;

    if ( gr->state == DEVS_DONE )
        return;
    if ( --gr->step > 0 )
        return;
    gr->step = (int) dev_tuning()->t_patrol;
    if ( ( n = dev_members( fi, g, m, 8 ) ) == 0 )
    {
        gr->state = DEVS_DONE;
        return;
    }
    /* Together, out of a fight, and never away from a member of the run:
       they stay and fight. */
    for ( i = 0; i < n; i++ )
        if ( m[i]->in_room != m[0]->in_room || m[i]->fighting != NULL
        ||   m[i]->position < POS_STANDING )
            return;
    if ( dev_member_here( fi, m[0]->in_room )
    ||   ( from = dev_room_index( fi, m[0]->in_room ) ) < 0
    ||   ( door = dev_way_out( fi, from, &to ) ) < 0 )
        return;
    dev_move_group( fi, m, n, door, to, n > 1 ? "$n leads a patrol off $T." : "$n moves off $T.",
                    n > 1 ? "$n arrives at the head of a patrol." : "$n arrives on patrol." );
}

/* The runner or the merchant, seen by a member for the first time. */
static void dev_noticed( const DEVENT_FLOOR *fi, DEV_GROUP *gr, CHAR_DATA *mob )
{
    const DEVENT_TUNING *tu = dev_tuning();
    char fields[120];

    gr->state = DEVS_RUNNING;
    if ( gr->kind == DEV_RUNNER )
    {
        gr->clock = (int) tu->t_runner;
        act( "{0C$n squeals and clutches its sack: it will not stay long!{00", mob, NULL, NULL,
             TO_ROOM );
    }
    else
    {
        gr->clock = (int) tu->t_merchant;
        act( "$n says, 'Wares for the brave, and not for long!  LIST and BUY, quickly now.'", mob,
             NULL, NULL, TO_ROOM );
    }
    snprintf( fields, sizeof(fields), "kind=%s action=seen floor=%d room=%d", dev_kind_word[gr->kind],
              fi->floor + 1, mob->in_room != NULL ? mob->in_room->vnum : 0 );
    dev_row( fi->run_id, fields );
}

static void dev_runner_round( const DEVENT_FLOOR *fi, DEV_GROUP *gr, int g )
{
    CHAR_DATA *m[1], *mob;
    char fields[120];
    int from, to, door;

    if ( gr->state == DEVS_DONE )
        return;
    if ( dev_members( fi, g, m, 1 ) == 0 )
    {
        gr->state = DEVS_DONE;
        return;
    }
    mob = m[0];
    if ( gr->state == DEVS_WAITING )
    {
        if ( mob->fighting != NULL || dev_member_here( fi, mob->in_room ) )
            dev_noticed( fi, gr, mob );
        return;
    }
    if ( --gr->clock <= 0 )
    {
        act( "{0C$n dives into a crack in the stone and is gone, sack and all.{00", mob, NULL, NULL,
             TO_ROOM );
        snprintf( fields, sizeof(fields), "kind=runner action=escaped floor=%d room=%d",
                  fi->floor + 1, mob->in_room != NULL ? mob->in_room->vnum : 0 );
        dev_row( fi->run_id, fields );
        gr->state = DEVS_DONE;
        extract_char( mob, true );
        return;
    }
    /* Struck, it always runs (as the world's goblin does); only watched,
       half the time. */
    if ( ( mob->fighting != NULL || ( dev_member_here( fi, mob->in_room )
                                      && number_percent() <= 50 ) )
    &&   ( from = dev_room_index( fi, mob->in_room ) ) >= 0
    &&   ( door = dev_way_out( fi, from, &to ) ) >= 0 )
    {
        dev_move_group( fi, m, 1, door, to, "{0C$n bolts $T, its sack clinking!{00",
                        "$n scrambles in, clutching a bulging sack." );
        snprintf( fields, sizeof(fields), "kind=runner action=fled floor=%d room=%d",
                  fi->floor + 1, fi->room[to]->vnum );
        dev_row( fi->run_id, fields );
    }
}

static void dev_merchant_round( const DEVENT_FLOOR *fi, DEV_GROUP *gr, int g )
{
    CHAR_DATA *m[1];
    char fields[120];

    if ( gr->state == DEVS_DONE )
        return;
    if ( dev_members( fi, g, m, 1 ) == 0 )
    {
        gr->state = DEVS_DONE;
        return;
    }
    if ( gr->state == DEVS_WAITING )
    {
        if ( dev_member_here( fi, m[0]->in_room ) )
            dev_noticed( fi, gr, m[0] );
        return;
    }
    if ( --gr->clock > 0 )
        return;
    act( "$n shoulders his pack and slips away into the dark.", m[0], NULL, NULL, TO_ROOM );
    snprintf( fields, sizeof(fields), "kind=merchant action=left floor=%d", fi->floor + 1 );
    dev_row( fi->run_id, fields );
    gr->state = DEVS_DONE;
    extract_char( m[0], true );
}

/* A cursed chest's wave or the runes' challenge, against its clock. */
static void dev_timed_round( const DEVENT_FLOOR *fi, DEV_GROUP *gr, int g )
{
    CHAR_DATA *m[16];
    ROOM_INDEX_DATA *room = fi->room[gr->room];
    char fields[160];
    int n, i;

    if ( gr->state != DEVS_RUNNING )
        return;
    if ( ( n = dev_members( fi, g, m, 16 ) ) == 0 )
    {
        gr->state = DEVS_DONE;      /* gone some other way: no prize */
        return;
    }
    if ( --gr->clock > 0 )
        return;
    gr->state = DEVS_LOST;
    dev_tell_room( room, gr->kind == DEVG_CURSED
                   ? "{0BThe curse's guardians sink back into the shadows, and the chest crumbles "
                     "to dust.{00"
                   : "{0BThe runes gutter and go dark: too slow.  What they called sinks back "
                     "into the stone.{00", NULL );
    for ( i = 0; i < n; i++ )
        extract_char( m[i], true );
    dungeon_event_uncount( fi->run_id, fi->floor, n );
    if ( gr->kind == DEVG_CURSED )
    {
        OBJ_DATA *chest = dev_find_obj( room, OBJ_VNUM_DEVENT_CURSED );

        if ( chest != NULL )
            extract_obj( chest );
    }
    snprintf( fields, sizeof(fields), "kind=%s action=lost floor=%d room=%d left=%d",
              gr->kind == DEVG_CURSED ? "cursed-chest" : "challenge", fi->floor + 1,
              room != NULL ? room->vnum : 0, n );
    dev_row( fi->run_id, fields );
}

void dungeon_events_round( void )
{
    int s, f, g;

    dev_round++;
    for ( s = 0; s < DUNGEON_MAX_RUNS; s++ )
        for ( f = 0; f < DUNGEON_MAX_FLOORS; f++ )
        {
            DEV_FLOOR *df = &dev_floors[s][f];
            DEVENT_FLOOR fi;

            if ( !df->used )
                continue;
            if ( !dungeon_event_floor( df->run_id, f, &fi ) || fi.slot != s )
            {
                memset( df, 0, sizeof(*df) );
                continue;
            }
            for ( g = 0; g < df->ngroups; g++ )
            {
                DEV_GROUP *gr = &df->group[g];

                switch ( gr->kind )
                {
                case DEV_PATROL:   dev_patrol_round( &fi, gr, g );   break;
                case DEV_RUNNER:   dev_runner_round( &fi, gr, g );   break;
                case DEV_MERCHANT: dev_merchant_round( &fi, gr, g ); break;
                case DEVG_CURSED:
                case DEVG_RUNES:   dev_timed_round( &fi, gr, g );    break;
                default:           break;
                }
                /* A creature's move or its leaving may have ended the
                   floor's run (nothing here does today); look again. */
                if ( !dungeon_event_floor( df->run_id, f, &fi ) )
                    break;
            }
        }
}

/* ================================================== walking into rooms */

static void dev_ambush( const DEVENT_FLOOR *fi, DEV_FLOOR *df, CHAR_DATA *ch, int idx )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int g, n, i, level, made = 0, party;
    CHAR_DATA *who[DUNGEON_MAX_PARTY];
    const double *size;
    DRNG r;
    char fields[180];

    df->ambush &= ~( 1u << idx );
    /* Normal alone: no ambush (a group's member who walked on alone, the
       rest gone, since the floor was made with them). */
    if ( dev_solo_normal( fi ) )
        return;
    g = dev_group_new( df, DEV_AMBUSH, idx );
    drng_seed( &r, fi->seed, DEVENT_STREAM, (uint32_t) ( 100 + fi->floor * DLAYOUT_MAX_ROOMS + idx ) );
    /* A member alone meets a smaller one (event.size ambush_solo). */
    party = dungeon_event_members( fi->run_id, who, DUNGEON_MAX_PARTY );
    size = party <= 1 ? tu->s_ambush_solo : tu->s_ambush;
    n = drng_range( &r, (int) size[0], (int) size[1] );
    level = fi->foe + drng_range( &r, -3, -1 );
    send_to_char( "{0BAn ambush!  Shapes drop from the dark all around you.{00\n\r", ch );
    act( "{0BAn ambush!  Shapes drop from the dark all around $n.{00", ch, NULL, NULL, TO_ROOM );
    for ( i = 0; i < n; i++ )
        if ( dev_spawn( fi, DEV_AMBUSH, g < 0 ? 31 : g, level,
                        dungeon_event_look( fi->run_id, &r, level ), idx, 0 ) != NULL )
            made++;
    if ( g >= 0 )
        df->group[g].made = made;
    snprintf( fields, sizeof(fields), "kind=ambush floor=%d room=%d n=%d level=%d member=%d party=%d",
              fi->floor + 1, fi->room[idx]->vnum, made, level, player_serial( ch ), party );
    dev_row( fi->run_id, fields );
}

static void dev_trap( const DEVENT_FLOOR *fi, DEV_FLOOR *df, CHAR_DATA *ch, int idx )
{
    const DEVENT_TUNING *tu = dev_tuning();
    int kind = URANGE( DTRAP_DART, df->trap_kind[idx], DTRAP_ALARM ), spot = 0, sn;
    const char *word = dev_trap_word[kind];
    char buf[256], fields[200];

    df->trap &= ~( 1u << idx );         /* one go, sprung or not */
    if ( df->trap_seen & ( 1u << idx ) )
    {
        snprintf( buf, sizeof(buf), "You step carefully around the %s trap you were warned of.\n\r",
                  word );
        send_to_char( buf, ch );
        snprintf( fields, sizeof(fields), "kind=trap action=avoided how=detect trap=%s floor=%d "
                  "member=%d", word, fi->floor + 1, player_serial( ch ) );
        dev_row( fi->run_id, fields );
        return;
    }
    /* Searching for traps and the detect traps spell each give a chance to
       see it first, at the trap_spot share of the better learned. */
    if ( ch->pcdata != NULL )
    {
        spot = ch->pcdata->learned[gsn_search];
        if ( ( sn = skill_lookup( "detect traps" ) ) > 0 )
            spot = UMAX( spot, ch->pcdata->learned[sn] );
        spot = (int) ( spot * tu->trap_spot / 100.0 );
    }
    if ( spot > 0 && number_percent() <= spot )
    {
        snprintf( buf, sizeof(buf), "You spot %s %s trap underfoot and step around it.\n\r",
                  dev_trap_a[kind], word );
        send_to_char( buf, ch );
        snprintf( fields, sizeof(fields), "kind=trap action=avoided how=spot trap=%s floor=%d "
                  "member=%d", word, fi->floor + 1, player_serial( ch ) );
        dev_row( fi->run_id, fields );
        return;
    }
    /* Luck (luck.c): now and then a lucky step finds the trap's trigger
       dead. */
    if ( luck_rescue( ch, NULL ) )
    {
        snprintf( buf, sizeof(buf), "{0ALuck is with you: %s %s trap clicks underfoot and does "
                  "nothing.{00\n\r", dev_trap_a[kind], word );
        send_to_char( buf, ch );
        snprintf( fields, sizeof(fields), "kind=trap action=avoided how=luck trap=%s floor=%d "
                  "member=%d", word, fi->floor + 1, player_serial( ch ) );
        dev_row( fi->run_id, fields );
        return;
    }
    if ( kind == DTRAP_ALARM )
    {
        int g = dev_group_new( df, DEV_ALARM, idx ), n, i, level, made = 0;
        DRNG r;

        send_to_char( "{0BA wire snaps underfoot, and an alarm bell clangs through the halls!{00\n\r",
                      ch );
        act( "{0BA wire snaps under $n, and an alarm bell clangs through the halls!{00", ch, NULL,
             NULL, TO_ROOM );
        drng_seed( &r, fi->seed, DEVENT_STREAM, (uint32_t) ( 300 + fi->floor * DLAYOUT_MAX_ROOMS + idx ) );
        n = dev_size( fi, &r, tu->s_alarm, 0 );
        level = fi->foe + drng_range( &r, -3, -1 );
        for ( i = 0; i < n; i++ )
            if ( dev_spawn( fi, DEV_ALARM, g < 0 ? 31 : g, level,
                            dungeon_event_look( fi->run_id, &r, level ), idx, 0 ) != NULL )
                made++;
        snprintf( fields, sizeof(fields), "kind=trap action=sprung trap=alarm floor=%d member=%d "
                  "came=%d", fi->floor + 1, player_serial( ch ), made );
        dev_row( fi->run_id, fields );
        return;
    }
    {
        /* Never below trap_floor of the maximum: a trap hurts, it never
           kills (as the world's traps halve, never take the last point). */
        int dam = (int) ( (double) ch->max_hit * tu->trap_damage / 100.0 );
        int least = (int) ( (double) ch->max_hit * tu->trap_floor / 100.0 );
        int was = ch->hit;

        if ( ch->hit > least )
            ch->hit = UMAX( least, ch->hit - UMAX( 1, dam ) );
        switch ( kind )
        {
        case DTRAP_DART:
            send_to_char( "{0BClick.  Darts hiss out of the walls and bite into you!{00\n\r", ch );
            act( "Darts hiss out of the walls at $n!", ch, NULL, NULL, TO_ROOM );
            break;
        case DTRAP_FIRE:
            send_to_char( "{0BA plate sinks underfoot, and fire roars up around you!{00\n\r", ch );
            act( "Fire roars up around $n!", ch, NULL, NULL, TO_ROOM );
            break;
        default:
            send_to_char( "{0BThe floor gives way: you drop into a pit and climb out bruised.{00\n\r",
                          ch );
            act( "The floor gives way under $n, who climbs out of a pit, bruised.", ch, NULL, NULL,
                 TO_ROOM );
            WAIT_STATE( ch, 2 * PULSE_VIOLENCE );
            break;
        }
        update_pos( ch );
        snprintf( fields, sizeof(fields), "kind=trap action=sprung trap=%s floor=%d member=%d "
                  "damage=%d", word, fi->floor + 1, player_serial( ch ), was - ch->hit );
        dev_row( fi->run_id, fields );
    }
}

void dungeon_events_entered( CHAR_DATA *ch )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    int idx, g;

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL || !dungeon_room( ch->in_room )
    ||   !dungeon_event_floor_at( ch->in_room, &fi, &idx )
    ||   !dungeon_event_member( fi.run_id, ch ) || ( df = dev_floor_of( &fi, false ) ) == NULL )
        return;
    /* The runner and the merchant see you the moment you see them. */
    for ( g = 0; g < df->ngroups; g++ )
        if ( ( df->group[g].kind == DEV_RUNNER || df->group[g].kind == DEV_MERCHANT )
        &&   df->group[g].state == DEVS_WAITING )
        {
            CHAR_DATA *m[1];

            if ( dev_members( &fi, g, m, 1 ) == 1 && m[0]->in_room == ch->in_room )
                dev_noticed( &fi, &df->group[g], m[0] );
        }
    if ( idx >= 0 && idx < DLAYOUT_MAX_ROOMS && ( df->trap & ( 1u << idx ) ) )
        dev_trap( &fi, df, ch, idx );
    if ( idx >= 0 && idx < DLAYOUT_MAX_ROOMS && ( df->ambush & ( 1u << idx ) ) )
        dev_ambush( &fi, df, ch, idx );
}

/* ============================================================== chests */

bool dungeon_events_open( CHAR_DATA *ch, OBJ_DATA *obj )
{
    const DEVENT_TUNING *tu;
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    CHAR_DATA *who;
    int vnum, kind, idx, g;
    char fields[200];

    if ( ch == NULL || obj == NULL || obj->pIndexData == NULL || obj->in_room == NULL )
        return false;
    vnum = obj->pIndexData->vnum;
    kind = vnum == OBJ_VNUM_DEVENT_CHEST ? DEVG_CHEST : vnum == OBJ_VNUM_DEVENT_MIMIC ? DEVG_MIMIC
         : vnum == OBJ_VNUM_DEVENT_CURSED ? DEVG_CURSED : 0;
    if ( kind == 0 || !dungeon_event_floor_at( obj->in_room, &fi, &idx )
    ||   ( df = dev_floor_of( &fi, false ) ) == NULL || ( g = dev_group_at( df, kind, idx ) ) < 0 )
        return false;
    tu = dev_tuning();
    who = IS_NPC(ch) && ch->master != NULL ? ch->master : ch;
    switch ( kind )
    {
    case DEVG_CHEST:
        if ( df->group[g].state != DEVS_WAITING )
            return false;
        df->group[g].state = DEVS_DONE;
        dungeon_loot_context( fi.run_id, fi.floor + 1, fi.name );
        if ( !IS_NPC(who) )
            dungeon_drop( who, who->level, fi.level, DLOOT_TRASH, NULL, obj );
        dungeon_loot_context( 0, 0, NULL );
        dev_coin( NULL, obj, fi.level, tu->r_chest );
        snprintf( fields, sizeof(fields), "kind=chest action=opened floor=%d member=%d",
                  fi.floor + 1, player_serial( who ) );
        dev_row( fi.run_id, fields );
        return false;               /* do_open opens it */
    case DEVG_MIMIC:
    {
        ROOM_INDEX_DATA *room = obj->in_room;
        CHAR_DATA *mimic;

        if ( df->group[g].state != DEVS_WAITING )
            return false;
        df->group[g].state = DEVS_DONE;
        act( "{0BAs you touch $p, its lid splits into a fanged maw -- it is a mimic!{00", ch, obj,
             NULL, TO_CHAR );
        act( "{0BAs $n touches $p, its lid splits into a fanged maw -- it is a mimic!{00", ch, obj,
             NULL, TO_ROOM );
        extract_obj( obj );
        mimic = dev_spawn( &fi, DEV_MIMIC, g, fi.foe, NULL, idx, 0 );
        snprintf( fields, sizeof(fields), "kind=mimic action=woke floor=%d room=%d member=%d",
                  fi.floor + 1, room->vnum, player_serial( who ) );
        dev_row( fi.run_id, fields );
        if ( mimic != NULL )
        {
            dev_scale( mimic, tu->mimic_hp, 1.0 );
            multi_hit( mimic, ch, TYPE_UNDEFINED );
        }
        return true;
    }
    case DEVG_CURSED:
        if ( df->group[g].state == DEVS_RUNNING )
        {
            act( "The curse holds $p shut while its guardians stand.", ch, obj, NULL, TO_CHAR );
            return true;
        }
        if ( df->group[g].state != DEVS_WAITING )
            return false;
        {
            int n = number_range( (int) tu->s_wave[0], (int) tu->s_wave[1] ), i, made = 0;
            int level = fi.foe - 2;
            DRNG r;

            df->group[g].state = DEVS_RUNNING;
            df->group[g].clock = (int) tu->t_wave;
            drng_seed( &r, fi.seed, DEVENT_STREAM, (uint32_t) ( 500 + fi.floor * DLAYOUT_MAX_ROOMS + idx ) );
            dev_tell_room( obj->in_room, "{0BA curse lies on $p: its lid will not lift, and "
                           "shapes boil up out of its shadow!{00", obj );
            for ( i = 0; i < n; i++ )
                if ( dev_spawn( &fi, DEV_WAVE, g, level, dungeon_event_look( fi.run_id, &r, level ),
                                idx, 0 ) != NULL )
                    made++;
            df->group[g].made = made;
            snprintf( fields, sizeof(fields), "kind=cursed-chest action=wave floor=%d room=%d n=%d "
                      "rounds=%d member=%d", fi.floor + 1, fi.room[idx]->vnum, made,
                      df->group[g].clock, player_serial( who ) );
            dev_row( fi.run_id, fields );
            {
                char line[160];

                snprintf( line, sizeof(line), "Slay them within %d rounds, or the chest crumbles.\n\r",
                          df->group[g].clock );
                send_to_char( line, ch );
            }
        }
        return true;
    default:
        return false;
    }
}

/* ============================================================ shrines */

const char *dungeon_events_blessing( const OBJ_DATA *shrine )
{
    int kind = shrine != NULL ? shrine->value[1] : 0;

    return dev_bless_word[URANGE( 0, kind, DBLESS_N - 1 )];
}

static void dev_affect( CHAR_DATA *ch, int sn, int duration, int location, int modifier,
                        int bitvector )
{
    AFFECT_DATA af;

    memset( &af, 0, sizeof(af) );
    af.type = (sh_int) sn;
    af.level = ch->level;
    af.duration = (sh_int) duration;
    af.location = (sh_int) location;
    af.modifier = modifier;
    af.bitvector = bitvector;
    affect_to_char( ch, &af );
}

bool dungeon_events_bless( CHAR_DATA *ch, OBJ_DATA *shrine )
{
    const DEVENT_TUNING *tu;
    DEVENT_FLOOR fi;
    int kind, ticks, sn;

    if ( ch == NULL || shrine == NULL || ( kind = shrine->value[1] ) <= DBLESS_BLESS
    ||   kind >= DBLESS_N )
        return false;
    tu = dev_tuning();
    ticks = (int) tu->t_blessing;
    switch ( kind )
    {
    case DBLESS_SPEED:
        if ( ( sn = skill_lookup( "haste" ) ) <= 0 )
            return false;
        affect_strip( ch, sn );
        /* Haste's own speed, unless something else already gives it. */
        dev_affect( ch, sn, ticks, APPLY_DEX, 1 + ch->level / 20,
                    IS_AFFECTED(ch, AFF_HASTE) ? 0 : AFF_HASTE );
        send_to_char( "The shrine's quick silver light runs through you: you move faster.\n\r", ch );
        return true;
    case DBLESS_PROTECTION:
        if ( ( sn = skill_lookup( "stone skin" ) ) <= 0 )
            return false;
        affect_strip( ch, sn );
        dev_affect( ch, sn, ticks, APPLY_AC, -( 10 + ch->level ), 0 );
        send_to_char( "The shrine's blue light hardens over your skin like a shell.\n\r", ch );
        return true;
    case DBLESS_POWER:
        if ( ( sn = skill_lookup( "giant strength" ) ) <= 0 )
            return false;
        affect_strip( ch, sn );
        dev_affect( ch, sn, ticks, APPLY_STR, 1 + ch->level / 20, 0 );
        dev_affect( ch, sn, ticks, APPLY_DAMROLL, 1 + ch->level / 12, 0 );
        send_to_char( "The shrine's red light swells through your arms: you feel mighty.\n\r", ch );
        return true;
    case DBLESS_FORTUNE:
    {
        DEV_FORTUNE *df;
        int serial = player_serial( ch ), i, free_at = -1;

        if ( !dungeon_event_floor_at( ch->in_room, &fi, NULL ) || serial <= 0
        ||   fi.slot < 0 || fi.slot >= DUNGEON_MAX_RUNS )
            return false;
        df = &dev_fortunes[fi.slot];
        if ( df->run_id != fi.run_id )
        {
            memset( df, 0, sizeof(*df) );
            df->run_id = fi.run_id;
        }
        for ( i = 0; i < DUNGEON_MAX_PARTY; i++ )
            if ( df->serial[i] == serial || ( free_at < 0 && df->serial[i] == 0 ) )
            {
                free_at = i;
                if ( df->serial[i] == serial )
                    break;
            }
        if ( free_at < 0 )
            free_at = 0;
        df->serial[free_at] = serial;
        df->until[free_at] = dev_round + (long) ticks * DEV_ROUNDS_A_TICK;
        send_to_char( "Gold light settles on you: fortune favours your kills.\n\r", ch );
        return true;
    }
    default:
        return false;
    }
}

/* ================================================== finding the traps */

/* "There is a dart trap to the north!" for a corridor trap here or a step
   away: whoever comes that way steps around it. */
bool dungeon_events_detect_traps( CHAR_DATA *ch )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    char buf[160];
    int idx, d, j;
    bool found = false;

    if ( ch == NULL || ch->in_room == NULL || !dungeon_room( ch->in_room )
    ||   !dungeon_event_floor_at( ch->in_room, &fi, &idx ) || ( df = dev_floor_of( &fi, false ) ) == NULL )
        return false;
    if ( idx >= 0 && idx < DLAYOUT_MAX_ROOMS && ( df->trap & ( 1u << idx ) ) )
    {
        snprintf( buf, sizeof(buf), "There is %s %s trap right here!\n\r",
                  dev_trap_a[URANGE( 0, df->trap_kind[idx], DTRAP_ALARM )],
                  dev_trap_word[URANGE( 0, df->trap_kind[idx], DTRAP_ALARM )] );
        send_to_char( buf, ch );
        df->trap_seen |= 1u << idx;
        found = true;
    }
    for ( d = 0; d < 4; d++ )
    {
        EXIT_DATA *pexit = ch->in_room->exit[d];

        if ( pexit == NULL || ( j = dev_room_index( &fi, pexit->u1.to_room ) ) < 0
        ||   !( df->trap & ( 1u << j ) ) )
            continue;
        snprintf( buf, sizeof(buf), "There is %s %s trap in the way %s!\n\r",
                  dev_trap_a[URANGE( 0, df->trap_kind[j], DTRAP_ALARM )],
                  dev_trap_word[URANGE( 0, df->trap_kind[j], DTRAP_ALARM )], dir_name[d] );
        send_to_char( buf, ch );
        df->trap_seen |= 1u << j;
        found = true;
    }
    return found;
}

/* SEARCH <direction> in a dungeon: a corridor trap that way
   found and disarmed at the search skill's chance. False for anything
   that is not a way out of a dungeon room, left to SEARCH as it was. */
bool dungeon_events_search( CHAR_DATA *ch, const char *arg, int chance )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    char buf[200], fields[160];
    int idx, d, j = -1;

    if ( ch == NULL || arg == NULL || arg[0] == '\0' || ch->in_room == NULL
    ||   !dungeon_room( ch->in_room ) || !dungeon_event_floor_at( ch->in_room, &fi, &idx ) )
        return false;
    /* SEARCH alone, ROOM, WALLS or HERE is dungeon.c's: a secret room's
       hidden way (dungeon_search, asked first). */
    for ( d = 0; d < 4; d++ )
        if ( !str_prefix( arg, dir_name[d] ) )
            break;
    if ( d == 4 )
        return false;
    if ( ch->in_room->exit[d] == NULL
    ||   ( j = dev_room_index( &fi, ch->in_room->exit[d]->u1.to_room ) ) < 0 )
    {
        send_to_char( "There is no way there to search.\n\r", ch );
        return true;
    }
    df = dev_floor_of( &fi, false );
    if ( df == NULL || j < 0 || j >= DLAYOUT_MAX_ROOMS || !( df->trap & ( 1u << j ) ) )
    {
        if ( number_percent() > chance )
            send_to_char( "Well, it might be trapped, but you're not sure.\n\r", ch );
        else
            send_to_char( "Your search for traps reveals none.\n\r", ch );
        return true;
    }
    if ( number_percent() > chance )
    {
        send_to_char( "Well, it might be trapped, but you're not sure.\n\r", ch );
        check_improve( ch, gsn_search, false, 3 );
        return true;
    }
    df->trap &= ~( 1u << j );
    snprintf( buf, sizeof(buf), "You find %s %s trap %s and disarm it.\n\r",
              dev_trap_a[URANGE( 0, df->trap_kind[j], DTRAP_ALARM )],
              dev_trap_word[URANGE( 0, df->trap_kind[j], DTRAP_ALARM )],
              j == idx ? "right here" : "that way" );
    send_to_char( buf, ch );
    act( "$n searches carefully, then whispers, 'Yes!'", ch, NULL, NULL, TO_ROOM );
    check_improve( ch, gsn_search, true, 3 );
    snprintf( fields, sizeof(fields), "kind=trap action=disarmed trap=%s floor=%d member=%d",
              dev_trap_word[URANGE( 0, df->trap_kind[j], DTRAP_ALARM )], fi.floor + 1,
              player_serial( ch ) );
    dev_row( fi.run_id, fields );
    return true;
}

/* ============================================================= STATUS */

void dungeon_events_status( CHAR_DATA *ch )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    CHAR_DATA *m[16];
    char buf[200];
    long left;
    int g;

    if ( ch == NULL || ch->in_room == NULL || !dungeon_room( ch->in_room )
    ||   !dungeon_event_floor_at( ch->in_room, &fi, NULL ) )
        return;
    if ( ( left = dev_fortune_left( &fi, ch ) ) > 0 )
    {
        long minutes = ( left + DEV_ROUNDS_A_TICK - 1 ) / DEV_ROUNDS_A_TICK;

        snprintf( buf, sizeof(buf), "Fortune favours your kills for about %ld more minute%s.\n\r",
                  minutes, minutes == 1 ? "" : "s" );
        send_to_char( buf, ch );
    }
    if ( ( df = dev_floor_of( &fi, false ) ) == NULL )
        return;
    for ( g = 0; g < df->ngroups; g++ )
    {
        const DEV_GROUP *gr = &df->group[g];

        if ( gr->state != DEVS_RUNNING || ( gr->kind != DEVG_RUNES && gr->kind != DEVG_CURSED ) )
            continue;
        snprintf( buf, sizeof(buf), "%s: %d left to slay, %d round%s.\n\r",
                  gr->kind == DEVG_RUNES ? "The runes' challenge" : "The cursed chest's guardians",
                  dev_members( &fi, g, m, 16 ), gr->clock, gr->clock == 1 ? "" : "s" );
        send_to_char( buf, ch );
    }
}

/* ======================================================== the commands */

/* DUNGEON CHALLENGE: wakes the runes in the room. */
static void dev_challenge( CHAR_DATA *ch )
{
    const DEVENT_TUNING *tu;
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    CHAR_DATA *m[16];
    DRNG r;
    char buf[240], fields[200];
    int idx, g, n, i, level, made = 0;

    if ( ch->in_room == NULL || !dungeon_room( ch->in_room )
    ||   !dungeon_event_floor_at( ch->in_room, &fi, &idx )
    ||   ( df = dev_floor_of( &fi, false ) ) == NULL
    ||   ( g = dev_group_at( df, DEVG_RUNES, idx ) ) < 0 )
    {
        send_to_char( "There are no runes here to wake.\n\r", ch );
        return;
    }
    if ( !dungeon_event_member( fi.run_id, ch ) )
    {
        send_to_char( "The runes answer only those whose run this is.\n\r", ch );
        return;
    }
    switch ( df->group[g].state )
    {
    case DEVS_RUNNING:
        snprintf( buf, sizeof(buf), "The challenge is on: %d left to slay, %d rounds.\n\r",
                  dev_members( &fi, g, m, 16 ), df->group[g].clock );
        send_to_char( buf, ch );
        return;
    case DEVS_DONE:
        send_to_char( "The runes are dark: their challenge is won.\n\r", ch );
        return;
    case DEVS_LOST:
        send_to_char( "The runes are dark: their challenge was failed.\n\r", ch );
        return;
    default:
        break;
    }
    if ( ch->fighting != NULL )
    {
        send_to_char( "Not while you are fighting.\n\r", ch );
        return;
    }
    tu = dev_tuning();
    drng_seed( &r, fi.seed, DEVENT_STREAM, (uint32_t) ( 700 + fi.floor * DLAYOUT_MAX_ROOMS + idx ) );
    n = drng_range( &r, (int) tu->s_challenge[0], (int) tu->s_challenge[1] );
    level = fi.foe - 2;
    df->group[g].state = DEVS_RUNNING;
    df->group[g].clock = (int) tu->t_challenge;
    for ( i = 0; i < n; i++ )
    {
        CHAR_DATA *mob = dev_spawn( &fi, DEV_CHALLENGER, g, level,
                                    dungeon_event_look( fi.run_id, &r, level ), idx, 0 );

        if ( mob != NULL )
        {
            dev_scale( mob, tu->challenge_hp, 1.0 );
            made++;
        }
    }
    df->group[g].made = made;
    snprintf( buf, sizeof(buf), "{0BThe runes flare.  %d challengers rise from the stone: slay them "
              "all within %d rounds!{00", made, df->group[g].clock );
    dev_tell_room( ch->in_room, buf, NULL );
    snprintf( fields, sizeof(fields), "kind=challenge action=started floor=%d room=%d n=%d "
              "rounds=%d member=%d", fi.floor + 1, ch->in_room->vnum, made, df->group[g].clock,
              player_serial( ch ) );
    dev_row( fi.run_id, fields );
}

static const char *dev_state_word( const DEV_GROUP *gr )
{
    switch ( gr->kind )
    {
    case DEVG_CHEST:
    case DEVG_MIMIC:
        return gr->state == DEVS_WAITING ? "sealed" : "opened";
    case DEVG_CURSED:
        return gr->state == DEVS_WAITING ? "sealed" : gr->state == DEVS_RUNNING ? "wave"
             : gr->state == DEVS_DONE ? "won" : "crumbled";
    case DEVG_RUNES:
        return gr->state == DEVS_WAITING ? "ready" : gr->state == DEVS_RUNNING ? "running"
             : gr->state == DEVS_DONE ? "won" : "lost";
    case DEV_RUNNER:
    case DEV_MERCHANT:
        return gr->state == DEVS_WAITING ? "waiting" : gr->state == DEVS_RUNNING ? "seen"
             : "gone";
    default:
        return gr->state == DEVS_DONE ? "slain" : "standing";
    }
}

static const char *dev_group_word( int kind )
{
    switch ( kind )
    {
    case DEVG_CHEST:  return "chest";
    case DEVG_MIMIC:  return "mimic-chest";
    case DEVG_CURSED: return "cursed-chest";
    case DEVG_RUNES:  return "challenge";
    case DEVG_LORE:   return "lore";
    default:          return kind >= 0 && kind < DEV_KINDS ? dev_kind_word[kind] : "?";
    }
}

/* DUNGEON EVENTS (staff): the floor's events, a line each. */
static void dev_staff_list( CHAR_DATA *ch )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    CHAR_DATA *m[16];
    char buf[MAX_STRING_LENGTH], line[300], keys[80];
    int g, i, n, dist[DLAYOUT_MAX_ROOMS];

    if ( ch->in_room == NULL || !dungeon_event_floor_at( ch->in_room, &fi, NULL ) )
    {
        send_to_char( "Stand on a dungeon floor to see its events.\n\r", ch );
        return;
    }
    df = dev_floor_of( &fi, false );
    snprintf( buf, sizeof(buf), "Events of run #%d, floor %d:\n\r", fi.run_id, fi.floor + 1 );
    for ( g = 0; df != NULL && g < df->ngroups; g++ )
    {
        const DEV_GROUP *gr = &df->group[g];

        n = dev_members( &fi, g, m, 16 );
        dev_affix_keys( gr->affixes, keys, sizeof(keys) );
        snprintf( line, sizeof(line), "  [%2d] %-13s room %d, %s, %d of %d standing%s%s, now in %d, "
                  "clock %d\n\r", g, dev_group_word( gr->kind ),
                  fi.room[gr->room] != NULL ? fi.room[gr->room]->vnum : 0, dev_state_word( gr ), n,
                  gr->made, gr->affixes != 0 ? ", affixes " : "", gr->affixes != 0 ? keys : "",
                  n > 0 && m[0]->in_room != NULL ? m[0]->in_room->vnum : 0, gr->clock );
        toc_strlcat( buf, line, sizeof(buf) );
    }
    if ( df != NULL )
        dev_steps( &fi, dist );
    for ( i = 0; df != NULL && i < fi.count; i++ )
    {
        if ( df->ambush & ( 1u << i ) )
        {
            snprintf( line, sizeof(line), "  ambush room %d, %d steps in\n\r", fi.room[i]->vnum,
                      dist[i] );
            toc_strlcat( buf, line, sizeof(buf) );
        }
        if ( df->trap & ( 1u << i ) )
        {
            snprintf( line, sizeof(line), "  trap room %d, %s%s\n\r", fi.room[i]->vnum,
                      dev_trap_word[URANGE( 0, df->trap_kind[i], DTRAP_ALARM )],
                      ( df->trap_seen & ( 1u << i ) ) ? ", seen" : "" );
            toc_strlcat( buf, line, sizeof(buf) );
        }
    }
    for ( i = 0; i < fi.count; i++ )
    {
        OBJ_DATA *shrine = fi.room[i] != NULL ? dev_find_obj( fi.room[i], OBJ_VNUM_DUNGEON_SHRINE )
                                              : NULL;

        if ( shrine != NULL )
        {
            snprintf( line, sizeof(line), "  shrine room %d, %s%s\n\r", fi.room[i]->vnum,
                      dungeon_events_blessing( shrine ), shrine->value[0] != 0 ? ", used" : "" );
            toc_strlcat( buf, line, sizeof(buf) );
        }
    }
    send_to_char( buf, ch );
}

/* DUNGEON EVENT <kind> [what] (staff, trust 65): an event made in the
   room you stand in, for testing. */
static void dev_staff_make( CHAR_DATA *ch, char *argument )
{
    DEVENT_FLOOR fi;
    DEV_FLOOR *df;
    DRNG r;
    char what[MAX_INPUT_LENGTH], arg2[MAX_INPUT_LENGTH];
    int idx, k;

    argument = one_argument( argument, what );
    one_argument( argument, arg2 );
    if ( get_trust( ch ) < L5 )
    {
        send_to_char( "Making dungeon events wants trust 65.\n\r", ch );
        return;
    }
    if ( ch->in_room == NULL || !dungeon_event_floor_at( ch->in_room, &fi, &idx )
    ||   ( df = dev_floor_of( &fi, true ) ) == NULL )
    {
        send_to_char( "Stand on a dungeon floor to make an event there.\n\r", ch );
        return;
    }
    drng_seed( &r, fi.seed, DEVENT_STREAM, (uint32_t) ( 900 + dev_round % 100000 ) );
    if ( !str_cmp( what, "champion" ) )
    {
        for ( k = 0; k < DAFFIX_N; k++ )
            if ( !str_cmp( arg2, daffix_key( k ) ) )
                break;
        dev_make_pack( &fi, df, &r, idx, k < DAFFIX_N ? k : -1 );
    }
    else if ( !str_cmp( what, "elite" ) )
        dev_make_elite( &fi, df, &r, idx );
    else if ( !str_cmp( what, "patrol" ) )
        dev_make_patrol( &fi, df, &r, idx );
    else if ( !str_cmp( what, "runner" ) )
        dev_make_runner( &fi, df, idx );
    else if ( !str_cmp( what, "merchant" ) )
        dev_make_merchant( &fi, df, &r, idx );
    else if ( !str_cmp( what, "chest" ) )
        dev_make_chest( &fi, df, &r, idx, DEVG_CHEST );
    else if ( !str_cmp( what, "mimic" ) )
        dev_make_chest( &fi, df, &r, idx, DEVG_MIMIC );
    else if ( !str_cmp( what, "cursed" ) )
        dev_make_chest( &fi, df, &r, idx, DEVG_CURSED );
    else if ( !str_cmp( what, "lore" ) )
        dev_make_lore( &fi, df, &r, idx );
    else if ( !str_cmp( what, "challenge" ) )
        dev_make_runes( &fi, df, idx );
    else if ( !str_cmp( what, "ambush" ) )
        df->ambush |= 1u << idx;
    else if ( !str_cmp( what, "trap" ) )
    {
        for ( k = DTRAP_DART; k <= DTRAP_ALARM; k++ )
            if ( !str_cmp( arg2, dev_trap_word[k] ) )
                break;
        if ( k > DTRAP_ALARM )
        {
            send_to_char( "DUNGEON EVENT TRAP DART|FIRE|PIT|ALARM.\n\r", ch );
            return;
        }
        df->trap |= 1u << idx;
        df->trap_seen &= ~( 1u << idx );
        df->trap_kind[idx] = (unsigned char) k;
    }
    else if ( !str_cmp( what, "shrine" ) )
    {
        OBJ_DATA *shrine;

        for ( k = 0; k < DBLESS_N; k++ )
            if ( !str_cmp( arg2, dev_bless_word[k] ) )
                break;
        if ( k >= DBLESS_N )
        {
            send_to_char( "DUNGEON EVENT SHRINE BLESS|SPEED|PROTECTION|POWER|FORTUNE.\n\r", ch );
            return;
        }
        if ( ( shrine = dev_find_obj( ch->in_room, OBJ_VNUM_DUNGEON_SHRINE ) ) == NULL
        &&   ( shrine = dev_object( OBJ_VNUM_DUNGEON_SHRINE, fi.level, ch->in_room ) ) == NULL )
            return;
        shrine->value[0] = 0;
        dev_shrine_set( shrine, k );
    }
    else
    {
        send_to_char( "DUNGEON EVENT CHAMPION [affix], ELITE, PATROL, RUNNER, MERCHANT, CHEST, "
                      "MIMIC, CURSED, LORE, CHALLENGE, AMBUSH, TRAP <kind> or SHRINE <blessing>.\n\r",
                      ch );
        return;
    }
    send_to_char( "Done.\n\r", ch );
}

bool dungeon_events_command( CHAR_DATA *ch, const char *arg, char *argument )
{
    if ( ch == NULL || arg == NULL )
        return false;
    if ( !str_cmp( arg, "challenge" ) )
    {
        dev_challenge( ch );
        return true;
    }
    if ( !is_staff( ch ) )
        return false;
    if ( !str_cmp( arg, "events" ) )
    {
        dev_staff_list( ch );
        return true;
    }
    if ( !str_cmp( arg, "event" ) )
    {
        dev_staff_make( ch, argument );
        return true;
    }
    return false;
}

/* ============================================ how a champion is shown */

const char *dungeon_event_list_name( CHAR_DATA *viewer, const CHAR_DATA *victim,
                                     const char *plain, char *out, size_t size )
{
    int kind;
    size_t len, body;
    const char *tag, *word, *colour;

    if ( viewer == NULL || !dev_is_event( victim ) || plain == NULL || out == NULL || size == 0 )
        return plain;
    kind = DEV_KIND( victim->dungeon_event );
    if ( kind == DEV_CHAMPION )
    {
        tag = "[Champion] ";
        word = " (champion)";
        colour = dungeon_quality_colour( viewer, DQUALITY_MAGIC );   /* as a magic piece */
    }
    else if ( kind == DEV_ELITE )
    {
        tag = "[Elite] ";
        word = " (elite)";
        colour = dungeon_quality_colour( viewer, DQUALITY_RARE );    /* as a rare one */
    }
    else
        return plain;
    len = strlen( plain );
    /* The line's own ending is kept after the tag or colour. */
    for ( body = len; body > 0 && ( plain[body - 1] == '\n' || plain[body - 1] == '\r' ); body-- )
        ;
    if ( body == 0 || len + 48 >= size )
        return plain;
    out[0] = '\0';
    if ( viewer->pcdata != NULL && viewer->pcdata->screenreader )
    {
        size_t keep = plain[body - 1] == '.' ? body - 1 : body;

        memcpy( out, plain, keep );
        out[keep] = '\0';
        toc_strlcat( out, word, size );
        if ( keep < body )
            toc_strlcat( out, ".", size );
    }
    else if ( !color_is_enabled( viewer ) || ( viewer->desc != NULL && !viewer->desc->color ) )
    {
        toc_strlcpy( out, tag, size );
        toc_strlcat( out, plain, size );
        return out;
    }
    else
    {
        /* "(rare) " ahead in its colour, so the colour is not the only
           sign (owner, 2026-12-04). */
        toc_strlcpy( out, colour, size );
        toc_strlcat( out, "(rare) ", size );
        len = strlen( out );
        memcpy( out + len, plain, body );
        out[len + body] = '\0';
        toc_strlcat( out, color_reset_code(), size );
    }
    toc_strlcat( out, plain + body, size );
    return out;
}

/* ===================================================== their protections */

bool dungeon_event_runner( const CHAR_DATA *ch )
{
    return dev_is_event( ch ) && DEV_KIND( ch->dungeon_event ) == DEV_RUNNER;
}

bool dungeon_event_refuses_hold( CHAR_DATA *ch, CHAR_DATA *victim )
{
    if ( !dungeon_event_runner( victim ) )
        return false;
    if ( ch != NULL )
        act( "$N squirms free: nothing holds a thief that desperate to get away.", ch, NULL, victim,
             TO_CHAR );
    return true;
}

bool dungeon_event_harmless( const CHAR_DATA *ch )
{
    return dev_is_event( ch ) && ( DEV_KIND( ch->dungeon_event ) == DEV_RUNNER
                                   || DEV_KIND( ch->dungeon_event ) == DEV_MERCHANT );
}
