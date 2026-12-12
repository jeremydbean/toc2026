/*
 * The dungeons' arithmetic with no game state behind it (wiki/dungeon-
 * design.md, wave A): the seeded generator, a floor's layout, the
 * experience cap and its taper, quest point pay and the daily cap, and
 * the tuning file's reader, checker and layering. dungeon.c calls these;
 * tests/test_dungeon_rules.c checks them on their own. Nothing here may
 * include merc.h.
 */
#ifndef DUNGEON_RULES_H
#define DUNGEON_RULES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------ the RNG */

/* xorshift64*, one stream per purpose (layout, enemies, loot), so a seed
   reproduces its map whatever the loot rolls do (design, section 2). */
typedef struct dungeon_rng
{
    uint64_t s;
} DRNG;

#define DRNG_LAYOUT   1u
#define DRNG_ENEMIES  2u
#define DRNG_LOOT     3u
#define DRNG_BOSS     4u    /* phase 2a: the boss's affixes */
#define DRNG_THEME    5u    /* phase 2a: the run's theme */
#define DRNG_UNIQUE  21u    /* five more themes: a floor's named unique */
/* Layouts, secret rooms, side vaults and floor modifiers (Dec 2026): each
   its own stream, so none of them moves another's rolls. */
#define DRNG_SHAPE    22u   /* which shape a floor takes */
#define DRNG_SECRET   23u   /* its secret rooms */
#define DRNG_BONUS    24u   /* the side passage and its vault level */
#define DRNG_MODIFIER 25u   /* a floor's modifier, and what it adds */
#define DRNG_EVENTS   26u   /* dungeon events: a floor's encounters and events */
#define DRNG_HEAL     27u   /* which room near the entry is the floor's healing room */

void     drng_seed  ( DRNG *r, uint32_t seed, uint32_t stream, uint32_t floor );
uint32_t drng_next  ( DRNG *r );
int      drng_range ( DRNG *r, int lo, int hi );    /* lo..hi inclusive */

/* ---------------------------------------------------------- a layout */

#define DLAYOUT_MAX_ROOMS  30       /* a floor's rooms, and its vnum share */
#define DLAYOUT_MAX_GRID   10       /* caverns and wings spread wider */
#define DLAYOUT_CLASSIC_GRID 8      /* the first shape's grid, as it always was */
#define DLAYOUT_BONUS_ROOMS 10      /* a vault level: a run slot's last ten vnums */

/* A floor's shape (Dec 2026), drawn from the seed by layout.weight. All
   weights 0 (a DLAYOUT_PARAMS from before shapes) is the classic maze. */
#define DSHAPE_CLASSIC  0       /* a maze of passages with a few loops */
#define DSHAPE_WINDING  1       /* long winding corridors, hardly a loop */
#define DSHAPE_CAVERNS  2       /* open caverns: wide, bushy, many loops */
#define DSHAPE_HALLS    3       /* a great hall with side chambers */
#define DSHAPE_WINGS    4       /* wings branching off a hub to dead ends */
#define DSHAPE_RING     5       /* a ring corridor with chambers off it */
#define DSHAPE_N        6

/* A floor's modifier (Dec 2026): none, or one drawn from the seed. */
#define DMOD_NONE       0
#define DMOD_DARKNESS   1       /* its rooms dark: a light or infravision */
#define DMOD_BOUNTIFUL  2       /* more creatures, more drops */
#define DMOD_CURSED     3       /* creatures hit harder and regenerate; better loot */
#define DMOD_FRENZIED   4       /* creatures hasted */
#define DMOD_HAUNTED    5       /* the restless dead walk it too */
#define DMOD_TREASURE   6       /* more chests */
#define DMOD_ECHOING    7       /* a death is heard next door */
#define DMOD_N          8

enum
{
    DFEAT_NONE = 0,
    DFEAT_ENTRY,        /* where the floor is entered */
    DFEAT_STAIRS,       /* the farthest room: the stairs down, or the boss */
    DFEAT_VAULT,        /* a dead end behind a locked door */
    DFEAT_SHRINE,       /* a dead end with a shrine */
    DFEAT_TRAP,         /* a trapped corridor */
    DFEAT_GUARD,        /* the last floor: the mini-boss's room before the boss */
    /* Secret rooms (Dec 2026), behind a hidden way SEARCH finds. 7 is the
       themes' boss text (DTHEME_BOSS), so these start at 8. */
    DFEAT_CACHE = 8,    /* a treasure cache */
    DFEAT_HIDDEN_SHRINE,/* a shrine */
    /* The floor's healing room (owner, Dec 5, 2026): set by dheal_pick
       after the layout is made, on one plain room near the entry. */
    DFEAT_HEALING
};

/* Whether a feature is a secret room's. */
bool     dfeat_secret       ( int feature );

/* Exits are by compass index: 0 north, 1 east, 2 south, 3 west, as the
   game's DIR_ numbers. -1 is no exit. */
typedef struct dlayout_room
{
    int x, y;
    int exits[4];
    int feature;
    int dist;           /* steps from the entry */
} DLAYOUT_ROOM;

typedef struct dlayout
{
    int width, height;
    int count;          /* rooms carved */
    int entry;          /* room index of the entry */
    int stairs;         /* room index of the farthest room */
    int guard;          /* last floor: the room before the boss; else -1 */
    int loops;          /* extra links made */
    int vaults, shrines, traps;
    DLAYOUT_ROOM room[DLAYOUT_MAX_ROOMS];
    int shape;          /* DSHAPE_ */
    int secrets;        /* secret rooms (in count; each a dead end off a plain room) */
} DLAYOUT;

typedef struct dlayout_params
{
    int rooms_min, rooms_max;       /* 20 30 */
    int vaults_min, vaults_max;     /* 1 2 */
    int shrine_pct;                 /* 50 */
    int traps_min, traps_max;       /* 1 2 */
    /* Dec 2026; left 0 (an older caller's), the floor is the classic
       maze with no secret room, exactly as before. */
    int shape_weight[DSHAPE_N];     /* layout.weight */
    int secret_pct;                 /* secret chance: one secret room */
    int secret_second_pct;          /* secret second: then a second */
    int secret_cache_pct;           /* secret cache: a cache, else a shrine */
} DLAYOUT_PARAMS;

/* Carves one floor from (seed, floor): the same three always give the
   same layout. False only for parameters it cannot meet. */
bool     dlayout_generate   ( DLAYOUT *out, uint32_t seed, int floor, bool last,
                              const DLAYOUT_PARAMS *p );
/* Every room reachable from the entry (doors ignored: a vault is behind a
   locked door its key opens), and the stairs among them. */
bool     dlayout_reachable  ( const DLAYOUT *l );
/* The number of exits a room has. */
int      dlayout_degree     ( const DLAYOUT *l, int room );
/* A stable fingerprint of a layout, for "a seed reproduces its map". */
uint32_t dlayout_hash       ( const DLAYOUT *l );
/* A secret room's host -- the plain room its hidden way opens from -- and
   the way from the host (*dir); -1 for a room that is not secret. */
int      dlayout_secret_host( const DLAYOUT *l, int room, int *dir );
const char *dshape_key      ( int shape );     /* "caverns" */
const char *dshape_name     ( int shape );     /* "open caverns" */
int      dshape_find        ( const char *key );

/* ------------------------------------------------- experience and pay */

/*
 * One kill's share of a level, after the cap (design, section 3):
 *   - no kill pays more than kill_max of a level;
 *   - below taper * cap levels gained this run it is paid whole;
 *   - from there each kill pays less, linearly in what is left, so the
 *     total never passes cap (the integral of the linear shrink);
 *   - *cut is what was offered and not paid.
 */
double dxp_after_cap ( double offered, double gained, double kill_max,
                       double cap, double taper, double *cut );

/* A dungeon enemy's role. A summoner's add (phase 2a) is role 0 in a
   tag that is not 0: it pays nothing, drops nothing, counts for nothing. */
#define DROLE_ADD    0
#define DROLE_TRASH  1
#define DROLE_MINI   2
#define DROLE_BOSS   3

/* The level-gap weight of a kill against its role's usual gap, by
   xp_compute's table (fight.c), normalised so a member at the floor's
   level averages 1: trash usually 0-4 levels below, the bosses level. */
double dxp_gap_weight ( int victim_level, int member_level, int role );

/* Below 50: quest points for the levels of dungeon experience gained on a
   floor (after the cap, rested left out). */
int    dqp_below50   ( double floor_levels, int per_level, double remort_mult,
                       bool remorted );

/* At 50 and above: what `amount` pays against the daily cap, given what
   was already counted today (`*today`, nominal points, moved on). The
   first `full` at full rate, the next `half` at half, then nothing. */
int    dqp_hero_capped ( int amount, int *today, int full, int half );

/* -------------------------------------------------------------- tuning */

#define DTUNE_TOKEN       32
#define DTUNE_MAX_TOKENS  40
/* The most sockets the sockets row may give a quality (dungeon_loot.c
   adds one for a two-handed epic): DLOOT_MAX_SOCKETS - 1, which
   dungeon_loot.c holds equal at compile time. */
#define DTUNE_SOCKETS_MAX 3
/* The most gems SALVAGE gives for one piece (tuning.dat's salvage row). */
#define DTUNE_SALVAGE_GEMS_MAX 10
#define DTUNE_MAX_ROWS    128     /* 80 until Dec 2026's rows */

typedef struct dtune_row
{
    char key[DTUNE_TOKEN];
    int  ntok;
    char tok[DTUNE_MAX_TOKENS][DTUNE_TOKEN];
} DTUNE_ROW;

typedef struct dtune_table
{
    char      version[DTUNE_TOKEN];
    int       nrows;
    DTUNE_ROW row[DTUNE_MAX_ROWS];
} DTUNE_TABLE;

/* The numbers wave A reads (the rest of the file is wave B's: its rows are
   kept, layered and checked for shape only). */
typedef struct dungeon_tuning
{
    int    floors_normal, floors_hard;
    int    rooms_min, rooms_max;
    int    vaults_min, vaults_max, shrine_pct, traps_min, traps_max;
    double trash_per_room;
    int    trash_levels_lo, trash_levels_hi;
    double hp_trash, hp_mini, hp_boss;
    double dmg_trash, dmg_mini, dmg_boss;
    double party_trash_hp, party_boss_hp, party_extra_mobs;
    int    hard_levels;
    double hard_hp, hard_qp;
    int    rescale_per_floor;
    double w_trash, w_mini, w_boss;
    double run_levels_normal, run_levels_hard;
    double run_hero_normal, run_hero_hard;
    double kill_max, cap_levels, cap_taper;
    double cap_hard;                    /* xp.cap.hard: Hard's levels a run */
    double nm_xp_per, nm_xp_cap;        /* xp.nightmare: + a tier, the most */
    int    qp_per_level;
    double qp_remort;
    int    qp_quest, qp_daily_full, qp_daily_half;
    double qp_unit, qp_normal, qp_nm, qp_nm_tier;  /* qp.hero: a guardian's pay */
    int    start_cooldown, limit_normal, limit_hard, collapse_boss, collapse_empty;
    int    band_width, band_width_low, band_min_level;
    double gs_hp, gs_dmg, gs_floor, gs_cap;
    int    level_offset[4];     /* junk common magic rare */
    /* Phase 2a: party scaling's damage and caps, the boss's affixes. */
    double party_trash_dmg, party_boss_dmg, party_cap_hp, party_cap_dmg;
    int    boss_affix_count[3], boss_affix_level[3];
    double affix_weight[6];     /* DAFFIX_ order */
    double affix_strong_dmg;
    int    affix_stone_ac, affix_stone_resist;
    int    affix_fire_every;
    double affix_fire_burst;
    int    affix_vamp_every;
    double affix_vamp_drain, affix_vamp_heal;
    int    affix_summon_every, affix_summon_max;
    double affix_summon_hp;
    int    affix_frenzy_blows, affix_frenzy_below;
    /* Five more themes: a floor's named unique (the uniques row). */
    int    unique_chance, unique_max, unique_every;
    /* Dec 2026: layouts, secret rooms, side vaults and floor modifiers
       (new rows, so an older overrides file still lays over). */
    int    shape_weight[DSHAPE_N];      /* layout.weight */
    int    secret_pct, secret_second_pct, secret_cache_pct;
    int    bonus_pct, bonus_rooms_min, bonus_rooms_max;
    double bonus_foes;
    int    mod_pct_normal, mod_pct_hard;
    int    mod_weight[DMOD_N];          /* [DMOD_NONE] unused */
    double bountiful_foes;
    int    bountiful_drop;
    double cursed_dmg;
    int    cursed_regen, cursed_drop;
    double haunted_foes;
    int    treasure_min, treasure_max;
    int    echoing_draw;
} DUNGEON_TUNING;

/* At 50 and above: what the guardian of floor `floor1` (1 = the first;
   the boss is the last floor's) pays before the daily cap (owner, Dec 11,
   2026: Normal under questing, Hard level with it, Nightmare above). A
   quest's points x unit x (floor1 + 2), so each floor down pays one step
   more; x normal in Normal, x hard qp in Hard, and in a Nightmare tier x
   (nightmare + tier x each tier). */
int    dqp_hero_step ( const DUNGEON_TUNING *tu, int floor1, bool hard, int tier );

/* Reads tuning text (a whole file) into a table. False, with why in err,
   for a line it cannot read: too many words, a word too long, a repeated
   key, a character no key or value has. */
bool     dtune_parse    ( DTUNE_TABLE *t, const char *text, char *err, size_t errsz );
/* The overrides laid over the defaults into out. A key the defaults no
   longer have is left out and named in dropped (space-separated). An
   event.* row is laid field by field: a field the override lacks (an
   older save's whole row) keeps the default's value. */
void     dtune_layer    ( DTUNE_TABLE *out, const DTUNE_TABLE *defaults,
                          const DTUNE_TABLE *overrides, char *dropped, size_t dsz );
/* Every range checked; the numbers into tu. False with why in err. */
bool     dtune_validate ( const DTUNE_TABLE *t, DUNGEON_TUNING *tu, char *err,
                          size_t errsz );
/* The numbers a missing or broken defaults file falls back to: the
   design's, the same as the shipped tuning.dat (a test holds them so). */
void     dtune_builtin  ( DUNGEON_TUNING *tu );
/* FNV-1a of the table as written (dtune_render), so the same numbers in
   the same order are the same hash. */
uint32_t dtune_hash     ( const DTUNE_TABLE *t );
/* One row as a tuning.dat line, without its newline. */
void     dtune_row_text ( const DTUNE_ROW *r, char *buf, size_t size );
const DTUNE_ROW *dtune_find ( const DTUNE_TABLE *t, const char *key );
/* TUNE SET: `args` is "<field> <values>" for a row of named fields, or
   the whole row's words. The row must exist; the count of values must
   match what it replaces. */
bool     dtune_set      ( DTUNE_TABLE *t, const char *key, const char *args,
                          char *err, size_t errsz );
/* Takes a row out of a table (TUNE RESET <key> on the overrides). */
bool     dtune_remove   ( DTUNE_TABLE *t, const char *key );
/* Puts a row in a table, replacing one of the same key. */
bool     dtune_put      ( DTUNE_TABLE *t, const DTUNE_ROW *r );

/* ------------------------------------------- phase 2a: party, bosses */

/*
 * What a floor's creature is scaled by (wiki/dungeon-design.md, section
 * 2): party scaling (the party/party.dmg rows, each multiplier held under
 * party.cap), the gear factor g (gearscale, already floored and capped by
 * the caller) and Hard mode's hit points, multiplied together. `role` is
 * a DROLE_ value; an add scales as an ordinary creature. `party` is
 * clamped to 1-4.
 */
void   dscale_enemy  ( const DUNGEON_TUNING *tu, int role, int party, double gear,
                       bool hard, double *hp, double *dmg );

/*
 * High levels' creatures (owner, Dec 7, 2026: "let's go ahead and do these
 * tweaks"). A world creature's hit points climb steeply past level 30 --
 * about 380 at 20, 1,140 at 30, 3,640 at 50, 4,830 at 53 -- and a
 * player's damage does not: a level 53 thief of the level's median gear
 * (316 a round) took a minute or more for each ordinary creature, up to
 * seven for a guardian, and his Normal runs met the two-hour limit. Their
 * hit points are tapered from DSCALE_TAPER_FROM, where nothing changes,
 * to DSCALE_TAPER_TO and above: an ordinary creature (or an add) to
 * DSCALE_TAPER_TRASH of what it was, a guardian or boss to
 * DSCALE_TAPER_BIG. Below 30 nothing is changed.
 */
#define DSCALE_TAPER_FROM   30
#define DSCALE_TAPER_TO     50
#define DSCALE_TAPER_TRASH  0.55
#define DSCALE_TAPER_BIG    0.70
double dscale_level_taper ( int level, int role );

/* Hard mode alone: its hit points DSCALE_HARD_SOLO_HP times, not hard.hp
   (1.4), when the party is one (owner, Dec 7, 2026: two Hard runs alone at
   52 and 53 reached floor 2 of 5 in their time). */
#define DSCALE_HARD_SOLO_HP 1.1

/* The six boss affixes (section 2, "Bosses"), in tuning's order. */
#define DAFFIX_STRONG    0
#define DAFFIX_STONESKIN 1
#define DAFFIX_FIRE      2
#define DAFFIX_VAMPIRIC  3
#define DAFFIX_SUMMONER  4
#define DAFFIX_FRENZIED  5
#define DAFFIX_N         6

const char *daffix_key  ( int affix );     /* "strong" */
const char *daffix_name ( int affix );     /* "Extra Strong" */
/* How many affixes a boss of `level` has: boss.affixes count by levels. */
int    dboss_affix_count ( const DUNGEON_TUNING *tu, int level );
/* Rolls a boss's affixes from the run's seed: distinct, drawn by
   boss.affix.weight (a weight of 0 never rolls), as many as the level
   gives or as the weights allow. Returns the count; out[] the affixes. */
int    dboss_affix_roll  ( const DUNGEON_TUNING *tu, uint32_t seed, int level,
                           int out[DAFFIX_N] );

/* --------------------------------------------------- phase 2a: themes */

/*
 * A theme file, area/dungeon/themes/<key>.dat (section 2): #NAMES, #OPEN,
 * #DETAIL, #RACES, #KINDS, #NOT, #BOSSES (or the older #BOSSNAME and
 * #EPITHET), #POSE, #UNIQUES and #FEATURES. The strings are malloc'd;
 * dtheme_free gives them back.
 */
#define DTHEME_WORDS     48
#define DTHEME_KINDS     8      /* DFEAT_ENTRY .. DFEAT_GUARD, and the boss */
#define DTHEME_BOSS      7      /* the boss's room, in title[]/text[] */
#define DTHEME_KEY       16

typedef struct dtheme_list
{
    int   n;
    char *s[DTHEME_WORDS];
} DTHEME_LIST;

typedef struct dtheme_text
{
    DTHEME_LIST names, open, detail, races, kinds, nots, bossname, epithet, pose;
    char *title[DTHEME_KINDS], *text[DTHEME_KINDS];
    /* Five more themes: whole lines, split when used (dtheme_boss_split,
       dunique_split), each checked by dtheme_parse. */
    DTHEME_LIST bosses, uniques;
} DTHEME_TEXT;

/* Reads a theme file's text and checks it whole: every section but #KINDS,
   #NOT, #POSE and #UNIQUES has an entry (#BOSSES, or #BOSSNAME and
   #EPITHET), every boss and unique line reads, and #FEATURES has every
   kind. False, with why in err, and nothing kept. */
bool   dtheme_parse     ( DTHEME_TEXT *t, const char *text, char *err, size_t errsz );
void   dtheme_free      ( DTHEME_TEXT *t );
/* A room's title and description sentences for its feature, drawing from
   r as the game does. */
void   dtheme_room      ( const DTHEME_TEXT *t, int feature, bool last, DRNG *r,
                          const char **title, char *text, size_t size );
/* Whether a creature's short description fits the theme: no one in
   particular (" of "), none of #NOT's words, and one of #KINDS' (any, when
   the theme has no #KINDS). Whole words, any case. */
bool   dtheme_look_fits ( const DTHEME_TEXT *t, const char *short_descr );
/* A key fit for a theme: 1-15 lower-case letters. */
bool   dtheme_key_ok    ( const char *key );
/* The run's theme from its seed, by the tuning's themes row: an index into
   keys[] (the themes loaded), or -1 when none of them has a weight. */
int    dtheme_pick      ( const DTUNE_TABLE *t, uint32_t seed, const char *const keys[],
                          int nkeys );

/* ----------------------------- five more themes: bosses and uniques */

/*
 * #BOSSES: "name|epithet|flavour" a line -- "Morthal|the Hollow King|A king
 * who would not be buried ...". The boss is "<name> <epithet>"; the
 * flavour is told to the party when its floor is made and leads its
 * description.
 */
#define DTHEME_BOSS_NAME   64       /* name and epithet together */
#define DTHEME_FLAVOUR     240
bool   dtheme_boss_split ( const char *line, char *name, size_t nsz, char *flavour,
                           size_t fsz );
/* The run's boss from r (the run's naming stream): one draw from #BOSSES,
   or a #BOSSNAME and an #EPITHET as before. The #BOSSES entry, or -1. */
int    dtheme_boss_pick  ( const DTHEME_TEXT *t, DRNG *r, char *name, size_t nsz );

/*
 * #UNIQUES: "words|short|long|ability|line" a line -- a named creature a
 * floor may hold now and then (the uniques row), never twice in a run:
 *   words    what it answers to besides FOE ("ilka sporemother")
 *   short    its name ("Sporemother Ilka")
 *   long     how it stands in a room, a sentence ending in a full stop
 *   ability  its signature, used every `uniques every` rounds of its fight:
 *              spell:<name>   a spell (dunique_spell_ok), _ for a space,
 *                             at its foe or, for a shield, on itself
 *              burst:<fire|frost|acid|gas|lightning>   a blast on everyone
 *                             not of the dungeon in its room (affix.fire's
 *                             burst of a blow)
 *              drain          a drain of its foe, healing what it took
 *                             (affix.vampiric's drain and heal)
 *              frenzy         two more blows at once
 *   line     what the room sees as it does so: $n is the unique, $N its
 *            foe, and no other $ code
 */
#define DUNIQUE_SPELL     1
#define DUNIQUE_BURST     2
#define DUNIQUE_DRAIN     3
#define DUNIQUE_FRENZY    4
#define DUNIQUE_MAX       32        /* a theme's uniques a run can tell apart */

typedef struct dunique
{
    char words[64], shortd[64], longd[200], line[200];
    int  kind;
    char arg[32];                   /* the spell ("faerie fire") or the burst */
} DUNIQUE;

bool   dunique_split     ( const char *line, DUNIQUE *u, char *err, size_t errsz );
/* The spells a unique may use: harmful ones that need nothing carried and
   take no experience, and a few shields. */
bool   dunique_spell_ok  ( const char *name );
/* One of them a shield, which it casts on itself. */
bool   dunique_spell_self( const char *name );
/*
 * Whether floor `floor` of the run of `seed` holds a unique: `chance` in a
 * hundred (stream DRNG_UNIQUE), while fewer than `max` have come, drawn
 * among the `n` the theme has that `seen` (a bit an entry) lacks. Returns
 * the entry or -1; *room is a draw among `nrooms` (or -1).
 */
int    dunique_roll      ( uint32_t seed, int floor, int chance, int max, int count,
                           uint32_t seen, int n, int nrooms, int *room );
/* ------------------- Dec 2026: layouts, side vaults, floor modifiers */

/* A floor's layout parameters from the tuning: rooms, features, shapes
   and secret rooms. dungeon.c and SIMULATE both build them here, so a
   simulated floor is the floor STAT shows. */
void   dlayout_params_of ( const DUNGEON_TUNING *tu, DLAYOUT_PARAMS *p );
/* The floor (0-based, never the last) whose side passage leads down to a
   vault level, or -1: at most one a run, from the seed by bonus chance. */
int    dbonus_floor      ( const DUNGEON_TUNING *tu, uint32_t seed, int floors );
/* The plain room of a floor the side passage opens in, or -1. */
int    dbonus_passage    ( const DLAYOUT *l, uint32_t seed, int floor );
/* The floor's healing room: a plain room (not the entry, the stair or the
   guardian's) drawn at random from the nearest DHEAL_NEAR_PCT percent of
   the floor's rooms by steps from the entry; -1 when there is none. */
#define DHEAL_NEAR_PCT 15
int    dheal_pick        ( const DLAYOUT *l, uint32_t seed, int floor );
/* The vault level below floor `parent`: bonus rooms, no vault, shrine,
   trap or secret; its stairs room is the hoard. At most
   DLAYOUT_BONUS_ROOMS rooms. */
bool   dbonus_generate   ( DLAYOUT *out, const DUNGEON_TUNING *tu, uint32_t seed, int parent );
/* A floor's modifier from the seed: DMOD_NONE, or one drawn by
   modifier.weight with the mode's modifier chance. */
int    dmod_roll         ( const DUNGEON_TUNING *tu, uint32_t seed, int floor, bool hard );
const char *dmod_key     ( int mod );   /* "darkness" */
const char *dmod_name    ( int mod );   /* "Darkness" */
/* What a party is told on arriving at a floor with it, one sentence. */
const char *dmod_says    ( int mod );
int    dmod_find         ( const char *key );

#endif /* DUNGEON_RULES_H */
