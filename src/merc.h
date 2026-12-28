#pragma once

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 600
#endif

#if !defined(unix) && (defined(__unix__) || defined(__unix) || defined(__linux__))
#define unix 1
#endif

/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/

/* Simplified for modern ANSI C */
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "netaddr.h"
#include "proxy_proto.h"
#include "memtrack.h"
#include "password.h"
#if !defined(NOCRYPT) && !defined(__APPLE__)
#include <crypt.h>
#endif
#include <sys/time.h>
#include <sys/types.h>
#include <stddef.h>

#include "dstring.h"
#include "list.h"

/* Legacy macro removal */
#define UNUSED_PARAM(x) ((void)(x))

/* Compatibility helpers for legacy macros and prototypes. */
#ifndef TRUE
#define TRUE  true
#endif

#ifndef FALSE
#define FALSE false
#endif

#ifndef args
#define args(list) list
#endif

/* Short scalar types. */
typedef int16_t     sh_int;

/* Structure types. */
typedef struct  affect_data             AFFECT_DATA;

/*
 * A long-lived pointer's companion (Memory Safeguards in AGENTS.md): the
 * pointer as it was set and the memtrack serial of what it named then.
 * SET_CHAR_REF and its kin write both; memguard.c compares the serial with
 * the address's serial now, without reading the target, and so tells a
 * pointer to an address freed and reused by the same kind -- which reads
 * live by address -- from a fresh one. `ptr' differing from the field means
 * the field was written without the macro: the check is by address only.
 */
typedef struct  mem_ref
{
    const void *    ptr;
    uint64_t        serial;
} MEM_REF;
typedef struct  area_data               AREA_DATA;
typedef struct  ban_data                BAN_DATA;
typedef struct  char_data               CHAR_DATA;
typedef struct  hate_data               HATE_DATA;
typedef struct  hunter_data             HUNTER_DATA;
typedef struct  descriptor_data         DESCRIPTOR_DATA;
typedef struct  exit_data               EXIT_DATA;
typedef struct  extra_descr_data        EXTRA_DESCR_DATA;
typedef struct  help_data               HELP_DATA;
typedef struct  kill_data               KILL_DATA;
typedef struct  mob_index_data          MOB_INDEX_DATA;
typedef struct  mob_action_data         MOB_ACTION_DATA;
typedef struct  obj_action_data         OBJ_ACTION_DATA;
typedef struct  note_data               NOTE_DATA;
typedef struct  board_data              BOARD_DATA;
typedef struct  obj_data                OBJ_DATA;
typedef struct  obj_index_data          OBJ_INDEX_DATA;
typedef struct  pc_data                 PC_DATA;
typedef struct  dummy_source_data       DUMMY_SOURCE_DATA;
typedef struct  alias_data              ALIAS_DATA;
typedef struct  gen_data                GEN_DATA;
typedef struct  reset_data              RESET_DATA;
typedef struct  room_index_data         ROOM_INDEX_DATA;
typedef struct  teleport_room_data      TELEPORT_ROOM_DATA;
typedef struct  shop_data               SHOP_DATA;
typedef struct  time_info_data          TIME_INFO_DATA;
typedef struct  weather_data            WEATHER_DATA;
typedef struct  room_aff_data           ROOM_AFF_DATA;
typedef struct  were_form               WERE_FORM;
typedef struct  pkill_list_data         PKILL_LIST_DATA;
typedef struct  wiz_data                WIZ_DATA;
typedef struct  offense_data            OFFENSE_DATA;
typedef struct  diary_day               DIARY_DAY;
typedef struct  encounter_state         ENCOUNTER_STATE;

/* Function types. */
typedef void DO_FUN     ( CHAR_DATA *ch, char *argument );
typedef bool SPEC_FUN   ( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg );
typedef void SPELL_FUN  ( int sn, int level, CHAR_DATA *ch, void *vo );

#define DECLARE_DO_FUN( fun )      void fun( CHAR_DATA *ch, char *argument )
#define DECLARE_SPEC_FUN( fun )    SPEC_FUN fun
#define DECLARE_SPELL_FUN( fun )   void fun( int sn, int level, CHAR_DATA *ch, void *vo )

typedef enum
{
    ACHIEVEMENT_EVENT_BREW = 1,
    ACHIEVEMENT_EVENT_CONCOCT,
    ACHIEVEMENT_EVENT_SCRIBE,
    ACHIEVEMENT_EVENT_FARSLAY_SCROLL,
    ACHIEVEMENT_EVENT_DEATH_TRAP,
    ACHIEVEMENT_EVENT_PUZZLE_TRAP,
    ACHIEVEMENT_EVENT_DEATH_ITEM,
    ACHIEVEMENT_EVENT_FARSLAYED,
    ACHIEVEMENT_EVENT_FARSLAY_BACKFIRE,
    ACHIEVEMENT_EVENT_FARSLAY_KILL,
    ACHIEVEMENT_EVENT_DEATH_RAY,
    ACHIEVEMENT_EVENT_QUEST_RUSH,
    ACHIEVEMENT_EVENT_QUEST_EMERGENCY,
    ACHIEVEMENT_EVENT_QUEST_LAST_MINUTE,
    ACHIEVEMENT_EVENT_QUEST_GAMBLE_WIN,
    ACHIEVEMENT_EVENT_BANK_DEPOSIT,
    ACHIEVEMENT_EVENT_BANK_INTEREST,
    ACHIEVEMENT_EVENT_BANK_WEEK_INTEREST,
    ACHIEVEMENT_EVENT_BANK_EMPTIED,
    ACHIEVEMENT_EVENT_SLOTS_JACKPOT,
    ACHIEVEMENT_EVENT_ROULETTE_STRAIGHT,
    ACHIEVEMENT_EVENT_POKER_ROYAL_FLUSH,
    ACHIEVEMENT_EVENT_DPS_CHAMPION,
    ACHIEVEMENT_EVENT_DAILY_QUEST,
    ACHIEVEMENT_EVENT_DAILY_SET,
    ACHIEVEMENT_EVENT_DAILY_STREAK_WEEK,
    ACHIEVEMENT_EVENT_DAILY_STREAK_MONTH,
    ACHIEVEMENT_EVENT_DAILY_STREAK_HUNDRED,
    ACHIEVEMENT_EVENT_DAILY_TRAIN,
    ACHIEVEMENT_EVENT_WELL_RESTED,
    /* 2026-10-25 expansion. Appended: the table stores these numbers. */
    ACHIEVEMENT_EVENT_GOBLIN_PORTAL_DENIED,
    ACHIEVEMENT_EVENT_GOBLIN_LONG_CHASE,
    ACHIEVEMENT_EVENT_DRAGON_PASSENGER,
    ACHIEVEMENT_EVENT_DRAGON_DISCRETION,
    ACHIEVEMENT_EVENT_VESH_SOLD_OUT,
    ACHIEVEMENT_EVENT_RAISE_SKELETON,
    ACHIEVEMENT_EVENT_RAISE_WRAITH,
    ACHIEVEMENT_EVENT_RAISE_VAMPIRE,
    ACHIEVEMENT_EVENT_WEDDING_CAKE,
    ACHIEVEMENT_EVENT_STASH_DEPOSIT,
    ACHIEVEMENT_EVENT_STASH_WITHDRAW,
    ACHIEVEMENT_EVENT_STASH_EXPAND,
    ACHIEVEMENT_EVENT_WINGS_OF_MERCY,
    ACHIEVEMENT_EVENT_DISASTER_FIRST,       /* + disaster type, see below */
    ACHIEVEMENT_EVENT_DISASTER_LAST = ACHIEVEMENT_EVENT_DISASTER_FIRST + 15,
    ACHIEVEMENT_EVENT_HYRULE_BOMB_WALL,
    ACHIEVEMENT_EVENT_HYRULE_BURN_BUSH,
    ACHIEVEMENT_EVENT_HYRULE_PUSH_BLOCK,
    ACHIEVEMENT_EVENT_HYRULE_MOVE_ARMOS,
    ACHIEVEMENT_EVENT_HYRULE_DRAIN_LAKE,
    ACHIEVEMENT_EVENT_HYRULE_FEED_GORIYA,
    ACHIEVEMENT_EVENT_HYRULE_WHITE_SWORD,
    ACHIEVEMENT_EVENT_HYRULE_MAGICAL_SWORD,
    ACHIEVEMENT_EVENT_HYRULE_HINT,
    ACHIEVEMENT_EVENT_HYRULE_POLS_ARROW,
    ACHIEVEMENT_EVENT_HYRULE_BOOMERANG_STUN,
    ACHIEVEMENT_EVENT_HYRULE_DIGDOGGER_RECORDER,
    ACHIEVEMENT_EVENT_HYRULE_DODONGO_BOMB,
    ACHIEVEMENT_EVENT_HYRULE_ROD_FIRE,
    ACHIEVEMENT_EVENT_HYRULE_BAIT_CALM,
    ACHIEVEMENT_EVENT_HYRULE_TENTH_BOMB,
    ACHIEVEMENT_EVENT_HYRULE_CHEST_FIRST,    /* + dungeon 0..8 */
    ACHIEVEMENT_EVENT_HYRULE_CHEST_LAST = ACHIEVEMENT_EVENT_HYRULE_CHEST_FIRST + 8,
    ACHIEVEMENT_EVENT_HYRULE_BAND_FIRST,     /* + dungeon 0..8 */
    ACHIEVEMENT_EVENT_HYRULE_BAND_LAST = ACHIEVEMENT_EVENT_HYRULE_BAND_FIRST + 8,
    ACHIEVEMENT_EVENT_PSI_ALL_DISCIPLINES,
    /* Close calls and comedy (owner, 2026-11-01). */
    ACHIEVEMENT_EVENT_FLEE_ONE_HP,
    ACHIEVEMENT_EVENT_FLEE_LOW_HP,
    ACHIEVEMENT_EVENT_RECALL_LOW_HP,
    ACHIEVEMENT_EVENT_KILL_LOW_HP,
    ACHIEVEMENT_EVENT_DIVINE_SAVE,
    ACHIEVEMENT_EVENT_SLEEPWALK,
    ACHIEVEMENT_EVENT_ALREADY_HOME,
    ACHIEVEMENT_EVENT_FLEE_NOTHING,
    ACHIEVEMENT_EVENT_HOLIDAY_ROSE,
    ACHIEVEMENT_EVENT_HOLIDAY_FIREWORK,
    ACHIEVEMENT_EVENT_HOLIDAY_GOLD,
    /* Exploration maps (maps.c; owner, 2026-11-12). */
    ACHIEVEMENT_EVENT_CARTOGRAPHER,
    /* More of them (owner, 2026-11-13). */
    ACHIEVEMENT_EVENT_MAP_FROM_FOE,     /* learned a map found on a fallen foe */
    ACHIEVEMENT_EVENT_MAP_TOO_LATE,     /* read the map of an area already walked */
    /* The tutorial (owner, 2026-11-13). */
    ACHIEVEMENT_EVENT_ORACLE_ASKED,     /* asked the Oracle a question */
    ACHIEVEMENT_EVENT_TUTORIAL_DONE,    /* saw every hint the tutorial had */
    /* The dungeons (dungeon.c, 2026-12-02): at a boss's fall. */
    ACHIEVEMENT_EVENT_DUNGEON_THEME_CRYPT,
    ACHIEVEMENT_EVENT_DUNGEON_DEATHLESS,
    ACHIEVEMENT_EVENT_DUNGEON_SOLO,
    ACHIEVEMENT_EVENT_DUNGEON_PARTY_FOUR,
    ACHIEVEMENT_EVENT_DUNGEON_FAST,
    ACHIEVEMENT_EVENT_DUNGEON_LAST_LIGHT,
    ACHIEVEMENT_EVENT_DUNGEON_GREW,
    ACHIEVEMENT_EVENT_DUNGEON_FULL_CLEAR,
    ACHIEVEMENT_EVENT_DUNGEON_NO_SHRINE,
    /* Dungeon loot, gems and the jeweler (dungeon_loot.c, jeweler.c;
       phase 2b, 2026-12-02). */
    ACHIEVEMENT_EVENT_DUNGEON_LOOT_MAGIC,
    ACHIEVEMENT_EVENT_DUNGEON_LOOT_RARE,
    ACHIEVEMENT_EVENT_DUNGEON_LOOT_EPIC,
    ACHIEVEMENT_EVENT_DUNGEON_LOOT_LEGENDARY,
    ACHIEVEMENT_EVENT_DUNGEON_MATCHED_SET,
    ACHIEVEMENT_EVENT_DUNGEON_EARLY_FORTUNE,
    ACHIEVEMENT_EVENT_DUNGEON_GEM_FIRST,
    ACHIEVEMENT_EVENT_DUNGEON_GEM_PERFECT,
    ACHIEVEMENT_EVENT_DUNGEON_GEM_DEVOTAN,
    ACHIEVEMENT_EVENT_DUNGEON_FULL_SOCKETS,
    /* Dungeons phase 2a (dungeon.c): the four more themes, Hard mode. */
    ACHIEVEMENT_EVENT_DUNGEON_THEME_CAVE,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_FROST,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_EMBER,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_DROWNED,
    ACHIEVEMENT_EVENT_DUNGEON_SOLO_HARD,
    ACHIEVEMENT_EVENT_DUNGEON_FAST_HARD,
    /* Dungeons, five more themes (dungeon.c). */
    ACHIEVEMENT_EVENT_DUNGEON_THEME_FUNGAL,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_FORGE,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_JUNGLE,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_BANDIT,
    ACHIEVEMENT_EVENT_DUNGEON_THEME_VOID,
    /* Dungeons: Nightmare tiers and leaderboards (dungeon_tiers.c). */
    ACHIEVEMENT_EVENT_DUNGEON_NIGHTMARE_ONE,
    ACHIEVEMENT_EVENT_DUNGEON_NIGHTMARE_FIVE,
    ACHIEVEMENT_EVENT_DUNGEON_NIGHTMARE_TEN,
    ACHIEVEMENT_EVENT_DUNGEON_TOP_OF_BOARD,
    /* Dungeon events (dungeon_events.c): a champion pack's last, a rare
       elite, a mimic and the treasure runner slain. */
    ACHIEVEMENT_EVENT_DUNGEON_CHAMPIONS,
    ACHIEVEMENT_EVENT_DUNGEON_ELITE,
    ACHIEVEMENT_EVENT_DUNGEON_MIMIC,
    ACHIEVEMENT_EVENT_DUNGEON_RUNNER,
    /* Dungeons: item sets and theme mastery (dungeon_sets.c,
       dungeon_mastery.c). */
    ACHIEVEMENT_EVENT_DUNGEON_SET_COMPLETE,
    ACHIEVEMENT_EVENT_DUNGEON_MASTERY_MAX
} achievement_event_type;

/* Counted achievements (achievements.c). Saved by name as
   "AchCount <name> <value>", so order here is free to change. */
typedef enum
{
    ACH_CTR_GOBLIN_KILLS = 0,
    ACH_CTR_DRAGON_KILLS,
    ACH_CTR_VESH_VISITS,
    ACH_CTR_RESCUES,
    ACH_CTR_DISARMS,
    ACH_CTR_HEALS,
    ACH_CTR_CURES,
    ACH_CTR_NARROW_WINS,
    ACH_CTR_SERVANT_KILLS,
    ACH_CTR_BREWS,
    ACH_CTR_CONCOCTIONS,
    ACH_CTR_SCROLLS,
    ACH_CTR_TRAINING_FOODS,
    ACH_CTR_RUSH_QUESTS,
    ACH_CTR_EMERGENCY_QUESTS,
    ACH_CTR_DAILY_QUESTS,
    ACH_CTR_REPAIRS,
    /* The dungeons (dungeon.c, 2026-12-02). */
    ACH_CTR_DUNGEON_RUNS,
    ACH_CTR_DUNGEON_FLOORS,
    ACH_CTR_DUNGEON_BOSSES,
    /* Phase 2b (dungeon_loot.c, jeweler.c). */
    ACH_CTR_DUNGEON_EPICS,      /* epics bound to their finder */
    ACH_CTR_DUNGEON_LEGENDARIES,
    ACH_CTR_GEMS_COMBINED,      /* COMBINEs: three stones into one */
    ACH_CTR_DUNGEON_HARD,           /* dungeons phase 2a: Hard runs completed */
    /* Dungeon renown (dungeon_renown.c, 2026-12-02). */
    ACH_CTR_DUNGEON_BOUNTIES,       /* bounties completed */
    ACH_CTR_DUNGEON_REFORGES,       /* REFORGEs at Mirabel's bench */
    ACH_CTR_MARKS_SPENT,            /* Dungeon Marks spent */
    ACH_CTR_COUNT
} achievement_counter;

/* Distinct things seen (achievements.c). Saved by name as
   "AchSet <name> <id or a-b> ... ~". */
typedef enum
{
    ACH_SET_VESH_ITEMS = 0,     /* object prototype vnums bought from Vesh */
    ACH_SET_RECIPES,            /* method * 100000 + skill number */
    ACH_SET_QUEST_AREAS,        /* area identity of quest objectives */
    ACH_SET_AREAS,              /* area identity of public areas entered */
    ACH_SET_ROOMS,              /* public room vnums entered */
    ACH_SET_DAILY_KINDS,        /* daily objective kinds finished */
    ACH_SET_PSI_DISCIPLINES,    /* psionic disciplines used successfully */
    ACH_SET_MAP_AREAS,          /* map regions whose whole map is held (maps.c) */
    ACH_SET_EXPLORED_AREAS,     /* area identity of areas walked end to end */
    ACH_SET_CARTOGRAPHER_VISITS,/* the cartographer's visits found (arrival time) */
    ACH_SET_BESTIARY_SLAIN,     /* mobile vnums the bestiary counts, slain (bestiary.c) */
    ACH_SET_BESTIARY_SEEN,      /* ... and seen */
    ACH_SET_BESTIARY_HOLIDAY,   /* holiday id * 100000 + vnum, slain in that holiday */
    ACH_SET_BESTIARY_HOLIDAY_SEEN, /* ... and seen in it (a renamed kind's name) */
    ACH_SET_COUNT
} achievement_set;

/* String and memory management parameters. */
#define MAX_KEY_HASH             2048
#define MAX_STRING_LENGTH        4096
/* BUG, TYPO and IDEA each append to one of these. The order is fixed:
   a saved ReportsSeen line is three numbers in it. */
#define REPORT_BUGS     0
#define REPORT_TYPOS    1
#define REPORT_IDEAS    2
#define REPORT_KINDS    3

/* Largest telnet subnegotiation payload we will buffer (GMCP JSON is the
 * biggest realistic consumer). Anything longer is discarded rather than
 * truncated into a malformed message. */
#define MAX_TELNET_SUBNEG        2048

/* Blank lines tolerated at the name prompt before the connection is dropped.
 * Enough for a client probing the login prompt, or a player leaning on Enter,
 * without leaving a silent connection open to a scanner indefinitely. */
#define MAX_BLANK_LOGIN_LINES    10
/* About six lines at 80 columns: long enough for a real sentence, short
   enough that nobody can paste a screenful into a channel. Overrunning it
   trims the line and says so -- it never drops the connection. */
#define MAX_INPUT_LENGTH         512
#define PAGELEN                  22
#define MAX_PKILL_LIST           20

/* Game parameters. */
/*
 * The highest vnum a room, mobile or object may have (owner, 2026-11-11).
 * Vnums were sh_int and stopped at 32,767 -- and WORLD_SIZE, 30,000, was
 * the ceiling ANEW, DIG and the room saver used, below vnums the world
 * already held. Every vnum is an int now. A million is far past anything
 * an area uses, small enough that nothing which walks a vnum range (the
 * free-block finder's table, a full rescan) costs more than a few
 * milliseconds, and far enough from INT_MAX that vnum arithmetic -- a
 * range's top plus its size -- cannot overflow. The hash is vnum %
 * MAX_KEY_HASH, which is right for any vnum from 0 up. Files already held
 * vnums as plain decimal numbers; nothing on disk changed.
 */
#define MAX_VNUM               1000000
#define MAX_SOCIALS             512
#define MAX_SKILL               290
#define DMASTERY_MAX            16      /* themes a character's mastery holds (dungeon_mastery.c) */
/* Abilities waiting at once (pcdata->cooldown). Every ability with a
   cooldown fits, with room to spare: at 12, a 5-remort warrior holding 14
   had the newest forgiven (review, Dec 4, 2026; abilities_round.c checks). */
#define MAX_COOLDOWNS           32
#define LEGACY_LIVES            5     /* past lives a Legacy pick is kept from */
#define AFK_ESCAPE_FLEE   1     /* WIMPY AFK FLEE */
#define AFK_ESCAPE_RECALL 2     /* WIMPY AFK RECALL */
#define AFK_RECENT 6            /* commands remembered; repeats of these are not play */
#define AUTO_AFK_SECS 600        /* no new command this long: marked AFK */
#define TRAIL_LEN               10
#define MAX_GROUP               72
#define OBJ_UPDATE_EXTRACT_MAX  4096
#define MAX_IN_GROUP            20
#define MAX_CLASS               6
#define MAX_PC_RACE             6
#define MAX_ALIASES             20
#define PLAY_RECENT             6     /* commands kept for a BUG report (playlog.c) */
#define PLAY_BURST_SECS         10    /* the death row's burst: hit points taken in this window */
#define PLAY_DEATH_BLOW_SECS    60    /* a death row names only blows this recent (TOC_PLAY_DEATH_BLOW_SECS) */
#define PLAY_COIN_KINDS         7     /* a session's coin by source (playlog.c) */
#define PLAY_TALLY_KINDS        8     /* labels in a session's spend and exp tallies */
#define PLAY_TALLY_NAME         16    /* a tally label, the last slot "other" */
#define ALIAS_MAX_COMMANDS      10   /* commands one alias may hold */
#define ALIAS_MAX_QUEUED        20   /* alias lines waiting in one inbuf */
#define MAX_HUNTERS             50
/* How far a questing streak can lift the point reward, in percent.
   See quest_streak_bonus() for the curve that climbs to it. */
#define QUEST_STREAK_BONUS_MAX  50     /* +10% a quest in a row, five deep */

/* An emergency contract: rare, short, and worth a great deal.
   The multiplier is the whole reward, not an addition to the rush
   one -- five times the points, which is 400% more than the base.
   It is rolled ahead of the rush contract, so the rush chance is
   read against what is left rather than the whole. */
/* A quest's coin, in kills' worth at the questor's level (quest.c,
   complete_automatic_quest_body): a hunt, and a recovery. A rush doubles
   it and an emergency multiplies it by QUEST_EMERGENCY_MULTIPLIER. */
#define QUEST_COIN_HUNT_MIN      2
#define QUEST_COIN_HUNT_MAX      6
#define QUEST_COIN_RECOVER_MIN   3
#define QUEST_COIN_RECOVER_MAX   6
#define QUEST_EMERGENCY_CHANCE      5
#define QUEST_EMERGENCY_MINUTES     5
#define QUEST_EMERGENCY_MULTIPLIER  5

#define MAX_ACHIEVEMENTS        1024
#define MAX_LEVEL               70
/* Ranks above the top level (owner, 2026-10-22). Nobody's level passes
   MAX_LEVEL; these are trusts. TRUST 71 may be given, by the creator
   only, and outranks every implementor. A creator (is_creator: the
   founder, Killuminati, and whoever he grants it with CREATOR) is at 72:
   above everyone, WIZINVIS hidden from all, and WIZI 71 lets those
   trusted to 71 see them. */
#define LEVEL_TRUST_MAX         (MAX_LEVEL + 1)
#define LEVEL_CREATOR           (MAX_LEVEL + 2)
#define LEVEL_IMMORTAL          (MAX_LEVEL - 10)
/* The immortal full kit (owner, 2026-12-01): from the level of SET (L4)
   up, by the character's own level and never trust, every skill and
   spell is held at 100% whatever the class, guild or race
   (has_full_kit, handler.c). */
#define LEVEL_FULL_KIT          (MAX_LEVEL - 4)
/* The kit is reversible (review, 2026-12-01): grant_full_kit remembers
   what it raised (pcdata->kit_raised/kit_prior, saved as KitSk) and
   full_kit_revoke puts it back below 66. KitVer is this version once a
   file has been through full_kit_login (abilities.c), which takes a
   snapshot for a file kitted before there were snapshots. A file below
   66 without one that holds KIT_REPAIR_MIN or more skills at 100 that
   nothing of theirs gives was demoted with the kit: those are taken. */
#define KIT_SNAPSHOT_VERSION    1
#define KIT_REPAIR_MIN          10
#define LEVEL_KING              (MAX_LEVEL - 11)
#define LEVEL_HERO4             (MAX_LEVEL - 15)
#define LEVEL_HERO3             (MAX_LEVEL - 16)
#define LEVEL_HERO2             (MAX_LEVEL - 17)
#define LEVEL_HERO1             (MAX_LEVEL - 18)
#define LEVEL_HERO              (MAX_LEVEL - 19)
#define HERO_STEP_XP            5000

/* Where a thirsty player can drink: the Halls of Healing's fountain
   (room 4206) is south then east of the Temple, where RECALL lands. Said
   by DRINK with nothing to drink and by SLEEP refused for thirst. */
#define DRINK_WHERE "The Halls of Healing have a fountain: RECALL, then SOUTH and EAST."

#define PULSE_PER_SECOND        4
#define PULSE_AGGR              ( 1 * PULSE_PER_SECOND)
#define PULSE_ROOM              ( 1 * PULSE_PER_SECOND)
#define PULSE_HUNTING           ( 1 * PULSE_PER_SECOND)
#define PULSE_VIOLENCE          ( 3 * PULSE_PER_SECOND)
#define PULSE_MOBILE            ( 4 * PULSE_PER_SECOND)
#define PULSE_TICK              (60 * PULSE_PER_SECOND)

/*
 * How long a playing character may go unsaved.
 *
 * char_update runs once a minute and saves the players whose descriptor
 * number falls in this tick's slot, so the cycle length is how many
 * minutes pass between one character's saves. Stock ROM used 30, which
 * is half an hour of play a crash could take. The host this runs on
 * died once with no warning, so this was five minutes; since 2026-11-23
 * (owner: as near zero loss as can be had) it is one -- every playing
 * character saved every minute -- and each save reaches GitHub within
 * seconds (toc-state-sync.path). With one slot every player saves in the
 * same tick; a handful of small flushed files a minute, at this game's
 * size.
 */
#define AUTOSAVE_CYCLE_TICKS    1
#define PULSE_AREA              (60 * PULSE_PER_SECOND)
#define PULSE_DISASTER          (30 * PULSE_PER_SECOND)
#define PULSE_DEATHTRAP         ( 2 * PULSE_PER_SECOND)

/*
 * How long a character may sit idle before the void takes them,
 * counted in ticks of PULSE_TICK, which is a minute.
 *
 * This is the floor, for a level 1: it was 3, which is three minutes
 * to answer a door or read a message, and short enough that players
 * were losing sessions to it; then 15. IDLE_TICKS_PER_STEP minutes are
 * added per IDLE_LEVELS_PER_TICK levels on top, and the third remort
 * doubles the result. Owner, 2026-11-30: "let's double those across
 * the board" -- 30 and 2 were 15 and 1. idle_purge_ticks() is the only
 * place that works any of it out.
 */
#define LINKDEAD_PURGE_TICKS    30
#define IDLE_LEVELS_PER_TICK    5
#define IDLE_TICKS_PER_STEP     2

/*
 * Remort gifts, by the count a character has (a remort taken at level
 * L leaves them with L - 53):
 *
 *   1  (level 54)  no hunger or thirst
 *   2  (level 55)  psionics
 *   3  (level 56)  twice as long before the idle timer takes you,
 *                   twice the carrying room, a deeper psionic grant,
 *                   and a recall that never fails
 *   4  (level 57)  shadowmeld
 */
/* Psionics awaken in this level band and nowhere else. Each level
   inside it rolls once, so a character owed psionics has four
   chances in all and may still finish the band without them. */
#define PSI_AWAKEN_MIN          18
#define PSI_AWAKEN_MAX          21

/* A staff GRANTPSI waiting to land (pcdata->psionic_grant_pending, saved
   as PsiGrant). GRANTPSI <name> waits for the awakening check -- the
   first level gained inside the band -- and GRANTPSI <name> LEVEL for
   the next level gained, whatever it is (owner, 2026-10-27). */
#define PSI_GRANT_NONE          0
#define PSI_GRANT_BAND          1
#define PSI_GRANT_NEXT_LEVEL    2

#define REMORTS_FOR_LONG_IDLE   3
#define REMORTS_FOR_BIG_PACK    3
#define REMORTS_FOR_EXTRA_PSI   3
#define REMORTS_FOR_SURE_RECALL 3
/* What the fourth remort's shadowmeld is worth before any practice. */
#define SHADOWMELD_GRANTED_AT   50
#define REMORTS_FOR_SHADOWMELD  4
/* Remorts already taken when the class/guild history stops applying. */
#define REMORTS_FOR_FREE_CHOICE 4

/* The one area the automatic quest master will not send anybody into. */
#define QUEST_EXCLUDED_AREA     "hyrule.are"
/* The training dummy cannot die, so a quest to kill it could never
   be finished. */
#define QUEST_EXCLUDED_YARD     "dummy.are"

/*
 * HISTORY. Lines are kept in memory only and go when the game restarts:
 * this is a scrollback for a client that lost it, not a transcript.
 * Public channels share one ring each; tells are private and each
 * character keeps their own.
 */
#define CHANNEL_HISTORY_LINES   30
#define TELL_HISTORY_LINES      20
#define HISTORY_DEFAULT_LINES   20
#define HISTORY_MAX_LINES       100

/* The big update login alert (changes.c): room for its id. */
#define BIG_UPDATE_ID_SIZE      32

#define BATTLE_TICKS            2

#define IMPLEMENTOR             MAX_LEVEL
#define GOD                     (MAX_LEVEL - 1)
#define DEITY                   (MAX_LEVEL - 2)
#define DEMI                    (MAX_LEVEL - 3)
#define ARCHANGEL               (MAX_LEVEL - 4)
#define ANGEL                   (MAX_LEVEL - 5)
#define AVATAR                  (MAX_LEVEL - 6)
#define IMMORTAL                (MAX_LEVEL - 7)
#define MARTYR                  (MAX_LEVEL - 8)
#define SAINT                   (MAX_LEVEL - 9)
#define GUEST                   (MAX_LEVEL - 10)
#define HERO                    LEVEL_HERO

#define VNUM_RELIC_1            4
#define VNUM_RELIC_2            5
#define VNUM_RELIC_3            6
#define VNUM_RELIC_4            7

/* Site ban structure. */
struct  ban_data
{
    BAN_DATA * next;
    char * name;
};

/* What check_ban() is asked. Never saved: ban.txt holds names alone. */
#define BAN_NEWBIES     2
#define BAN_ALL         3

/* Pkill list data */
struct pkill_list_data
{
   PKILL_LIST_DATA *next;
   char            *name;
   long             pkills_given;
   long             pkills_received;
};

/* Time and weather stuff. */
#define SUN_DARK                    0
#define SUN_RISE                    1
#define SUN_LIGHT                   2
#define SUN_SET                     3

#define MOON_NEW                    0
#define MOON_WAXING                 1
#define MOON_FULL                   2
#define MOON_WANING                 3

#define MOON_UP                     0
#define MOON_DOWN                   1

#define SKY_CLOUDLESS               0
#define SKY_CLOUDY                  1
#define SKY_RAINING                 2
#define SKY_LIGHTNING               3

// Wizlist structure.
struct  wiz_data
{
    WIZ_DATA * next;
    bool        valid;
    sh_int      level;
    char * name;
};

struct offense_data
{
    OFFENSE_DATA   *next;
    int            offense_id;
    char           *offense_on;
    char           *offense_text;
};

struct  time_info_data
{
    int         hour;
    int         day;
    int         month;
    int         year;
};

struct  weather_data
{
    int         mmhg;
    int         change;
    int         sky;
    int         sunlight;
    int         moon_phase;
    int         moon_place;
};

/* Connected state for a channel. */
#define CON_PLAYING                      0
#define CON_GET_NAME                     1
#define CON_GET_OLD_PASSWORD             2
#define CON_CONFIRM_NEW_NAME             3
#define CON_GET_NEW_PASSWORD             4
#define CON_CONFIRM_NEW_PASSWORD         5
#define CON_GET_NEW_RACE                 6
#define CON_GET_NEW_SEX                  7
#define CON_GET_NEW_CLASS                8
#define CON_GET_ALIGNMENT                9
#define CON_DEFAULT_CHOICE              10
#define CON_GEN_GROUPS                  11
#define CON_PICK_WEAPON                 12
#define CON_READ_IMOTD                  13
#define CON_READ_MOTD                   14
#define CON_BREAK_CONNECT               15
/* 16 was CON_RETRY_PASSWORD, which nothing ever entered. */
#define CON_COPYOVER_RECOVER            17

#define COL_MAX                  18
#define COL_REGULAR              1
#define COL_GOSSIP               2
#define COL_SHOUTS               3
#define COL_QUESTION             4
#define COL_CASTLE               5
#define COL_TELL                 6
#define COL_SAYS                 7
#define COL_SOCIALS              8
#define COL_HIGHLIGHT            9
#define COL_DAMAGE               10
#define COL_DEFENSE              11
#define COL_DISARM               12
#define COL_HERO                 13
#define COL_WIZINFO              14
#define COL_IMMTALK              15
#define COL_ROOM_NAME            16
/* Good and bad news in a comparison -- COMPARE's "A is better" in one,
   "B is better" in the other (2026-11-24). Categories, not fixed colours,
   so a player who cannot tell red from green picks two they can. */
#define COL_BETTER               17
#define COL_WORSE                18

struct col_table_type
{
  char *name;
  int num;
  int def;
  bool imm_only;
};

struct col_disp_table_type
{
  char *type;
  char *ansi_str;
};

extern const struct col_table_type col_table[];
extern const struct col_disp_table_type col_disp_table[];

/*
 * How a connection reached the game, fixed at accept (or when the web
 * bridge's PROXY header arrives on the public listener) and never
 * re-derived from the address.
 */
typedef enum conn_kind
{
    CONN_DIRECT = 0,
    CONN_BRIDGE = 1,
    CONN_TLS    = 2
} CONN_KIND;

typedef enum listener_kind
{
    LISTENER_PUBLIC = 0,
    LISTENER_TLS    = 1
} LISTENER_KIND;

/* Descriptor (channel) structure. */
struct  descriptor_data
{
    DESCRIPTOR_DATA * next;
    /* MEM_ALIVE_DESC from descriptor_data_new, MEM_DEAD_DESC once handed
       to recycle.c (desc_is_live; Memory Safeguards in AGENTS.md). */
    unsigned int        mem_magic;
    DESCRIPTOR_DATA * snoop_by;
    CHAR_DATA * character;
    CHAR_DATA * original;
    /* Written beside the three above by SET_DESC_REF/SET_CHAR_REF. */
    MEM_REF             snoop_by_ref;
    MEM_REF             character_ref;
    MEM_REF             original_ref;
    char * host;                /* display: the address, or the name the resolver gave */
    /*
     * The client's address, by family and bytes, as accepted or as the web
     * bridge's / TLS terminator's PROXY header named it, and its canonical
     * text. Unlike host it never changes while the connection lasts: a
     * numeric ban, the shared address notice and the staff views read these,
     * never the host name (review, 2026-11-06). ip below is its guard key
     * (net_addr_guard_key). transport_addr is the TCP peer from getpeername()
     * and is never overwritten.
     */
    NET_ADDR            addr;
    NET_ADDR            transport_addr;
    char                addr_text[NET_ADDR_TEXT];
    LISTENER_KIND       listener;
    CONN_KIND           conn_kind;
    bool                tls_awaiting_header;
    char                tls_hdr[PROXY_V1_MAX_LEN + 1];
    size_t              tls_hdr_len;
    long                tls_accept_ms;
    bool                host_resolved;  /* host is a name dnsasync.c found */
    sh_int              id;
    int                 ifd;
    pid_t               ipid;
    char * ident;
    int                 port;
    uint32_t            ip;
    int                 top_web_desc;
    int                 descriptor;
    sh_int              connected;
    bool                fcommand;
    /* Prompts sent, and how many had been sent when input last arrived:
       a command answered after a later prompt went out (a tick, a tell
       arriving first) starts on a line of its own, not after that
       prompt (owner, 2026-11-29). */
    unsigned int        prompts_sent;
    unsigned int        prompts_at_input;
    bool                answer_newline;
    char                inbuf           [4 * MAX_INPUT_LENGTH];
    char                incomm          [MAX_INPUT_LENGTH];
    char                inlast          [MAX_INPUT_LENGTH];
    /*
     * A multi-command alias runs its first command at once and puts the
     * rest at the front of inbuf, so they wait out lag exactly as typed
     * input does. alias_queued counts those lines (always the first ones
     * in inbuf); incomm_from_alias says the line now in incomm is one of
     * them, so it is neither alias-expanded again, nor counted as spam,
     * nor remembered for '!'.
     */
    sh_int              alias_queued;
    bool                incomm_from_alias;
    int                 repeat;
    sh_int              login_attempts;
    char * outbuf;
    int                 outsize;
    int                 outtop;
    char * showstr_head;
    char * showstr_point;
    bool                color;
    /*
     * Telnet negotiation state. Sequences can split across reads, so the
     * parser state has to live on the descriptor rather than on the stack.
     * See src/telnet_proto.c.
     */
    sh_int              telnet_state;
    unsigned char       telnet_option;
    sh_int              telnet_sb_len;
    char                telnet_sb       [MAX_TELNET_SUBNEG];
    sh_int              term_width;
    sh_int              term_height;
    bool                gmcp_enabled;
    bool                gmcp_initial_sent;
    bool                gmcp_vitals_valid;
    bool                gmcp_status_valid;
    CHAR_DATA *         gmcp_last_character;
    long                gmcp_last_hit;
    long                gmcp_last_max_hit;
    long                gmcp_last_mana;
    long                gmcp_last_max_mana;
    long                gmcp_last_move;
    long                gmcp_last_max_move;
    long                gmcp_last_exp;
    long                gmcp_last_max_exp;
    sh_int              gmcp_last_level;
    sh_int              gmcp_last_class;
    sh_int              gmcp_last_race;
    sh_int              gmcp_last_tier;
    int                 gmcp_last_room;
    uint32_t            gmcp_last_affect_hash;
    uint32_t            gmcp_last_quest_hash;
    uint32_t            gmcp_last_target_hash;
    uint32_t            gmcp_last_online_hash;
    uint32_t            gmcp_last_chars_hash;
    uint32_t            gmcp_last_items_sig;
    bool                gmcp_affects_valid;
    bool                gmcp_quest_valid;
    bool                gmcp_target_valid;
    bool                gmcp_online_valid;
    bool                gmcp_chars_valid;
    bool                gmcp_items_valid;
    uint32_t            gmcp_last_room_hash;
    int                 hyrule_maps_sent;   /* bit per dungeon whose plan went out */
    bool                gmcp_map_known_sent; /* Map.Known is current (maps.c) */
    int                 gmcp_last_wait;     /* Char.Lag: last wait sent */
    uint32_t            gmcp_last_group_hash;
    bool                gmcp_group_valid;
    /*
     * MCCP2 output compression. Held as void * so <zlib.h> does not have to
     * be pulled into merc.h, which every translation unit includes.
     */
    void *              out_compress;       /* z_stream *, NULL when off */
    unsigned char *     out_compress_buf;
    /*
     * A write to this connection failed or the client stopped reading
     * (comm.c, write_raw_to_descriptor). Output to it is discarded from
     * then on, and the game loop closes it at a safe point -- never from
     * inside write_to_buffer, whose callers go on using the descriptor
     * and its character after the call.
     */
    bool                write_failed;
    /* Milliseconds this connection's writes have waited on a full socket
       since a write last went out without waiting (comm.c). */
    long                write_stalled_ms;
    /*
     * The first line has arrived. Only that line may be a PROXY header
     * (proxy_header_accept); every later line is ordinary input, or a
     * player on loopback could rename their address at any name prompt.
     */
    bool                first_line_read;
    /* A hostname lookup this connection waits on (dnsasync.c), 0 none:
       an answer is given only to the descriptor still holding its serial. */
    long                dns_serial;
    /* When input last arrived, or the connection was accepted: a login
       prompt left this long untouched is closed (LOGIN_IDLE_SECS). */
    time_t              input_at;
    /* Refused at accept by the connection guard: not a silent connection.
       guard_reset: refused again during a pause it was already told of, so
       it is reset with no reply (close_socket), as a closed port is. */
    bool                guard_refused;
    bool                guard_reset;
    /* The connection guard's view of this connection (connguard.c): its
       address was paused when it came (no new characters); it reached a
       password prompt; the login prompt timed it out; it asked for MSSP;
       it came through the web bridge. The last four are never a strike. */
    bool                guard_paused;
    bool                guard_named;
    bool                guard_idle_closed;
    bool                guard_mssp;
    bool                guard_proxied;
    /* This login came with the website's one-time WEBLOGIN line: a
       signed-in account that proved the character's password, sent by
       the web bridge with this boot's secret (comm.c, weblogin_*). The
       password prompt is passed; every other check still runs. */
    bool                web_ticket;
    /* A "connect" or "new" row is in logins.tsv for this link and the
       character has not yet reached CON_PLAYING: a drop now must still
       close it (close_socket). */
    bool                login_logged;
    /* A login's move of an old DES password to SHA-512 (password.h):
       the hash the password was accepted against and the one replacing
       it, made while the typed password was in hand and applied only to
       a character still holding the first (login_password_upgrade). */
    char                pwd_upgrade_from[PASSWORD_HASH_MAX];
    char                pwd_upgrade_to[PASSWORD_HASH_MAX];
    /* The stored hash this login's password was accepted against, as a
       fingerprint -- never the password -- so "connect anyway?" can see
       that the credential it was given still stands before it takes the
       character from anyone (credential_fingerprint in comm.c). */
    unsigned long       auth_fp;
    /* Who is on the other end (2026-11-07): the client's own name and
       version from GMCP Core.Hello or telnet TTYPE, its terminal type, and
       its MTTS capability bits (client_mtts_known when it sent them). */
    char                client_name[32];
    char                client_version[24];
    char                client_term[32];
    int                 client_mtts;
    bool                client_mtts_known;
    sh_int              ttype_round;
    /* What the client told Core.Supports it handles (gmcp.c). */
    bool                gmcp_media;
    bool                gmcp_media_default_sent;
    bool                gmcp_discord;
    uint32_t            gmcp_last_discord_hash;
    bool                gmcp_login;
    bool                gmcp_login_offered;
    /* Dungeon floor maps (dungeon_map.c): Core.Supports named "Dungeon";
       the run and floor (1-based) the client's map holds now, 0 none. */
    bool                gmcp_dungeon;
    char                gmcp_last_dungeon[256]; /* Dungeon.Status last sent (dungeon.c) */
    int                 dungeon_map_run;
    int                 dungeon_map_floor;
    bool                dungeon_map_whole;  /* that floor sent whole (a held map) */
    /* A GMCP Char.Login in progress (comm.c): 1 the account was typed for
       the player, 2 the password; the password waits here only between. */
    sh_int              gmcp_login_state;
    char                gmcp_login_account[16];
    char                gmcp_login_pw[MAX_INPUT_LENGTH];
};

struct were_form
{
    char      * name;
    int             str;
    int             dex;
    int             con;
    int             intel;
    int             wis;
    int             hp;
    int             tohit;
    int             todam;
    int             can_carry;
    int             factor;
    int             mob_vnum;
    int             were_type;
    int             obj[4];
};

/* Attribute bonus structures. */
struct  str_app_type
{
    sh_int      tohit;
    sh_int      todam;
    sh_int      carry;
    sh_int      wield;
};

struct  int_app_type
{
    sh_int      learn;
    sh_int      mana_gain;
};

struct  wis_app_type
{
    sh_int      practice;
};

struct  dex_app_type
{
    sh_int      defensive;
};

struct  con_app_type
{
    sh_int      hitp;
    sh_int      shock;
};

/* TO types for act. */
#define TO_ROOM             0
#define TO_NOTVICT          1
#define TO_VICT             2
#define TO_CHAR             3

/* Help table types. */
struct  help_data
{
    HELP_DATA * next;
    sh_int      level;
    char * keyword;
    char * text;
};

/* Shop types. */
#define MAX_TRADE        5

struct  shop_data
{
    SHOP_DATA * next;                   /* Next shop in list            */
    int         keeper;                 /* Vnum of shop keeper mob      */
    sh_int      buy_type [MAX_TRADE];   /* Item types shop will buy     */
    sh_int      profit_buy;             /* Cost multiplier for buying   */
    sh_int      profit_sell;            /* Cost multiplier for selling  */
    sh_int      open_hour;              /* First opening hour           */
    sh_int      close_hour;             /* First closing hour           */
};

/* Per-class stuff. */
#define MAX_GUILD       6
#define MAX_STATS       6
#define STAT_STR        0
#define STAT_INT        1
#define STAT_WIS        2
#define STAT_DEX        3
#define STAT_CON        4
#define STAT_LCK        5   /* luck (owner, 2026-12-03): see LUCK_NEUTRAL */
#define MAX_STAT        30

#define CLASS_ANY       -1
#define CLASS_MAGE      0
#define CLASS_CLERIC    1
#define CLASS_THIEF     2
#define CLASS_WARRIOR   3
#define CLASS_MONK      4
#define CLASS_NECRO     5
#define CLASS_OTHER     6

#define GUILD_MAGE      0
#define GUILD_CLERIC    1
#define GUILD_THIEF     2
#define GUILD_WARRIOR   3
#define GUILD_MONK      4
#define GUILD_NECRO     5
#define GUILD_ANY       10
#define GUILD_NONE      11

#define CASTLE_NONE         0
#define CASTLE_VALHALLA     1
#define CASTLE_HORDE        2
#define CASTLE_LEGION       3
#define CASTLE_FORSAKEN     4
#define CASTLE_CONSORTIUM   5
#define CASTLE_OUTCAST      6
#define CASTLE_ROGUE        7

#define CASTLE_ONE              17500
#define CASTLE_TWO              17501
#define CASTLE_THREE            17502
#define CASTLE_FOUR             17503

struct  class_type
{
    char * name;                   /* the full name of the class */
    char        who_name        [7];    /* Three-letter name for 'who'  */
    sh_int      attr_prime;             /* Prime attribute              */
    int         weapon;                 /* First weapon (an object vnum) */
    int         guild[MAX_GUILD];       /* Vnum of guild rooms          */
    sh_int      skill_adept;            /* Maximum skill level          */
    sh_int      thac0_00;               /* Thac0 for level  0           */
    sh_int      thac0_32;               /* Thac0 for level 32           */
    sh_int      hp_min;                 /* Min hp gained on leveling    */
    sh_int      hp_max;                 /* Max hp gained on leveling    */
    bool        fMana;                  /* Class gains mana on level    */
    sh_int      weapon_prof[8];        /* Gives class weapon profs     */
    char * base_group;             /* base skills gained           */
    char * default_group;          /* default skills gained        */
};

struct attack_type
{
    char * name;                   /* name and message */
    int         damage;                 /* damage class */
};

struct race_type
{
    char * name;                   /* call name of the race */
    bool        pc_race;                /* can be chosen by pcs */
    long        act;                    /* act bits for the race */
    long        aff;                    /* aff bits for the race */
    long        off;                    /* off bits for the race */
    long        imm;                    /* imm bits for the race */
    long        res;                    /* res bits for the race */
    long        vuln;                   /* vuln bits for the race */
    long        form;                   /* default form flag for the race */
    long        parts;                  /* default parts for the race */
    char * arrive;                 /* arrival messages for races */
    char * depart;                 /* depart messages for races */
};

struct pc_race_type
{
    char * name;                   /* MUST be in race_type */
    char        who_name[8];
    sh_int      points;                 /* cost in points of the race */
    sh_int      class_mult[MAX_CLASS];  /* exp per multi class */
    sh_int      class_mult2[MAX_GUILD]; /* exp per multi class */
    char * skills[5];              /* bonus skills for the race */
    sh_int      stats[MAX_STATS];       /* starting stats */
    sh_int      max_stats[MAX_STATS];   /* maximum stats */
    sh_int      size;                   /* aff bits for the race */
};

/* Data structure for notes. */
struct  note_data
{
    NOTE_DATA * next;
    char * sender;
    char * date;
    char * to_list;
    char * subject;
    char * text;
    char * old_text;
    time_t      date_stamp;
    long        seq;            /* posting order on the board (note_next_seq) */
};

struct  board_data
{
    BOARD_DATA * next;
    char * msg;
    char * subject;
    char * owner;
    char * date;
    time_t      date_stamp;
};

extern struct board_data board_type;

/* An affect. */
struct  affect_data
{
    AFFECT_DATA * next;
    sh_int              type;
    sh_int              level;
    sh_int              duration;
    sh_int              location;
    int                 modifier;   /* int, not sh_int: a pool bonus past 32,767 */
    int                 bitvector;
    int                 bitvector2;
    /* Combat rounds left on a round-length affect, 0 for an ordinary one
       (abilities_round.c, AGENTS.md "Round Effects"). Set only through
       affect_to_char_rounds(): affect_to_char never copies it, so the
       stack AFFECT_DATA every spell fills field by field cannot carry
       garbage into it. Never saved. */
    sh_int              rounds;
};

/* A kill structure (indexed by level). */
struct  kill_data
{
    sh_int              number;
    int                 killed;     /* int: counts every death since boot */
};

/* Well known mob virtual numbers. */
#define MOB_VNUM_TRAINING_DUMMY     2400

/* Which column of a training report a blow belongs in, and the
   four ways a blow can be turned aside before it lands. */
#define DUMMY_FROM_WEAPON   0
#define DUMMY_FROM_SPELL    1
#define DUMMY_FROM_SKILL    2
#define DUMMY_AVOID_DUCK    0
#define DUMMY_AVOID_PARRY   1
#define DUMMY_AVOID_DODGE   2
#define DUMMY_AVOID_SHIELD  3

/*
 * Per-attack accounting for a training run.  The key is ROM's own
 * dt: the skill number that caused the blow, or the weapon's attack
 * type above TYPE_HIT -- so every spell, every special attack and
 * dual wield land on their own row without anything being invented.
 * Second and third attack cannot be split out: one_hit is called
 * with the same dt for all of them, so they are the weapon's row.
 *
 * A fixed table rather than a list, because this is session state on
 * every connected character.  A run that somehow used more distinct
 * attacks than this still has correct totals; the overflow is simply
 * not itemised.
 */
#define DUMMY_MAX_SOURCES  24

/* How many rounds a benchmark run lasts unless you say otherwise --
   and the only length the leaderboard ranks. */
#define DUMMY_BENCH_ROUNDS 25

/*
 * The benchmark leaderboard.  One line per character holding their
 * best standard run, so a character's place can be given against
 * everybody who has ever run it and not only the top of the board.
 * It lives beside pkilldata.txt and is runtime state like it: never
 * tracked, never restored from a checkout, synced by toc-state-sync.
 */
#define DPSBOARD_FILE      "../area/dpsboard.txt"
/* Which definition of the standard fight the board holds runs
   against. 1 was fifty rounds against a dummy that stood still; 2
   is twenty-five rounds of a fair fight. A
   board written under another number is set aside on load rather
   than ranked against runs it cannot be compared with. */
#define DPSBOARD_STANDARD  2
#define DPSBOARD_MAX       500
#define DPSBOARD_SHOWN     10

/* The highest attack_table index dam_message will name. */
#define MAX_DAMAGE_MESSAGE 33
#define ROOM_VNUM_TRAINING_YARD     2419
#define MOB_VNUM_FIDO              3090
#define MOB_VNUM_CITYGUARD         4456
#define MOB_VNUM_VAMPIRE           3404
#define MOB_VNUM_ANIMATE             80

/* Hermie -- Herbie's girlfriend, and the walk-up spellup desk (limbo.are).
 * Everything she casts lasts SPELLUP_DURATION ticks, level notwithstanding,
 * so an immortal can park her anywhere without handing out permanent buffs. */
/* The pieces BUTCHER leaves behind, which ANIMATE PARTS can throw. */
#define OBJ_VNUM_SEVERED_HEAD        12
#define OBJ_VNUM_SEVERED_HEART       13
#define OBJ_VNUM_SEVERED_ARM         14
#define OBJ_VNUM_SEVERED_LEG         15
#define OBJ_VNUM_SEVERED_GUTS        16

/* Herbie the angel, who lives in Valhalla and answers spec_paramedic. */
#define MOB_VNUM_HERBIE              99
#define MOB_VNUM_SPELLUP             98
#define SPELLUP_DURATION             30
/* The Oracle -- an in-game seer who answers questions by asking Claude out
 * of process (src/oracle.c, webadmin/oracle.py).  Dormant until placed. */
#define MOB_VNUM_ORACLE              97
#define ROOM_VNUM_ORACLE             8   /* her sanctum, limbo.are */
void  spellup_listen  args( ( CHAR_DATA *ch, const char *argument ) );
void  oracle_listen   args( ( CHAR_DATA *ch, const char *argument ) );
bool  oracle_here     args( ( CHAR_DATA *ch ) );
void  oracle_on_char_from_room args( ( CHAR_DATA *ch ) );
void  oracle_process_queries args( ( void ) );
int   oracle_saved_room args( ( CHAR_DATA *ch ) );
int   text_edit_distance args( ( const char *a, const char *b, int limit ) );
/* rested.c */
bool  rest_room_ok     args( ( CHAR_DATA *ch, ROOM_INDEX_DATA *room ) );
void  rest_xp_on_quit  args( ( CHAR_DATA *ch ) );
void  rest_xp_on_login args( ( CHAR_DATA *ch ) );
int   rest_xp_bonus    args( ( CHAR_DATA *ch, int xp ) );
/* encounter.c -- what players come across and what they do about it
   (owner, 2026-11-13): herbs, components, eggs and coin on the ground
   from laid to picked or passed; mobiles and floor objects seen against
   fought or taken; the rare visitors; a census of what lies about. */
void  encounter_obj_floor    args( ( OBJ_DATA *obj ) );
void  encounter_laid         args( ( OBJ_DATA *obj, const char *source ) );
void  encounter_obj_moved    args( ( OBJ_DATA *obj, int from_vnum ) );
void  encounter_obj_held     args( ( OBJ_DATA *obj, CHAR_DATA *ch ) );
void  encounter_obj_off_floor args( ( OBJ_DATA *obj, const char *why ) );
void  encounter_room_seen    args( ( CHAR_DATA *ch, bool arrived ) );
void  encounter_fight        args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void  encounter_mob_acted    args( ( CHAR_DATA *ch, CHAR_DATA *mob, const char *what ) );
void  encounter_session_end  args( ( CHAR_DATA *ch, const char *how ) );
void  encounter_free         args( ( CHAR_DATA *ch ) );
void  encounter_census       args( ( void ) );
/* oracle.c: no PRAY straight out of trouble (owner, 2026-11-13) */
void  oracle_note_flight     args( ( CHAR_DATA *ch, CHAR_DATA *from ) );
void  oracle_note_pk_fight   args( ( CHAR_DATA *ch ) );
/* tutorial.c -- the new-player tutorial: hints tied to events */
void  tutorial_new_character args( ( CHAR_DATA *ch ) );
void  tutorial_login         args( ( CHAR_DATA *ch, bool is_new_character ) );
void  tutorial_room_seen     args( ( CHAR_DATA *ch, bool arrived ) );
void  tutorial_got           args( ( CHAR_DATA *ch, OBJ_DATA *obj ) );
void  tutorial_command       args( ( CHAR_DATA *ch, const char *cmd ) );
void  tutorial_command_begin args( ( CHAR_DATA *ch ) );
void  tutorial_learned       args( ( CHAR_DATA *ch, const char *key ) );
void  tutorial_fight         args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void  tutorial_kill          args( ( CHAR_DATA *ch ) );
void  tutorial_death         args( ( CHAR_DATA *ch ) );
void  tutorial_door          args( ( CHAR_DATA *ch ) );
void  tutorial_hunger        args( ( CHAR_DATA *ch ) );
void  tutorial_refused       args( ( CHAR_DATA *ch ) );
void  tutorial_oracle        args( ( CHAR_DATA *ch ) );
void  tutorial_level         args( ( CHAR_DATA *ch, bool guild_given ) );
void  tutorial_update        args( ( void ) );
/* ... and what ADVENTURE (adventure.c) reads of it, never a second copy */
#define DIPLOMA_NONE     0      /* no Mud School diploma anywhere */
#define DIPLOMA_HELD     1      /* held, as it should be */
#define DIPLOMA_CARRIED  2      /* carried, at any depth, not held */
#define DIPLOMA_STASHED  3      /* in the stash */
bool  tutorial_guild_choice_open args( ( CHAR_DATA *ch ) );
int   tutorial_diploma_state args( ( CHAR_DATA *ch ) );
/* quest.c: the panels' phrase for whether a quest may be asked for */
bool  quest_ready_phrase     args( ( CHAR_DATA *ch, bool daily, char *buf, size_t size ) );
int   tutorial_earned        args( ( CHAR_DATA *ch, char *buf, size_t size ) );
bool  tutorial_in_progress   args( ( CHAR_DATA *ch ) );
extern int act_blow_dam;
bool  combat_blow_wanted     args( ( CHAR_DATA *to, bool victim, bool attacker, int dam ) );
/* playlog.c, for encounter.c */
void  playlog_row            args( ( const char *kind, CHAR_DATA *ch, const char *fields ) );
void  playlog_row_unplaced   args( ( const char *kind, CHAR_DATA *ch, const char *fields ) );
bool  playlog_hidden_command  args( ( void ) );
void  playlog_clean          args( ( char *dest, size_t size, const char *src ) );
bool  playlog_own_command    args( ( CHAR_DATA *ch ) );
const char *playlog_actor    args( ( void ) );
/* diary.c -- each mortal's daily summary, kept in player/diary/<Name> */
void  diary_login         args( ( CHAR_DATA *ch, bool new_character ) );
void  diary_tick          args( ( CHAR_DATA *ch ) );
void  diary_save          args( ( CHAR_DATA *ch ) );
void  diary_free          args( ( CHAR_DATA *ch ) );
void  diary_rename        args( ( const char *old_name, const char *new_name ) );
void  diary_retire        args( ( CHAR_DATA *ch ) );
void  diary_moved         args( ( CHAR_DATA *ch ) );
void  diary_coin          args( ( CHAR_DATA *ch, bool spent, const char *source, long copper ) );
void  diary_got           args( ( CHAR_DATA *ch, OBJ_DATA *obj ) );
void  diary_own_move      args( ( bool on ) );
void  diary_level         args( ( CHAR_DATA *ch, int from ) );
void  diary_exp           args( ( CHAR_DATA *ch, long amount ) );
void  diary_skill         args( ( CHAR_DATA *ch, int sn, int before ) );
void  diary_achieved      args( ( CHAR_DATA *ch, const char *title, int points ) );
void  diary_kill          args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
void  diary_death         args( ( CHAR_DATA *victim, CHAR_DATA *killer ) );
void  diary_close_call    args( ( CHAR_DATA *ch, const char *what ) );
void  diary_quest_done    args( ( CHAR_DATA *ch, bool daily, int points ) );
void  diary_quest_points  args( ( CHAR_DATA *ch, int points ) );
/* playlog.c -- the play journal, crash recorder and anomaly checks */
extern const char *playlog_phase;
void  playlog_boot           args( ( void ) );
void  playlog_begin          args( ( CHAR_DATA *ch, const char *cmd_name, const char *shown ) );
void  playlog_coin           args( ( CHAR_DATA *ch, long amount, long unit, bool pile ) );
void  playlog_coin_as        args( ( const char *source ) );
void  playlog_exp            args( ( CHAR_DATA *ch, long amount, bool capped ) );
void  playlog_exp_as         args( ( const char *source ) );
void  playlog_pulse_begin    args( ( void ) );
void  playlog_pulse_end      args( ( void ) );
void  playlog_phase_enter    args( ( const char *phase ) );
void  playlog_blow           args( ( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dt ) );
void  playlog_death          args( ( CHAR_DATA *killer, CHAR_DATA *victim ) );
void  playlog_obj_gone       args( ( OBJ_DATA *obj ) );
void  playlog_obj_gone_as    args( ( const char *why ) );
void  playlog_end            args( ( CHAR_DATA *ch, const char *cmd_name, const char *shown,
                                     bool secret, bool refused, const char *out, int out_len,
                                     long ms, int pos_before, int hp_pct_before,
                                     bool fighting_before ) );
void  playlog_bug_context    args( ( char *buf, size_t size ) );
void  playlog_bug            args( ( const char *message ) );
void  playlog_report         args( ( CHAR_DATA *ch, const char *kind, const char *text ) );
void  playlog_tick           args( ( CHAR_DATA *ch ) );
void  playlog_session        args( ( CHAR_DATA *ch, const char *how ) );
/* newplayer.c: a new player's sitting, spooled for the dashboard to send */
#define NEWPLAYER_HEADER        "TOC-NEWPLAYER 1"
void  newplayer_spool        args( ( const char *name, const char *how,
                                     const char *text ) );
void  playlog_result         args( ( CHAR_DATA *ch, const char *result, const char *reason ) );
void  playlog_outcome        args( ( CHAR_DATA *ch, const char *op, const char *result,
                                     const char *reason, const char *op_id, const char *detail ) );
void  playlog_state          args( ( CHAR_DATA *ch ) );
long  playlog_now_ms         args( ( void ) );
long  monotonic_ms           args( ( void ) );
/*
 * A tab-separated telemetry log (log/play.tsv, log/progress.tsv,
 * log/hyrule.tsv): a row is appended whole or not at all, and past `max`
 * rows the file is cut to its newest `keep` (playlog.c). `rows` counts
 * only rows that reached the file; a row that did not is counted in
 * `lost` and said in toc.log at most once a TELEMETRY_REPORT_SECS.
 * Initialise as TELEMETRY_LOG_INIT( path, max, keep, hold_open ).
 */
typedef struct telemetry_log
{
    const char *path;       /* "../log/progress.tsv" */
    long        max;
    long        keep;
    bool        hold_open;  /* keep the descriptor between rows (the journal) */
    int         fd;         /* -1: not open */
    long        rows;       /* rows the file holds, by count; -1: not counted */
    long        lost;       /* rows not written since the last report */
    time_t      reported;   /* when toc.log last heard of a loss */
    time_t      trim_after; /* no trim before this, after one failed */
    char        why[80];    /* the last failure, for the report */
} TELEMETRY_LOG;
#define TELEMETRY_LOG_INIT( path, max, keep, hold ) \
    { (path), (max), (keep), (hold), -1, -1, 0, 0, 0, "" }
bool  telemetry_append       args( ( TELEMETRY_LOG *log, const char *row, int formatted,
                                     size_t size ) );
void  progress_kill          args( ( CHAR_DATA *gch, CHAR_DATA *victim, int base_xp,
                                     int rested_xp, long accepted_xp, int members,
                                     long victim_coin ) );
void  progress_event         args( ( CHAR_DATA *ch, const char *kind, CHAR_DATA *foe ) );
void  progress_drop          args( ( CHAR_DATA *killer, CHAR_DATA *victim, OBJ_DATA *corpse ) );
void  progress_engage        args( ( CHAR_DATA *mob, CHAR_DATA *opponent ) );
bool  progress_resume        args( ( CHAR_DATA *mob, CHAR_DATA *opponent ) );
void  progress_fight_stopped args( ( CHAR_DATA *mob, CHAR_DATA *opponent, const char *how ) );
void  progress_slain         args( ( CHAR_DATA *killer, CHAR_DATA *victim, int players, int pets ) );
void  progress_loot          args( ( CHAR_DATA *ch, OBJ_DATA *corpse, OBJ_DATA *obj, long copper ) );
void  progress_loot_from     args( ( CHAR_DATA *ch, OBJ_DATA *container, OBJ_DATA *obj ) );
long  progress_encounter_id  args( ( CHAR_DATA *mob ) );
void  consider_learn_fight   args( ( CHAR_DATA *pc, CHAR_DATA *victim, int players, int pets ) );
double consider_learned_skills args( ( CHAR_DATA *ch ) );
double consider_learned_melee args( ( CHAR_DATA *ch ) );
double gear_consider_take_melee args( ( void ) );
const char *consider_predict args( ( CHAR_DATA *ch, CHAR_DATA *victim, double *yours,
                                     double *theirs, double *your_rounds,
                                     double *their_rounds, bool *caster ) );
void  progress_consider      args( ( CHAR_DATA *ch, CHAR_DATA *victim, double yours,
                                     double theirs, double your_rounds, double their_rounds,
                                     const char *verdict, bool caster ) );
/* alignment.c -- tiers, what moves alignment and what it gives */
#define ALIGN_DEED_SHIFT       100          /* one DEVOTE */
#define ALIGN_DEED_COOLDOWN    ( 30 * 60 )  /* seconds between DEVOTEs */
#define ALIGN_DEED_KILLS       20           /* its price, in kills of your level */
#define ALIGN_QUEST_SHIFT      25           /* a quest target of a side */
int   alignment_tier         args( ( int alignment ) );
const char *alignment_tier_name args( ( int alignment ) );
int   alignment_side         args( ( int alignment ) );
void  alignment_shift        args( ( CHAR_DATA *ch, int delta, bool loud ) );
void  alignment_check_gear   args( ( CHAR_DATA *ch ) );
void  alignment_kill         args( ( CHAR_DATA *gch, CHAR_DATA *victim ) );
int   alignment_xp_percent   args( ( CHAR_DATA *gch, CHAR_DATA *victim ) );
int   alignment_damage_mod   args( ( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dam_type ) );
void  alignment_drain        args( ( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dt ) );
int   alignment_regen        args( ( CHAR_DATA *ch, int gain ) );
long  alignment_price        args( ( CHAR_DATA *ch, CHAR_DATA *keeper, long cost, bool fBuy ) );
bool  alignment_rejects_obj  args( ( CHAR_DATA *ch, OBJ_DATA *obj ) );
const char *alignment_obj_requirement args( ( OBJ_DATA *obj ) );
int   alignment_quest_side   args( ( MOB_INDEX_DATA *pMob ) );
void  alignment_quest_kill   args( ( CHAR_DATA *ch, MOB_INDEX_DATA *pMob ) );
bool  oracle_refuses_sleep args( ( CHAR_DATA *ch ) );
bool  oracle_dazed    args( ( CHAR_DATA *ch, const char *line ) );
void  oracle_daze_update args( ( void ) );
bool  is_oracle_mob   args( ( CHAR_DATA *ch ) );
DECLARE_SPEC_FUN( spec_oracle );   /* oracle.c, named in special.c's table */
bool  is_killuminati  args( ( const CHAR_DATA *ch ) );
/* The website's command stand-in (comm.c, run_web_command). */
extern CHAR_DATA *web_actor;
extern bool       web_actor_creator;
bool  web_command_refuses args( ( const CHAR_DATA *ch, DO_FUN *fun ) );
bool  is_divinely_warded args( ( CHAR_DATA *ch ) );
void  divine_ward_backfire args( ( CHAR_DATA *ch, CHAR_DATA *victim ) );
const char *default_prompt_text args( ( void ) );
void        prompt_store        args( ( CHAR_DATA *ch, const char *format ) );

#define PROMPT_MAX_LENGTH   160
struct prompt_code
{
    const char *code;
    const char *what;
};
extern const struct prompt_code prompt_codes[];

/* RT ASCII conversions */
#define A                       0x00000001
#define B                       0x00000002
#define C                       0x00000004
#define D                       0x00000008
#define E                       0x00000010
#define F                       0x00000020
#define G                       0x00000040
#define H                       0x00000080
#define I                       0x00000100
#define J                       0x00000200
#define K                       0x00000400
#define L                       0x00000800
#define M                       0x00001000
#define N                       0x00002000
#define O                       0x00004000
#define P                       0x00008000
#define Q                       0x00010000
#define R                       0x00020000
#define S                       0x00040000
#define T                       0x00080000
#define U                       0x00100000
#define V                       0x00200000
#define W                       0x00400000
#define X                       0x00800000
#define Y                       0x01000000
#define Z                       0x02000000
#define aa                      0x04000000
#define bb                      0x08000000
#define cc                      0x10000000
#define dd                      0x20000000
#define ee                      0x40000000
#define ff                      0x80000000

/* ACT bits for mobs. */
#define ACT_IS_NPC              (A)
#define ACT_SENTINEL            (B)
#define ACT_SCAVENGER           (C)
#define ACT_IS_HEALER           (D)
#define ACT_GAIN                (E)
#define ACT_AGGRESSIVE          (F)
#define ACT_STAY_AREA           (G)
#define ACT_WIMPY               (H)
#define ACT_PET                 (I)
#define ACT_TRAIN               (J)
#define ACT_PRACTICE            (K)
#define ACT_UPDATE_ALWAYS       (L)
#define ACT_NOSHOVE             (M)
#define ACT_B_BOY               (N)     /* unused; kept so old files read the same */
#define ACT_UNDEAD              (O)
#define ACT_CLERIC              (Q)
#define ACT_MAGE                (R)
#define ACT_THIEF               (S)
#define ACT_WARRIOR             (T)
#define ACT_NOALIGN             (U)
#define ACT_NOPURGE             (V)
#define ACT_MOUNTABLE           (W)
#define ACT_NOKILL              (X)
#define ACT_QUESTM              (Y)
#define ACT_FLAGS2              (Z)

/* Second group of affects */
#define ACT2_NO_TPORT           (A)
#define ACT2_LYCANTH            (B)

/*
 * Lycanthropy is off.
 *
 * Catching it took no saving throw of any kind -- one landed blow from
 * a mob that had picked the flag up on a dice roll, and it was yours for
 * good, with no cure in the game and nothing to tell you it had
 * happened. What it then cost was hours of being an NPC who cannot
 * recall.
 *
 * The machinery is all still here. Set this to 1 to bring it back, and
 * give it a resistance roll and a cure first.
 */
#define LYCANTHROPY_ENABLED     0
#define ACT2_REPAIR             (C)

/* damage classes */
#define DAM_NONE                0
#define DAM_BASH                1
#define DAM_PIERCE              2
#define DAM_SLASH               3
#define DAM_FIRE                4
#define DAM_COLD                5
#define DAM_LIGHTNING           6
#define DAM_ACID                7
#define DAM_POISON              8
#define DAM_NEGATIVE            9
#define DAM_HOLY                10
#define DAM_ENERGY              11
#define DAM_MENTAL              12
#define DAM_DISEASE             13
#define DAM_DROWNING            14
#define DAM_LIGHT               15
#define DAM_OTHER               16      /* unused; kept so the numbering after it stays */
#define DAM_HARM                17
#define DAM_UNHOLY              18
#define DAM_WIND                19

/* OFF bits for mobiles */
#define OFF_AREA_ATTACK         (A)
#define OFF_BACKSTAB            (B)
#define OFF_BASH                (C)
#define OFF_BERSERK             (D)
#define OFF_DISARM              (E)
#define OFF_DODGE               (F)
#define OFF_FADE                (G)
#define OFF_FAST                (H)
#define OFF_KICK                (I)
#define OFF_KICK_DIRT           (J)
#define OFF_PARRY               (K)
#define OFF_RESCUE              (L)
#define OFF_TAIL                (M)
#define OFF_TRIP                (N)
#define OFF_CRUSH               (O)
#define ASSIST_ALL              (P)
#define ASSIST_ALIGN            (Q)
#define ASSIST_RACE             (R)
#define ASSIST_PLAYERS          (S)
#define ASSIST_GUARD            (T)
#define ASSIST_VNUM             (U)
#define OFF_SUMMONER            (V)
#define NEEDS_MASTER            (W)
#define OFF_ATTACK_DOOR_OPENER  (X)
#define OFF_FLAGS2              (Z)

/* Second OFF bits for mobiles */
#define OFF2_HUNTER              (A)

/* return values for check_imm */
#define IS_NORMAL               0
#define IS_IMMUNE               1
#define IS_RESISTANT            2
#define IS_VULNERABLE           3

/* IMM bits for mobs */
#define IMM_SUMMON              (A)
#define IMM_CHARM               (B)
#define IMM_MAGIC               (C)
#define IMM_WEAPON              (D)
#define IMM_BASH                (E)
#define IMM_PIERCE              (F)
#define IMM_SLASH               (G)
#define IMM_FIRE                (H)
#define IMM_COLD                (I)
#define IMM_LIGHTNING           (J)
#define IMM_ACID                (K)
#define IMM_POISON              (L)
#define IMM_NEGATIVE            (M)
#define IMM_HOLY                (N)
#define IMM_ENERGY              (O)
#define IMM_MENTAL              (P)
#define IMM_DISEASE             (Q)
#define IMM_DROWNING            (R)
#define IMM_LIGHT               (S)
#define IMM_WIND                (T)
#define IMM_FLAGS2              (Z)

/* RES bits for mobs */
#define RES_CHARM               (B)
#define RES_MAGIC               (C)
#define RES_WEAPON              (D)
#define RES_BASH                (E)
#define RES_PIERCE              (F)
#define RES_SLASH               (G)
#define RES_FIRE                (H)
#define RES_COLD                (I)
#define RES_LIGHTNING           (J)
#define RES_ACID                (K)
#define RES_POISON              (L)
#define RES_NEGATIVE            (M)
#define RES_HOLY                (N)
#define RES_ENERGY              (O)
#define RES_MENTAL              (P)
#define RES_DISEASE             (Q)
#define RES_DROWNING            (R)
#define RES_LIGHT               (S)
#define RES_WIND                (T)
#define RES_FLAGS2              (Z)

/* VULN bits for mobs */
#define VULN_MAGIC              (C)
#define VULN_WEAPON             (D)
#define VULN_BASH               (E)
#define VULN_PIERCE             (F)
#define VULN_SLASH              (G)
#define VULN_FIRE               (H)
#define VULN_COLD               (I)
#define VULN_LIGHTNING          (J)
#define VULN_ACID               (K)
#define VULN_POISON             (L)
#define VULN_NEGATIVE           (M)
#define VULN_HOLY               (N)
#define VULN_ENERGY             (O)
#define VULN_MENTAL             (P)
#define VULN_DISEASE            (Q)
#define VULN_DROWNING           (R)
#define VULN_LIGHT              (S)
#define VULN_WIND               (T)
#define VULN_IRON               (U)
#define VULN_WOOD               (X)
#define VULN_SILVER             (Y)
#define VULN_FLAGS2             (Z)

/* body form */
#define FORM_EDIBLE             (A)
#define FORM_POISON             (B)
#define FORM_MAGICAL            (C)
#define FORM_INSTANT_DECAY      (D)
#define FORM_OTHER              (E)

/* actual form */
#define FORM_ANIMAL             (G)
#define FORM_SENTIENT           (H)
#define FORM_UNDEAD             (I)
#define FORM_CONSTRUCT          (J)
#define FORM_MIST               (K)
#define FORM_INTANGIBLE         (L)
#define FORM_BIPED              (M)
#define FORM_CENTAUR            (N)
#define FORM_INSECT             (O)
#define FORM_SPIDER             (P)
#define FORM_CRUSTACEAN         (Q)
#define FORM_WORM               (R)
#define FORM_BLOB               (S)
#define FORM_MAMMAL             (V)
#define FORM_BIRD               (W)
#define FORM_REPTILE            (X)
#define FORM_SNAKE              (Y)
#define FORM_DRAGON             (Z)
#define FORM_AMPHIBIAN          (aa)
#define FORM_FISH               (bb)
#define FORM_COLD_BLOOD         (cc)

/* body parts */
#define PART_HEAD               (A)
#define PART_ARMS               (B)
#define PART_LEGS               (C)
#define PART_HEART              (D)
#define PART_BRAINS             (E)
#define PART_GUTS               (F)
#define PART_HANDS              (G)
#define PART_FEET               (H)
#define PART_FINGERS            (I)
#define PART_EAR                (J)
#define PART_EYE                (K)
#define PART_LONG_TONGUE        (L)
#define PART_EYESTALKS          (M)
#define PART_TENTACLES          (N)
#define PART_FINS               (O)
#define PART_WINGS              (P)
#define PART_TAIL               (Q)
/* for combat */
#define PART_CLAWS              (U)
#define PART_FANGS              (V)
#define PART_HORNS              (W)
#define PART_SCALES             (X)
#define PART_TUSKS              (Y)

/* Bits for 'affected_by'. */
#define AFF_BLIND               (A)
#define AFF_INVISIBLE           (B)
#define AFF_DETECT_EVIL         (C)
#define AFF_DETECT_INVIS        (D)
#define AFF_DETECT_MAGIC        (E)
#define AFF_DETECT_HIDDEN       (F)
#define AFF_BERSERK             (G)
#define AFF_SANCTUARY           (H)
#define AFF_FAERIE_FIRE         (I)
#define AFF_INFRARED            (J)
#define AFF_CURSE               (K)
#define AFF_SWIM                (L)
#define AFF_POISON              (M)
#define AFF_PROTECT             (N)
#define AFF_REGENERATION        (O)
#define AFF_SNEAK               (P)
#define AFF_HIDE                (Q)
#define AFF_SLEEP               (R)
#define AFF_CHARM               (S)
#define AFF_FLYING              (T)
#define AFF_PASS_DOOR           (U)
#define AFF_HASTE               (V)
#define AFF_CALM                (W)
#define AFF_PLAGUE              (X)
#define AFF_WEAKEN              (Y)
#define AFF_FLAGS2              (Z)

/* Second group of affects. */
#define AFF2_DARK_VISION         (A)
#define AFF2_DETECT_GOOD         (B)
#define AFF2_HOLD                (C)
#define AFF2_FLAMING_HOT         (D)
#define AFF2_FLAMING_COLD        (E)
#define AFF2_PARALYSIS           (F)
#define AFF2_STEALTH             (G)
#define AFF2_STUNNED             (H)
#define AFF2_NO_RECOVER          (I)
#define AFF2_FORCE_SWORD         (J)
#define AFF2_GHOST               (K)
#define AFF2_MADNESS             (L)
#define AFF2_DIVINE_PROT         (M)
#define AFF2_SHADOWMELD          (N)

/* Sex. */
#define SEX_NEUTRAL                   0
#define SEX_MALE                      1
#define SEX_FEMALE                    2

/* AC types */
#define AC_PIERCE                       0
#define AC_BASH                         1
#define AC_SLASH                        2
#define AC_EXOTIC                       3

/* dice */
#define DICE_NUMBER                     0
#define DICE_TYPE                       1
#define DICE_BONUS                      2

/* size */
#define SIZE_TINY                       0
#define SIZE_SMALL                      1
#define SIZE_MEDIUM                     2
#define SIZE_LARGE                      3
#define SIZE_HUGE                       4
#define SIZE_GIANT                      5

#define TYPE_COPPER     0
#define TYPE_SILVER     1
#define TYPE_GOLD       2
#define TYPE_PLATINUM   3

#define COPPER_PER_SILVER    100L
#define SILVER_PER_GOLD      100L
#define GOLD_PER_PLATINUM    100L
#define COPPER_PER_GOLD      (COPPER_PER_SILVER * SILVER_PER_GOLD)
#define COPPER_PER_PLATINUM  (COPPER_PER_GOLD * GOLD_PER_PLATINUM)

/* Well known object virtual numbers. */
#define OBJ_VNUM_MONEY_ONE            2
#define OBJ_VNUM_MONEY_SOME           3
#define OBJ_VNUM_CORPSE_NPC          10
#define OBJ_VNUM_CORPSE_PC           11
#define OBJ_VNUM_SEVERED_HEAD        12
#define OBJ_VNUM_TORN_HEART          13
#define OBJ_VNUM_SLICED_ARM          14
#define OBJ_VNUM_SLICED_LEG          15
#define OBJ_VNUM_GUTS                16
#define OBJ_VNUM_BRAINS              17
#define OBJ_VNUM_MUSHROOM            20
#define OBJ_VNUM_LIGHT_BALL          21
#define OBJ_VNUM_SPRING              22
#define OBJ_VNUM_BOGUS               28
#define OBJ_VNUM_BHEAD               92
#define OBJ_VNUM_BARM                93
#define OBJ_VNUM_BLEG                94
#define OBJ_VNUM_PIT               3010
#define OBJ_VNUM_SCHOOL_MACE       3700
#define OBJ_VNUM_SCHOOL_DAGGER     3701
#define OBJ_VNUM_SCHOOL_SWORD      3702
#define OBJ_VNUM_SCHOOL_VEST       3703
#define OBJ_VNUM_SCHOOL_SHIELD     3704
#define OBJ_VNUM_SCHOOL_BANNER     3716
#define OBJ_VNUM_MAP               3162

/* Hyrule progression items. */
#define OBJ_VNUM_HYRULE_SILVER_ARROW 30218
#define HYRULE_SILVER_ARROW_LEVEL      54
#define OBJ_VNUM_HYRULE_HEROS_TUNIC  30577
#define OBJ_VNUM_HYRULE_BLUE_RING     30551   /* the ring shop's; Ganon's 30578 is gone */
/* One of each may be worn: the Red and Blue Rings' wards stack with each
   other, so a second of the same would be a free extra ward. */
#define IS_UNIQUE_RING_VNUM(v)  ( (v) == OBJ_VNUM_HYRULE_RED_RING \
                              || (v) == OBJ_VNUM_HYRULE_BLUE_RING )
#define OBJ_VNUM_HYRULE_RED_RING      30579
#define OBJ_VNUM_HYRULE_MIRROR_SHIELD 30580
#define OBJ_VNUM_HYRULE_PEGASUS_BOOTS 30581
/* The Master Sword: Ganon carries it, and it hastens whoever wields it
   through an F record on the object (see load_objects). */
#define OBJ_VNUM_HYRULE_MASTER_SWORD  30200
/* The Triforce (shown as just that), made with COMBINE TRIFORCE from the nine pieces
   (do_combine in act_info.c). It is a light, and worn
   in the light slot it gives the sight of a level TRIFORCE_SIGHT_LEVEL
   character with HOLYLIGHT on -- see triforce_sight() in handler.c. */
#define OBJ_VNUM_HYRULE_TRIFORCE      30286
#define TRIFORCE_SIGHT_LEVEL          59
/* What a Hyrule enemy can leave in its corpse (make_corpse in fight.c).
   Each is one object per level band, at FIRST + band - 1, and
   scripts/build_hyrule_area.py writes them at the same vnums. */
#define OBJ_VNUM_HYRULE_HEART_FIRST   30600
#define OBJ_VNUM_HYRULE_FAIRY_FIRST   30610
#define OBJ_VNUM_HYRULE_CLOCK_FIRST   30620
/* Each dungeon's guardian carries its key (Ganon's is the Golden Key);
   the key opens the treasure room behind the guardian and the chest in
   it. The chests are relocked and refilled at every area reset, players
   or no players (reset_area in db.c), and the keys do not crumble in the
   corpse the way an ordinary key does (make_corpse in fight.c). */
#define OBJ_VNUM_HYRULE_BOSS_KEY_FIRST 30630
#define OBJ_VNUM_HYRULE_BOSS_KEY_LAST  30637
#define OBJ_VNUM_HYRULE_GOLDEN_KEY     30243
#define OBJ_VNUM_HYRULE_CHEST_FIRST    30640
#define OBJ_VNUM_HYRULE_CHEST_LAST     30648
#define IS_HYRULE_BOSS_KEY(vnum) \
    ( ( (vnum) >= OBJ_VNUM_HYRULE_BOSS_KEY_FIRST \
     && (vnum) <= OBJ_VNUM_HYRULE_BOSS_KEY_LAST ) \
   || (vnum) == OBJ_VNUM_HYRULE_GOLDEN_KEY )
#define IS_HYRULE_CHEST(vnum) \
    ( (vnum) >= OBJ_VNUM_HYRULE_CHEST_FIRST \
   && (vnum) <= OBJ_VNUM_HYRULE_CHEST_LAST )

/* Hyrule as a whole: its rooms, its overworld screens, and its people
   (scripts/build_hyrule_area.py writes the people from the npcs table of
   data/hyrule_mob_prose.json; is_hyrule_bystander() in fight.c keeps every
   one of them out of every fight). */
#define IS_HYRULE_ROOM_VNUM(vnum)  ( (vnum) >= 30200 && (vnum) <= 30799 )
#define HYRULE_OVERWORLD_FIRST     30200
#define HYRULE_OVERWORLD_LAST      30327
#define HYRULE_POTION_SHOP_FIRST   30692
#define HYRULE_POTION_SHOP_LAST    30698
/* The door-repair caves (act_move.c charges on the way in) and the
   money-making game (do_gamble); LIST in each says so (hyrule.c). */
#define HYRULE_REPAIR_ROOM_FIRST   30700
#define HYRULE_REPAIR_ROOM_LAST    30708
#define HYRULE_DOOR_REPAIR_GOLD    20
#define HYRULE_GAMBLE_LOW          30710
#define HYRULE_GAMBLE_HIGH         30714
#define HYRULE_GAMBLE_STAKE        40
#define HYRULE_NPC_FIRST           30346
#define HYRULE_NPC_LAST            30449
#define HYRULE_ZELDA_VNUM          30338
#define HYRULE_PIECE_VNUM(level)   ( 30399 + (level) )
/* Ganon's finishing phase, in his hyrule_state: set by reform_hyrule_ganon
   alone. It was AFF2_NO_RECOVER, which NERVE DAMAGE and NIGHTMARE also
   lay, so either put him at full health straight into the phase the
   Silver Arrow finishes (review, 2026-11-10: confirmed live). */
#define HYRULE_GANON_STUNNED       1
#ifndef HYRULE_GANON_VNUM
#define HYRULE_GANON_VNUM       30225
#endif
#define HYRULE_PIECE_FIRST_VNUM    30400
#define HYRULE_PIECE_LAST_VNUM     30408
/* Enemies are generated once per kind per band at TIER + kind * 10 +
   band - 1; a kind is named by the catalog record it used to be. */
#define HYRULE_TIER_FIRST_VNUM     31000
#define HYRULE_TIER_LAST_VNUM      32459
#define HYRULE_KIND_FROM_TIER(vnum) ( 30200 + ( (vnum) - HYRULE_TIER_FIRST_VNUM ) / 10 )
#define HYRULE_KIND_KEESE          30211
#define HYRULE_KIND_GIBDO          30219
#define HYRULE_KIND_GEL            30300
#define HYRULE_KIND_POLS_VOICE     30308
#define HYRULE_KIND_DIGDOGGER      30309
#define HYRULE_DODONGO_VNUM        30218
/* Bombs a Dodongo swallows to die (owner, 2026-11-12: four, a quarter of
   its health each; it was two at a half). Counted in its hyrule_state. */
#define HYRULE_DODONGO_BOMBS       4
#define HYRULE_KIND_PATRA          30318
#define HYRULE_KIND_BUBBLE         30304
#define HYRULE_KIND_BLADE_TRAP     30337
#define HYRULE_PATRA_EYES          8

/* A dungeon's map and compass: ITEM_MAP with this in value[0] and the
   dungeon's level in value[4] (hyrule.c draws and points them). */
#define HYRULE_DUNGEON_MAP         90
#define HYRULE_DUNGEON_COMPASS     91
/* An area's map (maps.c): ITEM_MAP with this in value[0] and a room of
   the area it shows in value[1]. Never 0: save.c drops an ITEM_MAP whose
   value[0] is 0. */
#define MAP_ITEM_AREA              92
#define MAP_ITEM_MARAUDER          93   /* marauder.c: immortal prize local map */
#define OBJ_VNUM_AREA_MAP          96   /* limbo.are: the one prototype */
#define OBJ_VNUM_ENDLESS_WATER   3093   /* limbo.are: endless water jug */
#define OBJ_VNUM_ENDLESS_SNACK   3094   /* limbo.are: endless snack pack */
#define OBJ_VNUM_MARAUDER_MAP   20307   /* quest1.are: the Marauder's Map */
#define OBJ_VNUM_EXTENSION_BAG  20308   /* quest1.are: Hermione's beaded handbag */
#define OBJ_VNUM_TRIAL_ENVELOPE 20309   /* quest1.are: owl-delivered hint envelope */

/* What the caves, the shops and the chests hold, and what hyrule.c gives
   each its use. */
#define OBJ_VNUM_HYRULE_WOODEN_SWORD      30219
#define OBJ_VNUM_HYRULE_BOW               30222
#define OBJ_VNUM_HYRULE_BOOMERANG         30232
#define OBJ_VNUM_HYRULE_MAGICAL_ROD       30245
#define OBJ_VNUM_HYRULE_WHITE_SWORD       30251
#define OBJ_VNUM_HYRULE_POWER_BRACELET    30276
#define OBJ_VNUM_HYRULE_MAGICAL_BOOMERANG 30410
#define OBJ_VNUM_HYRULE_RECORDER          30413
#define OBJ_VNUM_HYRULE_RED_CANDLE        30414
#define OBJ_VNUM_HYRULE_MAGIC_BOOK        30415
#define OBJ_VNUM_HYRULE_LETTER            30500
#define OBJ_VNUM_HYRULE_HEART_CONTAINER   30501
#define OBJ_VNUM_HYRULE_ARROWS            30543
#define HYRULE_SMALL_KEY                  30227
#define OBJ_VNUM_HYRULE_SHOP_KEY          30545
#define OBJ_VNUM_HYRULE_SHOP_KEY_CHEAP    30550
#define OBJ_VNUM_HYRULE_BLUE_POTION       30553
#define OBJ_VNUM_HYRULE_RED_POTION        30554
#define OBJ_VNUM_HYRULE_MAGICAL_SWORD     30649
#define OBJ_VNUM_HYRULE_BOMBS             30695
#define OBJ_VNUM_HYRULE_BOMB_BAG          30696
#define IS_HYRULE_MAGICAL_SHIELD(vnum) \
    ( (vnum) == 30541 || (vnum) == 30544 || (vnum) == 30547 )
/* Each guardian's drop table: five pieces at FIRST + (level - 1) * 5. */
#define OBJ_VNUM_HYRULE_BOSS_DROP_FIRST   30650
#define HYRULE_BOSS_DROPS_PER_GUARDIAN    5
#define HYRULE_BOSS_DROPS_PER_KILL        3
/* The rest of each guardian's table, a piece for every other armour slot
   (scripts/build_hyrule_area.py, BOSS_EXTRA_DROPS): a second block,
   HYRULE_BOSS_EXTRA_STRIDE vnums to a guardian. */
#define OBJ_VNUM_HYRULE_BOSS_EXTRA_FIRST  30700
#define HYRULE_BOSS_EXTRA_STRIDE          7

/* One row of Hyrule's dungeon order, hyrule_progress_gate in act_move.c:
   where the dungeon is, and what its two gates ask for. The maps and
   compasses (hyrule.c) read the same rows. */
typedef struct hyrule_dungeon_gate
{
    int         level;
    int         first_room;
    int         last_room;
    int         entrance;
    int         boss_room;
    int         goal_room;
    int         entry_need;     /* 0: nothing */
    const char *entry_refusal;
    int         boss_need;      /* 0: nothing */
    int         boss_also;      /* another object that will do, or 0 */
    const char *boss_refusal;
} HYRULE_DUNGEON_GATE;

/* An ordinary bag, which MIRROR RESTORE renames and enlarges for the
   kit it is handing back. */
#define OBJ_VNUM_MIRROR_PACK       3032

/* Player-bound automatic quest recovery tokens (mountain.are). */
#define OBJ_VNUM_QUEST_TOKEN_FIRST 25038
#define OBJ_VNUM_QUEST_TOKEN_LAST  25043

/* Seasonal event drop items (seasonal.are) */
#define OBJ_VNUM_SEASONAL_CANDY    29900  /* Hallows End trick-or-treat candy */
#define OBJ_VNUM_SEASONAL_GIFT     29901  /* Winter Veil wrapped gift */

/* Seasonal event boss mobs (seasonal.are) */
#define MOB_VNUM_EVENT_HORSEMAN    29910  /* Hallows End: the Headless Horseman */
#define MOB_VNUM_EVENT_FATHER      29911  /* Winter Veil: Father Winter */
#define MOB_VNUM_BLACK_MARKET      29940  /* the wandering black market dealer */
#define MOB_VNUM_PSIONIC_PROJECTION 7550  /* what PROJECT walks through distant rooms */
#define MOB_VNUM_TREASURE_GOBLIN   29941  /* the treasure goblin (goblin.c) */
#define MOB_VNUM_CARTOGRAPHER      29942  /* the wandering cartographer (maps.c) */

/* Seasonal event boss drop items (seasonal.are) */
#define OBJ_VNUM_HORSEMAN_REAPER   29920  /* the Headless Horseman's Reaper (weapon) */
#define OBJ_VNUM_HORSEMAN_HELM     29921  /* the Horseman's cursed helm */
#define OBJ_VNUM_WINTER_HAMMER     29922  /* Frostbite (Winter Veil weapon) */
#define OBJ_VNUM_WINTER_MANTLE     29923  /* the Winter Veil mantle */
#define OBJ_VNUM_PUMPKIN_CHARM     29924  /* a pumpkin-lantern charm */
#define OBJ_VNUM_SNOWFLAKE_PEND    29925  /* a snowflake pendant */
#define OBJ_VNUM_HORSEMAN_CAKE     29926  /* Horseman's training cake */
#define OBJ_VNUM_WINTER_CAKE       29927  /* Winter Veil yule log (training cake) */

/* Seasonal vendor mobs */
#define MOB_VNUM_VENDOR_HALLOWEEN  29930  /* Madame Hexley the Hallows End merchant */
#define MOB_VNUM_VENDOR_WINTER     29931  /* Tinsel the Winter Veil gift elf */

/* Seasonal vendor shop items */
#define OBJ_VNUM_JACK_O_MASK       29928  /* a grinning jack-o-lantern mask */
#define OBJ_VNUM_ELF_HAT           29929  /* a jaunty elf hat */
#define OBJ_VNUM_CANDY_CORN        29932  /* a bag of candy corn */
#define OBJ_VNUM_SPICED_CIDER      29933  /* a cup of hot spiced cider */

/* The holiday fairs (holidays.are, holiday.c). */
#define MOB_VNUM_VENDOR_LUNAR        29800
#define MOB_VNUM_VENDOR_LOVE         29801
#define MOB_VNUM_VENDOR_STPATRICK    29802
#define MOB_VNUM_VENDOR_NOBLEGARDEN  29803
#define MOB_VNUM_VENDOR_CHILDREN     29804
#define MOB_VNUM_VENDOR_MIDSUMMER    29805
#define MOB_VNUM_VENDOR_PIRATES      29806
#define MOB_VNUM_VENDOR_BREWFEST     29807
#define MOB_VNUM_VENDOR_DEADDAY      29808
#define MOB_VNUM_VENDOR_PILGRIM      29809
#define OBJ_VNUM_DECOR_LUNAR         29810
#define OBJ_VNUM_DECOR_LOVE          29811
#define OBJ_VNUM_DECOR_STPATRICK     29812
#define OBJ_VNUM_DECOR_NOBLEGARDEN   29813
#define OBJ_VNUM_DECOR_CHILDREN      29814
#define OBJ_VNUM_DECOR_MIDSUMMER     29815
#define OBJ_VNUM_DECOR_PIRATES       29816
#define OBJ_VNUM_DECOR_BREWFEST      29817
#define OBJ_VNUM_DECOR_DEADDAY       29818
#define OBJ_VNUM_DECOR_PILGRIM       29819
#define OBJ_VNUM_RED_ENVELOPE        29820
#define OBJ_VNUM_CANDY_HEART         29821
#define OBJ_VNUM_FOUR_LEAF_CLOVER    29822
#define OBJ_VNUM_PAINTED_EGG         29823
#define OBJ_VNUM_LOLLIPOP            29824
#define OBJ_VNUM_FIREWORK            29825
#define OBJ_VNUM_GROG                29826
#define OBJ_VNUM_AUTUMN_ALE          29827
#define OBJ_VNUM_SUGAR_SKULL         29828
#define OBJ_VNUM_PUMPKIN_PIE         29829
#define OBJ_VNUM_PAPER_LANTERN       29830
#define OBJ_VNUM_RICE_CAKE           29831
#define OBJ_VNUM_RED_ROSE            29832
#define OBJ_VNUM_CHOCOLATES          29833
#define OBJ_VNUM_HEART_LOCKET        29834
#define OBJ_VNUM_GREEN_HAT           29835
#define OBJ_VNUM_GREEN_STOUT         29836
#define OBJ_VNUM_BUNNY_EARS          29837
#define OBJ_VNUM_CHOCOLATE_RABBIT    29838
#define OBJ_VNUM_SPINNING_TOP        29839
#define OBJ_VNUM_PAPER_KITE          29840
#define OBJ_VNUM_FLOWER_CROWN        29841
#define OBJ_VNUM_TRICORN             29842
#define OBJ_VNUM_STEIN               29843
#define OBJ_VNUM_PRETZEL             29844
#define OBJ_VNUM_MARIGOLDS           29845
#define OBJ_VNUM_SKULL_MASK          29846
#define OBJ_VNUM_PILGRIM_HAT         29847
#define OBJ_VNUM_ROAST_TURKEY        29848

/* Spawn room for seasonal event bosses and vendors: Dresden Oak Tree Square */
#define EVENT_BOSS_SPAWN_ROOM      2401
#define VENDOR_SPAWN_ROOM          2401   /* same square as bosses */

/* Item types. */
#define ITEM_LIGHT                    1
#define ITEM_SCROLL                   2
#define ITEM_WAND                     3
#define ITEM_STAFF                    4
#define ITEM_WEAPON                   5
#define ITEM_TREASURE                 8
#define ITEM_ARMOR                    9
#define ITEM_POTION                  10
#define ITEM_CLOTHING                11
#define ITEM_FURNITURE               12
#define ITEM_TRASH                   13
#define ITEM_CONTAINER               15
#define ITEM_DRINK_CON               17
#define ITEM_KEY                     18
#define ITEM_FOOD                    19
#define ITEM_MONEY                   20
#define ITEM_BOAT                    22
#define ITEM_CORPSE_NPC              23
#define ITEM_CORPSE_PC               24
#define ITEM_FOUNTAIN                25
#define ITEM_PILL                    26
#define ITEM_PROTECT                 27
#define ITEM_MAP                     28
#define ITEM_SCUBA_GEAR              29
#define ITEM_PORTAL                  30
#define ITEM_MANIPULATION            31
#define ITEM_CASTLE_RELIC            32
#define ITEM_SADDLE                  33
#define ITEM_HERB                    34
#define ITEM_SPELL_COMPONENT         35
#define ITEM_SOUL_CONTAINER          36
#define ITEM_ACTION                  37
#define ITEM_CAKE                    38

/* Extra flags. */
#define ITEM_GLOW               (A)
#define ITEM_HUM                (B)
#define ITEM_DARK               (C)
#define ITEM_LOCK               (D)
#define ITEM_EVIL               (E)
#define ITEM_INVIS              (F)
#define ITEM_MAGIC              (G)
#define ITEM_NODROP             (H)
#define ITEM_BLESS              (I)
#define ITEM_ANTI_GOOD          (J)
#define ITEM_ANTI_EVIL          (K)
#define ITEM_ANTI_NEUTRAL       (L)
#define ITEM_NOREMOVE           (M)
#define ITEM_INVENTORY          (N)
#define ITEM_NOPURGE            (O)
#define ITEM_ROT_DEATH          (P)
#define ITEM_VIS_DEATH          (Q)
#define ITEM_METAL              (R)
#define ITEM_BOUNCE             (S)
#define ITEM_TPORT              (T)
#define ITEM_NOIDENTIFY         (U)
#define ITEM_NOLOCATE           (V)
#define ITEM_RACE_RESTRICTED    (W)
#define ITEM_ADD_AFFECT         (X)
#define ITEM_EMBALMED           (Y)
#define ITEM_FLAGS2             (Z)
#define ITEM_DAMAGED            (aa)
#define ITEM_HEATED             (bb)

/* Condition a dent, a heat or an etch takes off armour, so REPAIR sees
   the filed-down values it puts back. Never below 1: zero with no
   ITEM_DAMAGED is not a state the rest of the game expects. */
#define REPAIR_DENT_WEAR        10
#define ARMOR_LOST_MAX          1000    /* a ledger value's ceiling */

/* Second group of extra flags */
#define ITEM2_HUMAN_ONLY        (A)
#define ITEM2_ELF_ONLY          (B)
#define ITEM2_DWARF_ONLY        (C)
#define ITEM2_HALFLING_ONLY     (D)
#define ITEM2_SAURIAN_ONLY      (E)
#define ITEM2_ADD_INVIS         (F)
#define ITEM2_ADD_DETECT_INVIS  (G)
#define ITEM2_ADD_FLY           (H)
#define ITEM2_NO_CAN_SEE        (I)
#define ITEM2_NOSTEAL           (J)
#define ITEM2_NO_TPORT          (K)

/* Wear flags. */
#define ITEM_TAKE               (A)
#define ITEM_WEAR_FINGER        (B)
#define ITEM_WEAR_NECK          (C)
#define ITEM_WEAR_BODY          (D)
#define ITEM_WEAR_HEAD          (E)
#define ITEM_WEAR_LEGS          (F)
#define ITEM_WEAR_FEET          (G)
#define ITEM_WEAR_HANDS         (H)
#define ITEM_WEAR_ARMS          (I)
#define ITEM_WEAR_SHIELD        (J)
#define ITEM_WEAR_ABOUT         (K)
#define ITEM_WEAR_WAIST         (L)
#define ITEM_WEAR_WRIST         (M)
#define ITEM_WIELD              (N)
#define ITEM_HOLD               (O)
#define ITEM_TWO_HANDS          (P)

/* weapon class */
#define WEAPON_EXOTIC           0
#define WEAPON_SWORD            1
#define WEAPON_DAGGER           2
#define WEAPON_SPEAR            3
#define WEAPON_MACE             4
#define WEAPON_AXE              5
#define WEAPON_FLAIL            6
#define WEAPON_WHIP             7
#define WEAPON_POLEARM          8
#define WEAPON_BOW              9

/* weapon types */
#define WEAPON_FLAMING          (A)
#define WEAPON_FROST            (B)
#define WEAPON_VAMPIRIC         (C)
#define WEAPON_SHARP            (D)
#define WEAPON_VORPAL           (E)
#define WEAPON_TWO_HANDS        (F)

/* Apply types (for affects). */
#define APPLY_NONE                    0
#define APPLY_STR                     1
#define APPLY_DEX                     2
#define APPLY_INT                     3
#define APPLY_WIS                     4
#define APPLY_CON                     5
#define APPLY_SEX                     6
#define APPLY_CLASS                   7
#define APPLY_LEVEL                   8
#define APPLY_AGE                     9
#define APPLY_HEIGHT                 10
#define APPLY_WEIGHT                 11
#define APPLY_MANA                   12
#define APPLY_HIT                    13
#define APPLY_MOVE                   14
#define APPLY_GOLD                   15
#define APPLY_EXP                    16
#define APPLY_AC                     17
#define APPLY_HITROLL                18
#define APPLY_DAMROLL                19
#define APPLY_SAVING_PARA            20
#define APPLY_SAVING_ROD             21
#define APPLY_SAVING_PETRI           22
#define APPLY_SAVING_BREATH          23
#define APPLY_SAVING_SPELL           24
#define APPLY_IMMUNITY               25  /* modifier = IMM_* flag bit to grant */
#define APPLY_LCK                    26  /* luck, the sixth stat */

/* Values for containers */
#define CONT_CLOSEABLE                1
#define CONT_PICKPROOF                2
#define CONT_CLOSED                   4
#define CONT_LOCKED                   8
#define CONT_TRAPPED                 16
#define CONT_BOTTOMLESS              32  /* Undetectable Extension Charm */
#define EXTENSION_BAG_MAX_ITEMS   10000

/* Well known room virtual numbers. */
#define ROOM_VNUM_LIMBO               2
#define ROOM_VNUM_HP_TRIAL           71  /* limbo.are: Chamber of Enchantments */
#define ROOM_VNUM_DEATH            4216
#define ROOM_VNUM_CHAT             9960
#define ROOM_VNUM_TEMPLE           4207

/*
 * How long a character must wait between moving their recall point.
 *
 * Recall itself is free and repeatable, so the point a character chooses
 * is a standing shortcut to one room. The wait is what stops it being a
 * teleport network: you may keep one favourite place, not hop between
 * them. Putting it back to the Temple is always allowed, so nobody can
 * strand themselves somewhere they cannot find again.
 */
#define RECALL_MOVE_COOLDOWN       (30 * 60)
#define ROOM_VNUM_ALTAR            4208
#define ROOM_VNUM_OAK_TOP          2414   /* one climb below Questor Thews */

/*
 * The stash: storage that outlives a reboot, kept at the altar one step
 * west of where RECALL lands. Items go in from anywhere in the world and
 * come out only here, so it stores loot without becoming a way to carry
 * it.
 *
 * Slots are bought rather than given. Fifty to begin with, twenty-five
 * at a time after that, and the price is the square of the purchase
 * number -- so the first is pocket change and the last is a goal. Going
 * the whole way costs 527,250 gold, which against the coin a level 50
 * mobile carries is something over four hundred kills.
 */
#define STASH_ROOM_VNUM      ROOM_VNUM_ALTAR
#define STASH_SLOTS_START    50
#define STASH_SLOTS_STEP     25
#define STASH_SLOTS_MAX      500
#define STASH_UPGRADE_GOLD   250L

/*
 * Two characters share a stash when each has named the other. One list
 * per character and no separate pending state: the offer is the entry,
 * and the link is live when it is answered. Proving you can log in as
 * both is the proof of ownership, which is stronger than a password
 * typed into a command -- that would cross plain Telnet in clear, land
 * in the log and in the player's own scrollback, and be a password
 * oracle at MUD speed.
 */
#define STASH_MAX_LINKS      8
#define ROOM_VNUM_SCHOOL           3700
#define ROOM_VNUM_JAIL             3
#define ROOM_VNUM_BANK          9621

/* Room flags. */
#define ROOM_DARK               (A)
#define ROOM_JAIL               (B)
#define ROOM_NO_MOB             (C)
#define ROOM_INDOORS            (D)
#define ROOM_RIVER              (E)
#define ROOM_TELEPORT           (F)
#define ROOM_CULT_ENTRANCE      (G)
#define ROOM_AFFECTED_BY        (H)
#define ROOM_DT                 (I)
#define ROOM_PRIVATE            (J)
#define ROOM_SAFE               (K)
#define ROOM_SOLITARY           (L)
#define ROOM_PET_SHOP           (M)
#define ROOM_NO_RECALL          (N)
#define ROOM_IMP_ONLY           (O)
#define ROOM_GODS_ONLY          (P)
#define ROOM_HEROES_ONLY        (Q)
#define ROOM_NEWBIES_ONLY       (R)
#define ROOM_LAW                (S)
#define ROOM_HP_REGEN           (T)
#define ROOM_MANA_REGEN         (U)
#define ROOM_ARENA              (V)
#define ROOM_CASTLE_JOIN        (W)
#define ROOM_SILENT             (X)
#define ROOM_BFS_MARK           (Y)
#define ROOM_FLAGS2             (Z)

#define ROOM2_NO_TPORT          (A)
/* Lit whatever the sky is doing.  For places that are outdoors in the
   fiction but should never go black on the player -- an overworld map,
   a permanently torchlit courtyard.  ROOM_DARK still wins. */
#define ROOM2_ALWAYS_LIT        (B)
#define ROOM2_BANK              (C)

/* Directions. */
#define DIR_NORTH                     0
#define DIR_EAST                      1
#define DIR_SOUTH                     2
#define DIR_WEST                      3
#define DIR_UP                        4
#define DIR_DOWN                      5
#define DIR_NORTHEAST                 6
#define DIR_NORTHWEST                 7
#define DIR_SOUTHEAST                 8
#define DIR_SOUTHWEST                 9

/* Exit flags. */
#define EX_ISDOOR                     (A)
#define EX_CLOSED                     (B)
#define EX_LOCKED                     (C)
#define EX_PICKPROOF                  (F)
#define EX_WIZLOCKED                  (G)
#define EX_SECRET                     (H)
#define EX_TRAPPED                    (I)

/* Sector types. */
#define SECT_INSIDE                   0
#define SECT_CITY                     1
#define SECT_FIELD                    2
#define SECT_FOREST                   3
#define SECT_HILLS                    4
#define SECT_MOUNTAIN                 5
#define SECT_WATER_SWIM               6
#define SECT_WATER_NOSWIM             7
#define SECT_UNDER_WATER              8
#define SECT_AIR                      9
#define SECT_DESERT                  10
#define SECT_UNDERGROUND             11
#define SECT_MAX                     12

/* Equipment wear locations. */
#define WEAR_NONE                    -1
#define WEAR_LIGHT                    0
#define WEAR_FINGER_L                 1
#define WEAR_FINGER_R                 2
#define WEAR_NECK_1                   3
#define WEAR_NECK_2                   4
#define WEAR_BODY                     5
#define WEAR_HEAD                     6
#define WEAR_LEGS                     7
#define WEAR_FEET                     8
#define WEAR_HANDS                    9
#define WEAR_ARMS                    10
#define WEAR_SHIELD                  11
#define WEAR_ABOUT                   12
#define WEAR_WAIST                   13
#define WEAR_WRIST_L                 14
#define WEAR_WRIST_R                 15
#define WEAR_WIELD                   16
#define WEAR_HOLD                    17
#define MAX_WEAR                     18

/* Room Affects Flags */
#define STINKING_CLOUD                1
#define EXTRA_DIMENSIONAL             2
#define VOLCANIC                      3
#define SHOCKER                       4
/* How many types room_aff_type[] in db.c names: 0 (none) to SHOCKER. A new
   type goes at the end, its name in that table, and this grows with it --
   load_rooms refuses a type at or past it, and the table is sized by it. */
#define ROOM_AFF_TYPES                5

/* Conditions. */
#define COND_DRUNK                    0
#define COND_FULL                     1
#define COND_THIRST                   2
#define HERO_CONDITION               24    /* where a hero's hunger and thirst sit */

/* Starving and parched (owner, 2026-11-12): each tick a mortal spends with
   hunger or thirst at 0 takes this share of their maximum hit points,
   rising a point a tick in a row to the cap, and never below one hit
   point (hunger_thirst_tick in update.c). */
#define HUNGER_HURT_FIRST             2    /* percent, the first tick */
#define HUNGER_HURT_MAX               8
#define THIRST_HURT_FIRST             3
#define THIRST_HURT_MAX              10

/* Positions. */
#define POS_DEAD                      0
#define POS_MORTAL                    1
#define POS_INCAP                     2
#define POS_STUNNED                   3
#define POS_SLEEPING                  4
#define POS_RESTING                   5
#define POS_SITTING                   6
#define POS_FIGHTING                  7
#define POS_STANDING                  8

/* ACT bits for players. */
#define PLR_IS_NPC              (A)
#define PLR_BOUGHT_PET          (B)
#define PLR_AUTOASSIST          (C)
#define PLR_AUTOEXIT            (D)
#define PLR_AUTOLOOT            (E)
#define PLR_AUTOSAC             (F)
#define PLR_AUTOGOLD            (G)
#define PLR_AUTOSPLIT           (H)
#define PLR_SWEDISH             (I)
#define PLR_QFLAG               (J)
#define PLR_DAMAGE_NUMBERS      (K)
/* Staff invulnerability. INVULN stops anything reaching your hit
   points; ABSORB changes only how the blow reads, from ordinary
   damage you simply do not take to a visible nothing. */
#define PLR_INVULN              (L)
#define PLR_INVULN_ABSORB       (M)
#define PLR_HOLYLIGHT           (N)
#define PLR_WIZINVIS            (O)
#define PLR_CANLOOT             (P)
#define PLR_NOSUMMON            (Q)
#define PLR_NOFOLLOW            (R)
#define PLR_CASTLEHEAD          (S)
#define PLR_CLOAKED             (T)
#define PLR_AFK                 (U)
#define PLR_QUESTOR             (V)

/* penalty flags */
#define PLR_LOG                 (W)
#define PLR_DENY                (X)
#define PLR_FREEZE              (Y)
#define PLR_NOGAMBLE            (Z)     /* AQUEST GAMBLE NEVER (2026-11-13) */
#define PLR_WANTED              (aa)
#define PLR_TRAITOR             (bb)
#define PLR_WARNED              (cc)
#define PLR_JAILED              (dd)
#define PLR_EXCON               (ee)
#define PLR_STASIS              (ff)    /* locked in room, can talk but not move */

/* COMM flags */
#define COMM_QUIET              (A)
#define COMM_DEAF               (B)
#define COMM_NOWIZ              (C)
#define COMM_NOGRATZ            (D)
#define COMM_NOGOSSIP           (E)
#define COMM_NOQUESTION         (F)
#define COMM_NOMUSIC            (G)
#define COMM_NOCASTLE           (H)
#define COMM_NOHERO             (I)
#define COMM_NOINFO             (J)
#define COMM_NOWIZINFO          (K)
#define COMM_COMPACT            (L)
#define COMM_BRIEF              (M)
#define COMM_PROMPT             (N)
#define COMM_COMBINE            (O)
#define COMM_TELNET_GA          (P)     /* unused; kept so old files read the same */
#define COMM_NOCGOS             (Q)
#define COMM_NOGOD              (R)
#define COMM_TELLOFF            (S)     /* unused; kept so old files read the same */
#define COMM_NOEMOTE            (T)
#define COMM_NOSHOUT            (U)
#define COMM_NOTELL             (V)
#define COMM_NOCHANNELS         (W)
#define COMM_WHINE              (X)
#define COMM_NONOTE             (Y)
#define COMM_NORMUD             (Z)     /* unused; kept so old files read the same */
#define COMM_NOTITLE            (aa)
#define COMM_NOBEEP             (bb)
#define COMM_MUTE               (cc)
#define COMM_NOSOUND            (dd)    /* no Client.Media sounds (SOUND OFF) */
/* Staff shout ban (NOSHOUT, MUTE).  COMM_NOSHOUT is the player's own
   "shouts off" (SHOUT typed alone); the two were one bit, so a banned
   player lifted the ban by typing SHOUT. */
#define COMM_SHOUTBAN           (ee)

/* Whether a staff restriction bars this: the bit itself, or MUTE. MUTE is
   COMM_MUTE alone and refuses everything the separate restrictions do
   (NOCHANNELS, NOTELL, the shout ban, NOEMOTE), so MUTE and UNMUTE never
   touch a restriction staff set on its own (review, 2026-12-01). */
#define COMM_BARRED(ch, bit)    ( IS_SET((ch)->comm, (bit)) \
                               || IS_SET((ch)->comm, COMM_MUTE) )

#define IS_QUESTOR(ch)          (IS_SET((ch)->act, PLR_QUESTOR ) )

/* Prototype for mob action data. */
struct mob_action_data
{
    MOB_ACTION_DATA * next;
    sh_int              level;
    char * not_vict_action;
    char * vict_action;
};

/* Wear actions for objects */
struct obj_action_data
{
    OBJ_ACTION_DATA * next;
    char * not_vict_action;
    char * vict_action;
};

/* Prototype for a mob. */
struct  mob_index_data
{
    MOB_INDEX_DATA * next;
    SPEC_FUN * spec_fun;
    SHOP_DATA * pShop;
    MOB_ACTION_DATA * action;
    int                 vnum;
    bool                new_format;
    int                 count;      /* int: instances in the world, which grow */
    int                 killed;     /* int: counts every death since boot */
    char * player_name;
    char * short_descr;
    char * long_descr;
    char * description;
    long                act;
    long                act2;
    long                affected_by;
    long                affected_by2;
    sh_int              alignment;
    sh_int              level;
    sh_int              hitroll;
    int                 hit[3];     /* int: a boss's bonus can top 32,767 */
    sh_int              mana[3];
    sh_int              damage[3];
    sh_int              ac[4];
    sh_int              dam_type;
    long                off_flags;
    long                off_flags2;
    long                imm_flags;
    long                imm_flags2;
    long                res_flags;
    long                res_flags2;
    long                vuln_flags;
    long                vuln_flags2;
    sh_int              start_pos;
    sh_int              default_pos;
    sh_int              sex;
    sh_int              race;
    long                new_platinum;
    long                new_gold;
    long                new_silver;
    long                new_copper;
    /* The coin figure the area file gave, kept so a saved area writes back
       what it read: the four piles above are derived from it, and from
       nothing at all when it is 0 (mob_index_set_wealth). */
    long                wealth;
    long                form;
    long                parts;
    sh_int              size;
    sh_int              material;
};

/* Prototype for guildmaster. */
#define MAX_TEACH       35
#define MAX_GAIN        16
struct guildmaster_type
{
    int                 vnum;
    sh_int              class;
    sh_int              guild;
    char * can_teach[MAX_TEACH];
    char * can_gain[MAX_GAIN];
};

/* One character (PC or NPC). */
#define HYRULE_STRUCK_MAX   24      /* a guardian's fighters remembered */

struct  char_data
{
    CHAR_DATA * next_free;
    /* MEM_ALIVE_CHAR from clear_char, MEM_DEAD_CHAR once handed to
       recycle.c (char_is_live). */
    unsigned int        mem_magic;
    CHAR_DATA * next_in_room;
    CHAR_DATA * master;
    CHAR_DATA * leader;
    CHAR_DATA * fighting;
    /* Each written beside its pointer by SET_CHAR_REF, SET_DESC_REF or
       SET_OBJ_REF, never by hand (tests/test_memory_serials.py). */
    MEM_REF             master_ref;
    MEM_REF             leader_ref;
    MEM_REF             fighting_ref;
    MEM_REF             hunting_ref;
    MEM_REF             reply_ref;
    MEM_REF             pet_ref;
    MEM_REF             questgiver_ref;
    MEM_REF             desc_ref;
    MEM_REF             in_object_ref;
    long                fight_began_ms; /* a mobile's encounter start, for log/progress.tsv */
    long                bounce_said_ms; /* a refused Hyrule blow last told (hyrule.c) */
    long                bounce_hint_ms; /* ... and its full hint */
    /* A mobile's side of an encounter, for log/progress.tsv: its id (the
       engage, flee, death, slain and loot rows share it), the hit points
       that came off it (never the overkill) and how many of them a pet
       or servant took, and what it took off players. Memory only. */
    long                encounter_seq;
    long                enc_id;         /* encounter.c: this one as seen (memory only) */
    long                enc_taken;
    long                enc_by_pets;
    long                enc_dealt;
    int                 enc_rounds;     /* its rounds in this encounter */
    /* An encounter is open from its engage row until an outcome row
       (slain, flee, death, fled, parted) closes it; enc_with is the
       player it was against (serial) and enc_left_ms when its fight last
       stopped, so a chase -- the mobile flees, is followed and fought
       again -- stays one encounter (progress_resume). Memory only. */
    bool                enc_open;
    long                enc_with;
    long                enc_left_ms;
    /* A Hyrule guardian's fighters, by character serial (never the
       file Id, which two characters can share), the latest
       HYRULE_STRUCK_MAX of its life (a lull in the fight forgets nobody):
       each one in the room at its death gets a key, grouped or not, late
       or not (owner, 2026-11-10). Memory only. */
    int                 hyrule_struck[HYRULE_STRUCK_MAX];
    int                 hyrule_struck_n;
    int                 enc_swings;     /* players' melee swings at it */
    int                 enc_landed;     /* ... that took hit points */
    long                enc_by_skills;  /* hit points off it by spells and skills */
    long                enc_pred_melee; /* CONSIDER's melee a round for its player at the
                                           engage, unscaled, in tenths (consider_learn_fight) */
    CHAR_DATA * hunting;
    CHAR_DATA * reply;
    CHAR_DATA * pet;
    SPEC_FUN * spec_fun;
    MOB_INDEX_DATA * pIndexData;
    DESCRIPTOR_DATA * desc;
    AFFECT_DATA * affected;
    NOTE_DATA * pnote;
    BOARD_DATA * pboard;
    OBJ_DATA * carrying;
    OBJ_DATA * in_object;
    ROOM_INDEX_DATA * in_room;
    ROOM_INDEX_DATA * was_in_room;
    int               last_room_vnum;  /* the room char_from_room last took them out of; not saved */
    PC_DATA * pcdata;
    GEN_DATA * gen_data;
    HATE_DATA * hates;
    WERE_FORM           were_shape;
    char * name;
    sh_int              id;
    sh_int              version;
    char * short_descr;
    char * long_descr;
    char * description;
    char * rreply;
    char * prompt;
    sh_int              sex;
    sh_int              class;
    sh_int              race;
    sh_int              level;
    sh_int              trust;
    int                 played;
    int                 lines;
    time_t              logon;
    time_t              last_note;
    long                last_note_seq;  /* with last_note: read up to (stamp, seq) */
    int                 timer;          /* int: a link-dead immortal's idle ticks never stop */
    int                 wait;           /* int: WAIT_STATE takes any int pulse count */
    /* int, not sh_int: a guardian with 36,000 hit points wrapped to a
       negative number at 32,767 and fell to the first blow. */
    int                 hit;
    int                 max_hit;
    int                 mana;
    int                 max_mana;
    int                 move;
    int                 max_move;
    /* What each maximum would be past the clamp (pool_max_adjust,
       handler.c): the amount the wide sum of the base and every bonus
       lies beyond the stored value, kept so taking a bonus off undoes
       exactly what putting it on did. Memory only; 0 almost always.
       Indexed by POOL_CARRY_HIT/MANA/MOVE. */
    long long           pool_carry[3];
    sh_int              battleticks;
    long                new_platinum;
    long                new_gold;
    long                new_silver;
    long                new_copper;
    long                exp;
    long                act;
    long                act2;
    long                comm;
    long                imm_flags;
    long                imm_flags2;
    long                res_flags;
    long                res_flags2;
    long                vuln_flags;
    long                vuln_flags2;
    sh_int              invis_level;
    sh_int              cloak_level;
    int                 affected_by;
    int                 affected_by2;
    sh_int              ridden;
    sh_int              position;
    sh_int              practice;
    sh_int              train;
    /* int, not sh_int (strict-warnings sweep, 2026-11-12): these are
       sums of whatever is carried, worn and cast, and every affect's
       modifier is an int, so a 16-bit field wrapped silently. */
    int                 carry_weight;
    int                 carry_number;
    int                 saving_throw;
    sh_int              alignment;
    int                 hitroll;
    int                 damroll;
    int                 armor[4];
    int                 wimpy;          /* int: a threshold of a pool (POOL_MAX) */
    sh_int              perm_stat[MAX_STATS];
    int                 mod_stat[MAX_STATS];
    long                form;
    long                parts;
    sh_int              size;
    sh_int              material;
    long                off_flags;
    long                off_flags2;
    sh_int              damage[3];
    sh_int              dam_type;
    sh_int              start_pos;
    sh_int              default_pos;
    CHAR_DATA * questgiver;
    int                 questpoints;
    sh_int              nextquest;
    sh_int              countdown;
    int                 questobj;       /* vnums: see MAX_VNUM */
    int                 questmob;
    /* Where the target was when the quest was handed out, for the
       client's quest strip. Not saved: a quest does not survive a
       logout. */
    int                 questroom;
    sh_int              queststreak;    /* consecutive complete count; resets on fail/abort */
    sh_int              questgamble_pts;/* points withheld pending double-or-nothing offer */
    bool                questrush;      /* current quest is a rush contract */
    bool                questemergency; /* current quest is an emergency */
    bool                questdaily;     /* current quest is a daily (quest.c) */
    /* A Hyrule mobile's fight state (hyrule.c): the eyes cut from a
       patra's ring, whether a digdogger has been shrunk. Not saved. */
    sh_int              hyrule_state;
    /* A dungeon creature's run, floor and role (dungeon.c DTAG); 0 for
       everything else. Not saved: a dungeon never outlives a boot. */
    int                 dungeon_tag;
    /* Dungeon events: what event a dungeon creature belongs to -- kind,
       group and affixes (dungeon_events.h DEV_MAKE); 0 for none. */
    int                 dungeon_event;
    /* A player's arrival grace in a dungeon room: aggression passes left
       before its creatures may strike first (dungeon_arrival_grace;
       owner, Dec 3, 2026). Not saved. */
    sh_int              dungeon_arrive;
};

/* Hate data */
struct hate_data
{
    long        ch;
    HATE_DATA * next;
};

/* Hunt data */
struct hunter_data
{
    CHAR_DATA   *ch;
    MEM_REF     ch_ref;         /* SET_CHAR_REF */
    int         status;
};

struct alias_data
{
    char * first;
    char * second;
};

/* Data which only PC's have. */
struct  dummy_source_data
{
    int                 dt;
    long                damage;
    int                 hits;
    int                 attempts;
    int                 best;
};

/* Dungeon Marks, the Warden's shop, REFORGE and the bounties
   (dungeon_renown.c, 2026-12-02): a character's renown, saved as one
   "DRenown" line under case 'D'. Days are current_time / 86400 (the
   dungeons' quest point day), weeks start on Monday. The bounty kinds are
   dungeon_renown.c's DB_ numbers, saved as numbers: append only. */
#define DRENOWN_BOUNTIES 4                  /* three daily, one weekly */
typedef struct dungeon_renown_data
{
    long marks;                             /* held */
    long earned, spent;                     /* in all */
    long day;                               /* the day `today` counts */
    long today;                             /* earned that day, toward the cap */
    long first_day;                         /* the day of the last first-run bonus */
    int  bounties, reforges;                /* done in all */
    int  titles;                            /* a bit a Warden's title bought */
    long bounty_day, bounty_week;           /* what the bounties were drawn for */
    int  bounty_done;                       /* a bit a bounty paid */
    int  bounty_kind[DRENOWN_BOUNTIES];
    int  bounty_goal[DRENOWN_BOUNTIES];
    int  bounty_have[DRENOWN_BOUNTIES];
    char bounty_theme[16];                  /* the weekly's theme key, if it has one */
} DUNGEON_RENOWN_DATA;

struct  pc_data
{
    PC_DATA * next;
    int                 id;     /* the file's Id: 0-65535, never unique (quest objects are bound to it) */
    /* The character's serial (save.c, 2026-11-12): saved as Serial,
       65536 to 2^30-1, unique among every file in player/ and its archive,
       given at the first login without one. What anything asking "is
       this the same character" compares -- a guardian's strikers, a
       mobile's hates, the balance feed's column -- never the Id, which
       two characters can share. */
    int                 serial;
    char * pwd;
    bool                pwd_upgraded;   /* moved to SHA-512 this login: tell them (memory) */
    bool                load_failed;    /* the file could not be read: never entered, never saved */
    char * bamfin;
    char * bamfout;
    char * trans;
    char * slay;
    char * arrive;
    char * depart;
    char * title;
    char * list_remorts;
    int                 num_remorts;
    sh_int              guild;
    sh_int              castle;
    int                 perm_hit;
    int                 perm_mana;
    int                 perm_move;
    sh_int              true_sex;
    int                 last_level;
    sh_int              psionic;
    sh_int              psionic_grant_pending;  /* PSI_GRANT_* */
    char * psionic_grant_spec;
    char * psionic_known;
    /* The black market: the stock (its id) this character last bought
       from, and the vnums bought from it -- one of each. BlackMarket,
       case 'B'. */
    long   black_market_stock;
    char * black_market_bought;
    char * changes_seen;     /* CHANGES: "id:count ...", changes.c */
    /* CHANGES BRIEF: a change read once is a one-line headline after.
       Off (CHANGES FULL, the default): the ten newest in full every
       time. Saved as ChangesBrief, case 'C'; a file without it is FULL. */
    bool   changes_brief;
    /* The big update whose login alert this character cleared (UPDATE
       CLEAR; changes.c, BIG_UPDATE_ID). Saved as UpdateSeen, case 'U'. */
    char   update_seen[BIG_UPDATE_ID_SIZE];
    /* Logins that have shown the timesofchaos.com notice (changes.c,
       WEB_NOTICE_TIMES). Saved as WebNotice, case 'W'. */
    sh_int web_notice;
    /* Logins that have shown the untrained-psionics reminder (changes.c,
       PSI_NOTICE_TIMES). Saved as PsiNotice, case 'P'. */
    sh_int psi_notice;
    /* Not saved: true when psionic_login() already granted or restored
       powers on this login, so psionic_notice_login() waits until a
       subsequent login. */
    bool   psi_login_acted;
    /* Session-only Marauder's Map awakening (marauder.c; never saved). */
    bool   marauder_awake;
    /* Session-only Harry Potter puzzle trial (hp_trial.c; never saved). */
    bool          hp_trial_active;
    int           hp_trial_stage;
    int           hp_trial_puzzle;
    int           hp_trial_misses;
    bool          hp_trial_owl_sent;
    int           hp_trial_return_vnum;
    /* Feature-discovery hints (changes.c): which helpful commands/features
       the player has used and which one-time hints they have already seen.
       Saved as FeatUsed, FeatHint, HintsOff. */
    bool          hints_off;
    unsigned long feats_used;
    unsigned long feats_hinted;
    time_t        last_hint_at;
    /* First-login welcome pending for a website-created character (NEWBIE INFO
       + Mudlet notice). Saved as WebWelcome 1 until shown once, case 'W'. */
    bool web_welcome;
    /* Not saved: a tell scrollback for the length of the session. */
    char * tell_history [TELL_HISTORY_LINES];
    time_t              tell_history_when [TELL_HISTORY_LINES];
    sh_int              tell_history_next;
    sh_int              tell_history_held;
    sh_int              condition       [3];
    /* Not saved: how many ticks in a row hunger (COND_FULL) and thirst
       have stood at 0 and hurt, which is how hard they hurt
       (hunger_thirst_tick in update.c). */
    int                 starving_ticks;
    int                 parched_ticks;
    sh_int              learned         [MAX_SKILL];
    /* The immortal full kit's snapshot (LEVEL_FULL_KIT): kit_raised[sn]
       when grant_full_kit raised sn, kit_prior[sn] what it was before.
       Saved as KitSk <prior> '<skill>', and kit_version as KitVer (case
       'K'); full_kit_revoke (abilities.c) puts each back. */
    bool                kit_raised      [MAX_SKILL];
    sh_int              kit_prior       [MAX_SKILL];
    int                 kit_version;
    /* A skill staff gave with SET SKILL (legacy.c, skill_granted): usable
       whatever the class, guild or race. Saved as Grant '<skill>'. */
    bool                granted         [MAX_SKILL];
    bool                group_known     [MAX_GROUP];
    ALIAS_DATA          alias           [MAX_ALIASES];
    sh_int              points;
    sh_int              mounted;
    bool                confirm_delete;
    bool                confirm_pkill;
    bool                has_saved;
    bool                confirm_unsaved_quit;
    bool                on_quest;
    int                 questor         [10];
    long                quest_pause;
    sh_int              pk_state;
    /* A DUEL under way (act_wiz.c, owner 2026-12-01): the other duellist's
       name, "" when none -- a name, not a pointer, so nothing dangles.
       Never saved. DUEL leaves pk_state alone: duel_pair lets the two,
       and only they, fight each other (is_safe, is_safe_spell, KILL,
       MURDER, check_killer). */
    char                duel_with       [32];
    /* A jail sentence (jail.c), while PLR_JAILED is set: jw_timer is the
       absolute release time, or JAIL_INDEFINITE until staff release
       them; 0 when free. Saved as Jw_Timer and JailInfo, case 'J'. */
    long                jw_timer;
    long                jail_since;     /* when this sentence began */
    int                 jail_added;     /* JAIL_ADDED_*: what it imposed */
    char                jail_by[16];    /* who set the current term */
    time_t              jail_retry_at;  /* memory: a failed release's retry */
    bool                jail_info_read; /* memory: JailInfo was in the file */
    /* WARN turned PLR_LOG on (it was off): lifting the warning lifts it,
       and nothing else does. LOG <name> during the warning makes the LOG
       staff's. Saved as WarnLog while PLR_WARNED, case 'W'. */
    bool                warn_log;
    bool                warn_log_read;  /* memory: WarnLog was in the file */
    sh_int              lmb_timer;
    sh_int              col_table[32];
    bool                color;
    long                bank;
    long                dcount;
    char * ignore;              /* IGNORE: capitalised names, one space apart */
    char * afk_msg;             /* optional message shown to tellers while AFK */
    /* Auto-AFK (act_comm.c): when the player last typed a command unlike
       their last AFK_RECENT ones -- a client re-sending the same few
       commands to stay connected does not count -- the hashes of those,
       and whether the game, not the player, set PLR_AFK. */
    time_t played_at;
    unsigned long afk_recent[AFK_RECENT];
    bool auto_afk;
    /* Counts each act of play -- a new command, or a step the player's own
       command took into another room. Something waiting to see whether
       they answered (the giant turkey) compares it, not the clock. */
    unsigned long afk_activity;
    /* WIMPY AFK (owner, 2026-11-30): what an AFK player does the moment
       something attacks them -- AFK_ESCAPE_FLEE or _RECALL, 0 for
       nothing. Saved ("WimpAfk"). */
    int afk_escape;
    long                pkills_given;
    long                pkills_received;
    time_t              achievement_earned[MAX_ACHIEVEMENTS];
    long                achievement_mob_kills;
    long                achievement_quests_completed;
    long                achievement_deaths;
    unsigned long       achievement_hyrule_dungeons;
    unsigned long       achievement_hyrule_maps;
    unsigned long       achievement_hyrule_compasses;
    unsigned long       achievement_triforce_shards;
    /* The 2026-10-25 expansion: counters and distinct-identity sets,
       saved by name (AchCount, AchSet) and kept across remorts. The
       sets are heap arrays, sorted, freed with the character. */
    long                achievement_counter[ACH_CTR_COUNT];
    long *              achievement_set[ACH_SET_COUNT];
    int                 achievement_set_len[ACH_SET_COUNT];
    int                 achievement_set_cap[ACH_SET_COUNT];
    /* Marks spent at REDEEM; marks held are points less this. Saved as
       AchSpent (with a perk word kept for later, now always 0). It rolls
       back with a PRESTORE together with the earned set and whatever the
       marks bought, so the two cannot disagree. */
    long                achievement_marks_spent;
    long                achievement_perks;
    /* "Achv" lines for bestiary rows this boot did not make, written back
       as read (achievement_load_earned). Heap, freed by achievement_free. */
    char *              achievement_kept;
    /* The generation of the bestiary's back-credit file this character
       has had (BestVer, case 'B'; bestiary.c): a later generation's line
       is applied again, adding only what the character lacks. */
    int                 bestiary_version;
    /* The disaster that last struck this character, and where, so its end
       can tell who lived through it (disaster.c). Not saved. */
    AREA_DATA *         disaster_area;
    int                 disaster_kind;
    long                disaster_deaths;    /* deaths when it struck */
    /* What the creator has fated for this player's next roll (fate.c):
       a recall prayer that misfires (to fate_recall_room, or anywhere
       when 0), the next quest's contract (FATE_CONTRACT_*), the area's
       map in the next corpse they make, a disaster (DISASTER_*) that
       strikes the first time they stand where it can. Saved as `Fate`
       (case 'F') until spent, so it waits across logins and can be set
       while they are offline. */
    bool                fate_misrecall;
    int                 fate_recall_room;
    int                 fate_contract;
    bool                fate_map;
    int                 fate_disaster;
    /* The year the giant turkey carried them off in Pilgrim's Bounty
       (disaster.c): once a holiday, never twice. Saved as `Turkey`. */
    int                 turkey_year;
    /* A cleric's RESURRECTION offer to this player: who called, the
       corpse it named (looked for again before use) and when it fades
       (resurrect.c). Not saved. */
    char                resurrect_by[16];
    OBJ_DATA *          resurrect_corpse;
    time_t              resurrect_until;
    /* Hyrule's once-per-character secrets: money caves, Heart Containers,
       take-any choices, bigger bomb bags (hyrule.c). Saved as
       HyruleSecrets under case 'H'. */
    unsigned long       hyrule_secrets;
    /* Dungeons (dungeon.c): the run they are in (its id, 0 none), when
       they may start the next, the day and count of hero quest points
       toward the daily cap, and the best Normal clear in seconds. Saved
       as one "Dungeon" line under case 'D'. */
    int                 dungeon_run;
    time_t              dungeon_cooldown;
    long                dungeon_qp_day;
    int                 dungeon_qp_today;
    int                 dungeon_best;
    /* Dungeon Marks, shop, reforge and bounties (dungeon_renown.c). */
    DUNGEON_RENOWN_DATA renown;
    /* Nightmare tiers (dungeon_tiers.c): the deepest tier cleared, 0 none.
       Saved as "DungeonTier <n>" under case 'D' when above 0. */
    int                 dungeon_tier_best;
    /* Dungeons: theme mastery (dungeon_mastery.c), a theme's key and its
       points; saved as "DMastery <theme> <points>" rows under case 'D'. */
    char                dmastery_key[DMASTERY_MAX][16];
    int                 dmastery_points[DMASTERY_MAX];
    /* Hyrule enemies killed in a row without a wound; not saved. */
    int                 hyrule_streak;
    /* Where in Hyrule log/hyrule.tsv last saw them (hyrulelog.c: 0
       outside, 1 the overworld, 2-10 dungeons 1-9) and since when. Not
       saved: a login starts outside. */
    int                 hylog_zone;
    time_t              hylog_since;
    /* Where the dungeon-only things were last checked (hyrule.c,
       hyrule_crumble_update): 0 not yet known, else hylog's zone + 1.
       Not saved: a login starts unknown, so nothing crumbles for it. */
    int                 hyrule_crumble_zone;
    /* The room the Blue Candle last flamed in; it flares once a room, and
       leaving clears it (char_from_room). Not saved. */
    int                 hyrule_candle_room;
    int                 trail[TRAIL_LEN];
    sh_int              trail_head;
    int                 exp_bonus;       /* cumulative % bonus to exp gains (e.g. 50 = +50%); a sum of APPLY_EXP modifiers, so int */

    /* Current session stats (in-memory, not saved to player file) */
    time_t              session_logon;        /* timestamp when this session started */
    long                session_start_exp;    /* exp at session start */
    int                 session_start_level;  /* level at session start */
    bool                snap_4h_done;         /* TRUE once 4h milestone snapshot taken this session */
    int                 session_kills;        /* mob kills this session */
    int                 session_pk_kills;     /* PK kills this session */
    int                 session_deaths;       /* deaths this session */
    int                 session_quests;       /* quests completed this session */

    /* Last session snapshot (persisted to player file) */
    long                last_logout;          /* when they last left the game */
    long                oracle_daze_until;    /* back from the Oracle, dazed until (memory only) */
    /* What CONSIDER has learned of this player's fighting (act_info.c,
       consider_learn_fight): skill and spell damage a round in their
       recent fights alone, in tenths, over how many fights (an average
       of the last ten, more or less), at what level. Saved as
       SkillDamage under 'S'. */
    long                fight_skill_tenths;
    int                 fight_skill_fights;
    int                 fight_skill_level;
    /* ... and how their melee lands against what CONSIDER's gear model
       said: actual over predicted, in thousandths, over how many fights
       (2026-11-15: a monk's blows landed 1.3x to 3.8x the model). Shares
       fight_skill_level. Saved as MeleeRatio under 'M'. */
    int                 fight_melee_permille;
    int                 fight_melee_fights;
    long                pray_after;           /* no PRAY before this: a flee, a fight with a player (memory only) */
    long                rest_xp;              /* rested bonus experience left (rested.c) */
    bool                rest_eligible;        /* quit somewhere they could rest */
    int                 daily_points;         /* daily quest points, apart from quest points */
    long                daily_day;            /* the day (time / 86400) daily_done counts */
    int                 daily_done;           /* daily quests finished that day */
    int                 daily_streak;         /* days running with all three done */
    long                daily_last_full;      /* the last day all three were done */
    long                daily_wait_until;     /* no daily before this (a given-up one) */
    long                align_deed_at;        /* no DEVOTE before this */
    /* playlog.c, never saved */
    bool                play_baseline;        /* the tick's checks have a start */
    long                play_last_exp;
    long                play_last_wealth;
    /* For log/play.tsv's area and level rows (memory only): the area the
       character was last written down in, since when, and when they last
       gained a level. */
    AREA_DATA *         play_area;
    time_t              play_area_since;
    time_t              play_level_at;
    /* diary.c: today's page of the character's diary, in memory until a
       save writes it to player/diary/<Name> (never in the player file). */
    DIARY_DAY *         diary;
    /* encounter.c (memory only): what this sitting has seen and done
       about it; heap, freed by encounter_free from free_char. */
    ENCOUNTER_STATE *   encounter;
    /* tutorial.c: the new-player hints. tutorial_on and tutorial_done (a
       bit a step shown or known) are saved as "Tutorial <on> <done>" under
       case 'T'; a file without the line reads as off. The queue and the
       time of the last hint are memory only. */
    bool                tutorial_on;
    int                 tutorial_done;
    int                 tutorial_pending;     /* steps waiting, a bit each (TutPending) */
    time_t              tutorial_last;
    int                 tutorial_misses;      /* unknown words this sitting */
    int                 tutorial_school;      /* Mud School steps seen, a bit each (TutSchool) */
    /* errand.c: the three starter errands (a bit each: done, taken; the
       combat errand's kills, the letter collected, the landmarks seen)
       saved as "Errand ..." and the expedition as "Expedition ..." under
       case 'E'. */
    int                 errand_done;
    int                 errand_taken;
    int                 errand_kills;
    int                 errand_letter;
    int                 errand_seen;
    long                expedition_area;      /* achievement_area_id, 0 none */
    int                 expedition_mob[3];
    int                 expedition_got;       /* a bit each target slain */
    long                expedition_day;       /* the day one was last finished */
    long                expedition_wait;      /* no new one before this (abandoned) */
    /* lfg.c: HELPER (saved, "Helper 1" under case 'H') and the LFG mark,
       with when the helpers were last told of it (memory only). */
    bool                helper;
    /* The dungeon herald has handed this character his pamphlet
       (dungeon_herald.c): once only. Saved as HeraldPamphlet, case 'H'. */
    bool                herald_pamphlet;
    bool                screenreader;         /* SCREENREADER (ScreenReader 1, case 'S') */
    /* SCREENREADER COMBAT: 0 every blow, 1 brief (yours and those at you
       that land), 2 quiet (none but a big one at you). Only routine blow
       lines (fight.c dam_message): deaths, fleeing, warnings, prompts and
       speech always come. Saved as CombatVerb (case 'C'). */
    int                 combat_verbosity;
    bool                guild_switched;       /* JOIN SWITCH used (GuildSwitched 1, case 'G') */
    /* The new-abilities release this character has had its launch grant
       for (AbilVer, case 'A'; abilities.c, NEW_ABILITIES_VERSION). */
    int                 abilities_version;
    /* And which releases' grants exactly, one bit each (AbilRel, bit r
       for release r), so a release shipped after a higher one is still
       given (abilities.c, abilities_release_load). */
    int                 abilities_released;
    /* LEGACY (legacy.c; AGENTS.md "Stage 4"): for each past life, the
       ability kept from it (0 while the pick is open), the class it was
       lived as (from ListRemorts, legacy_refresh), what the character had
       of each of that class's own abilities when it ended (recorded at the
       remort, read from its pre-remort snapshot, or none: 20%), the source
       of that record and the releases it was made after (a bit each, as
       abilities_released). Saved as Legacy*
       lines under case 'L'. */
    sh_int              legacy_pick[LEGACY_LIVES];
    sh_int              legacy_class[LEGACY_LIVES];
    sh_int              legacy_source[LEGACY_LIVES];
    int                 legacy_released[LEGACY_LIVES];
    unsigned char       legacy_pct[LEGACY_LIVES][MAX_SKILL];
    bool                legacy_reset_used;    /* the one free LEGACY RESET */
    bool                legacy_noticed;       /* the boxed login notice was shown */
    /* The LEGACY wizard (session only): 0 off, 1 the walk through every
       open pick, 2 one CHOOSE awaiting its answer; the life it is on, the
       ability awaiting CONFIRM, and the lives SKIPped this time. */
    int                 legacy_wiz;
    int                 legacy_wiz_life;
    int                 legacy_wiz_sn;
    int                 legacy_wiz_skipped;
    /* Abilities waiting out a cooldown: a skill and the wall-clock time it
       is ready again, so a wait survives logging out (Cool, case 'C';
       abilities_round.c). A ready time of 0 is a free slot. */
    struct { sh_int sn; time_t ready; } cooldown[MAX_COOLDOWNS];
    /* DISGUISE (abilities_trick.c): which disguise, 1-based (0 none), and
       the room it was put on in -- leaving that room ends it. Never
       saved: quitting leaves the room. */
    sh_int              disguise;
    int                 disguise_room;
    time_t              lfg_until;
    time_t              lfg_noticed;
    long                play_start_wealth;
    time_t              play_anom_last[8];    /* one line a kind a while */
    int                 play_cmds;
    int                 play_refused;
    int                 play_last_max_hit;    /* max hit points at the last tick */
    long                play_coin[PLAY_COIN_KINDS]; /* this session's coin by source, copper */
    char                play_spent_on[PLAY_TALLY_KINDS][PLAY_TALLY_NAME]; /* coin spent, by command */
    long                play_spent[PLAY_TALLY_KINDS];
    char                play_exp_from[PLAY_TALLY_KINDS][PLAY_TALLY_NAME]; /* exp, by source */
    long                play_exp[PLAY_TALLY_KINDS];
    /* A new player's sitting, for the owner's notice (playlog.c,
       newplayer_notice, 2026-12-04): seconds in each area this session,
       the words typed that no command knew, and the sitting last told of
       (its logon and its command count then), so the autoquit after a
       lost link is not told twice. Never saved. */
    char                play_area_in[PLAY_TALLY_KINDS][PLAY_TALLY_NAME];
    long                play_area_secs[PLAY_TALLY_KINDS];
    char                play_unknown_in[PLAY_TALLY_KINDS][PLAY_TALLY_NAME];
    long                play_unknown[PLAY_TALLY_KINDS];
    time_t              newplayer_told_logon;
    int                 newplayer_told_cmds;
    /* the last blow taken and the biggest in the last minute (playlog_blow),
       for the death row: never saved */
    int                 blow_last_dam, blow_last_dt, blow_last_hp, blow_last_from;
    time_t              blow_last_at;
    int                 blow_big_dam, blow_big_dt, blow_big_from;
    time_t              blow_big_at;
    /* When "Luck is with you" was last said (luck_tell). Memory only. */
    time_t              luck_told_at;
    /* Hit points taken in the ten seconds before the latest blow, for the
       death row: a death from three foes at once read as one blow of 97 at
       -8 hit points, with nothing to say where the rest went. Memory only. */
    time_t              blow_burst_at;
    long                blow_burst_dam;
    char                play_recent[PLAY_RECENT][96];
    int                 play_recent_next;
    char *              fixes_done;           /* login fixes applied (fixes.c) */
    bool                creator;              /* granted the creator's rank (CREATOR) */
    /* Training-yard run; deliberately not persisted. */
    long                dummy_dealt;
    long                dummy_taken;
    long                dummy_dealt_from[3];
    long                dummy_taken_from[3];
    DUMMY_SOURCE_DATA   dummy_out[DUMMY_MAX_SOURCES];
    DUMMY_SOURCE_DATA   dummy_in[DUMMY_MAX_SOURCES];
    int                 dummy_avoided[4];
    int                 dummy_evaded[4];
    int                 dummy_attempts;
    int                 dummy_worst;
    int                 dummy_rounds;
    long                dummy_epoch;
    bool                dummy_standard;
    int                 dummy_pre_hit;
    int                 dummy_pre_mana;
    int                 dummy_pre_move;

    /* The fight meter: this fight's damage and rounds while it lasts,
       and the last one's once it is over, for Char.Target. Never
       saved -- a fight does not outlive the session it was fought in. */
    long                meter_damage;
    int                 meter_rounds;
    bool                meter_active;
    /* The rest of the fight's ledger, for log/progress.tsv's kill lines
       (class review, 2026-10-26): damage taken, and hit points and mana
       as the fight began. Reset with the meter; memory only. */
    long                fight_taken;    /* lost to damage() since the fight began */
    long                fight_healed;   /* hit points seen to rise, the same span */
    long                fight_direct;   /* lost any other way: reflection, a trap */
    int                 fight_hp_seen;  /* hit points when last looked at */
    int                 fight_hp_start;
    int                 fight_mana_start;
    long                fight_stopped_ms;   /* when the last fight ended */
    int                 dummy_hits;
    int                 dummy_misses;
    int                 dummy_swings;
    int                 dummy_struck;
    int                 dummy_best;
    int                 dummy_level;
    time_t              dummy_started;
    long                last_session_login;   /* unix timestamp of last login */
    long                last_session_dur;     /* session duration in seconds */
    long                last_session_exp_gain;/* net exp gained last session */
    int                 last_session_lvl_gain;/* levels gained last session */
    int                 last_session_kills;   /* mob kills last session */
    int                 last_session_pk_kills;/* PK kills last session */
    int                 last_session_deaths;  /* deaths last session */
    int                 last_session_quests;  /* quests completed last session */

    /* Kept at the altar rather than carried: not in ch->carrying, not
       in any room, and written to the player file under its own
       section. Counted in top-level items, so a bag of gems is one. */
    OBJ_DATA *          stash;
    int                 stash_max;
    int                 carry_n_override;  /* set char items (0 = default) */
    int                 carry_w_override;  /* set char encumbrance (0 = default) */
    int                 no_oracle;      /* immortal bar: may not pray the Oracle */
    char *              stash_links;    /* whoever this one has named  */
    char *              stash_offers;   /* whoever has named this one  */
    char *              stash_blocks;   /* whoever may not name it     */

    /* How many lines of each report file this character had seen the
       last time they looked, so REPORTS can say what is new. Counted
       in lines because that is what the files are: BUG, TYPO and IDEA
       each append exactly one. */
    int                 reports_seen[REPORT_KINDS];

    /* What MIRROR took off, so MIRROR RESTORE can put it back. Vnums
       rather than pointers: an object can be dropped, sacrificed or
       destroyed between the two commands, and a stale pointer to one is
       a crash where a stale vnum is merely a piece that does not come
       back. Session only -- neither field is saved. */
    int                 mirror_worn[MAX_WEAR];
    char                mirror_of[MAX_INPUT_LENGTH];

    /* Where RECALL goes. 0 means the Temple, which is where every
       character starts and where a lost one is sent back to. */
    int                 recall_vnum;
    long                recall_set_at;        /* unix time it was last moved */

    /* WALKTO under way (walkto.c): the room it is walking to, which
       destination that is, the steps taken, the seconds spent waiting
       on a room that carries you, and the room the last step should
       have left them in. Session only -- never saved; 0 is not walking. */
    int                 walkto_vnum;
    int                 walkto_dest;
    int                 walkto_steps;
    int                 walkto_waited;
    int                 walkto_expect;
    /* BUILD, the guided builder (build.c): which kind of build is under
       way (0 when none), the question it is on, the vnum it is building,
       and a scratch count. Not saved; a dropped link ends it. */
    int                 wizard_kind;
    int                 wizard_step;
    int                 wizard_vnum;
    int                 wizard_extra;

    /* The player chose their title with TITLE, so a level-up must not
       replace it with the class title. TITLE DEFAULT clears it. Saved as
       TitleSet under case 'T'; an old file without it reads as false. */
    bool                title_custom;

    long                bank_interest_time;   /* unix timestamp of last interest payment */
    long                bank_interest_total;  /* lifetime interest earned, in copper */

    /* Casino stats (persisted) */
    long                casino_winnings;      /* lifetime net gold won at casino  */
    long                casino_losses;        /* lifetime gold lost at casino      */

    /* Pending large-bet confirmation (session-only, not saved) */
    long                casino_pending_amount;
    int                 casino_pending_game;  /* 1=bet 2=roulette 3=poker          */
    char                casino_pending_arg[MAX_INPUT_LENGTH]; /* stored second arg  */
};

struct my_mesg_buf{
    long mtype;
    char text[1024];
};

struct gen_data
{
    GEN_DATA    *next;
    bool        skill_chosen[MAX_SKILL];
    bool        group_chosen[MAX_GROUP];
    int         points_chosen;
};

/* Liquids. */
#define LIQ_WATER        0
#define LIQ_MAX         16

struct  liq_type
{
    char * liq_name;
    char * liq_color;
    sh_int      liq_affect[3];
};

/* Extra description data for a room or object. */
struct  extra_descr_data
{
    EXTRA_DESCR_DATA *next;
    char *keyword;
    char *description;
};

/* Prototype for an object. */
struct  obj_index_data
{
    OBJ_INDEX_DATA * next;
    EXTRA_DESCR_DATA * extra_descr;
    AFFECT_DATA * affected;
    bool                new_format;
    char * name;
    char * short_descr;
    char * description;
    int                 vnum;
    sh_int              reset_num;
    sh_int              material;
    sh_int              item_type;
    int                 extra_flags;
    int                 extra_flags2;
    sh_int              wear_flags;
    sh_int              level;
    sh_int              condition;
    int                 count;      /* int: instances in the world, which grow */
    sh_int              weight;
    /* Copper.  long because the dearest object in the world is worth
       more than an int holds once prices are counted in copper. */
    long                cost;
    int                 value[5];
    OBJ_ACTION_DATA * action;
    char * action_to_room;
    char * action_to_char;
};

/* One object. */
struct  obj_data
{
    OBJ_DATA * next_free;
    /* MEM_ALIVE_OBJ when made, MEM_DEAD_OBJ once handed to recycle.c
       (obj_is_live). */
    unsigned int        mem_magic;
    OBJ_DATA * next_content;
    OBJ_DATA * contains;
    OBJ_DATA * in_obj;
    CHAR_DATA * carried_by;
    CHAR_DATA * trapped;
    MEM_REF             trapped_ref;    /* SET_CHAR_REF */
    EXTRA_DESCR_DATA * extra_descr;
    AFFECT_DATA * affected;
    OBJ_INDEX_DATA * pIndexData;
    ROOM_INDEX_DATA * in_room;
    bool                enchanted;
    /* A corpse's kill (log/progress.tsv's loot rows join it to the slain
       row), and where a corpse's object came from (make_corpse). Memory
       only; drop_source is a static string. */
    /* encounter.c (memory only): an id for sightings, when it came to
       lie where it is, who has seen it there, and whether it is on the
       ground (set by obj_to_room, cleared when it leaves it for anywhere
       but another room). enc_source is a static string. */
    long                enc_id;
    time_t              enc_since;
    int                 enc_seers;
    bool                enc_floor;
    const char *        enc_source;
    long                kill_seq;
    int                 kill_vnum;
    int                 kill_level;
    const char *        drop_source;
    /* What a creature's corpse held when it rotted on a dungeon floor,
       left lying there (update.c): it goes with the floor, not out to
       the hall (dungeon_free_floor). Cleared when it leaves the floor.
       Memory only; a dungeon never outlives a boot. */
    bool                dungeon_spill;
    char * owner;
    char * name;
    char * short_descr;
    char * description;
    sh_int              item_type;
    int                 extra_flags;
    int                 extra_flags2;
    sh_int              wear_flags;
    sh_int              wear_loc;
    sh_int              weight;
    /* Copper.  long because the dearest object in the world is worth
       more than an int holds once prices are counted in copper. */
    long                cost;
    sh_int              level;
    sh_int              condition;
    sh_int              number_repair;
    /* Armour points damage has filed off this piece, per value, and
       nothing else: heat, acid and shield dents record here through
       gear_file_armor(), and REPAIR puts exactly these back. Saved as
       ArmorLost. A ledger rather than the rolled baseline, so staff
       tuning and spells that change values are never mistaken for
       damage (review, 2026-10-22). */
    sh_int              armor_lost[4];
    sh_int              material;
    sh_int              timer;
    int                 value   [5];
    OBJ_ACTION_DATA * action;
    char * action_to_room;
    char * action_to_char;
};

/* Exit data. */
struct  exit_data
{
    union
    {
        ROOM_INDEX_DATA * to_room;
        int                     vnum;
    } u1;
    sh_int              exit_info;
    int                 key;            /* an object vnum */
    sh_int              lock;
    sh_int              trap;
    char * keyword;
    char * description;
};

/* Area-reset definition. */
struct  reset_data
{
    RESET_DATA * next;
    char                command;
    /* int: arg1 and arg3 are vnums for most commands, and arg2 for none
       today, but all three are written and read as plain numbers. */
    int                 arg1;
    int                 arg2;
    int                 arg3;
    /*
     * 'M' resets only: how many copies of arg1 this area actually asks for in
     * room arg3.  arg2 is ROM's world-wide cap on the mob vnum, which says
     * nothing about any single room; see fix_reset_room_limits.
     */
    sh_int              room_max;
};

/* Area definition. */
struct  area_data
{
    AREA_DATA * next;
    RESET_DATA * reset_first;
    RESET_DATA * reset_last;
    char * name;
    /* The .are this was read from, so in-game edits know where to save.
       "custom.are" for rooms built in game, which have no file yet. */
    char * file_name;
    /* A buildable area made in game (ANEW) owns a vnum range: a room,
       mobile or object whose vnum falls in [min_vnum, max_vnum] belongs
       to it and may be edited and saved freely. Both 0 means an area
       that shipped with the game and declared no range -- read-mostly,
       editable only by an implementor. `builders' is who may build in
       it, a space-separated name list, or NULL/"All" for any immortal. */
    int                 min_vnum;
    int                 max_vnum;
    char *              builders;
    sh_int              age;
    sh_int              nplayer;
    bool                empty;
    sh_int              disaster_type;
    bool                disaster_warned;    /* struck once; see disaster.c */
    bool                disaster_by_staff;  /* started by DISASTER: earns nothing */
};

/* Room type. */
struct  room_index_data
{
    ROOM_INDEX_DATA * next;
    CHAR_DATA * people;
    OBJ_DATA * contents;
    EXTRA_DESCR_DATA * extra_descr;
    ROOM_AFF_DATA * affected;
    AREA_DATA * area;
    EXIT_DATA * exit    [10];
    char * name;
    char * description;
    int                 vnum;
    int                 number;
    int                 room_flags;
    int                 room_flags2;
    sh_int              light;
    sh_int              sector_type;
};

struct room_aff_data
{
   ROOM_AFF_DATA * next;
   ROOM_INDEX_DATA * room;
   sh_int             timer;
   char * name;
   sh_int             type;
   sh_int             level;
   int                bitvector;
   int                bitvector2;
   sh_int             location;
   sh_int             duration;
   sh_int             modifier;
   sh_int             dam_number;
   sh_int             dam_dice;
   sh_int             aff_exit;
};

struct teleport_room_data
{
    TELEPORT_ROOM_DATA * next;
    ROOM_INDEX_DATA * room;
    sh_int               speed;
    int                  to_room;
    sh_int               timer;
    bool                 visible;
};

/* Types of attacks. */
#define TYPE_UNDEFINED               -1
#define TYPE_HIT                     1000

/* Target types. */
#define TAR_IGNORE                  0
#define TAR_CHAR_OFFENSIVE          1
#define TAR_CHAR_DEFENSIVE          2
#define TAR_CHAR_SELF               3
#define TAR_OBJ_INV                 4
#define TAR_OBJ_HERE                5
#define TAR_EXIT                    6

/* Skills include spells as a particular case. */
struct  skill_type
{
    char * name;
    sh_int      skill_level[MAX_CLASS];
    sh_int      rating[MAX_CLASS];
    SPELL_FUN * spell_fun;
    sh_int      target;
    sh_int      minimum_position;
    sh_int * pgsn;
    sh_int      slot;
    sh_int      min_mana;
    sh_int      beats;
    char * noun_damage;
    char * msg_off;
};

struct  group_type
{
    char * name;
    sh_int      rating[MAX_CLASS];
    char * spells[MAX_IN_GROUP];
};

/* Global constants. */
extern  sh_int  gsn_doorbash;
extern  sh_int  gsn_backstab;
extern  sh_int  gsn_smite;
extern  sh_int  gsn_dodge;
extern  sh_int  gsn_hide;
extern  sh_int  gsn_peek;
extern  sh_int  gsn_pick_lock;
extern  sh_int  gsn_sneak;
extern  sh_int  gsn_steal;
extern  sh_int  gsn_search;
extern  sh_int  gsn_disarm;
extern  sh_int  gsn_heros_grip;
extern  sh_int  gsn_enhanced_damage;
extern  sh_int  gsn_kick;
extern  sh_int  gsn_parry;
extern  sh_int  gsn_rescue;
extern  sh_int  gsn_second_attack;
extern  sh_int  gsn_third_attack;
extern  sh_int  gsn_blindness;
extern  sh_int  gsn_charm_person;
extern  sh_int  gsn_curse;
extern  sh_int  gsn_invis;
extern  sh_int  gsn_mass_invis;
extern  sh_int  gsn_plague;
extern  sh_int  gsn_poison;
extern  sh_int  gsn_sleep;
extern  sh_int  gsn_ghostly_presence;
extern sh_int  gsn_axe;
extern sh_int  gsn_dagger;
extern sh_int  gsn_flail;
extern sh_int  gsn_mace;
extern sh_int  gsn_polearm;
extern sh_int  gsn_spear;
extern sh_int  gsn_sword;
extern sh_int  gsn_whip;
extern sh_int  gsn_bash;
extern sh_int  gsn_berserk;
extern sh_int  gsn_dirt;
extern sh_int  gsn_hand_to_hand;
extern sh_int  gsn_trip;
extern sh_int  gsn_aggrostab;
extern sh_int  gsn_shove;
extern sh_int  gsn_ride;
extern sh_int  gsn_shield_block;
extern sh_int  gsn_punch;
extern sh_int  gsn_scribe;
extern sh_int  gsn_brew;
extern sh_int  gsn_concoct;
extern sh_int  gsn_fast_healing;
extern sh_int  gsn_haggle;
extern sh_int  gsn_lore;
extern sh_int  gsn_meditation;
extern sh_int  gsn_shadowmeld;
extern sh_int  gsn_stealth;
extern sh_int  gsn_danger_sense;
extern sh_int  gsn_scrolls;
extern sh_int  gsn_staves;
extern sh_int  gsn_wands;
extern sh_int  gsn_recall;
extern sh_int  gsn_dual_wield;
extern sh_int  gsn_destruction;
extern sh_int  gsn_fatality;
extern sh_int  gsn_archery;
extern sh_int  gsn_sleight_of_hand;
extern sh_int  gsn_tracking;
extern sh_int  gsn_despair;
extern sh_int  gsn_phase;
extern sh_int  gsn_listen_at_door;
extern sh_int  gsn_torment;
extern sh_int  gsn_nightmare;
extern sh_int  gsn_confuse;
extern sh_int  gsn_ego_whip;
extern sh_int  gsn_pyrotechnics;
extern sh_int  gsn_mindblast;
extern sh_int  gsn_clairvoyance;
extern sh_int  gsn_telekinesis;
extern sh_int  gsn_astral_walk;
extern sh_int  gsn_shift;
extern sh_int  gsn_project;
extern sh_int  gsn_transfusion;
extern sh_int  gsn_psionic_armor;
extern sh_int  gsn_psychic_shield;
extern sh_int  gsn_mindbar;
extern sh_int  gsn_mindleech;
extern sh_int  gsn_enervate;
extern sh_int  gsn_steel_fist;
extern sh_int  gsn_crane_dance;
extern sh_int  gsn_nerve_damage;
extern sh_int  gsn_blinding_fists;
extern sh_int  gsn_fists_of_fury;
extern sh_int  gsn_stunning_blow;
extern sh_int  gsn_iron_skin;
extern sh_int  gsn_levitate;
extern sh_int  gsn_dshield;
extern sh_int  gsn_baura;
extern sh_int  gsn_empower;
extern sh_int  gsn_titanic;
extern sh_int  gsn_petrify;
extern sh_int  gsn_socket;     /* dungeon_loot.c: a dungeon piece's sockets */
extern sh_int  gsn_dungeon_set; /* dungeon_sets.c: a set piece's mark, a set's bonuses */
extern sh_int  gsn_luck;
/* The new abilities (abilities_round.c, phase 1, 2026-12-01). */
extern sh_int  gsn_provoke;
extern sh_int  gsn_hamstring;
extern sh_int  gsn_sweeping_strike;
extern sh_int  gsn_bulwark;
extern sh_int  gsn_headsmans_blow;
extern sh_int  gsn_war_cry;
extern sh_int  gsn_circle;
extern sh_int  gsn_throat_jab;
extern sh_int  gsn_tumble;
extern sh_int  gsn_renewal;
extern sh_int  gsn_aegis;
extern sh_int  gsn_guardian_angel;
extern sh_int  gsn_still_mind;
extern sh_int  gsn_mana_ward;
extern sh_int  gsn_corpse_burst;
extern sh_int  gsn_silence;
/* The new abilities, stage 3a: escapes, hero powers, Heroism
   (abilities_hero.c, 2026-12-01). */
extern sh_int  gsn_frozen_tomb;
extern sh_int  gsn_vanish;
extern sh_int  gsn_divine_refuge;
extern sh_int  gsn_feign_death;
extern sh_int  gsn_soul_exchange;
extern sh_int  gsn_intimidating_roar;
extern sh_int  gsn_last_stand;
extern sh_int  gsn_spellsurge;
extern sh_int  gsn_hymn_of_renewal;
extern sh_int  gsn_shadow_dance;
extern sh_int  gsn_bladestorm;
extern sh_int  gsn_touch_of_karma;
extern sh_int  gsn_seven_sided_strike;
extern sh_int  gsn_army_of_the_dead;
extern sh_int  gsn_heroism;
extern sh_int  gsn_escape_grace;
extern sh_int  gsn_cowering;
extern sh_int  gsn_heroism_spent;
/* The new abilities, stage 3b: trickery and pranks (abilities_trick.c,
   2026-12-01). */
extern sh_int  gsn_ventriloquate;
extern sh_int  gsn_lure;
extern sh_int  gsn_disguise;
extern sh_int  gsn_smoke_cloud;
extern sh_int  gsn_sneezing;
extern sh_int  gsn_prank;
/* The new abilities, stage 4 (abilities_mind.c). */
extern sh_int  gsn_psychic_scream;
extern sh_int  gsn_dominate_mind;
extern sh_int  gsn_psionic_storm;
extern sh_int  gsn_ascendance;

/* A value narrowed into a 16-bit field, saturated at its ends rather than
   wrapped (strict-warnings sweep, 2026-11-12). Anything that fits is
   unchanged; use it where a sum of ints lands in an sh_int and the range
   is not provable. Never use a bare (sh_int) cast for that. */
static inline sh_int sh_int_clamp( long long value )
{
    if ( value > INT16_MAX )
        return INT16_MAX;
    if ( value < INT16_MIN )
        return INT16_MIN;
    return (sh_int) value;
}

/* True when an snprintf into `size` bytes returned `n`, so kept all of its
   text (format-truncation review, 2026-11-12). A path, a key or anything
   read back later is refused when this is false, never used cut short. */
static inline bool snprintf_fits( int n, size_t size )
{
    return n >= 0 && (size_t) n < size;
}

/* Utility macros. */
#define UMIN(a, b)              ((a) < (b) ? (a) : (b))
#define UMAX(a, b)              ((a) > (b) ? (a) : (b))
#define URANGE(a, b, c)         ((b) < (a) ? (a) : ((b) > (c) ? (c) : (b)))
/* The shifted branch is a letter, so it fits a char whatever c's type. */
#define LOWER(c)                ((c) >= 'A' && (c) <= 'Z' ? (char)((c)+'a'-'A') : (c))
#define UPPER(c)                ((c) >= 'a' && (c) <= 'z' ? (char)((c)+'A'-'a') : (c))
#define IS_SET(flag, bit)       ((flag) & (bit))
#define SET_BIT(var, bit)       ((var) |= (bit))
#define REMOVE_BIT(var, bit)    ((var) &= ~(bit))
#define VALIDATE(data)          ((data)->valid=true)
#define INVALIDATE(data)        ((data)->valid=false)
#define IS_VALID(data)          ((data) != NULL && (data)->valid)

/* Character macros. */
#define IS_NPC(ch)              (IS_SET((ch)->act, ACT_IS_NPC))
#define IS_SWITCHED(ch)         (ch->desc != NULL && ch->desc->original != NULL)
#define IS_IMMORTAL(ch)         (ch->level >= LEVEL_IMMORTAL)
#define IS_IMP(ch)              (ch->level == MAX_LEVEL)
#define IS_HERO(ch)             (ch->level >= LEVEL_HERO)
#define IS_TRUSTED(ch,level)    (get_trust((ch)) >= (level))
#define IS_AFFECTED(ch, sn)     (IS_SET((ch)->affected_by, (sn)))
#define IS_AFFECTED2(ch, sn)    (IS_SET((ch)->affected_by2, (sn)))
#define GET_AGE(ch)             ((int) (17 + ((ch)->played  + current_time - (ch)->logon )/72000))
#define IS_GOOD(ch)             (ch->alignment >= 300)
#define IS_EVIL(ch)             (ch->alignment <= -300)
#define IS_NEUTRAL(ch)          (!IS_GOOD(ch) && !IS_EVIL(ch))
#define IS_AWAKE(ch)            (ch->position > POS_SLEEPING)
#define GET_AC(ch,type)         ((ch)->armor[type] + ( IS_AWAKE(ch) ? dex_app[get_curr_stat(ch,STAT_DEX)].defensive : 0 ))
#define GET_HITROLL(ch) ((ch)->hitroll+str_app[get_curr_stat(ch,STAT_STR)].tohit)
#define GET_DAMROLL(ch) ((ch)->damroll+str_app[get_curr_stat(ch,STAT_STR)].todam)
#define IS_OUTSIDE(ch) (!IS_SET( (ch)->in_room->room_flags, ROOM_INDOORS))
#define WAIT_STATE(ch, npulse)  ((ch)->wait = UMAX((ch)->wait, (npulse)))

/* Object macros. */
#define CAN_WEAR(obj, part)     (IS_SET((obj)->wear_flags,  (part)))
#define IS_OBJ_STAT(obj, stat)  (IS_SET((obj)->extra_flags, (stat)))
#define IS_OBJ_STAT2(obj,stat)  (IS_SET((obj)->extra_flags2,(stat)))
#define IS_WEAPON_STAT(obj,stat)(IS_SET((obj)->value[4],(stat)))

/* ident macros */
#define IS_NULLSTR( str )       ((str) == NULL || (str)[0]=='\0')
#define CH(d)                   ((d)->original ? (d)->original : (d)->character )
#define replace_string( pstr, nstr )    {free_string( ( pstr ) ); pstr = str_dup( ( nstr) ); }

/* Description macros. */
/* Whoever cannot be seen is "someone" -- an unseen immortal included. It
   used to read "An Immortal", which told every mortal in the room that a
   wizinvis immortal had just arrived (owner, 2026-10-20). What an unseen
   immortal does to you names them "an immortal": pers_acting_on(). */
#define PERS(ch, looker)        ( can_see( looker, (ch) ) ? ( IS_NPC(ch) ? (ch)->short_descr : (ch)->name ) : "someone" )

struct  social_type
{
    char      name[20];
    char * char_no_arg;
    char * others_no_arg;
    char * char_found;
    char * others_found;
    char * vict_found;
    char * char_not_found;
    char * char_auto;
    char * others_auto;
};

/* Global constants. */
extern          void    (*move_table[])(CHAR_DATA*, char*);
extern  const   struct  str_app_type    str_app         [MAX_STAT+1];
extern  const   struct  int_app_type    int_app         [MAX_STAT+1];
extern  const   struct  wis_app_type    wis_app         [MAX_STAT+1];
extern  const   struct  dex_app_type    dex_app         [MAX_STAT+1];
extern  const   struct  con_app_type    con_app         [MAX_STAT+1];

extern  const   struct  class_type      class_table     [MAX_CLASS];
extern  const   struct  attack_type     attack_table    [];
extern  const   struct  race_type       race_table      [];
extern  const   struct  pc_race_type    pc_race_table   [];
extern  const   struct  guildmaster_type guildmaster_table [];
extern  const   struct  liq_type        liq_table       [LIQ_MAX];
extern  const   struct  skill_type      skill_table     [MAX_SKILL];
extern  const   struct  group_type      group_table     [MAX_GROUP];
extern          struct  social_type      social_table[MAX_SOCIALS];
extern  char * const   title_table     [MAX_CLASS][MAX_LEVEL+1][2];

/* Global variables. */
extern          HELP_DATA         * help_first;
extern          SHOP_DATA         * shop_first;
extern          BAN_DATA          * ban_list;
extern          LIST               character_list;
extern          LIST               object_list;
extern          DESCRIPTOR_DATA   * descriptor_list;
extern          NOTE_DATA         * note_list;
extern          TELEPORT_ROOM_DATA* teleport_room_list;
extern          ROOM_AFF_DATA     * room_aff_list;
extern          HUNTER_DATA             hunter_list     [];

extern          char                    bug_buf         [];
extern          time_t                  current_time;
extern          bool                    fLogAll;
bool    player_is_watched       ( CHAR_DATA *ch );
bool    is_protected_npc        ( CHAR_DATA *victim );
const char *class_race_refusal  ( int iClass, int race );
void    spill_corpse            ( OBJ_DATA *corpse );
bool    gone_after_blow         ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
bool    still_in_room           ( const CHAR_DATA *who, const ROOM_INDEX_DATA *room );
void    record_player_kill      ( CHAR_DATA *ch, CHAR_DATA *victim );
#define TRAVEL_GATE    0   /* gate, earth travel */
#define TRAVEL_PORTAL  1   /* the portal spell */
#define TRAVEL_ASTRAL  2   /* astral walk */
CHAR_DATA *travel_target          ( CHAR_DATA *ch, char *argument, int level,
                                    int mode );
ROOM_INDEX_DATA *travel_destination ( CHAR_DATA *ch, char *argument, int level,
                                      int mode, CHAR_DATA **victim,
                                      char *place, size_t place_size );
int     psionic_mental_reduce ( CHAR_DATA *victim, int amount );
bool    psionic_remote_room_blocked ( CHAR_DATA *ch, ROOM_INDEX_DATA *room,
                                      bool block_safe, bool block_no_recall );
void    reapply_innate_affects  ( CHAR_DATA *ch );
bool    affect_is_unsaved       ( const AFFECT_DATA *paf );
void    affect_bits_for_save    ( CHAR_DATA *ch, int *primary, int *secondary );
void    release_mount           ( CHAR_DATA *ch );
ROOM_INDEX_DATA *random_travel_room ( CHAR_DATA *ch, bool allow_safe );
bool    travel_spell_refuses    ( CHAR_DATA *ch, ROOM_INDEX_DATA *to );
int     door_direction_word     ( const char *arg );
bool    hyrule_gate_would_refuse( CHAR_DATA *ch, ROOM_INDEX_DATA *from,
                                  ROOM_INDEX_DATA *to );
bool    gear_race_allowed       ( CHAR_DATA *ch, OBJ_DATA *obj );
void    gear_consider_fight     ( CHAR_DATA *ch, CHAR_DATA *victim,
                                  double *yours, double *theirs, bool *caster );
void    dismiss_undead_servants ( CHAR_DATA *master );
extern          bool                    merc_down;
extern          char                   *target_name;
extern          FILE * fpReserve;
void    reserve_release ( void );
extern          KILL_DATA               kill_table      [];
extern          char                    log_buf         [];
extern          TIME_INFO_DATA          time_info;
extern          WEATHER_DATA            weather_info;
extern          int                     top_area;
extern          int                     top_mob_index;
extern          int                     top_obj_index;
extern          int                     top_room;
/* The highest vnum in use of each kind (vnum_in_use), so a walk over
   every vnum stops where the world does, not at MAX_VNUM. */
extern          int                     top_vnum_room;
extern          int                     top_vnum_mob;
extern          int                     top_vnum_obj;
extern          int                     mobile_count;

extern          OBJ_DATA* RELIC_1;
extern          OBJ_DATA* RELIC_2;
extern          OBJ_DATA* RELIC_3;
extern          OBJ_DATA* RELIC_4;
extern          ROOM_INDEX_DATA* RELIC_ROOM_1;
extern          ROOM_INDEX_DATA* RELIC_ROOM_2;
extern          ROOM_INDEX_DATA* RELIC_ROOM_3;
extern          ROOM_INDEX_DATA* RELIC_ROOM_4;

/* Safe strings */
size_t toc_strnlen(const char *src, size_t maxlen);
size_t toc_strlcpy(char *dst, const char *src, size_t siz);
size_t toc_strlcat(char *dst, const char *src, size_t siz);
/* One decimal place, held to +/-limit: at most 19 bytes and the nul for any
   limit (FORMAT_TENTHS_MAX). */
#define FORMAT_TENTHS_MAX       20
const char *format_tenths(char *buf, size_t size, double value, double limit);
bool toc_path_join(char *dst, size_t size, const char *dir, const char *sep,
                   const char *name);

/*
 * The crypt(3) function is not available on some operating systems.
 * Turn on NOCRYPT to keep passwords in plain text.
 */
#if     defined(NOCRYPT)
#define crypt(s1, s2)   (s1)
#endif

/* The most a hit point, mana or endurance pool may hold (owner, 2026-11-11:
   the 16-bit fields that held them at 32,767 are gone). Far from INT_MAX,
   so a pool plus its bonuses never overflows. */
#define POOL_MAX        1000000000
/* CONSIDER's learning of a player's skills and spells (act_info.c,
   consider_learn_fight): an average over about the last SPAN fights alone,
   counted once MIN fights are in, while the level is within LEVELS of
   the level it was learned at. KEEP caps the count saved. */
#define CONSIDER_LEARN_SPAN     10
#define CONSIDER_LEARN_MIN      3
#define CONSIDER_LEARN_LEVELS   5
#define CONSIDER_LEARN_KEEP     1000
#define CONSIDER_MELEE_LOW      500     /* a learned melee ratio is held to 0.5x .. 2x */
#define CONSIDER_MELEE_HIGH     2000
/* TITANIC makes each pool this many times what it was (a boost of one
   less than this; owner, 2026-11-12: 5x, not 5x added on top). */
#define TITANIC_MULTIPLE 5

/* A maximum (max_hit/mana/move) with every bonus on it stays within
   [POOL_FLOOR, POOL_MAX]: the sums are made wide and the part past the
   bound is carried (CHAR_DATA's pool_carry), so a bonus taken off undoes
   exactly what it did (review, 2026-11-12). The floor is not 1: a
   maximum below zero is the wreck reset_char looks for and rebuilds. */
#define POOL_FLOOR      (-POOL_MAX)
#define POOL_CARRY_HIT  0
#define POOL_CARRY_MANA 1
#define POOL_CARRY_MOVE 2

/* Data files used by the server. */
#define PLAYER_DIR      "../player/"
/* Characters not seen for PLAYER_ARCHIVE_DAYS are moved here at boot and
   brought back the moment anything needs them (save.c, owner 2026-11-11). */
#define PLAYER_ARCHIVE_DIR  "../player/archive/"
#define PLAYER_ARCHIVE_DAYS 730
#define BACKUP_DIR      "../backups/"
#define PLAYER_TEMP     "../player/temp"
#define PLAYER_VER_DIR  "../player/versions/"  /* per-player versioned snapshots */
#define PLAYER_VER_MAX  30                      /* keep this many versions per player */
#define PLAYER_SNAPSHOT_MIN_INTERVAL 60         /* seconds between ordinary save snapshots */
#define PLAYER_MILESTONE_MAX 100                /* milestones kept per kind, past 90 days */
#define GOD_DIR         "../gods/"
#define HERO_DIR        "../heroes/"
/* The Entrance to the Hall of Heroes, where the plaque is. */
#define ROOM_VNUM_HERO_HALL     4649
#define CORPSE_DIR      "../corpse/"
#define AREA_DIR        "saved"
#define CHGRP_TO        "toc"
#define NULL_FILE       "/dev/null"
#define AREA_LIST       "area.lst"
#define BUG_FILE        "bugs.txt"
#define IDEA_FILE       "ideas.txt"
#define TYPO_FILE       "typos.txt"
#define NOTE_FILE       "notes.txt"
#define BAN_FILE        "ban.txt"
#define SHUTDOWN_FILE   "shutdown.txt"
#define OFFENSE_FILE    "offense.txt"

#define CD      CHAR_DATA
#define MID     MOB_INDEX_DATA
#define OD      OBJ_DATA
#define OID     OBJ_INDEX_DATA
#define RID     ROOM_INDEX_DATA
#define SF      SPEC_FUN

/* Function Prototypes */
/* act_comm.c */
void    afk_note_command  ( CHAR_DATA *ch, const char *line );
void    afk_auto_check    ( CHAR_DATA *ch );
bool    afk_playing_within( const CHAR_DATA *ch, int seconds );
void    afk_note_moved    ( CHAR_DATA *ch );
bool    afk_escape_attack ( CHAR_DATA *victim, CHAR_DATA *attacker );
extern CHAR_DATA *afk_typed_mover;
bool    is_note_to      ( CHAR_DATA *ch, NOTE_DATA *pnote );
int     unread_note_count ( CHAR_DATA *ch );
int     report_line_count ( int kind );
const char *report_kind_name ( int kind );
void    report_login_notice ( CHAR_DATA *ch );
/* Lives in act_info.c and had only a file-local prototype there. The
   stash listing needs it too, and CMake builds with -Werror so an
   implicit declaration is a hard error where Make merely warns. */
char *  format_obj_to_char ( OBJ_DATA *obj, CHAR_DATA *ch, bool fShort );
bool    spellup_here    ( CHAR_DATA *ch );
int     stash_count     ( CHAR_DATA *ch );
bool    stash_is_linked ( CHAR_DATA *ch, const char *name );
int     idle_purge_ticks ( CHAR_DATA *ch );
void    shadowmeld_break ( CHAR_DATA *ch, const char *why );
void    shadowmeld_on_attack ( CHAR_DATA *ch );
bool    stash_has_offers ( CHAR_DATA *ch );
void    stash_offer_notice ( CHAR_DATA *ch );
void    stash_link_report ( CHAR_DATA *ch, char *buf, size_t size );
void    stash_receive   ( CHAR_DATA *ch, OBJ_DATA *obj );
void    stash_extract   ( CHAR_DATA *ch );
int     stash_restore_from_file ( CHAR_DATA *ch, const char *path,
                                  char *why, size_t why_size );
const char *player_snapshot_last_milestone( void );
/* What a snapshot came to: published or not, its file and a checksum. */
typedef struct snapshot_result
{
    bool          ok;               /* published whole, and read back */
    bool          durable;          /* ...and its directory confirmed it */
    bool          saved;            /* the save before it landed */
    char          name[MAX_INPUT_LENGTH];  /* "<Name>.<stamp>[.<kind>]" */
    unsigned long hash;             /* FNV-1a of its bytes */
    long          bytes;
} SNAPSHOT_RESULT;
bool    player_snapshot_milestone_result ( CHAR_DATA *ch, const char *tag,
                                           bool save_first, SNAPSHOT_RESULT *out );
bool    snapshot_name_parse ( const char *file, const char *cap_name,
                              size_t *stamp_len, const char **tag );
int     snapshot_list_sorted ( const char *cap_name, char ***out );
bool    player_snapshot_tagged ( const char *name, const char *tag,
                                 SNAPSHOT_RESULT *out );
void    snapshot_list_free   ( char **names, int count );
/* recovery.c: the ledger nothing rolls back (player/recovery/) */
#define RECOVERY_DIR     "../player/recovery/"
/* The longest a character's Fixes list may grow (fixes.c): login fix ids
   and the marks of receipts still open. Spent marks are dropped. */
#define PLAYER_FIXES_MAX    16000
#define RECOVERY_NONE       0
#define RECOVERY_PENDING    1
#define RECOVERY_COMMITTED  2
#define RECOVERY_REJECTED   3
#define RECOVERY_ABANDONED  4               /* pending, never reached the file */
#define DURABLE_FAILED      0               /* the old file is still in place */
#define DURABLE_OK          1
#define DURABLE_UNCERTAIN   2               /* in place, not confirmed on disk */
bool    recovery_fault        ( const char *point );
bool    durable_close         ( FILE *fp );
bool    durable_dir_sync      ( const char *path );
int     durable_commit        ( FILE *fp, const char *temp_path, const char *path );
void    recovery_reconcile_login ( CHAR_DATA *ch );
bool    recovery_ensure_dir   ( const char *path );
/* renames.c: RENAME's record; an old name stays its character's. */
bool    rename_current_name   ( const char *name, char *out, size_t size );
bool    rename_retired        ( const char *name );
bool    rename_ledger_known   ( void );
bool    rename_record         ( const char *old_name, const char *new_name );
bool    rename_follow_words   ( const char *list, char *out, size_t size );
void    recovery_boot         ( void );
bool    recovery_record       ( const char *event, const char *state,
                                const char *player, const char *request,
                                const char *kind, const char *actor,
                                const char *detail );
int     recovery_request_state ( const char *request );
long    recovery_sequence     ( void );
const char *recovery_uid      ( const char *name );
bool    recovery_snapshot_uid ( const char *snapname, char *out, size_t size );
bool    recovery_reinstate_uid( const char *name, const char *uid, const char *why );
void    recovery_player_login ( CHAR_DATA *ch, bool new_character );
bool    recovery_player_retire ( const char *name, const char *why );
/* corpses.c: a player's corpse outlasts a restart, as it actually is */
#define PC_CORPSE_TICKS  10080          /* a week of minute ticks */
typedef struct corpse_record
{
    char  id[32];
    char  owner[16];
    char  uid[24];
    char  snapshot[MAX_INPUT_LENGTH];   /* the death snapshot, or "-" */
    char  state[16];                    /* live, or why it was archived */
    char  why[128];
    int   room;
    int   level;
    int   timer;
    int   objects;                      /* every object inside, at any depth */
    long  died;
    long  saved;
    bool  owned;
} CORPSE_RECORD;
void    corpse_registry_died          ( CHAR_DATA *ch, OBJ_DATA *corpse,
                                        const char *snapshot );
void    corpse_note_change            ( OBJ_DATA *container, OBJ_DATA *obj,
                                        bool in );
void    corpse_registry_touched       ( OBJ_DATA *corpse, const char *why );
/* resurrect.c: a corpse's contents to their owner, on the disk or not at
   all -- ACCEPT and RAISE DEAD. Answers a DURABLE_* status, or this when
   nothing was begun. */
#define CORPSE_GIVE_REFUSED  (-1)
int     corpse_give_to_owner    ( CHAR_DATA *owner, OBJ_DATA *corpse, const char *spell,
                                  const char *by, bool only_what_fits, const char *fault_point,
                                  OBJ_DATA **moved, int max_moved, int *given,
                                  char *op, size_t opsize, char *why, size_t whysize );
void    resurrect_corpse_owner  ( OBJ_DATA *corpse, char *out, size_t size );
void    resurrect_forget_corpse ( OBJ_DATA *obj );
CHAR_DATA *resurrect_find_owner ( const char *name );
bool    corpse_registry_hold    ( OBJ_DATA *corpse, char *id, size_t size );
void    corpse_registry_unhold  ( OBJ_DATA *corpse );
void    corpse_registry_pending     ( OBJ_DATA *corpse, const char *op );
bool    corpse_registry_is_pending  ( OBJ_DATA *corpse );
bool    corpse_registry_settling    ( OBJ_DATA *obj );
bool    corpse_registry_may_save    ( CHAR_DATA *ch );
bool    corpse_registry_holds_still ( CHAR_DATA *ch );
bool    corpse_registry_refuses_trade( CHAR_DATA *ch, CHAR_DATA *other );
void    corpse_registry_owner_saved ( CHAR_DATA *ch );
void    corpse_registry_death_settle( CHAR_DATA *ch );
bool    corpse_registry_reconcile_login( CHAR_DATA *ch, const char *op );
void    corpse_registry_login       ( CHAR_DATA *ch );
void    corpse_registry_moved         ( OBJ_DATA *corpse );
void    corpse_registry_making        ( bool making );
void    corpse_registry_forget_player ( const char *name );
void    corpse_registry_boot          ( void );
void    corpse_registry_update        ( void );
const char *playlog_cause            ( void );
void    corpse_registry_flush_all     ( void );
void    corpse_registry_list          ( CHAR_DATA *ch, const char *name );
bool    corpse_record_path            ( const char *owner, const char *id,
                                        char *path, size_t size, bool *live,
                                        CORPSE_RECORD *rec );
int     corpse_file_write  ( const char *path, const CORPSE_RECORD *rec,
                             OBJ_DATA *contents );
int     corpse_file_read   ( const char *path, CORPSE_RECORD *rec,
                             OBJ_DATA **contents, char *why, size_t why_size );
int     corpse_file_header ( const char *path, CORPSE_RECORD *rec );
/* restores.c: player restores asked for through git */
void    restores_boot                 ( void );
void    restores_login                ( CHAR_DATA *ch );
bool    player_fix_has                ( CHAR_DATA *ch, const char *id );
bool    player_fix_record             ( CHAR_DATA *ch, const char *id );
bool    player_fix_can_record         ( CHAR_DATA *ch, const char *id );
char *  read_whole_line               ( FILE *fp );
void    player_fix_forget             ( CHAR_DATA *ch, const char *id );
int     player_file_fix_has           ( const char *name, const char *id );
int     snapshot_read_gear     ( CHAR_DATA *ch, const char *path,
                                 char *why, size_t why_size, OBJ_DATA **list );
void    snapshot_discard_gear  ( OBJ_DATA *list );
int     snapshot_read_stash    ( CHAR_DATA *ch, const char *path,
                                 char *why, size_t why_size, OBJ_DATA **list );
int     gear_restore_from_file ( CHAR_DATA *ch, const char *path,
                                 char *why, size_t why_size );
bool    file_write_finished ( FILE *fp );
bool    temp_file_commit ( FILE *fp, const char *temp_path,
                           const char *path );
void    gainlist_by_trainer ( CHAR_DATA *ch, char *argument );
void    abilities_oracle_summary ( CHAR_DATA *ch, char *out, size_t size );
bool    is_psionic_sn   ( int sn );
void    watch_log       ( CHAR_DATA *ch, const char *fmt, ... );
bool    room_hides_from_log ( ROOM_INDEX_DATA *room );
bool    save_notes      ( void );
void    note_unpost     ( NOTE_DATA *pnote );
void    note_discard    ( CHAR_DATA *ch );
/* A note's place is (date_stamp, seq); a cursor's seq of NOTE_SEQ_ALL,
   from a player file saved before seq, reads everything at its stamp. */
#define NOTE_SEQ_ALL    LONG_MAX
extern long note_seq_top;
long    note_next_seq   ( void );
time_t  note_next_stamp ( void );
NOTE_DATA *note_next_unread ( CHAR_DATA *ch );
bool    note_unread     ( const CHAR_DATA *ch, const NOTE_DATA *pnote );
void    note_mark_read  ( CHAR_DATA *ch, const NOTE_DATA *pnote );
int     notes_follow_renames ( void );
void    check_sex       ( CHAR_DATA *ch);
void    add_follower    ( CHAR_DATA *ch, CHAR_DATA *master );
void    stop_follower   ( CHAR_DATA *ch );
void    nuke_pets       ( CHAR_DATA *ch );
void    die_follower    ( CHAR_DATA *ch );
void    release_followers ( CHAR_DATA *ch );
bool    is_same_group   ( CHAR_DATA *ach, CHAR_DATA *bch );
void    wizinfo         ( const char *info, int level );
void    wizinfo_unpublished ( const char *info, int level );
void    send_info       ( char *argument );
void    write_web_admin_event ( const char *channel, const char *message,
                                int level );

/*
 * Recent-login journal, appended by comm.c and read back by do_lastlog.
 * do_sockets can only report a host while its descriptor is still connected,
 * and log_string writes to stderr (journald under systemd), which the game
 * cannot read back, so recent logins are recorded here instead.  The file
 * lives under log/, which .gitignore excludes, because these records contain
 * player IP addresses.
 */
/*
 * value[4] of a drink container or a food item: 1 means its supply never
 * runs down. It lives in value[4] because that slot is unused by both
 * types, whereas value[0] is a drink's capacity and a meal's hours of
 * nourishment -- marking endlessness there would feed the eater -1 hours.
 * Keeping it in the object data means a builder can make another endless
 * item without anyone editing C.
 */
#define VAL_ENDLESS_SLOT        4
#define VAL_ENDLESS             1

/*
 * The dashboard tails this file. The game also keeps writing to stderr,
 * which systemd captures into the journal, so both views work: the
 * journal keeps timestamps, boot tagging and rotation, and the file is
 * what the Live Logs page can actually read.
 */
/*
 * A character is handed a weapon at creation, so they should be able to
 * hit something with it. The class groups leave the matching skill at 1%,
 * which meant a new mage or necromancer missed a rabbit essentially every
 * swing -- the customization path already granted 40, and only players who
 * customized ever got it.
 */
#define STARTING_WEAPON_SKILL   40
#define STARTING_RECALL_SKILL   50

/* Where this game draws the newbie line: rooms flagged ROOM_NEWBIES_ONLY
   turn away anyone above it (newbie_room_refuses in handler.c, the one
   test). It was 5 in can_see_room and 10 everywhere else until
   2026-11-12; 10 is the line Mud School's own refusal names. */
#define LEVEL_NEWBIE             10

#define GAME_LOG_FILE           "../log/toc.log"
/* toc.log and the dashboard's event log are cut to their newest half past
   this (log_string, webadmin_event_log): GitHub refuses a file over 100 MB,
   and the state sync commits both whole. TOC_LOG_TRIM_BYTES for tests. */
#define GAME_LOG_MAX            ( 32L * 1024 * 1024 )
#define LOG_SUMMARY_FILE        "../log/toc-summary.tsv"
#define LOG_DIGEST_GAME         0       /* toc.log: "<ctime> :: text" */
#define LOG_DIGEST_EVENTS       1       /* webadmin-events.tsv: epoch, channel, level, text */
long    log_trim_limit          ( void );
#define LOG_TRIM_SKIPPED        0       /* nothing to cut, or waiting after a failure */
#define LOG_TRIM_CUT            1
#define LOG_TRIM_FAILED         (-1)
#define LOG_TRIM_RETRY_SECS     600     /* a failed cut is not tried again sooner */
int     log_file_keep_tail      ( const char *path, long keep, int digest );

#define LOGIN_JOURNAL_FILE      "../log/logins.tsv"
#define CHANNEL_JOURNAL_FILE    "../log/channels.tsv"
#define CHANNEL_JOURNAL_KEEP    400
#define CHANNEL_JOURNAL_MAX     800
#define CHANNEL_JOURNAL_LINE    512
#define LOGIN_JOURNAL_KEEP      200
#define LOGIN_JOURNAL_MAX       400
#define LOGIN_JOURNAL_LINE      192
bool    proxy_header_accept ( DESCRIPTOR_DATA *d, const char *line );
const char *conn_kind_name  ( CONN_KIND kind );
bool    descriptor_hung_up  ( DESCRIPTOR_DATA *d );
void    announce_to_world   ( const char *who, const char *message );
void    record_login    ( const char *name, const char *host,
                          const char *event );
void    record_logout   ( const char *name, const char *host,
                          const char *event, long duration );

/* act_info.c */
void    set_title       ( CHAR_DATA *ch, char *title );
void    set_class_title ( CHAR_DATA *ch, bool force );
bool    help_word_is_keyword ( CHAR_DATA *ch, const char *word );

/* achievements.c */
void    achievement_check_state ( CHAR_DATA *ch, bool announce );
void    achievement_check_economy ( CHAR_DATA *ch, bool announce );
void    achievement_record_kill ( CHAR_DATA *killer, CHAR_DATA *victim );
bool    achievement_boss_vnum ( int vnum );
void    achievement_record_quest ( CHAR_DATA *ch );
void    achievement_record_death ( CHAR_DATA *ch );
void    achievement_record_event ( CHAR_DATA *ch, achievement_event_type event,
                                    bool announce );
void    achievement_record_room ( CHAR_DATA *ch, int room_vnum, bool announce );
void    achievement_record_object ( CHAR_DATA *ch, int object_vnum, bool announce );
void    achievement_write_char ( CHAR_DATA *ch, FILE *fp );
void    achievement_load_earned ( CHAR_DATA *ch, const char *key, time_t earned );
int     achievement_earned_count ( const CHAR_DATA *ch );
int     achievement_catalog_count ( void );
int     achievement_points ( const CHAR_DATA *ch );
void    achievement_count ( CHAR_DATA *ch, achievement_counter counter,
                            long amount );
bool    achievement_note ( CHAR_DATA *ch, achievement_set set, long id );
void    achievement_record_room_visit ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
void    achievement_party_count ( CHAR_DATA *killer, ROOM_INDEX_DATA *room,
                                  achievement_counter counter );
void    achievement_party_event ( CHAR_DATA *killer, ROOM_INDEX_DATA *room,
                                  achievement_event_type event );
void    achievement_record_heal ( CHAR_DATA *ch, CHAR_DATA *victim, int before );
void    heal_spell_apply        ( CHAR_DATA *ch, int level, CHAR_DATA *victim );
void    achievement_record_cure ( CHAR_DATA *ch, CHAR_DATA *victim );
void    achievement_record_psionic ( CHAR_DATA *ch, int sn );
void    achievement_record_hyrule_chest ( CHAR_DATA *ch, int dungeon );
int     achievement_hyrule_piece_credit ( CHAR_DATA *ch );
void    disaster_dragon_struck ( CHAR_DATA *ch, CHAR_DATA *victim );
void    achievement_load_count ( CHAR_DATA *ch, const char *name, long value );
void    achievement_load_set ( CHAR_DATA *ch, FILE *fp );
bool    achievement_set_token ( const char *word, int set, long *first, long *last );
void    achievement_load_spent ( CHAR_DATA *ch, FILE *fp );
void    achievement_free ( CHAR_DATA *ch );
long    achievement_marks ( const CHAR_DATA *ch );
long    achievement_area_id ( const AREA_DATA *area );
int     achievement_season_ids_migrate ( CHAR_DATA *ch );
bool    achievement_set_has ( const CHAR_DATA *ch, achievement_set set, long id );
int     achievement_set_size ( const CHAR_DATA *ch, achievement_set set );
bool    achievement_set_remove ( CHAR_DATA *ch, achievement_set set, long id );
int     achievement_set_clear ( CHAR_DATA *ch, achievement_set set );
bool    achievement_room_counts ( const ROOM_INDEX_DATA *room );
void    do_redeem ( CHAR_DATA *ch, char *argument );

/* quest.c */
void    quest_record_kill ( CHAR_DATA *killer, CHAR_DATA *victim );
void    quest_handle_logout ( CHAR_DATA *ch );

/* act_move.c */
void    move_char       ( CHAR_DATA *ch, int door, bool follow );
ROOM_INDEX_DATA *recall_room ( CHAR_DATA *ch );
void    recall_char_to_temple ( CHAR_DATA *ch );
bool    is_invulnerable ( CHAR_DATA *ch );
ROOM_INDEX_DATA *random_scatter_room ( const AREA_DATA *area );
ROOM_INDEX_DATA *random_room_index ( void );   /* db.c: any world room, evenly */
MOB_INDEX_DATA  *random_mob_index ( void );    /* db.c: any mobile prototype, evenly */
ROOM_INDEX_DATA *random_room_where ( bool (*ok)( ROOM_INDEX_DATA *room ) );
void    room_index_forget ( ROOM_INDEX_DATA *room );
void    count_components ( int *herbs, int *comps );
bool    is_forage_obj ( const OBJ_DATA *obj );
void    component_scatter ( bool always );
int     forage_relocate_stale ( int *herbs, int *comps );
void    forage_announce ( int moved_herbs, int moved_comps, int laid_herbs, int laid_comps );
int     telnet_count_players ( void );
int     telnet_count_mortals ( void );

/* Defined in update.c, beside the scatterer that enforces them: how many
   may lie on the ground at once (owner, 2026-11-13: more common, and
   never rotting, but not without end). Carried and stashed ones do not
   count. */
#define HERB_CEILING           150
#define COMPONENT_CEILING      100
bool    room_allows_recall_point ( ROOM_INDEX_DATA *room );
void    recheck_sneak   ( CHAR_DATA *ch );
RID     *get_random_room( CHAR_DATA *ch );

/* act_obj.c */
bool    can_loot           (CHAR_DATA *ch, OBJ_DATA *obj);
const char *loot_refusal   (CHAR_DATA *ch, OBJ_DATA *obj);
void    get_obj            ( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container );
void    do_bounce          (OBJ_DATA *obj);
void    add_money          (CHAR_DATA *ch, long amount);
long    query_gold         (CHAR_DATA *ch);
long    coins_to_copper    (const CHAR_DATA *ch);
bool    has_enough_gold    (const CHAR_DATA *ch, long gold_cost);
bool    has_enough_copper  (const CHAR_DATA *ch, long copper);
bool    spend_copper       (CHAR_DATA *ch, long copper);
bool    gain_copper        (CHAR_DATA *ch, long copper);
int     query_carry_copper (CHAR_DATA *ch, long copper);
bool    can_adjust_coin_balance (const CHAR_DATA *ch, long amount, int coin_type);
bool    adjust_coin_balance (CHAR_DATA *ch, long amount, int coin_type);
void    sanitize_carried_money (CHAR_DATA *ch);
void    format_price    (long copper_amount, char *buf, size_t buf_size);
void    format_coins       (long copper_amount, char *buf, size_t buf_size);
int     query_carry_weight ( CHAR_DATA *ch);
int     query_carry_coins  ( CHAR_DATA *ch, long amount);

/* comm.c */
void    show_string     ( struct descriptor_data *d, char *input);
bool    queue_alias_input ( DESCRIPTOR_DATA *d,
                            char (*lines)[MAX_INPUT_LENGTH], int count );
void    close_socket    ( DESCRIPTOR_DATA *dclose );
void    write_to_buffer ( DESCRIPTOR_DATA *d, const char *txt, int length );
void    do_check_psi    ( CHAR_DATA *ch, char *argument );
int     psionic_remort_grant ( CHAR_DATA *ch );
int     grant_psionics  ( CHAR_DATA *ch, int chance, bool force_grant );
void    psionic_login   ( CHAR_DATA *ch );
bool    is_training_dummy  ( CHAR_DATA *ch );
bool    dummy_absorb       ( CHAR_DATA *ch, CHAR_DATA *victim, int dam,
                             int dt );
void    dummy_defended     ( CHAR_DATA *ch, CHAR_DATA *victim,
                             int dt, int how );
bool    dummy_skips_defence( CHAR_DATA *victim );
bool    dummy_round_limit  ( CHAR_DATA *ch, CHAR_DATA *victim );
bool    dummy_holds_fire   ( CHAR_DATA *ch );
void    dummy_left_yard    ( CHAR_DATA *ch );
bool    dummy_blocks_improve( CHAR_DATA *ch );
long    dummy_typical_hp   ( int level );
long    dummy_typical_blow ( int level );
void    gmcp_send_affects  ( DESCRIPTOR_DATA *d );
void    gmcp_send_quest    ( DESCRIPTOR_DATA *d );
void    gmcp_send_target   ( DESCRIPTOR_DATA *d );
void    gmcp_send_online   ( DESCRIPTOR_DATA *d );
void    gmcp_send_chars    ( DESCRIPTOR_DATA *d );
void    gmcp_send_items    ( DESCRIPTOR_DATA *d );
void    gmcp_send_lag      ( DESCRIPTOR_DATA *d );
void    gmcp_send_group    ( DESCRIPTOR_DATA *d );
void    gmcp_send_achievement ( CHAR_DATA *ch, const char *title,
                             const char *description, int points,
                             int total );
void    gmcp_send_channel  ( DESCRIPTOR_DATA *d, const char *channel,
                             const char *speaker, const char *text );
/* Mudlet's extras (2026-11-07): Discord status, sounds, GMCP login. */
void    gmcp_send_discord  ( DESCRIPTOR_DATA *d );
void    gmcp_play_sound    ( CHAR_DATA *ch, const char *sound );
void    gmcp_login_result  ( DESCRIPTOR_DATA *d, bool success, const char *message );
void    gmcp_maybe_offer_login( DESCRIPTOR_DATA *d );
void    gmcp_login_begin   ( DESCRIPTOR_DATA *d, const char *account, const char *password );
void    gmcp_login_after_nanny( DESCRIPTOR_DATA *d );
void    gmcp_login_start   ( DESCRIPTOR_DATA *d );
void    gmcp_login_forget  ( DESCRIPTOR_DATA *d );
const char *client_describe( const DESCRIPTOR_DATA *d, char *buf, size_t size );
void    channel_history_add ( const char *channel, CHAR_DATA *ch,
                              const char *text );
void    tell_history_add ( CHAR_DATA *ch, const char *line );
/* IGNORE (act_comm.c): who a player will not hear. */
#define IGNORE_MAX 20
bool    is_ignoring      ( CHAR_DATA *listener, CHAR_DATA *speaker );
bool    ignore_has_name  ( CHAR_DATA *listener, const char *name );
void    ignore_load      ( CHAR_DATA *ch, const char *text );
void    ignore_follow_renames ( void );
void    psionic_sync_known ( CHAR_DATA *ch );
bool    normalize_psionic_arguments ( const char *argument, char *output, size_t length, char *invalid );
/* Dynamic-string aware output helpers. */
void    send_to_char_dstring ( const DString *txt, CHAR_DATA *ch );
void    send_to_char         ( const char *txt, CHAR_DATA *ch );
void    write_to_buffer_raw  ( const char *txt, CHAR_DATA *ch );
void    send_to_room    ( const char *txt, int vnum );
void    page_to_char    ( const char *txt, CHAR_DATA *ch );
void    act             ( const char *format, CHAR_DATA *ch, const void *arg1, const void *arg2, int type );
void    door_noun       ( const char *keywords, char *out, size_t size );
bool    stash_meant     ( CHAR_DATA *ch, const char *word, OBJ_DATA *container );
void    object_phrase   ( const char *argument, char *out, size_t size );
void    manipulation_argument ( const char *argument, char *arg );
void    act_new         ( const DString *format, CHAR_DATA *ch, const void *arg1, const void *arg2, int type, int min_pos);
void    act_new_cstr    ( const char *format, CHAR_DATA *ch, const void *arg1, const void *arg2, int type, int min_pos);
void    act_speech      ( const char *format, CHAR_DATA *ch, const void *arg1, const void *arg2, int type, int min_pos );
char * speak_filter    (CHAR_DATA *ch, const char *str);
char * drunk_speak     (const char *str);
void    make_descriptor ( DESCRIPTOR_DATA *dnew, int desc );

/* gmcp.c */
void    gmcp_on_enabled      ( DESCRIPTOR_DATA *d );
void    gmcp_on_disabled     ( DESCRIPTOR_DATA *d );
void    gmcp_handle_message  ( DESCRIPTOR_DATA *d, const char *message );
void    gmcp_send_character  ( DESCRIPTOR_DATA *d );
void    gmcp_send_room       ( DESCRIPTOR_DATA *d );

/* db.c */
void    boot_db         ( void );
void    area_update     ( void );
CD * create_mobile   ( MOB_INDEX_DATA *pMobIndex );
void    clone_mobile    ( CHAR_DATA *parent, CHAR_DATA *clone);
OD * create_object   ( OBJ_INDEX_DATA *pObjIndex, int level );
void    clone_object    ( OBJ_DATA *parent, OBJ_DATA *clone );
void    create_room     ( int vnum );
void    clear_char      ( CHAR_DATA *ch );
void    free_char       ( CHAR_DATA *ch );
CHAR_DATA *player_in_game ( const char *name, bool *logging_in );
CHAR_DATA *offline_player_load ( DESCRIPTOR_DATA *d, const char *name,
                                 const char **why );
char * get_extra_descr ( const char *name, EXTRA_DESCR_DATA *ed );
MID * get_mob_index   ( int vnum );
OID * get_obj_index   ( int vnum );
RID * get_room_index  ( int vnum );
char    fread_letter    ( FILE *fp );
/* Armed by load_char_obj while it reads a player file: a malformed number
   there abandons that file instead of exiting the game (db.c). */
extern jmp_buf *fread_player_trap;
/* Armed while objects are read aside (a corpse, a snapshot): a malformed
   value makes that file unreadable, never the game's end (db.c). */
extern jmp_buf *fread_aside_trap;
bool    player_file_unreadable( const CHAR_DATA *ch );
/* player_file_presence(): only ABSENT is a free name. */
#define PLAYER_FILE_ABSENT   0
#define PLAYER_FILE_PRESENT  1
#define PLAYER_FILE_UNKNOWN  2
int     player_file_presence( const char *name );
bool    player_unarchive( const char *name );
const char *player_file_read_path( const char *name, char *out, size_t size );
void    player_archive_dormant( void );
/* A character's serial: unique, wide, never the Id (save.c). */
#define PLAYER_SERIAL_FIRST  65536
#define PLAYER_SERIAL_LAST   0x3fffffff     /* number_range's 30 bits */
int     player_serial( CHAR_DATA *ch );
bool    player_identity_login( CHAR_DATA *ch, bool new_character );
void    player_serial_boot( void );
void    player_serial_rename( const char *old_name, const char *new_name );
/* A quest's recovery token, bound to its questor's serial (quest.c). */
bool    quest_token_bound( const OBJ_DATA *obj );
bool    quest_token_owned_by( const OBJ_DATA *obj, CHAR_DATA *ch );
int     quest_token_rebind_legacy( CHAR_DATA *ch );
int     fread_number    ( FILE *fp );
long    fread_long      ( FILE *fp );
int     fireball_damage_roll ( int level );
long    fread_flag      ( FILE *fp );
char * fread_string    ( FILE *fp );
char * fread_string_eol ( FILE *fp );
void    fread_to_eol    ( FILE *fp );
char * fread_word      ( FILE *fp );
long    flag_convert    ( char letter);
void * alloc_mem       ( int sMem );
void * alloc_perm      ( int sMem );
void    free_mem        ( void *pMem, int sMem );
bool    craft_recipe_book ( CHAR_DATA *ch, OBJ_DATA *obj );
char * str_dup         ( const char *str );
char *  str_perm        ( const char *str );
void    free_string     ( char *pstr );
AFFECT_DATA    *new_affect          ( void );
void           free_affect          ( AFFECT_DATA* pAf );
bool    is_perm_memory  ( const void *pMem );
/* recycle.c: the system allocator, with characters, objects and
   descriptors released at the top of the next pass of the game loop. */
CHAR_DATA *char_data_new    ( void );
void    char_data_release   ( CHAR_DATA *ch );
bool    char_data_released  ( const CHAR_DATA *ch );
OBJ_DATA *obj_data_new      ( void );
void    obj_data_release    ( OBJ_DATA *obj );
bool    obj_data_released   ( const OBJ_DATA *obj );
DESCRIPTOR_DATA *descriptor_data_new ( void );
void    descriptor_data_release ( DESCRIPTOR_DATA *d );
EXTRA_DESCR_DATA *extra_descr_new ( void );
void    extra_descr_release ( EXTRA_DESCR_DATA *ed );
void    recycle_flush       ( void );
/*
 * Liveness (recycle.c, memtrack.c). A character, object or descriptor is
 * registered by address when it is made, marked dead when handed to
 * recycle.c -- which keeps the block whole in quarantine for
 * MEM_QUARANTINE_SECS -- and forgotten when it is freed. *_liveness() looks
 * the address up and never reads it: MEM_STATE_LIVE for NULL and anything
 * made and not released; MEM_STATE_DEAD for a block in quarantine, whose
 * own fields are still safe to read; MEM_STATE_FREED for anything else --
 * freed, reused by another kind, or never made here (a stand-in on the
 * stack or a static not in use) -- which must never be read. *_is_live()
 * is "LIVE". An address freed and reused by the same kind reads LIVE again
 * by address; mem_ref_liveness() asks with the MEM_REF kept beside the
 * pointer, and answers MEM_STATE_REUSED when the address's serial is no
 * longer the one the pointer was set with. The MEM_ALIVE_/MEM_DEAD_ tags
 * are kept for a debugger, and decide nothing.
 */
#define MEM_STATE_FREED         0
#define MEM_STATE_LIVE          1
#define MEM_STATE_DEAD          2
#define MEM_STATE_REUSED        3
#define MEM_ALIVE_CHAR          0x43484152u     /* "CHAR" */
#define MEM_DEAD_CHAR           0xDEADC4A2u
#define MEM_ALIVE_OBJ           0x4F424A21u     /* "OBJ!" */
#define MEM_DEAD_OBJ            0xDEAD0B1Au
#define MEM_ALIVE_DESC          0x44455343u     /* "DESC" */
#define MEM_DEAD_DESC           0xDEADDE5Cu
#define MEM_QUARANTINE_SECS     60      /* TOC_MEM_QUARANTINE_SECS overrides */
#define MEM_QUARANTINE_MAX      8192    /* past it the oldest is freed */
bool    char_is_live        ( const CHAR_DATA *ch );
bool    obj_is_live         ( const OBJ_DATA *obj );
bool    desc_is_live        ( const DESCRIPTOR_DATA *d );
int     char_liveness       ( const CHAR_DATA *ch );
int     obj_liveness        ( const OBJ_DATA *obj );
int     desc_liveness       ( const DESCRIPTOR_DATA *d );
/* A stored pointer and its MEM_REF: MEM_STATE_REUSED, or what the address
   says. A ref whose ptr is not `p' (written by hand) is checked by address. */
int     mem_ref_liveness    ( const void *p, const MEM_REF *ref, int kind );
void    mem_ref_note        ( MEM_REF *ref, const void *p, int kind );
/* A character, object or descriptor on the stack or in a static, registered
   while it is in use, so it reads live and is never released. */
void    mem_standin_begin   ( const void *p, int kind );
void    mem_standin_end     ( const void *p );
void    recycle_standins    ( long *now, long *ever );
/* Write a long-lived pointer field and its MEM_REF together (`holder' is
   evaluated twice, `value' once). The only way to set the fields named in
   tests/test_memory_serials.py. */
#define SET_CHAR_REF( holder, field, value ) \
    do { CHAR_DATA *set_ref_value_ = (value); \
         (holder)->field = set_ref_value_; \
         mem_ref_note( &(holder)->field##_ref, set_ref_value_, \
                       MEMTRACK_KIND_CHAR ); } while ( 0 )
#define SET_DESC_REF( holder, field, value ) \
    do { DESCRIPTOR_DATA *set_ref_value_ = (value); \
         (holder)->field = set_ref_value_; \
         mem_ref_note( &(holder)->field##_ref, set_ref_value_, \
                       MEMTRACK_KIND_DESC ); } while ( 0 )
#define SET_OBJ_REF( holder, field, value ) \
    do { OBJ_DATA *set_ref_value_ = (value); \
         (holder)->field = set_ref_value_; \
         mem_ref_note( &(holder)->field##_ref, set_ref_value_, \
                       MEMTRACK_KIND_OBJ ); } while ( 0 )
void    recycle_tracked     ( long *live, long *dead );
void    recycle_label_char  ( const CHAR_DATA *ch );
bool    recycle_dead_label  ( const void *ptr, char *out, size_t size, int *level );
void    recycle_stats       ( int *held, long *oldest_secs, long *freed,
                              int *window_secs, int *cap );
/* memguard.c: the once-a-second pointer sweep and its hot-spot guards. */
void    memguard_sweep      ( void );
bool    memguard_fighting_ok ( CHAR_DATA *ch );
bool    memguard_hunting_ok ( CHAR_DATA *ch );
bool    memguard_hunter_slot_ok ( int slot );
bool    memguard_reply_ok   ( CHAR_DATA *ch );
bool    memguard_descriptor_ok ( DESCRIPTOR_DATA *d );
int     number_fuzzy    ( int number );
int     number_range    ( int from, int to );
int     number_percent  ( void );
int     number_door     ( void );
int     number_bits     ( int width );
int     number_mm       ( void );
int     dice            ( int number, int size );
int     interpolate     ( int level, int value_00, int value_32 );
void    smash_tilde     ( char *str );
bool    str_cmp         ( const char *astr, const char *bstr );
bool    str_prefix      ( const char *astr, const char *bstr );
bool    str_infix       ( const char *astr, const char *bstr );
int     str_counter     ( const char *astr, const char *bstr );
bool    str_suffix      ( const char *astr, const char *bstr );
char * capitalize      ( const char *str );
bool    append_file     ( CHAR_DATA *ch, char *file, char *str );
void    bug             ( const char *str, int param );
void    log_string      ( const char *str );
int     calc_modifier   (int apply_stats, int item_type, int nr_rolls);
int     calc_apply_stats ( void );
void    tail_chain      ( void );
void    update_relics   ( void );
void    respawn_relic   ( int i );

/* fight.c */
bool    check_aggrostab  (CHAR_DATA *ch, CHAR_DATA *victim );
void    aggrostab        (CHAR_DATA *ch, CHAR_DATA *victim );
bool    check_hate       (CHAR_DATA *ch, CHAR_DATA *vict );
bool    is_safe         (CHAR_DATA *ch, CHAR_DATA *victim );
bool    is_safe_spell   (CHAR_DATA *ch, CHAR_DATA *victim, bool area );
void    violence_update ( void );
void    multi_hit       ( CHAR_DATA *ch, CHAR_DATA *victim, int dt );
void    one_hit         ( CHAR_DATA *ch, CHAR_DATA *victim, int dt );
void    raw_kill        ( CHAR_DATA *ch, CHAR_DATA *victim );
bool    hyrule_defies_instant_death ( CHAR_DATA *victim );
void    instant_kill_finish ( CHAR_DATA *ch, CHAR_DATA *victim );
int     hyrule_ganon_round_cap ( CHAR_DATA *victim );
bool    damage          ( CHAR_DATA *ch, CHAR_DATA *victim, int dam, int dt, int class );
double  blow_landed_expected ( CHAR_DATA *ch, CHAR_DATA *victim, double blow,
                               int dam_type, double *burn );
void    damage_drain_next ( int divisor );
void    update_pos      ( CHAR_DATA *victim );
void    stop_fighting   ( CHAR_DATA *ch, bool fBoth );
void    add_hate        ( CHAR_DATA *ch, CHAR_DATA *vict );
void    remove_hate     ( CHAR_DATA *ch, CHAR_DATA *vict );
void    remove_all_hates ( CHAR_DATA *ch );

/* handler.c */
void    show_obj_condition (OBJ_DATA *obj, CHAR_DATA *ch);
int     check_immune    (CHAR_DATA *ch, int dam_type);
int     material_lookup ( const char *name);
char* material_name   (int material);
int     race_lookup     ( const char *name);
int     class_lookup    ( const char *name);
int     guild_lookup    ( const char *name);
char* get_guildname   ( const int guild );
int     castle_lookup   ( const char *name);
char* get_castlename  ( const int guild );
int     get_skill       ( const CHAR_DATA *ch, int sn );
bool    skill_roll_sure ( CHAR_DATA *ch );
bool    has_full_kit    ( const CHAR_DATA *ch );
bool    skill_level_reached ( const CHAR_DATA *ch, int sn );
void    grant_full_kit  ( CHAR_DATA *ch );
bool    full_kit_skill  ( int sn );
void    full_kit_forget ( CHAR_DATA *ch );
int     full_kit_revoke ( CHAR_DATA *ch );
void    full_kit_login  ( CHAR_DATA *ch, bool new_character );
/* SET SKILL bulk modes (abilities.c, act_wiz.c do_sset). */
#define SSET_MODE_ALL       0
#define SSET_MODE_CLASS     1
#define SSET_MODE_REGULAR   2
#define SSET_MODE_PSIONICS  3
int     abilities_sset_mask ( CHAR_DATA *ch, int mode, bool *out );
void    duel_end        ( CHAR_DATA *ch );
void    duel_check      ( CHAR_DATA *ch );
bool    duel_pair       ( const CHAR_DATA *ch, const CHAR_DATA *victim );
bool    skill_roll_landed ( CHAR_DATA *ch, bool landed );
bool    skill_roll_missed ( CHAR_DATA *ch, bool missed );
bool    skill_untrained ( CHAR_DATA *ch, int learned );
int     get_weapon_sn   ( CHAR_DATA *ch );
int     get_weapon_skill ( CHAR_DATA *ch, int sn );
int     get_age         ( CHAR_DATA *ch );
void    reset_char      ( CHAR_DATA *ch );
void    pool_max_adjust ( CHAR_DATA *ch, int location, long long mod );
void    pool_carry_clear( CHAR_DATA *ch );
void    pool_set_base   ( CHAR_DATA *ch, int location, int value );
int     get_trust       ( const CHAR_DATA *ch );
bool    is_staff        ( const CHAR_DATA *ch );
int     staff_trust     ( const CHAR_DATA *ch );
bool    rank_protects   ( CHAR_DATA *ch, CHAR_DATA *victim );
bool    victim_outranks ( CHAR_DATA *ch, CHAR_DATA *victim );  /* act_wiz.c */
bool    flags_from_argument ( const char *argument, int current, int *result );

/*
 * Hero's grip belongs to a warrior who took the warrior guild too.
 * skill_table gates the class; it has no column for the guild, so that
 * half of the rule lives in code.
 */
bool    is_warrior_warrior  ( const CHAR_DATA *ch );
void    grant_heros_grip    ( CHAR_DATA *ch );
int     psionic_restore_known ( CHAR_DATA *ch );
bool    psionic_owed_by_remorts ( CHAR_DATA *ch );
bool    heros_grip_holds    ( CHAR_DATA *victim );
void    herbie_visit        ( CHAR_DATA *mob, CHAR_DATA *victim );
void    apply_class_weapon_profs ( CHAR_DATA *ch );
void    apply_class_and_guild_skills ( CHAR_DATA *ch );
const char *guild_group_name ( int guild );

/* Practice takes it to 75 in steps of 10.  The rest is earned in a
   fight, by being disarmed at and not letting go. */
#define HEROS_GRIP_PRACTICE_MAX     75
#define HEROS_GRIP_PRACTICE_GAIN    10

/* In-game building. */
#define BUILDER_AREA_FILE   "custom.are"
#define AREA_LIST_FILE      "area.lst"
/* Areas made with ANEW live apart from the shipped world, in a directory
   of their own with a list of their own, loaded after area.lst. Building
   then never edits area.lst -- which is code -- and the state sync can
   carry the whole directory to git, and deploys leave it alone. */
#define BUILT_AREA_DIR      "built"
#define BUILT_AREA_LIST     "built/built.lst"
bool    save_area_rooms ( AREA_DATA *pArea, char *why, size_t why_size );
bool    save_area_full  ( AREA_DATA *pArea, char *why, size_t why_size );
void    mob_index_set_wealth ( MOB_INDEX_DATA *pMobIndex, long total );
MOB_INDEX_DATA *new_mob_index ( int vnum, MOB_INDEX_DATA *copy_from );
bool    build_set_mob   ( CHAR_DATA *ch, char *argument );
bool    build_set_obj   ( CHAR_DATA *ch, char *argument );
bool    build_set_room  ( CHAR_DATA *ch, ROOM_INDEX_DATA *room, const char *field,
                          char *value, bool *changed );
void    build_forget_door ( ROOM_INDEX_DATA *room, int door );
bool    build_wizard_active ( CHAR_DATA *ch );
void    build_wizard_input  ( CHAR_DATA *ch, const char *line );
void    build_wizard_clear  ( CHAR_DATA *ch );
OBJ_INDEX_DATA *new_obj_index ( int vnum, OBJ_INDEX_DATA *copy_from );
AREA_DATA *area_for_vnum ( int vnum );
bool    area_is_buildable ( AREA_DATA *pArea );
bool    area_is_built   ( AREA_DATA *pArea );
bool    may_build_area   ( CHAR_DATA *ch, AREA_DATA *pArea );
bool    may_edit_room    ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
bool    append_area_to_list ( const char *list, const char *entry,
                              char *why, size_t why_size );
bool    is_loopback_ip  ( uint32_t ip );
extern bool dns_lookup_enabled;
bool  dns_check_name          args( ( const NET_ADDR *a ) );
/* connguard.c -- what the game does about addresses that connect and never play */
const char *conn_guard_admit  args( ( DESCRIPTOR_DATA *d, char *buf, size_t size ) );
void  conn_guard_trust        args( ( const NET_ADDR *addr, const char *who, int notice_level ) );
bool  conn_guard_trusted      args( ( uint32_t ip ) );
/* loginlock.c: wrong passwords, warnings and escalating lockouts */
void  login_lock_boot         args( ( void ) );
long  login_lock_remaining    args( ( const DESCRIPTOR_DATA *d ) );
void  login_lock_refusal      args( ( const DESCRIPTOR_DATA *d, char *buf, size_t size ) );
void  login_wrong_password    args( ( DESCRIPTOR_DATA *d, CHAR_DATA *ch ) );
void  login_lock_success      args( ( DESCRIPTOR_DATA *d, CHAR_DATA *ch ) );
bool  login_lock_lift         args( ( const NET_ADDR *a ) );
void  login_lock_report       args( ( CHAR_DATA *ch ) );
void  conn_guard_closed       args( ( DESCRIPTOR_DATA *d ) );
void  conn_guard_name_checked args( ( const NET_ADDR *addr, const char *host, int outcome ) );
const char *conn_guard_new_char args( ( DESCRIPTOR_DATA *d, const char *name, char *buf, size_t size ) );
void  conn_guard_tick         args( ( void ) );
void  conn_guard_boot         args( ( void ) );
void  conn_guard_report       args( ( CHAR_DATA *ch ) );
bool  conn_guard_allow        args( ( const char *text ) );
extern bool hyrule_exact_blow;
int     get_curr_stat   ( CHAR_DATA *ch, int stat );
int     get_level_stat  ( CHAR_DATA *ch, int stat );  /* gear, not spells: a level's roll */
int     get_max_train   ( CHAR_DATA *ch, int stat );
int     can_carry_n     ( CHAR_DATA *ch );
int     can_carry_w     ( CHAR_DATA *ch );
bool    is_name         ( const char *str, const char *namelist );
bool    is_full_name    ( char *str, char *namelist );
OBJ_DATA *get_manipulation_here( CHAR_DATA *ch, char *arg );
void    affect_to_char  ( CHAR_DATA *ch, AFFECT_DATA *paf );
void    affect_modify   ( CHAR_DATA *ch, AFFECT_DATA *paf, bool fAdd );
void    affect_to_obj   ( OBJ_DATA *obj, AFFECT_DATA *paf );
void    affect_remove   ( CHAR_DATA *ch, AFFECT_DATA *paf );
/* What grants a character each immunity now: race or prototype, immunity
   affects (`leaving` passed over once), worn gear, the Hero Quest. */
long    immunity_sources ( CHAR_DATA *ch, const AFFECT_DATA *leaving );
void    immunity_lift   ( CHAR_DATA *ch, long bits, const AFFECT_DATA *leaving );
void    immunity_rebuild ( CHAR_DATA *ch );
void    affect_remove_obj (OBJ_DATA *obj, AFFECT_DATA *paf );
void    affect_strip    ( CHAR_DATA *ch, int sn );
bool    is_affected     ( CHAR_DATA *ch, int sn );
void    affect_join     ( CHAR_DATA *ch, AFFECT_DATA *paf );
void    char_from_room  ( CHAR_DATA *ch );
void    char_to_room    ( CHAR_DATA *ch, ROOM_INDEX_DATA *pRoomIndex );
void    char_from_obj   ( OBJ_DATA *obj);
void    captive_dispose ( OBJ_DATA *obj);
void    char_to_obj     ( CHAR_DATA *ch, OBJ_DATA *obj);
void    obj_to_char     ( OBJ_DATA *obj, CHAR_DATA *ch );
void    obj_from_char   ( OBJ_DATA *obj );
int     apply_ac        ( OBJ_DATA *obj, int iWear, int type );
void    gear_file_armor ( CHAR_DATA *wearer, OBJ_DATA *obj );
OD * get_eq_char     ( const CHAR_DATA *ch, int iWear );
void    equip_char      ( CHAR_DATA *ch, OBJ_DATA *obj, int iWear );
void    unequip_char    ( CHAR_DATA *ch, OBJ_DATA *obj );
int     count_obj_list  ( OBJ_INDEX_DATA *obj, OBJ_DATA *list );
void    obj_from_room   ( OBJ_DATA *obj );
void    obj_to_room     ( OBJ_DATA *obj, ROOM_INDEX_DATA *pRoomIndex );
void    obj_to_obj      ( OBJ_DATA *obj, OBJ_DATA *obj_to );
bool    wear_requirements_quiet ( CHAR_DATA *ch, OBJ_DATA *obj );
bool    shield_hand_free ( CHAR_DATA *ch );
const char *secondary_weapon_refusal ( CHAR_DATA *ch, OBJ_DATA *obj );
bool    wear_slot_allowed_quiet ( CHAR_DATA *ch, OBJ_DATA *obj, int iWear );
void    obj_from_obj    ( OBJ_DATA *obj );
bool    obj_is_extension_bag ( const OBJ_DATA *obj );
bool    obj_contains_extension_bag ( const OBJ_DATA *obj );
int     obj_subtree_count ( const OBJ_DATA *obj );
int     obj_contained_count ( const OBJ_DATA *container );
OBJ_DATA *obj_extension_ancestor ( OBJ_DATA *obj );
void    extract_obj     ( OBJ_DATA *obj );
void    extract_obj_player  ( OBJ_DATA *obj );
void    extract_char    ( CHAR_DATA *ch, bool fPull );
extern  bool    extract_char_returning;
void    register_character( CHAR_DATA *ch );
void    unregister_character( CHAR_DATA *ch );
void    register_object ( OBJ_DATA *obj );
void    unregister_object ( OBJ_DATA *obj );
void    flush_container_lists ( void );
bool    write_to_descriptor ( DESCRIPTOR_DATA *d, const char *txt, int length );
bool    write_raw_to_descriptor ( DESCRIPTOR_DATA *d, const char *txt, int length );
CD * get_char_room   ( CHAR_DATA *ch, char *argument );
CD * get_char_world  ( CHAR_DATA *ch, char *argument );

#define FOR_EACH_CHARACTER(iter, ch) \
    for ( list_iterator_start( &(iter), &character_list ); \
          ( ( ch ) = (CHAR_DATA *) list_iterator_next( &(iter) ) ) != NULL; )
#define FOR_EACH_OBJECT(iter, obj) \
    for ( list_iterator_start( &(iter), &object_list ); \
          ( ( obj ) = (OBJ_DATA *) list_iterator_next( &(iter) ) ) != NULL; )
OD * get_obj_type    ( OBJ_INDEX_DATA *pObjIndexData );
OD * get_obj_list    ( CHAR_DATA *ch, char *argument, OBJ_DATA *list );
OD * get_obj_carry   ( CHAR_DATA *ch, char *argument );
OD * get_obj_wear    ( CHAR_DATA *ch, char *argument );
OD * get_obj_here    ( CHAR_DATA *ch, char *argument );
OD * get_obj_world   ( CHAR_DATA *ch, char *argument );
OD * create_money    ( int amount, int type );
int     get_obj_number  ( OBJ_DATA *obj );
int     get_obj_weight  ( OBJ_DATA *obj );
bool    room_is_dark    ( ROOM_INDEX_DATA *pRoomIndex );
bool    room_is_private ( ROOM_INDEX_DATA *pRoomIndex );
bool    can_enter_private_room ( CHAR_DATA *ch, ROOM_INDEX_DATA *pRoomIndex );
bool    hyrule_gate_refuses ( CHAR_DATA *ch, ROOM_INDEX_DATA *from,
                              ROOM_INDEX_DATA *to );
const HYRULE_DUNGEON_GATE *hyrule_dungeon_gate ( int level );
bool    hyrule_carries  ( CHAR_DATA *ch, int vnum );
bool    is_hyrule_bystander ( CHAR_DATA *victim );
bool    is_hyrule_guardian ( const CHAR_DATA *mob );     /* special.c */
double  guardian_special_expected_per_round ( CHAR_DATA *mob, CHAR_DATA *target ); /* special.c */
void    hyrule_note_striker ( CHAR_DATA *ch, CHAR_DATA *guardian ); /* hyrule.c */
bool    hyrule_struck_by ( const CHAR_DATA *guardian, CHAR_DATA *ch );
void    spellup_boot_check  ( void );       /* act_wiz.c: Hermie after a restart */
void    spellup_boot_update ( void );
void    game_reboot_close   ( void );       /* act_wiz.c: REBOOT's ending */
void    game_reboot_unattended ( void );    /* every player saved, then that */
bool    hyrule_holds_bound ( const OBJ_DATA *obj );       /* hyrule.c */
int     hyrule_guardian_key ( int level );
void    hyrule_guardian_slain ( CHAR_DATA *killer, CHAR_DATA *guardian );
bool    hyrule_chest_claim ( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container );
bool    hyrule_progression_tool ( int vnum );
bool    hyrule_shrugs_off  ( CHAR_DATA *victim );
bool    hyrule_tool_claim  ( CHAR_DATA *ch, OBJ_DATA *obj, OBJ_DATA *container );
void    hyrule_destroy_bound_within ( OBJ_DATA *obj );

/* hyrulelog.c: log/hyrule.tsv, Hyrule play for balance and trends */
void    hylog_moved         ( CHAR_DATA *ch );
void    hylog_session_end   ( CHAR_DATA *ch, const char *how );
void    hylog_gate          ( CHAR_DATA *ch, int level, const char *which, int need );
void    hylog_seal          ( CHAR_DATA *ch, OBJ_DATA *obj );
void    hylog_got           ( CHAR_DATA *ch, OBJ_DATA *obj );
void    hylog_claim         ( CHAR_DATA *ch, const char *what, int detail );
void    hylog_engage        ( CHAR_DATA *guardian, CHAR_DATA *ch );
void    hylog_guardian_down ( CHAR_DATA *ch, CHAR_DATA *guardian );
void    hylog_flee          ( CHAR_DATA *ch, CHAR_DATA *foe );
void    hylog_death         ( CHAR_DATA *killer, CHAR_DATA *victim );
void    hylog_room_cleared  ( CHAR_DATA *ch, ROOM_INDEX_DATA *room, bool foe_died );
void    hylog_crumbled      ( CHAR_DATA *ch, int dungeon, int maps, int compasses,
                              int keys, int guardian_keys, bool leaving,
                              unsigned of_mask );
const char *playlog_how     ( CHAR_DATA *ch );
/* Why something is happening when no command explains it -- a death, a
   login, a walk, an autoloot -- for the "how" of the journals' rows.
   Returns the reason it replaces; put that back after. */
const char *playlog_reason  ( const char *why );
void    playlog_from        ( const char *where );
const char *playlog_from_where( void );     /* what playlog_from last named, or "" */
void    playlog_got         ( CHAR_DATA *ch, OBJ_DATA *obj );
void    playlog_bank        ( CHAR_DATA *ch, long copper, const char *why );
void    playlog_level       ( CHAR_DATA *ch, int from, bool is_advance );
void    playlog_moved       ( CHAR_DATA *ch );
void    playlog_achieved    ( CHAR_DATA *ch, const char *key, int points, int total );
void    playlog_skill       ( CHAR_DATA *ch, int sn, int before, bool from_success );
void    playlog_quest       ( CHAR_DATA *ch, const char *kind, const char *target,
                              int vnum, const char *name, int level,
                              const char *area, int minutes );

/* hyrule.c */
bool    hyrule_is_dungeon_tool ( const OBJ_DATA *obj );
void    hyrule_crumble_update  ( void );
int     hyrule_crumble_leftovers ( CHAR_DATA *ch );
void    hyrule_show_map        ( CHAR_DATA *ch, OBJ_DATA *obj );
void    hyrule_show_compass    ( CHAR_DATA *ch, OBJ_DATA *obj );
bool    hyrule_look_tool       ( CHAR_DATA *ch, char *argument );
void    hyrule_enter_room      ( CHAR_DATA *ch );
int     hyrule_hearts          ( CHAR_DATA *ch );
bool    hyrule_claim           ( CHAR_DATA *ch, OBJ_DATA *obj );
int     hyrule_bombs_carried   ( CHAR_DATA *ch );
int     hyrule_bombs_usable    ( CHAR_DATA *ch );
bool    hyrule_no_bomb_to_use  ( CHAR_DATA *ch );
int     hyrule_bomb_capacity   ( CHAR_DATA *ch );
bool    hyrule_use_bomb        ( CHAR_DATA *ch );
bool    hyrule_buy_refuses     ( CHAR_DATA *ch, OBJ_DATA *obj );
bool    hyrule_bought          ( CHAR_DATA *ch, OBJ_DATA *obj );
bool    hyrule_bomb_creature   ( CHAR_DATA *ch, CHAR_DATA *victim );
bool    hyrule_shoot           ( CHAR_DATA *ch, OBJ_DATA *weapon, char *argument );
void    hyrule_burn_creature   ( CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *candle );
bool    hyrule_blow_turned_aside ( CHAR_DATA *ch, CHAR_DATA *victim );
int     hyrule_patra_eyes_left ( CHAR_DATA *mob );
bool    hyrule_is_digdogger ( const CHAR_DATA *victim );
bool    hyrule_enemy_is_invincible ( CHAR_DATA *victim );
bool    hyrule_foe             ( CHAR_DATA *victim );
bool    hyrule_native          ( CHAR_DATA *victim );
bool    hyrule_named_or_boss   ( CHAR_DATA *victim );
bool    hyrule_native_vnum     ( int vnum );
ROOM_INDEX_DATA *random_room_candidate ( int attempt );
void    hyrule_room_cleared    ( ROOM_INDEX_DATA *room, bool foe_died );
void    hyrule_room_populated  ( ROOM_INDEX_DATA *room, CHAR_DATA *mob );
bool    hyrule_set_bait        ( CHAR_DATA *ch, OBJ_DATA *bait );
bool    hyrule_play_recorder   ( CHAR_DATA *ch, const char *argument );
int     hyrule_digdogger_shrink ( CHAR_DATA *victim );
int     hyrule_next_level      ( CHAR_DATA *ch );
void    hyrule_owl_advice      ( CHAR_DATA *ch );
void    hyrule_owl_after_portal( CHAR_DATA *ch, ROOM_INDEX_DATA *from );
void    hyrule_send_map        ( CHAR_DATA *ch, OBJ_DATA *obj );
void    hyrule_map_on_arrival  ( CHAR_DATA *ch );
const char *hyrule_map_area_name( int level );
bool    hyrule_map_place       ( const ROOM_INDEX_DATA *room, int *level,
                                 int *x, int *y, int *z );
void    gmcp_send_map_room     ( DESCRIPTOR_DATA *d, ROOM_INDEX_DATA *room, int level,
                                 int x, int y, int z );
void    gmcp_send_map_done     ( DESCRIPTOR_DATA *d, int level, int rooms );
/* A quoted, colourless JSON string onto a DString (dungeon_map.c). */
struct dstring;
bool    gmcp_json_quote_onto   ( struct dstring *out, const char *value );
const char *gmcp_sector_text   ( int sector );
void    hyrule_after_quaff     ( CHAR_DATA *ch, int vnum );
bool    hyrule_rod_is_endless  ( const OBJ_DATA *wand );
void    hyrule_after_zap       ( CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *wand );
bool    hyrule_paid_to_talk    ( CHAR_DATA *ch, CHAR_DATA *victim, int amount );
bool    hyrule_keeper_refuses  ( CHAR_DATA *keeper, CHAR_DATA *ch );
bool    hyrule_list_cave       ( CHAR_DATA *ch );
void    hyrule_boss_drops      ( CHAR_DATA *boss, OBJ_DATA *corpse );
int     hyrule_guardian_vnum   ( int level );
int     hyrule_boss_drop_count ( int level );
int     hyrule_boss_drop_vnum  ( int level, int n );
int     hyrule_ganon_loot_vnum ( int n );
void    hyrule_note_kill       ( CHAR_DATA *ch, CHAR_DATA *victim );
void    hyrule_note_wound      ( CHAR_DATA *victim );
bool    hyrule_fairy_restores  ( CHAR_DATA *fairy );

/* achievements.c, beside the others */
bool    achievement_has_key    ( const CHAR_DATA *ch, const char *key );
void    achievement_catalog_build ( void );
bool    achievement_check_bestiary ( CHAR_DATA *ch, int vnum, bool announce );
bool    achievement_set_add    ( CHAR_DATA *ch, achievement_set set, long id );

/* bestiary.c: every kind of creature an area or a holiday has, slain and
   seen (owner, 2026-12-01; area/bestiary.dat, tools/build_bestiary.py). */
#define BESTIARY_MIN_KINDS       3   /* an area with fewer earns no achievement */
#define BESTIARY_MIN_HOLIDAY_KINDS 1 /* a holiday with fewer earns no achievement */
#define BESTIARY_HOLIDAY_SCALE   100000L /* holiday set ids: holiday id * this + vnum */
void    bestiary_boot          ( void );
bool    bestiary_tracked       ( int vnum );
int     bestiary_area_count    ( void );
int     bestiary_area_size     ( int area );
const char *bestiary_area_key  ( int area );
const char *bestiary_area_name ( int area );
bool    bestiary_area_has      ( int area, int vnum );
long    bestiary_area_slain    ( const CHAR_DATA *ch, int area );
int     bestiary_holiday_count ( void );
int     bestiary_holiday_size  ( int holiday );
const char *bestiary_holiday_key  ( int holiday );
const char *bestiary_holiday_name ( int holiday );
bool    bestiary_holiday_has   ( int holiday, int vnum );
long    bestiary_holiday_set_next ( long id );
long    bestiary_holiday_slain ( const CHAR_DATA *ch, int holiday );
void    bestiary_note_seen     ( CHAR_DATA *ch, CHAR_DATA *mob );
void    bestiary_arrival       ( CHAR_DATA *ch );
void    bestiary_record_kill   ( CHAR_DATA *credit, CHAR_DATA *victim );
void    bestiary_login         ( CHAR_DATA *ch, bool new_character );
bool    triforce_sight  ( const CHAR_DATA *ch );
int     holylight_level ( const CHAR_DATA *ch, OBJ_DATA **source );
int     sight_trust     ( const CHAR_DATA *ch );
bool    equipment_grants_affect ( const CHAR_DATA *ch, int bit );
OBJ_DATA *equipment_affect_source ( const CHAR_DATA *ch, int bit );
OBJ_DATA *unique_ring_twin        ( CHAR_DATA *ch, OBJ_DATA *obj, int slot );
#define MAX_GEAR_AFFECTS 12
int     equipment_affects       ( const CHAR_DATA *ch, const char **names,
                                  OBJ_DATA **sources, int max );
bool    can_see         ( CHAR_DATA *ch, const CHAR_DATA *victim );
bool    wizinvis_hides  ( const CHAR_DATA *wch, const CHAR_DATA *looker );
const char *pers_acting_on( CHAR_DATA *ch, CHAR_DATA *looker );
const char *area_shown_name( const char *name );
const char *trap_kind_name( int kind );   /* act_move.c: a trap kind for staff notices */

/* disaster.c */
#define DISASTER_FLOOD        1
#define DISASTER_LIGHTNING    2
#define DISASTER_EARTHQUAKE   3
#define DISASTER_TORNADO      4
#define DISASTER_SANDSTORM    5
#define DISASTER_FIRE         6
#define DISASTER_TIDAL        7
#define DISASTER_DRAGON       8
#define DISASTER_COUNT        9
extern const char *const disaster_name[DISASTER_COUNT];
void    disaster_update         ( void );
bool    is_disaster_dragon      ( const CHAR_DATA *ch );
void    disaster_dragon_forget  ( CHAR_DATA *ch );
void    disaster_dragon_slain   ( CHAR_DATA *ch, CHAR_DATA *drake );
bool    disaster_strike_sure    ( CHAR_DATA *ch, CHAR_DATA *victim, int type );
int     recall_misfire_odds     ( CHAR_DATA *ch );
const char *disaster_kind_word  ( int type );
int     disaster_kind_lookup    ( const char *word );

/* fate.c: the creator's hand on the dice (creator only, trust 72). */
#define FATE_CONTRACT_NONE      0
#define FATE_CONTRACT_EMERGENCY 1
#define FATE_CONTRACT_RUSH      2
ROOM_INDEX_DATA *fate_take_misrecall ( CHAR_DATA *ch );
int     fate_take_contract      ( CHAR_DATA *ch );
void    fate_kill_map           ( CHAR_DATA *killer, CHAR_DATA *victim,
                                  OBJ_DATA *corpse );
bool    fate_queue_disaster     ( CHAR_DATA *ch, const char *name, int type );
bool    is_creator      ( const CHAR_DATA *ch );
bool    is_creator_founder ( const CHAR_DATA *ch );
bool    is_creator_in_person ( CHAR_DATA *ch );
int     staff_notice_level ( const CHAR_DATA *ch, int level );
int     staff_notice_level_pair ( const CHAR_DATA *a, const CHAR_DATA *b,
                                  int level );
bool    online_can_list ( CHAR_DATA *ch, const CHAR_DATA *wch );
bool    can_see_obj     ( CHAR_DATA *ch, const OBJ_DATA *obj );
bool    can_see_room    ( CHAR_DATA *ch, ROOM_INDEX_DATA *pRoomIndex);
bool    newbie_room_refuses ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
bool    can_drop_obj    ( CHAR_DATA *ch, OBJ_DATA *obj );
char * item_type_name  ( OBJ_DATA *obj );
char * affect_loc_name ( int location );
char * affect_bit_name ( long vector );
char * affect2_bit_name ( long vector );
char * extra_bit_name  ( int extra_flags );
char * extra2_bit_name  ( int extra_flags );
char * wear_bit_name   ( int wear_flags );
char * act_bit_name    ( long act_flags );
char * act2_bit_name   ( long act_flags, long act_flags2 );
char * off_bit_name    ( long off_flags );
char * off2_bit_name   ( long off_flags );
char * imm_bit_name    ( long imm_flags );
char * imm2_bit_name    ( long imm_flags );
char * vuln_bit_name   ( long vuln_flags );
char * res_bit_name    ( long res_flags );
char * form_bit_name   ( long form_flags );
char * part_bit_name   ( long part_flags );
char * weapon_bit_name ( int weapon_flags );
char * comm_bit_name   ( long comm_flags );
char * room_flag_name  ( int room_flag  );
char * room_flag2_name  ( int room_flag  );
void    affect_to_room  ( ROOM_INDEX_DATA *pRoom, ROOM_AFF_DATA *raf );
void    remove_room_affect ( ROOM_INDEX_DATA *pRoom, ROOM_AFF_DATA *raf );
void    room_affect     (CHAR_DATA *ch, ROOM_INDEX_DATA *pRoom, int door);
void    extract_room    ( ROOM_INDEX_DATA *pRoom );


/* interp.c */
extern  bool    interp_from_alias;
extern  bool    interp_ordered;
bool    order_refuses_command( int cmd, const char *argument );
void    interpret       ( CHAR_DATA *ch, char *argument );
int     alias_split     ( const char *body,
                          char (*out)[MAX_INPUT_LENGTH], int max );
bool    check_specials  ( CHAR_DATA *ch, DO_FUN *cmd, char *arg);
bool    is_number       ( const char *arg );
int     number_argument ( char *argument, char *arg );
void    fill_comm_table_index (void);
void    fill_social_table_index (void);
char * one_argument    ( char *argument, char *arg_first );
const char * one_argument_const ( const char *argument, char *arg_first );
char * one_argument_case( char *argument, char *arg_first );

/* magic.c */
int     mana_cost       (CHAR_DATA *ch, int min_mana, int level);
int     spell_mana_cost ( CHAR_DATA *ch, int sn );
int     skill_lookup    ( const char *name );
int     find_spell      ( CHAR_DATA *ch, const char *name );
bool    spell_known     ( CHAR_DATA *ch, int sn );
bool    skill_is_spell  ( int sn );
int     spell_suggest   ( CHAR_DATA *ch, const char *line, char *out, size_t size );
int     words_near      ( const char *asked, const char *name );
int     name_nearness   ( const char *line, const char *name );
bool    words_abbreviate( const char *asked, const char *name );
int     slot_lookup     ( int slot );
bool    saves_spell     ( int level, CHAR_DATA *victim );
bool    saves_spell_luck( int level, CHAR_DATA *victim, const char *what );
void    obj_cast_spell  ( int sn, int level, CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *obj );


/* misc.c */

/* pkill.c */
void update_pkills      ( CHAR_DATA *ch );
void load_pkills        ( void );
void save_pkills        ( void );

/* wizlist.c */
void load_wizlist      ( void );
void save_wizlist      ( void );

/* save.c */
bool    save_char_obj   ( CHAR_DATA *ch );
int     save_char_obj_status ( void );
bool    save_char_obj_was_held ( void );
bool    load_char_obj   ( DESCRIPTOR_DATA *d, char *name );
void    player_snapshot ( const char *name );  /* versioned snapshot of player file */
void    player_snapshot_force ( const char *name ); /* unthrottled pre-restore snapshot */
void    player_snapshot_pin ( const char *file ); /* rotation skips it; NULL unpins */
bool    player_snapshot_milestone ( CHAR_DATA *ch, const char *tag, bool save_first );
bool    player_milestone_required ( CHAR_DATA *asker, CHAR_DATA *ch, const char *tag );

/* skills.c */
bool    parse_gen_groups ( CHAR_DATA *ch,char *argument );
void    list_group_costs ( CHAR_DATA *ch );
int     exp_per_level   ( CHAR_DATA *ch, int points );
int     color_display_count ( void );
const char *color_reset_code( void );
const struct col_table_type *color_category_lookup( const char *name );
int     color_display_lookup( const char *name );
void    color_update_defaults( CHAR_DATA *ch, bool overwrite );
const char *color_code      ( const CHAR_DATA *ch, int color_slot );
const char *color_name      ( const CHAR_DATA *ch, int color_slot );
int     channel_color_category ( const char *channel );
void    quest_area_name ( const char *raw, char *out, size_t size );
bool    show_hero_plaque ( CHAR_DATA *ch );          /* heroes.c */
bool    show_remort_tablet ( CHAR_DATA *ch );
void    hero_record_write ( CHAR_DATA *ch, bool reborn );
void    hero_records_backfill ( void );
bool    color_is_enabled    ( const CHAR_DATA *ch );
bool    color_parse_slot    ( const char *str, unsigned char *slot_out );
bool    color_token_prefix  ( char ch );
void    color_truncate      ( char *str, size_t max );
void    color_close         ( char *str, size_t size );
size_t  color_strlen        ( const char *str );

/* textbox.c: a bordered box sized to what is in it (SCORE). */
typedef struct text_box TEXT_BOX;
TEXT_BOX *tbox_new          ( void );
void    tbox_free           ( TEXT_BOX *box );
void    tbox_rule           ( TEXT_BOX *box );
void    tbox_row            ( TEXT_BOX *box );
void    tbox_cell           ( TEXT_BOX *box, const char *label, const char *fmt, ... )
                              __attribute__(( format( printf, 3, 4 ) ));
void    tbox_text           ( TEXT_BOX *box, const char *fmt, ... )
                              __attribute__(( format( printf, 2, 3 ) ));
void    tbox_render         ( const TEXT_BOX *box, DString *out );
void    tbox_send           ( TEXT_BOX *box, CHAR_DATA *ch );
void    color_append_marker ( DString *buf, const CHAR_DATA *recipient, bool allow_color, unsigned char slot );
void    color_convert       ( const char *text, const CHAR_DATA *recipient, bool allow_color, DString *out );
void    reader_simplify     ( DString *text );
void    check_improve   ( CHAR_DATA *ch, int sn, bool success, int multiplier );
int     group_lookup    (const char *name);
void    gn_add          ( CHAR_DATA *ch, int gn);
void    gn_remove       ( CHAR_DATA *ch, int gn);
bool    rescind_stray_mage_groups ( CHAR_DATA *ch );
/* Hyrule's object vnums (the generator's catalog range). */
#define HYRULE_OBJ_FIRST        30200
#define HYRULE_OBJ_LAST         30999
bool    hyrule_bound_object  ( const OBJ_DATA *obj );
bool    remove_curse_has_work ( CHAR_DATA *victim );
bool    remove_curse_gear_cursed ( CHAR_DATA *victim );
void    quest_login_cooldown ( CHAR_DATA *ch );
/* Giving a daily up -- abandoning it, or leaving the game with it -- means
   this long before the next (quest.c); saved as DailyWait, capped on load. */
#define DAILY_GIVE_UP_WAIT      ( 10 * 60 )
void    player_fixes_login ( CHAR_DATA *ch, bool new_character );
void    group_add       ( CHAR_DATA *ch, const char *name, bool deduct);
void    group_remove    ( CHAR_DATA *ch, const char *name);

/* special.c */
SF * spec_lookup     ( const char *name );
char * special_name    ( SPEC_FUN *spec );
int     guild_closed_rooms ( CHAR_DATA *ch, ROOM_INDEX_DATA **out, int max );
int     guild_hall_rooms   ( ROOM_INDEX_DATA **out, int max );

/* blackmarket.c */
extern CHAR_DATA *black_market_dealer;
bool    is_black_market_dealer   ( const CHAR_DATA *ch );
bool    black_market_sees        ( const CHAR_DATA *looker, const CHAR_DATA *dealer );
bool    black_market_holds       ( const OBJ_DATA *obj );
CHAR_DATA *black_market_holder   ( const OBJ_DATA *obj );
bool    black_market_cheats_death ( CHAR_DATA *killer, CHAR_DATA *dealer );
void    black_market_update      ( void );
void    black_market_restock     ( void );
bool    black_market_arrive      ( ROOM_INDEX_DATA *room );
void    black_market_depart      ( void );
void    black_market_forget      ( CHAR_DATA *ch );
bool    black_market_bought      ( CHAR_DATA *ch, CHAR_DATA *keeper, OBJ_DATA *obj );
bool    black_market_buy_refuses ( CHAR_DATA *ch, CHAR_DATA *keeper, OBJ_DATA *obj );
void    black_market_record      ( CHAR_DATA *ch, CHAR_DATA *keeper, OBJ_DATA *obj );
bool    is_unfindable_mob        ( const CHAR_DATA *ch );
bool    black_market_room_ok     ( ROOM_INDEX_DATA *room );
ROOM_INDEX_DATA *black_market_random_room ( AREA_DATA *avoid );
int     black_market_gear_for_level ( int level );
/* World gear as the goblin's sack counts it: dungeon_loot.c's ceilings and
   dungeon_compare.c's scaling marks. */
bool    black_market_gear_candidate ( OBJ_INDEX_DATA *pObj );
int     black_market_rarity      ( void );
long    black_market_kill_value  ( int level );

/* maps.c: exploration maps, the fog on the client's map, the cartographer */
bool    map_area_always_known    ( const AREA_DATA *area );
bool    map_area_mappable        ( const AREA_DATA *area );
long    map_region_id            ( const ROOM_INDEX_DATA *room );
bool    map_room_known           ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
bool    map_grant_region         ( CHAR_DATA *ch, ROOM_INDEX_DATA *anchor, bool announce );
long    map_held_count           ( const CHAR_DATA *ch );
bool    map_area_fully_explored  ( CHAR_DATA *ch, const AREA_DATA *area );
void    map_room_visited         ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
void    map_known_changed        ( CHAR_DATA *ch );
void    map_login                ( CHAR_DATA *ch );
bool    map_item_read            ( CHAR_DATA *ch, char *argument );
bool    map_item_look            ( CHAR_DATA *ch, const char *argument );
OBJ_DATA *map_item_create        ( ROOM_INDEX_DATA *anchor );
void    map_corpse_drop          ( OBJ_DATA *corpse, CHAR_DATA *victim );
bool    map_corpse_drop_sure     ( OBJ_DATA *corpse, CHAR_DATA *victim );
void    map_corpse_drop_lucky    ( OBJ_DATA *corpse, CHAR_DATA *victim, int luck );
void    gmcp_send_map_known      ( DESCRIPTOR_DATA *d );
extern CHAR_DATA *cartographer;
bool    is_cartographer          ( const CHAR_DATA *ch );
CHAR_DATA *cartographer_holder   ( const OBJ_DATA *obj );
bool    cartographer_holds       ( const OBJ_DATA *obj );
bool    cartographer_spawn       ( ROOM_INDEX_DATA *room );
void    cartographer_restock     ( void );
void    cartographer_forget      ( CHAR_DATA *ch );
bool    cartographer_cheats_death( CHAR_DATA *killer, CHAR_DATA *victim );
void    cartographer_slain       ( CHAR_DATA *ch, CHAR_DATA *victim );
bool    cartographer_known       ( CHAR_DATA *ch, CHAR_DATA *keeper, OBJ_DATA *obj );
bool    cartographer_buy_refuses ( CHAR_DATA *ch, CHAR_DATA *keeper, OBJ_DATA *obj );
void    cartographer_record      ( CHAR_DATA *ch, CHAR_DATA *keeper, OBJ_DATA *obj );
void    cartographer_update      ( void );

/* goblin.c */
extern CHAR_DATA *treasure_goblin;
bool    is_treasure_goblin       ( const CHAR_DATA *ch );
bool    treasure_goblin_spawn    ( ROOM_INDEX_DATA *room );
void    treasure_goblin_dismiss  ( void );
void    treasure_goblin_forget   ( CHAR_DATA *ch );
int     treasure_goblin_blow     ( CHAR_DATA *gob, int dam );
void    treasure_goblin_struck   ( CHAR_DATA *ch, CHAR_DATA *gob );
bool    treasure_goblin_refuses_daze ( CHAR_DATA *ch, CHAR_DATA *victim );
bool    treasure_goblin_refuses_hold ( CHAR_DATA *ch, CHAR_DATA *victim );
void    treasure_goblin_slain    ( CHAR_DATA *ch, CHAR_DATA *gob );
bool    treasure_goblin_cheats_death ( CHAR_DATA *killer, CHAR_DATA *gob );
void    treasure_goblin_update   ( void );

/* hunt.c */
void    hunt_victim     ( CHAR_DATA *ch, int ANNOY );
void    do_stop_hunting ( CHAR_DATA *ch, char *args );
void    do_start_hunting ( CHAR_DATA *hunter, CHAR_DATA *target, int ANNOY);

/* jail.c: a sentence confines the prisoner, wherever they are placed. */
#define JAIL_INDEFINITE         (-1L)   /* jw_timer: until staff release */
#define JAIL_MAX_SECONDS        (30L * 24L * 60L * 60L)
#define JAIL_ADDED_NOCHANNELS   1       /* COMM_NOCHANNELS was this sentence's */
#define JAIL_ADDED_NOTITLE      2       /* COMM_NOTITLE was this sentence's */
#define JAIL_LEGACY             4       /* from before JailInfo: nothing known */
#define JAIL_ADDED_KNOWN        ( JAIL_ADDED_NOCHANNELS | JAIL_ADDED_NOTITLE | JAIL_LEGACY )
bool    is_jailed        ( const CHAR_DATA *ch );
bool    jail_refuses     ( CHAR_DATA *ch );
bool    jail_refuses_staff_move ( CHAR_DATA *ch, CHAR_DATA *victim,
                                  ROOM_INDEX_DATA *to );
ROOM_INDEX_DATA *jail_hold_room ( CHAR_DATA *ch, ROOM_INDEX_DATA *to );
void    jail_load_fixup  ( CHAR_DATA *ch );
void    tutorial_load_fixup ( CHAR_DATA *ch );
void    jail_login_place ( CHAR_DATA *ch );
void    jail_login       ( CHAR_DATA *ch );
void    jail_update      ( void );
void    jail_restriction_touched ( CHAR_DATA *victim, long comm_bits );
void    jail_term_text   ( const CHAR_DATA *ch, char *buf, size_t size );

/* walkto.c */
void    walkto_load      ( void );
void    changes_load     ( void );
void    update_alert_login( CHAR_DATA *ch, bool new_character );
void    web_notice_login    ( CHAR_DATA *ch );
void    psionic_notice_login( CHAR_DATA *ch );
/* Feature-discovery hints (changes.c): bitmask of helpful commands/features. */
#define FEAT_WIMPY          (1UL << 0)
#define FEAT_SALVAGE        (1UL << 1)
#define FEAT_QUEST          (1UL << 2)
#define FEAT_BANK           (1UL << 3)
#define FEAT_WALKTO         (1UL << 4)
#define FEAT_COMPARE        (1UL << 5)
#define FEAT_DUNGEON        (1UL << 6)
#define FEAT_GAINLIST       (1UL << 7)
#define FEAT_IDENTIFY       (1UL << 8)
#define FEAT_STASH          (1UL << 9)
#define FEAT_AREAS          (1UL << 10)
#define FEAT_ORACLE         (1UL << 11)
void    feature_used        ( CHAR_DATA *ch, unsigned long bit );
void    feature_hint        ( CHAR_DATA *ch, unsigned long bit, bool immediate );
const char *big_update_id( void );
void    bug_replies_post ( void );   /* bugreply.c: notes answering reports */
bool    bug_reply_now ( CHAR_DATA *staff, const char *given_id, const char *player,
                        const char *text, char *why, size_t why_size );
void    walkto_update    ( void );
void    fight_lag_update ( void );
void    fight_ledger_observe ( CHAR_DATA *ch );
void    playlog_craft    ( CHAR_DATA *ch, const char *fields );
void    walkto_clear     ( CHAR_DATA *ch );
void    walkto_mark_reachable ( CHAR_DATA *ch );
bool    walkto_reached   ( ROOM_INDEX_DATA *room );
void    walkto_interrupt ( CHAR_DATA *ch, const char *line );
bool    walkto_trainer_place ( const char *name, char *place, size_t place_size,
                               char *walk, size_t walk_size );
/* ADVENTURE's places: up to max published areas whose level range holds
   the character's level, never entered first, then not walked end to end
   (one of ADVENTURE_NEW / ADVENTURE_UNWALKED in kind[]); each name is
   what WALKTO itself finds. */
#define ADVENTURE_NEW        1
#define ADVENTURE_UNWALKED   2
#define ADVENTURE_PLACE_LEN  48
int     walkto_adventure_areas ( CHAR_DATA *ch, char names[][ADVENTURE_PLACE_LEN],
                                 int kind[], int max );
bool    walkto_area_walk_name  ( AREA_DATA *area, char *out, size_t size );
bool    walkto_area_reachable  ( CHAR_DATA *ch, AREA_DATA *area );
bool    walkto_area_level_range( AREA_DATA *area, int *low, int *high );
/* hunting.c */
int     hunting_area_prey      ( AREA_DATA *area, int level, MOB_INDEX_DATA **out, int max );
/* errand.c: the starter errands and the expedition */
void    errand_kill            ( CHAR_DATA *ch, CHAR_DATA *victim );
void    errand_room_seen       ( CHAR_DATA *ch );
bool    errand_offered         ( CHAR_DATA *ch );
void    errand_jobs            ( CHAR_DATA *ch, int *taken, bool *expedition, bool *offered );
/* lfg.c */
bool    player_lfg             ( CHAR_DATA *ch );
bool    player_helper          ( CHAR_DATA *ch );
void    lfg_group_formed       ( CHAR_DATA *leader, CHAR_DATA *member );
void    lfg_counts             ( CHAR_DATA *ch, int near, int *looking, int *helpers );
/* abilities.c: JOIN SWITCH at the guild clerk */
void    guild_switch           ( CHAR_DATA *clerk, CHAR_DATA *ch, char *argument );
void    own_guild_login        ( CHAR_DATA *ch );
bool    walkto_room_is_hyrule  ( ROOM_INDEX_DATA *room );
ROOM_INDEX_DATA *walkto_area_entrance ( const char *argument, char *name, size_t size );

/* update.c */
void    advance_level   ( CHAR_DATA *ch, bool is_advance );
void    gain_exp        ( CHAR_DATA *ch, int gain );
void    gain_condition  ( CHAR_DATA *ch, int iCond, int value );
bool    hunger_thirst_applies ( CHAR_DATA *ch );
bool    hunger_refuses_sleep  ( CHAR_DATA *ch );
void    update_handler  ( void );
void    ban_update      ( void );
long    next_xp_level   ( CHAR_DATA *ch );
void    component_update( void );
void    do_backup       ( void );

/* wizlist.c */
void    update_wizlist  ( CHAR_DATA *ch, int level );

/* season.c */
const char *get_season_name  ( void );
const char *get_seasonal_area( const char *area_file );
const char *season_base_area( const char *area_file );
bool        verify_event_boss       ( void );
void        event_boss_forget       ( CHAR_DATA *ch );
const char *season_loaded_name      ( void );
void        season_restart_update   ( void );   /* once a second */
void        season_restart_staff_lines( CHAR_DATA *ch );
void        season_restart_command  ( CHAR_DATA *ch, char *argument );
void        spawn_event_boss        ( int forced_vnum );
void        despawn_event_boss      ( void );
void        record_event_boss_defeat( CHAR_DATA *boss );

/* One line of an event boss's drop table: what may lie on the corpse and
   how often. The table is read by make_corpse to roll the loot and by
   LOOK to tell a player what the boss will drop, so the two cannot
   disagree. role: PRIMARY is rolled; FALLBACK is rolled too and added
   anyway when nothing else fell; RARE is rolled and never counted. */
#define EVENT_DROP_PRIMARY   0
#define EVENT_DROP_FALLBACK  1
#define EVENT_DROP_RARE      2
typedef struct event_drop
{
    int vnum;
    int chance;      /* percent */
    int role;
} EVENT_DROP;
const EVENT_DROP *event_boss_drops     ( int mob_vnum );
void              event_boss_show_drops( CHAR_DATA *victim, CHAR_DATA *ch );
void        tick_event_boss         ( void );
int         get_event_boss_vnum     ( void );
extern CHAR_DATA *event_boss_mob;

/* holiday.c */
void        holiday_date            ( int *year, int *mon, int *day );
const char *holiday_name            ( void );
const char *holiday_key             ( void );
void        holiday_tick            ( void );
void        holiday_corpse_drop     ( OBJ_DATA *corpse, CHAR_DATA *victim );
void        holiday_eaten           ( CHAR_DATA *ch, int vnum );
bool        holiday_snack           ( OBJ_DATA *obj );
bool        holiday_given           ( CHAR_DATA *ch, CHAR_DATA *victim, OBJ_DATA *obj );
bool        holiday_open_gift       ( CHAR_DATA *ch, OBJ_DATA *obj );
bool        holiday_dropped         ( CHAR_DATA *ch, OBJ_DATA *obj );
void        holiday_kill            ( CHAR_DATA *ch, CHAR_DATA *victim );
/* luck.c: luck is the sixth stat, LCK (owner, 2026-12-03). LUCK_NEUTRAL
   is where it does nothing either way, and where a player file from
   before the stat loads; new characters roll LUCK_ROLL_MIN to
   LUCK_ROLL_MAX. The dice read luck_bonus() (LCK less neutral, held to
   LUCK_BONUS_MIN .. LUCK_BONUS_MAX), and the rolls from before the stat
   read clover_luck(): a point a LUCK_PER_POINT of bonus, at most
   LUCK_MAX. A four-leaf clover lends CLOVER_LUCK_STAT more LCK for
   CLOVER_LUCK_HOURS as the timed 'luck' affect (APPLY_LCK), held to
   LUCK_TIMED_MAX; the creator's FATE <player> LUCK sets it. */
#define LUCK_NEUTRAL           10
#define LUCK_ROLL_MIN           3
#define LUCK_ROLL_MAX          10
#define LUCK_BONUS_MIN         -7
#define LUCK_BONUS_MAX         12
#define LUCK_PER_POINT          3
#define LUCK_MAX                4
#define LUCK_TIMED_MAX          9
#define LUCK_CLOVER_POINTS      3   /* the jackpots' points, clover luck only */
#define CLOVER_LUCK_STAT        3
#define CLOVER_LUCK_HOURS      30
#define LUCK_MAX_HOURS      10080
int         luck_bonus              ( CHAR_DATA *ch );
int         clover_luck             ( CHAR_DATA *ch );
int         luck_clover_points      ( CHAR_DATA *ch );
int         luck_creation_roll      ( void );
int         luck_timed              ( CHAR_DATA *ch );
void        luck_affect_upgrade     ( AFFECT_DATA *paf );
void        luck_grant              ( CHAR_DATA *ch, int amount, int hours, bool add );
void        luck_remove             ( CHAR_DATA *ch );
/* Luck on everything else (luck.c): percent of a good chance a point
   above neutral, and below; percent a point that something bad passes a
   player by (half that, unspoken, for their own skills and spells); in a
   thousand a point, a lucky purse on a kill; a point of dungeon-loot
   quality, in a hundred a point; and how often "Luck is with you" may be
   said. */
#define LUCK_GOOD_STEP          2
#define LUCK_LOW_STEP           1
#define LUCK_RESCUE_STEP        1
#define LUCK_FIND_STEP          5
#define LUCK_QUALITY_STEP       1
#define LUCK_TELL_SECONDS      30
int         luck_chance             ( CHAR_DATA *ch, int chance, int full );
bool        luck_chance_roll        ( CHAR_DATA *ch, int chance, int full, bool *by_luck );
bool        luck_rescue             ( CHAR_DATA *ch, const char *what );
bool        luck_skill_rescue       ( CHAR_DATA *ch );
void        luck_tell               ( CHAR_DATA *ch, const char *what );
void        luck_kill_find          ( CHAR_DATA *ch, CHAR_DATA *victim );
int         luck_hours              ( CHAR_DATA *ch );
bool        luck_roll               ( CHAR_DATA *ch, int step );
bool        luck_second_chance      ( CHAR_DATA *ch, const char *what );
/* Percent a point: a pot of gold from a kill, and a second chance at a
   losing quest gamble, casino play or Hyrule coin sign. */
#define LUCK_POT_STEP          10
#define LUCK_RETRY_STEP        10
/* What each point of clover luck adds (holiday.c): percent to the goblin's
   and the dragon's rarity, to the rush and the emergency contract, and
   points off Herbie's roll (out of 100). A map gets one more roll at the
   ordinary odds per point (maps.c). */
#define CLOVER_RARE_STEP        5
#define CLOVER_RUSH_STEP       10
#define CLOVER_EMERGENCY_STEP   3
#define CLOVER_HERBIE_STEP      1
/* And for the luck of the one at risk (owner, 2026-11-17): a backstab's
   fatality chance (points of percent, the killer's less the victim's), the
   Farslay rite's odds against backfiring (the same), the recall misfire's
   five in a hundred (points off), and an extra chance in a hundred to
   dodge a disaster's blow. */
#define CLOVER_FATALITY_STEP    2
#define CLOVER_FARSLAY_STEP    10
#define CLOVER_RECALL_STEP      2
#define RECALL_MISFIRE_BASE     5   /* in a hundred, with no luck */
#define CLOVER_DISASTER_STEP   15
void        holiday_login_notice    ( CHAR_DATA *ch );
void        holiday_shop_flavour    ( CHAR_DATA *keeper, CHAR_DATA *ch );
void        holiday_forget          ( CHAR_DATA *ch );
extern CHAR_DATA *event_vendor;

/* The new abilities, phase 1 (abilities_round.c; AGENTS.md "New
   Abilities: Round Effects, Silence, Cooldowns, The Launch Grant"). */
#define NEW_ABILITIES_VERSION   4   /* bump when a phase adds to new_ability_table */
void    affect_to_char_rounds   ( CHAR_DATA *ch, AFFECT_DATA *paf, int rounds );
void    round_effects_update    ( CHAR_DATA *ch );
void    round_effects_tick      ( CHAR_DATA *ch );
bool    round_affect_holds      ( CHAR_DATA *ch, const AFFECT_DATA *paf );
bool    is_silenced             ( CHAR_DATA *ch );
bool    is_held                 ( CHAR_DATA *ch );
void    hold_repair_at_load     ( CHAR_DATA *ch );
int     cooldown_left           ( CHAR_DATA *ch, int sn );
void    cooldown_start          ( CHAR_DATA *ch, int sn, int seconds );
bool    cooldown_refuses        ( CHAR_DATA *ch, int sn );
void    cooldown_set_ready      ( CHAR_DATA *ch, int sn, time_t ready );
time_t  cooldown_ready_clamped  ( int sn, time_t ready );
void    cooldowns_show          ( CHAR_DATA *ch, bool heading );
int     ability_cooldown_seconds( int sn );
bool    bulwark_refuses         ( CHAR_DATA *ch, DO_FUN *fun );
bool    tumble_dodge_bonus      ( CHAR_DATA *victim, int *chance );
int     ability_absorb          ( CHAR_DATA *victim, int dam, int ward_permille );
bool    guardian_angel_save     ( CHAR_DATA *victim );
void    abilities_launch_login  ( CHAR_DATA *ch, bool new_character );
bool    ability_gainable        ( int cls, int guild, int sn );
int     ability_bulwark_ward    ( CHAR_DATA *victim, int raw, int warded );
bool    ability_affect_describe ( const AFFECT_DATA *paf, const char *dur_str, char *buf, size_t size );
bool    ability_round_line      ( const AFFECT_DATA *paf, char *buf, size_t size );
void    ability_title           ( int sn, char *buf, size_t size );
bool    ability_spell_refuses   ( CHAR_DATA *ch, int sn, CHAR_DATA *victim );
bool    ability_ready           ( CHAR_DATA *ch, int sn );
bool    ability_roll            ( CHAR_DATA *ch, int sn );
/* The characters a command or a round acts on, as many as there are
   (review, 2026-12-02: fixed lists of 32 left the 33rd foe untouched).
   Zeroed to start; char_set_free after. A pointer read back from it may
   name someone an earlier step extracted: ask char_data_released first
   (a character is released, never freed, until the game loop's
   recycle_flush, so asking within the same command is safe). */
typedef struct char_set
{
    CHAR_DATA **    list;
    int             count;
    int             cap;
} CHAR_SET;
bool    char_set_add            ( CHAR_SET *set, CHAR_DATA *ch );
void    char_set_free           ( CHAR_SET *set );

/* The new abilities, stage 3a (abilities_hero.c; AGENTS.md "Stage 3a:
   Escapes, Hero Powers, Heroism"). */
#define MOB_VNUM_TRAINING_GURU  59  /* Freddy Krugar, who teaches them */
bool    round_affect_free_running( const AFFECT_DATA *paf );
void    round_effects_pulse     ( void );
void    hero_round_strikes      ( CHAR_DATA *ch );
bool    escape_grace_holds      ( CHAR_DATA *victim );
bool    is_cowering             ( CHAR_DATA *ch );
bool    hero_untouchable        ( CHAR_DATA *ch, CHAR_DATA *victim, bool quiet );
bool    tomb_refuses            ( CHAR_DATA *ch, int position );
void    vanish_break            ( CHAR_DATA *ch );
void    escape_grace_break      ( CHAR_DATA *ch );
int     escape_pvp_pct          ( void );
void    hero_saved_pools        ( CHAR_DATA *ch, int *hit, int *max_hit, long long *carry_hit,
                                  int *mana, int *max_mana, long long *carry_mana );
void    hero_effects_settle     ( CHAR_DATA *ch );
extern bool karma_exact_blow;   /* fight.c: the next damage() is karma's, exact */
int     hero_damage_bonus       ( CHAR_DATA *ch, int dt, int dam );
int     hero_mana_cost          ( CHAR_DATA *ch, int mana );
int     hero_blow_landed        ( CHAR_DATA *ch, CHAR_DATA *victim, int dam );
void    karma_reflect           ( CHAR_DATA *victim, CHAR_DATA *ch, int amount );
bool    bladestorm_shrugs       ( CHAR_DATA *ch, CHAR_DATA *victim, const char *what );
bool    bladestorm_holds        ( CHAR_DATA *ch );
bool    shadow_dancing          ( CHAR_DATA *ch );
bool    hero_trainer_refuses    ( CHAR_DATA *ch, CHAR_DATA *trainer, int vnum );
bool    hero_spell_refuses      ( CHAR_DATA *ch, int sn );
bool    hero_item_spell_refuses ( CHAR_DATA *ch, OBJ_DATA *obj );
bool    hostile_room_spell      ( int sn );
bool    hostile_room_spell_spares( CHAR_DATA *ch, CHAR_DATA *vch );

/* The new abilities, stage 3b (abilities_trick.c; AGENTS.md "Stage 3b:
   Vesper, Trickery, Pranks"). */
#define MOB_VNUM_VESPER         2410  /* Vesper the illusionist, the Dark Alley */
#define OBJ_VNUM_SMOKE_PELLETS  2404
#define OBJ_VNUM_LURE_WHISTLE   2405
#define OBJ_VNUM_FAKE_MUSTACHE  2406
#define OBJ_VNUM_CROOKED_WIG    2407
#define OBJ_VNUM_THICK_GLASSES  2408
#define OBJ_VNUM_RUBBER_CHICKEN 2409
#define OBJ_VNUM_WHOOPEE        2410
#define OBJ_VNUM_SNEEZE_POWDER  2411
#define OBJ_VNUM_JOY_BUZZER     2412
bool    trick_spell_refuses     ( CHAR_DATA *ch, int sn );
void    trick_left_room         ( CHAR_DATA *ch );
void    trick_entered_room      ( CHAR_DATA *ch );
void    trick_fight_started     ( CHAR_DATA *ch );
const char *disguise_seen       ( CHAR_DATA *victim, CHAR_DATA *looker );
void    disguise_show           ( CHAR_DATA *ch );
void    smoke_rooms_pulse       ( void );
bool    smoke_fills             ( const ROOM_INDEX_DATA *room );
void    smoke_room_forget       ( const ROOM_INDEX_DATA *room );
int     smoke_flee_door         ( CHAR_DATA *ch, ROOM_INDEX_DATA *room );
void    trick_each_round        ( CHAR_DATA *ch, const AFFECT_DATA *paf );
bool    lure_whistle_zap        ( CHAR_DATA *ch, OBJ_DATA *wand, char *argument );
void    whoopee_sat             ( CHAR_DATA *ch );

/* The new abilities, stage 4 (AGENTS.md "Stage 4: Legacy Of Past Lives,
   New Psionics, Ascendance"). legacy.c: */
int     class_skill_level       ( const CHAR_DATA *ch, int sn );
bool    skill_granted           ( const CHAR_DATA *ch, int sn );
void    skill_grants_forget     ( CHAR_DATA *ch );
int     class_skill_rating      ( const CHAR_DATA *ch, int sn );
int     legacy_skill_level      ( const CHAR_DATA *ch, int sn );
bool    legacy_kept             ( const CHAR_DATA *ch, int sn );
int     legacy_practice_sn      ( CHAR_DATA *ch, const char *argument );
void    legacy_refresh          ( CHAR_DATA *ch );
void    legacy_remort_before    ( CHAR_DATA *ch, int kept[LEGACY_LIVES] );
void    legacy_remort_after     ( CHAR_DATA *ch, const int kept[LEGACY_LIVES] );
void    legacy_login            ( CHAR_DATA *ch );
bool    legacy_wizard_takes     ( CHAR_DATA *ch, const char *line );
void    legacy_write            ( CHAR_DATA *ch, FILE *fp );
bool    legacy_read             ( CHAR_DATA *ch, const char *word, FILE *fp );
void    fread_skill_name        ( FILE *fp, char *dest, size_t size );   /* save.c */
/* abilities.c: */
bool    ability_class_own       ( int cls, int sn );
bool    ability_learnable_now   ( CHAR_DATA *ch, int sn );
bool    ability_held_by_right   ( CHAR_DATA *ch, int sn );
void    ability_learnable_map   ( CHAR_DATA *ch, bool *out );
int     new_ability_release     ( int sn );
int     new_ability_release_bit ( int release );
int     abilities_release_upto  ( int version );
void    abilities_release_load  ( CHAR_DATA *ch );
/* abilities_mind.c: the three mastery psionics and Ascendance. */
#define REMORTS_FOR_ASCENDANCE  5
bool    ascendance_holds        ( CHAR_DATA *ch );
bool    ascendance_shrugs       ( CHAR_DATA *ch, CHAR_DATA *victim, const char *what );
void    ascendance_round_strike ( CHAR_DATA *ch );
int     ascendance_damage_bonus ( CHAR_DATA *ch, int dam );
bool    blow_ignores_armour     ( int dt );
bool    is_panicked             ( CHAR_DATA *ch );
bool    panic_rooted            ( CHAR_DATA *vch );
void    dominate_lapse          ( CHAR_DATA *ch );
void    ascendance_grant        ( CHAR_DATA *ch );

#undef  CD
#undef  MID
#undef  OD
#undef  OID
#undef  RID
#undef  SF

/* Combat arithmetic with no game state (combat_rules.c). */
#include "combat_rules.h"

/* Checked number parsing (numparse.c): use it, never atoi(). */
#include "numparse.h"
