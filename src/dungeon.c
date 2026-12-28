/*
 * dungeon.c -- Diablo-style random dungeons, wave A (wiki/dungeon-design.md;
 * AGENTS.md, "Dungeons: wave A").
 *
 * A run is a party of one to four in a slot of DUNGEON_SLOT runtime room
 * vnums. Each floor is laid out from the run's seed (dungeon_rules.c) the
 * first time the party reaches it, at the level of the highest member
 * then; its rooms go into the room hash only, never the random-travel
 * list, and are freed as pocket rooms are (extract_room) once nobody is
 * left on them. Enemies are made from three templates in dungeon.are and
 * dressed in the look of a world creature of the theme's races
 * (area/bestiary.dat), never cloned from it: clones would count against
 * the source's reset cap, its quests and its bestiary.
 *
 * Experience is a share of each member's own level, mostly from the
 * guardians and the boss, tapered to at most five levels a run; quest
 * points are paid at each floor clear. Tuning is area/dungeon/tuning.dat
 * with the host's overrides in tuning.live.dat laid over it, checked whole
 * or refused. Everything is behind a switch, off at the first boot and
 * kept in area/dungeon_switch.txt; staff may always run DUNGEON START TEST.
 *
 * A run open when the world stops is closed at the next boot as
 * reason=crash (area/dungeon_runs.txt, its journal); its members wake in
 * the warden's hall (save.c maps every runtime room to it) with their
 * cooldown refunded at login.
 */
#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#endif
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>

#include "merc.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_rules.h"
#include "dungeon_loot.h"   /* wave B: loot and gems */
#include "dungeon_map.h"    /* phase 3a: maps (the hook block at the end) */
#include "dungeon_portal.h" /* phase 3b: the town portal, the Oracle (hooks at the end) */
#include "dungeon_autotune.h" /* phase 4: the auto-balancer (its hook below RELOAD) */
#include "dungeon_hold.h"   /* deploys wait for runs: START/JOIN refused while one is pending */
#include "dungeon_unique.h"   /* five more themes: named uniques (the block at the end) */
#include "dungeon_renown.h" /* renown: Marks, the Warden's shop, bounties (hooks marked "renown") */
#include "dungeon_tiers.h"  /* Nightmare tiers: hooks marked "nightmare tiers" */
#include "dungeon_top.h"    /* the leaderboards: DUNGEON TOP */
#include "dungeon_events.h" /* dungeon events: packs, elites, traps (the block at the end) */
#include "dungeon_sets.h"   /* item sets and theme mastery (the hook block at the end) */
#include "dungeon_mastery.h"
#include "db.h"
#include "telnet_proto.h"  /* Dungeon.Status */

/* Normal's ordinary creatures strike at most this times the world's
   typical blow at their level (dummy_typical_blow; Dec 6, 2026). */
#define DUNGEON_TRASH_WORLD_BLOW    1.0
/* Normal's guardians and bosses strike at most this times the world's
   typical blow, and a Normal boss has this share of the tuning's hit
   points (Dec 6, 2026: no boss had ever been killed; see dungeon_mob_new). */
#define DUNGEON_NORMAL_BIG_BLOW     1.15
#define DUNGEON_NORMAL_BOSS_HP      0.4
/* A Normal boss has no affix below this level and one at most from it
   (Hard and Nightmare keep boss.affixes; Dec 6, 2026). */
#define DUNGEON_NORMAL_AFFIX_LEVEL  20
/* The warding shrine's haste and sanctuary last this many ticks (minutes):
   an hour, so it still holds at the floor's guardian (Dec 6, 2026: half an
   hour ran out before most floors' end). */
#define DUNGEON_WARD_TICKS          60
/* Normal, a member alone: from this floor two creatures may strike them at
   once; above it one at a time (dungeon_waits_turn; Dec 6, 2026). The
   events' groups follow the same floor (dungeon_events.c DEV_SOLO_PAIR_FLOOR). */
#define DUNGEON_SOLO_PAIR_FLOOR     4

extern char * const dir_name[];      /* act_move.c */
extern const int16_t rev_dir[];

#define DUNGEON_TUNING_FILE     "../area/dungeon/tuning.dat"
#define DUNGEON_OVERRIDES_FILE  "../area/dungeon/tuning.live.dat"
#define DUNGEON_THEME_DIR       "../area/dungeon/themes/"
#define DUNGEON_BESTIARY_FILE   "../area/bestiary.dat"
#define DUNGEON_SWITCH_FILE     "../area/dungeon_switch.txt"
#define DUNGEON_RUNS_FILE       "../area/dungeon_runs.txt"
#define DUNGEON_LOG_FILE        "../log/dungeons.tsv"
#define DUNGEON_LOG_MAX         20000
#define DUNGEON_LOG_KEEP        10000
#define DUNGEON_CRASHED_MAX     256
#define DUNGEON_CRASHED_DAYS    30

/* Why a run ends, as log/dungeons.tsv says it. */
#define DEND_NONE    0
#define DEND_BOSS    1      /* the boss fell; the light home closed */
#define DEND_EMPTY   2      /* everyone left */
#define DEND_WIPE    3      /* everyone died */
#define DEND_LIMIT   4      /* the time limit */
#define DEND_CLOSE   5      /* staff closed it */
static const char *const dungeon_end_names[] =
    { "none", "boss", "empty", "wipe", "limit", "close" };

/* A mobile's tag: run id, floor and role (merc.h, CHAR_DATA.dungeon_tag). */
#define DTAG( id, floor, role )  ( ( (id) << 6 ) | ( (floor) << 2 ) | (role) )
#define DTAG_ID( tag )           ( (tag) >> 6 )
#define DTAG_FLOOR( tag )        ( ( (tag) >> 2 ) & 15 )
#define DTAG_ROLE( tag )         ( (tag) & 3 )
#define DUNGEON_ID_MAX           ( INT_MAX >> 6 )

typedef struct dungeon_member
{
    char   name[32];
    int    serial;
    char   addr[NET_ADDR_TEXT];
    int    cls, level_start, remorts;
    double levels;                          /* this run, after the cap */
    /* DUNGEON_FLOOR_SLOTS: the floors and the vault level (Dec 2026). */
    double floor_levels[DUNGEON_FLOOR_SLOTS];/* below 50, for quest points */
    bool   on_floor[DUNGEON_FLOOR_SLOTS];
    bool   vault_owed[DUNGEON_FLOOR_SLOTS]; /* out of the game when it was made */
    long   xp;
    int    qp;
    bool   active;
    bool   died;
    bool   shrine;
    /* Hermie's rescue (owner, Dec 5, 2026): flights from a fight on each
       floor, and whether she has come to them on it. */
    int    flees[DUNGEON_FLOOR_SLOTS];
    bool   hermie[DUNGEON_FLOOR_SLOTS];
    /* The warding shrine at each floor's entry (Normal; owner, Dec 6,
       2026): taken on that floor. */
    bool   ward[DUNGEON_FLOOR_SLOTS];
} DUNGEON_MEMBER;

typedef struct dungeon_floor
{
    bool   made, freed, cleared, stairs_open;
    int    level;
    DLAYOUT layout;
    ROOM_INDEX_DATA *room[DLAYOUT_MAX_ROOMS];
    int    trash_total, trash_dead;
    int    map_at;          /* floor 1: the kill by which the map is out (Dec 3, 2026) */
    bool   mini_dead, boss_dead;
    time_t entered;
    /* Dec 2026: the floor's modifier (DMOD_), and the room of its side
       passage to the vault level (-1: none), and its compass way out of
       that room: no UP or DOWN but the stair in a random dungeon (owner,
       Dec 3, 2026). */
    int    modifier;
    int    passage;
    int    passage_dir;
} DUNGEON_FLOOR;

typedef struct dungeon_run
{
    bool   used, test, complete;
    int    id, slot;
    uint32_t seed;
    int    floors, current;
    int    level_start;
    int    ever;                            /* members who ever joined */
    time_t started, limit_at, collapse_at, boss_at;
    int    collapse_why;
    bool   warned;
    char   name[64];                        /* the run's theme name */
    char   boss_name[64];
    /* Phase 2a: the theme (dungeon_themes[]), Hard mode, the boss's
       affixes, and what its fight has come to. */
    int    theme;
    bool   hard;
    int    affix[DAFFIX_N], naffix;
    int    boss_rounds;                     /* rounds the boss has fought */
    int    boss_summons;                    /* total adds summoned by this boss */
    int    boss_hp_before;                  /* what Farslay found before it set one, or 0 */
    int    mobs;                            /* creatures made, for the mob rows */
    /* Five more themes: the boss's #BOSSES entry (-1: an older theme's
       #BOSSNAME and #EPITHET), and the named uniques met -- which entries
       (a bit each), how many, each floor's (its entry + 1, 0 for none) and
       the rounds it has fought. */
    int    boss_entry;
    uint32_t unique_seen;
    int    unique_count;
    int    unique_on[DUNGEON_MAX_FLOORS], unique_rounds[DUNGEON_MAX_FLOORS];
    DUNGEON_TUNING tune;
    uint32_t tune_hash, over_hash;
    char   tune_version[DTUNE_TOKEN + 16], over_version[DTUNE_TOKEN];
    DUNGEON_MEMBER member[DUNGEON_MAX_PARTY];
    int    nmembers;
    DUNGEON_FLOOR floor[DUNGEON_FLOOR_SLOTS];   /* the last, the vault level */
    /* Dec 2026: the floor whose side passage leads to the vault level (-1:
       none this run), and staff's modifier for every floor (-1: rolled). */
    int    bonus_parent;
    int    forced_modifier;
} DUNGEON_RUN;

static DUNGEON_RUN dungeon_runs[DUNGEON_MAX_RUNS];
static bool dungeon_switch_open;
static int  dungeon_next_id = 1;
static uint32_t dungeon_pending_seed;
static int  dungeon_crashed[DUNGEON_CRASHED_MAX];
static long dungeon_crashed_at[DUNGEON_CRASHED_MAX];
static int  dungeon_ncrashed;

static TELEMETRY_LOG dungeon_log =
    TELEMETRY_LOG_INIT( DUNGEON_LOG_FILE, DUNGEON_LOG_MAX, DUNGEON_LOG_KEEP, false );

/* ------------------------------------------------------------- tuning */

static DTUNE_TABLE *tune_defaults;      /* tuning.dat as read */
static DTUNE_TABLE *tune_overrides;     /* tuning.live.dat, plus any experiment */
static DTUNE_TABLE *tune_effective;     /* the two laid together */
static DUNGEON_TUNING tune_now;
static uint32_t tune_hash, over_hash;
static char tune_version[DTUNE_TOKEN + 16] = "builtin";
static char over_version[DTUNE_TOKEN] = "0";
static int  tune_experiment;            /* TUNE SETs since the last save */

/* ------------------------------------------------------------- themes */

/* Phase 2a: every area/dungeon/themes/<key>.dat, read at boot (boot strings
   are never freed), each with the looks its enemies borrow -- world
   creatures of its races and kinds. A run's theme is drawn from its seed
   by the tuning's themes row (dtheme_pick). */
#define DUNGEON_THEME_MAX 16
typedef struct dungeon_theme
{
    char key[DTHEME_KEY];
    DTHEME_TEXT text;
    MOB_INDEX_DATA **pool;
    int pool_n;
} DUNGEON_THEME;

static DUNGEON_THEME dungeon_themes[DUNGEON_THEME_MAX];
static int dungeon_ntheme;
static int dungeon_pending_theme = -1;      /* DUNGEON THEME: the next run's */

/* Dec 2026: layouts, secret rooms, the vault level and floor modifiers
   (the block at the end of this file; one marked line at each hook). */
static int  dungeon_pending_modifier = -1;  /* DUNGEON MODIFIER: the next run's */
static void dungeon_floor_arrive  ( DUNGEON_RUN *run, DUNGEON_MEMBER *m, CHAR_DATA *ch, int f );
static void dungeon_floor_extras  ( DUNGEON_RUN *run, int f, int level, int foe, int party,
                                    double gear );
static void dungeon_floor_fields  ( DUNGEON_RUN *run, int f, char *fields, size_t size );
static void dungeon_floor_kill    ( DUNGEON_RUN *run, int f, CHAR_DATA *victim,
                                    CHAR_DATA *killer, CHAR_DATA *receiver );
static bool dungeon_bonus_descend ( DUNGEON_RUN *run, int f, CHAR_DATA *ch );
static bool dungeon_bonus_occupied( DUNGEON_RUN *run, int f );
static void dungeon_floor_status  ( DUNGEON_RUN *run, CHAR_DATA *ch );
static void dungeon_stair_way     ( DUNGEON_RUN *run, int f, CHAR_DATA *ch );
static void dungeon_stat_floor    ( CHAR_DATA *ch, DUNGEON_RUN *run, int f );
static int  dungeon_floor_number  ( const DUNGEON_RUN *run, int f );
static void dungeon_modifier_staff( CHAR_DATA *ch, char *argument );
static void dungeon_oracle_floor  ( DUNGEON_RUN *run, CHAR_DATA *ch, char *out, size_t size );

static const DUNGEON_THEME *dungeon_run_theme( const DUNGEON_RUN *run )
{
    return &dungeon_themes[run->theme >= 0 && run->theme < dungeon_ntheme ? run->theme : 0];
}

/* Five more themes: the boss's flavour, a floor's named unique, the theme
   row (the block at the end of the file). */
static void dungeon_boss_flavour ( DUNGEON_RUN *run, CHAR_DATA *mob, const MOB_INDEX_DATA *look );
static void dungeon_unique_place ( DUNGEON_RUN *run, int f, int foe, const int *eligible,
                                   int neligible, int party, double gear );
static bool dungeon_unique_round ( CHAR_DATA *ch );
static void dungeon_unique_stat  ( CHAR_DATA *ch, DUNGEON_RUN *run, int f );
static void dungeon_theme_row    ( DUNGEON_RUN *run );
static void dungeon_healing_room  ( DUNGEON_RUN *run, int f, ROOM_INDEX_DATA *room, int level,
                                   int party );


/* ============================================================ helpers */

static ROOM_INDEX_DATA *dungeon_hall( void )
{
    ROOM_INDEX_DATA *hall = get_room_index( ROOM_VNUM_DUNGEON_HALL );

    return hall != NULL ? hall : get_room_index( ROOM_VNUM_TEMPLE );
}

bool dungeon_vnum( int vnum )
{
    return vnum >= DUNGEON_ROOM_LO && vnum <= DUNGEON_ROOM_HI;
}

/* The run a room belongs to, and where in it; NULL for any other room. */
static DUNGEON_RUN *dungeon_run_at( const ROOM_INDEX_DATA *room, int *floor, int *idx )
{
    DUNGEON_RUN *run;
    int off, slot, f, i;

    if ( room == NULL || !dungeon_vnum( room->vnum ) )
        return NULL;
    off = room->vnum - DUNGEON_ROOM_LO;
    slot = off / DUNGEON_SLOT;
    f = ( off % DUNGEON_SLOT ) / DLAYOUT_MAX_ROOMS;
    i = ( off % DUNGEON_SLOT ) % DLAYOUT_MAX_ROOMS;
    if ( slot >= DUNGEON_MAX_RUNS || f > DUNGEON_BONUS_FLOOR )    /* Dec 2026: its vault level too */
        return NULL;
    run = &dungeon_runs[slot];
    if ( !run->used || !run->floor[f].made || run->floor[f].freed
    ||   run->floor[f].room[i] != room )
        return NULL;
    if ( floor != NULL )
        *floor = f;
    if ( idx != NULL )
        *idx = i;
    return run;
}

bool dungeon_room( const ROOM_INDEX_DATA *room )
{
    return dungeon_run_at( room, NULL, NULL ) != NULL;
}

/* Walking into a dungeon room, a player has a few seconds before its
   creatures strike first -- time to look and to backstab (owner, Dec 3,
   2026: "the mobs attack you instantly when walking in, you don't even
   have time to backstab"). Set on every arrival in a dungeon room
   (char_to_room), counted down once an aggression pass (aggr_update,
   one a second), read by the passes and the running ambush (act_move).
   A fight the player starts is not held back; an event's ambush is its
   own and not held back either. */
#define DUNGEON_ARRIVE_GRACE    5       /* passes: about four seconds */

void dungeon_arrival_mark( CHAR_DATA *ch, const ROOM_INDEX_DATA *room )
{
    if ( ch != NULL && !IS_NPC(ch) )
        ch->dungeon_arrive = dungeon_room( room ) ? DUNGEON_ARRIVE_GRACE : 0;
}

void dungeon_arrival_tick( CHAR_DATA *ch )
{
    if ( ch != NULL && ch->dungeon_arrive > 0 )
        ch->dungeon_arrive--;
}

bool dungeon_arrival_grace( const CHAR_DATA *mob, const CHAR_DATA *victim )
{
    return mob != NULL && victim != NULL && IS_NPC(mob) && !IS_NPC(victim)
        && mob->dungeon_tag != 0 && victim->dungeon_arrive > 0;
}

/* A floor's guardian, the one to kill for the stair down: shown
   "(Guardian)" in the room (act_info.c; owner, Dec 3, 2026). A named
   unique holds no stair. */
bool dungeon_guardian_mob( const CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->dungeon_tag != 0
        && DTAG_ROLE( ch->dungeon_tag ) == DROLE_MINI && !dungeon_unique_mob( ch );
}

/* A run's last-floor boss (the Marauder's Map marks it a boss). */
bool dungeon_boss_mob( const CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->dungeon_tag != 0
        && DTAG_ROLE( ch->dungeon_tag ) == DROLE_BOSS;
}

static DUNGEON_RUN *dungeon_run_by_id( int id )
{
    int i;

    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( dungeon_runs[i].used && dungeon_runs[i].id == id )
            return &dungeon_runs[i];
    return NULL;
}

static DUNGEON_MEMBER *dungeon_member_of( DUNGEON_RUN *run, const CHAR_DATA *ch )
{
    int i;

    if ( run == NULL || ch == NULL || IS_NPC(ch) )
        return NULL;
    for ( i = 0; i < run->nmembers; i++ )
        if ( run->member[i].active && !str_cmp( run->member[i].name, ch->name ) )
            return &run->member[i];
    return NULL;
}

/* Whether ch once was a member of the run and LEFT it. */
static bool dungeon_was_member( const DUNGEON_RUN *run, const CHAR_DATA *ch )
{
    int i;

    for ( i = 0; i < run->nmembers; i++ )
        if ( !run->member[i].active && !str_cmp( run->member[i].name, ch->name ) )
            return true;
    return false;
}

/* The live run a character is a member of, wherever they stand. */
static DUNGEON_RUN *dungeon_run_of( const CHAR_DATA *ch, DUNGEON_MEMBER **member )
{
    int i;

    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
    {
        DUNGEON_MEMBER *m;

        if ( dungeon_runs[i].used
        &&   ( m = dungeon_member_of( &dungeon_runs[i], ch ) ) != NULL )
        {
            if ( member != NULL )
                *member = m;
            return &dungeon_runs[i];
        }
    }
    return NULL;
}

/* A member's character, if they are in the game (link or not). */
static CHAR_DATA *dungeon_member_char( const DUNGEON_MEMBER *m )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    FOR_EACH_CHARACTER( iter, wch )
        if ( !IS_NPC(wch) && !str_cmp( wch->name, m->name ) )
            return wch;
    return NULL;
}

static bool dungeon_in_run( const DUNGEON_RUN *run, const CHAR_DATA *ch )
{
    return ch != NULL && ch->in_room != NULL
        && dungeon_run_at( ch->in_room, NULL, NULL ) == run;
}

static int dungeon_active_count( const DUNGEON_RUN *run )
{
    int i, n = 0;

    for ( i = 0; i < run->nmembers; i++ )
        if ( run->member[i].active )
            n++;
    return n;
}

/* Party scaling's size: the members in the game now (a member who has
   quit scales nothing), at least one (phase 2a). */
static int dungeon_party_size( const DUNGEON_RUN *run )
{
    int i, n = 0;

    for ( i = 0; i < run->nmembers; i++ )
        if ( run->member[i].active && dungeon_member_char( &run->member[i] ) != NULL )
            n++;
    return URANGE( 1, n, DUNGEON_MAX_PARTY );
}

static ROOM_INDEX_DATA *dungeon_floor_entry( DUNGEON_RUN *run, int f )
{
    if ( f < 0 || f >= DUNGEON_MAX_FLOORS || !run->floor[f].made || run->floor[f].freed )
        return NULL;
    return run->floor[f].room[run->floor[f].layout.entry];
}

static int dungeon_highest_level( DUNGEON_RUN *run )
{
    int i, best = 1;

    /* A test run keeps the level staff asked for. */
    if ( run->test )
        return run->level_start;

    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *ch;
        int level;

        if ( !run->member[i].active )
            continue;
        ch = dungeon_member_char( &run->member[i] );
        level = ch != NULL ? ch->level : run->member[i].level_start;
        best = UMAX( best, level );
    }
    return URANGE( 1, best, LEVEL_HERO + 8 );
}

static void dungeon_to_party( DUNGEON_RUN *run, const char *text )
{
    int i;

    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *ch;

        if ( run->member[i].active
        &&   ( ch = dungeon_member_char( &run->member[i] ) ) != NULL )
            send_to_char( text, ch );
    }
}

/* One row of log/dungeons.tsv: epoch, kind, run, then key=value fields. */
static void dungeon_log_row( const char *kind, int run_id, const char *fields )
{
    char row[2048];
    int n;

    n = snprintf( row, sizeof(row), "%ld\t%s\trun=%d\t%s\n", (long) current_time, kind,
                  run_id, fields );
    telemetry_append( &dungeon_log, row, n, sizeof(row) );
}

static char *dungeon_read_file( const char *path, long limit )
{
    FILE *fp = fopen( path, "rb" );
    char *buf;
    long len;

    if ( fp == NULL )
        return NULL;
    if ( fseek( fp, 0, SEEK_END ) != 0 || ( len = ftell( fp ) ) < 0 || len > limit
    ||   fseek( fp, 0, SEEK_SET ) != 0 )
    {
        fclose( fp );
        return NULL;
    }
    buf = malloc( (size_t) len + 1 );
    if ( buf == NULL || fread( buf, 1, (size_t) len, fp ) != (size_t) len )
    {
        free( buf );
        fclose( fp );
        return NULL;
    }
    buf[len] = '\0';
    fclose( fp );
    return buf;
}

/* ============================================================ the switch */

static void dungeon_switch_save( void )
{
    FILE *fp = fopen( DUNGEON_SWITCH_FILE ".tmp", "w" );

    if ( fp == NULL )
    {
        bug( "dungeon: cannot write " DUNGEON_SWITCH_FILE, 0 );
        return;
    }
    fprintf( fp, "%s\n", dungeon_switch_open ? "open" : "closed" );
    if ( fclose( fp ) != 0 || rename( DUNGEON_SWITCH_FILE ".tmp", DUNGEON_SWITCH_FILE ) != 0 )
        bug( "dungeon: cannot replace " DUNGEON_SWITCH_FILE, 0 );
}

static void dungeon_switch_load( void )
{
    char *text = dungeon_read_file( DUNGEON_SWITCH_FILE, 4096 );

    /* Off when there is no file: the dungeons ship closed. */
    dungeon_switch_open = text != NULL && !strncmp( text, "open", 4 );
    free( text );
}

/* =========================================================== the journal */

/* area/dungeon_runs.txt: the next run id, the runs open now, and the runs a
   crash closed (for their members' cooldown refund at login). */
static void dungeon_journal_save( void )
{
    FILE *fp = fopen( DUNGEON_RUNS_FILE ".tmp", "w" );
    int i, j;

    if ( fp == NULL )
    {
        bug( "dungeon: cannot write " DUNGEON_RUNS_FILE, 0 );
        return;
    }
    fprintf( fp, "next %d\n", dungeon_next_id );
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
    {
        DUNGEON_RUN *run = &dungeon_runs[i];

        if ( !run->used )
            continue;
        fprintf( fp, "open %d %ld %u %d %d %d", run->id, (long) run->started, run->seed,
                 run->test ? 1 : 0, run->level_start, run->floors );
        for ( j = 0; j < run->nmembers; j++ )
            fprintf( fp, " %d", run->member[j].serial );
        fprintf( fp, "\n" );
        /* Phase 2a: its mode and theme on a line of their own, which a
           binary from before skips (and this one does without). */
        fprintf( fp, "mode %d %s %.15s\n", run->id, run->hard ? "hard" : "normal",
                 dungeon_run_theme( run )->key );
        dungeon_tier_journal( fp, run->id );        /* nightmare tiers: "tier <id> <n>" */
    }
    for ( i = 0; i < dungeon_ncrashed; i++ )
        fprintf( fp, "crashed %d %ld\n", dungeon_crashed[i], dungeon_crashed_at[i] );
    if ( fclose( fp ) != 0 || rename( DUNGEON_RUNS_FILE ".tmp", DUNGEON_RUNS_FILE ) != 0 )
        bug( "dungeon: cannot replace " DUNGEON_RUNS_FILE, 0 );
}

static void dungeon_crashed_add( int id, long when )
{
    if ( dungeon_ncrashed >= DUNGEON_CRASHED_MAX )
    {
        memmove( &dungeon_crashed[0], &dungeon_crashed[1],
                 sizeof(dungeon_crashed[0]) * ( DUNGEON_CRASHED_MAX - 1 ) );
        memmove( &dungeon_crashed_at[0], &dungeon_crashed_at[1],
                 sizeof(dungeon_crashed_at[0]) * ( DUNGEON_CRASHED_MAX - 1 ) );
        dungeon_ncrashed--;
    }
    dungeon_crashed[dungeon_ncrashed] = id;
    dungeon_crashed_at[dungeon_ncrashed] = when;
    dungeon_ncrashed++;
}

/* A run's "mode <id> <normal|hard> <theme>" line (phase 2a), as
   "mode=hard theme=cave "; a run journalled before them has none, and
   says nothing of either. */
static void dungeon_journal_mode( const char *text, int id, char *out, size_t size )
{
    const char *line;

    out[0] = '\0';
    for ( line = text; line != NULL && *line != '\0'; )
    {
        int mid;
        char mode[16], theme[DTHEME_KEY];

        if ( sscanf( line, "mode %d %15s %15s", &mid, mode, theme ) == 3 && mid == id
        &&   ( !strcmp( mode, "hard" ) || !strcmp( mode, "normal" ) ) && dtheme_key_ok( theme ) )
        {
            snprintf( out, size, "mode=%s theme=%s ", mode, theme );
            return;
        }
        line = strchr( line, '\n' );
        if ( line != NULL )
            line++;
    }
}

void dungeon_boot_recover( void )
{
    char *text = dungeon_read_file( DUNGEON_RUNS_FILE, 1L << 20 );
    char *copy, *line, *next;
    int closed = 0;

    if ( text == NULL )
    {
        dungeon_journal_save();
        return;
    }
    /* The mode lines are looked up in an untouched copy: the walk below
       cuts the text into lines as it goes. */
    copy = str_dup( text );
    for ( line = text; line != NULL && *line != '\0'; line = next )
    {
        int id, test, level, floors, n;
        long started, when;
        unsigned int seed;

        next = strchr( line, '\n' );
        if ( next != NULL )
            *next++ = '\0';
        if ( sscanf( line, "next %d", &id ) == 1 )
        {
            if ( id > dungeon_next_id && id < DUNGEON_ID_MAX )
                dungeon_next_id = id;
        }
        else if ( sscanf( line, "open %d %ld %u %d %d %d%n", &id, &started, &seed, &test,
                          &level, &floors, &n ) >= 6 )
        {
            char fields[512], mode[64];
            const char *members = line + n;

            /* Whatever was paid was paid as it was earned; the run closes
               here, and its members' cooldown is refunded at login. */
            while ( *members == ' ' )
                members++;
            dungeon_journal_mode( copy, id, mode, sizeof(mode) );
            dungeon_tier_journal_mode( copy, id, mode, sizeof(mode) );  /* nightmare tiers */
            snprintf( fields, sizeof(fields),
                      "reason=crash %sseed=%u level=%d floors=%d secs=%ld members=%.300s",
                      mode, seed, level, floors, (long) ( current_time - started ),
                      *members != '\0' ? members : "-" );
            if ( !test )
                dungeon_log_row( "end", id, fields );
            dungeon_log_begin( id, test != 0 );     /* wave B: its detail file, closed */
            dungeon_log_event( id, "end", fields );
            dungeon_log_finish( id );
            dungeon_crashed_add( id, (long) current_time );
            closed++;
        }
        else if ( sscanf( line, "crashed %d %ld", &id, &when ) == 2 )
        {
            if ( (long) current_time - when < DUNGEON_CRASHED_DAYS * 86400L )
                dungeon_crashed_add( id, when );
        }
    }
    free( text );
    free_string( copy );
    dungeon_journal_save();
    if ( closed > 0 )
    {
        char buf[128];

        snprintf( buf, sizeof(buf), "dungeon: %d run%s open at the last stop closed as a crash.",
                  closed, closed == 1 ? "" : "s" );
        log_string( buf );
    }
}

/* ============================================================== tuning */

static bool dungeon_tune_commit( const DTUNE_TABLE *defaults, const DTUNE_TABLE *overrides,
                                 char *err, size_t errsz, char *changed, size_t csz )
{
    DTUNE_TABLE *eff = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char dropped[512];
    int i;

    if ( eff == NULL )
    {
        snprintf( err, errsz, "out of memory" );
        return false;
    }
    dtune_layer( eff, defaults, overrides, dropped, sizeof(dropped) );
    if ( !dtune_validate( eff, &tu, err, errsz )
    ||   !dungeon_renown_validate( eff, err, errsz )     /* renown: its rows */
    ||   !dungeon_events_tune_check( eff, err, errsz ) )    /* dungeon events' rows */
    {
        free( eff );
        return false;
    }
    if ( dropped[0] != '\0' )
    {
        char buf[640];

        snprintf( buf, sizeof(buf), "dungeon: override keys the defaults lack, dropped: %.500s",
                  dropped );
        log_string( buf );
    }
    /* Which keys moved, for the log and WIZINFO. */
    if ( changed != NULL && csz > 0 )
    {
        changed[0] = '\0';
        for ( i = 0; i < eff->nrows; i++ )
        {
            const DTUNE_ROW *was = tune_effective != NULL
                                 ? dtune_find( tune_effective, eff->row[i].key ) : NULL;
            char a[1400], b[1400];

            dtune_row_text( &eff->row[i], a, sizeof(a) );
            if ( was != NULL )
                dtune_row_text( was, b, sizeof(b) );
            if ( was == NULL || strcmp( a, b ) )
            {
                if ( strlen( changed ) + strlen( eff->row[i].key ) + 2 < csz )
                {
                    if ( changed[0] != '\0' )
                        toc_strlcat( changed, ",", csz );
                    toc_strlcat( changed, eff->row[i].key, csz );
                }
            }
        }
    }
    if ( tune_defaults != defaults )
        memcpy( tune_defaults, defaults, sizeof(*tune_defaults) );
    if ( tune_overrides != overrides )
    {
        if ( overrides != NULL )
            memcpy( tune_overrides, overrides, sizeof(*tune_overrides) );
        else
            memset( tune_overrides, 0, sizeof(*tune_overrides) );
    }
    /* A key the defaults no longer have leaves the overrides too. */
    for ( i = tune_overrides->nrows - 1; i >= 0; i-- )
        if ( dtune_find( defaults, tune_overrides->row[i].key ) == NULL )
            dtune_remove( tune_overrides, tune_overrides->row[i].key );
    memcpy( tune_effective, eff, sizeof(*tune_effective) );
    free( eff );
    tune_now = tu;
    tune_hash = dtune_hash( tune_effective );
    over_hash = dtune_hash( tune_overrides );
    snprintf( over_version, sizeof(over_version), "%s",
              tune_overrides->version[0] != '\0' ? tune_overrides->version : "0" );
    if ( tune_experiment > 0 )
        snprintf( tune_version, sizeof(tune_version), "%s+t%d", tune_defaults->version,
                  tune_experiment );
    else
        snprintf( tune_version, sizeof(tune_version), "%s", tune_defaults->version );
    return true;
}

/* Reads both files and lays them together; on any fault the table in use
   stays. NULL ch at boot. */
static bool dungeon_tuning_load( CHAR_DATA *ch, char *why, size_t whysz )
{
    DTUNE_TABLE *defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *overrides = calloc( 1, sizeof(DTUNE_TABLE) );
    char err[256] = "", changed[1024] = "", fields[1400];
    char *text;
    uint32_t old_hash = tune_hash;
    bool ok = false;

    if ( defaults == NULL || overrides == NULL )
    {
        snprintf( why, whysz, "out of memory" );
        free( defaults );
        free( overrides );
        return false;
    }
    if ( ( text = dungeon_read_file( DUNGEON_TUNING_FILE, 1L << 20 ) ) == NULL )
        snprintf( err, sizeof(err), "cannot read " DUNGEON_TUNING_FILE );
    else if ( !dtune_parse( defaults, text, err, sizeof(err) ) )
    {
        char tmp[256];

        snprintf( tmp, sizeof(tmp), "tuning.dat: %.200s", err );
        snprintf( err, sizeof(err), "%s", tmp );
    }
    else
    {
        char *over = dungeon_read_file( DUNGEON_OVERRIDES_FILE, 1L << 20 );

        if ( over != NULL && !dtune_parse( overrides, over, err, sizeof(err) ) )
        {
            char tmp[256];

            snprintf( tmp, sizeof(tmp), "tuning.live.dat: %.200s", err );
            snprintf( err, sizeof(err), "%s", tmp );
        }
        else
        {
            if ( over == NULL )
                memset( overrides, 0, sizeof(*overrides) );
            tune_experiment = 0;
            ok = dungeon_tune_commit( defaults, overrides, err, sizeof(err),
                                      changed, sizeof(changed) );
        }
        free( over );
    }
    free( text );
    free( defaults );
    free( overrides );

    if ( !ok )
    {
        snprintf( why, whysz, "%s", err );
        snprintf( fields, sizeof(fields), "who=%s result=refused why=%.900s",
                  ch != NULL ? "staff" : "boot", err );
        dungeon_log_row( "reload", 0, fields );
        return false;
    }
    snprintf( fields, sizeof(fields),
              "who=%s result=ok version=%s hash=%08x old=%08x overrides=%s/%08x changed=%.1000s",
              ch != NULL ? "staff" : "boot", tune_version, tune_hash, old_hash, over_version,
              over_hash, changed[0] != '\0' ? changed : "-" );
    if ( ch != NULL )
        dungeon_log_row( "reload", 0, fields );
    snprintf( why, whysz, "version %s, hash %08x; changed: %.900s", tune_version, tune_hash,
              changed[0] != '\0' ? changed : "nothing" );
    return true;
}

/* ======================== phase 4 hook: the auto-balancer's pickup */
/* dungeon_autotune.c reloads a tuning.live.dat the nightly tool wrote as
   RELOAD does: 1 loaded, 0 refused (the old table kept), -1 held while an
   unsaved TUNE experiment is in force, which a reload would drop. */
int dungeon_tuning_autoload( char *why, size_t whysz )
{
    if ( tune_experiment > 0 )
    {
        snprintf( why, whysz, "an unsaved TUNE experiment is in force" );
        return -1;
    }
    return dungeon_tuning_load( NULL, why, whysz ) ? 1 : 0;
}

/* Writes `table` as the overrides file, its version one past the one in
   force; true, with table->version set, only once the file is in place.
   Nothing in memory changes here: the callers commit after (review,
   2026-12-02: RESET changed the live tuning first and kept it when the
   write failed). "dungeon-tune-write" fails it for the tests
   (TOC_FAULT_FILE). */
static bool dungeon_overrides_write( DTUNE_TABLE *table, char *err, size_t errsz )
{
    FILE *fp;
    char line[DTUNE_TOKEN * ( DTUNE_MAX_TOKENS + 2 )];
    long was = strtol( over_version, NULL, 10 );
    /* A hand-edited version word ("99999999999", "x") must not overflow. */
    int i, lock, version = was > 0 && was < INT_MAX - 1 ? (int) was + 1 : 1;
    bool closed;

    /* The nightly auto-balancer's commit takes the same lock, and refuses
       once it sees the file changed under it (post-fix audit 2). */
    if ( !dungeon_tune_lock( &lock ) )
    {
        snprintf( err, errsz, "the auto-balancer is writing tuning.live.dat this moment; "
                  "try again" );
        return false;
    }
    if ( ( fp = fopen( DUNGEON_OVERRIDES_FILE ".tmp", "w" ) ) == NULL )
    {
        dungeon_tune_unlock( lock );
        snprintf( err, errsz, "cannot write " DUNGEON_OVERRIDES_FILE );
        return false;
    }
    fprintf( fp, "# The host's live overrides of tuning.dat (DUNGEON TUNE SAVE).\n"
                 "# Only the keys that differ; backed up by toc-state-sync, never\n"
                 "# touched by a deploy. Promote a proven change to tuning.dat.\n" );
    fprintf( fp, "version %d\n", version );
    for ( i = 0; i < table->nrows; i++ )
    {
        dtune_row_text( &table->row[i], line, sizeof(line) );
        fprintf( fp, "%s\n", line );
    }
    closed = fclose( fp ) == 0;
    if ( !closed || recovery_fault( "dungeon-tune-write" )
    ||   rename( DUNGEON_OVERRIDES_FILE ".tmp", DUNGEON_OVERRIDES_FILE ) != 0 )
    {
        remove( DUNGEON_OVERRIDES_FILE ".tmp" );
        dungeon_tune_unlock( lock );
        snprintf( err, errsz, "cannot replace " DUNGEON_OVERRIDES_FILE );
        return false;
    }
    dungeon_tune_unlock( lock );
    snprintf( table->version, sizeof(table->version), "%d", version );
    return true;
}

/* Whether the defaults with these overrides make a table that passes
   dtune_validate, changing nothing. */
static bool dungeon_tune_check( const DTUNE_TABLE *defaults, const DTUNE_TABLE *overrides,
                                char *err, size_t errsz )
{
    DTUNE_TABLE *eff = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char dropped[512];
    bool ok;

    if ( eff == NULL )
    {
        snprintf( err, errsz, "out of memory" );
        return false;
    }
    dtune_layer( eff, defaults, overrides, dropped, sizeof(dropped) );
    ok = dtune_validate( eff, &tu, err, errsz )
      && dungeon_renown_validate( eff, err, errsz )    /* renown: its rows */
      && dungeon_events_tune_check( eff, err, errsz );     /* dungeon events' rows */
    free( eff );
    return ok;
}

/* ============================================================== themes */

/* The crypt as it was before any file, for a world whose theme files are
   all missing or broken: never no theme at all. */
static const char dungeon_builtin_theme[] =
    "#NAMES\nSunken Crypt\n#OPEN\nA burial passage\n#DETAIL\n"
    "The air is cold and smells of wet stone.\n#RACES\nundead\n"
    "#BOSSNAME\nMorthal\n#EPITHET\nthe Hollow King\n#POSE\nupon a throne of bone\n"
    "#FEATURES\n"
    "entry|The foot of the stair|The way you came is stone behind you.\n"
    "stairs|A stair going down|A narrow stair winds down into the dark.\n"
    "guard|An antechamber|A great door stands open on a deeper chamber.\n"
    "boss|The burial throne|A throne of fused bones stands here.\n"
    "vault|A sealed vault|An iron-bound chest sits in the middle of the floor.\n"
    "shrine|A forgotten shrine|A shrine of pale stone glows here (DUNGEON SHRINE).\n"
    "trap|A trapped corridor|Old pressure plates are set into the floor.\n";

static bool dungeon_theme_add( const char *key, const char *text )
{
    DUNGEON_THEME *th;
    char err[256], buf[400];

    if ( dungeon_ntheme >= DUNGEON_THEME_MAX )
    {
        snprintf( buf, sizeof(buf), "dungeon: more than %d themes; %.20s is left out.",
                  DUNGEON_THEME_MAX, key );
        bug( buf, 0 );
        return false;
    }
    th = &dungeon_themes[dungeon_ntheme];
    memset( th, 0, sizeof(*th) );
    if ( !dtheme_parse( &th->text, text, err, sizeof(err) ) )
    {
        snprintf( buf, sizeof(buf), "dungeon: the %.20s theme is refused: %.300s", key, err );
        bug( buf, 0 );
        return false;
    }
    toc_strlcpy( th->key, key, sizeof(th->key) );
    dungeon_unique_check( th->key, &th->text );    /* five more themes: spells known */
    dungeon_ntheme++;
    return true;
}

static int dungeon_key_cmp( const void *a, const void *b )
{
    return strcmp( (const char *) a, (const char *) b );
}

/* Every <key>.dat in the themes folder, in key order; a file that will
   not read is logged and left out. */
static void dungeon_themes_load( void )
{
    char keys[DUNGEON_THEME_MAX][DTHEME_KEY];
    int n = 0, i;
    DIR *dir = opendir( DUNGEON_THEME_DIR );
    struct dirent *de;

    if ( dir == NULL )
        bug( "dungeon: no " DUNGEON_THEME_DIR " folder; only the built-in crypt.", 0 );
    while ( dir != NULL && ( de = readdir( dir ) ) != NULL )
    {
        size_t len = strlen( de->d_name );
        char key[DTHEME_KEY];

        if ( len < 5 || len - 4 >= sizeof(key) || strcmp( de->d_name + len - 4, ".dat" ) )
            continue;
        memcpy( key, de->d_name, len - 4 );
        key[len - 4] = '\0';
        if ( !dtheme_key_ok( key ) || n >= DUNGEON_THEME_MAX )
            continue;
        memcpy( keys[n++], key, sizeof(key) );
    }
    if ( dir != NULL )
        closedir( dir );
    qsort( keys, (size_t) n, sizeof(keys[0]), dungeon_key_cmp );
    for ( i = 0; i < n; i++ )
    {
        char path[512], name[DTHEME_KEY + 8], *text;

        toc_strlcpy( name, keys[i], sizeof(name) );
        toc_strlcat( name, ".dat", sizeof(name) );
        if ( !toc_path_join( path, sizeof(path), DUNGEON_THEME_DIR, "", name )
        ||   ( text = dungeon_read_file( path, 1L << 20 ) ) == NULL )
        {
            bug( "dungeon: a theme file cannot be read.", 0 );
            continue;
        }
        dungeon_theme_add( keys[i], text );
        free( text );
    }
    if ( dungeon_ntheme == 0 )
        dungeon_theme_add( "crypt", dungeon_builtin_theme );
}

static int dungeon_theme_find( const char *key )
{
    int i;

    for ( i = 0; i < dungeon_ntheme; i++ )
        if ( !str_cmp( dungeon_themes[i].key, key ) )
            return i;
    return -1;
}

/* Whether a race_table name is one of a theme's #RACES (a race of two
   words, "water fowl", is written water_fowl there). */
static bool dungeon_theme_race( const DUNGEON_THEME *th, const char *race )
{
    char want[64];
    size_t i;
    int k;

    for ( i = 0; race[i] != '\0' && i + 1 < sizeof(want); i++ )
        want[i] = race[i] == ' ' ? '_' : (char) LOWER( race[i] );
    want[i] = '\0';
    for ( k = 0; k < th->text.races.n; k++ )
        if ( !strcmp( th->text.races.s[k], want ) )
            return true;
    return false;
}

static void dungeon_pool_add( DUNGEON_THEME *th, MOB_INDEX_DATA *idx, int *cap )
{
    if ( th->pool_n >= *cap )
    {
        MOB_INDEX_DATA **grown;
        int want = *cap > 0 ? *cap * 2 : 64;

        grown = realloc( th->pool, (size_t) want * sizeof(*grown) );
        if ( grown == NULL )
            return;
        th->pool = grown;
        *cap = want;
    }
    th->pool[th->pool_n++] = idx;
}

/* The looks: every creature area/bestiary.dat lists (killable, loaded in a
   reachable room) whose race is a theme's and whose look is one of its
   kinds and none of its #NOT words (dtheme_look_fits), outside Hyrule,
   the holidays and the seasonal copies; each theme its own pool. Review,
   2026-12-02: the crypt's races alone brought "a tall tree", "the Car
   Alarm" and "the undead riding beetle". */
static void dungeon_pool_build( void )
{
    char *text = dungeon_read_file( DUNGEON_BESTIARY_FILE, 8L << 20 );
    char *line, *next;
    bool skip = true;
    int cap[DUNGEON_THEME_MAX] = { 0 }, t;

    for ( t = 0; t < dungeon_ntheme; t++ )
        dungeon_themes[t].pool_n = 0;
    for ( line = text; line != NULL && *line != '\0'; line = next )
    {
        char kind[16], file[64];
        int vnum;
        MOB_INDEX_DATA *idx;

        next = strchr( line, '\n' );
        if ( next != NULL )
            *next++ = '\0';
        if ( sscanf( line, "%15s", kind ) != 1 || kind[0] == '#' )
            continue;
        if ( !strcmp( kind, "area" ) )
        {
            /* Hyrule never; a seasonal copy repeats its town's creatures,
               and an archived file is no world's (AGENTS.md). */
            skip = sscanf( line, "area\t%63s", file ) != 1 || !str_prefix( "hyrule", file )
                || strstr( file, "_halloween" ) != NULL || strstr( file, "_xmas" ) != NULL
                || strstr( file, "old.are" ) != NULL || !str_cmp( file, "savedTrinidad.are" );
            continue;
        }
        if ( !strcmp( kind, "holiday" ) )
        {
            skip = true;
            continue;
        }
        if ( skip || strcmp( kind, "mob" ) || sscanf( line, "mob\t%d", &vnum ) != 1 )
            continue;
        if ( ( idx = get_mob_index( vnum ) ) == NULL || IS_HYRULE_ROOM_VNUM( vnum )
        ||   idx->race < 0 || race_table[idx->race].name == NULL )
            continue;
        /* Kinds, not people: "a ghoul", never "Lazarus, Assassin". */
        if ( idx->short_descr == NULL
        ||   ( str_prefix( "a ", idx->short_descr ) && str_prefix( "an ", idx->short_descr )
            && str_prefix( "the ", idx->short_descr ) && str_prefix( "some ", idx->short_descr ) ) )
            continue;
        for ( t = 0; t < dungeon_ntheme; t++ )
            if ( dungeon_theme_race( &dungeon_themes[t], race_table[idx->race].name )
            &&   dtheme_look_fits( &dungeon_themes[t].text, idx->short_descr ) )
                dungeon_pool_add( &dungeon_themes[t], idx, &cap[t] );
    }
    free( text );
}

/* A look near `level` from the theme's pool, by the run's enemy stream. */
static MOB_INDEX_DATA *dungeon_pool_pick( const DUNGEON_THEME *th, DRNG *r, int level )
{
    MOB_INDEX_DATA **pool = th->pool;
    int i, n = 0, best = INT_MAX, pick, count = th->pool_n;

    if ( count == 0 )
        return NULL;
    for ( i = 0; i < count; i++ )
        if ( abs( pool[i]->level - level ) <= 10 )
            n++;
    if ( n > 0 )
    {
        pick = drng_range( r, 0, n - 1 );
        for ( i = 0; i < count; i++ )
            if ( abs( pool[i]->level - level ) <= 10 && pick-- == 0 )
                return pool[i];
    }
    /* Nothing within ten: the nearest. */
    for ( i = 0; i < count; i++ )
        best = UMIN( best, abs( pool[i]->level - level ) );
    for ( i = 0; i < count; i++ )
        if ( abs( pool[i]->level - level ) == best )
            return pool[i];
    return pool[0];
}

void dungeon_boot( void )
{
    char why[1024];
    int i;

    tune_defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    tune_overrides = calloc( 1, sizeof(DTUNE_TABLE) );
    tune_effective = calloc( 1, sizeof(DTUNE_TABLE) );
    if ( tune_defaults == NULL || tune_overrides == NULL || tune_effective == NULL )
    {
        bug( "dungeon_boot: out of memory.", 0 );
        exit( 1 );
    }
    dtune_builtin( &tune_now );
    if ( !dungeon_tuning_load( NULL, why, sizeof(why) ) )
    {
        char buf[1200];

        snprintf( buf, sizeof(buf), "dungeon_boot: tuning refused (%.1000s); the built-in "
                  "defaults are used.", why );
        bug( buf, 0 );
    }
    dungeon_themes_load();
    dungeon_pool_build();
    dungeon_switch_load();
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        dungeon_runs[i].used = false;
    {
        char buf[256], one[64], list[600] = "";
        int looks = 0;

        for ( i = 0; i < dungeon_ntheme; i++ )
        {
            looks += dungeon_themes[i].pool_n;
            snprintf( one, sizeof(one), "%s%.15s %d", i > 0 ? ", " : "", dungeon_themes[i].key,
                      dungeon_themes[i].pool_n );
            toc_strlcat( list, one, sizeof(list) );
        }
        snprintf( buf, sizeof(buf), "dungeon_boot: tuning %s (%08x), %d looks, the switch %s.",
                  tune_version, tune_hash, looks, dungeon_switch_open ? "open" : "closed" );
        log_string( buf );
        /* Phase 2a: each theme's looks (tests/test_dungeon_phase2a.py). */
        snprintf( buf, sizeof(buf), "dungeon_boot: %d themes: %.200s.", dungeon_ntheme, list );
        log_string( buf );
    }
    /* Tests only (every test client is 127.0.0.1). Nothing that starts the
       real game may set it (tests/test_dungeon_review.py), and a server
       that has it says so where the owner will see it. */
    if ( getenv( "TOC_DUNGEON_ANY_ADDRESS" ) != NULL )
        bug( "dungeon_boot: WARNING: TOC_DUNGEON_ANY_ADDRESS is set -- one character a "
             "connection is NOT enforced. Tests only: never in production.", 0 );
    dungeon_events_boot();      /* dungeon events: champions and elites exist (bounties) */
}

/* ======================================================= making a floor */

/* Wrapped to 74 columns, each line ended "\n\r". */
static void dungeon_wrap( char *out, size_t size, const char *text )
{
    size_t at = 0, col = 0;
    const char *s = text;

    out[0] = '\0';
    while ( *s != '\0' )
    {
        const char *w = s;
        size_t len;

        while ( *w == ' ' )
            w++;
        if ( *w == '\0' )
            break;
        s = w;
        while ( *s != '\0' && *s != ' ' )
            s++;
        len = (size_t) ( s - w );
        /* 74: LOOK indents a description's first line by two. */
        if ( col > 0 && col + 2 + len > 74 )
        {
            if ( at + 3 >= size )
                break;
            out[at++] = '\n';
            out[at++] = '\r';
            col = 0;
        }
        else if ( col > 0 )
        {
            /* Two spaces after a sentence, as the world's rooms have. */
            bool stop = at > 0 && ( out[at - 1] == '.' || out[at - 1] == '!'
                                 || out[at - 1] == '?' );

            if ( at + 3 >= size )
                break;
            out[at++] = ' ';
            col++;
            if ( stop )
            {
                out[at++] = ' ';
                col++;
            }
        }
        if ( at + len + 3 >= size )
            break;
        memcpy( out + at, w, len );
        at += len;
        col += len;
    }
    if ( at + 3 < size && at > 0 )
    {
        out[at++] = '\n';
        out[at++] = '\r';
    }
    out[at] = '\0';
}

static ROOM_INDEX_DATA *dungeon_room_new( DUNGEON_RUN *run, int f, int i, DRNG *r, bool last )
{
    ROOM_INDEX_DATA *hall = dungeon_hall(), *room;
    const DLAYOUT_ROOM *lr = &run->floor[f].layout.room[i];
    int vnum = DUNGEON_ROOM_LO + run->slot * DUNGEON_SLOT + f * DLAYOUT_MAX_ROOMS + i;
    int iHash;
    char text[1024], wrapped[1200];
    const char *title;

    if ( get_room_index( vnum ) != NULL )
    {
        bug( "dungeon: room vnum %d is already in use.", vnum );
        return NULL;
    }
    /* The run's theme's words (phase 2a; dungeon_rules.c draws them). */
    dtheme_room( &dungeon_run_theme( run )->text, lr->feature, last, r, &title, text,
                 sizeof(text) );
    dungeon_wrap( wrapped, sizeof(wrapped), text );

    room = alloc_mem( sizeof(*room) );
    memset( room, 0, sizeof(*room) );
    room->area        = hall != NULL ? hall->area : NULL;
    room->vnum        = vnum;
    room->name        = str_dup( title );
    room->description = str_dup( wrapped );
    room->room_flags  = ROOM_NO_RECALL | ROOM_INDOORS;
    room->room_flags2 = ROOM2_NO_TPORT;
    room->sector_type = SECT_INSIDE;
    /* The hash only: never the list random travel draws from (db.c
       room_index_link), so portals, the goblin and the black market never
       pick a dungeon room. */
    iHash = vnum % MAX_KEY_HASH;
    room->next = room_index_hash[iHash];
    room_index_hash[iHash] = room;
    return room;
}

static void dungeon_exit_new( ROOM_INDEX_DATA *from, int door, ROOM_INDEX_DATA *to,
                              bool vault_door )
{
    EXIT_DATA *pexit = alloc_mem( sizeof(*pexit) );

    memset( pexit, 0, sizeof(*pexit) );
    /* Literals, never freed: extract_room frees an exit, not its words. */
    pexit->keyword = vault_door ? "door iron" : "";
    pexit->description = "";
    pexit->u1.to_room = to;
    if ( vault_door )
    {
        pexit->exit_info = EX_ISDOOR | EX_CLOSED | EX_LOCKED | EX_PICKPROOF;
        pexit->key = OBJ_VNUM_DUNGEON_KEY;
    }
    from->exit[door] = pexit;
}

static int dungeon_curve_damage( int level )
{
    /* Hyrule's DAMAGE_CURVE (scripts/build_hyrule_area.py): an average blow
       a round at a level, interpolated. */
    static const int points[][2] =
    {
        { 1, 45 }, { 5, 80 }, { 10, 140 }, { 15, 220 }, { 20, 290 }, { 25, 420 },
        { 30, 590 }, { 35, 730 }, { 40, 860 }, { 45, 1170 }, { 50, 1290 },
        { 55, 1470 }, { 60, 1500 }, { 65, 1600 },
    };
    size_t i;

    if ( level <= points[0][0] )
        return points[0][1];
    for ( i = 1; i < sizeof(points) / sizeof(points[0]); i++ )
        if ( level <= points[i][0] )
            return points[i - 1][1] + ( points[i][1] - points[i - 1][1] )
                 * ( level - points[i - 1][0] ) / ( points[i][0] - points[i - 1][0] );
    return points[sizeof(points) / sizeof(points[0]) - 1][1];
}

/* The party's gear factor g (wave B measures it; 0 until then). */
static double dungeon_party_gear( DUNGEON_RUN *run )
{
    double sum = 0.0;
    int i, n = 0;

    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *ch;

        if ( run->member[i].active && ( ch = dungeon_member_char( &run->member[i] ) ) != NULL )
        {
            sum += dungeon_gear_factor( ch );
            n++;
        }
    }
    sum = n > 0 ? sum / n : 0.0;
    return URANGE( run->tune.gs_floor, sum, run->tune.gs_cap );
}

/* Wave B: the scale gear sets and each member's gear, onto a detail row
   (dungeon_gear_fields: serial:level:class:remorts:dpr:toughness:score:
   median:best:g). */
static void dungeon_log_party_gear( DUNGEON_RUN *run, double gear, char *fields, size_t size )
{
    char one[320];
    int i, shown = 0;
    /* In thousandths, through integers: no double can overrun the row. */
    double gf = URANGE( 0.0, gear, 1.0 );
    long g = lround( gf * 1000.0 );
    long hp = lround( URANGE( 0.0, 1.0 + run->tune.gs_hp * gf, 9.0 ) * 1000.0 );
    long dmg = lround( URANGE( 0.0, 1.0 + run->tune.gs_dmg * gf, 9.0 ) * 1000.0 );

    snprintf( one, sizeof(one), " g=%ld.%03ld hp_scale=%ld.%03ld dmg_scale=%ld.%03ld members=",
              g / 1000, g % 1000, hp / 1000, hp % 1000, dmg / 1000, dmg % 1000 );
    toc_strlcat( fields, one, size );
    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *ch;

        if ( !run->member[i].active || ( ch = dungeon_member_char( &run->member[i] ) ) == NULL )
            continue;
        dungeon_gear_fields( ch, one, sizeof(one) );
        if ( shown++ > 0 )
            toc_strlcat( fields, ",", size );
        toc_strlcat( fields, one, size );
    }
    if ( shown == 0 )
        toc_strlcat( fields, "-", size );
}

/* Whether the run's boss has an affix (phase 2a). */
static bool dungeon_has_affix( const DUNGEON_RUN *run, int affix )
{
    int i;

    for ( i = 0; i < run->naffix; i++ )
        if ( run->affix[i] == affix )
            return true;
    return false;
}

/* "Extra Strong, Vampiric" (or "none"). */
static const char *dungeon_affix_text( const DUNGEON_RUN *run, bool keys, char *buf, size_t size )
{
    int i;

    buf[0] = '\0';
    for ( i = 0; i < run->naffix; i++ )
    {
        if ( i > 0 )
            toc_strlcat( buf, keys ? "," : ", ", size );
        toc_strlcat( buf, keys ? daffix_key( run->affix[i] ) : daffix_name( run->affix[i] ), size );
    }
    if ( buf[0] == '\0' )
        toc_strlcpy( buf, keys ? "-" : "none", size );
    return buf;
}

/* A count in thousandths as "1.234", through integers (no double can
   overrun a row). */
static const char *dungeon_milli( char *buf, size_t size, double v )
{
    long m = lround( URANGE( 0.0, v, 1.0e6 ) * 1000.0 );

    snprintf( buf, size, "%ld.%03ld", m / 1000, m % 1000 );
    return buf;
}

/* A guardian's own name: one of a long list of names and one of a list
   of titles, drawn from the run's seed for its floor (owner, Dec 3, 2026:
   "the guardian is just named 'a giant'? the guardian needs to be a named
   mob"). A floor's name never repeats the floor above's in a run. */
static const char *const dguardian_names[] =
{
    "Aldric", "Ambrose", "Arnulf", "Ashgar", "Ashka", "Askel", "Bastok", "Belisar", "Brakka",
    "Brannoch", "Bregor", "Bryndis", "Caedmon", "Calloway", "Cassius", "Cinder", "Corvin",
    "Crovan", "Dagmar", "Desmond", "Dravna", "Draxil", "Drogo", "Drusilla", "Durnak", "Eamon",
    "Ebon", "Edda", "Eldrith", "Erebus", "Esker", "Faelan", "Faust", "Fengar", "Fenwick",
    "Fyrsta", "Galdur", "Garrick", "Gormund", "Gorrim", "Grimald", "Grisel", "Gunnhild",
    "Hadrik", "Halvard", "Harrow", "Helka", "Hestra", "Hroth", "Hulda", "Ilsabet", "Ingrith",
    "Ishmar", "Isolt", "Ivar", "Ivo", "Jago", "Jarnek", "Jessamine", "Jorund", "Kaelith",
    "Katla", "Kesh", "Kolbra", "Korvath", "Kragg", "Krull", "Leofric", "Lorcan", "Lothar",
    "Lucan", "Lysander", "Mabon", "Magda", "Malgorn", "Maugrim", "Mirka", "Mordreth",
    "Morvane", "Morwen", "Nerys", "Nestor", "Nimue", "Nokk", "Norrin", "Nyxa", "Obrecht",
    "Oriel", "Orla", "Orsk", "Ossian", "Ostrava", "Pellam", "Percival", "Peregrin", "Prydd",
    "Pyke", "Quillon", "Quorra", "Ragnor", "Revna", "Rhosk", "Roderick", "Rurik", "Rusk",
    "Sabeth", "Saskia", "Selvane", "Sigrun", "Skarn", "Sorrel", "Stavros", "Sythra", "Tamsin",
    "Tarnwick", "Thane", "Thessaly", "Thorne", "Torvin", "Tybalt", "Ulfric", "Ulmo", "Ulreth",
    "Urgal", "Ursel", "Uther", "Varga", "Varnak", "Vashti", "Velka", "Velkor", "Vesper",
    "Vidar", "Vorgath", "Warrick", "Wendel", "Wilhelmina", "Wulfgar", "Wystan", "Xandor",
    "Xerxa", "Yngvar", "Yorick", "Yrsa", "Ysolde", "Yvaine", "Zaleth", "Zephra", "Zoltan",
    "Zorvek", "Zuriel",
};
static const char *const dguardian_titles[] =
{
    "the Unyielding", "the Stairwarden", "Keeper of the Deep Stair", "the Gatekeeper",
    "the Ironbound", "the Watchful", "the Grim", "the Unbroken", "the Sleepless",
    "the Hollow-Eyed", "Warden of the Dark", "the Old Sentinel", "the Last Door",
    "Stair-Holder", "the Patient", "the Unbending", "the Scarred", "the Bloodsworn",
    "the Stonehearted", "Holder of the Way Down", "the Grey Ward", "the Oathbound",
    "the Ever-Watching", "the Pitiless", "the Doorbreaker", "the Unsleeping",
    "the Long-Toothed", "Bane of Delvers", "the Ashen", "the Cold", "the Wrathful",
    "the Silent", "Keeper of Keys", "the Stair-Sworn", "the Black Warden", "the Undying",
    "the Gaunt", "the Vigilant", "Shield of the Deep", "the Merciless", "the Twice-Slain",
    "the Iron Warden", "the Bone Warden", "the Barred Way", "the Stubborn", "the Hungry",
    "the Forsaken", "Watcher Below", "the Chained", "the Faithful", "the Cruel",
    "Lord of the Landing", "the Stair-Bound", "the Bitter", "the Deep Warden",
    "the Last Guard",
};
#define DGUARD_NAMES    ( (int) ( sizeof(dguardian_names) / sizeof(dguardian_names[0]) ) )
#define DGUARD_TITLES   ( (int) ( sizeof(dguardian_titles) / sizeof(dguardian_titles[0]) ) )

static void dungeon_guardian_name( const DUNGEON_RUN *run, int f, char *buf, size_t size )
{
    DRNG gr;
    int n, t;

    drng_seed( &gr, run->seed, DRNG_ENEMIES, 700 );
    n = drng_range( &gr, 0, DGUARD_NAMES - 1 );
    t = drng_range( &gr, 0, DGUARD_TITLES - 1 );
    /* Floor by floor along the lists, by steps prime to their lengths'
       usual sizes: never the same name twice in a run. */
    n = ( n + f * 37 ) % DGUARD_NAMES;
    t = ( t + f * 11 ) % DGUARD_TITLES;
    snprintf( buf, size, "%s %s", dguardian_names[n], dguardian_titles[t] );
}

/* Five more themes: the named unique the next dungeon_mob_new makes (a
   guardian made from its own template, in its own words), or NULL. */
static const DUNIQUE *dungeon_mob_unique;

static CHAR_DATA *dungeon_mob_new( DUNGEON_RUN *run, int f, int role, int level,
                                   MOB_INDEX_DATA *look, ROOM_INDEX_DATA *room,
                                   int party, double gear )
{
    const DUNGEON_TUNING *tu = &run->tune;
    int vnum = dungeon_mob_unique != NULL ? MOB_VNUM_DUNGEON_UNIQUE   /* five more themes */
             : role == DROLE_BOSS ? MOB_VNUM_DUNGEON_BOSS
             : role == DROLE_MINI ? MOB_VNUM_DUNGEON_MINI : MOB_VNUM_DUNGEON_TRASH;
    MOB_INDEX_DATA *tmpl = get_mob_index( vnum );
    CHAR_DATA *mob;
    double hp, blow, scale, hp_mult, dmg_mult;
    bool normal;
    char buf[MAX_STRING_LENGTH];
    int i, n;

    if ( tmpl == NULL )
        return NULL;
    mob = create_mobile( tmpl );
    level = URANGE( 1, level, LEVEL_HERO + 8 );

    if ( look != NULL )
    {
        free_string( mob->short_descr );
        free_string( mob->long_descr );
        free_string( mob->description );
        free_string( mob->name );
        mob->race = look->race;
        mob->dam_type = look->dam_type;
        if ( role == DROLE_BOSS )
        {
            const DTHEME_TEXT *tt = &dungeon_run_theme( run )->text;
            DRNG pr;

            snprintf( buf, sizeof(buf), "%s boss foe %s", run->boss_name, look->player_name );
            mob->name = str_dup( buf );
            mob->short_descr = str_dup( run->boss_name );
            /* How it waits is the theme's (#POSE; phase 2a). */
            drng_seed( &pr, run->seed, DRNG_ENEMIES, 998 );
            snprintf( buf, sizeof(buf), "%s waits here, %s.\n\r", run->boss_name,
                      tt->pose.n > 0 ? tt->pose.s[drng_range( &pr, 0, tt->pose.n - 1 )]
                                     : "upon a throne of bone" );
            mob->long_descr = str_dup( buf );
        }
        else if ( vnum == MOB_VNUM_DUNGEON_UNIQUE )
        {
            /* Five more themes: a named unique's own words. */
            mob->name = str_dup( "" );
            mob->short_descr = str_dup( "" );
            mob->long_descr = str_dup( "" );
            dungeon_unique_dress( mob, dungeon_mob_unique );
        }
        else if ( role == DROLE_MINI )
        {
            /* A name of its own, and what it is after it (owner, Dec 3,
               2026): "Vorgath the Grim, a giant, stands guard here". */
            char gname[96];
            char what[MAX_INPUT_LENGTH];

            dungeon_guardian_name( run, f, gname, sizeof(gname) );
            snprintf( buf, sizeof(buf), "guardian foe %s %s", gname, look->player_name );
            mob->name = str_dup( buf );
            mob->short_descr = str_dup( gname );
            /* The look's short is written to start a sentence ("An evil
               night hag"); mid-sentence its article goes lower case. */
            snprintf( what, sizeof(what), "%s", look->short_descr );
            if ( !str_prefix( "a ", what ) || !str_prefix( "an ", what )
              || !str_prefix( "the ", what ) || !str_prefix( "some ", what ) )
                what[0] = LOWER( what[0] );
            snprintf( buf, sizeof(buf), "%s, %s, stands guard here, larger and grimmer than the rest.\n\r",
                      gname, what );
            mob->long_descr = str_dup( buf );
        }
        else
        {
            /* Every dungeon enemy answers to FOE as well as its own words. */
            snprintf( buf, sizeof(buf), "%s foe", look->player_name );
            mob->name = str_dup( buf );
            mob->short_descr = str_dup( look->short_descr );
            mob->long_descr = str_dup( look->long_descr );
        }
        mob->description = str_dup( look->description );
        if ( role == DROLE_BOSS )
            dungeon_boss_flavour( run, mob, look );     /* five more themes */
    }

    /* Strength set after creation, as the training dummy's is. Party
       scaling, the party's gear and Hard mode multiply together, each
       party multiplier under its cap (dscale_enemy; phase 2a). */
    dscale_enemy( tu, role, party, gear, run->hard, &hp_mult, &dmg_mult );
    dungeon_tier_scale( run->id, &hp_mult, &dmg_mult );     /* nightmare tiers, capped */
    scale = role == DROLE_BOSS ? tu->hp_boss : role == DROLE_MINI ? tu->hp_mini : tu->hp_trash;
    normal = !run->hard && dungeon_run_tier( run->id ) == 0;
    /* A Normal boss: a little more than a guardian's hit points (2.4
       times a world creature's where the guardian has 2), not 6. Nobody
       had ever killed one: in the test world a level 14 monk with a
       player's damage, warded, had a 1,224 hit point boss striking 31 at
       a third of its life when he fell; a level 10, 882 at a fifth
       (owner, Dec 6, 2026: "make sure the entry level normal dungeon is
       completable by the players who have tried thusfar"). */
    if ( role == DROLE_BOSS && normal )
        scale *= DUNGEON_NORMAL_BOSS_HP;
    hp = (double) dummy_typical_hp( level ) * scale * hp_mult
       * dscale_level_taper( level, role );                /* high levels (dungeon_rules.h) */
    if ( role == DROLE_ADD )
        hp *= tu->affix_summon_hp;
    blow = dungeon_curve_damage( level ) / 10.0
         * ( role == DROLE_BOSS ? tu->dmg_boss : role == DROLE_MINI ? tu->dmg_mini : tu->dmg_trash )
         * dmg_mult;
    if ( role == DROLE_BOSS && dungeon_has_affix( run, DAFFIX_STRONG ) )
        blow *= tu->affix_strong_dmg;
    /* Normal's ordinary creatures strike no harder than the world's own
       creatures of their level (dummy_typical_blow), times the party and
       gear multiplier (owner, Dec 6, 2026: "figure out why people keep
       dying so bad and fix that"). The curve above had them striking 1.5
       times the world's blow at level 10 and 2.5 times it at 50, on 0.55
       of its hit points: one at a time about a world creature's worth,
       but a patrol of three, an ambush or an alarm's pair struck two and
       three times as hard as anything a player had met at that level,
       and every death since the curve took hold (Dec 3) was to two or
       three at once. Hard and Nightmare keep the curve. */
    if ( role == DROLE_TRASH && normal )
    {
        double world = (double) dummy_typical_blow( level ) * DUNGEON_TRASH_WORLD_BLOW * dmg_mult;

        if ( blow > world )
            blow = world;
    }
    /* Its guardians and boss 1.15 times that, no more (the curve had a
       level 51 guardian striking three times the world's blow, 165 to 55;
       warded, the level 14 monk above then won five boss fights in five
       with a third to a half of his life left). */
    else if ( ( role == DROLE_MINI || role == DROLE_BOSS ) && normal )
    {
        double world = (double) dummy_typical_blow( level ) * DUNGEON_NORMAL_BIG_BLOW * dmg_mult;

        if ( role == DROLE_BOSS && dungeon_has_affix( run, DAFFIX_STRONG ) )
            world *= tu->affix_strong_dmg;
        if ( blow > world )
            blow = world;
    }
    mob->level = (sh_int) level;
    mob->max_hit = (int) URANGE( 10.0, hp, (double) POOL_MAX );
    mob->hit = mob->max_hit;
    n = 1 + level / 10;
    mob->damage[DICE_NUMBER] = (sh_int) n;
    mob->damage[DICE_TYPE] = 6;
    mob->damage[DICE_BONUS] = sh_int_clamp( (long long) UMAX( 0.0, blow - n * 3.5 ) );
    mob->hitroll = level / 3;
    /* The blow's bonus is damroll: one_hit adds GET_DAMROLL to a mobile's
       dice and never reads damage[DICE_BONUS], which create_mobile only
       copies into damroll. Set to 0 here, every dungeon creature struck
       for its dice alone -- about 21 a blow at level 51 against the 133
       meant (owner, Dec 3, 2026: "he's barely being hit by these mobs
       that are supposedly his level"). The mob row's dmg= was always the
       meant blow, so the logs never showed it. */
    mob->damroll = mob->damage[DICE_BONUS];
    for ( i = 0; i < 4; i++ )
        mob->armor[i] = 100 - 6 * level;
    if ( role == DROLE_BOSS && dungeon_has_affix( run, DAFFIX_STONESKIN ) )
    {
        /* Stoneskin: harder to hit, and every weapon's blow a third less
           (check_immune's resistance). */
        for ( i = 0; i < 4; i++ )
            mob->armor[i] = (sh_int) UMAX( -32000, mob->armor[i] - tu->affix_stone_ac * level );
        if ( tu->affix_stone_resist )
            SET_BIT( mob->res_flags, RES_WEAPON );
    }
    for ( i = 0; i < MAX_STATS; i++ )
        mob->perm_stat[i] = (sh_int) UMIN( MAX_STAT, 11 + level / 4 );
    mob->alignment = 0;
    mob->dungeon_tag = DTAG( run->id, f, role );
    char_to_room( mob, room );
    if ( role == DROLE_BOSS )
        run->boss_hp_before = 0;
    {
        /* Phase 2a: the mob row (section 9) -- the look it borrowed, its
           level, hit points, average blow and multipliers. */
        char fields[400], aff[160], hm[24], dm[24];

        snprintf( fields, sizeof(fields), "id=%d floor=%d role=%s look=%d level=%d hp=%d dmg=%d "
                  "hp_mult=%s dmg_mult=%s affixes=%s", ++run->mobs, f + 1,
                  vnum == MOB_VNUM_DUNGEON_UNIQUE ? "unique"      /* five more themes */
                  : role == DROLE_BOSS ? "boss" : role == DROLE_MINI ? "mini"
                  : role == DROLE_ADD ? "add" : "trash",
                  look != NULL ? look->vnum : 0, level, mob->max_hit,
                  (int) ( n * 3.5 + mob->damage[DICE_BONUS] ),
                  dungeon_milli( hm, sizeof(hm), hp_mult ), dungeon_milli( dm, sizeof(dm), dmg_mult ),
                  role == DROLE_BOSS ? dungeon_affix_text( run, true, aff, sizeof(aff) ) : "-" );
        dungeon_log_event( run->id, "mob", fields );
    }
    return mob;
}

static void dungeon_trap( ROOM_INDEX_DATA *room, int level, DRNG *r )
{
    static const int types[] = { STINKING_CLOUD, VOLCANIC, SHOCKER };
    ROOM_AFF_DATA *raf = alloc_mem( sizeof(*raf) );

    memset( raf, 0, sizeof(*raf) );
    raf->room       = room;
    raf->timer      = -1;           /* never wears off: room_aff_update skips it */
    raf->type       = (sh_int) types[drng_range( r, 0, 2 )];
    raf->level      = (sh_int) level;
    raf->name       = "dungeon trap";
    raf->aff_exit   = 10;           /* any way in or out */
    raf->dam_dice   = (sh_int) UMAX( 1, level / 5 );
    raf->dam_number = 4;
    raf->duration   = 2;
    room->affected = raf;
    affect_to_room( room, raf );
}

/* Wave B: personal drops, one a member (wiki/dungeon-design.md, section
   4) -- a guardian's and the boss's for the members inside the run at the
   kill (one out of the game, or up in the hall, has none), a vault's for
   every member, each rolled at the member's own level. A member out of
   the game when a floor's vaults are made is owed them: the roll is made
   into each vault's chest when they come back down (dungeon_vaults_owed;
   review, 2026-12-02 -- a QUIT member's vault rolls were lost). Runs do
   not outlive a reboot, so nothing owed needs the journal. */
static void dungeon_member_drops( DUNGEON_RUN *run, int f, int source, CHAR_DATA *to_char,
                                  OBJ_DATA *to_obj )
{
    int i;

    dungeon_loot_context( run->id, dungeon_floor_number( run, f ), run->name );
    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *gch;

        if ( !run->member[i].active )
            continue;
        if ( ( gch = dungeon_member_char( &run->member[i] ) ) == NULL )
        {
            if ( source == DLOOT_VAULT )
                run->member[i].vault_owed[f] = true;
            continue;
        }
        if ( source != DLOOT_VAULT && !dungeon_in_run( run, gch ) )
            continue;
        dungeon_drop( gch, gch->level, run->floor[f].level, source, to_char, to_obj );
    }
    dungeon_loot_context( 0, 0, NULL );
}

/* The vault rolls a member was owed (dungeon_member_drops), made now into
   each vault's chest, at their level now. A floor already freed took its
   vaults with it, as it takes anybody's unclaimed roll. */
static void dungeon_vaults_owed( DUNGEON_RUN *run, DUNGEON_MEMBER *m, CHAR_DATA *ch )
{
    int f, i;

    if ( run == NULL || m == NULL || ch == NULL || IS_NPC(ch) )
        return;
    for ( f = 0; f < DUNGEON_FLOOR_SLOTS; f++ )
    {
        DUNGEON_FLOOR *fl = &run->floor[f];

        if ( !m->vault_owed[f] )
            continue;
        m->vault_owed[f] = false;
        if ( !fl->made || fl->freed )
            continue;
        dungeon_loot_context( run->id, dungeon_floor_number( run, f ), run->name );
        for ( i = 0; i < fl->layout.count; i++ )
        {
            OBJ_DATA *chest;

            /* A vault, a secret cache, or the vault level's hoard (Dec 2026). */
            if ( ( fl->layout.room[i].feature != DFEAT_VAULT
                && fl->layout.room[i].feature != DFEAT_CACHE
                && ( f != DUNGEON_BONUS_FLOOR || i != fl->layout.stairs ) )
            ||   fl->room[i] == NULL )
                continue;
            for ( chest = fl->room[i]->contents; chest != NULL; chest = chest->next_content )
                if ( chest->pIndexData != NULL
                &&   chest->pIndexData->vnum == OBJ_VNUM_DUNGEON_CHEST )
                {
                    dungeon_drop( ch, ch->level, fl->level, DLOOT_VAULT, NULL, chest );
                    break;
                }
        }
        dungeon_loot_context( 0, 0, NULL );
    }
}

/* Lays out, builds and peoples floor f, at the highest member's level now. */
static bool dungeon_make_floor( DUNGEON_RUN *run, int f )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    const DUNGEON_TUNING *tu = &run->tune;
    DLAYOUT_PARAMS p;
    DRNG r;
    bool last = f == run->floors - 1;
    int i, d, level, party = dungeon_party_size( run ), eligible[DLAYOUT_MAX_ROOMS];
    int neligible = 0, count, extra, placed = 0, foe;
    double gear = dungeon_party_gear( run ), hp_mult, dmg_mult;
    const DUNGEON_THEME *th = dungeon_run_theme( run );
    char fields[2400];

    if ( f < 0 || f >= run->floors || fl->made )
        return false;
    fl->passage = -1;
    fl->passage_dir = -1;
    dlayout_params_of( tu, &p );    /* Dec 2026: shapes and secret rooms too */
    if ( !dlayout_generate( &fl->layout, run->seed, f, last, &p )
    ||   !dlayout_reachable( &fl->layout ) )
    {
        bug( "dungeon: floor %d could not be laid out.", f );
        return false;
    }
    /* One healing room a floor, near the entry (owner, Dec 5, 2026); none on
       the vault level. A feature of its own, so nothing is placed in it:
       no creature, event, unique, key or crawlway (each takes plain or
       listed rooms only). */
    if ( f != DUNGEON_BONUS_FLOOR && ( i = dheal_pick( &fl->layout, run->seed, f ) ) >= 0 )
        fl->layout.room[i].feature = DFEAT_HEALING;
    level = tu->rescale_per_floor ? dungeon_highest_level( run ) : run->level_start;
    level = URANGE( 1, level, LEVEL_HERO + 8 );
    fl->level = level;
    /* Hard mode: the floor's creatures stand hard_levels above it (its
       level, and so every reward's, stays the party's; phase 2a). */
    foe = level + ( run->hard ? run->tune.hard_levels : 0 )
        + dungeon_tier_levels( run->id );                   /* nightmare tiers */

    drng_seed( &r, run->seed, DRNG_ENEMIES, (uint32_t) ( f * 100 + level ) );
    for ( i = 0; i < fl->layout.count; i++ )
    {
        fl->room[i] = dungeon_room_new( run, f, i, &r, last );
        if ( fl->room[i] == NULL )
        {
            /* Free what was made: nothing is anywhere yet. */
            while ( --i >= 0 )
                extract_room( fl->room[i] );
            return false;
        }
    }
    fl->made = true;
    fl->freed = false;
    fl->entered = current_time;
    for ( i = 0; i < fl->layout.count; i++ )
        for ( d = 0; d < 4; d++ )
        {
            int to = fl->layout.room[i].exits[d];

            if ( to >= 0 )
                dungeon_exit_new( fl->room[i], d, fl->room[to],
                                  fl->layout.room[to].feature == DFEAT_VAULT
                                  || fl->layout.room[i].feature == DFEAT_VAULT );
        }
    fl->modifier = DMOD_NONE;   /* Dec 2026: set with the extras below */

    /* Features. */
    for ( i = 0; i < fl->layout.count; i++ )
    {
        OBJ_INDEX_DATA *pobj;
        OBJ_DATA *obj;

        switch ( fl->layout.room[i].feature )
        {
        case DFEAT_SHRINE:
            if ( ( pobj = get_obj_index( OBJ_VNUM_DUNGEON_SHRINE ) ) != NULL )
            {
                obj = create_object( pobj, -level );
                obj->value[0] = 0;          /* 1 once used */
                obj_to_room( obj, fl->room[i] );
            }
            break;
        case DFEAT_VAULT:
            if ( ( pobj = get_obj_index( OBJ_VNUM_DUNGEON_CHEST ) ) != NULL )
            {
                long copper = 3L * black_market_kill_value( level );

                obj = create_object( pobj, -level );
                obj_to_room( obj, fl->room[i] );
                {
                    OBJ_DATA *coins = dungeon_coin_object( copper );

                    if ( coins != NULL )
                        obj_to_obj( coins, obj );
                }
                /* Wave B: a roll for the vault, one a member, owned. */
                dungeon_member_drops( run, f, DLOOT_VAULT, NULL, obj );
            }
            break;
        case DFEAT_TRAP:
            dungeon_trap( fl->room[i], level, &r );
            break;
        case DFEAT_HEALING:
            dungeon_healing_room( run, f, fl->room[i], level, party );
            break;
        case DFEAT_ENTRY:
            /* Normal's warding shrine by the way in (owner, Dec 6, 2026:
               "add haste and sanc to the shrine at the beginning and make
               sure people see it"). Hard and Nightmare go without. */
            if ( !run->hard && dungeon_run_tier( run->id ) == 0 && f != DUNGEON_BONUS_FLOOR
            &&   ( pobj = get_obj_index( OBJ_VNUM_DUNGEON_WARD ) ) != NULL )
                obj_to_room( create_object( pobj, -level ), fl->room[i] );
            break;
        default:
            break;
        }
        if ( fl->layout.room[i].feature != DFEAT_ENTRY
        &&   fl->layout.room[i].feature != DFEAT_HEALING
        &&   fl->layout.room[i].feature != DFEAT_VAULT
        &&   fl->layout.room[i].feature != DFEAT_STAIRS
        &&   fl->layout.room[i].feature != DFEAT_GUARD
        &&   !dfeat_secret( fl->layout.room[i].feature ) )  /* Dec 2026: secret rooms stay quiet */
            eligible[neligible++] = i;
    }

    /* Enemies: about per_room a room, then +1 a room for every two extra
       members (their experience is shared out, so a party gains nothing
       by numbers). */
    count = (int) ( tu->trash_per_room * fl->layout.count + 0.5 );
    extra = (int) ( tu->party_extra_mobs * ( party - 1 ) );
    for ( i = neligible - 1; i > 0; i-- )
    {
        int j = drng_range( &r, 0, i ), tmp = eligible[i];

        eligible[i] = eligible[j];
        eligible[j] = tmp;
    }
    if ( neligible > 0 )
    {
        for ( i = 0; i < count + extra * neligible; i++ )
        {
            int at = eligible[i % neligible];
            int tl = foe + drng_range( &r, tu->trash_levels_lo, tu->trash_levels_hi );

            if ( dungeon_mob_new( run, f, DROLE_TRASH, tl, dungeon_pool_pick( th, &r, tl ),
                                  fl->room[at], party, gear ) != NULL )
                placed++;
        }
    }
    fl->trash_total = placed;
    fl->trash_dead = 0;
    if ( f == 0 )   /* phase 3a: the tattered map, to one of them */
    {
        DRNG mr;

        dungeon_map_item_place( run->id, run->seed, fl->room, fl->layout.count );
        /* And out by a kill somewhere about halfway through the floor's
           creatures, whoever carried it (owner, Dec 3, 2026): before the
           three in four that clear it. */
        drng_seed( &mr, run->seed, DRNG_MAP, 1 );
        fl->map_at = placed > 0 ? drng_range( &mr, UMAX( 1, placed * 35 / 100 ),
                                              UMAX( 1, placed * 55 / 100 ) ) : 0;
    }

    /* The guardian holds the stair (or the boss's door), and may carry the
       vault key; otherwise it lies somewhere on the floor. */
    {
        int at = last && fl->layout.guard >= 0 ? fl->layout.guard : fl->layout.stairs;
        CHAR_DATA *mini = dungeon_mob_new( run, f, DROLE_MINI, foe,
                                           dungeon_pool_pick( th, &r, foe ), fl->room[at],
                                           party, gear );
        OBJ_INDEX_DATA *pkey = get_obj_index( OBJ_VNUM_DUNGEON_KEY );

        if ( fl->layout.vaults > 0 && pkey != NULL )
        {
            OBJ_DATA *key = create_object( pkey, -level );

            /* Bound to this run: it opens no other run's vaults
               (dungeon_key_fits; review, 2026-12-02). */
            key->value[0] = run->id;

            if ( mini != NULL && drng_range( &r, 0, 1 ) == 0 )
                obj_to_char( key, mini );
            else if ( neligible > 0 )
                obj_to_room( key, fl->room[eligible[drng_range( &r, 0, neligible - 1 )]] );
            else
                obj_to_room( key, fl->room[fl->layout.entry] );
        }
        if ( mini == NULL )
            fl->mini_dead = true;
    }
    /* Five more themes: now and then a named unique (its own stream, so
       nothing above or below draws differently). */
    dungeon_unique_place( run, f, foe, eligible, neligible, party, gear );
    if ( last )
    {
        MOB_INDEX_DATA *look = dungeon_pool_pick( th, &r, foe );
        char aff[160], line[400];

        /* The boss's affixes, from the seed (dboss_affix_roll; phase 2a):
           one below level 20, two from 20, three from 40, by default. */
        run->naffix = dboss_affix_roll( tu, run->seed, foe, run->affix );
        /* Normal: none below level 20, one from it (Dec 6, 2026). Staff
           test runs keep the tuning's count, as the events' do. */
        if ( !run->hard && !run->test && dungeon_run_tier( run->id ) == 0 )
            run->naffix = foe < DUNGEON_NORMAL_AFFIX_LEVEL ? 0 : UMIN( run->naffix, 1 );
        if ( dungeon_mob_new( run, f, DROLE_BOSS, foe, look, fl->room[fl->layout.stairs],
                              party, gear ) == NULL )
            fl->boss_dead = true;
        else if ( run->naffix > 0 )
        {
            snprintf( line, sizeof(line), "{0B%s waits on this floor: %s.{00\n\r", run->boss_name,
                      dungeon_affix_text( run, false, aff, sizeof(aff) ) );
            dungeon_to_party( run, line );
        }
        dungeon_boss_flavour( run, NULL, NULL );    /* five more themes: told */
        snprintf( line, sizeof(line), "level=%d affixes=%s", foe,
                  dungeon_affix_text( run, true, aff, sizeof(aff) ) );
        dungeon_log_event( run->id, "boss-affixes", line );
    }
    dungeon_floor_extras( run, f, level, foe, party, gear );    /* Dec 2026 */
    run->current = UMAX( run->current, f );

    {
        char hm[24], dm[24];

        /* A guardian's and the boss's multipliers before the party's gear
           (g and its scale follow, from dungeon_log_party_gear). */
        dscale_enemy( tu, DROLE_BOSS, party, 0.0, run->hard, &hp_mult, &dmg_mult );
        dungeon_tier_scale( run->id, &hp_mult, &dmg_mult );     /* nightmare tiers */
        snprintf( fields, sizeof(fields), "floor=%d level=%d foe_level=%d rooms=%d trash=%d "
                  "vaults=%d shrines=%d traps=%d party=%d gear=%.2f mode=%s boss_hp_mult=%s "
                  "boss_dmg_mult=%s layout=%08x", f + 1, level, foe, fl->layout.count,
                  fl->trash_total, fl->layout.vaults, fl->layout.shrines, fl->layout.traps, party,
                  gear, dungeon_tier_mode( run->id, run->hard ),
                  dungeon_milli( hm, sizeof(hm), hp_mult ),
                  dungeon_milli( dm, sizeof(dm), dmg_mult ), dlayout_hash( &fl->layout ) );
    }
    dungeon_log_party_gear( run, gear, fields, sizeof(fields) );    /* wave B */
    dungeon_floor_fields( run, f, fields, sizeof(fields) );         /* Dec 2026 */
    dungeon_log_event( run->id, "floor-gen", fields );
    dungeon_events_floor_made( run->id, f );    /* dungeon events: packs, chests, traps */

    /* The band, rechecked as a warning only (section 2). */
    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *mch;
        int width = level < 20 ? tu->band_width_low : tu->band_width;

        if ( run->member[i].active && ( mch = dungeon_member_char( &run->member[i] ) ) != NULL
        &&   mch->level < level - width )
        {
            snprintf( fields, sizeof(fields), "floor=%d level=%d member=%d member_level=%d",
                      f + 1, level, run->member[i].serial, mch->level );
            dungeon_log_event( run->id, "band-warning", fields );
        }
    }
    return true;
}

/* ===================================================== moving and freeing */

static void dungeon_strip_keys( OBJ_DATA *list )
{
    OBJ_DATA *obj, *next;

    for ( obj = list; obj != NULL; obj = next )
    {
        next = obj->next_content;
        if ( obj->contains != NULL )
            dungeon_strip_keys( obj->contains );
        if ( dungeon_map_item_strip( obj ) )        /* phase 3a: the map too */
            continue;
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_KEY )
            extract_obj( obj );
    }
}

/* A character's keys and those of everything that follows them -- a pet
   or a mount (ch->pet), a charmie, any creature whose master or leader
   they are, wherever it stands -- at any depth of containers. A key given
   to a pet left its run with it (review, 2026-12-02). */
static void dungeon_strip_party_keys( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    if ( ch == NULL )
        return;
    dungeon_strip_keys( ch->carrying );
    if ( !IS_NPC(ch) && ch->pet != NULL )
        dungeon_strip_keys( ch->pet->carrying );
    FOR_EACH_CHARACTER( iter, wch )
        if ( IS_NPC(wch) && wch != ch && ( wch->master == ch || wch->leader == ch ) )
            dungeon_strip_keys( wch->carrying );
}

/* Whether a vault key opens the vaults of the run a room is in: only the
   run that made it (OBJ_DATA.value[0], set at the floor's making). A key
   matched by vnum alone opened every run's vaults. */
bool dungeon_key_fits( const OBJ_DATA *key, const ROOM_INDEX_DATA *room )
{
    DUNGEON_RUN *run = dungeon_run_at( room, NULL, NULL );

    return key != NULL && run != NULL && key->value[0] == run->id;
}

/* A character (and a pet beside them) to a room, looking. */
static void dungeon_move( CHAR_DATA *ch, ROOM_INDEX_DATA *to, const char *leave,
                          const char *arrive )
{
    ROOM_INDEX_DATA *from = ch->in_room;
    CHAR_DATA *pet = !IS_NPC(ch) ? ch->pet : NULL;

    if ( to == NULL || from == to )
        return;
    if ( ch->fighting != NULL )
        stop_fighting( ch, true );
    if ( leave != NULL && from != NULL )
        act( leave, ch, NULL, NULL, TO_ROOM );
    char_from_room( ch );
    char_to_room( ch, to );
    if ( arrive != NULL )
        act( arrive, ch, NULL, NULL, TO_ROOM );
    if ( pet != NULL && pet->in_room == from && from != NULL )
    {
        if ( pet->fighting != NULL )
            stop_fighting( pet, true );
        char_from_room( pet );
        char_to_room( pet, to );
    }
    do_look( ch, "auto" );
    dungeon_ward_notice( ch );
}

/* Floor f leaves the world: players and anything of theirs to `dest`, the
   run's creatures and its own things gone, then the rooms freed. */
/* A run's own fixture: the vault key, shrine, chest, light shaft and map,
   a healing room's spring and basket (Dec 5, 2026: freed floors carried
   them on to the next floor and at last into the hall), and the events'
   chests, lore books and runes. A floor's end takes these
   with it. Everything else from the dungeon's vnums -- gear, gems,
   draughts, scrolls, the pamphlet, the Warden's tokens -- may be a
   player's, and goes out to safety with them unless it is loot nobody has
   touched yet (obj->dungeon_spill: on a creature, in a chest, spilled
   from a rotted corpse). Before, a disarmed or dropped dungeon weapon, or
   a gem set down to free a hand, went with the floor (review, Dec 4,
   2026). */
bool dungeon_is_fixture( const OBJ_DATA *obj )
{
    int vnum;

    if ( obj == NULL || obj->pIndexData == NULL )
        return false;
    vnum = obj->pIndexData->vnum;
    return ( vnum >= OBJ_VNUM_DUNGEON_KEY && vnum <= OBJ_VNUM_DUNGEON_MAP )
        || vnum == OBJ_VNUM_DUNGEON_SPRING || vnum == OBJ_VNUM_DUNGEON_BASKET
        || vnum == OBJ_VNUM_DUNGEON_WARD
        || ( vnum >= OBJ_VNUM_DEVENT_CHEST && vnum <= OBJ_VNUM_DEVENT_PRIZE );
}

/* What a floor's end carries out: not a fixture, and not untouched loot. */
static bool dungeon_free_keeps( const OBJ_DATA *obj )
{
    return obj->pIndexData != NULL && !dungeon_is_fixture( obj ) && !obj->dungeon_spill;
}

/* What a floor's end destroys -- a creature's corpse, a vault's chest,
   loot nobody took -- may hold a player's thing put into it since: PUT
   into a spilled bag, a corpse or a chest (review, Dec 4, 2026: a
   rotted corpse's spilled container took the gear a player put in it
   with the floor). Whatever is not a fixture and not still marked
   untouched (dungeon_spill) goes out to dest first, at any depth, less
   any run key; coins and untouched loot stay and go with it. */
static void dungeon_free_rescue( OBJ_DATA *container, ROOM_INDEX_DATA *dest )
{
    OBJ_DATA *in, *in_next;

    for ( in = container->contains; in != NULL; in = in_next )
    {
        in_next = in->next_content;
        if ( in->item_type != ITEM_MONEY && dungeon_free_keeps( in ) )
        {
            dungeon_strip_keys( in->contains );
            obj_from_obj( in );
            obj_to_room( in, dest );
        }
        else if ( in->contains != NULL )
            dungeon_free_rescue( in, dest );
    }
}

/* A creature that dies on a dungeon floor: everything its corpse holds
   -- its loot, its coins, a map a kill's luck put there -- is untouched
   until a player takes it out, at any depth, so a rot that spills it
   (update.c) and the floor's end can tell it from what a player puts in
   (fight.c, after the corpse is filled). */
static void dungeon_mark_untouched( OBJ_DATA *list )
{
    OBJ_DATA *obj;

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        obj->dungeon_spill = true;
        if ( obj->contains != NULL )
            dungeon_mark_untouched( obj->contains );
    }
}

void dungeon_corpse_untouched( OBJ_DATA *corpse )
{
    if ( corpse != NULL && corpse->item_type == ITEM_CORPSE_NPC
    &&   corpse->in_room != NULL && dungeon_room( corpse->in_room ) )
        dungeon_mark_untouched( corpse->contains );
}

static void dungeon_free_floor( DUNGEON_RUN *run, int f, ROOM_INDEX_DATA *dest,
                                const char *why )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    LIST_ITERATOR iter;
    CHAR_DATA *wch;
    int i;

    if ( !fl->made || fl->freed )
        return;
    dungeon_events_floor_freed( run->id, f );   /* dungeon events: their state goes */
    if ( dest == NULL )
        dest = dungeon_hall();
    for ( i = 0; i < fl->layout.count; i++ )
    {
        ROOM_INDEX_DATA *room = fl->room[i];
        CHAR_DATA *ch, *ch_next;
        OBJ_DATA *obj, *obj_next;

        if ( room == NULL )
            continue;
        for ( ch = room->people; ch != NULL; ch = ch_next )
        {
            ch_next = ch->next_in_room;
            if ( IS_NPC(ch) && ch->dungeon_tag != 0 )
            {
                /* Anything it carries that was a player's goes out; its
                   own loot, never handed over, goes with it. */
                OBJ_DATA *carried, *carried_next;

                for ( carried = ch->carrying; carried != NULL; carried = carried_next )
                {
                    carried_next = carried->next_content;
                    if ( dungeon_free_keeps( carried ) )
                    {
                        dungeon_strip_keys( carried->contains );
                        obj_from_char( carried );
                        obj_to_room( carried, dest );
                    }
                }
                extract_char( ch, true );
                continue;
            }
            if ( !IS_NPC(ch) && why != NULL )
                send_to_char( why, ch );
            if ( ch->fighting != NULL )
                stop_fighting( ch, true );
            /* Out of the run altogether (a collapse): no key goes with
               anybody, a creature whose master is gone included. */
            if ( dungeon_run_at( dest, NULL, NULL ) != run )
                dungeon_strip_keys( ch->carrying );
            char_from_room( ch );
            char_to_room( ch, dest );
            if ( !IS_NPC(ch) && ch->desc != NULL )
                do_look( ch, "auto" );
        }
        for ( obj = room->contents; obj != NULL; obj = obj_next )
        {
            obj_next = obj->next_content;
            /* What a rotted creature's corpse left lying (update.c) goes
               with the floor, as the corpse would have; a creature's
               corpse and a run's fixture too. A player's thing put in
               any of them goes out first. */
            if ( obj->dungeon_spill || obj->item_type == ITEM_CORPSE_NPC
            ||   ( dungeon_is_fixture( obj ) && obj->item_type != ITEM_CORPSE_PC ) )
            {
                dungeon_free_rescue( obj, dest );
                extract_obj( obj );
                continue;
            }
            /* A player's corpse, or anything a player dropped (dungeon
               gear and gems included): carried out, less any vault key in it -- a key that left a run opened every
               vault of every run after (review, 2026-12-02). obj_to_room
               tells the corpse registry where it lies now. */
            dungeon_strip_keys( obj->contains );
            obj_from_room( obj );
            obj_to_room( obj, dest );
        }
        if ( room->affected != NULL )
            remove_room_affect( room, room->affected );
    }
    /* Nobody idle in the void comes back to a room about to be freed. */
    FOR_EACH_CHARACTER( iter, wch )
        if ( wch->was_in_room != NULL )
            for ( i = 0; i < fl->layout.count; i++ )
                if ( wch->was_in_room == fl->room[i] )
                {
                    wch->was_in_room = dest;
                    break;
                }
    fl->freed = true;
    for ( i = 0; i < fl->layout.count; i++ )
        if ( fl->room[i] != NULL )
        {
            extract_room( fl->room[i] );
            fl->room[i] = NULL;
        }
}

static void dungeon_summary( DUNGEON_RUN *run, const char *reason )
{
    char fields[1600], party[700], one[512], aff[160];
    long xp = 0;
    int qp = 0, i, floors = 0;
    double levels = 0.0;

    party[0] = '\0';
    for ( i = 0; i < run->nmembers; i++ )
    {
        const DUNGEON_MEMBER *m = &run->member[i];
        CHAR_DATA *ch = dungeon_member_char( m );

        snprintf( one, sizeof(one), "%s%d:%s:%d>%d:%+.2f%s", i > 0 ? "," : "", m->serial,
                  m->cls >= 0 && m->cls < MAX_CLASS ? class_table[m->cls].who_name : "?",
                  m->level_start, ch != NULL ? ch->level : m->level_start, m->levels,
                  m->died ? ":died" : "" );
        toc_strlcat( party, one, sizeof(party) );
        xp += m->xp;
        qp += m->qp;
        levels += m->levels;
    }
    for ( i = 0; i < run->floors; i++ )
        if ( run->floor[i].made )
            floors++;
    snprintf( fields, sizeof(fields),
              "reason=%s mode=%s theme=%.15s affixes=%s seed=%u level=%d floors=%d/%d secs=%ld "
              "xp=%ld qp=%d levels=%.2f party=%s tuning=%s/%08x overrides=%s/%08x",
              reason, dungeon_tier_mode( run->id, run->hard ), dungeon_run_theme( run )->key,
              dungeon_affix_text( run, true, aff, sizeof(aff) ), run->seed, run->level_start,
              floors, run->floors,
              (long) ( current_time - run->started ), xp, qp, levels, party,
              run->tune_version, run->tune_hash, run->over_version, run->over_hash );
    if ( !run->test )
        dungeon_log_row( "end", run->id, fields );
    dungeon_log_event( run->id, "end", fields );    /* wave B: the detail file too */
}

/* The run ends: everyone and every corpse to the hall, the floors freed. */
static void dungeon_collapse( DUNGEON_RUN *run, int why )
{
    int f, i;

    if ( !run->used )
        return;
    {
        /* nightmare tiers: an unfinished one opens nothing, and says so */
        const char *failed = dungeon_tier_failed( run->id, run->complete, dungeon_end_names[why] );

        if ( failed != NULL )
            dungeon_to_party( run, failed );
    }
    for ( f = 0; f < DUNGEON_FLOOR_SLOTS; f++ )      /* Dec 2026: the vault level too */
        dungeon_free_floor( run, f, dungeon_hall(),
                            "The dungeon shudders and folds away around you.\n\r" );
    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *ch;

        if ( ( ch = dungeon_member_char( &run->member[i] ) ) == NULL )
            continue;
        dungeon_strip_party_keys( ch );
        if ( run->member[i].active && ch->pcdata != NULL )
        {
            ch->pcdata->dungeon_run = 0;
            /* A run staff closed costs nobody their wait. */
            if ( why == DEND_CLOSE )
                ch->pcdata->dungeon_cooldown = 0;
        }
    }
    dungeon_summary( run, dungeon_end_names[why] );
    dungeon_tier_end( run->id );                    /* nightmare tiers: forgotten */
    dungeon_log_finish( run->id );
    if ( run->test )
    {
        char buf[160];

        snprintf( buf, sizeof(buf), "dungeon: test run %d ended (%s).", run->id,
                  dungeon_end_names[why] );
        log_string( buf );
    }
    run->used = false;
    dungeon_journal_save();
}

/* ======================================================= rewards */

static void dungeon_pay_qp( CHAR_DATA *ch, DUNGEON_MEMBER *m, int amount, const char *why )
{
    char buf[256];
    int granted;

    if ( amount <= 0 || ch == NULL || IS_NPC(ch) )
        return;
    if ( ch->questpoints < 0 )
        ch->questpoints = 0;
    granted = UMIN( amount, INT_MAX - ch->questpoints );
    if ( granted <= 0 )
        return;
    ch->questpoints += granted;
    m->qp += granted;
    /* Never the streak, the gamble or the quest count: the quest
       achievements stay honest (design, section 7). */
    diary_quest_points( ch, granted );
    watch_log( ch, "dungeon quest points: %d (%s)", granted, why );
    {
        /* Wave B: the pay, in the run's detail file. */
        DUNGEON_MEMBER *dm;
        DUNGEON_RUN *qrun = dungeon_run_of( ch, &dm );
        char fields[160];

        if ( qrun != NULL )
        {
            snprintf( fields, sizeof(fields), "member=%d qp=%d why=%.60s", m->serial, granted, why );
            dungeon_log_event( qrun->id, "qp", fields );
        }
    }
    snprintf( buf, sizeof(buf), "{0CYou earn %d quest point%s (%s).{00\n\r", granted,
              granted == 1 ? "" : "s", why );
    send_to_char( buf, ch );
}

/* The hero track's pay for floor f's guardian (0 = the first; the boss
   is the last floor's), by mode and Nightmare tier (dqp_hero_step). */
static int dungeon_hero_amount( const DUNGEON_RUN *run, int f )
{
    return dqp_hero_step( &run->tune, f + 1, run->hard, dungeon_run_tier( run->id ) );
}

/* The hero track's pay, through the daily cap. A level-50 character who has
   not bought Hero yet is still on the pre-Hero grind: pay 2x without the
   daily cap so finishing the last few hundred QP for Hero takes a couple of
   runs instead of stalling at the daily cap. */
static int dungeon_hero_pay( CHAR_DATA *ch, const DUNGEON_TUNING *tu, int amount )
{
    long today = (long) ( current_time / 86400 );
    int counted;

    if ( ch->level == 50 )
        return amount > 0 ? amount * 2 : 0;

    if ( ch->pcdata->dungeon_qp_day != today )
    {
        ch->pcdata->dungeon_qp_day = today;
        ch->pcdata->dungeon_qp_today = 0;
    }
    counted = ch->pcdata->dungeon_qp_today;
    amount = dqp_hero_capped( amount, &counted, tu->qp_daily_full, tu->qp_daily_half );
    ch->pcdata->dungeon_qp_today = counted;
    return amount;
}

static void dungeon_floor_clear( DUNGEON_RUN *run, int f )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    char fields[256];
    int i;

    if ( fl->cleared )
        return;
    fl->cleared = true;
    for ( i = 0; i < run->nmembers; i++ )
    {
        DUNGEON_MEMBER *m = &run->member[i];
        CHAR_DATA *ch;
        int pay = 0;

        if ( !m->active || ( ch = dungeon_member_char( m ) ) == NULL || ch->pcdata == NULL )
            continue;
        if ( m->on_floor[f] )
            achievement_count( ch, ACH_CTR_DUNGEON_FLOORS, 1 );
        if ( run->test )
            continue;
        /* At 50 and above the guardian pays instead (dungeon_pay_guardian). */
        if ( ch->level < 50 && m->floor_levels[f] > 0.0 )
        {
            pay = dqp_below50( m->floor_levels[f], run->tune.qp_per_level,
                               run->tune.qp_remort, ch->pcdata->num_remorts > 0 );
            m->floor_levels[f] = 0.0;
        }
        if ( pay > 0 )
        {
            char why[64];

            snprintf( why, sizeof(why), "floor %d cleared", f + 1 );
            dungeon_pay_qp( ch, m, pay, why );
        }
        else
            send_to_char( "The floor is cleared.\n\r", ch );
        /* renown: Dungeon Marks and bounties (dungeon_renown.c) */
        dungeon_renown_floor_cleared( ch, run->id, run->hard, dungeon_active_count( run ),
                                      m->on_floor[f] );
    }
    snprintf( fields, sizeof(fields), "floor=%d kills=%d/%d secs=%ld", f + 1, fl->trash_dead,
              fl->trash_total, (long) ( current_time - fl->entered ) );
    dungeon_log_event( run->id, "floor", fields );
}

/* At 50 and above, a floor's guardian pays each member who set foot on
   the floor, when it falls (owner, Dec 11, 2026: paid for the guardian,
   not for three in four of the floor's creatures as well). The boss is
   the last floor's (dungeon_complete). */
static void dungeon_pay_guardian( DUNGEON_RUN *run, int f )
{
    int i;

    if ( run->test )
        return;
    for ( i = 0; i < run->nmembers; i++ )
    {
        DUNGEON_MEMBER *m = &run->member[i];
        CHAR_DATA *ch;
        int pay;

        if ( !m->active || !m->on_floor[f] || ( ch = dungeon_member_char( m ) ) == NULL
        ||   ch->pcdata == NULL || ch->level < 50 )
            continue;
        pay = dungeon_hero_pay( ch, &run->tune, dungeon_hero_amount( run, f ) );
        if ( pay > 0 )
        {
            char why[64];

            snprintf( why, sizeof(why), "floor %d's guardian slain", f + 1 );
            dungeon_pay_qp( ch, m, pay, why );
        }
    }
}

/* Below 50: if the guardian falls before 75% of the floor's trash is cleared,
   pay out the XP QP earned on this floor so far and zero floor_levels[f] so a
   later 75% clear only pays for additional kills (no double-pay). */
static void dungeon_pay_guardian_below50( DUNGEON_RUN *run, int f )
{
    int i;

    if ( run->test || f < 0 || f >= DUNGEON_FLOOR_SLOTS )
        return;
    for ( i = 0; i < run->nmembers; i++ )
    {
        DUNGEON_MEMBER *m = &run->member[i];
        CHAR_DATA *ch;
        int pay;

        if ( !m->active || !m->on_floor[f] || ( ch = dungeon_member_char( m ) ) == NULL
        ||   ch->pcdata == NULL || ch->level >= 50 || m->floor_levels[f] <= 0.0 )
            continue;
        pay = dqp_below50( m->floor_levels[f], run->tune.qp_per_level,
                           run->tune.qp_remort, ch->pcdata->num_remorts > 0 );
        m->floor_levels[f] = 0.0;
        if ( pay > 0 )
        {
            char why[64];

            snprintf( why, sizeof(why), "floor %d's guardian slain", f + 1 );
            dungeon_pay_qp( ch, m, pay, why );
        }
    }
}

static bool dungeon_vaults_open( DUNGEON_RUN *run )
{
    int f, i, d;

    for ( f = 0; f < run->floors; f++ )
    {
        DUNGEON_FLOOR *fl = &run->floor[f];

        if ( !fl->made )
            return false;
        if ( fl->freed )
            continue;       /* left behind: judged when it was walked */
        for ( i = 0; i < fl->layout.count; i++ )
            if ( fl->layout.room[i].feature == DFEAT_VAULT )
                for ( d = 0; d < 4; d++ )
                {
                    int from = fl->layout.room[i].exits[d];
                    EXIT_DATA *pexit;

                    if ( from >= 0 && fl->room[from] != NULL
                    &&   ( pexit = fl->room[from]->exit[( d + 2 ) % 4] ) != NULL
                    &&   IS_SET( pexit->exit_info, EX_LOCKED ) )
                        return false;
                }
    }
    return true;
}

static void dungeon_complete( DUNGEON_RUN *run )
{
    int i, f = run->floors - 1, present = 0;
    bool deathless = true, shrine = false, full = true;
    /* At least a second: a clear's time is also its "has cleared" mark
       (dungeon_best 0 is "never", which keeps Hard mode shut), and a run
       begun and cleared inside one wall-clock second -- a test server
       answering between pulses -- would otherwise record none. */
    long secs = UMAX( 1L, (long) ( current_time - run->started ) );
    OBJ_INDEX_DATA *plight = get_obj_index( OBJ_VNUM_DUNGEON_LIGHT );

    if ( run->complete )
        return;
    run->complete = true;
    run->boss_at = current_time;
    run->collapse_at = current_time + run->tune.collapse_boss * 60;
    run->collapse_why = DEND_BOSS;
    for ( i = 0; i < run->nmembers; i++ )
    {
        if ( run->member[i].died )
            deathless = false;
        if ( run->member[i].shrine )
            shrine = true;
        if ( run->member[i].active )
            present++;
    }
    for ( i = 0; i < run->floors; i++ )
        if ( !run->floor[i].made || run->floor[i].trash_dead < run->floor[i].trash_total
        ||   !run->floor[i].mini_dead )
            full = false;
    if ( full && !dungeon_vaults_open( run ) )
        full = false;

    if ( plight != NULL && run->floor[f].made && !run->floor[f].freed )
        obj_to_room( create_object( plight, 0 ),
                     run->floor[f].room[run->floor[f].layout.stairs] );
    dungeon_to_party( run, "{0CA shaft of pale light falls from far above: the way home is open."
                           "  DUNGEON LEAVE.{00\n\r" );

    for ( i = 0; i < run->nmembers; i++ )
    {
        DUNGEON_MEMBER *m = &run->member[i];
        CHAR_DATA *ch;

        if ( !m->active || ( ch = dungeon_member_char( m ) ) == NULL || ch->pcdata == NULL )
            continue;
        /* Below 50, pay any boss-floor XP QP if the boss fell before 75% trash clear. */
        if ( !run->test && !run->floor[f].cleared && ch->level < 50 && m->floor_levels[f] > 0.0 )
        {
            int pay = dqp_below50( m->floor_levels[f], run->tune.qp_per_level,
                                   run->tune.qp_remort, ch->pcdata->num_remorts > 0 );
            m->floor_levels[f] = 0.0;
            if ( pay > 0 )
                dungeon_pay_qp( ch, m, pay, "boss slain" );
        }
        achievement_count( ch, ACH_CTR_DUNGEON_RUNS, 1 );
        if ( m->on_floor[f] )
            achievement_count( ch, ACH_CTR_DUNGEON_BOSSES, 1 );
        /* The theme's own (phase 2a: five themes, five events). */
        {
            static const struct { const char *key; achievement_event_type event; } themed[] =
            {
                { "crypt", ACHIEVEMENT_EVENT_DUNGEON_THEME_CRYPT },
                { "cave", ACHIEVEMENT_EVENT_DUNGEON_THEME_CAVE },
                { "frost", ACHIEVEMENT_EVENT_DUNGEON_THEME_FROST },
                { "ember", ACHIEVEMENT_EVENT_DUNGEON_THEME_EMBER },
                { "drowned", ACHIEVEMENT_EVENT_DUNGEON_THEME_DROWNED },
                /* Five more themes. */
                { "fungal", ACHIEVEMENT_EVENT_DUNGEON_THEME_FUNGAL },
                { "forge", ACHIEVEMENT_EVENT_DUNGEON_THEME_FORGE },
                { "jungle", ACHIEVEMENT_EVENT_DUNGEON_THEME_JUNGLE },
                { "bandit", ACHIEVEMENT_EVENT_DUNGEON_THEME_BANDIT },
                { "void", ACHIEVEMENT_EVENT_DUNGEON_THEME_VOID },
            };
            size_t t;

            for ( t = 0; t < sizeof(themed) / sizeof(themed[0]); t++ )
                if ( !str_cmp( dungeon_run_theme( run )->key, themed[t].key ) )
                    achievement_record_event( ch, themed[t].event, true );
        }
        if ( run->hard )
        {
            /* Hard mode's: completed, alone, inside 40 minutes. */
            achievement_count( ch, ACH_CTR_DUNGEON_HARD, 1 );
            if ( run->ever == 1 )
                achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_SOLO_HARD, true );
            if ( secs < 40 * 60 )
                achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_FAST_HARD, true );
        }
        if ( deathless )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_DEATHLESS, true );
        if ( run->ever == 1 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_SOLO, true );
        if ( present >= DUNGEON_MAX_PARTY )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_PARTY_FOUR, true );
        if ( secs < 30 * 60 && !run->hard )     /* "a Normal dungeon" (fast-normal) */
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_FAST, true );
        if ( run->limit_at - current_time < 60 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_LAST_LIGHT, true );
        if ( ch->level - m->level_start >= 5 )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_GREW, true );
        if ( full )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_FULL_CLEAR, true );
        if ( !shrine )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_DUNGEON_NO_SHRINE, true );
        /* The best Normal clear (a Hard clear is not one; phase 2a). */
        if ( !run->test && !run->hard
        &&   ( ch->pcdata->dungeon_best == 0 || secs < ch->pcdata->dungeon_best ) )
            ch->pcdata->dungeon_best = (int) UMIN( secs, (long) INT_MAX );
        /* nightmare tiers: the unlock, its achievements, the leaderboards */
        dungeon_tier_cleared( ch, run->id, dungeon_run_theme( run )->key, run->hard, run->test,
                              secs, run->limit_at );
        /* Theme mastery: points in the run's theme (dungeon_mastery.c). */
        dungeon_mastery_complete( ch, dungeon_run_theme( run )->key, run->hard, run->test,
                                  run->id );
        if ( !run->test && ch->level >= 50 && m->on_floor[f] )
            dungeon_pay_qp( ch, m, dungeon_hero_pay( ch, &run->tune,
                                                     dungeon_hero_amount( run, run->floors - 1 ) ),
                            "the boss slain" );
        if ( !run->test )   /* renown: Marks, the day's first, bounties (dungeon_renown.c) */
            dungeon_renown_run_complete( ch, run->id, run->hard, present,
                                         dungeon_run_theme( run )->key, secs, m->on_floor[f],
                                         m->died );
    }
    /* No save here: the caller saves the party once every reward of the
       blow is paid (dungeon_save_finished). */
}

/* One save for each member a finished run paid, after every completion
   reward -- the Nightmare unlock, mastery, Marks, quest points,
   achievements, and the boss kill's bounty credit -- so a world that
   stops abruptly keeps all of them or none (review, Dec 3, 2026: the
   unlock alone was saved, before mastery and Marks were paid). Called by
   each way a run is finished: the boss's death (dungeon_death) and staff
   RECOVER FINISH. run->complete pays once; a crashed run never reopens. */
static void dungeon_save_finished( DUNGEON_RUN *run )
{
    int i;

    for ( i = 0; i < run->nmembers; i++ )
    {
        CHAR_DATA *ch;

        if ( run->member[i].active && ( ch = dungeon_member_char( &run->member[i] ) ) != NULL
        &&   ch->pcdata != NULL )
            save_char_obj( ch );
    }
}

/* The share of a level a kill is worth before the cap. */
static double dungeon_units( DUNGEON_RUN *run, int f, int role )
{
    const DUNGEON_TUNING *tu = &run->tune;
    double nominal = tu->trash_per_room * ( tu->rooms_min + tu->rooms_max ) / 2.0;

    if ( role == DROLE_BOSS )
        return tu->w_boss;
    if ( role == DROLE_MINI )
        return tu->w_mini;
    /* The floor's trash experience, shared among however many it had. */
    return tu->w_trash * nominal / UMAX( 1, run->floor[f].trash_total );
}

static double dungeon_units_per_run( DUNGEON_RUN *run )
{
    const DUNGEON_TUNING *tu = &run->tune;
    double nominal = tu->trash_per_room * ( tu->rooms_min + tu->rooms_max ) / 2.0;
    double u = run->floors * ( nominal * tu->w_trash + tu->w_mini ) + tu->w_boss;

    return u > 0.0 ? u : 1.0;
}

/* What the character's current level costs in experience. */
static long dungeon_level_cost( CHAR_DATA *ch )
{
    long cost;

    if ( ch->level < LEVEL_HERO )
        return exp_per_level( ch, ch->pcdata->points );
    {
        sh_int was = ch->level;
        long next = next_xp_level( ch ), prev;

        ch->level = sh_int_clamp( was - 1 );
        prev = next_xp_level( ch );
        ch->level = was;
        cost = next - prev;
    }
    return cost > 0 ? cost : 10000;
}

#define DUNGEON_XP_KILL_FLOOR   100.0   /* experience: the least a kill pays */

/* A Nightmare tier's factor on experience: 1 + xp.nightmare per x tier, at
   most its cap; 1 for no tier (owner, Dec 6, 2026: more experience in Hard
   and Nightmare). */
static double dungeon_xp_factor( const DUNGEON_RUN *run )
{
    int tier = dungeon_run_tier( run->id );
    double f;

    if ( tier <= 0 )
        return 1.0;
    f = 1.0 + run->tune.nm_xp_per * tier;
    return f < run->tune.nm_xp_cap ? f : run->tune.nm_xp_cap;
}

/* The most levels a run pays: Hard's own cap (xp.cap.hard) or Normal's,
   raised by a Nightmare tier's factor. */
static double dungeon_xp_cap( const DUNGEON_RUN *run )
{
    return ( run->hard ? run->tune.cap_hard : run->tune.cap_levels ) * dungeon_xp_factor( run );
}

bool dungeon_award_kill( CHAR_DATA *gch, CHAR_DATA *victim, int members )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;
    const DUNGEON_TUNING *tu;
    double units, gap, offered, paid, cut, cost;
    int f, role, xp, rested = 0, was_level;
    long before, accepted;
    char buf[MAX_STRING_LENGTH];

    if ( victim == NULL || !IS_NPC(victim) || victim->dungeon_tag == 0 )
        return false;
    /* A dungeon creature pays by the run's rules or not at all. */
    if ( gch == NULL || IS_NPC(gch) || gch->pcdata == NULL
    ||   ( run = dungeon_run_by_id( DTAG_ID( victim->dungeon_tag ) ) ) == NULL
    ||   ( m = dungeon_member_of( run, gch ) ) == NULL )
        return true;
    tu = &run->tune;
    f = DTAG_FLOOR( victim->dungeon_tag );
    role = DTAG_ROLE( victim->dungeon_tag );
    if ( f >= run->floors || role == DROLE_ADD )
        return true;            /* a summoner's add pays nothing (phase 2a) */
    units = dungeon_units( run, f, role );
    /* Hard mode's creatures stand hard_levels up; its budget is its own
       row (xp.run.*.hard), so the gap is judged from where they would
       stand in Normal (phase 2a). A Nightmare tier's levels come off
       the same way: they inflated the pay up to half again (review,
       Dec 4, 2026). */
    gap = dxp_gap_weight( victim->level - ( run->hard ? tu->hard_levels : 0 )
                          - dungeon_tier_levels( run->id ), gch->level, role );
    cost = (double) dungeon_level_cost( gch );
    if ( gch->level == 50 || gch->level >= 54 + gch->pcdata->num_remorts
    ||   gch->level >= LEVEL_IMMORTAL )
        return true;            /* experience stops here (gain_exp) */
    if ( gch->level >= LEVEL_HERO )
        offered = units * ( ( run->hard ? tu->run_hero_hard : tu->run_hero_normal )
                            / dungeon_units_per_run( run ) ) * gap / cost;
    else
        offered = units * ( ( run->hard ? tu->run_levels_hard : tu->run_levels_normal )
                            / dungeon_units_per_run( run ) ) * gap;
    /* Nightmare pays more (dungeon_xp_factor), before the floor below
       (owner, Dec 6, 2026). */
    offered *= dungeon_xp_factor( run );
    /* Every kill at least DUNGEON_XP_KILL_FLOOR experience (owner, Dec 3,
       2026: "every kill should at least give 100 experience", "100+ seems
       to be something players look for in their leveling"): an ordinary
       creature drawn a few levels under you paid as little as 12. Still
       under the run's cap and taper below. A summoner's add and a kill
       with no level gap weight (far beneath you) pay nothing, as before. */
    if ( gap > 0.0 && offered < DUNGEON_XP_KILL_FLOOR / cost )
        offered = DUNGEON_XP_KILL_FLOOR / cost;
    {
        double xp_cap = dungeon_xp_cap( run );

        paid = dxp_after_cap( offered, m->levels, tu->kill_max, xp_cap, tu->cap_taper,
                             &cut );
        xp = (int) UMIN( paid * cost + 0.5, (double) INT_MAX / 4 );
        /* Rested experience: if there is a run cap, only well below the taper
           so the cap never takes it; when uncapped (xp_cap <= 0), always apply. */
        if ( xp > 0 && ( xp_cap <= 0.0 || m->levels + 2.0 * paid <= xp_cap * tu->cap_taper ) )
            rested = rest_xp_bonus( gch, xp );
    }
    if ( cut > 0.0005 )
    {
        char fields[768];

        snprintf( fields, sizeof(fields), "member=%d cut=%.4f gained=%.3f", m->serial, cut,
                  m->levels );
        dungeon_log_event( run->id, "xp-cut", fields );
    }
    if ( xp + rested <= 0 )
        return true;
    if ( rested > 0 )
        snprintf( buf, sizeof(buf), "You receive %d experience points (%d of them rested).\n\r",
                  xp + rested, rested );
    else
        snprintf( buf, sizeof(buf), "You receive %d experience points.\n\r", xp );
    send_to_char( buf, gch );
    before = gch->exp;
    was_level = gch->level;
    playlog_exp_as( "dungeon" );
    gain_exp( gch, xp + rested );
    accepted = gch->exp - before;
    m->levels += paid + rested / cost;
    if ( was_level < 50 )
        m->floor_levels[f] += paid + rested / cost;
    m->xp += accepted;
    {
        /* Wave B: what the kill paid (the floor and run rows add it up). */
        char fields[160];

        long tenk = lround( URANGE( 0.0, paid, 100.0 ) * 10000.0 );

        snprintf( fields, sizeof(fields), "member=%d floor=%d xp=%ld levels=%ld.%04ld", m->serial,
                  f + 1, accepted, tenk / 10000, tenk % 10000 );
        dungeon_log_event( run->id, "xp", fields );
    }
    progress_kill( gch, victim, xp, rested, accepted, members, 0 );
    diary_kill( gch, victim );
    return true;
}

/* A death in a dungeon: a creature's counts toward its floor, a member's
   costs the run its deathless clear. */
void dungeon_death( CHAR_DATA *victim, CHAR_DATA *killer )
{
    DUNGEON_RUN *run;
    DUNGEON_FLOOR *fl;
    int f, role;

    if ( victim == NULL )
        return;
    if ( !IS_NPC(victim) )
    {
        DUNGEON_MEMBER *m;

        if ( ( run = dungeon_run_of( victim, &m ) ) != NULL && dungeon_in_run( run, victim ) )
        {
            char fields[96];

            m->died = true;
            dungeon_map_item_strip_char( victim );  /* phase 3a: it never leaves */
            snprintf( fields, sizeof(fields), "member=%d floor=%d", m->serial, run->current + 1 );
            dungeon_log_event( run->id, "death", fields );
            /* Owner, Dec 6, 2026: a player died twice on his first night
               in the dungeons and spent a quarter of an hour looking for
               his corpse, then started a new run, not knowing DUNGEON
               RETURN would have taken him back. Say both as it happens. */
            send_to_char( "Your corpse stays here with what you carried.  DUNGEON RETURN takes\n\r"
                          "you back down to your party while the run lasts.  If the party moves\n\r"
                          "on, your corpse is carried down to their floor; when the run ends, out\n\r"
                          "to the Dungeon Warden's Hall.  WHERE CORPSE tells you where it lies.\n\r",
                          victim );
        }
        return;
    }
    if ( victim->dungeon_tag == 0
    ||   ( run = dungeon_run_by_id( DTAG_ID( victim->dungeon_tag ) ) ) == NULL )
        return;
    f = DTAG_FLOOR( victim->dungeon_tag );
    role = DTAG_ROLE( victim->dungeon_tag );
    if ( f >= run->floors && f != DUNGEON_BONUS_FLOOR )    /* Dec 2026: the vault level's drop */
        return;
    fl = &run->floor[f];
    victim->dungeon_tag = 0;        /* counted once */
    {
        /* Wave B: the kill row, then an ordinary enemy's drop for the
           member whose kill it was, shared; a guardian's and the boss's
           one a member, owned. */
        CHAR_DATA *receiver = killer;

        if ( receiver != NULL && IS_NPC(receiver) && receiver->master != NULL )
            receiver = receiver->master;
        if ( f == 0 && role == DROLE_TRASH && fl->trash_dead + 1 == fl->map_at )
            dungeon_map_item_claim( victim, run->id, fl->room, fl->layout.count );
        dungeon_map_item_found( victim, receiver );     /* phase 3a */
        {
            /* Wave B: the kill, by the killer's serial. */
            char fields[160];

            snprintf( fields, sizeof(fields), "floor=%d role=%s level=%d hp=%d killer=%d",
                      f + 1, dungeon_unique_mob( victim ) ? "unique"    /* five more themes */
                      : role == DROLE_BOSS ? "boss" : role == DROLE_MINI ? "mini"
                      : role == DROLE_ADD ? "add" : "trash",
                      victim->level, victim->max_hit,
                      receiver != NULL && receiver->pcdata != NULL && !is_staff( receiver )
                      ? receiver->pcdata->serial : 0 );
            dungeon_log_event( run->id, "kill", fields );
        }
        if ( role == DROLE_BOSS || role == DROLE_MINI )
            dungeon_member_drops( run, f, role == DROLE_BOSS ? DLOOT_BOSS : DLOOT_MINI,
                                  victim, NULL );
        else if ( role == DROLE_TRASH && receiver != NULL && !IS_NPC(receiver) )
        {
            dungeon_loot_context( run->id, f + 1, run->name );
            dungeon_drop( receiver, receiver->level, fl->level, DLOOT_TRASH, victim, NULL );
            dungeon_loot_context( 0, 0, NULL );
        }
        dungeon_floor_kill( run, f, victim, killer, receiver );    /* Dec 2026: modifiers */
        /* Dungeon events: a champion's, an elite's, a mimic's or the
           runner's own drop, a chest's wave or a challenge won. */
        dungeon_events_death( victim, receiver, run->id, f );
    }
    switch ( role )
    {
    case DROLE_TRASH:
        fl->trash_dead++;
        break;
    case DROLE_MINI:
        if ( dungeon_unique_mob( victim ) )
            break;          /* five more themes: a unique holds nothing shut */
        if ( !fl->mini_dead && f < run->floors - 1 )
            dungeon_pay_guardian( run, f );
        fl->mini_dead = true;
        if ( f < run->floors - 1 && !fl->stairs_open && fl->made && !fl->freed )
        {
            ROOM_INDEX_DATA *stairs = fl->room[fl->layout.stairs];

            /* The stair down appears; it leads nowhere until somebody takes
               it, when the floor below is made (dungeon_move_refused). */
            fl->stairs_open = true;
            if ( stairs != NULL && stairs->exit[DIR_DOWN] == NULL )
                dungeon_exit_new( stairs, DIR_DOWN, stairs, false );
            dungeon_to_party( run, "{0CWith the guardian fallen, the stair down lies open.{00\n\r" );
            /* And where it is, to each on the floor (owner, Dec 3, 2026). */
            {
                int k, g;

                for ( k = 0; k < run->nmembers; k++ )
                {
                    CHAR_DATA *mch;

                    if ( run->member[k].active
                    &&   ( mch = dungeon_member_char( &run->member[k] ) ) != NULL
                    &&   dungeon_run_at( mch->in_room, &g, NULL ) == run && g == f )
                        dungeon_stair_way( run, f, mch );
                }
            }
        }
        break;
    case DROLE_BOSS:
        fl->boss_dead = true;
        dungeon_complete( run );
        break;
    default:
        break;
    }
    if ( f < run->floors && fl->mini_dead && fl->trash_dead * 100 >= 75 * fl->trash_total )
        dungeon_floor_clear( run, f );
    if ( role == DROLE_MINI && !dungeon_unique_mob( victim )
    &&   f < run->floors - 1 && !fl->cleared )
        dungeon_pay_guardian_below50( run, f );
    if ( !run->test )       /* renown: bounty progress for each member inside */
    {
        int i;

        for ( i = 0; i < run->nmembers; i++ )
        {
            CHAR_DATA *mch = run->member[i].active ? dungeon_member_char( &run->member[i] ) : NULL;

            /* A named unique stands in a guardian's role but is not the
               floor's guardian: a kill, not a guardian's (review, Dec 4,
               2026). */
            if ( mch != NULL && dungeon_in_run( run, mch ) )
                dungeon_renown_kill( mch, role == DROLE_MINI && dungeon_unique_mob( victim )
                                          ? DROLE_TRASH : role );
        }
    }
    if ( role == DROLE_BOSS && run->complete )
        dungeon_save_finished( run );   /* every reward of the blow is paid */
}

/* ======================================================= the hooks */

/* A vault's iron door, shut and locked, in a run that is going: its key
   is the only way through it, from either side. PASS DOOR and ghost form
   walked through one and DOORBASH broke one (review, 2026-12-02); PICK
   meets its pickproof lock. */
bool dungeon_vault_lock( const ROOM_INDEX_DATA *room, const EXIT_DATA *pexit )
{
    return pexit != NULL && pexit->key == OBJ_VNUM_DUNGEON_KEY
        && IS_SET(pexit->exit_info, EX_CLOSED) && IS_SET(pexit->exit_info, EX_LOCKED)
        && dungeon_room( room );
}

/* Walking out past a creature is not leaving it behind (owner, Dec 3,
   2026: "we don't want players able to just run through the dungeon and
   farm the guardians only"). A player who tries to leave a room by a real
   way while one of its creatures that would strike first stands idle --
   the arrival grace or the luck of the aggression roll kept it back --
   may be caught: it lunges into the way and the fight begins there. A
   chance, not a wall (owner: "not every single one forcing you to fight
   if you're quick", "it can also look at luck"): one roll a try, half
   the time, less by DUNGEON_SLIP_LUCK for each point of luck held
   (clover_luck), and a slip that only luck made says so. Staff, a fight
   already on, a ghost and an escape's grace (abilities_hero.c) pass, and
   a creature that cannot see you does not lunge. Only a way that would
   let you through: a shut door, a vault's locked one, a wizard's lock, a
   way you cannot see or the stair its guardian still holds refuses the
   step on its own, and a try at one is no walking out (review, Dec 4,
   2026: a try at a locked vault door drew the lunge, then was refused). */
#define DUNGEON_HELD_PCT        50
#define DUNGEON_SLIP_LUCK       12      /* luck 3: 14 in a hundred */

static bool dungeon_way_passable( CHAR_DATA *ch, int door, DUNGEON_RUN *run, int f, int idx )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    EXIT_DATA *pexit = ch->in_room->exit[door];

    if ( pexit == NULL || pexit->u1.to_room == NULL || IS_SET(pexit->exit_info, EX_SECRET)
    ||   IS_SET(pexit->exit_info, EX_WIZLOCKED) || !can_see_room( ch, pexit->u1.to_room ) )
        return false;
    if ( IS_SET(pexit->exit_info, EX_CLOSED)
    &&   ( !IS_AFFECTED(ch, AFF_PASS_DOOR) || dungeon_vault_lock( ch->in_room, pexit ) ) )
        return false;
    if ( door == DIR_DOWN && idx == fl->layout.stairs && f < run->floors - 1 && !fl->mini_dead )
        return false;
    if ( fl->passage >= 0 && door == fl->passage_dir && f < run->floors && idx == fl->passage
    &&   run->floor[DUNGEON_BONUS_FLOOR].made && run->floor[DUNGEON_BONUS_FLOOR].freed )
        return false;
    return true;
}

static bool dungeon_held_back( CHAR_DATA *ch, int door, DUNGEON_RUN *run, int f, int idx )
{
    CHAR_DATA *mob;
    int chance;

    if ( IS_NPC(ch) || is_staff( ch ) || ch->fighting != NULL || IS_AFFECTED2(ch, AFF2_GHOST)
    ||   escape_grace_holds( ch ) || door < 0 || door > DIR_SOUTHWEST
    ||   !dungeon_way_passable( ch, door, run, f, idx ) )
        return false;
    for ( mob = ch->in_room->people; mob != NULL; mob = mob->next_in_room )
        if ( IS_NPC(mob) && mob->dungeon_tag != 0 && IS_SET(mob->act, ACT_AGGRESSIVE)
        &&   mob->fighting == NULL && IS_AWAKE(mob) && !IS_AFFECTED(mob, AFF_CALM)
        &&   !IS_AFFECTED(mob, AFF_CHARM) && !is_cowering( mob ) && can_see( mob, ch ) )
        {
            int roll = number_percent( );

            chance = DUNGEON_HELD_PCT - DUNGEON_SLIP_LUCK * clover_luck( ch );
            if ( roll > chance )
            {
                /* Luck alone saved it: say so (owner, Dec 3, 2026). */
                if ( roll <= DUNGEON_HELD_PCT )
                    act( "{0ALuck is with you: you slip past $N before it can lunge.{00",
                         ch, NULL, mob, TO_CHAR );
                return false;           /* quick, or lucky: away */
            }
            act( "$N lunges into your path before you can get away!", ch, NULL, mob, TO_CHAR );
            act( "$N lunges into $n's path.", ch, NULL, mob, TO_ROOM );
            ch->dungeon_arrive = 0;
            multi_hit( mob, ch, TYPE_UNDEFINED );
            return true;
        }
    return false;
}

bool dungeon_move_refused( CHAR_DATA *ch, int door )
{
    DUNGEON_RUN *run;
    DUNGEON_FLOOR *fl;
    DUNGEON_MEMBER *m;
    int f, idx;

    if ( ch == NULL || ( run = dungeon_run_at( ch->in_room, &f, &idx ) ) == NULL )
        return false;
    if ( dungeon_held_back( ch, door, run, f, idx ) )
        return true;
    fl = &run->floor[f];
    /* Dec 2026: the side passage to the vault level, a compass way. */
    if ( fl->passage >= 0 && door == fl->passage_dir && f < run->floors && idx == fl->passage )
        return dungeon_bonus_descend( run, f, ch );
    /* Into a vault or out of one through its locked door: only the key.
       Staff, as everywhere, pass. */
    if ( door >= 0 && door <= DIR_SOUTHWEST && !is_staff( ch )
    &&   ( IS_AFFECTED(ch, AFF_PASS_DOOR) || IS_AFFECTED2(ch, AFF2_GHOST) )
    &&   dungeon_vault_lock( ch->in_room, ch->in_room->exit[door] ) )
    {
        act( "The vault's iron $d is bound shut: only its key opens it.", ch, NULL,
             ch->in_room->exit[door]->keyword, TO_CHAR );
        return true;
    }
    if ( door == DIR_DOWN && idx == fl->layout.stairs && f < run->floors - 1 )
    {
        if ( !fl->mini_dead )
        {
            if ( !IS_NPC(ch) )
                send_to_char( "The stair's guardian still stands.  Nothing goes down while it "
                              "does.\n\r", ch );
            return true;
        }
        if ( !run->floor[f + 1].made )
        {
            /* Only a member opens the floor below. */
            if ( IS_NPC(ch) || dungeon_member_of( run, ch ) == NULL )
                return true;
            if ( !dungeon_make_floor( run, f + 1 ) )
            {
                send_to_char( "The stair is blocked by fallen stone.\n\r", ch );
                return true;
            }
            if ( ch->in_room->exit[DIR_DOWN] != NULL )
                ch->in_room->exit[DIR_DOWN]->u1.to_room = dungeon_floor_entry( run, f + 1 );
            run->floor[f + 1].entered = current_time;
        }
        if ( ( m = dungeon_member_of( run, ch ) ) != NULL )
            dungeon_floor_arrive( run, m, ch, f + 1 );     /* Dec 2026: told its modifier */
        return false;
    }
    return false;
}

bool dungeon_pk_refused( CHAR_DATA *ch, CHAR_DATA *victim )
{
    CHAR_DATA *a = ch, *v = victim;

    if ( ch == NULL || victim == NULL || ch->in_room == NULL || victim->in_room == NULL )
        return false;
    if ( IS_NPC(a) && a->master != NULL && !IS_NPC(a->master)
    &&   ( IS_AFFECTED(a, AFF_CHARM) || IS_SET(a->act, ACT_PET) ) )
        a = a->master;
    if ( IS_NPC(v) && v->master != NULL && !IS_NPC(v->master)
    &&   ( IS_AFFECTED(v, AFF_CHARM) || IS_SET(v->act, ACT_PET) ) )
        v = v->master;
    if ( IS_NPC(a) || IS_NPC(v) || a == v )
        return false;
    return dungeon_room( ch->in_room ) || dungeon_room( victim->in_room );
}

bool dungeon_travel_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *to )
{
    /* Into a run, or out of one, by magic: never. The ways in are the
       warden's, and the way out is DUNGEON LEAVE. */
    return dungeon_room( to ) || ( ch != NULL && dungeon_room( ch->in_room ) );
}

/* A run's room, or a runtime vnum nothing holds now (a run a reboot
   ended), is the hall; a room a built area really has at that vnum is
   itself (tests/test_wide_vnums.py numbers one from 40000). */
static int dungeon_hall_for( int vnum )
{
    ROOM_INDEX_DATA *room;

    if ( !dungeon_vnum( vnum ) )
        return vnum;
    room = get_room_index( vnum );
    return room == NULL || dungeon_room( room ) ? ROOM_VNUM_DUNGEON_HALL : vnum;
}

int dungeon_saved_room( CHAR_DATA *ch, int vnum )
{
    UNUSED_PARAM(ch);
    return dungeon_hall_for( vnum );
}

int dungeon_loaded_room( int vnum )
{
    return dungeon_hall_for( vnum );
}

ROOM_INDEX_DATA *dungeon_corpse_room( int vnum )
{
    return dungeon_vnum( vnum ) ? dungeon_hall() : NULL;
}

const char *dungeon_where_text( CHAR_DATA *viewer, CHAR_DATA *victim )
{
    static char buf[160];
    DUNGEON_RUN *run;
    int f;

    if ( victim == NULL || victim->in_room == NULL )
        return "somewhere";
    if ( ( run = dungeon_run_at( victim->in_room, &f, NULL ) ) == NULL
    ||   ( viewer != NULL && dungeon_run_at( viewer->in_room, NULL, NULL ) == run ) )
        return victim->in_room->name;
    snprintf( buf, sizeof(buf), "in a dungeon (%.60s%s, floor %d)", run->name,
              run->hard ? ", Hard" : "", dungeon_floor_number( run, f ) );
    return buf;
}

/* WHERE CORPSE: "in a dungeon (Name, floor N)" for a room on a run's
   floor, NULL anywhere else (act_info.c). */
const char *dungeon_room_where( const ROOM_INDEX_DATA *room )
{
    static char buf[160];
    DUNGEON_RUN *run;
    int f;

    if ( room == NULL || ( run = dungeon_run_at( room, &f, NULL ) ) == NULL )
        return NULL;
    snprintf( buf, sizeof(buf), "in a dungeon (%.60s%s, floor %d)", run->name,
              run->hard ? ", Hard" : "", dungeon_floor_number( run, f ) );
    return buf;
}

bool dungeon_where_hidden( CHAR_DATA *viewer, CHAR_DATA *victim )
{
    DUNGEON_RUN *mine;

    if ( viewer == NULL || victim == NULL )
        return false;
    mine = dungeon_run_at( viewer->in_room, NULL, NULL );
    return mine != NULL && dungeon_run_at( victim->in_room, NULL, NULL ) != mine;
}

void dungeon_login( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    int i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    /* Item sets: the bonuses of what is worn, never saved, made again. */
    dungeon_set_refresh( ch, true );
    /* A vault key goes no further than its run: one saved by a QUIT inside
       is gone at the next login unless that run is still open (review,
       2026-12-02). */
    run = ch->pcdata->dungeon_run != 0 ? dungeon_run_by_id( ch->pcdata->dungeon_run ) : NULL;
    if ( run == NULL || dungeon_member_of( run, ch ) == NULL )
        dungeon_strip_party_keys( ch );
    if ( ch->pcdata->dungeon_run == 0 )
        return;
    if ( run != NULL && dungeon_member_of( run, ch ) != NULL )
    {
        send_to_char( "Your dungeon run is still open: DUNGEON RETURN takes you back.\n\r", ch );
        return;
    }
    for ( i = 0; i < dungeon_ncrashed; i++ )
        if ( dungeon_crashed[i] == ch->pcdata->dungeon_run )
        {
            ch->pcdata->dungeon_cooldown = 0;
            send_to_char( "The dungeon you were in was lost when the world stopped.  Hollis "
                          "Vane waives\n\ryour wait: you may start another at once.\n\r", ch );
            break;
        }
    ch->pcdata->dungeon_run = 0;
}

/* ================================== mob protection (Dec 2, 2026) */
/*
 * A run's creatures -- every one with a dungeon tag: ordinary enemies,
 * summoned adds, the guardians, the boss -- leave it only by dying. A
 * mortal may not bottle one (trap the soul), charm or dominate one (a
 * charmie can be ORDERed to hand over a key, or led out), lift what one
 * carries (STEAL), or Farslay one from outside its run. Staff keep PURGE,
 * SLAY, TRANSFER and the rest. And a guardian or boss that is gone from
 * the world without a kill never opens a stair or ends a run: the tick
 * stands it up again at its post (dungeon_update), and DUNGEON RECOVER is
 * staff's way out of a floor that cannot be put right. A trap the soul
 * bottled the boss and the run paid its completion (review, 2026-12-02).
 */

static DUNGEON_RUN *dungeon_staff_run( CHAR_DATA *ch, char *argument );

bool dungeon_creature( const CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->dungeon_tag != 0;
}

bool dungeon_trash_mob( const CHAR_DATA *ch )
{
    return dungeon_creature( ch ) && ch->pIndexData != NULL
        && ch->pIndexData->vnum == MOB_VNUM_DUNGEON_TRASH;
}

/* True, and said to ch (msg, or the default), when ch may not take victim
   out of its run by anything but a kill. */
bool dungeon_creature_kept( CHAR_DATA *ch, CHAR_DATA *victim, const char *msg )
{
    if ( !dungeon_creature( victim ) || is_staff( ch ) )
        return false;
    if ( ch != NULL )
        act( msg != NULL ? msg : "$N belongs to the dungeon: only a kill takes $M from it.",
             ch, NULL, victim, TO_CHAR );
    return true;
}

/* Farslay from outside a creature's run: refused. Read inside the run it
   is an instant kill like a fatality (a boss takes it as one hard blow,
   dungeon_boss_cheats_death). */
bool dungeon_farslay_refused( CHAR_DATA *ch, CHAR_DATA *victim )
{
    DUNGEON_RUN *run;

    if ( !dungeon_creature( victim ) || is_staff( ch ) )
        return false;
    run = dungeon_run_by_id( DTAG_ID( victim->dungeon_tag ) );
    if ( run != NULL && dungeon_in_run( run, ch ) )
        return false;
    if ( ch != NULL )
        act( "The blade circles $N once and falls: the dungeon's creatures fall only to those "
             "inside it.", ch, NULL, victim, TO_CHAR );
    return true;
}

/* What a creature carries -- a guardian's vault key, the tattered map --
   is won by its death: a mortal steals none of it (coins aside). That it
   gives, drops or puts away none of it while it lives is can_drop_obj's
   (handler.c). */
bool dungeon_steal_refused( CHAR_DATA *ch, CHAR_DATA *victim, const char *what )
{
    if ( !dungeon_creature( victim ) || is_staff( ch ) || what == NULL
    ||   !str_cmp( what, "platinum" ) || !str_cmp( what, "gold" )
    ||   !str_cmp( what, "silver" ) || !str_cmp( what, "copper" ) )
        return false;
    act( "$N holds what $E carries too close to lift: in the dungeon, you win it.",
         ch, NULL, victim, TO_CHAR );
    return true;
}

/* A creature of floor f with the given role, alive anywhere in the world
   (its floor first, then everywhere: staff may have TRANSFERed it). */
static bool dungeon_role_alive( const DUNGEON_RUN *run, int f, int role )
{
    const DUNGEON_FLOOR *fl = &run->floor[f];
    LIST_ITERATOR iter;
    CHAR_DATA *wch;
    int k;

#define DROLE_IS( c ) ( IS_NPC(c) && (c)->dungeon_tag != 0 && DTAG_ID( (c)->dungeon_tag ) == run->id \
                        && DTAG_FLOOR( (c)->dungeon_tag ) == f && DTAG_ROLE( (c)->dungeon_tag ) == role \
                        && !( role == DROLE_MINI && dungeon_unique_mob( c ) ) )   /* a unique is no guardian */
    for ( k = 0; k < fl->layout.count; k++ )
        for ( wch = fl->room[k] != NULL ? fl->room[k]->people : NULL; wch != NULL;
              wch = wch->next_in_room )
            if ( DROLE_IS( wch ) )
                return true;
    FOR_EACH_CHARACTER( iter, wch )
        if ( wch->in_room != NULL && DROLE_IS( wch ) )
            return true;
#undef DROLE_IS
    return false;
}

/* The living creature of floor f with the given role, wherever it is. */
static CHAR_DATA *dungeon_role_mob( const DUNGEON_RUN *run, int f, int role )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    FOR_EACH_CHARACTER( iter, wch )
        if ( wch->in_room != NULL && IS_NPC(wch) && wch->dungeon_tag != 0
        &&   DTAG_ID( wch->dungeon_tag ) == run->id && DTAG_FLOOR( wch->dungeon_tag ) == f
        &&   DTAG_ROLE( wch->dungeon_tag ) == role
        &&   !( role == DROLE_MINI && dungeon_unique_mob( wch ) ) )   /* a unique is no guardian */
            return wch;
    return NULL;
}

/* Whether any vault key of this run is still in the world. */
static bool dungeon_run_key_exists( const DUNGEON_RUN *run )
{
    LIST_ITERATOR iter;
    OBJ_DATA *obj;

    FOR_EACH_OBJECT( iter, obj )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_KEY
        &&   obj->value[0] == run->id )
            return true;
    return false;
}

/* A guardian (or the boss) at its post again, for one that vanished: a
   look of the theme at the floor's foe level, scaled for the party now.
   A guardian whose floor has vaults and whose run's key went with it
   carries a new key. */
static bool dungeon_stand_again( DUNGEON_RUN *run, int f, int role )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    bool last = f == run->floors - 1;
    int at = role == DROLE_MINI && last && fl->layout.guard >= 0 ? fl->layout.guard
                                                                   : fl->layout.stairs;
    int foe = fl->level + ( run->hard ? run->tune.hard_levels : 0 )
            + dungeon_tier_levels( run->id );       /* nightmare tiers, as the floor's own */
    OBJ_INDEX_DATA *pkey = get_obj_index( OBJ_VNUM_DUNGEON_KEY );
    CHAR_DATA *mob;
    DRNG r;

    if ( at < 0 || at >= fl->layout.count || fl->room[at] == NULL )
        return false;
    drng_seed( &r, run->seed, DRNG_ENEMIES, (uint32_t) ( 9000 + f * 10 + role ) );
    mob = dungeon_mob_new( run, f, role, foe, dungeon_pool_pick( dungeon_run_theme( run ), &r, foe ),
                           fl->room[at], dungeon_party_size( run ), dungeon_party_gear( run ) );
    if ( mob == NULL )
        return false;
    if ( role == DROLE_MINI && fl->layout.vaults > 0 && pkey != NULL
    &&   !dungeon_run_key_exists( run ) )
    {
        OBJ_DATA *key = create_object( pkey, -fl->level );

        key->value[0] = run->id;
        obj_to_char( key, mob );
    }
    act( "$n takes up its post again.", mob, NULL, NULL, TO_ROOM );
    return true;
}

/* The tick found a guardian or boss gone without a kill: nothing opens,
   nothing is paid; it stands again, said to staff and logged. If it
   cannot, the floor stays shut and staff are told how to open it. */
static void dungeon_vanished( DUNGEON_RUN *run, int f, int role )
{
    static int said_for[DUNGEON_MAX_RUNS];  /* the run/floor/role last said stuck */
    char buf[MAX_STRING_LENGTH], fields[96];
    const char *what = role == DROLE_BOSS ? "boss" : "guardian";
    int key = DTAG( run->id, f, role );

    if ( dungeon_stand_again( run, f, role ) )
    {
        snprintf( buf, sizeof(buf), "Dungeon run #%d floor %d: the %s left the world without a "
                  "kill; it stands again (nothing opened, nothing paid).", run->id, f + 1, what );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
        snprintf( fields, sizeof(fields), "floor=%d role=%s result=respawned", f + 1,
                  role == DROLE_BOSS ? "boss" : "mini" );
        dungeon_log_event( run->id, "vanish", fields );
        dungeon_to_party( run, role == DROLE_BOSS
                          ? "{0BThe dungeon's master takes its throne again: only its death ends "
                            "this run.{00\n\r"
                          : "{0BThe stair's guardian takes up its post again: only its death "
                            "opens the way.{00\n\r" );
        said_for[run->slot] = 0;
        return;
    }
    if ( said_for[run->slot] == key )
        return;
    said_for[run->slot] = key;
    snprintf( buf, sizeof(buf), "Dungeon run #%d floor %d: the %s left the world without a kill and "
              "could not stand again; the floor stays shut.  DUNGEON RECOVER %d %s opens it.",
              run->id, f + 1, what, run->id, role == DROLE_BOSS ? "FINISH" : "OPEN" );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
    snprintf( fields, sizeof(fields), "floor=%d role=%s result=stuck", f + 1,
              role == DROLE_BOSS ? "boss" : "mini" );
    dungeon_log_event( run->id, "vanish", fields );
}

/* A living creature taken away by staff's choice: its keys to the floor
   of its room (they stay the run's), then gone without a kill. */
static void dungeon_take_away( CHAR_DATA *mob )
{
    OBJ_DATA *obj, *obj_next;

    for ( obj = mob->carrying; obj != NULL; obj = obj_next )
    {
        obj_next = obj->next_content;
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_KEY
        &&   mob->in_room != NULL )
        {
            obj_from_char( obj );
            obj_to_room( obj, mob->in_room );
        }
    }
    mob->dungeon_tag = 0;
    act( "$n fades from the dungeon.", mob, NULL, NULL, TO_ROOM );
    extract_char( mob, true );
}

/*
 * DUNGEON RECOVER <run> [OPEN|FINISH] (trust 65): a floor a guardian or
 * boss left without a kill. Alone: what the party's floor holds, and a
 * vanished one stood up now rather than at the tick. OPEN: the floor's
 * guardian counts as gone and its stair opens -- no drop, no experience,
 * and no quest points for clearing the floor. FINISH (the last floor):
 * the boss counts as slain and the run completes with its completion
 * rewards (quest points and achievements, as a kill pays them; no boss
 * drop) -- the one mode that pays. Each is logged and goes to WIZINFO.
 */
static void dungeon_recover( CHAR_DATA *ch, char *argument )
{
    char idword[MAX_INPUT_LENGTH], mode[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH], fields[96];
    DUNGEON_RUN *run;
    DUNGEON_FLOOR *fl;
    CHAR_DATA *mob;
    bool last;
    int f;

    argument = one_argument( argument, idword );
    one_argument( argument, mode );
    if ( get_trust( ch ) < L5 )
    {
        send_to_char( "Recovering a run wants trust 65.\n\r", ch );
        return;
    }
    if ( idword[0] == '\0' )
    {
        send_to_char( "DUNGEON RECOVER <run> [OPEN|FINISH]\n\r", ch );
        return;
    }
    if ( ( run = dungeon_staff_run( ch, idword ) ) == NULL )
        return;
    f = run->current;
    fl = &run->floor[f];
    last = f == run->floors - 1;
    if ( !fl->made || fl->freed )
    {
        send_to_char( "That run's floor is not made.\n\r", ch );
        return;
    }
    if ( mode[0] == '\0' )
    {
        int pass;

        for ( pass = 0; pass < ( last ? 2 : 1 ); pass++ )
        {
            int role = pass == 0 ? DROLE_MINI : DROLE_BOSS;
            bool dead = role == DROLE_MINI ? fl->mini_dead : fl->boss_dead;
            const char *what = role == DROLE_BOSS ? "boss" : "guardian";

            if ( dead )
                snprintf( buf, sizeof(buf), "Floor %d: the %s is dead.\n\r", f + 1, what );
            else if ( ( mob = dungeon_role_mob( run, f, role ) ) != NULL )
                snprintf( buf, sizeof(buf), "Floor %d: the %s is alive in room %d%s.\n\r", f + 1,
                          what, mob->in_room->vnum,
                          dungeon_run_at( mob->in_room, NULL, NULL ) == run ? "" : ", outside its run" );
            else if ( dungeon_stand_again( run, f, role ) )
            {
                snprintf( buf, sizeof(buf), "Floor %d: the %s was gone without a kill; it stands "
                          "again.\n\r", f + 1, what );
                snprintf( fields, sizeof(fields), "floor=%d role=%s result=respawned how=recover",
                          f + 1, role == DROLE_BOSS ? "boss" : "mini" );
                dungeon_log_event( run->id, "vanish", fields );
            }
            else
                snprintf( buf, sizeof(buf), "Floor %d: the %s is gone and could not stand again: "
                          "RECOVER %d %s.\n\r", f + 1, what, run->id, role == DROLE_BOSS ? "FINISH"
                          : "OPEN" );
            send_to_char( buf, ch );
        }
        return;
    }
    if ( !str_cmp( mode, "open" ) )
    {
        if ( fl->mini_dead )
        {
            send_to_char( "That floor's guardian is already gone; nothing to open.\n\r", ch );
            return;
        }
        if ( ( mob = dungeon_role_mob( run, f, DROLE_MINI ) ) != NULL )
            dungeon_take_away( mob );
        fl->mini_dead = true;
        fl->cleared = true;     /* no quest points for this floor's clear */
        if ( !last && !fl->stairs_open )
        {
            ROOM_INDEX_DATA *stairs = fl->room[fl->layout.stairs];

            fl->stairs_open = true;
            if ( stairs != NULL && stairs->exit[DIR_DOWN] == NULL )
                dungeon_exit_new( stairs, DIR_DOWN, stairs, false );
        }
        dungeon_to_party( run, last ? "{0CThe warden waves the guardian's post aside.{00\n\r"
                                    : "{0CThe warden opens the stair down.{00\n\r" );
    }
    else if ( !str_cmp( mode, "finish" ) )
    {
        if ( !last )
        {
            send_to_char( "FINISH is for the boss's floor; the run is not there yet.\n\r", ch );
            return;
        }
        if ( fl->boss_dead || run->complete )
        {
            send_to_char( "That run's boss is already dead.\n\r", ch );
            return;
        }
        if ( ( mob = dungeon_role_mob( run, f, DROLE_BOSS ) ) != NULL )
            dungeon_take_away( mob );
        fl->boss_dead = true;
        dungeon_complete( run );
        dungeon_save_finished( run );
    }
    else
    {
        send_to_char( "DUNGEON RECOVER <run> [OPEN|FINISH]\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf), "Dungeon RECOVER %s by %s: run #%d floor %d (%s).",
              !str_cmp( mode, "open" ) ? "OPEN" : "FINISH", ch->name, run->id, f + 1,
              !str_cmp( mode, "open" ) ? "stair opened, nothing paid"
                                       : "the run completed with its rewards" );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
    snprintf( fields, sizeof(fields), "floor=%d mode=%s", f + 1,
              !str_cmp( mode, "open" ) ? "open" : "finish" );
    dungeon_log_event( run->id, "recover", fields );
    snprintf( buf, sizeof(buf), "Run #%d floor %d: %s.\n\r", run->id, f + 1,
              !str_cmp( mode, "open" ) ? "the guardian's post is open, nothing paid"
                                       : "the boss counts as slain and the run is complete" );
    send_to_char( buf, ch );
}
/* =========================== end of mob protection (Dec 2, 2026) */

/* ======================================================= the clock */

/* ================================================== Hermie's rescue */

/*
 * Hermie flies down to a member who is struggling in a standard run (owner,
 * Dec 5, 2026): never Hard mode, never a Nightmare tier. Any sign counts --
 * under a quarter of their hit points, three flights from a fight on the
 * floor, a death in this run, or a floor that has taken over half an hour
 * (the target is 6 to 20 minutes). She casts haste and sanctuary, says
 * something encouraging about the dungeons and their gear, pats them on
 * the head and flies off: once a member a floor, and never to someone
 * asleep (they are mending already). Test worlds turn her off
 * (TOC_NO_DUNGEON_HERMIE, set by tests/live_mud.py unless a test clears it).
 */
#define HERMIE_FLEES        3           /* flights on one floor */
#define HERMIE_SLOW_SECS    ( 30 * 60 ) /* a floor taking this long */
#define HERMIE_TICKS        10          /* how long her spells last */

void dungeon_note_flee( CHAR_DATA *ch )
{
    DUNGEON_MEMBER *m = NULL;
    DUNGEON_RUN *run;
    int f = -1;

    if ( ch == NULL || IS_NPC(ch) || ( run = dungeon_run_of( ch, &m ) ) == NULL || m == NULL )
        return;
    /* Only a flight inside the run, counted on the floor it happened on:
       a member fleeing a fight in the world (out on a portal, back in the
       hall) or on the vault level is not struggling on the run's floor. */
    if ( ch->in_room == NULL || dungeon_run_at( ch->in_room, &f, NULL ) != run
    ||   f < 0 || f >= DUNGEON_FLOOR_SLOTS )
        return;
    m->flees[f]++;
}

/* Why this member is struggling on the run's floor now, or NULL. */
static const char *dungeon_hermie_why( const DUNGEON_RUN *run, const DUNGEON_MEMBER *m,
                                       const CHAR_DATA *ch )
{
    const DUNGEON_FLOOR *fl = &run->floor[run->current];

    if ( ch->max_hit > 0 && ch->hit * 4 < ch->max_hit )
        return "low-hp";
    if ( m->flees[run->current] >= HERMIE_FLEES )
        return "flees";
    if ( m->died )
        return "died";
    if ( fl->entered > 0 && current_time - fl->entered > HERMIE_SLOW_SECS )
        return "slow-floor";
    return NULL;
}

/* Cast one of her spells on ch unless it is already on them, at most
   HERMIE_TICKS long. True if it was cast. */
static bool dungeon_hermie_cast( CHAR_DATA *ch, const char *spell, long aff )
{
    AFFECT_DATA *paf;
    int sn = skill_lookup( spell );

    if ( sn < 0 || skill_table[sn].spell_fun == NULL
    ||   is_affected( ch, sn ) || IS_AFFECTED( ch, aff ) )
        return false;
    ( *skill_table[sn].spell_fun )( sn, UMAX( ch->level, 30 ), ch, (void *) ch );
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == sn && paf->duration > HERMIE_TICKS )
            paf->duration = HERMIE_TICKS;
    return is_affected( ch, sn );
}

static void dungeon_hermie_visit( DUNGEON_RUN *run, DUNGEON_MEMBER *m, CHAR_DATA *ch,
                                  const char *why )
{
    static const char *const cheer[] =
    {
        "The dungeons are hard on everybody at first, sweetie.  Every floor you "
        "clear drops gear made for your class -- keep going!",
        "Don't you give up on me now!  The guardians and the vaults carry the good "
        "pieces, and a few runs from now this will feel easy.",
        "Chin up!  Each run makes you stronger: better gear, and gems for its "
        "sockets.  Keep at it.",
        "You're doing better than you think.  Finish the floor, grab what drops, "
        "and you'll walk the next one taller.",
    };
    MOB_INDEX_DATA *idx = get_mob_index( MOB_VNUM_SPELLUP );
    const char *name = idx != NULL && idx->short_descr != NULL && idx->short_descr[0] != '\0'
                     ? idx->short_descr : "Hermie";
    char buf[MAX_STRING_LENGTH], fields[200];
    bool haste, sanc;

    snprintf( buf, sizeof(buf), "{0CA flutter of wings: %s swoops down out of the dark and "
              "lands beside you.{00\n\r", name );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "{0CA flutter of wings: %s swoops down out of the dark and "
              "lands beside $n.{00", name );
    act( buf, ch, NULL, NULL, TO_ROOM );

    haste = dungeon_hermie_cast( ch, "haste", AFF_HASTE );
    sanc = dungeon_hermie_cast( ch, "sanctuary", AFF_SANCTUARY );

    snprintf( buf, sizeof(buf), "%s says, '%s'", name,
              cheer[number_range( 0, (int) ( sizeof(cheer) / sizeof(cheer[0]) ) - 1 )] );
    act( buf, ch, NULL, NULL, TO_CHAR );
    act( buf, ch, NULL, NULL, TO_ROOM );
    snprintf( buf, sizeof(buf), "%s says, 'Take the warding shrine by every floor's "
              "stair, and there's a healing room near the start of every floor: sleep there, "
              "eat and drink, then go get that gear!'", name );
    act( buf, ch, NULL, NULL, TO_CHAR );
    act( buf, ch, NULL, NULL, TO_ROOM );
    snprintf( buf, sizeof(buf), "%s pats you on the head.", name );
    act( buf, ch, NULL, NULL, TO_CHAR );
    snprintf( buf, sizeof(buf), "%s pats $n on the head.", name );
    act( buf, ch, NULL, NULL, TO_ROOM );
    snprintf( buf, sizeof(buf), "{0C%s flutters back up into the dark and is gone.{00", name );
    act( buf, ch, NULL, NULL, TO_CHAR );
    act( buf, ch, NULL, NULL, TO_ROOM );

    m->hermie[run->current] = true;
    snprintf( fields, sizeof(fields), "member=%d floor=%d why=%s haste=%d sanctuary=%d",
              m->serial, dungeon_floor_number( run, run->current ), why, haste ? 1 : 0,
              sanc ? 1 : 0 );
    dungeon_log_event( run->id, "hermie", fields );
}

void dungeon_hermie_round( void )
{
    int i, j;

    if ( getenv( "TOC_NO_DUNGEON_HERMIE" ) != NULL )
        return;
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
    {
        DUNGEON_RUN *run = &dungeon_runs[i];

        if ( !run->used || run->complete || run->hard || run->collapse_why != 0
        ||   dungeon_run_tier( run->id ) != 0
        ||   run->current < 0 || run->current >= DUNGEON_FLOOR_SLOTS
        ||   !run->floor[run->current].made )
            continue;
        for ( j = 0; j < run->nmembers; j++ )
        {
            DUNGEON_MEMBER *m = &run->member[j];
            CHAR_DATA *ch;
            const char *why;
            int floor = -1;

            if ( !m->active || m->hermie[run->current]
            ||   ( ch = dungeon_member_char( m ) ) == NULL || ch->in_room == NULL
            ||   dungeon_run_at( ch->in_room, &floor, NULL ) != run || floor != run->current
            ||   ch->position <= POS_SLEEPING || IS_AFFECTED2( ch, AFF2_GHOST )
            ||   ( why = dungeon_hermie_why( run, m, ch ) ) == NULL )
                continue;
            dungeon_hermie_visit( run, m, ch, why );
        }
    }
}

void dungeon_update( void )
{
    int i, f;

    dungeon_log_tick();     /* wave B: detail files flushed, gear rows */
    dungeon_portal_tick();  /* phase 3b: portals expire */
    dungeon_sets_tick();    /* item sets: worn bonuses put right after a death */

    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
    {
        DUNGEON_RUN *run = &dungeon_runs[i];
        DUNGEON_FLOOR *fl;
        int present = 0, j;
        bool anyone_died = false;

        if ( !run->used )
            continue;
        fl = &run->floor[run->current];

        /* Mob protection (Dec 2, 2026): a guardian or boss gone from the
           world without a kill (a PURGE, a bottle) opens nothing and pays
           nothing. Only dungeon_death sets mini_dead/boss_dead; one that
           vanished stands again at its post (dungeon_vanished). */
        if ( fl->made && !fl->freed )
        {
            if ( !fl->mini_dead && !dungeon_role_alive( run, run->current, DROLE_MINI ) )
                dungeon_vanished( run, run->current, DROLE_MINI );
            if ( run->current == run->floors - 1 && !fl->boss_dead && !run->complete
            &&   !dungeon_role_alive( run, run->current, DROLE_BOSS ) )
                dungeon_vanished( run, run->current, DROLE_BOSS );
        }

        for ( j = 0; j < run->nmembers; j++ )
        {
            CHAR_DATA *ch;

            if ( run->member[j].died )
                anyone_died = true;
            if ( run->member[j].active && ( ch = dungeon_member_char( &run->member[j] ) ) != NULL
            &&   dungeon_in_run( run, ch ) )
                present++;
        }
        if ( present == 0 && dungeon_portal_holds( run->id ) )
            present = 1;    /* phase 3b: a waiting portal holds the run open */

        /* Floors above the party, once nobody is on them. */
        for ( f = 0; f < run->current; f++ )
        {
            DUNGEON_FLOOR *up = &run->floor[f];
            bool someone = false;
            int k;

            if ( !up->made || up->freed )
                continue;
            for ( k = 0; k < up->layout.count && !someone; k++ )
            {
                CHAR_DATA *rch;

                for ( rch = up->room[k]->people; rch != NULL; rch = rch->next_in_room )
                    if ( !IS_NPC(rch) )
                    {
                        someone = true;
                        break;
                    }
            }
            if ( !someone && dungeon_bonus_occupied( run, f ) )    /* Dec 2026 */
                someone = true;
            if ( !someone )
            {
                if ( run->bonus_parent == f )   /* Dec 2026: its vault level with it */
                    dungeon_free_floor( run, DUNGEON_BONUS_FLOOR,
                                        dungeon_floor_entry( run, run->current ), NULL );
                dungeon_free_floor( run, f, dungeon_floor_entry( run, run->current ), NULL );
            }
        }

        if ( present == 0 && run->collapse_at == 0 )
        {
            run->collapse_at = current_time + run->tune.collapse_empty * 60;
            run->collapse_why = anyone_died ? DEND_WIPE : DEND_EMPTY;
        }
        else if ( present > 0 && run->collapse_at != 0
        &&        ( run->collapse_why == DEND_EMPTY || run->collapse_why == DEND_WIPE ) )
        {
            run->collapse_at = 0;
            run->collapse_why = DEND_NONE;
        }

        if ( current_time >= run->limit_at )
        {
            dungeon_to_party( run, "{0BTime is up: the dungeon collapses.{00\n\r" );
            dungeon_collapse( run, DEND_LIMIT );
            continue;
        }
        if ( !run->warned && run->limit_at - current_time <= 5 * 60 )
        {
            run->warned = true;
            dungeon_to_party( run, "{0BThe dungeon groans: five minutes before it collapses.{00\n\r" );
        }
        if ( run->collapse_at != 0 && current_time >= run->collapse_at )
            dungeon_collapse( run, run->collapse_why );
    }
}

/* ======================================================= the commands */

static int dungeon_cooldown_left( CHAR_DATA *ch )
{
    long left = (long) ( ch->pcdata->dungeon_cooldown - current_time );

    return left > 0 ? (int) UMIN( left, (long) INT_MAX ) : 0;
}

/* Why a character may not go in, or NULL. */
static const char *dungeon_refusal( CHAR_DATA *ch, bool test, char *buf, size_t size )
{
    if ( dungeon_run_of( ch, NULL ) != NULL )
    {
        snprintf( buf, size, "%s is already in a dungeon.", ch->name );
        return buf;
    }
    if ( test )
        return NULL;
    {
        int min_lv = ( !IS_NPC( ch ) && ch->pcdata != NULL && ch->pcdata->num_remorts > 0 )
                     ? UMIN( tune_now.band_min_level, 3 ) : tune_now.band_min_level;
        if ( ch->level < min_lv || ch->level > LEVEL_HERO + 8 )
        {
            snprintf( buf, size, "%s must be level %d to %d.", ch->name, min_lv,
                      LEVEL_HERO + 8 );
            return buf;
        }
    }
    if ( IS_QUESTOR( ch ) )
    {
        snprintf( buf, size, "%s has an AQUEST contract out; finish or give it up first.",
                  ch->name );
        return buf;
    }
    if ( dungeon_cooldown_left( ch ) > 0 )
    {
        int left = dungeon_cooldown_left( ch );

        snprintf( buf, size, "%s must wait %d more minute%s.", ch->name, ( left + 59 ) / 60,
                  ( left + 59 ) / 60 == 1 ? "" : "s" );
        return buf;
    }
    return NULL;
}

/* One character from each connection (tests set TOC_DUNGEON_ANY_ADDRESS,
   every client being 127.0.0.1). */
static bool dungeon_address_taken( CHAR_DATA *ch, const char *addr )
{
    int i, j;

    if ( addr == NULL || addr[0] == '\0' || getenv( "TOC_DUNGEON_ANY_ADDRESS" ) != NULL )
        return false;
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( dungeon_runs[i].used && !dungeon_runs[i].test )
            for ( j = 0; j < dungeon_runs[i].nmembers; j++ )
                if ( dungeon_runs[i].member[j].active
                &&   str_cmp( dungeon_runs[i].member[j].name, ch->name )
                &&   !strcmp( dungeon_runs[i].member[j].addr, addr ) )
                    return true;
    return false;
}

static void dungeon_add_member( DUNGEON_RUN *run, CHAR_DATA *ch )
{
    DUNGEON_MEMBER *m;
    int i;

    /* One who LEFT and JOINs again takes up their own place: what they
       gained stays counted, so the cap and the quest points are the run's,
       not a fresh five levels (review, 2026-12-02). */
    for ( i = 0; i < run->nmembers; i++ )
        if ( !run->member[i].active && !str_cmp( run->member[i].name, ch->name ) )
        {
            m = &run->member[i];
            if ( ch->desc != NULL )
                toc_strlcpy( m->addr, ch->desc->addr_text, sizeof(m->addr) );
            m->active = true;
            ch->pcdata->dungeon_run = run->id;
            if ( !run->test )
                ch->pcdata->dungeon_cooldown = current_time + run->tune.start_cooldown * 60;
            return;
        }
    m = &run->member[run->nmembers++];
    memset( m, 0, sizeof(*m) );
    toc_strlcpy( m->name, ch->name, sizeof(m->name) );
    m->serial = player_serial( ch );
    if ( ch->desc != NULL )
        toc_strlcpy( m->addr, ch->desc->addr_text, sizeof(m->addr) );
    m->cls = ch->class;
    m->level_start = ch->level;
    m->remorts = ch->pcdata->num_remorts;
    m->active = true;
    run->ever++;
    ch->pcdata->dungeon_run = run->id;
    if ( !run->test )
        ch->pcdata->dungeon_cooldown = current_time + run->tune.start_cooldown * 60;
}

static DUNGEON_RUN *dungeon_new_run( bool test, int level, bool hard )
{
    int i;

    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
        if ( !dungeon_runs[i].used )
        {
            DUNGEON_RUN *run = &dungeon_runs[i];
            const DTHEME_TEXT *tt;

            memset( run, 0, sizeof(*run) );
            run->used = true;
            run->test = test;
            run->slot = i;
            run->id = dungeon_next_id++;
            if ( dungeon_next_id >= DUNGEON_ID_MAX )
                dungeon_next_id = 1;
            run->seed = dungeon_pending_seed != 0 ? dungeon_pending_seed
                      : (uint32_t) number_range( 1, 1000000000 ); /* below 2^30: number_range doubles a power of two past it */
            dungeon_pending_seed = 0;
            run->tune = tune_now;
            run->tune_hash = tune_hash;
            run->over_hash = over_hash;
            snprintf( run->tune_version, sizeof(run->tune_version), "%s", tune_version );
            snprintf( run->over_version, sizeof(run->over_version), "%s", over_version );
            /* Hard mode: five floors and the longer limit (phase 2a). */
            run->hard = hard;
            run->floors = hard ? run->tune.floors_hard : run->tune.floors_normal;
            run->floors = URANGE( 1, run->floors, DUNGEON_MAX_FLOORS );
            run->started = current_time;
            run->limit_at = current_time
                          + ( hard ? run->tune.limit_hard : run->tune.limit_normal ) * 60;
            run->level_start = level;
            /* The theme: staff's choice for this one run (DUNGEON THEME), or
               drawn from the seed by the tuning's themes row. */
            {
                const char *keys[DUNGEON_THEME_MAX];
                int k;

                for ( k = 0; k < dungeon_ntheme; k++ )
                    keys[k] = dungeon_themes[k].key;
                run->theme = dungeon_pending_theme >= 0 && dungeon_pending_theme < dungeon_ntheme
                           ? dungeon_pending_theme
                           : dtheme_pick( tune_effective, run->seed, keys, dungeon_ntheme );
                if ( run->theme < 0 )
                    run->theme = 0;
                dungeon_pending_theme = -1;
            }
            /* Dec 2026: the vault level's floor from the seed, and staff's
               modifier for this one run (DUNGEON MODIFIER). */
            run->bonus_parent = dbonus_floor( &run->tune, run->seed, run->floors );
            run->forced_modifier = dungeon_pending_modifier;
            dungeon_pending_modifier = -1;
            dungeon_log_begin( run->id, test );     /* wave B: its detail file */
            tt = &dungeon_run_theme( run )->text;
            {
                DRNG r;

                drng_seed( &r, run->seed, DRNG_ENEMIES, 999 );
                snprintf( run->name, sizeof(run->name), "%s",
                          tt->names.s[drng_range( &r, 0, tt->names.n - 1 )] );
                /* Five more themes: from #BOSSES, or an older theme's
                   #BOSSNAME and #EPITHET (dtheme_boss_pick). */
                run->boss_entry = dtheme_boss_pick( tt, &r, run->boss_name,
                                                    sizeof(run->boss_name) );
            }
            return run;
        }
    return NULL;
}

static void dungeon_enter( DUNGEON_RUN *run, CHAR_DATA *ch )
{
    DUNGEON_MEMBER *m = dungeon_member_of( run, ch );

    dungeon_move( ch, dungeon_floor_entry( run, run->current ),
                  "$n follows Hollis Vane through the iron grille and down the stair.",
                  "$n comes down the stair." );
    if ( m != NULL )
        dungeon_floor_arrive( run, m, ch, run->current );  /* Dec 2026: told its modifier */
    dungeon_vaults_owed( run, m, ch );
}

/* Hard mode opens to a character who has cleared a Normal run (their best
   Normal clear is on record), and to staff (phase 2a; the design left the
   unlock open). */
static bool dungeon_hard_open( CHAR_DATA *ch )
{
    return is_staff( ch ) || ( ch->pcdata != NULL && ch->pcdata->dungeon_best > 0 );
}

static void dungeon_start( CHAR_DATA *ch, bool test, int test_level, bool hard, int tier )
{
    CHAR_DATA *party[DUNGEON_MAX_PARTY + 1], *gch;
    DUNGEON_RUN *run;
    char buf[MAX_STRING_LENGTH], why[256], fields[512];
    int n = 0, i, level = 0, width;

    if ( dungeon_run_of( ch, NULL ) != NULL )
    {
        send_to_char( "You are already in a dungeon (DUNGEON STATUS).\n\r", ch );
        return;
    }
    if ( !test )
    {
        if ( ch->in_room == NULL || ch->in_room->vnum != ROOM_VNUM_DUNGEON_HALL )
        {
            send_to_char( "Hollis Vane opens the dungeons in his hall under the great oak: "
                          "from the centre\n\rof the Oak Tree Square go DOWN, then EAST.\n\r", ch );
            return;
        }
        for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
            if ( !IS_NPC(gch) && is_same_group( gch, ch ) )
            {
                if ( n >= DUNGEON_MAX_PARTY )
                {
                    send_to_char( "Four at most go down together.\n\r", ch );
                    return;
                }
                party[n++] = gch;
            }
    }
    else
        party[n++] = ch;

    for ( i = 0; i < n; i++ )
    {
        const char *refusal = dungeon_refusal( party[i], test, why, sizeof(why) );

        if ( refusal != NULL )
        {
            snprintf( buf, sizeof(buf), "%s\n\r", refusal );
            send_to_char( buf, ch );
            return;
        }
        if ( hard && !test && !dungeon_hard_open( party[i] ) )
        {
            snprintf( buf, sizeof(buf), "%s has not cleared a Normal dungeon yet: Hard mode opens "
                      "to each of you after your first.\n\r", party[i]->name );
            send_to_char( buf, ch );
            return;
        }
        if ( !test && dungeon_tier_refuses( party[i], ch, tier, false ) )  /* nightmare tiers */
            return;
        if ( !test && party[i]->desc != NULL
        &&   dungeon_address_taken( party[i], party[i]->desc->addr_text ) )
        {
            snprintf( buf, sizeof(buf), "Somebody from %s's connection is in a dungeon already: "
                      "one character a connection.\n\r", party[i]->name );
            send_to_char( buf, ch );
            return;
        }
        if ( !test && party[i]->desc != NULL && getenv( "TOC_DUNGEON_ANY_ADDRESS" ) == NULL )
        {
            int j;

            for ( j = 0; j < i; j++ )
                if ( party[j]->desc != NULL
                &&   !strcmp( party[j]->desc->addr_text, party[i]->desc->addr_text ) )
                {
                    send_to_char( "Two of you share a connection: one character a connection "
                                  "goes down.\n\r", ch );
                    return;
                }
        }
        level = UMAX( level, party[i]->level );
    }
    if ( test )
        level = test_level > 0 ? test_level : UMIN( ch->level, LEVEL_HERO + 8 );
    width = level < 20 ? tune_now.band_width_low : tune_now.band_width;
    for ( i = 0; i < n && !test; i++ )
        if ( party[i]->level < level - width )
        {
            snprintf( buf, sizeof(buf), "%s is more than %d levels below the highest of you.\n\r",
                      party[i]->name, width );
            send_to_char( buf, ch );
            return;
        }
    if ( ( run = dungeon_new_run( test, level, hard ) ) == NULL )
    {
        send_to_char( "Every dungeon is taken just now; try again shortly.\n\r", ch );
        return;
    }
    for ( i = 0; i < n; i++ )
        dungeon_add_member( run, party[i] );
    dungeon_tier_begin( run->id, tier, test, run->started, &run->limit_at );  /* nightmare tiers */
    if ( !dungeon_make_floor( run, 0 ) )
    {
        dungeon_tier_end( run->id );                /* nightmare tiers */
        for ( i = 0; i < n; i++ )
        {
            party[i]->pcdata->dungeon_run = 0;
            party[i]->pcdata->dungeon_cooldown = 0;
        }
        run->used = false;
        dungeon_log_finish( run->id );
        send_to_char( "The stair is blocked by fallen stone; try again.\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf), "{0CHollis Vane unlocks the grille.  \"%s,\" he says.\n\r"
              "\"Mind the stairs: they go one way.%s\"{00\n\r", run->name,
              hard ? "  And it is a hard one: five floors, and worse below." : "" );
    for ( i = 0; i < n; i++ )
    {
        send_to_char( buf, party[i] );
        dungeon_tier_announce( party[i], run->id );     /* nightmare tiers */
        dungeon_enter( run, party[i] );
        save_char_obj( party[i] );
    }
    snprintf( fields, sizeof(fields), "mode=%s theme=%.15s seed=%u level=%d party=%d "
              "tuning=%s/%08x overrides=%s/%08x", dungeon_tier_mode( run->id, run->hard ),
              dungeon_run_theme( run )->key, run->seed, level, n, run->tune_version,
              run->tune_hash, run->over_version, run->over_hash );
    if ( !test )
        dungeon_log_row( "start", run->id, fields );
    {
        /* Wave B: the party in full, by serial, with its gear. */
        char detail[2400];

        snprintf( detail, sizeof(detail), "%s", fields );
        dungeon_log_party_gear( run, dungeon_party_gear( run ), detail, sizeof(detail) );
        dungeon_log_event( run->id, "run", detail );
    }
    dungeon_theme_row( run );   /* five more themes: the theme row */
    dungeon_journal_save();
}

static void dungeon_join( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], why[256], buf[MAX_STRING_LENGTH];
    LIST_ITERATOR iter;
    CHAR_DATA *leader = NULL, *wch;
    DUNGEON_RUN *run;
    const char *refusal;
    int width, level;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        send_to_char( "Join whose run?  DUNGEON JOIN <leader>.\n\r", ch );
        return;
    }
    if ( ch->in_room == NULL || ch->in_room->vnum != ROOM_VNUM_DUNGEON_HALL )
    {
        send_to_char( "Ask Hollis Vane, in his hall under the oak (DOWN from the Oak Tree "
                      "Square, then EAST).\n\r", ch );
        return;
    }
    FOR_EACH_CHARACTER( iter, wch )
        if ( !IS_NPC(wch) && is_name( arg, wch->name ) && can_see( ch, wch ) )
        {
            leader = wch;
            break;
        }
    if ( leader == NULL || ( run = dungeon_run_of( leader, NULL ) ) == NULL )
    {
        send_to_char( "Nobody by that name is in a dungeon.\n\r", ch );
        return;
    }
    if ( !is_same_group( ch, leader ) )
    {
        send_to_char( "Group with them first (FOLLOW, then they GROUP you).\n\r", ch );
        return;
    }
    if ( run->complete || run->collapse_at != 0 || run->test )
    {
        send_to_char( "That run is ending; there is nothing to join.\n\r", ch );
        return;
    }
    if ( dungeon_active_count( run ) >= DUNGEON_MAX_PARTY
    ||   ( run->nmembers >= DUNGEON_MAX_PARTY && !dungeon_was_member( run, ch ) ) )
    {
        send_to_char( "That party is full.\n\r", ch );
        return;
    }
    if ( ( refusal = dungeon_refusal( ch, false, why, sizeof(why) ) ) != NULL )
    {
        snprintf( buf, sizeof(buf), "%s\n\r", refusal );
        send_to_char( buf, ch );
        return;
    }
    if ( run->hard && !dungeon_hard_open( ch ) )
    {
        send_to_char( "That run is a Hard one, and Hard mode opens to you after your first "
                      "Normal clear.\n\r", ch );
        return;
    }
    if ( dungeon_tier_refuses( ch, ch, dungeon_run_tier( run->id ), true ) )  /* nightmare tiers */
        return;
    if ( ch->desc != NULL && dungeon_address_taken( ch, ch->desc->addr_text ) )
    {
        send_to_char( "Somebody from your connection is in a dungeon already: one character "
                      "a connection.\n\r", ch );
        return;
    }
    level = dungeon_highest_level( run );
    width = level < 20 ? run->tune.band_width_low : run->tune.band_width;
    if ( ch->level < level - width || ch->level > level + width )
    {
        snprintf( buf, sizeof(buf), "You must be within %d levels of the run's highest, level %d.\n\r",
                  width, level );
        send_to_char( buf, ch );
        return;
    }
    dungeon_add_member( run, ch );
    send_to_char( "{0CHollis Vane lets you through the grille after them.{00\n\r", ch );
    dungeon_enter( run, ch );
    save_char_obj( ch );
    dungeon_journal_save();
}

static void dungeon_leave( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;
    char buf[MAX_STRING_LENGTH];

    if ( ( run = dungeon_run_of( ch, &m ) ) == NULL )
    {
        send_to_char( "You are not in a dungeon.\n\r", ch );
        return;
    }
    if ( ch->fighting != NULL && dungeon_in_run( run, ch ) )
    {
        send_to_char( "Not while you are fighting.\n\r", ch );
        return;
    }
    m->active = false;
    ch->pcdata->dungeon_run = 0;
    dungeon_strip_party_keys( ch );
    if ( dungeon_in_run( run, ch ) )
    {
        send_to_char( run->complete ? "You climb the shaft of light, up and out.\n\r"
                                    : "You find your way back up to the warden's hall.\n\r", ch );
        dungeon_move( ch, dungeon_hall(), "$n leaves the dungeon.",
                      "$n comes up from the dungeon." );
    }
    else
        send_to_char( "You give up your place in the run.\n\r", ch );
    snprintf( buf, sizeof(buf), "%s has left the dungeon.\n\r", ch->name );
    dungeon_to_party( run, buf );
    save_char_obj( ch );
}

static void dungeon_return( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;

    if ( ( run = dungeon_run_of( ch, &m ) ) == NULL )
    {
        send_to_char( "You are not in a dungeon.\n\r", ch );
        return;
    }
    if ( dungeon_in_run( run, ch ) )
    {
        send_to_char( "You are in it already.\n\r", ch );
        return;
    }
    if ( run->complete || run->collapse_why == DEND_LIMIT )
    {
        send_to_char( "That run is over; its way down has closed.\n\r", ch );
        return;
    }
    if ( ch->fighting != NULL || ch->position < POS_STANDING )
    {
        send_to_char( "Stand up and stop fighting first.\n\r", ch );
        return;
    }
    if ( is_jailed( ch ) )
    {
        send_to_char( "Not from a cell.\n\r", ch );
        return;
    }
    if ( dungeon_portal_return( ch ) )      /* phase 3b: through a waiting portal */
        return;
    /* RETURN then LEAVE would be a recall from anywhere (review,
       2026-12-02): refused wherever a recall is -- a room that holds
       against it, Hyrule, stasis, battletick mode. */
    if ( ch->in_room == NULL || IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL)
    ||   IS_HYRULE_ROOM_VNUM( ch->in_room->vnum ) || IS_SET(ch->act, PLR_STASIS)
    ||   ch->battleticks > 0 )
    {
        send_to_char( "The way down is too far from here: go where a recall would take "
                      "you, first.\n\r", ch );
        return;
    }
    m->on_floor[run->current] = true;
    send_to_char( "You make your way back down to your party.\n\r", ch );
    dungeon_move( ch, dungeon_floor_entry( run, run->current ), "$n vanishes down a stair.",
                  "$n comes down the stair." );
    dungeon_vaults_owed( run, m, ch );
}

/* The warding shrine's haste or sanctuary on ch for DUNGEON_WARD_TICKS:
   cast if they lack it, lengthened if a shorter one is on them. True if
   they have it after. */
static bool dungeon_ward_cast( CHAR_DATA *ch, const char *spell, long aff )
{
    AFFECT_DATA *paf;
    int sn = skill_lookup( spell );

    if ( sn < 0 || skill_table[sn].spell_fun == NULL )
        return false;
    if ( !is_affected( ch, sn ) )
    {
        if ( IS_AFFECTED( ch, aff ) )
            return true;            /* from their gear: nothing to add */
        ( *skill_table[sn].spell_fun )( sn, UMAX( ch->level, 30 ), ch, (void *) ch );
    }
    for ( paf = ch->affected; paf != NULL; paf = paf->next )
        if ( paf->type == sn && paf->duration >= 0 && paf->duration < DUNGEON_WARD_TICKS )
            paf->duration = DUNGEON_WARD_TICKS;
    return is_affected( ch, sn ) || IS_AFFECTED( ch, aff );
}

/* The room's warding shrine, or NULL. */
static OBJ_DATA *dungeon_ward_here( const ROOM_INDEX_DATA *room )
{
    OBJ_DATA *obj;

    for ( obj = room != NULL ? room->contents : NULL; obj != NULL; obj = obj->next_content )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_WARD )
            return obj;
    return NULL;
}

/* DUNGEON SHRINE at a floor's warding shrine: haste and sanctuary for
   whoever asks, once a floor each (a party's members arrive apart). */
static void dungeon_ward( CHAR_DATA *ch, DUNGEON_RUN *run, DUNGEON_MEMBER *m, OBJ_DATA *obj )
{
    char fields[160];
    bool haste, sanc;
    int f = -1;

    if ( dungeon_run_at( ch->in_room, &f, NULL ) != run || f < 0 || f >= DUNGEON_FLOOR_SLOTS )
        return;
    if ( m->ward[f] )
    {
        send_to_char( "The shrine has warded you once on this floor already; the next floor's "
                      "will ward you again.\n\r", ch );
        return;
    }
    act( "You lay a hand on $p.  Its light wraps around you.", ch, obj, NULL, TO_CHAR );
    act( "$n lays a hand on $p, and its light wraps around $m.", ch, obj, NULL, TO_ROOM );
    haste = dungeon_ward_cast( ch, "haste", AFF_HASTE );
    sanc = dungeon_ward_cast( ch, "sanctuary", AFF_SANCTUARY );
    m->ward[f] = true;
    send_to_char( "{07The ward will hold for an hour.  Go carefully.{00\n\r", ch );
    snprintf( fields, sizeof(fields), "member=%d floor=%d haste=%d sanctuary=%d", m->serial,
              dungeon_floor_number( run, f ), haste ? 1 : 0, sanc ? 1 : 0 );
    dungeon_log_event( run->id, "ward", fields );
}

/* Normal, a member alone, floors 1-3: only the creature they are fighting
   strikes them; any other dungeon creature on them waits its turn (owner,
   Dec 6, 2026: "the 2 creatures that attack you at the same time should
   only start appearing on floor 4"; every death in Normal since Dec 3 was
   to two or three at once). True if ch holds its blows this round. */
bool dungeon_waits_turn( const CHAR_DATA *ch, const CHAR_DATA *victim )
{
    const CHAR_DATA *foe;
    DUNGEON_RUN *run;
    int f;

    if ( ch == NULL || victim == NULL || !IS_NPC(ch) || ch->dungeon_tag == 0 || IS_NPC(victim)
    ||   ( foe = victim->fighting ) == NULL || foe == ch || !IS_NPC(foe) || foe->dungeon_tag == 0
    ||   foe->in_room != victim->in_room
    ||   ( run = dungeon_run_by_id( DTAG_ID( ch->dungeon_tag ) ) ) == NULL
    ||   run->hard || run->test || dungeon_run_tier( run->id ) != 0
    ||   dungeon_member_of( run, victim ) == NULL || dungeon_party_size( run ) > 1 )
        return false;
    f = DTAG_FLOOR( ch->dungeon_tag );
    return f == DUNGEON_BONUS_FLOOR || f + 1 < DUNGEON_SOLO_PAIR_FLOOR;
}

/* Arriving where a warding shrine stands that has not warded you on this
   floor: say so, bright, every time (owner: "make sure people see it"). */
void dungeon_ward_notice( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;
    int f = -1;

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL || !dungeon_room( ch->in_room )
    ||   ( run = dungeon_run_at( ch->in_room, &f, NULL ) ) == NULL
    ||   f < 0 || f >= DUNGEON_FLOOR_SLOTS
    ||   ( m = dungeon_member_of( run, ch ) ) == NULL || m->ward[f]
    ||   dungeon_ward_here( ch->in_room ) == NULL )
        return;
    send_to_char( "{07*** A warding shrine stands here.  Type {0FDUNGEON SHRINE{07 for haste and "
                  "sanctuary before you go on. ***{00\n\r", ch );
}

static void dungeon_shrine( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;
    OBJ_DATA *obj;
    CHAR_DATA *gch;
    int sn = skill_lookup( "bless" );
    char fields[128];

    if ( ( run = dungeon_run_at( ch->in_room, NULL, NULL ) ) == NULL
    ||   ( m = dungeon_member_of( run, ch ) ) == NULL )
    {
        send_to_char( "There is no shrine here.\n\r", ch );
        return;
    }
    {
        /* The warding shrine first; once it has warded them on this floor,
           any other shrine in the room (staff may set one beside it). */
        OBJ_DATA *ward = dungeon_ward_here( ch->in_room );
        int wf = -1;

        for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
            if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_SHRINE )
                break;
        if ( ward != NULL
        &&   ( obj == NULL
            || ( dungeon_run_at( ch->in_room, &wf, NULL ) == run && wf >= 0
              && wf < DUNGEON_FLOOR_SLOTS && !m->ward[wf] ) ) )
        {
            dungeon_ward( ch, run, m, ward );
            return;
        }
    }
    if ( obj == NULL )
    {
        send_to_char( "There is no shrine here.\n\r", ch );
        return;
    }
    if ( obj->value[0] != 0 )
    {
        send_to_char( "The shrine is dark: its blessing is spent.\n\r", ch );
        return;
    }
    obj->value[0] = 1;
    act( "You lay a hand on $p.  Its light rises and settles on you.", ch, obj, NULL, TO_CHAR );
    act( "$n lays a hand on $p.  Its light rises and settles on the room.", ch, obj, NULL, TO_ROOM );
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
        DUNGEON_MEMBER *gm;
        AFFECT_DATA af;

        if ( IS_NPC(gch) || ( gm = dungeon_member_of( run, gch ) ) == NULL || sn < 0 )
            continue;
        gm->shrine = true;
        if ( dungeon_events_bless( gch, obj ) )     /* dungeon events: its own blessing */
            continue;
        affect_strip( gch, sn );
        memset( &af, 0, sizeof(af) );
        af.type = (sh_int) sn;
        af.level = gch->level;
        af.duration = 10;           /* ten ticks: ten minutes */
        af.location = APPLY_HITROLL;
        af.modifier = 2 + gch->level / 10;
        affect_to_char( gch, &af );
        af.location = APPLY_DAMROLL;
        af.modifier = 1 + gch->level / 15;
        affect_to_char( gch, &af );
        send_to_char( "You feel blessed.\n\r", gch );
    }
    snprintf( fields, sizeof(fields), "member=%d floor=%d blessing=%.12s", m->serial,
              run->current + 1, dungeon_events_blessing( obj ) );
    dungeon_log_event( run->id, "shrine", fields );
}

static void dungeon_status( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;
    char buf[MAX_STRING_LENGTH];
    int best = ch->pcdata->dungeon_best;

    if ( ( run = dungeon_run_of( ch, &m ) ) != NULL )
    {
        DUNGEON_FLOOR *fl = &run->floor[run->current];
        long left = (long) ( run->limit_at - current_time );
        int cleared = fl->trash_dead + ( fl->mini_dead ? 1 : 0 );

        snprintf( buf, sizeof(buf), "%s%s, floor %d of %d at level %d (%d/%d cleared), %ld min "
                  "left.\n\r", run->name, dungeon_tier_tag( run->id, run->hard ), run->current + 1,
                  run->floors, fl->level, cleared, fl->trash_total + 1,
                  left > 0 ? ( left + 59 ) / 60 : 0 );
        send_to_char( buf, ch );
        dungeon_floor_status( run, ch );    /* Dec 2026: the floor's modifier, the vault level */
        if ( run->current == run->floors - 1 && fl->made && !fl->boss_dead )
        {
            char aff[160];

            /* The boss and its affixes, once its floor is made (phase 2a). */
            snprintf( buf, sizeof(buf), "Below waits %s%s%s.\n\r", run->boss_name,
                      run->naffix > 0 ? ": " : "",
                      run->naffix > 0 ? dungeon_affix_text( run, false, aff, sizeof(aff) ) : "" );
            send_to_char( buf, ch );
        }
        snprintf( buf, sizeof(buf), "This run: %+.1f levels (cap %g), %ld experience, %d quest "
                  "points.\n\r", m->levels, dungeon_xp_cap( run ), m->xp, m->qp );
        send_to_char( buf, ch );
        if ( run->complete )
            send_to_char( "The boss is slain: DUNGEON LEAVE goes home.\n\r", ch );
        else if ( !dungeon_in_run( run, ch ) )
            send_to_char( "You are out of it: DUNGEON RETURN takes you back.\n\r", ch );
        dungeon_portal_status( ch );        /* phase 3b: a portal waiting */
        dungeon_events_status( ch );        /* dungeon events: a challenge, a fortune */
    }
    else
    {
        int left = dungeon_cooldown_left( ch );

        if ( !dungeon_switch_open )
            send_to_char( "The dungeons are not open yet.\n\r", ch );
        else if ( left > 0 )
        {
            snprintf( buf, sizeof(buf), "You are not in a dungeon.  You may start another in %d "
                      "minute%s.\n\r", ( left + 59 ) / 60, ( left + 59 ) / 60 == 1 ? "" : "s" );
            send_to_char( buf, ch );
        }
        else
            send_to_char( "You are not in a dungeon.  DUNGEON START in Hollis Vane's hall "
                          "begins one (HELP DUNGEON).\n\r", ch );
    }
    if ( ch->level < LEVEL_HERO && ch->level >= 40 )
    {
        int price = ch->pcdata->num_remorts > 0 ? 5000 : 7000;

        snprintf( buf, sizeof(buf), "Hero: %d/%d quest points (%d%%).\n\r", ch->questpoints,
                  price, (int) UMIN( 100L, 100L * UMAX( 0, ch->questpoints ) / price ) );
        send_to_char( buf, ch );
    }
    if ( best > 0 )
    {
        snprintf( buf, sizeof(buf), "Best Normal clear: %d min.  Hard mode is open to you "
                  "(DUNGEON START HARD).\n\r", ( best + 59 ) / 60 );
        send_to_char( buf, ch );
    }
    else if ( run == NULL && dungeon_switch_open )
        send_to_char( "Hard mode opens to you after your first Normal clear.\n\r", ch );
    dungeon_renown_status( ch );        /* renown: Marks and bounties */
    dungeon_tier_status( ch, run != NULL ? run->id : 0 );  /* nightmare tiers */
}

/* -------------------------------------------------------- staff */

static void dungeon_list( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH], line[512];
    int i, j, shown = 0;

    snprintf( buf, sizeof(buf), "Dungeons are %s.  Tuning %s (%08x), overrides %s (%08x).\n\r",
              dungeon_switch_open ? "OPEN" : "CLOSED", tune_version, tune_hash, over_version,
              over_hash );
    send_to_char( buf, ch );
    for ( i = 0; i < DUNGEON_MAX_RUNS; i++ )
    {
        DUNGEON_RUN *run = &dungeon_runs[i];

        if ( !run->used )
            continue;
        shown++;
        snprintf( line, sizeof(line), "#%-5d %-22.22s floor %d/%d level %-2d %3ld min left%s%s:",
                  run->id, run->name, run->current + 1, run->floors,
                  run->floor[run->current].level,
                  (long) UMAX( 0, ( run->limit_at - current_time ) / 60 ),
                  run->hard ? " [hard]" : "", run->test ? " [test]" : "" );
        for ( j = 0; j < run->nmembers; j++ )
            if ( run->member[j].active )
            {
                char who[64];

                snprintf( who, sizeof(who), " %s", run->member[j].name );
                toc_strlcat( line, who, sizeof(line) );
            }
        toc_strlcat( line, "\n\r", sizeof(line) );
        send_to_char( line, ch );
    }
    if ( shown == 0 )
        send_to_char( "No dungeon is running.\n\r", ch );
}

static DUNGEON_RUN *dungeon_staff_run( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    DUNGEON_RUN *run;
    int id;

    one_argument( argument, arg );
    if ( arg[0] == '#' )
        memmove( arg, arg + 1, strlen( arg ) );
    if ( arg[0] == '\0' )
    {
        if ( ( run = dungeon_run_at( ch->in_room, NULL, NULL ) ) != NULL )
            return run;
        send_to_char( "Which run?  DUNGEON LIST shows them.\n\r", ch );
        return NULL;
    }
    if ( !parse_int( arg, 1, INT_MAX, &id ) || ( run = dungeon_run_by_id( id ) ) == NULL )
    {
        send_to_char( "No such run.  DUNGEON LIST shows them.\n\r", ch );
        return NULL;
    }
    return run;
}

static void dungeon_stat( CHAR_DATA *ch, DUNGEON_RUN *run )
{
    char buf[MAX_STRING_LENGTH];
    int f, i;

    snprintf( buf, sizeof(buf), "Run #%d, %s%s: seed %u, slot %d, started %ld s ago, %ld s left.\n\r"
              "Tuning %s (%08x), overrides %s (%08x).  Collapse: %s%s\n\r",
              run->id, run->name, run->test ? " [test]" : "", run->seed, run->slot,
              (long) ( current_time - run->started ), (long) ( run->limit_at - current_time ),
              run->tune_version, run->tune_hash, run->over_version, run->over_hash,
              run->collapse_at != 0 ? dungeon_end_names[run->collapse_why] : "not set",
              run->complete ? ", boss slain" : "" );
    send_to_char( buf, ch );
    {
        char aff[160];

        /* Phase 2a: the theme, the mode and the boss's affixes. */
        snprintf( buf, sizeof(buf), "Theme %.15s, %s mode, %d floors.  Boss: %s (affixes: %s).\n\r",
                  dungeon_run_theme( run )->key, run->hard ? "Hard" : "Normal", run->floors,
                  run->boss_name, run->floor[run->floors - 1].made
                  ? dungeon_affix_text( run, false, aff, sizeof(aff) ) : "not yet rolled" );
        send_to_char( buf, ch );
    }
    for ( f = 0; f < run->floors; f++ )
    {
        DUNGEON_FLOOR *fl = &run->floor[f];

        if ( !fl->made )
            continue;
        snprintf( buf, sizeof(buf), "  Floor %d: level %d, %d rooms (entry %d, stairs %d), "
                  "layout %08x, trash %d/%d, guardian %s%s%s%s\n\r", f + 1, fl->level,
                  fl->layout.count, fl->freed ? 0 : fl->room[fl->layout.entry]->vnum,
                  fl->freed ? 0 : fl->room[fl->layout.stairs]->vnum, dlayout_hash( &fl->layout ),
                  fl->trash_dead,
                  fl->trash_total, fl->mini_dead ? "dead" : "alive",
                  fl->cleared ? ", cleared" : "", fl->boss_dead ? ", boss dead" : "",
                  fl->freed ? ", freed" : "" );
        send_to_char( buf, ch );
        /* The floor's healing room (Dec 5, 2026). */
        for ( i = 0; i < fl->layout.count && !fl->freed; i++ )
            if ( fl->layout.room[i].feature == DFEAT_HEALING )
            {
                snprintf( buf, sizeof(buf), "    Healing room %d.\n\r", fl->room[i]->vnum );
                send_to_char( buf, ch );
            }
        dungeon_unique_stat( ch, run, f );      /* five more themes */
        dungeon_stat_floor( ch, run, f );   /* Dec 2026: shape, modifier, secrets, passage */
        /* Each vault, and the room and way its iron door is reached by. */
        for ( i = 0; i < fl->layout.count && !fl->freed; i++ )
        {
            int d, to;

            if ( fl->layout.room[i].feature != DFEAT_VAULT )
                continue;
            for ( d = 0; d < 4; d++ )
                if ( ( to = fl->layout.room[i].exits[d] ) >= 0 )
                {
                    const EXIT_DATA *door = fl->room[to]->exit[rev_dir[d]];

                    snprintf( buf, sizeof(buf), "    Vault %d, the door %s of room %d%s\n\r",
                              fl->room[i]->vnum, dir_name[rev_dir[d]], fl->room[to]->vnum,
                              door != NULL && IS_SET(door->exit_info, EX_LOCKED)
                              ? ", locked" : "" );
                    send_to_char( buf, ch );
                    break;
                }
        }
    }
    dungeon_stat_floor( ch, run, DUNGEON_BONUS_FLOOR );   /* Dec 2026: the vault level */
    for ( i = 0; i < run->nmembers; i++ )
    {
        DUNGEON_MEMBER *m = &run->member[i];

        snprintf( buf, sizeof(buf), "  %-12s serial %d, level %d at start, %+.3f levels, %ld xp, "
                  "%d qp%s%s\n\r", m->name, m->serial, m->level_start, m->levels, m->xp, m->qp,
                  m->died ? ", died" : "", m->active ? "" : ", left" );
        send_to_char( buf, ch );
    }
}

static void dungeon_runs_shown( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char *text, *rows[50], *line, *next;
    int want = 10, n = 0, i;

    one_argument( argument, arg );
    if ( arg[0] != '\0' && !parse_int( arg, 1, 50, &want ) )
    {
        send_to_char( "DUNGEON RUNS [1-50].\n\r", ch );
        return;
    }
    if ( ( text = dungeon_read_file( DUNGEON_LOG_FILE, 16L << 20 ) ) == NULL )
    {
        send_to_char( "No run has been logged.\n\r", ch );
        return;
    }
    for ( line = text; line != NULL && *line != '\0'; line = next )
    {
        char *tab = strchr( line, '\t' );

        next = strchr( line, '\n' );
        if ( next != NULL )
            *next++ = '\0';
        if ( tab == NULL || strncmp( tab + 1, "end\t", 4 ) )
            continue;
        if ( n < want )
            rows[n++] = line;
        else
        {
            memmove( &rows[0], &rows[1], sizeof(rows[0]) * (size_t) ( want - 1 ) );
            rows[want - 1] = line;
        }
    }
    if ( n == 0 )
        send_to_char( "No run has ended yet.\n\r", ch );
    for ( i = 0; i < n; i++ )
    {
        char out[1200];

        snprintf( out, sizeof(out), "%.1100s\n\r", rows[i] );
        send_to_char( out, ch );
    }
    free( text );
}

static void dungeon_tune( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH], key[MAX_INPUT_LENGTH], err[256], buf[MAX_STRING_LENGTH * 2];
    char line[DTUNE_TOKEN * ( DTUNE_MAX_TOKENS + 2 )], fields[1400];

    argument = one_argument( argument, arg );
    if ( arg[0] == '\0' || !str_cmp( arg, "show" ) )
    {
        int i, shown = 0;

        snprintf( buf, sizeof(buf), "Tuning %s (%08x); overrides version %s (%08x)%s.\n\r",
                  tune_version, tune_hash, over_version, over_hash,
                  tune_experiment > 0 ? ", with unsaved changes (TUNE SAVE keeps them)" : "" );
        send_to_char( buf, ch );
        for ( i = 0; i < tune_overrides->nrows; i++ )
        {
            const DTUNE_ROW *d = dtune_find( tune_defaults, tune_overrides->row[i].key );

            shown++;
            if ( d != NULL )
            {
                dtune_row_text( d, line, sizeof(line) );
                snprintf( buf, sizeof(buf), "default: %s\n\r", line );
                send_to_char( buf, ch );
            }
            dtune_row_text( &tune_overrides->row[i], line, sizeof(line) );
            snprintf( buf, sizeof(buf), "   live: %s\n\r", line );
            send_to_char( buf, ch );
        }
        if ( shown == 0 )
            send_to_char( "No overrides: the defaults are in force.\n\r", ch );
        return;
    }
    if ( get_trust( ch ) < L5 )
    {
        send_to_char( "Changing the tuning wants trust 65.\n\r", ch );
        return;
    }
    if ( !str_cmp( arg, "set" ) )
    {
        DTUNE_TABLE *eff = calloc( 1, sizeof(DTUNE_TABLE) );
        DTUNE_TABLE *over = calloc( 1, sizeof(DTUNE_TABLE) );
        const DTUNE_ROW *row, *def;
        char changed[1024];

        argument = one_argument( argument, key );
        if ( eff == NULL || over == NULL || key[0] == '\0' || argument[0] == '\0' )
        {
            send_to_char( "DUNGEON TUNE SET <key> <field> <value...>, or <key> <values...>.\n\r",
                          ch );
            free( eff );
            free( over );
            return;
        }
        memcpy( eff, tune_effective, sizeof(*eff) );
        memcpy( over, tune_overrides, sizeof(*over) );
        if ( !dtune_set( eff, key, argument, err, sizeof(err) )
        ||   ( row = dtune_find( eff, key ) ) == NULL )
        {
            snprintf( buf, sizeof(buf), "Refused: %s.\n\r", err );
            send_to_char( buf, ch );
            free( eff );
            free( over );
            return;
        }
        /* The override holds the row only if it differs from the default. */
        def = dtune_find( tune_defaults, key );
        {
            char a[sizeof(line)], b[sizeof(line)];

            dtune_row_text( row, a, sizeof(a) );
            if ( def != NULL )
                dtune_row_text( def, b, sizeof(b) );
            if ( def != NULL && !strcmp( a, b ) )
                dtune_remove( over, key );
            else
                dtune_put( over, row );
        }
        tune_experiment++;
        if ( !dungeon_tune_commit( tune_defaults, over, err, sizeof(err), changed,
                                   sizeof(changed) ) )
        {
            tune_experiment--;
            snprintf( buf, sizeof(buf), "Refused: %s.  The table in use is unchanged.\n\r", err );
            send_to_char( buf, ch );
        }
        else
        {
            dtune_row_text( row, line, sizeof(line) );
            snprintf( buf, sizeof(buf), "Tuning now %s (%08x): %s\n\rAn experiment until TUNE "
                      "SAVE; new runs use it, runs going keep theirs.\n\r", tune_version,
                      tune_hash, line );
            send_to_char( buf, ch );
            snprintf( fields, sizeof(fields), "who=staff action=set version=%s hash=%08x row=%.1200s",
                      tune_version, tune_hash, line );
            dungeon_log_row( "tune", 0, fields );
            snprintf( buf, sizeof(buf), "Dungeon tuning: %s set %s (%s).", ch->name, key,
                      tune_version );
            wizinfo( buf, LEVEL_IMMORTAL );
        }
        free( eff );
        free( over );
        return;
    }
    if ( !str_cmp( arg, "save" ) )
    {
        if ( !dungeon_overrides_write( tune_overrides, err, sizeof(err) ) )
        {
            snprintf( buf, sizeof(buf), "Not saved: %s.\n\r", err );
            send_to_char( buf, ch );
            return;
        }
        tune_experiment = 0;
        dungeon_tune_commit( tune_defaults, tune_overrides, err, sizeof(err), NULL, 0 );
        snprintf( buf, sizeof(buf), "Saved to tuning.live.dat as overrides version %s (%08x).\n\r",
                  over_version, over_hash );
        send_to_char( buf, ch );
        snprintf( fields, sizeof(fields), "who=staff action=save overrides=%s/%08x hash=%08x",
                  over_version, over_hash, tune_hash );
        dungeon_log_row( "tune", 0, fields );
        snprintf( buf, sizeof(buf), "Dungeon tuning: %s saved the overrides (version %s).",
                  ch->name, over_version );
        wizinfo( buf, LEVEL_IMMORTAL );
        return;
    }
    if ( !str_cmp( arg, "reset" ) )
    {
        DTUNE_TABLE *over = calloc( 1, sizeof(DTUNE_TABLE) );
        int was_experiment;

        one_argument( argument, key );
        if ( over == NULL )
            return;
        memcpy( over, tune_overrides, sizeof(*over) );
        if ( key[0] == '\0' )
        {
            char version[DTUNE_TOKEN];

            memcpy( version, over->version, sizeof(version) );
            memset( over, 0, sizeof(*over) );
            memcpy( over->version, version, sizeof(version) );
        }
        else if ( !dtune_remove( over, key ) )
        {
            send_to_char( "No override has that key.\n\r", ch );
            free( over );
            return;
        }
        /* Checked, then written, then put in force: a refusal or a failed
           write leaves the table, the overrides and the count of unsaved
           changes exactly as they were. A key the defaults lack is not
           written (the commit drops it from memory too). */
        {
            int i;

            for ( i = over->nrows - 1; i >= 0; i-- )
                if ( dtune_find( tune_defaults, over->row[i].key ) == NULL )
                    dtune_remove( over, over->row[i].key );
        }
        if ( !dungeon_tune_check( tune_defaults, over, err, sizeof(err) )
        ||   !dungeon_overrides_write( over, err, sizeof(err) ) )
        {
            snprintf( buf, sizeof(buf), "Refused: %s.  Nothing has changed.\n\r", err );
            send_to_char( buf, ch );
            free( over );
            return;
        }
        was_experiment = tune_experiment;
        tune_experiment = 0;
        if ( !dungeon_tune_commit( tune_defaults, over, err, sizeof(err), NULL, 0 ) )
        {
            /* Checked a moment ago: only memory can fail it now. */
            tune_experiment = was_experiment;
            snprintf( buf, sizeof(buf), "Written, but not put in force: %s.  DUNGEON RELOAD "
                      "reads it.\n\r", err );
            send_to_char( buf, ch );
            free( over );
            return;
        }
        free( over );
        snprintf( buf, sizeof(buf), "Overrides %s cleared; tuning now %s (%08x).\n\r",
                  key[0] != '\0' ? key : "all", tune_version, tune_hash );
        send_to_char( buf, ch );
        snprintf( fields, sizeof(fields), "who=staff action=reset key=%s hash=%08x",
                  key[0] != '\0' ? key : "all", tune_hash );
        dungeon_log_row( "tune", 0, fields );
        snprintf( buf, sizeof(buf), "Dungeon tuning: %s reset %s.", ch->name,
                  key[0] != '\0' ? key : "every override" );
        wizinfo( buf, LEVEL_IMMORTAL );
        return;
    }
    send_to_char( "DUNGEON TUNE SHOW | SET <key> ... | SAVE | RESET [key].\n\r", ch );
}

static bool dungeon_staff( CHAR_DATA *ch, const char *arg, char *argument )
{
    char buf[MAX_STRING_LENGTH], word[MAX_INPUT_LENGTH];
    DUNGEON_RUN *run;

    if ( !is_staff( ch ) )
        return false;
    if ( !str_cmp( arg, "list" ) )
        dungeon_list( ch );
    else if ( !str_cmp( arg, "stat" ) )
    {
        if ( ( run = dungeon_staff_run( ch, argument ) ) != NULL )
            dungeon_stat( ch, run );
    }
    else if ( !str_cmp( arg, "goto" ) )
    {
        if ( ( run = dungeon_staff_run( ch, argument ) ) != NULL )
            dungeon_move( ch, dungeon_floor_entry( run, run->current ), NULL, NULL );
    }
    else if ( !str_cmp( arg, "close" ) )
    {
        if ( get_trust( ch ) < L5 )
            send_to_char( "Closing a run wants trust 65.\n\r", ch );
        else if ( ( run = dungeon_staff_run( ch, argument ) ) != NULL )
        {
            int id = run->id;

            dungeon_to_party( run, "{0BThe warden calls the run off: the dungeon collapses.{00\n\r" );
            dungeon_collapse( run, DEND_CLOSE );
            snprintf( buf, sizeof(buf), "Run #%d closed; its cooldowns are refunded.\n\r", id );
            send_to_char( buf, ch );
        }
    }
    else if ( !str_cmp( arg, "waive" ) )      /* the owner, Dec 6, 2026: end a wait */
    {
        CHAR_DATA *victim;
        int left;

        one_argument( argument, word );
        if ( get_trust( ch ) < L5 )
            send_to_char( "Waiving a wait wants trust 65.\n\r", ch );
        else if ( word[0] == '\0' )
            send_to_char( "DUNGEON WAIVE <player>: ends their wait for the next run.\n\r", ch );
        else if ( ( victim = get_char_world( ch, word ) ) == NULL || IS_NPC(victim)
             ||   victim->pcdata == NULL )
            send_to_char( "No player by that name is on.\n\r", ch );
        else if ( ( left = dungeon_cooldown_left( victim ) ) <= 0 )
        {
            snprintf( buf, sizeof(buf), "%s has no wait.\n\r", victim->name );
            send_to_char( buf, ch );
        }
        else
        {
            victim->pcdata->dungeon_cooldown = 0;
            save_char_obj( victim );
            snprintf( buf, sizeof(buf), "%s's wait of %d minute%s is waived.\n\r", victim->name,
                      ( left + 59 ) / 60, ( left + 59 ) / 60 == 1 ? "" : "s" );
            send_to_char( buf, ch );
            if ( victim != ch )
                send_to_char( "Hollis Vane waives your wait: you may start another dungeon "
                              "at once.\n\r", victim );
            snprintf( buf, sizeof(buf), "dungeon: %s waived %s's wait (%d s left).", ch->name,
                      victim->name, left );
            log_string( buf );
        }
    }
    else if ( !str_cmp( arg, "timer" ) )      /* nightmare tiers: a run's time left */
    {
        char idw[MAX_INPUT_LENGTH];
        int secs;

        argument = one_argument( argument, idw );
        one_argument( argument, word );
        if ( get_trust( ch ) < L5 )
            send_to_char( "A run's timer wants trust 65.\n\r", ch );
        else if ( !parse_int( word, 0, 36000, &secs ) )
            send_to_char( "DUNGEON TIMER <run> <seconds left, 0-36000>.\n\r", ch );
        else if ( ( run = dungeon_staff_run( ch, idw ) ) != NULL )
        {
            run->limit_at = current_time + secs;
            run->warned = secs <= 5 * 60;
            snprintf( buf, sizeof(buf), "Run #%d now ends in %d second%s.\n\r", run->id, secs,
                      secs == 1 ? "" : "s" );
            send_to_char( buf, ch );
            snprintf( buf, sizeof(buf), "dungeon: %s set run %d's timer to %d seconds.", ch->name,
                      run->id, secs );
            log_string( buf );
        }
    }
    else if ( !str_cmp( arg, "seed" ) )
    {
        int seed;

        one_argument( argument, word );
        if ( word[0] == '\0' )
        {
            DUNGEON_RUN *here = dungeon_run_at( ch->in_room, NULL, NULL );

            snprintf( buf, sizeof(buf), "%s%s.\n\r",
                      here != NULL ? "This run's seed is " : "No run here; the next seed is ",
                      here != NULL ? "" : ( dungeon_pending_seed != 0 ? "set" : "random" ) );
            send_to_char( buf, ch );
            if ( here != NULL || dungeon_pending_seed != 0 )
            {
                snprintf( buf, sizeof(buf), "  %u\n\r", here != NULL ? here->seed
                                                                     : dungeon_pending_seed );
                send_to_char( buf, ch );
            }
        }
        else if ( !parse_int( word, 1, INT_MAX, &seed ) )
            send_to_char( "A seed is a number from 1.\n\r", ch );
        else
        {
            dungeon_pending_seed = (uint32_t) seed;
            snprintf( buf, sizeof(buf), "The next run started uses seed %d.\n\r", seed );
            send_to_char( buf, ch );
        }
    }
    else if ( !str_cmp( arg, "off" ) || !str_cmp( arg, "on" ) )
    {
        char fields[64];

        if ( get_trust( ch ) < L5 )
        {
            send_to_char( "The switch wants trust 65.\n\r", ch );
            return true;
        }
        dungeon_switch_open = !str_cmp( arg, "on" );
        dungeon_switch_save();
        snprintf( buf, sizeof(buf), "The dungeons are %s.\n\r",
                  dungeon_switch_open ? "OPEN to players" : "CLOSED to players" );
        send_to_char( buf, ch );
        snprintf( buf, sizeof(buf), "Dungeons %s by %s.", dungeon_switch_open ? "opened" : "closed",
                  ch->name );
        wizinfo( buf, LEVEL_IMMORTAL );
        snprintf( fields, sizeof(fields), "who=staff open=%d", dungeon_switch_open ? 1 : 0 );
        dungeon_log_row( "switch", 0, fields );
    }
    else if ( !str_cmp( arg, "runs" ) )
        dungeon_runs_shown( ch, argument );
    else if ( !str_cmp( arg, "theme" ) )
    {
        /* Phase 2a: the themes, their looks and weights; or the next run's
           theme (one run, as SEED). */
        const DTUNE_ROW *row = dtune_find( tune_effective, "themes" );
        int i, k;

        one_argument( argument, word );
        if ( word[0] != '\0' )
        {
            if ( ( k = dungeon_theme_find( word ) ) < 0 )
                send_to_char( "No such theme.  DUNGEON THEME lists them.\n\r", ch );
            else
            {
                dungeon_pending_theme = k;
                snprintf( buf, sizeof(buf), "The next run started is a %.15s.\n\r",
                          dungeon_themes[k].key );
                send_to_char( buf, ch );
            }
            return true;
        }
        for ( i = 0; i < dungeon_ntheme; i++ )
        {
            const char *weight = "0";

            for ( k = 0; row != NULL && k + 1 < row->ntok; k += 2 )
                if ( !strcmp( row->tok[k], dungeon_themes[i].key ) )
                    weight = row->tok[k + 1];
            snprintf( buf, sizeof(buf), "  %-10.15s %3d looks, weight %s, %d bosses, %d uniques%s\n\r",
                      dungeon_themes[i].key, dungeon_themes[i].pool_n, weight,
                      dungeon_themes[i].text.bosses.n > 0 ? dungeon_themes[i].text.bosses.n : 1,
                      dungeon_themes[i].text.uniques.n,
                      dungeon_pending_theme == i ? " (the next run)" : "" );
            send_to_char( buf, ch );
        }
    }
    else if ( !str_cmp( arg, "modifier" ) )     /* Dec 2026: the next run's floors */
        dungeon_modifier_staff( ch, argument );
    else if ( !str_cmp( arg, "reload" ) )
    {
        char why[1024];

        if ( get_trust( ch ) < L5 )
        {
            send_to_char( "Reloading the tuning wants trust 65.\n\r", ch );
            return true;
        }
        if ( dungeon_tuning_load( ch, why, sizeof(why) ) )
        {
            snprintf( buf, sizeof(buf), "Tuning reloaded: %s.\n\rRuns already going keep their "
                      "table.\n\r", why );
            send_to_char( buf, ch );
            snprintf( buf, sizeof(buf), "Dungeon tuning reloaded by %s: %.300s.", ch->name, why );
            wizinfo( buf, LEVEL_IMMORTAL );
            dungeon_autotune_reloaded( ch );    /* phase 4: the balancer's reasons */
        }
        else
        {
            snprintf( buf, sizeof(buf), "Refused, and the old table kept: %s.\n\r", why );
            send_to_char( buf, ch );
            snprintf( buf, sizeof(buf), "Dungeon tuning reload by %s refused: %.300s.", ch->name,
                      why );
            wizinfo( buf, LEVEL_IMMORTAL );
        }
    }
    else if ( !str_cmp( arg, "tune" ) )
        dungeon_tune( ch, argument );
    /* Phase 4: the nightly auto-balancer's switch (dungeon_autotune.c). */
    else if ( !str_cmp( arg, "autotune" ) )
        dungeon_autotune_command( ch, argument );
    /* Wave B: LOOT and GEM make pieces and gems, LOOT CHECK and LOOT
       SCORE check the ceilings (dungeon_loot.c). */
    else if ( get_trust( ch ) >= L5 && dungeon_loot_staff( ch, arg, argument ) )
        ;
    /* Item sets and theme mastery: SETS and MASTERY (dungeon_sets.c,
       dungeon_mastery.c). */
    else if ( get_trust( ch ) >= L5 && ( dungeon_sets_staff( ch, arg, argument )
                                      || dungeon_mastery_staff( ch, arg, argument ) ) )
        ;
    /* Wave B: the detail log and gear scaling (dungeonlog.c,
       dungeon_compare.c). */
    else if ( !str_cmp( arg, "report" ) )
        dungeon_log_report( ch, argument );
    else if ( !str_cmp( arg, "simulate" ) )
        dungeon_log_simulate( ch, argument );
    else if ( !str_cmp( arg, "gear" ) )
        dungeon_gear_staff( ch, argument );
    else if ( !str_cmp( arg, "recover" ) )     /* mob protection (Dec 2, 2026) */
        dungeon_recover( ch, argument );
    else if ( !str_cmp( arg, "clear" ) )
    {
        /* The floor's creatures slain at once (no experience: a staff
           kill pays none), the guardian and boss too with ALL: for a
           stuck floor, and for testing. */
        int f, k, slain = 0;
        bool all;

        one_argument( argument, word );
        all = !str_cmp( word, "all" );
        if ( get_trust( ch ) < L5 )
            send_to_char( "Clearing a floor wants trust 65.\n\r", ch );
        else if ( ( run = dungeon_run_at( ch->in_room, &f, NULL ) ) == NULL )
            send_to_char( "Stand on the floor to clear.\n\r", ch );
        else
        {
            int id = run->id;

            for ( k = 0; k < run->floor[f].layout.count && run->used && run->id == id
                         && !run->floor[f].freed; k++ )
            {
                CHAR_DATA *rch, *rnext;

                for ( rch = run->floor[f].room[k]->people; rch != NULL; rch = rnext )
                {
                    rnext = rch->next_in_room;
                    if ( IS_NPC(rch) && rch->dungeon_tag != 0
                    &&   DTAG_ID( rch->dungeon_tag ) == id
                    &&   ( all || DTAG_ROLE( rch->dungeon_tag ) == DROLE_TRASH
                        || ( DTAG_ROLE( rch->dungeon_tag ) == DROLE_ADD
                          /* dungeon events: not the merchant or the runner */
                          && !dungeon_event_harmless( rch ) ) ) )
                    {
                        raw_kill( ch, rch );
                        slain++;
                    }
                }
            }
            dungeon_events_cleared( id, f );    /* dungeon events: ambushes, traps disarmed */
            snprintf( buf, sizeof(buf), "%d slain.\n\r", slain );
            send_to_char( buf, ch );
        }
    }
    else
        return false;
    return true;
}

void do_dungeon( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    feature_used( ch, FEAT_DUNGEON );
    argument = one_argument( argument, arg );
    if ( arg[0] == '\0' || !str_cmp( arg, "status" ) )
    {
        dungeon_status( ch );
        return;
    }
    if ( !str_cmp( arg, "top" ) )           /* the leaderboards (dungeon_top.c) */
    {
        dungeon_top_command( ch, argument );
        return;
    }
    if ( dungeon_staff( ch, arg, argument ) )
        return;
    /* DUNGEON ENTER is DUNGEON START (owner, Dec 6, 2026). */
    if ( !str_cmp( arg, "start" ) || !str_cmp( arg, "enter" ) )
    {
        char word[MAX_INPUT_LENGTH];

        argument = one_argument( argument, word );
        if ( !str_cmp( word, "test" ) && is_staff( ch ) )
        {
            /* START TEST [HARD|NIGHTMARE <tier>] [level], in either order
               (phase 2a; nightmare tiers). */
            int level = 0, tier = 0;
            bool hard = false;

            for ( ;; )
            {
                argument = one_argument( argument, word );
                if ( word[0] == '\0' )
                    break;
                if ( !str_cmp( word, "hard" ) )
                    hard = true;
                else if ( !str_cmp( word, "nightmare" ) )
                {
                    if ( !dungeon_tier_parse( ch, argument, &tier ) )
                        return;
                    argument = one_argument( argument, word );
                    hard = true;
                }
                else if ( !parse_int( word, 1, LEVEL_HERO + 8, &level ) )
                {
                    send_to_char( "DUNGEON START TEST [HARD|NIGHTMARE <tier>] [level 1-59].\n\r",
                                  ch );
                    return;
                }
            }
            dungeon_start( ch, true, level, hard, tier );
            return;
        }
        if ( !dungeon_switch_open && !is_staff( ch ) )
        {
            send_to_char( "The dungeons are not open yet.\n\r", ch );
            return;
        }
        if ( !str_cmp( word, "nightmare" ) )   /* nightmare tiers */
        {
            int tier;

            if ( !dungeon_tier_parse( ch, argument, &tier ) || dungeon_hold_refuses( ch ) )
                return;
            dungeon_start( ch, false, 0, true, tier );
            dungeon_hold_release();     /* journalled: the deployer may count */
            return;
        }
        if ( word[0] != '\0' && str_cmp( word, "hard" ) && str_cmp( word, "normal" ) )
        {
            send_to_char( "DUNGEON START, DUNGEON START HARD, or DUNGEON START NIGHTMARE "
                          "<tier>.\n\r", ch );
            return;
        }
        if ( dungeon_hold_refuses( ch ) )     /* deploy hold (dungeon_hold.c) */
            return;
        dungeon_start( ch, false, 0, !str_cmp( word, "hard" ), 0 );
        dungeon_hold_release();         /* journalled: the deployer may count */
        return;
    }
    if ( !str_cmp( arg, "join" ) )
    {
        if ( !dungeon_switch_open && !is_staff( ch ) )
        {
            send_to_char( "The dungeons are not open yet.\n\r", ch );
            return;
        }
        if ( dungeon_hold_refuses( ch ) )     /* deploy hold (dungeon_hold.c) */
            return;
        dungeon_join( ch, argument );
        dungeon_hold_release();         /* journalled: the deployer may count */
        return;
    }
    if ( !str_cmp( arg, "leave" ) )
    {
        dungeon_leave( ch );
        return;
    }
    if ( !str_cmp( arg, "return" ) )
    {
        dungeon_return( ch );
        return;
    }
    if ( !str_cmp( arg, "shrine" ) || !str_cmp( arg, "pray" ) )
    {
        dungeon_shrine( ch );
        return;
    }
    if ( !str_cmp( arg, "portal" ) )        /* phase 3b: the town portal */
    {
        dungeon_portal( ch );
        return;
    }
    if ( dungeon_renown_command( ch, arg, argument ) )  /* renown: MARKS, BOUNTY */
        return;
    if ( dungeon_events_command( ch, arg, argument ) )  /* dungeon events: CHALLENGE, EVENTS */
        return;
    send_to_char( "DUNGEON [STATUS], START [HARD|NIGHTMARE <tier>], JOIN <leader>, LEAVE, "
                  "RETURN, SHRINE, PORTAL, TOP or CHALLENGE.  HELP DUNGEON.\n\r", ch );
}

/* ===================================== phase 2a: the boss's affixes */

/* The run of a dungeon boss in a fight, or NULL. */
static DUNGEON_RUN *dungeon_boss_run( const CHAR_DATA *ch )
{
    DUNGEON_RUN *run;

    if ( ch == NULL || !IS_NPC(ch) || ch->dungeon_tag == 0
    ||   DTAG_ROLE( ch->dungeon_tag ) != DROLE_BOSS
    ||   ( run = dungeon_run_by_id( DTAG_ID( ch->dungeon_tag ) ) ) == NULL )
        return NULL;
    return run;
}

/*
 * Whom a dungeon creature's blow on the whole room (the boss's Fire
 * Enchanted, a unique's burst) passes over. Not is_safe_spell's rule for
 * a mobile and a player more than five levels apart: START lets a party
 * spread five levels and Hard's creatures stand three above the floor, so
 * a healer at the bottom of the party who was not fighting it was never
 * burned while the rest were (review, Dec 3, 2026). Every member of the
 * creature's own run in the room is fair. Spared still: the creature
 * itself and the dungeon's own, staff, a safe room, Frozen Tomb and Divine
 * Refuge, any player who is not of the run, and -- as is_safe_spell says --
 * a pet or a charmed creature (an area blow never hits another mobile) and
 * all players from a creature that is charmed or a pet.
 */
bool dungeon_area_spares( CHAR_DATA *ch, CHAR_DATA *vch )
{
    DUNGEON_RUN *run;

    if ( ch == NULL || vch == NULL || vch == ch || ch->in_room == NULL || vch->in_room == NULL )
        return true;
    if ( IS_NPC(vch) )
        return vch->dungeon_tag != 0 || is_safe_spell( ch, vch, true );
    if ( is_staff( vch ) || IS_IMMORTAL(vch) )
        return true;
    if ( !IS_NPC(ch) || ch->dungeon_tag == 0
    ||   ( run = dungeon_run_by_id( DTAG_ID( ch->dungeon_tag ) ) ) == NULL
    ||   dungeon_member_of( run, vch ) == NULL )
        return true;
    if ( IS_AFFECTED(ch, AFF_CHARM) || IS_SET(ch->act, ACT_PET) )
        return true;
    if ( IS_SET(ch->in_room->room_flags, ROOM_SAFE) || IS_SET(vch->in_room->room_flags, ROOM_SAFE) )
        return true;
    return hero_untouchable( ch, vch, true );
}

/* An average blow of the boss's, for its fire and its drain. */
static int dungeon_boss_blow( const CHAR_DATA *ch )
{
    return (int) ( ch->damage[DICE_NUMBER] * ( ch->damage[DICE_TYPE] + 1 ) / 2.0
                 + ch->damage[DICE_BONUS] );
}

/* Gone, or out of the boss's room, since the last blow. */
static bool dungeon_boss_gone( CHAR_DATA *ch, ROOM_INDEX_DATA *room )
{
    return char_data_released( ch ) || ch->in_room != room || ch->position == POS_DEAD;
}

static void dungeon_affix_row( DUNGEON_RUN *run, const char *affix, int round, int a, int b )
{
    char fields[128];

    snprintf( fields, sizeof(fields), "affix=%s round=%d n=%d amount=%d", affix, round, a, b );
    dungeon_log_event( run->id, "affix", fields );
}

static void dungeon_affixes_act( DUNGEON_RUN *run, CHAR_DATA *ch, const int *affix, int naffix,
                                 int round, double strength );

/* Whether a list of affixes holds one. */
static bool dungeon_affix_in( const int *affix, int naffix, int which )
{
    int i;

    for ( i = 0; i < naffix; i++ )
        if ( affix[i] == which )
            return true;
    return false;
}

/*
 * Each round of a dungeon boss's fight (violence_update): what its
 * affixes do besides its strength and armour (set when it was made).
 * Fire Enchanted burns everyone not of the dungeon in its room every few
 * rounds; Vampiric drains its foe and heals by what it took; Summoner
 * calls a creature of its floor to its side, up to a few at once, which
 * pay and drop nothing; Frenzied strikes again, twice more when badly
 * hurt. Every use is a detail-log row (affix=...).
 */
void dungeon_boss_round( CHAR_DATA *ch )
{
    DUNGEON_RUN *run = dungeon_boss_run( ch );
    ROOM_INDEX_DATA *room;
    CHAR_DATA *victim;

    if ( dungeon_unique_round( ch ) )
        return;             /* five more themes: a unique's signature */
    if ( run == NULL )
    {
        dungeon_events_fight_round( ch );   /* dungeon events: a champion's, an elite's */
        return;
    }
    if ( ( victim = ch->fighting ) == NULL || ( room = ch->in_room ) == NULL
    ||   victim->in_room != room || ch->position <= POS_STUNNED )
        return;
    run->boss_rounds++;
    run->boss_hp_before = 0;            /* nothing an instant kill set is pending */
    if ( run->naffix == 0 )
        return;
    dungeon_affixes_act( run, ch, run->affix, run->naffix, run->boss_rounds, 1.0 );
}

/*
 * What a creature's affixes do in a round of its fight: the boss's at
 * strength 1, and (dungeon events) a champion's or a rare elite's at a
 * lesser strength -- the fire's burst, the drain and its heal scaled, at
 * most strength x the summoner's adds (one at least), the frenzy's second
 * doubling only at full strength. `round` is the fight's round count.
 */
static void dungeon_affixes_act( DUNGEON_RUN *run, CHAR_DATA *ch, const int *affix, int naffix,
                                 int round, double strength )
{
    const DUNGEON_TUNING *tu = &run->tune;
    ROOM_INDEX_DATA *room = ch->in_room;
    CHAR_DATA *victim;
    int f = DTAG_FLOOR( ch->dungeon_tag );

    if ( room == NULL || strength <= 0.0 )
        return;

    if ( dungeon_affix_in( affix, naffix, DAFFIX_FIRE ) && round % tu->affix_fire_every == 0
    &&   tu->affix_fire_burst > 0.0 )
    {
        static int sn = -2;
        CHAR_DATA *vch, *vnext;
        int dam = (int) UMAX( 1.0, dungeon_boss_blow( ch ) * tu->affix_fire_burst * strength ),
            hit = 0;

        if ( sn == -2 )
            sn = skill_lookup( "fire breath" );
        act( "{0B$n flares with fire, and flame rolls out across the chamber!{00", ch, NULL, NULL,
             TO_ROOM );
        for ( vch = room->people; vch != NULL; vch = vnext )
        {
            vnext = vch->next_in_room;
            /* The party and what follows it: never the dungeon's own, never
               staff. */
            if ( dungeon_area_spares( ch, vch ) )
                continue;
            damage( ch, vch, dam, sn > 0 ? sn : TYPE_UNDEFINED, DAM_FIRE );
            hit++;
            if ( dungeon_boss_gone( ch, room ) )
                return;
            /* The next in the room may have gone with the last blow. */
            if ( vnext != NULL && ( char_data_released( vnext ) || vnext->in_room != room ) )
                break;
        }
        dungeon_affix_row( run, "fire", round, hit, dam );
    }

    if ( dungeon_affix_in( affix, naffix, DAFFIX_VAMPIRIC ) && round % tu->affix_vamp_every == 0
    &&   tu->affix_vamp_drain > 0.0 && ( victim = ch->fighting ) != NULL && victim->in_room == room
    &&   !( !IS_NPC(victim) && is_staff( victim ) ) )
    {
        static int sn = -2;
        int dam = (int) UMAX( 1.0, dungeon_boss_blow( ch ) * tu->affix_vamp_drain * strength );
        int before = victim->hit, took, healed;

        if ( sn == -2 )
            sn = skill_lookup( "energy drain" );
        damage( ch, victim, dam, sn > 0 ? sn : TYPE_UNDEFINED, DAM_NEGATIVE );
        if ( dungeon_boss_gone( ch, room ) )
            return;
        took = char_data_released( victim ) || victim->in_room != room
             ? UMIN( before, dam ) : URANGE( 0, before - victim->hit, dam );
        healed = (int) UMIN( (double) ( ch->max_hit - ch->hit ), took * tu->affix_vamp_heal );
        if ( healed > 0 )
        {
            ch->hit += healed;
            act( "{0B$n drinks the life it tore away, and its wounds close.{00", ch, NULL, NULL,
                 TO_ROOM );
        }
        dungeon_affix_row( run, "vampiric", round, took, healed );
    }

    if ( dungeon_affix_in( affix, naffix, DAFFIX_SUMMONER ) && round % tu->affix_summon_every == 0
    &&   tu->affix_summon_max > 0 && run->boss_summons < tu->affix_summon_max * 2
    &&   ( victim = ch->fighting ) != NULL && victim->in_room == room )
    {
        CHAR_DATA *rch;
        int adds = 0;

        for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
            if ( IS_NPC(rch) && rch->dungeon_tag != 0 && DTAG_ID( rch->dungeon_tag ) == run->id
            &&   DTAG_ROLE( rch->dungeon_tag ) == DROLE_ADD )
                adds++;
        if ( adds < UMAX( 1, (int) ( tu->affix_summon_max * UMIN( 1.0, strength ) ) ) )
        {
            DRNG r;
            CHAR_DATA *add;
            int level = UMAX( 1, ch->level - 2 );

            drng_seed( &r, run->seed, DRNG_ENEMIES, (uint32_t) ( 5000 + round ) );
            add = dungeon_mob_new( run, f, DROLE_ADD, level,
                                   dungeon_pool_pick( dungeon_run_theme( run ), &r, level ), room,
                                   dungeon_party_size( run ), 0.0 );
            if ( add != NULL )
            {
                run->boss_summons++;
                act( "{0B$n calls out, and $N answers from the dark!{00", ch, NULL, add, TO_ROOM );
                dungeon_affix_row( run, "summoner", round, adds + 1, add->max_hit );
                multi_hit( add, victim, TYPE_UNDEFINED );
                if ( dungeon_boss_gone( ch, room ) )
                    return;
            }
        }
    }

    if ( dungeon_affix_in( affix, naffix, DAFFIX_FRENZIED ) && tu->affix_frenzy_blows > 0 )
    {
        int blows = tu->affix_frenzy_blows, i;

        if ( strength >= 1.0 && ch->max_hit > 0
        &&   ch->hit * 100 < ch->max_hit * tu->affix_frenzy_below )
            blows *= 2;
        for ( i = 0; i < blows; i++ )
        {
            if ( ( victim = ch->fighting ) == NULL || victim->in_room != room
            ||   victim->position == POS_DEAD )
                break;
            one_hit( ch, victim, TYPE_UNDEFINED );
            if ( dungeon_boss_gone( ch, room ) )
                return;
        }
        if ( i > 0 )
            dungeon_affix_row( run, "frenzied", round, i, 0 );
    }
}

/*
 * An instant kill -- a fatality, Farslay, a death ray -- is one hard blow
 * to a dungeon boss, a tenth of its hit points, never its death unless
 * that blow is enough (section 2, "Bosses"; raw_kill asks this first, as
 * it asks the goblin). The tenth comes off the hit points the boss really
 * has: whatever took them -- a blow, a fire or frost shield's reflection,
 * a trap, a heal -- they are its own, and the conversion never raises
 * them. It once took the greater of those and what it had at its last
 * round (or last landed blow), so a shield's reflection, which never
 * passes damage(), came back with the instant kill (review, Dec 4, 2026).
 * Farslay alone sets them, to one, before it kills: it asks
 * dungeon_boss_before_instant_kill first, and the tenth comes off what
 * the boss had then -- honoured only while it still stands at that one,
 * and forgotten at its next blow or round. Staff kill outright, as
 * everywhere.
 */
void dungeon_boss_before_instant_kill( const CHAR_DATA *ch )
{
    DUNGEON_RUN *run = dungeon_boss_run( ch );

    if ( run != NULL )
        run->boss_hp_before = UMAX( 1, ch->hit );
}

/* damage(): a blow landed on the boss, so nothing Farslay noted before
   it is still pending. */
void dungeon_boss_struck( const CHAR_DATA *ch )
{
    DUNGEON_RUN *run = dungeon_boss_run( ch );

    if ( run != NULL )
        run->boss_hp_before = 0;
}

bool dungeon_boss_cheats_death( CHAR_DATA *killer, CHAR_DATA *victim )
{
    DUNGEON_RUN *run = dungeon_boss_run( victim );
    int had, share, before;

    if ( run == NULL )
        return false;
    before = run->boss_hp_before;
    run->boss_hp_before = 0;
    if ( victim->position == POS_DEAD
    ||   ( killer != NULL && !IS_NPC(killer) && is_staff( killer ) ) )
        return false;
    had = victim->hit;
    if ( before > 0 && victim->hit <= 1 )
        had = UMIN( before, victim->max_hit );  /* what Farslay found */
    share = UMAX( 1, victim->max_hit / 10 );
    if ( had - share < 1 )
        return false;
    victim->hit = had - share;
    if ( victim->position <= POS_STUNNED )
        victim->position = victim->fighting != NULL ? POS_FIGHTING : POS_STANDING;
    act( "$n reels from the blow, but will not fall to it: $e must be worn down.",
         victim, NULL, NULL, TO_ROOM );
    dungeon_affix_row( run, "instant-kill", run->boss_rounds, share, victim->hit );
    return true;
}

/* Whether a run is a Hard one (dungeon_loot.c's boss rates). */
bool dungeon_run_hard( int run_id )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;

    return run != NULL && run->hard;
}

/* ================================================ wave B's stubs */

/* dungeon_roll_loot and dungeon_roll_gem are wave B's, in dungeon_loot.c. */

/* dungeon_gear_factor is dungeon_compare.c's and dungeon_log_event
   dungeonlog.c's (wave B). */

/* For them: a public row, and the tuning in force (dungeon_loot.c's rows,
   dungeon_compare.c's weights). */
void dungeon_summary_row( const char *kind, int run_id, const char *fields )
{
    dungeon_log_row( kind, run_id, fields );
}

const DUNGEON_TUNING *dungeon_tuning_now( void )
{
    return &tune_now;
}

/* The switch, for the dungeon herald (dungeon_herald.c): whether players
   may start a run. */
bool dungeon_is_open( void )
{
    return dungeon_switch_open;
}

/* Whether a player is in a run now or started one (or joined one) today,
   by the dungeons' own day (current_time / 86400, the quest point day):
   the herald has nothing to tell them. The cooldown is the only trace a
   start leaves; staff test runs leave none. */
bool dungeon_ran_today( CHAR_DATA *ch )
{
    time_t started;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return false;
    if ( ch->pcdata->dungeon_run != 0 )
        return true;
    if ( ch->pcdata->dungeon_cooldown == 0 )
        return false;
    started = ch->pcdata->dungeon_cooldown - (time_t) tune_now.start_cooldown * 60;
    return (long) ( started / 86400 ) == (long) ( current_time / 86400 );
}

const DTUNE_TABLE *dungeon_tuning_table( void )
{
    return tune_effective;
}

/* ===================================== phase 3a hook: Mudlet floor maps */
/* dungeon_map.c draws a floor on a client's map (its GMCP messages) and
   keeps the tattered dungeon map; it reads the run only through these.
   Elsewhere here, one line each: dungeon_strip_keys strips the map too,
   dungeon_make_floor gives floor 1's to an enemy, dungeon_death strips a
   dying member's and marks a carrier's for its killer. */

bool dungeon_map_floor( const ROOM_INDEX_DATA *room, DUNGEON_MAP_FLOOR *out )
{
    DUNGEON_RUN *run;
    int f, i;

    if ( out == NULL || ( run = dungeon_run_at( room, &f, &i ) ) == NULL )
        return false;
    out->run_id      = run->id;
    out->floor       = f;
    out->floors      = run->floors;
    out->index       = i;
    out->last        = f == run->floors - 1;
    out->stairs_open = run->floor[f].stairs_open;
    out->name        = run->name;
    out->layout      = &run->floor[f].layout;
    out->rooms       = run->floor[f].room;
    out->bonus       = f == DUNGEON_BONUS_FLOOR;      /* Dec 2026: the vault level */
    out->parent      = run->bonus_parent;
    return true;
}

bool dungeon_map_run_live( int run_id )
{
    return run_id > 0 && dungeon_run_by_id( run_id ) != NULL;
}

bool dungeon_map_trash_of( const CHAR_DATA *mob, int run_id )
{
    return mob != NULL && IS_NPC(mob) && mob->dungeon_tag != 0
        && DTAG_ID( mob->dungeon_tag ) == run_id && DTAG_ROLE( mob->dungeon_tag ) == DROLE_TRASH;
}

/* ======== phase 3b hooks: the town portal and the Oracle's live context */
/* dungeon_portal.c keeps the town portals and reads a run only through
   these. Elsewhere here, one marked line each: do_dungeon's PORTAL,
   dungeon_return's way back through a waiting portal, dungeon_status's
   line, and dungeon_update's tick and the run held open while a portal
   waits. oracle.c's question STATE asks dungeon_oracle_state. */

bool dungeon_portal_member( CHAR_DATA *ch, DUNGEON_PORTAL_INFO *out )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m;
    int f = -1;

    if ( ch == NULL || IS_NPC(ch) || out == NULL || ( run = dungeon_run_of( ch, &m ) ) == NULL )
        return false;
    memset( out, 0, sizeof(*out) );
    out->run_id   = run->id;
    out->serial   = m->serial;
    out->current  = run->current;
    out->inside   = dungeon_run_at( ch->in_room, &f, NULL ) == run;
    out->floor    = out->inside ? f : -1;
    out->complete = run->complete;
    out->over     = run->complete || run->collapse_why == DEND_LIMIT;
    return true;
}

bool dungeon_portal_still_member( int run_id, const char *name )
{
    DUNGEON_RUN *run = dungeon_run_by_id( run_id );
    int i;

    if ( run == NULL || name == NULL )
        return false;
    for ( i = 0; i < run->nmembers; i++ )
        if ( run->member[i].active && !str_cmp( run->member[i].name, name ) )
            return true;
    return false;
}

ROOM_INDEX_DATA *dungeon_portal_room( int run_id, int vnum )
{
    DUNGEON_RUN *run = dungeon_run_by_id( run_id );
    ROOM_INDEX_DATA *room;

    if ( run == NULL )
        return NULL;
    /* By vnum, never a kept pointer: the floor may have been freed, and its
       slot taken by another run since. */
    room = dungeon_vnum( vnum ) ? get_room_index( vnum ) : NULL;
    if ( room != NULL && dungeon_run_at( room, NULL, NULL ) == run )
        return room;
    return dungeon_floor_entry( run, run->current );
}

ROOM_INDEX_DATA *dungeon_portal_hall( void )
{
    return dungeon_hall();
}

void dungeon_portal_go( CHAR_DATA *ch, ROOM_INDEX_DATA *to )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m = NULL;
    int f;

    if ( ch == NULL || to == NULL )
        return;
    run = dungeon_run_of( ch, &m );
    if ( run != NULL && m != NULL && dungeon_run_at( to, &f, NULL ) == run )
    {
        dungeon_floor_arrive( run, m, ch, f );     /* Dec 2026 */
        dungeon_move( ch, to, "$n steps into a shimmering portal and is gone.",
                      "A shimmering portal opens; $n steps out of it, and it closes." );
        dungeon_vaults_owed( run, m, ch );
        return;
    }
    /* Out to the hall: dungeon_portal.c has told the room already. */
    dungeon_move( ch, to, NULL, "A shimmering portal opens, and $n steps out of it." );
}

/* One word for the state: the field's own separators taken out. */
static void dungeon_oracle_word( char *out, size_t size, const char *text )
{
    char *p;

    toc_strlcpy( out, text != NULL ? text : "", size );
    for ( p = out; *p != '\0'; p++ )
        if ( *p == '|' || *p == ':' || *p == ';' || *p == '=' || *p == '{' )
            *p = ' ';
}

/*
 * "dungeon=open:1|run:1|mode:hard|...|cooldown:12;" -- the asker's run
 * and dungeon standing for the Oracle's live context (webadmin/oracle.py
 * parse_state). Nothing for a character with no run, no wait, no run
 * started today and no dungeon quest points today. Private to the asker:
 * the web side never caches an answer built from it.
 */
void dungeon_oracle_state( CHAR_DATA *ch, char *out, size_t size )
{
    DUNGEON_RUN *run;
    DUNGEON_MEMBER *m = NULL;
    char part[256], word[96], aff[160];
    long today = (long) ( current_time / 86400 );
    int cool, qp_today;

    if ( out == NULL || size == 0 )
        return;
    out[0] = '\0';
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    run = dungeon_run_of( ch, &m );
    cool = dungeon_cooldown_left( ch );
    qp_today = ch->pcdata->dungeon_qp_day == today ? ch->pcdata->dungeon_qp_today : 0;
    if ( run == NULL && cool <= 0 && !dungeon_ran_today( ch ) && qp_today <= 0
    &&   dungeon_tier_best( ch ) <= 0 )            /* nightmare tiers: a best tier is news */
        return;

    toc_strlcpy( out, dungeon_switch_open ? "dungeon=open:1" : "dungeon=open:0", size );
    if ( run != NULL && m != NULL )
    {
        DUNGEON_FLOOR *fl = &run->floor[run->current];
        long left = (long) ( run->limit_at - current_time );

        /* The words by bounded copies, the numbers by snprintf: gcc cannot
           bound a theme key or a run name inside one format. */
        toc_strlcat( out, run->hard ? "|run:1|mode:hard|theme:" : "|run:1|mode:normal|theme:",
                     size );
        dungeon_oracle_word( word, sizeof(word), dungeon_run_theme( run )->key );
        toc_strlcat( out, word, size );
        toc_strlcat( out, "|name:", size );
        dungeon_oracle_word( word, sizeof(word), run->name );
        toc_strlcat( out, word, size );
        snprintf( part, sizeof(part), "|floor:%d|floors:%d|level:%d|cleared:%d/%d|left:%ld"
                  "|inside:%d|party:%d", run->current + 1, run->floors, fl->level,
                  fl->trash_dead + ( fl->mini_dead ? 1 : 0 ), fl->trash_total + 1,
                  left > 0 ? ( left + 59 ) / 60 : 0L, dungeon_in_run( run, ch ) ? 1 : 0,
                  dungeon_active_count( run ) );
        toc_strlcat( out, part, size );
        dungeon_oracle_floor( run, ch, out, size );     /* Dec 2026: the floor's modifier */
        {
            /* Tenths as whole numbers: a %f is up to 312 bytes to gcc. */
            int lv = (int) lround( URANGE( 0.0, m->levels, 1000.0 ) * 10.0 );
            int cap = (int) lround( URANGE( 0.0, dungeon_xp_cap( run ), 1000.0 ) * 10.0 );

            snprintf( part, sizeof(part), "|levels:%d.%d|cap:%d.%d|xp:%ld|qp:%d|complete:%d",
                      lv / 10, lv % 10, cap / 10, cap % 10, m->xp, m->qp,
                      run->complete ? 1 : 0 );
        }
        toc_strlcat( out, part, size );
        /* The boss and its affixes once its floor is made, as STATUS says. */
        if ( run->current == run->floors - 1 && fl->made && !fl->boss_dead )
        {
            dungeon_oracle_word( word, sizeof(word), run->boss_name );
            toc_strlcat( out, "|boss:", size );
            toc_strlcat( out, word, size );
            dungeon_oracle_word( word, sizeof(word), run->naffix > 0
                                 ? dungeon_affix_text( run, false, aff, sizeof(aff) ) : "none" );
            toc_strlcat( out, "|affixes:", size );
            toc_strlcat( out, word, size );
        }
        snprintf( part, sizeof(part), "|portal:%d", dungeon_portal_minutes( ch ) );
        toc_strlcat( out, part, size );
    }
    else
        toc_strlcat( out, "|run:0", size );
    snprintf( part, sizeof(part), "|cooldown:%d|hard_open:%d|best:%d",
              cool > 0 ? ( cool + 59 ) / 60 : 0, dungeon_hard_open( ch ) ? 1 : 0,
              ch->pcdata->dungeon_best > 0 ? ( ch->pcdata->dungeon_best + 59 ) / 60 : 0 );
    toc_strlcat( out, part, size );
    if ( ch->level >= 50 )
    {
        snprintf( part, sizeof(part), "|qp_today:%d|qp_full:%d|qp_half:%d", qp_today,
                  tune_now.qp_daily_full, tune_now.qp_daily_half );
        toc_strlcat( out, part, size );
    }
    dungeon_tier_oracle( ch, run != NULL ? run->id : 0, out, size );  /* nightmare tiers */
    toc_strlcat( out, ";", size );
}

/* ================================ five more themes: bosses and uniques */

/*
 * The run's side of the named uniques (dungeon_unique.c dresses one and
 * acts for it) and of the #BOSSES flavour. A floor's unique is drawn when
 * the floor is made (dunique_roll, its own stream: the floor's layout and
 * creatures draw as before), stands in a room of the floor at the floor's
 * level, and is a guardian to everything that counts -- strength, a
 * mini-boss roll for every member inside, a guardian's experience --
 * except that it holds nothing shut. Rows: `theme` at the start, `unique`
 * when one is placed, `unique-ability` each time its signature is used,
 * and its `kill` row says role=unique.
 */

/* A row value with no spaces ("The_Sporewarren"). */
static void dungeon_row_word( char *out, size_t size, const char *text )
{
    size_t i;

    for ( i = 0; text[i] != '\0' && i + 1 < size; i++ )
        out[i] = text[i] == ' ' || text[i] == '\t' ? '_' : text[i];
    out[i] = '\0';
}

/* The unique floor f holds (its entry), split; false for none. */
static bool dungeon_unique_of( const DUNGEON_RUN *run, int f, DUNIQUE *u )
{
    const DTHEME_TEXT *tt = &dungeon_run_theme( run )->text;
    int entry = f >= 0 && f < DUNGEON_MAX_FLOORS ? run->unique_on[f] - 1 : -1;
    char err[160];

    return entry >= 0 && entry < tt->uniques.n && dunique_split( tt->uniques.s[entry], u, err,
                                                                  sizeof(err) );
}

/* "spell:faerie_fire", "burst:frost", "drain", "frenzy". */
static const char *dungeon_unique_ability( const DUNIQUE *u, char *buf, size_t size )
{
    char arg[sizeof(u->arg)];

    dungeon_row_word( arg, sizeof(arg), u->arg );
    snprintf( buf, size, "%s%s", u->kind == DUNIQUE_SPELL ? "spell:" : u->kind == DUNIQUE_BURST
              ? "burst:" : u->kind == DUNIQUE_DRAIN ? "drain" : "frenzy",
              u->kind == DUNIQUE_SPELL || u->kind == DUNIQUE_BURST ? arg : "" );
    return buf;
}

/* The boss's #BOSSES flavour: with mob, leading its description; without,
   told to the party as its floor is made. Nothing for an older theme's. */
static void dungeon_boss_flavour( DUNGEON_RUN *run, CHAR_DATA *mob, const MOB_INDEX_DATA *look )
{
    const DTHEME_TEXT *tt = &dungeon_run_theme( run )->text;
    char name[DTHEME_BOSS_NAME], flavour[DTHEME_FLAVOUR], buf[MAX_STRING_LENGTH];

    if ( run->boss_entry < 0 || run->boss_entry >= tt->bosses.n
    ||   !dtheme_boss_split( tt->bosses.s[run->boss_entry], name, sizeof(name), flavour,
                             sizeof(flavour) ) )
        return;
    if ( mob == NULL )
    {
        snprintf( buf, sizeof(buf), "{0B%s: %s{00\n\r", run->boss_name, flavour );
        dungeon_to_party( run, buf );
        return;
    }
    {
        char wrapped[600];

        dungeon_wrap( wrapped, sizeof(wrapped), flavour );
        snprintf( buf, sizeof(buf), "%s\n\r%s", wrapped,
                  look != NULL && look->description != NULL ? look->description : "" );
        free_string( mob->description );
        mob->description = str_dup( buf );
    }
}

static void dungeon_unique_place( DUNGEON_RUN *run, int f, int foe, const int *eligible,
                                  int neligible, int party, double gear )
{
    const DUNGEON_THEME *th = dungeon_run_theme( run );
    const DUNGEON_TUNING *tu = &run->tune;
    DUNGEON_FLOOR *fl;
    CHAR_DATA *mob;
    DUNIQUE u;
    DRNG r;
    char err[160], key[64], ability[48], fields[400], line[300];
    int at, pick;

    if ( f < 0 || f >= DUNGEON_MAX_FLOORS || neligible <= 0 )
        return;
    fl = &run->floor[f];
    pick = dunique_roll( run->seed, f, tu->unique_chance, tu->unique_max, run->unique_count,
                         run->unique_seen, th->text.uniques.n, neligible, &at );
    if ( pick < 0 || at < 0 || at >= neligible
    ||   !dunique_split( th->text.uniques.s[pick], &u, err, sizeof(err) ) )
        return;
    /* Counted whether or not it could be made: never the same one twice. */
    run->unique_seen |= 1u << pick;
    run->unique_count++;
    drng_seed( &r, run->seed, DRNG_UNIQUE, (uint32_t) ( 100 + f ) );
    dungeon_mob_unique = &u;
    mob = dungeon_mob_new( run, f, DROLE_MINI, foe, dungeon_pool_pick( th, &r, foe ),
                           fl->room[eligible[at]], party, gear );
    dungeon_mob_unique = NULL;
    if ( mob == NULL )
        return;
    run->unique_on[f] = pick + 1;
    run->unique_rounds[f] = 0;
    snprintf( line, sizeof(line), "{0RSomething rare walks this floor: %s.{00\n\r", u.shortd );
    dungeon_to_party( run, line );
    dungeon_row_word( key, sizeof(key), u.words );
    snprintf( fields, sizeof(fields), "floor=%d entry=%d key=%s ability=%s level=%d hp=%d room=%d "
              "met=%d", f + 1, pick, key, dungeon_unique_ability( &u, ability, sizeof(ability) ),
              mob->level, mob->max_hit, fl->room[eligible[at]]->vnum, run->unique_count );
    dungeon_log_event( run->id, "unique", fields );
}

/* Each round of a unique's fight (dungeon_boss_round asks first): its
   signature every `uniques every` rounds. True for any unique. */
static bool dungeon_unique_round( CHAR_DATA *ch )
{
    DUNGEON_RUN *run;
    DUNIQUE u;
    int f, n, amount, rounds;
    char fields[240], key[64], ability[48];

    if ( !dungeon_unique_mob( ch ) )
        return false;
    if ( ch->dungeon_tag == 0 || ch->fighting == NULL
    ||   ( run = dungeon_run_by_id( DTAG_ID( ch->dungeon_tag ) ) ) == NULL
    ||   ( f = DTAG_FLOOR( ch->dungeon_tag ) ) >= DUNGEON_MAX_FLOORS
    ||   !dungeon_unique_of( run, f, &u ) )
        return true;
    rounds = ++run->unique_rounds[f];
    if ( rounds % UMAX( 1, run->tune.unique_every ) != 0
    ||   !dungeon_unique_use( ch, &u, &run->tune, &n, &amount ) )
        return true;
    /* ch may be gone now: only the run and the copy are used. */
    dungeon_row_word( key, sizeof(key), u.words );
    snprintf( fields, sizeof(fields), "floor=%d key=%s ability=%s round=%d n=%d amount=%d", f + 1,
              key, dungeon_unique_ability( &u, ability, sizeof(ability) ), rounds, n, amount );
    dungeon_log_event( run->id, "unique-ability", fields );
    return true;
}

/* DUNGEON STAT's line for a floor's unique: where it stands, or slain. */
static void dungeon_unique_stat( CHAR_DATA *ch, DUNGEON_RUN *run, int f )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    DUNIQUE u;
    char buf[300], ability[48];
    int at = 0, i;

    if ( !dungeon_unique_of( run, f, &u ) )
        return;
    for ( i = 0; i < fl->layout.count && !fl->freed && at == 0; i++ )
    {
        CHAR_DATA *rch;

        for ( rch = fl->room[i]->people; rch != NULL; rch = rch->next_in_room )
            if ( dungeon_unique_mob( rch ) && rch->dungeon_tag != 0
            &&   DTAG_ID( rch->dungeon_tag ) == run->id && DTAG_FLOOR( rch->dungeon_tag ) == f )
            {
                at = fl->room[i]->vnum;
                break;
            }
    }
    if ( at > 0 )
        snprintf( buf, sizeof(buf), "    Unique: %s (%s) in room %d, %d round%s fought\n\r",
                  u.shortd, dungeon_unique_ability( &u, ability, sizeof(ability) ), at,
                  run->unique_rounds[f], run->unique_rounds[f] == 1 ? "" : "s" );
    else
        snprintf( buf, sizeof(buf), "    Unique: %s (%s), slain or gone\n\r", u.shortd,
                  dungeon_unique_ability( &u, ability, sizeof(ability) ) );
    send_to_char( buf, ch );
}

/* The run's theme row: which, its name, its boss and what the theme holds. */
static void dungeon_theme_row( DUNGEON_RUN *run )
{
    const DUNGEON_THEME *th = dungeon_run_theme( run );
    char name[80], boss[80], fields[400];

    dungeon_row_word( name, sizeof(name), run->name );
    dungeon_row_word( boss, sizeof(boss), run->boss_name );
    snprintf( fields, sizeof(fields), "theme=%.15s name=%s boss=%s boss_entry=%d bosses=%d "
              "uniques=%d looks=%d", th->key, name, boss, run->boss_entry, th->text.bosses.n,
              th->text.uniques.n, th->pool_n );
    dungeon_log_event( run->id, "theme", fields );
}

/* ============ Dec 2026: layouts, secret rooms, vault level, modifiers */
/* AGENTS.md, "Dungeons: layouts, secrets, floor modifiers". The shapes
   and secret rooms are laid out in dungeon_rules.c (dlayout_generate);
   this block dresses them in the world. Elsewhere here, one marked line
   each: dungeon_make_floor's params, eligible rooms, extras and log
   fields; the stair and portal arrivals; dungeon_death's vault-level drop
   and modifiers; the side passage in dungeon_move_refused; the vault
   level freed with its floor (dungeon_update) and in a collapse; STATUS,
   STAT, WHERE, the Oracle's line; DUNGEON MODIFIER. */

void set_fighting( CHAR_DATA *ch, CHAR_DATA *victim );     /* fight.c */

/* A floor as players count it: the vault level is "below floor N". */
static int dungeon_floor_number( const DUNGEON_RUN *run, int f )
{
    return f == DUNGEON_BONUS_FLOOR && run->bonus_parent >= 0 ? run->bonus_parent + 1 : f + 1;
}

/* The floor's modifier: staff's for the run (DUNGEON MODIFIER), else the
   seed's. A test world (tests/live_mud.py) sets TOC_NO_DUNGEON_MODIFIERS so
   a random one never lands in another test's way; staff's still apply. */
static int dungeon_floor_modifier( const DUNGEON_RUN *run, int f )
{
    if ( run->forced_modifier >= 0 && run->forced_modifier < DMOD_N )
        return run->forced_modifier;
    if ( getenv( "TOC_NO_DUNGEON_MODIFIERS" ) != NULL )
        return DMOD_NONE;
    return dmod_roll( &run->tune, run->seed, f, run->hard );
}

/* A room's description again with one more sentence, wrapped as the rest. */
static void dungeon_room_add_line( ROOM_INDEX_DATA *room, const char *sentence )
{
    char flat[1600], wrapped[1800];
    const char *s;
    size_t n = 0;

    if ( room == NULL || room->description == NULL )
        return;
    for ( s = room->description; *s != '\0' && n + 1 < sizeof(flat); s++ )
        flat[n++] = ( *s == '\n' || *s == '\r' ) ? ' ' : *s;
    flat[n] = '\0';
    toc_strlcat( flat, " ", sizeof(flat) );
    toc_strlcat( flat, sentence, sizeof(flat) );
    dungeon_wrap( wrapped, sizeof(wrapped), flat );
    free_string( room->description );
    room->description = str_dup( wrapped );
}

/* A room of the vault level worded again as `feature`, with a sentence. */
static void dungeon_room_retext( DUNGEON_RUN *run, ROOM_INDEX_DATA *room, int feature,
                                 const char *title, const char *sentence, DRNG *r )
{
    char text[1024], flat[1400], wrapped[1600];
    const char *themed;

    dtheme_room( &dungeon_run_theme( run )->text, feature, false, r, &themed, text,
                 sizeof(text) );
    snprintf( flat, sizeof(flat), "%s %s", text, sentence != NULL ? sentence : "" );
    dungeon_wrap( wrapped, sizeof(wrapped), flat );
    free_string( room->name );
    room->name = str_dup( title != NULL ? title : themed );
    free_string( room->description );
    room->description = str_dup( wrapped );
}

/* The floor's healing room (owner, Dec 5, 2026): named and worded as one,
   both regeneration flags (twice the hit points and mana a tick, as any
   healing room in the world), a spring to drink from and fill at, and a
   basket of bread that fills whoever eats a loaf. Its own random stream,
   so no other draw on the floor moves. */
static void dungeon_healing_room( DUNGEON_RUN *run, int f, ROOM_INDEX_DATA *room, int level,
                                  int party )
{
    OBJ_INDEX_DATA *pobj;
    OBJ_DATA *basket = NULL;
    DRNG hr;
    int n;

    if ( room == NULL )
        return;
    drng_seed( &hr, run->seed, DRNG_HEAL, 100u + (uint32_t) f );
    dungeon_room_retext( run, room, DFEAT_NONE, "A Healing Room",
        "This is a healing room.  Nothing is placed to hunt here, and the place "
        "itself mends: resting here heals body and mind twice as fast, and sleeping "
        "here three times as fast as anywhere else in the dungeon.  "
        "Clear water wells into a stone basin (DRINK or FILL at the spring), and a "
        "wicker basket of bread waits beside it.", &hr );
    SET_BIT( room->room_flags, ROOM_HP_REGEN | ROOM_MANA_REGEN );
    if ( ( pobj = get_obj_index( OBJ_VNUM_DUNGEON_SPRING ) ) != NULL )
        obj_to_room( create_object( pobj, -level ), room );
    if ( ( pobj = get_obj_index( OBJ_VNUM_DUNGEON_BASKET ) ) != NULL )
    {
        basket = create_object( pobj, -level );
        obj_to_room( basket, room );
    }
    /* Two loaves a member and one over: a meal now and one before the
       stair. Untouched (dungeon_spill) until taken out of the basket
       (obj_from_obj clears it), so a floor's end takes the loaves left in
       it with the basket; a loaf a player took and dropped goes out with
       their things. */
    if ( basket != NULL && ( pobj = get_obj_index( OBJ_VNUM_DUNGEON_BREAD ) ) != NULL )
        for ( n = 0; n < 2 * UMAX( 1, party ) + 1; n++ )
        {
            OBJ_DATA *bread = create_object( pobj, -level );

            bread->dungeon_spill = true;
            obj_to_obj( bread, basket );
        }
}

/* A pile of coin worth `copper`: platinum, gold or silver, the largest coin
   that still counts it to within 1% (a hundred of them or more). It was
   silver capped at 100000 -- ten million copper -- and from level 50 a
   kill alone is worth more than that (270402 x level), so every vault,
   cache and hoard of a level 50+ run held the same 100000 silver, at 57 a
   fifth of the three kills it stood for (Alaric's run, Dec 11, 2026). */
OBJ_DATA *dungeon_coin_object( long copper )
{
    long n;

    if ( copper < COPPER_PER_SILVER )
        return NULL;
    if ( copper / COPPER_PER_PLATINUM >= 100 )
    {
        n = UMIN( copper / COPPER_PER_PLATINUM, (long) INT_MAX );
        return create_money( (int) n, TYPE_PLATINUM );
    }
    if ( copper / COPPER_PER_GOLD >= 100 )
        return create_money( (int) ( copper / COPPER_PER_GOLD ), TYPE_GOLD );
    return create_money( (int) ( copper / COPPER_PER_SILVER ), TYPE_SILVER );
}

/* A chest of coin (kills' worth at the level) in a room. */
static OBJ_DATA *dungeon_chest( ROOM_INDEX_DATA *room, int level, int kills )
{
    OBJ_INDEX_DATA *pobj = get_obj_index( OBJ_VNUM_DUNGEON_CHEST );
    OBJ_DATA *obj;
    long copper = (long) kills * black_market_kill_value( level );

    if ( pobj == NULL || room == NULL )
        return NULL;
    obj = create_object( pobj, -level );
    obj_to_room( obj, room );
    {
        OBJ_DATA *coins = dungeon_coin_object( copper );

        if ( coins != NULL )
            obj_to_obj( coins, obj );
    }
    return obj;
}

/* Rooms of a floor its creatures may stand in: not the entry, a vault,
   the stairs, the guard's or a secret room. Shuffled on r. */
static int dungeon_floor_open_rooms( DUNGEON_FLOOR *fl, int *out, DRNG *r )
{
    int i, n = 0;

    for ( i = 0; i < fl->layout.count; i++ )
    {
        int feat = fl->layout.room[i].feature;

        if ( feat != DFEAT_ENTRY && feat != DFEAT_VAULT && feat != DFEAT_STAIRS
        &&   feat != DFEAT_GUARD && feat != DFEAT_HEALING && !dfeat_secret( feat )
        &&   i != fl->layout.stairs )
            out[n++] = i;
    }
    for ( i = n - 1; i > 0; i-- )
    {
        int j = drng_range( r, 0, i ), tmp = out[i];

        out[i] = out[j];
        out[j] = tmp;
    }
    return n;
}

/* `count` more ordinary creatures on floor f, dressed from `th`. */
static int dungeon_floor_more( DUNGEON_RUN *run, int f, const DUNGEON_THEME *th, int count,
                               int foe, int party, double gear, DRNG *r )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    const DUNGEON_TUNING *tu = &run->tune;
    int rooms[DLAYOUT_MAX_ROOMS], n = dungeon_floor_open_rooms( fl, rooms, r ), i, placed = 0;

    for ( i = 0; n > 0 && i < count; i++ )
    {
        int tl = foe + drng_range( r, tu->trash_levels_lo, tu->trash_levels_hi );

        if ( dungeon_mob_new( run, f, DROLE_TRASH, tl, dungeon_pool_pick( th, r, tl ),
                              fl->room[rooms[i % n]], party, gear ) != NULL )
            placed++;
    }
    fl->trash_total += placed;
    return placed;
}

/* The side passage's way out of room p (owner, Dec 3, 2026: north, south,
   east or west, never DOWN): a side of p with no exit and no room beyond
   it on the floor's plan, whose opposite side of the vault level's first
   room is as free, so neither map draws the crawlway over a room. The
   sides are tried from one the room's number picks. -1: none. */
static int dungeon_passage_dir( const DLAYOUT *l, int p, const DLAYOUT *below )
{
    static const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };   /* as the plan's */
    const DLAYOUT_ROOM *from = &l->room[p], *to = &below->room[below->entry];
    int n, d, k;

    for ( n = 0; n < 4; n++ )
    {
        bool taken;

        d = ( p + n ) % 4;
        taken = from->exits[d] >= 0 || to->exits[rev_dir[d]] >= 0;
        for ( k = 0; k < l->count && !taken; k++ )
            if ( l->room[k].x == from->x + ddx[d] && l->room[k].y == from->y + ddy[d] )
                taken = true;
        for ( k = 0; k < below->count && !taken; k++ )
            if ( below->room[k].x == to->x - ddx[d] && below->room[k].y == to->y - ddy[d] )
                taken = true;
        if ( !taken )
            return d;
    }
    return -1;
}

/* The secret rooms' ways shut and hidden, their hosts' hint, and what each
   holds; the side passage; then the floor's modifier. */
static void dungeon_floor_extras( DUNGEON_RUN *run, int f, int level, int foe, int party,
                                  double gear )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    const DUNGEON_TUNING *tu = &run->tune;
    DRNG r;
    int i, extra = 0, changed = 0;
    char fields[400], chests[200] = "";

    drng_seed( &r, run->seed, DRNG_MODIFIER, 100u + (uint32_t) f );
    for ( i = 0; i < fl->layout.count; i++ )
    {
        int feat = fl->layout.room[i].feature, dir, host;
        EXIT_DATA *in, *out;

        if ( !dfeat_secret( feat ) || ( host = dlayout_secret_host( &fl->layout, i, &dir ) ) < 0 )
            continue;
        in = fl->room[host]->exit[dir];
        out = fl->room[i]->exit[rev_dir[dir]];
        /* Hidden as the world's secret doors are: no keyword to OPEN it
           by, unseen in EXITS, LOOK and GMCP, shut to PASS DOOR and ghosts
           (move_char). SEARCH opens it (dungeon_search). */
        if ( in != NULL )
            in->exit_info = EX_ISDOOR | EX_CLOSED | EX_SECRET;
        if ( out != NULL )
            out->exit_info = EX_ISDOOR | EX_CLOSED | EX_SECRET;
        dungeon_room_add_line( fl->room[host], "A faint draught stirs along one wall." );
        if ( feat == DFEAT_CACHE )
        {
            OBJ_DATA *chest = dungeon_chest( fl->room[i], level, 3 );

            if ( chest != NULL )
                dungeon_member_drops( run, f, DLOOT_VAULT, NULL, chest );
        }
        else
        {
            OBJ_INDEX_DATA *pobj = get_obj_index( OBJ_VNUM_DUNGEON_SHRINE );

            if ( pobj != NULL )
            {
                OBJ_DATA *obj = create_object( pobj, -level );

                obj->value[0] = 0;
                obj_to_room( obj, fl->room[i] );
            }
        }
    }

    /* The side passage, on the floor the seed chose for it: from the room
       the seed drew, or the next plain room on, that has a side free to
       take it (dungeon_passage_dir). */
    if ( f == run->bonus_parent && f < run->floors - 1
    &&   ( i = dbonus_passage( &fl->layout, run->seed, f ) ) >= 0 )
    {
        DLAYOUT below;
        int k;

        fl->passage = -1;
        if ( dbonus_generate( &below, tu, run->seed, f ) )
            for ( k = 0; k < fl->layout.count && fl->passage < 0; k++ )
            {
                int c = ( i + k ) % fl->layout.count, d;

                if ( fl->layout.room[c].feature == DFEAT_NONE
                &&   ( d = dungeon_passage_dir( &fl->layout, c, &below ) ) >= 0 )
                {
                    fl->passage = c;
                    fl->passage_dir = d;
                }
            }
        if ( fl->passage >= 0 )
        {
            ROOM_INDEX_DATA *room = fl->room[fl->passage];
            char line[120];

            /* It leads nowhere until a member takes it (dungeon_bonus_descend),
               as the stair does. */
            dungeon_exit_new( room, fl->passage_dir, room, false );
            snprintf( line, sizeof(line), "A narrow crawlway leads %s into the dark here.",
                      dir_name[fl->passage_dir] );
            dungeon_room_add_line( room, line );
        }
    }

    fl->modifier = dungeon_floor_modifier( run, f );
    switch ( fl->modifier )
    {
    case DMOD_DARKNESS:
        for ( i = 0; i < fl->layout.count; i++ )
            SET_BIT( fl->room[i]->room_flags, ROOM_DARK );
        break;
    case DMOD_BOUNTIFUL:
        extra = dungeon_floor_more( run, f, dungeon_run_theme( run ),
                            URANGE( 1, (int) ( fl->trash_total * ( tu->bountiful_foes - 1.0 ) + 0.5 ),
                                    15 ), foe, party, gear, &r );
        break;
    case DMOD_HAUNTED:
    {
        /* The restless dead: the crypt's creatures, whatever the theme. */
        int k = dungeon_theme_find( "crypt" );
        const DUNGEON_THEME *th = k >= 0 && dungeon_themes[k].pool_n > 0 ? &dungeon_themes[k]
                                                                         : dungeon_run_theme( run );

        extra = dungeon_floor_more( run, f, th, URANGE( 1, (int) ( fl->trash_total * tu->haunted_foes + 0.5 ),
                                                15 ), foe, party, gear, &r );
        break;
    }
    case DMOD_TREASURE:
    {
        int rooms[DLAYOUT_MAX_ROOMS], n = dungeon_floor_open_rooms( fl, rooms, &r );
        int want = drng_range( &r, tu->treasure_min, tu->treasure_max ), k;

        for ( k = 0; k < want && k < n; k++ )
        {
            OBJ_DATA *chest = dungeon_chest( fl->room[rooms[k]], level, 2 );
            char one[16];

            if ( chest == NULL )
                continue;
            dungeon_member_drops( run, f, DLOOT_TRASH, NULL, chest );
            snprintf( one, sizeof(one), "%s%d", chests[0] != '\0' ? "," : "", fl->room[rooms[k]]->vnum );
            toc_strlcat( chests, one, sizeof(chests) );
        }
        /* Chests require the tarnished vault key; if this treasure floor has
           no vault of its own, place a run-bound key on the floor too. */
        if ( chests[0] != '\0' && fl->layout.vaults == 0 )
        {
            OBJ_INDEX_DATA *pkey = get_obj_index( OBJ_VNUM_DUNGEON_KEY );

            if ( pkey != NULL )
            {
                OBJ_DATA *key = create_object( pkey, -level );

                key->value[0] = run->id;
                obj_to_room( key, fl->room[n > 0 ? rooms[n - 1] : fl->layout.entry] );
            }
        }
        break;
    }
    default:
        break;
    }
    /* Cursed and Frenzied: every creature of the floor, guardian and boss
       too, through their own stats. */
    if ( fl->modifier == DMOD_CURSED || fl->modifier == DMOD_FRENZIED )
        for ( i = 0; i < fl->layout.count; i++ )
        {
            CHAR_DATA *mob;

            for ( mob = fl->room[i]->people; mob != NULL; mob = mob->next_in_room )
            {
                if ( !IS_NPC(mob) || mob->dungeon_tag == 0 || DTAG_ID( mob->dungeon_tag ) != run->id
                ||   DTAG_FLOOR( mob->dungeon_tag ) != f )
                    continue;
                changed++;
                if ( fl->modifier == DMOD_FRENZIED )
                    SET_BIT( mob->affected_by, AFF_HASTE );
                else
                {
                    double die = mob->damage[DICE_NUMBER] * ( mob->damage[DICE_TYPE] + 1 ) / 2.0;
                    double blow = die + mob->damage[DICE_BONUS];

                    mob->damage[DICE_BONUS] = sh_int_clamp( (long long) UMAX( 0.0, blow * tu->cursed_dmg
                                                                               - die + 0.5 ) );
                    /* one_hit adds damroll, not damage[DICE_BONUS] (dungeon_mob_scale): the curse never landed (review, Dec 4, 2026). */
                    mob->damroll = mob->damage[DICE_BONUS];
                    if ( tu->cursed_regen )
                        SET_BIT( mob->affected_by, AFF_REGENERATION );
                }
            }
        }
    if ( fl->modifier != DMOD_NONE )
    {
        snprintf( fields, sizeof(fields), "floor=%d modifier=%s trash=%d extra=%d changed=%d "
                  "chests=%s", f + 1, dmod_key( fl->modifier ), fl->trash_total, extra, changed,
                  chests[0] != '\0' ? chests : "-" );
        dungeon_log_event( run->id, "modifier", fields );
    }
}

static void dungeon_floor_fields( DUNGEON_RUN *run, int f, char *fields, size_t size )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    char more[160];

    snprintf( more, sizeof(more), " shape=%s secrets=%d modifier=%s passage=%d",
              dshape_key( fl->layout.shape ), fl->layout.secrets, dmod_key( fl->modifier ),
              fl->passage >= 0 ? fl->room[fl->passage]->vnum : 0 );
    toc_strlcat( fields, more, size );
}

/* What a member is told reaching a floor the first time: its modifier;
   the vault level, what it is. */
/* The way back from the vault level's first room, as a word. */
static const char *dungeon_crawlway_back( const DUNGEON_RUN *run )
{
    int d = run->bonus_parent >= 0 ? run->floor[run->bonus_parent].passage_dir : -1;

    return d >= 0 && d < 4 ? dir_name[rev_dir[d]] : "the way";
}

static void dungeon_floor_arrive( DUNGEON_RUN *run, DUNGEON_MEMBER *m, CHAR_DATA *ch, int f )
{
    char buf[400];

    if ( m == NULL || f < 0 || f >= DUNGEON_FLOOR_SLOTS )
        return;
    if ( !m->on_floor[f] && ch != NULL && !IS_NPC(ch) )
    {
        if ( f == DUNGEON_BONUS_FLOOR )
        {
            snprintf( buf, sizeof(buf), "{0CYou squeeze along the crawlway into a hidden vault "
                      "level.  Its hoard lies at the far end; %s from where you came in leads "
                      "back.{00\n\r", dungeon_crawlway_back( run ) );
            send_to_char( buf, ch );
        }
        else
        {
            /* Which floor, and the way on (owner, Dec 3, 2026): the stair
               down from a floor was a strange dead end with nothing said. */
            if ( f < run->floors - 1 )
                snprintf( buf, sizeof(buf), "{0CFloor %d of %d.  There is no way back up.  Slay "
                          "this floor's (Guardian) and its stair DOWN opens.  DUNGEON LEAVE takes "
                          "you out to the hall.{00\n\r", f + 1, run->floors );
            else
                snprintf( buf, sizeof(buf), "{0CFloor %d of %d, the last: %s waits here.  Slay it "
                          "and the way home opens.  DUNGEON LEAVE takes you out to the hall.{00\n\r",
                          f + 1, run->floors, run->boss_name );
            send_to_char( buf, ch );
            if ( run->floor[f].modifier != DMOD_NONE )
            {
                snprintf( buf, sizeof(buf), "{0BFloor %d is %s.  %s{00\n\r", f + 1,
                          dmod_name( run->floor[f].modifier ), dmod_says( run->floor[f].modifier ) );
                send_to_char( buf, ch );
            }
        }
    }
    m->on_floor[f] = true;
}

/* Down the side passage: the vault level is made the first time a member
   takes it, at the floor's level, as a floor below is. */
static bool dungeon_make_bonus( DUNGEON_RUN *run, int parent )
{
    DUNGEON_FLOOR *fl = &run->floor[DUNGEON_BONUS_FLOOR], *up = &run->floor[parent];
    const DUNGEON_TUNING *tu = &run->tune;
    DRNG r;
    int i, d, foe, placed = 0, party = dungeon_party_size( run ), rooms[DLAYOUT_MAX_ROOMS], n;
    double gear = dungeon_party_gear( run );
    char fields[200];

    if ( fl->made || up->passage < 0 || !up->made || up->freed
    ||   !dbonus_generate( &fl->layout, tu, run->seed, parent ) )
        return false;
    fl->level = up->level;
    fl->passage = -1;
    fl->passage_dir = -1;
    fl->modifier = DMOD_NONE;
    foe = fl->level + ( run->hard ? tu->hard_levels : 0 )
        + dungeon_tier_levels( run->id );           /* nightmare tiers, as the floor's own */
    drng_seed( &r, run->seed, DRNG_BONUS, 200u + (uint32_t) parent );
    for ( i = 0; i < fl->layout.count; i++ )
        if ( ( fl->room[i] = dungeon_room_new( run, DUNGEON_BONUS_FLOOR, i, &r, false ) ) == NULL )
        {
            while ( --i >= 0 )
                extract_room( fl->room[i] );
            return false;
        }
    fl->made = true;
    fl->freed = false;
    fl->entered = current_time;
    fl->mini_dead = true;           /* no guardian: nothing to open */
    for ( i = 0; i < fl->layout.count; i++ )
        for ( d = 0; d < 4; d++ )
            if ( fl->layout.room[i].exits[d] >= 0 )
                dungeon_exit_new( fl->room[i], d, fl->room[fl->layout.room[i].exits[d]], false );
    /* Back along the crawlway to the passage's room; the hoard at the far
       end. */
    dungeon_exit_new( fl->room[fl->layout.entry], rev_dir[up->passage_dir],
                      up->room[up->passage], false );
    {
        char line[120];

        snprintf( line, sizeof(line), "A narrow crawlway leads back %s to the floor above.",
                  dir_name[rev_dir[up->passage_dir]] );
        dungeon_room_retext( run, fl->room[fl->layout.entry], DFEAT_NONE, "The end of a crawlway",
                             line, &r );
    }
    dungeon_room_retext( run, fl->room[fl->layout.stairs], DFEAT_VAULT, NULL,
                         "Coin and treasure lie heaped about it: someone hid a hoard here.", &r );
    {
        OBJ_DATA *chest = dungeon_chest( fl->room[fl->layout.stairs], fl->level, 4 );

        if ( chest != NULL )
            dungeon_member_drops( run, DUNGEON_BONUS_FLOOR, DLOOT_VAULT, NULL, chest );
    }
    n = dungeon_floor_open_rooms( fl, rooms, &r );
    for ( i = 0; n > 0 && i < (int) ( tu->bonus_foes * fl->layout.count + 0.5 ); i++ )
    {
        int tl = foe + drng_range( &r, tu->trash_levels_lo, tu->trash_levels_hi );

        if ( dungeon_mob_new( run, DUNGEON_BONUS_FLOOR, DROLE_TRASH, tl,
                              dungeon_pool_pick( dungeon_run_theme( run ), &r, tl ),
                              fl->room[rooms[i % n]], party, gear ) != NULL )
            placed++;
    }
    fl->trash_total = placed;
    snprintf( fields, sizeof(fields), "below=%d level=%d rooms=%d trash=%d shape=%s layout=%08x",
              parent + 1, fl->level, fl->layout.count, placed, dshape_key( fl->layout.shape ),
              dlayout_hash( &fl->layout ) );
    dungeon_log_event( run->id, "vault-level", fields );
    return true;
}

static bool dungeon_bonus_descend( DUNGEON_RUN *run, int f, CHAR_DATA *ch )
{
    DUNGEON_FLOOR *fl = &run->floor[DUNGEON_BONUS_FLOOR], *up = &run->floor[f];
    DUNGEON_MEMBER *m;

    if ( !fl->made )
    {
        /* Only a member opens the way. */
        if ( IS_NPC(ch) || dungeon_member_of( run, ch ) == NULL )
            return true;
        if ( !dungeon_make_bonus( run, f ) )
        {
            send_to_char( "The crawlway is choked with fallen stone.\n\r", ch );
            return true;
        }
        if ( up->room[up->passage]->exit[up->passage_dir] != NULL )
            up->room[up->passage]->exit[up->passage_dir]->u1.to_room =
                fl->room[fl->layout.entry];
    }
    else if ( fl->freed )
    {
        send_to_char( "The crawlway has fallen in.\n\r", ch );
        return true;
    }
    if ( ( m = dungeon_member_of( run, ch ) ) != NULL )
        dungeon_floor_arrive( run, m, ch, DUNGEON_BONUS_FLOOR );
    return false;
}

/* Whether a player stands on floor f's vault level: its floor stays. */
static bool dungeon_bonus_occupied( DUNGEON_RUN *run, int f )
{
    DUNGEON_FLOOR *fl = &run->floor[DUNGEON_BONUS_FLOOR];
    int k;

    if ( run->bonus_parent != f || !fl->made || fl->freed )
        return false;
    for ( k = 0; k < fl->layout.count; k++ )
    {
        CHAR_DATA *rch;

        for ( rch = fl->room[k]->people; rch != NULL; rch = rch->next_in_room )
            if ( !IS_NPC(rch) )
                return true;
    }
    return false;
}

/* A creature of floor f died: Bountiful and Cursed roll another drop for
   its killer; on an Echoing floor its cry draws up to echoing_draw of the
   floor's idle ordinary creatures from the rooms next door, to fight its
   killer. Only for a player's kill (staff's CLEAR walks the rooms). */
static void dungeon_floor_kill( DUNGEON_RUN *run, int f, CHAR_DATA *victim, CHAR_DATA *killer,
                                CHAR_DATA *receiver )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    const DUNGEON_TUNING *tu = &run->tune;
    ROOM_INDEX_DATA *room = victim->in_room;
    int pct = fl->modifier == DMOD_BOUNTIFUL ? tu->bountiful_drop
            : fl->modifier == DMOD_CURSED ? tu->cursed_drop : 0;
    int drawn = 0, d;

    if ( receiver == NULL || IS_NPC(receiver) || is_staff( receiver ) || room == NULL )
        return;
    if ( pct > 0 && number_percent() <= pct )
    {
        dungeon_loot_context( run->id, dungeon_floor_number( run, f ), run->name );
        dungeon_drop( receiver, receiver->level, fl->level, DLOOT_TRASH, victim, NULL );
        dungeon_loot_context( 0, 0, NULL );
    }
    if ( fl->modifier != DMOD_ECHOING || tu->echoing_draw <= 0 )
        return;
    for ( d = 0; d <= DIR_SOUTHWEST && drawn < tu->echoing_draw; d++ )
    {
        EXIT_DATA *pexit = room->exit[d];
        CHAR_DATA *mob, *next;

        if ( pexit == NULL || pexit->u1.to_room == NULL || pexit->u1.to_room == room
        ||   IS_SET(pexit->exit_info, EX_CLOSED) || IS_SET(pexit->exit_info, EX_SECRET) )
            continue;
        for ( mob = pexit->u1.to_room->people; mob != NULL && drawn < tu->echoing_draw; mob = next )
        {
            next = mob->next_in_room;
            if ( !IS_NPC(mob) || mob == victim || mob->dungeon_tag == 0
            ||   DTAG_ID( mob->dungeon_tag ) != run->id || DTAG_FLOOR( mob->dungeon_tag ) != f
            ||   DTAG_ROLE( mob->dungeon_tag ) != DROLE_TRASH || mob->fighting != NULL
            ||   mob->position < POS_STANDING )
                continue;
            act( "$n hears the death cry and rushes in!", mob, NULL, NULL, TO_ROOM );
            char_from_room( mob );
            char_to_room( mob, room );
            act( "$n rushes in, drawn by the death cry!", mob, NULL, NULL, TO_ROOM );
            if ( killer != NULL && killer->in_room == room && killer != victim )
                set_fighting( mob, killer );
            drawn++;
        }
    }
    if ( drawn > 0 )
    {
        char fields[96];

        snprintf( fields, sizeof(fields), "floor=%d room=%d drawn=%d", f + 1, room->vnum, drawn );
        dungeon_log_event( run->id, "echo", fields );
    }
}

/* DUNGEON STATUS: the modifier of the floor stood on; the vault level. */
static void dungeon_floor_status( DUNGEON_RUN *run, CHAR_DATA *ch )
{
    char buf[400];
    int f = -1;

    if ( dungeon_run_at( ch->in_room, &f, NULL ) != run )
        f = run->current;
    if ( f == DUNGEON_BONUS_FLOOR )
    {
        snprintf( buf, sizeof(buf), "You are in a hidden vault level off floor %d: %s from its "
                  "first room leads back.\n\r", run->bonus_parent + 1, dungeon_crawlway_back( run ) );
        send_to_char( buf, ch );
        return;
    }
    if ( f >= 0 && f < run->floors && run->floor[f].made && run->floor[f].modifier != DMOD_NONE )
    {
        snprintf( buf, sizeof(buf), "Floor %d is %s: %s\n\r", f + 1,
                  dmod_name( run->floor[f].modifier ), dmod_says( run->floor[f].modifier ) );
        send_to_char( buf, ch );
    }
    if ( f >= 0 && f < run->floors - 1 && run->floor[f].made && !run->floor[f].freed )
    {
        if ( run->floor[f].stairs_open )
            dungeon_stair_way( run, f, ch );
        else
            send_to_char( "This floor's (Guardian) still holds the stair down.\n\r", ch );
    }
}

/* The way to floor f's stair down from where ch stands: a walk of the
   floor's own exits, by no secret way not yet found. The distance in
   rooms, the first step in *first; -1 if ch is not on the floor or
   no way is known. */
static int dungeon_stair_steps( DUNGEON_RUN *run, int f, const CHAR_DATA *ch, int *first )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    int dist[DLAYOUT_MAX_ROOMS], step[DLAYOUT_MAX_ROOMS], queue[DLAYOUT_MAX_ROOMS];
    int head = 0, tail = 0, start, i, d, g, j;

    if ( dungeon_run_at( ch->in_room, &g, &start ) != run || g != f )
        return -1;
    for ( i = 0; i < fl->layout.count; i++ )
        dist[i] = -1;
    dist[start] = 0;
    step[start] = -1;
    queue[tail++] = start;
    while ( head < tail )
    {
        i = queue[head++];
        if ( i == fl->layout.stairs )
        {
            *first = step[i];
            return dist[i];
        }
        for ( d = 0; d < 4; d++ )
        {
            const EXIT_DATA *ex = fl->room[i]->exit[d];

            if ( ex == NULL || ex->u1.to_room == NULL || IS_SET(ex->exit_info, EX_SECRET)
            ||   dungeon_run_at( ex->u1.to_room, &g, &j ) != run || g != f || dist[j] >= 0 )
                continue;
            dist[j] = dist[i] + 1;
            step[j] = i == start ? d : step[i];
            queue[tail++] = j;
        }
    }
    return -1;
}

/* Where the open stair down is, told to ch (owner, Dec 3, 2026). */
static void dungeon_stair_way( DUNGEON_RUN *run, int f, CHAR_DATA *ch )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    char buf[400];
    int first = -1, n;

    if ( IS_NPC(ch) || f < 0 || f >= run->floors - 1 || !fl->made || fl->freed || !fl->stairs_open )
        return;
    n = dungeon_stair_steps( run, f, ch, &first );
    if ( n == 0 )
        snprintf( buf, sizeof(buf), "{0CThe stair down is right here: go DOWN.{00\n\r" );
    else if ( n > 0 && first >= 0 )
        snprintf( buf, sizeof(buf), "{0CThe stair down is in %s, %d room%s away: head %s from "
                  "here, then go DOWN.{00\n\r", fl->room[fl->layout.stairs]->name, n,
                  n == 1 ? "" : "s", dir_name[first] );
    else
        snprintf( buf, sizeof(buf), "{0CThe stair down is in %s: go DOWN there.{00\n\r",
                  fl->room[fl->layout.stairs]->name );
    send_to_char( buf, ch );
}

/* DUNGEON STAT: a floor's shape, modifier, secret rooms and side passage;
   or the vault level. */
static void dungeon_stat_floor( CHAR_DATA *ch, DUNGEON_RUN *run, int f )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    char buf[400];
    int i;

    if ( f == DUNGEON_BONUS_FLOOR )
    {
        if ( run->bonus_parent < 0 )
            return;
        if ( !fl->made )
            snprintf( buf, sizeof(buf), "  Vault level below floor %d: not made yet.\n\r",
                      run->bonus_parent + 1 );
        else
            snprintf( buf, sizeof(buf), "  Vault level below floor %d: level %d, %d rooms (entry %d, "
                      "hoard %d), shape %s, layout %08x, trash %d/%d%s\n\r", run->bonus_parent + 1,
                      fl->level, fl->layout.count, fl->freed ? 0 : fl->room[fl->layout.entry]->vnum,
                      fl->freed ? 0 : fl->room[fl->layout.stairs]->vnum,
                      dshape_key( fl->layout.shape ), dlayout_hash( &fl->layout ), fl->trash_dead,
                      fl->trash_total, fl->freed ? ", freed" : "" );
        send_to_char( buf, ch );
        return;
    }
    snprintf( buf, sizeof(buf), "    Shape %s (%s); modifier %s; %d secret room%s%s\n\r",
              dshape_key( fl->layout.shape ), dshape_name( fl->layout.shape ),
              dmod_name( fl->modifier ), fl->layout.secrets, fl->layout.secrets == 1 ? "" : "s",
              fl->passage >= 0 && !fl->freed ? "; a side passage to the vault level" : "" );
    send_to_char( buf, ch );
    for ( i = 0; i < fl->layout.count && !fl->freed; i++ )
    {
        int dir, host = dlayout_secret_host( &fl->layout, i, &dir );
        const EXIT_DATA *way;

        if ( host < 0 )
            continue;
        way = fl->room[host]->exit[dir];
        snprintf( buf, sizeof(buf), "    Secret %d (%s), %s of room %d%s\n\r", fl->room[i]->vnum,
                  fl->layout.room[i].feature == DFEAT_CACHE ? "cache" : "shrine", dir_name[dir],
                  fl->room[host]->vnum,
                  way != NULL && IS_SET(way->exit_info, EX_SECRET) ? ", hidden" : ", found" );
        send_to_char( buf, ch );
    }
    if ( fl->passage >= 0 && !fl->freed )
    {
        snprintf( buf, sizeof(buf), "    Side passage in room %d, %s\n\r", fl->room[fl->passage]->vnum,
                  fl->passage_dir >= 0 ? dir_name[fl->passage_dir] : "?" );
        send_to_char( buf, ch );
    }
}

bool dungeon_search( CHAR_DATA *ch, const char *arg )
{
    DUNGEON_RUN *run;
    DUNGEON_FLOOR *fl;
    int f, idx, i, chance, found = -1, dir = -1;
    char buf[200], fields[160];

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ( run = dungeon_run_at( ch->in_room, &f, &idx ) ) == NULL )
        return false;
    if ( arg != NULL && arg[0] != '\0' && str_cmp( arg, "room" ) && str_cmp( arg, "walls" )
    &&   str_cmp( arg, "wall" ) && str_cmp( arg, "here" ) )
        return false;
    fl = &run->floor[f];
    for ( i = 0; i < fl->layout.count; i++ )
    {
        int d, host = dlayout_secret_host( &fl->layout, i, &d );

        if ( host == idx && fl->room[host]->exit[d] != NULL
        &&   IS_SET(fl->room[host]->exit[d]->exit_info, EX_SECRET) )
        {
            found = i;
            dir = d;
            break;
        }
    }
    WAIT_STATE( ch, PULSE_VIOLENCE );
    act( "$n runs $s hands carefully along the walls.", ch, NULL, NULL, TO_ROOM );
    /* Detect hidden always finds it; else the search skill helps. */
    chance = IS_AFFECTED(ch, AFF_DETECT_HIDDEN) || is_staff( ch ) ? 100
           : URANGE( 5, 40 + ch->pcdata->learned[gsn_search] / 2, 95 );
    if ( found < 0 || number_percent() > chance )
    {
        send_to_char( "You search the walls carefully, but find nothing hidden here.\n\r", ch );
        return true;
    }
    fl->room[idx]->exit[dir]->exit_info = 0;
    if ( fl->room[found]->exit[rev_dir[dir]] != NULL )
        fl->room[found]->exit[rev_dir[dir]]->exit_info = 0;
    snprintf( buf, sizeof(buf), "You find a hidden way %s!\n\r", dir_name[dir] );
    send_to_char( buf, ch );
    act( "$n finds a hidden way $T!", ch, NULL, dir_name[dir], TO_ROOM );
    snprintf( fields, sizeof(fields), "floor=%d room=%d kind=%s finder=%d", f + 1,
              fl->room[found]->vnum,
              fl->layout.room[found].feature == DFEAT_CACHE ? "cache" : "shrine",
              is_staff( ch ) ? 0 : ch->pcdata->serial );
    dungeon_log_event( run->id, "secret", fields );
    return true;
}

/* DUNGEON MODIFIER [name|none|random]: every floor of the next run started
   takes that modifier (one run, as SEED and THEME), or rolls its own. */
static void dungeon_modifier_staff( CHAR_DATA *ch, char *argument )
{
    const DUNGEON_TUNING *tu = &tune_now;
    char word[MAX_INPUT_LENGTH], buf[MAX_STRING_LENGTH];
    int k;

    one_argument( argument, word );
    if ( word[0] == '\0' )
    {
        snprintf( buf, sizeof(buf), "A floor rolls a modifier %d%% of the time (Hard %d%%), then by "
                  "weight; the next run's: %s.\n\r", tu->mod_pct_normal, tu->mod_pct_hard,
                  dungeon_pending_modifier < 0 ? "rolled" : dmod_name( dungeon_pending_modifier ) );
        send_to_char( buf, ch );
        for ( k = DMOD_NONE + 1; k < DMOD_N; k++ )
        {
            snprintf( buf, sizeof(buf), "  %-10s weight %-4d %s\n\r", dmod_key( k ), tu->mod_weight[k],
                      dmod_says( k ) );
            send_to_char( buf, ch );
        }
        return;
    }
    if ( !str_cmp( word, "random" ) )
    {
        dungeon_pending_modifier = -1;
        send_to_char( "The next run's floors roll their own modifiers.\n\r", ch );
        return;
    }
    if ( ( k = dmod_find( word ) ) < 0 )
    {
        send_to_char( "No such modifier.  DUNGEON MODIFIER lists them; NONE or RANDOM.\n\r", ch );
        return;
    }
    dungeon_pending_modifier = k;
    snprintf( buf, sizeof(buf), "Every floor of the next run started is %s.\n\r",
              k == DMOD_NONE ? "without a modifier" : dmod_name( k ) );
    send_to_char( buf, ch );
}

/* The Oracle's line: the modifier of the floor the asker stands on (or
   the party's), and whether they are in the vault level. */
static void dungeon_oracle_floor( DUNGEON_RUN *run, CHAR_DATA *ch, char *out, size_t size )
{
    int f = -1;

    if ( dungeon_run_at( ch->in_room, &f, NULL ) != run )
        f = run->current;
    if ( f == DUNGEON_BONUS_FLOOR )
        toc_strlcat( out, "|vault_level:1", size );
    else if ( f >= 0 && f < run->floors && run->floor[f].modifier != DMOD_NONE )
    {
        toc_strlcat( out, "|modifier:", size );
        toc_strlcat( out, dmod_name( run->floor[f].modifier ), size );
    }
}

/* ================================ renown hook: Dungeon Marks, bounties */
/* dungeon_renown.c pays Marks and keeps the bounties; it learns of a run
   only through the marked one-line calls above (floor clear, completion,
   each kill, STATUS, the MARKS/BOUNTY words, the tuning check) and this. */

/* Whether a theme of that key is loaded (a weekly bounty names one). */
bool dungeon_renown_theme_loaded( const char *key )
{
    return key != NULL && dungeon_theme_find( key ) >= 0;
}

/* ============== nightmare tiers: the themes' keys, for the leaderboards */

const char *dungeon_theme_key_at( int i )
{
    return i >= 0 && i < dungeon_ntheme ? dungeon_themes[i].key : NULL;
}

/* ================================ dungeon events: what dungeon_events.c reads */
/* dungeon_events.c (champion packs, rare elites, patrols, ambushes, chests,
   the runner, shrines' blessings, corridor traps, the merchant, lore and
   the challenge room) reads a run only through these. Elsewhere here, one
   marked line each: the floor made and freed, a death, the boss round
   (its affix code is dungeon_affixes_act, shared), the shrine, STATUS,
   DUNGEON CLEAR, the commands and the tuning checks. */

static void dungeon_event_fill( DUNGEON_RUN *run, int f, DEVENT_FLOOR *out )
{
    DUNGEON_FLOOR *fl = &run->floor[f];
    int i;

    memset( out, 0, sizeof(*out) );
    out->run_id = run->id;
    out->slot = run->slot;
    out->floor = f;
    out->floors = run->floors;
    out->level = fl->level;
    out->foe = fl->level + ( run->hard ? run->tune.hard_levels : 0 )
             + dungeon_tier_levels( run->id );          /* nightmare tiers */
    out->hard = run->hard;
    out->test = run->test;
    out->seed = run->seed;
    toc_strlcpy( out->theme, dungeon_run_theme( run )->key, sizeof(out->theme) );
    toc_strlcpy( out->name, run->name, sizeof(out->name) );
    out->count = fl->layout.count;
    out->entry = fl->layout.entry;
    out->stairs = fl->layout.stairs;
    out->guard = fl->layout.guard;
    for ( i = 0; i < fl->layout.count && i < DLAYOUT_MAX_ROOMS; i++ )
    {
        out->feature[i] = fl->layout.room[i].feature;
        out->room[i] = fl->room[i];
    }
}

bool dungeon_event_floor( int run_id, int f, DEVENT_FLOOR *out )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;

    if ( run == NULL || f < 0 || f >= run->floors || !run->floor[f].made
    ||   run->floor[f].freed )
        return false;
    dungeon_event_fill( run, f, out );
    return true;
}

bool dungeon_event_floor_at( const ROOM_INDEX_DATA *room, DEVENT_FLOOR *out, int *idx )
{
    int f, i;
    DUNGEON_RUN *run = dungeon_run_at( room, &f, &i );

    if ( run == NULL || f < 0 || f >= run->floors || !run->floor[f].made
    ||   run->floor[f].freed )
        return false;
    dungeon_event_fill( run, f, out );
    if ( idx != NULL )
        *idx = i;
    return true;
}

MOB_INDEX_DATA *dungeon_event_look( int run_id, DRNG *r, int level )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;

    return run != NULL ? dungeon_pool_pick( dungeon_run_theme( run ), r, level ) : NULL;
}

CHAR_DATA *dungeon_event_mob( int run_id, int f, int role, int level, MOB_INDEX_DATA *look,
                              ROOM_INDEX_DATA *room )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;
    CHAR_DATA *mob;

    if ( run == NULL || room == NULL || f < 0 || f >= run->floors || !run->floor[f].made
    ||   run->floor[f].freed )
        return NULL;
    mob = dungeon_mob_new( run, f, role, level, look, room, dungeon_party_size( run ),
                           dungeon_party_gear( run ) );
    if ( mob != NULL && role == DROLE_TRASH )
        run->floor[f].trash_total++;
    return mob;
}

int dungeon_event_tag( int run_id, int f, int role )
{
    return DTAG( run_id, f, role );
}

void dungeon_event_uncount( int run_id, int f, int n )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;
    DUNGEON_FLOOR *fl;

    if ( run == NULL || f < 0 || f >= run->floors || n <= 0 )
        return;
    fl = &run->floor[f];
    fl->trash_total = UMAX( fl->trash_dead, fl->trash_total - n );
    if ( fl->made && !fl->freed && fl->mini_dead && fl->trash_dead * 100 >= 75 * fl->trash_total )
        dungeon_floor_clear( run, f );
}

bool dungeon_event_member( int run_id, const CHAR_DATA *ch )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;
    DUNGEON_MEMBER *m;

    return run != NULL && ch != NULL && !IS_NPC(ch)
        && ( m = dungeon_member_of( run, ch ) ) != NULL && m->active;
}

int dungeon_event_members( int run_id, CHAR_DATA **out, int max )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;
    int i, n = 0;

    if ( run == NULL )
        return 0;
    for ( i = 0; i < run->nmembers && n < max; i++ )
    {
        CHAR_DATA *ch;

        if ( run->member[i].active && ( ch = dungeon_member_char( &run->member[i] ) ) != NULL
        &&   dungeon_in_run( run, ch ) )
            out[n++] = ch;
    }
    return n;
}

void dungeon_event_affixes( CHAR_DATA *ch, const int *affix, int n, int round, double strength )
{
    DUNGEON_RUN *run;
    CHAR_DATA *victim;

    if ( ch == NULL || !IS_NPC(ch) || ch->dungeon_tag == 0 || n <= 0
    ||   ( run = dungeon_run_by_id( DTAG_ID( ch->dungeon_tag ) ) ) == NULL
    ||   ( victim = ch->fighting ) == NULL || ch->in_room == NULL
    ||   victim->in_room != ch->in_room || ch->position <= POS_STUNNED )
        return;
    dungeon_affixes_act( run, ch, affix, n, round, strength );
}

void dungeon_event_party( int run_id, const char *text )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;

    if ( run != NULL )
        dungeon_to_party( run, text );
}

/* ========= item sets and theme mastery hooks (dungeon_sets.c, _mastery.c) */

/* A run's theme key, for its loot and mastery; NULL for no such run. */
const char *dungeon_run_theme_key( int run_id )
{
    DUNGEON_RUN *run = run_id > 0 ? dungeon_run_by_id( run_id ) : NULL;

    return run != NULL ? dungeon_run_theme( run )->key : NULL;
}

/* The theme of a dungeon creature's run; NULL for anything else. */
const char *dungeon_mob_theme_key( const CHAR_DATA *mob )
{
    if ( mob == NULL || !IS_NPC(mob) || mob->dungeon_tag == 0 )
        return NULL;
    return dungeon_run_theme_key( DTAG_ID( mob->dungeon_tag ) );
}

int dungeon_theme_count( void )
{
    return dungeon_ntheme;
}

/*
 * GMCP Dungeon.Status (Dec 7, 2026; a player typed DUNGEON after nearly
 * every kill to see what was left): what DUNGEON's first line says, as
 * numbers, sent only when it changes and only to a client whose
 * Core.Supports names "Dungeon".
 *
 *   in a run:  {"run","floor","floors","level","cleared","total","left",
 *               "stairs","complete","inside"}  ("left" in minutes)
 *   out of one: {"run":0,"cooldown"}  (minutes until DUNGEON START)
 */
void dungeon_gmcp_status( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    DUNGEON_RUN *run;
    char json[sizeof(d->gmcp_last_dungeon)];

    if ( d == NULL || !d->gmcp_enabled || !d->gmcp_dungeon || d->connected != CON_PLAYING
    ||   ( ch = d->original ? d->original : d->character ) == NULL || IS_NPC(ch)
    ||   ch->pcdata == NULL )
        return;
    if ( ( run = dungeon_run_of( ch, NULL ) ) != NULL )
    {
        DUNGEON_FLOOR *fl = &run->floor[run->current];
        long left = (long) ( run->limit_at - current_time );

        snprintf( json, sizeof(json), "{\"run\":%d,\"floor\":%d,\"floors\":%d,\"level\":%d,"
                  "\"cleared\":%d,\"total\":%d,\"left\":%ld,\"stairs\":%s,\"complete\":%s,"
                  "\"inside\":%s}", run->id, run->current + 1, run->floors, fl->level,
                  fl->trash_dead + ( fl->mini_dead ? 1 : 0 ), fl->trash_total + 1,
                  left > 0 ? ( left + 59 ) / 60 : 0L, fl->stairs_open ? "true" : "false",
                  run->complete ? "true" : "false", dungeon_in_run( run, ch ) ? "true" : "false" );
    }
    else
    {
        int cool = dungeon_cooldown_left( ch );

        snprintf( json, sizeof(json), "{\"run\":0,\"cooldown\":%d}", ( cool + 59 ) / 60 );
    }
    if ( strcmp( json, d->gmcp_last_dungeon ) == 0 )
        return;
    telnet_send_gmcp( d, "Dungeon.Status", json );
    toc_strlcpy( d->gmcp_last_dungeon, json, sizeof(d->gmcp_last_dungeon) );
}
