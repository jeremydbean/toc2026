/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/

 
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <stdlib.h>
#include <errno.h>
#include <ctype.h>
#include <time.h>
#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#endif

#include "merc.h"
#include "text_fold.h"
#include "interp.h"
#include <limits.h>
#pragma GCC diagnostic ignored "-Wformat-security"
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 12
#pragma GCC diagnostic ignored "-Wuse-after-free"
#endif
#include "db.h"
#include "memrange.h"
#include "dungeon.h"

DECLARE_DO_FUN( do_look );
 
#if !defined(macintosh)
extern  int     _filbuf         args( (FILE *) );
#endif
 
extern bool merc_down;

static int16_t clamp_sh_int_from_long( long value )
{
    if ( value > SHRT_MAX )
        return SHRT_MAX;
    if ( value < SHRT_MIN )
        return SHRT_MIN;
    return (int16_t) value;
}

static int16_t fread_sh_int( FILE *fp )
{
    return clamp_sh_int_from_long( fread_number( fp ) );
}

/*
 * A record's own vnum: 0 ends the section, anything else must lie in
 * 1..MAX_VNUM. It used to be squeezed into an sh_int, so 40000 read as
 * -25536 and hashed to a negative bucket; an area file that names a vnum
 * the game cannot hold stops the boot, as every other malformed record
 * does.
 */
static int fread_record_vnum( FILE *fp, const char *section )
{
    int vnum = fread_number( fp );

    if ( vnum != 0 && ( vnum < 0 || vnum > MAX_VNUM ) )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "%s: vnum %%d is outside 1 to %d.",
                  section, MAX_VNUM );
        bug( buf, vnum );
        exit( 1 );
    }
    return vnum;
}

/* One read, then the bound: URANGE is a macro and would read the file
   up to three times. */
static int fread_hit_die( FILE *fp, int lo, int hi )
{
    int value = fread_number( fp );

    return URANGE( lo, value, hi );
}


 
/*
 * Globals.
 */
HELP_DATA *             help_first;
HELP_DATA *             help_last;
 
SHOP_DATA *             shop_first;
SHOP_DATA *             shop_last;
 
AREA_DATA *             new_area;
 
char                    bug_buf         [2*MAX_INPUT_LENGTH];
char *                  help_greeting;
char                    log_buf         [2*MAX_INPUT_LENGTH];
KILL_DATA               kill_table      [MAX_LEVEL];
NOTE_DATA *             note_list;
extern char * const     dir_name[];     /* act_move.c */
TELEPORT_ROOM_DATA *    teleport_room_list = NULL;
ROOM_AFF_DATA      *    room_aff_list = NULL;
TIME_INFO_DATA          time_info;
WEATHER_DATA            weather_info;
OBJ_DATA*		RELIC_1;
OBJ_DATA*		RELIC_2;
OBJ_DATA*		RELIC_3;
OBJ_DATA*		RELIC_4;
ROOM_INDEX_DATA*	RELIC_ROOM_1;
ROOM_INDEX_DATA*	RELIC_ROOM_2;
ROOM_INDEX_DATA*	RELIC_ROOM_3;
ROOM_INDEX_DATA*	RELIC_ROOM_4;

int16_t                  gsn_backstab;
int16_t                  gsn_smite;
int16_t                  gsn_dodge;
int16_t                  gsn_hide;
int16_t                  gsn_peek;
int16_t                  gsn_pick_lock;
int16_t                  gsn_sneak;
int16_t                  gsn_steal;
int16_t                  gsn_search;
 
int16_t                  gsn_disarm;
int16_t                  gsn_heros_grip;
int16_t                  gsn_enhanced_damage;
int16_t                  gsn_kick;
int16_t                  gsn_parry;
int16_t                  gsn_rescue;
int16_t                  gsn_second_attack;
int16_t                  gsn_third_attack;
 
int16_t                  gsn_blindness;
int16_t                  gsn_charm_person;
int16_t                  gsn_curse;
int16_t                  gsn_invis;
int16_t                  gsn_mass_invis;
int16_t                  gsn_poison;
int16_t                  gsn_plague;
int16_t                  gsn_sleep;
int16_t			gsn_ghostly_presence;
/* new gsns */
 
int16_t                  gsn_axe;
int16_t                  gsn_dagger;
int16_t                  gsn_flail;
int16_t                  gsn_mace;
int16_t                  gsn_polearm;
int16_t                  gsn_spear;
int16_t                  gsn_sword;
int16_t                  gsn_whip;
 
int16_t                  gsn_bash;
int16_t                  gsn_berserk;
int16_t                  gsn_dirt;
int16_t                  gsn_hand_to_hand;
int16_t                  gsn_trip;
int16_t                  gsn_aggrostab;
int16_t                  gsn_shove;
int16_t                  gsn_ride;
int16_t                  gsn_shield_block;
int16_t                  gsn_punch;
 
int16_t                  gsn_scribe;
int16_t                  gsn_concoct;
int16_t                  gsn_brew;
int16_t                  gsn_fast_healing;
int16_t                  gsn_haggle;
int16_t                  gsn_lore;
int16_t                  gsn_meditation;
int16_t                  gsn_shadowmeld;
int16_t                  gsn_stealth;
int16_t			gsn_danger_sense;
 
int16_t                  gsn_scrolls;
int16_t                  gsn_staves;
int16_t                  gsn_wands;
int16_t                  gsn_recall;
int16_t                  gsn_dual_wield;
int16_t                  gsn_destruction;
int16_t                  gsn_fatality;
int16_t                  gsn_archery;
int16_t                  gsn_sleight_of_hand;
int16_t                  gsn_tracking;
int16_t			gsn_despair;
int16_t			gsn_phase;
int16_t			gsn_listen_at_door;
int16_t                  gsn_doorbash;
 
/* psi skills */
int16_t         gsn_confuse;
int16_t         gsn_torment;
int16_t         gsn_nightmare;
int16_t         gsn_ego_whip;
int16_t         gsn_pyrotechnics;
int16_t         gsn_mindblast;
int16_t         gsn_clairvoyance;
int16_t         gsn_telekinesis;
int16_t         gsn_astral_walk;
int16_t         gsn_shift;
int16_t         gsn_project;
int16_t         gsn_transfusion;
int16_t         gsn_psionic_armor;
int16_t         gsn_psychic_shield;
int16_t         gsn_mindbar;
int16_t         gsn_mindleech;
int16_t         gsn_enervate;
 
/* monk gsn's */
int16_t         gsn_steel_fist;
int16_t         gsn_crane_dance;
int16_t         gsn_nerve_damage;
int16_t         gsn_blinding_fists;
int16_t         gsn_fists_of_fury;
int16_t         gsn_stunning_blow;
int16_t         gsn_iron_skin;
int16_t         gsn_levitate;
 
/* Castle gsn's */
int16_t		gsn_dshield;
int16_t		gsn_baura;

/* Immortal command gsn's */
int16_t		gsn_empower;
int16_t		gsn_titanic;
int16_t		gsn_petrify;
int16_t		gsn_luck;

/* The new abilities, phase 1 (abilities_round.c). */
int16_t		gsn_provoke;
int16_t		gsn_hamstring;
int16_t		gsn_sweeping_strike;
int16_t		gsn_bulwark;
int16_t		gsn_headsmans_blow;
int16_t		gsn_war_cry;
int16_t		gsn_circle;
int16_t		gsn_throat_jab;
int16_t		gsn_tumble;
int16_t		gsn_renewal;
int16_t		gsn_aegis;
int16_t		gsn_guardian_angel;
int16_t		gsn_still_mind;
int16_t		gsn_mana_ward;
int16_t		gsn_corpse_burst;
int16_t		gsn_silence;

/* The new abilities, stage 3a (abilities_hero.c). */
int16_t		gsn_frozen_tomb;
int16_t		gsn_vanish;
int16_t		gsn_divine_refuge;
int16_t		gsn_feign_death;
int16_t		gsn_soul_exchange;
int16_t		gsn_intimidating_roar;
int16_t		gsn_last_stand;
int16_t		gsn_spellsurge;
int16_t		gsn_hymn_of_renewal;
int16_t		gsn_shadow_dance;
int16_t		gsn_bladestorm;
int16_t		gsn_touch_of_karma;
int16_t		gsn_seven_sided_strike;
int16_t		gsn_army_of_the_dead;
int16_t		gsn_heroism;
int16_t		gsn_escape_grace;
int16_t		gsn_cowering;
int16_t		gsn_heroism_spent;

/* The new abilities, stage 3b (abilities_trick.c). */
int16_t		gsn_ventriloquate;
int16_t		gsn_lure;
int16_t		gsn_disguise;
int16_t		gsn_smoke_cloud;
int16_t		gsn_sneezing;
int16_t		gsn_prank;
int16_t		gsn_psychic_scream;
int16_t		gsn_dominate_mind;
int16_t		gsn_psionic_storm;
int16_t		gsn_ascendance;
/*
 * Locals.
 */
MOB_INDEX_DATA *        mob_index_hash          [MAX_KEY_HASH];
OBJ_INDEX_DATA *        obj_index_hash          [MAX_KEY_HASH];
ROOM_INDEX_DATA *       room_index_hash         [MAX_KEY_HASH];
char *                  string_hash             [MAX_KEY_HASH];
 
AREA_DATA *             area_first;
AREA_DATA *             area_last;
 
char *                  string_space;
char *                  top_string;
char                    str_empty       [1];
 
int                     top_affect;
int                     top_area;
int                     top_ed;
int			top_new_action;
int                     top_exit;
int                     top_help;
int                     top_mob_index;
int                     top_obj_index;
int                     top_reset;
int                     top_room;
int                     top_vnum_room;
int                     top_vnum_mob;
int                     top_vnum_obj;
int                     top_shop;

/*
 * Every world room and every mobile prototype, densely, so a random pick
 * is one draw (review, 2026-11-12). Vnums are not dense: with 7,767 rooms
 * below 32,768 and one at 999,999, a guess between 0 and top_vnum_room
 * found a room about one try in 129, and two hundred tries all missed one
 * time in five -- TELEPORT fizzled and a recall misfire fell back to the
 * Temple for want of a room, not for want of an eligible one. Drawing
 * from these keeps the old distribution (every room equally likely) and
 * never misses. A pocket room (rope trick, haven) is not a world room and
 * is not listed: nothing random should land in somebody's pocket.
 */
typedef struct
{
    void **items;
    int    count;
    int    cap;
} INDEX_LIST;

static INDEX_LIST room_index_list;
static INDEX_LIST mob_index_list;

static void index_list_add( INDEX_LIST *list, void *item )
{
    if ( list->count >= list->cap )
    {
	int cap = list->cap > 0 ? list->cap * 2 : 1024;
	void **grown = realloc( list->items, (size_t) cap * sizeof( *grown ) );

	if ( grown == NULL )
	{
	    bug( "index_list_add: out of memory at %d entries.", list->count );
	    exit( 1 );
	}
	list->items = grown;
	list->cap = cap;
    }
    list->items[list->count++] = item;
}

/* Order does not matter to a uniform draw, so the last takes its place. */
static void index_list_remove( INDEX_LIST *list, const void *item )
{
    int i;

    for ( i = 0; i < list->count; i++ )
	if ( list->items[i] == item )
	{
	    list->items[i] = list->items[--list->count];
	    return;
	}
}

static void *index_list_pick( const INDEX_LIST *list )
{
    if ( list->count <= 0 )
	return NULL;
    return list->items[number_range( 0, list->count - 1 )];
}

/* A room joins the world: the hash GET_ROOM_INDEX reads, and the list a
   random pick draws from. */
static void room_index_link( ROOM_INDEX_DATA *room )
{
    int iHash = room->vnum % MAX_KEY_HASH;

    room->next = room_index_hash[iHash];
    room_index_hash[iHash] = room;
    index_list_add( &room_index_list, room );
}

/* extract_room's half: a freed room is never drawn. */
void room_index_forget( ROOM_INDEX_DATA *room )
{
    index_list_remove( &room_index_list, room );
}

static void mob_index_link( MOB_INDEX_DATA *mob )
{
    int iHash = mob->vnum % MAX_KEY_HASH;

    mob->next = mob_index_hash[iHash];
    mob_index_hash[iHash] = mob;
    index_list_add( &mob_index_list, mob );
}

/* One world room, every one equally likely; NULL only in an empty world. */
ROOM_INDEX_DATA *random_room_index( void )
{
    return (ROOM_INDEX_DATA *) index_list_pick( &room_index_list );
}

/* One world room ok() accepts, every one equally likely; NULL when none
   does. One pass with reservoir sampling, so it never misses a room that
   is there, however the vnums are spread. */
ROOM_INDEX_DATA *random_room_where( bool (*ok)( ROOM_INDEX_DATA *room ) )
{
    ROOM_INDEX_DATA *chosen = NULL;
    int seen = 0;
    int i;

    for ( i = 0; i < room_index_list.count; i++ )
    {
	ROOM_INDEX_DATA *room = (ROOM_INDEX_DATA *) room_index_list.items[i];

	if ( ok( room ) && number_range( 1, ++seen ) == 1 )
	    chosen = room;
    }
    return chosen;
}

/* One mobile prototype, every one equally likely. */
MOB_INDEX_DATA *random_mob_index( void )
{
    return (MOB_INDEX_DATA *) index_list_pick( &mob_index_list );
}

int                     mobile_count = 0;
int                     newmobs = 0;
int                     newobjs = 0;
 
struct   social_type    social_table            [MAX_SOCIALS];
int      social_count           = 0;
 
const   int  dice_thrown     []              =
{
    2,3,3,3,3,4,4,4,3,3,3,4,4,4,4,4,4,4,4,4,5,5,4,4,5,7,4,6,6,5,5,5,
    6,6,6,6,6,6,7,7,7,5,5,5,6,7,8,8,6,6,6,6,7,8,8,8,8,8,8,8,8,8,8,8
};
 
const   int  dice_size       []              =
{
    4,3,3,3,4,3,3,3,5,6,6,4,4,5,5,5,5,6,6,6,5,5,7,7,6,4,8,5,5,7,7,7,
    6,6,6,7,7,7,6,6,6,9,9,9,8,7,6,6,9,9,9,9,8,7,7,7,7,7,7,7,7,7,7,7
};
 
char *  const   room_aff_type   [ROOM_AFF_TYPES] =
{
  "none", "stinking cloud", "extra dimensional", "volcanic", "shocker"
};
/* Every type room_affect() acts on has a name here: the table stopped at
   volcanic, so a SHOCKER room (4) was either read past its end or, once the
   loader checked, refused at boot (2026-11-12). */
_Static_assert( SHOCKER < ROOM_AFF_TYPES && STINKING_CLOUD < ROOM_AFF_TYPES
                && EXTRA_DIMENSIONAL < ROOM_AFF_TYPES && VOLCANIC < ROOM_AFF_TYPES,
                "room_aff_type[] must name every room affect type" );
 
/*
 * Memory management.
 * Increase MAX_STRING if you have too.
 * Tune the others only if you understand what you're doing.
 */

#define                 MAX_STRING      5000000
/*#define                 MAX_PERM_BLOCK  262144*/
#define                 MAX_PERM_BLOCK  524288

#define                 MAX_MEM_LIST    12

/* alloc_mem's size classes. Nothing is kept on a list by class any more
   (alloc_mem is calloc); they still set the largest block alloc_mem gives,
   which the pager and the output buffer are held to, and how much an
   ordinary build allocates for a request. */
const int               rgSizeList      [MAX_MEM_LIST]  =
{
    16, 32, 64, 128, 256, 1024, 2048, 4096, 8192, 16384, 32768-64
};
 
int                     nAllocString;
int                     sAllocString;
int                     nAllocPerm;
int                     sAllocPerm;
 
 
 
/*
 * Semi-locals.
 */
bool                    fBootDb;
FILE *                  fpArea;
char                    strArea[MAX_INPUT_LENGTH];
/* The file load_area_file currently has open, so load_area can record it
   against the area it is about to build. strArea is the name from area.lst,
   which is not the same thing once seasonal variants redirect it. */
char                    current_area_file[MAX_INPUT_LENGTH];
 
 
 
/*
 * Local booting procedures.
*/
void    init_mm         args( ( void ) );
void    load_area_file  args( ( const char *strArea ) );
void    load_area       args( ( FILE *fp ) );
void    load_areadata   args( ( FILE *fp ) );
void    load_helps      args( ( FILE *fp ) );
void    load_mobiles    args( ( FILE *fp ) );
void    load_objects    args( ( FILE *fp ) );
void    load_resets     args( ( FILE *fp ) );
void    load_rooms      args( ( FILE *fp ) );
void    load_shops      args( ( FILE *fp ) );
void    load_socials    args( ( FILE *fp ) );
void    load_specials   args( ( FILE *fp ) );
void    load_notes      args( ( void ) );
void	load_ban	args( ( void ) );
void    fix_exits       args( ( void ) );
void    fix_reset_room_limits args( ( void ) );
void	load_wizlist	args( ( void ) );
void	load_relics	args( ( void ) );
 
void    reset_area      args( ( AREA_DATA * pArea ) );
 
#if defined(unix)
/* RT max open files fix */
 
static void maxfilelimit(void)
{
#ifndef linux
    struct rlimit r;
 
    getrlimit(RLIMIT_NOFILE, &r);
    r.rlim_cur = r.rlim_max;
    setrlimit(RLIMIT_NOFILE, &r);
#endif
}
#endif
 
/*
 * Big mama top level function.
 */
void boot_db( void )
{

#if defined(unix)
    /* open file fix */
    maxfilelimit();
#endif
 
    /*
     * Init some data space stuff.
     */
    {
        if ( ( string_space = calloc( 1, MAX_STRING ) ) == NULL )
        {
            bug( "Boot_db: can't alloc %d string space.", MAX_STRING );
            exit( 1 );
        }
        top_string      = string_space;
        fBootDb         = true;
    }
 
    /*
     * Init random number generator.
     */
    {
        init_mm( );
    }

    list_init( &character_list );
    list_init( &object_list );
 
    /*
     * Set time and weather.
     */
    {
        long lhour, lday, lmonth;
 
        lhour           = (current_time - 650336715)
                        / (PULSE_TICK / PULSE_PER_SECOND);
        time_info.hour  = (int)(lhour  % 24);
        lday            = lhour  / 24;
        time_info.day   = (int)(lday   % 35);
        lmonth          = lday   / 35;
        time_info.month = (int)(lmonth % 17);
        time_info.year  = (int)(lmonth / 17);
 
             if ( time_info.hour <  5 ) weather_info.sunlight = SUN_DARK;
        else if ( time_info.hour <  6 ) weather_info.sunlight = SUN_RISE;
        else if ( time_info.hour < 19 ) weather_info.sunlight = SUN_LIGHT;
        else if ( time_info.hour < 20 ) weather_info.sunlight = SUN_SET;
        else                            weather_info.sunlight = SUN_DARK;
 
	if( time_info.day == 0 || time_info.day < 10)
		weather_info.moon_phase = MOON_NEW;
	if( time_info.day == 10 || time_info.day < 23)
		weather_info.moon_phase = MOON_WAXING;
	if( time_info.day == 23 || time_info.day < 25)
		weather_info.moon_phase = MOON_FULL;
	if( time_info.day == 25 || time_info.day < 34)
		weather_info.moon_phase = MOON_WANING;

	if(time_info.hour >= 19 || time_info.hour < 7)
	   weather_info.moon_place = MOON_UP;
	else
	   weather_info.moon_place = MOON_DOWN;

        weather_info.change     = 0;
        weather_info.mmhg       = 960;
        if ( time_info.month >= 7 && time_info.month <=12 )
            weather_info.mmhg += number_range( 1, 50 );
        else
            weather_info.mmhg += number_range( 1, 80 );
 
             if ( weather_info.mmhg <=  980 ) weather_info.sky = SKY_LIGHTNING;
        else if ( weather_info.mmhg <= 1000 ) weather_info.sky = SKY_RAINING;
        else if ( weather_info.mmhg <= 1020 ) weather_info.sky = SKY_CLOUDY;
        else                                  weather_info.sky = SKY_CLOUDLESS;
 
    }
 
    /*
     * Assign gsn's for skills which have them.
     */
    {
        int sn;
 
        for ( sn = 0; sn < MAX_SKILL; sn++ )
        {
            if ( skill_table[sn].pgsn != NULL )
                *skill_table[sn].pgsn = clamp_sh_int_from_long( sn );
        }
    }

 
    /*
     * Read in all the area files.
     */
    {
        FILE *fpList;
 
        if ( ( fpList = fopen( AREA_LIST, "r" ) ) == NULL )
        {
            perror( AREA_LIST );
            exit( 1 );
        }
 
        for ( ; ; )
        {
            toc_strlcpy( strArea, fread_word( fpList ), sizeof(strArea) );
            if ( strArea[0] == '$' )
                break;

            load_area_file( get_seasonal_area(strArea) );
        }
        fclose( fpList );

        /* Then the areas built in game (ANEW), from their own list. It is
           missing until somebody builds one, and that is no error. Loaded
           last, so a reset in one can name anything shipped. */
        if ( ( fpList = fopen( BUILT_AREA_LIST, "r" ) ) != NULL )
        {
            for ( ; ; )
            {
                char note[MAX_INPUT_LENGTH * 2];
                FILE *probe;

                toc_strlcpy( strArea, fread_word( fpList ), sizeof(strArea) );
                if ( strArea[0] == '$' || strArea[0] == '\0' )
                    break;
                /* A built area that is listed but gone is a builder's
                   loss, not a reason to keep the whole game down. */
                if ( ( probe = fopen( strArea, "r" ) ) == NULL )
                {
                    snprintf( note, sizeof(note), "Boot_db: built area %s is "
                              "listed but missing; skipped.", strArea );
                    log_string( note );
                    continue;
                }
                fclose( probe );
                load_area_file( strArea );
            }
            fclose( fpList );
        }

        /*
         * The area that rooms built in game belong to.
         *
         * If area.lst loaded the builder file, everything saved there
         * last boot is already in it, and that is the area to carry on
         * building in. Making a second one would mean the first save
         * of this session writing over the last session's work.
         */
        for ( new_area = area_first;
              new_area != NULL;
              new_area = new_area->next )
        {
            if ( new_area->file_name != NULL
              && !str_cmp( new_area->file_name, BUILDER_AREA_FILE ) )
                break;
        }

        if ( new_area == NULL )
        {
            new_area                = alloc_perm( sizeof(*new_area) );
            new_area->reset_first   = NULL;
            new_area->reset_last    = NULL;
            new_area->name          = str_dup( "Newly Created Area" );
            new_area->file_name     = str_dup( BUILDER_AREA_FILE );
            new_area->age           = 15;
            new_area->nplayer       = 0;
            new_area->empty         = false;
            new_area->disaster_type = 0;

            if ( area_first == NULL )
                area_first = new_area;
            if ( area_last  != NULL )
                area_last->next = new_area;
            area_last       = new_area;
            new_area->next  = NULL;

            top_area++;
        }
 
    }

 
    /*
     * Fix up exits.
     * Declare db booting over.
     * Reset all areas once.
     * Load up the notes file.
     */
    {
        fill_comm_table_index();
        fill_social_table_index();
        fix_exits( );
        fix_reset_room_limits( );
        fBootDb = false;
        area_update( );
        load_notes( );
	load_ban( );
/*	load_wizlist( );*/
        load_pkills( );
        walkto_load( );
        changes_load( );
        /* The bestiary's lists, then its achievement rows: before any
           player is read, so their saved rows are known (bestiary.c). */
        bestiary_boot( );
        /* The dungeons' tuning, theme and looks (dungeon.c), after the
           mobiles they borrow from. */
        dungeon_boot( );
//	load_relics();  REMOVERELIC
    }

    return;
}
 
 
/*
 * Load Area File loads the whole file
 */
void load_area_file( const char *area_filename )
{
    toc_strlcpy( current_area_file, area_filename, sizeof(current_area_file) );

    if ( area_filename[0] == '-' )
    {
        fpArea = stdin;
    }
    else
    {
        if ( ( fpArea = fopen( area_filename, "r" ) ) == NULL )
        {
            perror( area_filename );
            exit( 1 );
        }
    }
 
    for ( ; ; )
    {
        const char *word;
 
        if ( fread_letter( fpArea ) != '#' )
        {
            bug( "Boot_db: # not found.", 0 );
            exit( 1 );
        }
 
        word = fread_word( fpArea );
 
             if ( word[0] == '$'               )                 break;
        else if ( !str_cmp( word, "AREA"     ) ) load_area    (fpArea);
        else if ( !str_cmp( word, "AREADATA" ) ) load_areadata(fpArea);
        else if ( !str_cmp( word, "HELPS"    ) ) load_helps   (fpArea);
        else if ( !str_cmp( word, "MOBILES"  ) ) load_mobiles (fpArea);
        else if ( !str_cmp( word, "OBJECTS"  ) ) load_objects (fpArea);
        else if ( !str_cmp( word, "RESETS"   ) ) load_resets  (fpArea);
        else if ( !str_cmp( word, "ROOMS"    ) ) load_rooms   (fpArea);
        else if ( !str_cmp( word, "SHOPS"    ) ) load_shops   (fpArea);
        else if ( !str_cmp( word, "SOCIALS"  ) ) load_socials (fpArea);
        else if ( !str_cmp( word, "SPECIALS" ) ) load_specials(fpArea);
        else
        {
            bug( "Boot_db: bad section name.", 0 );
            exit( 1 );
        }
    }
 
    if ( fpArea != stdin )
        fclose( fpArea );
    fpArea = NULL;
}
 
/*
 * Snarf an 'area' header line.
 */
void load_area( FILE *fp )
{
    AREA_DATA *pArea;
 
    pArea                = alloc_perm( sizeof(*pArea) );
    pArea->reset_first   = NULL;
    pArea->reset_last    = NULL;
    pArea->name          = fread_string( fp );
    pArea->file_name     = str_dup( current_area_file );
    /* A legacy #AREA header declares no vnum range, so this area is
       read-mostly. A buildable range only comes from #AREADATA (ANEW). */
    pArea->min_vnum      = 0;
    pArea->max_vnum      = 0;
    pArea->builders      = NULL;
    pArea->age           = 15;
    pArea->nplayer       = 0;
    pArea->empty         = false;
    pArea->disaster_type = 0;

    if ( area_first == NULL )
        area_first = pArea;
    if ( area_last  != NULL )
        area_last->next = pArea;
    area_last   = pArea;
    pArea->next = NULL;

    top_area++;
    return;
}


/*
 * Snarf an '#AREADATA' header: the modern form that carries a vnum range,
 * so an area built in game (ANEW) reloads as buildable. Keyword lines run
 * until 'End'; an unknown keyword is skipped rather than fatal, so a newer
 * file still loads on an older build.
 */
void load_areadata( FILE *fp )
{
    AREA_DATA *pArea;
    char *word;

    pArea                = alloc_perm( sizeof(*pArea) );
    pArea->reset_first   = NULL;
    pArea->reset_last    = NULL;
    pArea->name          = str_dup( "Unnamed Area" );
    pArea->file_name     = str_dup( current_area_file );
    pArea->min_vnum      = 0;
    pArea->max_vnum      = 0;
    pArea->builders      = NULL;
    pArea->age           = 15;
    pArea->nplayer       = 0;
    pArea->empty         = false;
    pArea->disaster_type = 0;

    for ( ; ; )
    {
        word = feof( fp ) ? "End" : fread_word( fp );

        if ( !str_cmp( word, "End" ) )
            break;
        else if ( !str_cmp( word, "Name" ) )
        {
            free_string( pArea->name );
            pArea->name = fread_string( fp );
        }
        else if ( !str_cmp( word, "Builders" ) )
        {
            free_string( pArea->builders );
            pArea->builders = fread_string( fp );
        }
        else if ( !str_cmp( word, "VNUMs" ) )
        {
            pArea->min_vnum = fread_number( fp );
            pArea->max_vnum = fread_number( fp );
            /* The range bounds every walk over this area's prototypes
               (ASAVE, ALIST, the free-vnum finder); a short held it under
               32,767, so it is held to MAX_VNUM here instead. */
            if ( pArea->min_vnum < 0 || pArea->max_vnum > MAX_VNUM
              || pArea->min_vnum > pArea->max_vnum )
            {
                char buf[MAX_STRING_LENGTH];

                snprintf( buf, sizeof(buf), "Load_areadata: VNUMs %d %d is not a range in 1 to %d.",
                          pArea->min_vnum, pArea->max_vnum, MAX_VNUM );
                bug( buf, 0 );
                exit( 1 );
            }
        }
        else
        {
            /* An unknown keyword's value is one string; drop it. */
            fread_to_eol( fp );
        }
    }

    if ( area_first == NULL )
        area_first = pArea;
    if ( area_last  != NULL )
        area_last->next = pArea;
    area_last   = pArea;
    pArea->next = NULL;

    top_area++;
    return;
}


/* The buildable area a vnum belongs to, by its declared range, or NULL.
   new_area (custom.are) is the fallback home for rooms built with GOTO. */
AREA_DATA *area_for_vnum( int vnum )
{
    AREA_DATA *pArea;

    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        if ( area_is_built( pArea )
          && vnum >= pArea->min_vnum && vnum <= pArea->max_vnum )
            return pArea;
    }

    return NULL;
}


/*
 * An area made in game with ANEW: one whose file is in built/. A declared
 * range alone is not enough -- sinistra.are shipped in ROM OLC's own
 * #AREADATA format, VNUMs and all, and read as buildable by anyone it
 * named until 2026-10-08.
 */
bool area_is_built( AREA_DATA *pArea )
{
    size_t n = strlen( BUILT_AREA_DIR );

    return pArea != NULL && pArea->min_vnum > 0 && pArea->file_name != NULL
        && !strncmp( pArea->file_name, BUILT_AREA_DIR, n )
        && pArea->file_name[n] == '/';
}


/* A shipped area is read-mostly; a buildable area (ANEW, or the builder
   workshop) may be edited freely by whoever may build there. */
bool area_is_buildable( AREA_DATA *pArea )
{
    return pArea != NULL && ( area_is_built( pArea ) || pArea == new_area );
}
 
 
 
/*
 * Snarf a help section.
 */
/*
 * A keyword header that wraps a line is read with the line break in it,
 * and one_argument ends a word only at a space: "ELECTRIC\n\rCALL" was one
 * word, so neither ELECTRIC nor CALL LIGHTNING found the page (help review,
 * 2026-10-27). Fold every run of whitespace to one space. The keyword is
 * read into string space, so it is replaced, never freed.
 */
static void help_fold_keyword( HELP_DATA *pHelp )
{
    char buf[MAX_STRING_LENGTH];
    int changed = 0;

    /* fold_whitespace never writes past buf and never cuts a keyword
       short: a header too long to fold is kept as read, and said. */
    if ( fold_whitespace( pHelp->keyword, buf, sizeof(buf), &changed ) < 0 )
    {
        bug( "Load_helps: a keyword header over %d characters is kept unfolded.",
             (int) sizeof(buf) - 1 );
        return;
    }
    if ( changed )
        pHelp->keyword = str_dup( buf );
}

void load_helps( FILE *fp )
{
    HELP_DATA *pHelp;
 
    for ( ; ; )
    {
        pHelp           = alloc_perm( sizeof(*pHelp) );
        pHelp->level    = clamp_sh_int_from_long( fread_number( fp ) );
        pHelp->keyword  = fread_string( fp );
        if ( pHelp->keyword[0] == '$' )
            break;
        help_fold_keyword( pHelp );
        pHelp->text     = fread_string( fp );
 
        if ( !str_cmp( pHelp->keyword, "greeting" ) )
            help_greeting = pHelp->text;
 
        if ( help_first == NULL )
            help_first = pHelp;
        if ( help_last  != NULL )
            help_last->next = pHelp;
 
        help_last       = pHelp;
        pHelp->next     = NULL;
        top_help++;
    }
 
    return;
}
 
/* One social into the table, which is a fixed MAX_SOCIALS long: a socials
   file with more wrote past its end (fuzzing, 2026-11-12). At boot that is
   a malformed file, which stops it like every other. */
static void social_add( const struct social_type *social )
{
    if ( social_count >= MAX_SOCIALS )
    {
        bug( "Load_socials: more than %d socials.", MAX_SOCIALS );
        exit( 1 );
    }
    social_table[social_count++] = *social;
}

/* snarf a socials file */
void load_socials( FILE *fp)
{
    for ( ; ; )
    {
        struct social_type social;
        char *temp;
        /* clear social */
        social.char_no_arg = NULL;
        social.others_no_arg = NULL;
        social.char_found = NULL;
        social.others_found = NULL;
        social.vict_found = NULL;
        social.char_not_found = NULL;
        social.char_auto = NULL;
        social.others_auto = NULL;
 
        temp = fread_word(fp);
        if (!strcmp(temp,"#0"))
            return;  /* done */
 
    toc_strlcpy(social.name, temp, sizeof(social.name));
        fread_to_eol(fp);
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.char_no_arg = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.char_no_arg = temp;
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.others_no_arg = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.others_no_arg = temp;
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.char_found = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.char_found = temp;
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.others_found = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.others_found = temp;
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.vict_found = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.vict_found = temp;
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.char_not_found = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.char_not_found = temp;
 
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.char_auto = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.char_auto = temp;
         
        temp = fread_string_eol(fp);
        if (!strcmp(temp,"$"))
             social.others_auto = NULL;
        else if (!strcmp(temp,"#"))
        {
             social_add( &social );
             continue;
        }
        else
            social.others_auto = temp; 
        
        social_add( &social );
   }
   return;
}
    
 
 
/*
 * read_mob_action:  reads in a new action for M-style mobs
 * by Haiku
 */
static MOB_ACTION_DATA * read_mob_action( FILE *fp )
{
    MOB_ACTION_DATA * new_action;
 
    new_action                  = alloc_perm( sizeof(*new_action) );
    new_action->level           = clamp_sh_int_from_long( fread_number(fp) );
    new_action->not_vict_action = fread_string(fp);
    new_action->vict_action     = fread_string(fp);
    return new_action;
}

static void read_m_mob_extras( FILE *fp, MOB_INDEX_DATA *pMobIndex )
{
    MOB_ACTION_DATA *new_action, *prev_action = NULL;
    char letter;
 
    if (fread_letter(fp) != '{')
    {
        bug("Load_mobiles: vnum %d, { } section not found for M-style mobile.", pMobIndex->vnum);
        exit ( 1 );
    }
 
    while ((letter=fread_letter(fp)) != '}')
    {
        switch (letter)
        {
            default : bug("Load_mobiles: vnum %d, unknown field in M-style section.", pMobIndex->vnum);
                      exit ( 1 );
 
            case ('A')  : new_action = read_mob_action(fp);
                          if (pMobIndex->action == NULL)
                              pMobIndex->action = new_action;
                          if (prev_action != NULL)
                              prev_action->next = new_action;
                          prev_action = new_action;
                          break;
        }
    }
}
 
/*
 * The most the level roll below can give a mobile of this level, in
 * copper -- the yardstick for a figure the area file gives instead.
 */
static long mob_wealth_roll_max( int level )
{
    long l = UMAX( 1, level );

    if ( l < 5 )
        return 2 * l;
    if ( l < 10 )
        return 2 * l * COPPER_PER_SILVER + 4 * l;
    if ( l < 20 )
        return l * COPPER_PER_GOLD + 2 * l * COPPER_PER_SILVER + 8 * l;
    if ( l < 30 )
        return 2 * l * COPPER_PER_GOLD + 4 * l * COPPER_PER_SILVER + 16 * l;
    if ( l < 50 )
        return 3 * l * COPPER_PER_GOLD + 6 * l * COPPER_PER_SILVER + 12 * l;
    return ( l / 2 ) * COPPER_PER_PLATINUM + 4 * l * COPPER_PER_GOLD
         + 8 * l * COPPER_PER_SILVER + 4 * l;
}

/*
 * A mobile's coin, from the one wealth figure an area file gives it. A
 * figure of 0 means "what a mobile of this level carries", rolled once
 * here for the prototype. The level has to be set first. The figure itself
 * is kept so that saving the area writes back what was read.
 *
 * A figure splits into every denomination at once (a 179th of it in
 * platinum, a 69th in gold...), so 400 is two platinum: a level 8 outlaw
 * paid a level 9 more than two thousand of his kills (play journal,
 * 2026-11-04), and 414 of the world's mobiles paid over ten times what
 * their level carries. A figure's coin is now held to MOB_WEALTH_CAP_ROLLS
 * times the most the level roll gives (owner: "fix the gold thing"), so a
 * rich mobile is still rich for its level and prices, which are sized
 * against the roll, keep their meaning.
 */
#define MOB_WEALTH_CAP_ROLLS 3

void mob_index_set_wealth( MOB_INDEX_DATA *pMobIndex, long total )
{
    pMobIndex->wealth       = total;
    pMobIndex->new_platinum = 0;
    pMobIndex->new_gold     = 0;
    pMobIndex->new_silver   = 0;
    pMobIndex->new_copper   = 0;

    if(total != 0) {
        pMobIndex->new_platinum = UMAX(0,total/179);
        pMobIndex->new_gold     = UMAX(0,total/69);
        pMobIndex->new_silver   = UMAX(0,total/39);
        pMobIndex->new_copper   = UMAX(0,total/29);

        {
            long cap = MOB_WEALTH_CAP_ROLLS * mob_wealth_roll_max( pMobIndex->level );
            long have = pMobIndex->new_platinum * COPPER_PER_PLATINUM
                      + pMobIndex->new_gold * COPPER_PER_GOLD
                      + pMobIndex->new_silver * COPPER_PER_SILVER
                      + pMobIndex->new_copper;

            if ( have > cap )
            {
                pMobIndex->new_platinum = cap / COPPER_PER_PLATINUM;
                cap %= COPPER_PER_PLATINUM;
                pMobIndex->new_gold     = cap / COPPER_PER_GOLD;
                cap %= COPPER_PER_GOLD;
                pMobIndex->new_silver   = cap / COPPER_PER_SILVER;
                pMobIndex->new_copper   = cap % COPPER_PER_SILVER;
            }
        }
    } else {
        if(pMobIndex->level < 5) {
            pMobIndex->new_copper = number_range(1,2*pMobIndex->level);
        } else if(pMobIndex->level < 10) {
            pMobIndex->new_silver = number_range(1,2*pMobIndex->level);
            pMobIndex->new_copper = number_range(1,4*pMobIndex->level);
        } else if(pMobIndex->level < 20) {
            pMobIndex->new_gold =   number_range(1,pMobIndex->level);
            pMobIndex->new_silver = number_range(1,2*pMobIndex->level);
            pMobIndex->new_copper = number_range(1,8*pMobIndex->level);
        } else if(pMobIndex->level < 30) {
            pMobIndex->new_gold =   number_range(1,2*pMobIndex->level);
            pMobIndex->new_silver = number_range(1,4*pMobIndex->level);
            pMobIndex->new_copper = number_range(1,16*pMobIndex->level);
        } else if(pMobIndex->level < 50) {
            pMobIndex->new_gold =   number_range(1,3*pMobIndex->level);
            pMobIndex->new_silver = number_range(1,6*pMobIndex->level);
            pMobIndex->new_copper = number_range(1,12*pMobIndex->level);
        } else {
            pMobIndex->new_platinum = number_range(1,pMobIndex->level/2);
            pMobIndex->new_gold =     number_range(1,4*pMobIndex->level);
            pMobIndex->new_silver =   number_range(1,8*pMobIndex->level);
            pMobIndex->new_copper =   number_range(1,4*pMobIndex->level);
        }
    }
}


/*
 * Snarf a mob section.  new style
 */
void load_mobiles( FILE *fp )
{
    MOB_INDEX_DATA *pMobIndex;
    bool tempFlag;
 
    for ( ; ; )
    {
        int vnum;
        char letter,temp;
        int total;
 
        letter                          = fread_letter( fp );
        if ( letter != '#' )
        {
            bug( "Load_mobiles: # not found.", 0 );
            exit( 1 );
        }
 
        vnum                            = fread_record_vnum( fp, "Load_mobiles" );
        if ( vnum == 0 )
            break;
 
        tempFlag = fBootDb; /* We don't care about the fBootDB flag here */
        fBootDb  = false;
        if ( get_mob_index( vnum ) != NULL )
        {
            bug( "Load_mobiles: vnum %d duplicated.", vnum );
            exit( 1 );
        }
        fBootDb = tempFlag;   /* Restore the boot flag */
 
        pMobIndex                       = alloc_perm( sizeof(*pMobIndex) );
        pMobIndex->vnum                 = vnum;
        pMobIndex->new_format           = true;
        newmobs++;
        pMobIndex->player_name          = fread_string( fp );
        pMobIndex->short_descr          = fread_string( fp );
        pMobIndex->long_descr           = fread_string( fp );
        pMobIndex->description          = fread_string( fp );
        pMobIndex->race                 = clamp_sh_int_from_long( race_lookup(fread_string( fp )) );
 
        pMobIndex->long_descr[0]        = UPPER(pMobIndex->long_descr[0]);
        pMobIndex->description[0]       = UPPER(pMobIndex->description[0]);
 
        pMobIndex->act                  = fread_flag( fp ) | ACT_IS_NPC
                                        | race_table[pMobIndex->race].act;
        if(IS_SET(pMobIndex->act,ACT_FLAGS2) )
           pMobIndex->act2              = fread_flag( fp );
        pMobIndex->affected_by          = fread_flag( fp )
                                        | race_table[pMobIndex->race].aff;
        if(IS_SET(pMobIndex->affected_by,AFF_FLAGS2) )
           pMobIndex->affected_by2      = fread_flag( fp );
        pMobIndex->pShop                = NULL;
        pMobIndex->alignment            = fread_sh_int( fp );
        letter                          = fread_letter( fp );
 
        pMobIndex->level                = fread_sh_int( fp );
        pMobIndex->hitroll              = fread_sh_int( fp );

        /* Both are sh_int values: so is the larger. */
        pMobIndex->hitroll              = (sh_int) UMAX(pMobIndex->level/2,pMobIndex->hitroll);
 
        /* read hit dice -- full ints, bounded: fread_sh_int clamped the
           bonus at 32,767, and a guardian's 35,912 came out as that. */
        pMobIndex->hit[DICE_NUMBER]     = fread_hit_die( fp, 0, 10000 );
        /* 'd'          */                fread_letter( fp );
        pMobIndex->hit[DICE_TYPE]       = fread_hit_die( fp, 0, 10000 );
        /* '+'          */                fread_letter( fp );
        pMobIndex->hit[DICE_BONUS]      = fread_hit_die( fp, -100000, 1000000 );
 
        /* read mana dice */
        pMobIndex->mana[DICE_NUMBER]    = fread_sh_int( fp );
                                          fread_letter( fp );
        pMobIndex->mana[DICE_TYPE]      = fread_sh_int( fp );
                                          fread_letter( fp );
        pMobIndex->mana[DICE_BONUS]     = fread_sh_int( fp );
 
        /* read damage dice */
        pMobIndex->damage[DICE_NUMBER]  = fread_sh_int( fp );
                                          fread_letter( fp );
        pMobIndex->damage[DICE_TYPE]    = fread_sh_int( fp );
                                          fread_letter( fp );
        pMobIndex->damage[DICE_BONUS]   = fread_sh_int( fp );
        pMobIndex->damage[DICE_BONUS]   = clamp_sh_int_from_long( UMAX(3*pMobIndex->level/4,pMobIndex->damage[DICE_BONUS]) );

        pMobIndex->dam_type             = fread_sh_int( fp );
 
        /* read armor class */
        pMobIndex->ac[AC_PIERCE]        = fread_sh_int( fp );
        pMobIndex->ac[AC_PIERCE]        = clamp_sh_int_from_long( UMIN(100 - 6 * pMobIndex->level, pMobIndex->ac[AC_PIERCE]) );
        pMobIndex->ac[AC_BASH]          = fread_sh_int( fp );
        pMobIndex->ac[AC_BASH]          = clamp_sh_int_from_long( UMIN(100 - 6 * pMobIndex->level, pMobIndex->ac[AC_BASH]) );
        pMobIndex->ac[AC_SLASH]         = fread_sh_int( fp );
        pMobIndex->ac[AC_SLASH]         = clamp_sh_int_from_long( UMIN(100 - 6 * pMobIndex->level, pMobIndex->ac[AC_SLASH]) );
        pMobIndex->ac[AC_EXOTIC]        = fread_sh_int( fp );
        pMobIndex->ac[AC_EXOTIC]        = clamp_sh_int_from_long( UMIN(100 - 6 * pMobIndex->level, pMobIndex->ac[AC_EXOTIC]) );
 
        /* read flags and add in data from the race table */
        pMobIndex->off_flags            = fread_flag( fp )
                                        | race_table[pMobIndex->race].off;
        if(IS_SET(pMobIndex->off_flags,OFF_FLAGS2) )
           pMobIndex->off_flags2        = fread_flag( fp );
 
        pMobIndex->imm_flags            = fread_flag( fp )
                                        | race_table[pMobIndex->race].imm;
        if(IS_SET(pMobIndex->imm_flags,IMM_FLAGS2) )
           pMobIndex->imm_flags2        = fread_flag( fp );
 
        pMobIndex->res_flags            = fread_flag( fp )
                                        | race_table[pMobIndex->race].res;
        if(IS_SET(pMobIndex->res_flags,RES_FLAGS2) )
           pMobIndex->res_flags2        = fread_flag( fp );
 
        pMobIndex->vuln_flags           = fread_flag( fp )
                                        | race_table[pMobIndex->race].vuln;
        if(IS_SET(pMobIndex->vuln_flags,VULN_FLAGS2) )
           pMobIndex->vuln_flags2       = fread_flag( fp );
 
        /* vital statistics */
        pMobIndex->start_pos            = fread_sh_int( fp );
        pMobIndex->default_pos          = fread_sh_int( fp );
        pMobIndex->sex                  = fread_sh_int( fp );

        total		                = fread_number( fp );
        mob_index_set_wealth( pMobIndex, total );
        pMobIndex->form                = fread_flag( fp )
                                        | race_table[pMobIndex->race].form;
        pMobIndex->parts                = fread_flag( fp )
                                        | race_table[pMobIndex->race].parts;
        temp                            = fread_letter( fp );
        switch (temp)
        {
            case ('T') :                pMobIndex->size = SIZE_TINY;    break;
            case ('S') :                pMobIndex->size = SIZE_SMALL;   break;
            case ('M') :                pMobIndex->size = SIZE_MEDIUM;  break;
            case ('L') :                pMobIndex->size = SIZE_LARGE;   break;
            case ('H') :                pMobIndex->size = SIZE_HUGE;    break;
            case ('G') :                pMobIndex->size = SIZE_GIANT;   break;
            default:                    pMobIndex->size = SIZE_MEDIUM; break;
        }
        pMobIndex->material             = (sh_int)(material_lookup(fread_word( fp )));
 
        pMobIndex->action = NULL;
 
        if ( (letter != 'S') && (letter != 'M') )
        {
            bug( "Load_mobiles: vnum %d non-S and non-M.", vnum );
            exit( 1 );
        }
 
        if (letter == 'M')
        {
            read_m_mob_extras(fp, pMobIndex);
        }
 
        mob_index_link( pMobIndex );
        top_mob_index++;
        top_vnum_mob = UMAX( top_vnum_mob, vnum );
        kill_table[URANGE(0, pMobIndex->level, MAX_LEVEL-1)].number++;
    }
 
    return;
}
 
/*
 * Snarf an obj section. new style
 */
void load_objects( FILE *fp )
{
    OBJ_INDEX_DATA *pObjIndex;
    bool tempFlag;
 
    for ( ; ; )
    {
        int vnum;
        char letter;
        int iHash;
 
        letter                          = fread_letter( fp );
        if ( letter != '#' )
        {
            bug( "Load_objects: # not found.", 0 );
            exit( 1 );
        }
 
        vnum                            = fread_record_vnum( fp, "Load_objects" );
        if ( vnum == 0 )
            break;
 
        tempFlag = fBootDb;  /* Don't care about the flag here */
        fBootDb = false;
        if ( get_obj_index( vnum ) != NULL )
        {
            bug( "Load_objects: vnum %d duplicated.", vnum );
            exit( 1 );
        }
        fBootDb = tempFlag;
 
        pObjIndex                       = alloc_perm( sizeof(*pObjIndex) );
        pObjIndex->vnum                 = vnum;
        pObjIndex->new_format           = true;
        pObjIndex->reset_num            = 0;
        newobjs++;
        pObjIndex->name                 = fread_string( fp );
        pObjIndex->short_descr          = fread_string( fp );
        pObjIndex->description          = fread_string( fp );
        pObjIndex->material             = (sh_int)(material_lookup(fread_string( fp )));
 
        pObjIndex->item_type            = (sh_int)(fread_number( fp ));
        pObjIndex->extra_flags          = (int)(fread_flag( fp ));
        if(IS_SET(pObjIndex->extra_flags,ITEM_FLAGS2) )
           pObjIndex->extra_flags2      = (int)(fread_flag( fp ));
        pObjIndex->wear_flags           = (sh_int)(fread_flag( fp ));
        pObjIndex->value[0]             = (int)(fread_flag( fp ));
        pObjIndex->value[1]             = (int)(fread_flag( fp ));
        pObjIndex->value[2]             = (int)(fread_flag( fp ));
        pObjIndex->value[3]             = (int)(fread_flag( fp ));
        pObjIndex->value[4]             = (int)(fread_flag( fp ));
        pObjIndex->level                = (sh_int)(fread_number( fp ));
        pObjIndex->weight               = (sh_int)(fread_number( fp ));
        pObjIndex->cost                 = fread_long( fp );
 
        /* condition */
        letter                          = fread_letter( fp );
        switch (letter)
        {
            case ('P') :                pObjIndex->condition = 100; break;
            case ('G') :                pObjIndex->condition =  90; break;
            case ('A') :                pObjIndex->condition =  75; break;
            case ('W') :                pObjIndex->condition =  50; break;
            case ('D') :                pObjIndex->condition =  25; break;
            case ('B') :                pObjIndex->condition =  10; break;
            case ('R') :                pObjIndex->condition =   0; break;
            default:                    pObjIndex->condition = 100; break;
        }
 
        for ( ; ; )
        {
            char letter_inner;

            letter_inner = fread_letter( fp );

 
            if ( letter_inner == 'A' )
            {
                AFFECT_DATA *paf;
 
                paf                     = alloc_perm( sizeof(*paf) );
                paf->type               = -1;
                paf->level              = pObjIndex->level;
                paf->duration           = -1;
                paf->location           = (sh_int)(fread_number( fp ));
                paf->modifier           = (fread_number( fp ));
                paf->bitvector          = 0;
                paf->bitvector2         = 0;
                paf->next               = pObjIndex->affected;
                pObjIndex->affected     = paf;
                top_affect++;
            }

            /*
             * ROM 2.4's affect-bit record:
             *
             *     F
             *     A <location> <modifier> <affected_by bits>
             *
             * An object affect that sets a bit while the object is worn --
             * the Master Sword's haste, the Red Ring's sanctuary.
             * equip_char and unequip_char already apply and lift the
             * bitvector of every prototype affect, and unequip_char puts
             * back any bit a spell, the race or another worn item still
             * grants, so nothing else needs to know where it came from.
             * Only 'A' (affected_by) is understood; anything else is
             * read past and reported.
             */
            else if ( letter_inner == 'F' )
            {
                AFFECT_DATA *paf;
                char where;
                long bits;

                where                   = fread_letter( fp );
                paf                     = alloc_perm( sizeof(*paf) );
                paf->type               = -1;
                paf->level              = pObjIndex->level;
                paf->duration           = -1;
                paf->location           = (sh_int)(fread_number( fp ));
                paf->modifier           = (fread_number( fp ));
                bits                    = fread_flag( fp );
                paf->bitvector          = 0;
                paf->bitvector2         = 0;
                if ( where == 'A' )
                    paf->bitvector      = (int)bits;
                else
                    bug( "Load_objects: vnum %d has an F record that is not 'A'.",
                         vnum );
                paf->next               = pObjIndex->affected;
                pObjIndex->affected     = paf;
                top_affect++;
            }

            else if ( letter_inner == 'E' )
            {
                EXTRA_DESCR_DATA *ed;
 
                ed                      = alloc_perm( sizeof(*ed) );
                ed->keyword             = fread_string( fp );
                ed->description         = fread_string( fp );
                ed->next                = pObjIndex->extra_descr;
                pObjIndex->extra_descr  = ed;
                top_ed++;
            }
	    
            else if ( letter_inner == 'T' )
            {
                OBJ_ACTION_DATA *new_action;

		new_action 		= alloc_perm( sizeof(*new_action) );
		new_action->not_vict_action	= fread_string(fp);
		new_action->vict_action		= fread_string(fp);
		new_action->next		= pObjIndex->action;
		pObjIndex->action		= new_action;
		top_new_action++;
	    }
 
            else
            {
                ungetc( letter_inner, fp );
                break;
            }
        }
 
        /*
         * Translate spell "slot numbers" to internal "skill numbers."
         */
        switch ( pObjIndex->item_type )
        {
        case ITEM_PILL:
        case ITEM_POTION:
        case ITEM_SCROLL:
            pObjIndex->value[1] = slot_lookup( pObjIndex->value[1] );
            pObjIndex->value[2] = slot_lookup( pObjIndex->value[2] );
            pObjIndex->value[3] = slot_lookup( pObjIndex->value[3] );
            break;
 
        case ITEM_STAFF:
        case ITEM_WAND:
            pObjIndex->value[3] = slot_lookup( pObjIndex->value[3] );
            break;
        }

 
        iHash                   = vnum % MAX_KEY_HASH;
        pObjIndex->next         = obj_index_hash[iHash];
        obj_index_hash[iHash]   = pObjIndex;
        top_obj_index++;
        top_vnum_obj = UMAX( top_vnum_obj, vnum );
    }
 
    return;
}
 
/*
 * Snarf a reset section.
 */
void load_resets( FILE *fp )
{
    RESET_DATA *pReset;
 
    if ( area_last == NULL )
    {
        bug( "Load_resets: no #AREA seen yet.", 0 );
        exit( 1 );
    }
 
    for ( ; ; )
    {
        ROOM_INDEX_DATA *pRoomIndex;
        EXIT_DATA *pexit;
        char letter;
        OBJ_INDEX_DATA *temp_index;
 
        if ( ( letter = fread_letter( fp ) ) == 'S' )
            break;
 
        if ( letter == '*' )
        {
            fread_to_eol( fp );
            continue;
        }
 
        pReset          = alloc_perm( sizeof(*pReset) );
        pReset->command = letter;
        /* if_flag */     fread_number( fp );
        pReset->arg1    = fread_number( fp );
        pReset->arg2    = fread_number( fp );
        pReset->arg3    = (letter == 'G' || letter == 'R')
                            ? 0 : fread_number( fp );
                          fread_to_eol( fp );
 
        /*
         * Validate parameters.
         * We're calling the index functions for the side effect.
         */
        switch ( letter )
        {
        default:
            bug( "Load_resets: bad command '%c'.", letter );
            exit( 1 );
            break;
 
        case 'M':
            get_mob_index  ( pReset->arg1 );
            get_room_index ( pReset->arg3 );
            break;
 
        case 'O':
            temp_index = get_obj_index  ( pReset->arg1 );
            if ( temp_index != NULL )
                temp_index->reset_num++;
            get_room_index ( pReset->arg3 );
            break;
 
        case 'P':
            temp_index = get_obj_index  ( pReset->arg1 );
            if ( temp_index != NULL )
                temp_index->reset_num++;
            get_obj_index  ( pReset->arg3 );
            break;
 
        case 'G':
        case 'E':
            temp_index = get_obj_index  ( pReset->arg1 );
            if ( temp_index != NULL )
                temp_index->reset_num++;
            break;
 
        case 'D':
            pRoomIndex = get_room_index( pReset->arg1 );

            /* get_room_index answers NULL for a negative vnum without
               stopping the boot, and the exit below was read through it
               (fuzzing, 2026-11-12). */
            if ( pRoomIndex == NULL
            ||   pReset->arg2 < 0
            ||   pReset->arg2 > 9
            || ( pexit = pRoomIndex->exit[pReset->arg2] ) == NULL
            || !IS_SET( pexit->exit_info, EX_ISDOOR ) )
            {
                bug( "Load_resets: 'D': exit %d not door.", pReset->arg2 );
                exit( 1 );
            }
 
            if ( pReset->arg3 < 0 || pReset->arg3 > 5 )
            {
                bug( "Load_resets: 'D': bad 'locks': %d.", pReset->arg3 );
                exit( 1 );
            }
 
          /* Kluge to make secret doors reset to secret. May not be needed */
            if (pRoomIndex->exit[pReset->arg2]->lock == 4 )
                pReset->arg3 = 4;
          /* Make sure trapped doors reset trapped. May not be needed */
            if (pRoomIndex->exit[pReset->arg2]->lock == 5 )
                pReset->arg3 = 5;
 
            break;
 
        case 'R':
            pRoomIndex          = get_room_index( pReset->arg1 );
 
            if ( pReset->arg2 < 0 || pReset->arg2 > 6 )
            {
                bug( "Load_resets: 'R': bad exit %d.", pReset->arg2 );
                exit( 1 );
            }
 
            break;
        case 'H':
            get_obj_index  ( pReset->arg1 );
            if(pReset->arg2 != 0)
              get_obj_index  ( pReset->arg2 );
            get_mob_index  ( pReset->arg3 );
        break;
 
        }
 
        if ( area_last->reset_first == NULL )
            area_last->reset_first      = pReset;
        if ( area_last->reset_last  != NULL )
            area_last->reset_last->next = pReset;
 
        area_last->reset_last   = pReset;
        pReset->next            = NULL;
        top_reset++;
    }
 
    return;
}
 
 
 
/*
 * Snarf a room section.
 */
void load_rooms( FILE *fp )
{
    ROOM_INDEX_DATA    *pRoomIndex;
    TELEPORT_ROOM_DATA *pTeleportRoom = NULL;
    ROOM_AFF_DATA      *pRoomAff = NULL;
    int vnum;
    char letter;
    int door;
    bool tempFlag;
 
    if ( area_last == NULL )
    {
        bug( "Load_resets: no #AREA seen yet.", 0 );
        exit( 1 );
    }
 
    for ( ; ; )
    {
        pTeleportRoom = NULL;
        pRoomAff = NULL;
 
        letter                          = fread_letter( fp );
        if ( letter != '#' )
        {
            bug( "Load_rooms: # not found.", 0 );
            exit( 1 );
        }
 
        vnum                            = fread_record_vnum( fp, "Load_rooms" );
        if ( vnum == 0 )
            break;
 
        tempFlag = fBootDb;  /* Don't care about the flag here */
        fBootDb = false;
        if ( ( pRoomIndex = get_room_index( vnum ) ) != NULL )
        {
            if (tempFlag) /* Boot Time? */
            {
                bug( "Load_rooms: vnum %d duplicated.", vnum );
                exit( 1 );
            }
            else
            {
                /* Try to free some stuff, normally it is alloced in perm */
                /* memory, but they might have done goto's                */
                free_string( pRoomIndex->name );
                free_string( pRoomIndex->description );
 
                /* Need to check and see if this was a tport room or not */
                if (IS_SET(pRoomIndex->room_flags, ROOM_RIVER) ||
                    IS_SET(pRoomIndex->room_flags, ROOM_TELEPORT) )
                {
                    TELEPORT_ROOM_DATA *pRoomPrev = NULL, *pRoomNext = NULL;
                    for (pTeleportRoom = teleport_room_list;
                         pTeleportRoom != NULL;
                         pTeleportRoom = pRoomNext)
                    {
                        pRoomNext = pTeleportRoom->next;
                        if (pTeleportRoom->room == pRoomIndex)
                            break;
                        pRoomPrev = pTeleportRoom;
                    }
                    if (pTeleportRoom != NULL)
                    {
                        if ( pRoomPrev == NULL )
                            teleport_room_list = pRoomNext;
                        else
                        {
                            pRoomPrev->next = pRoomNext;
                            /* can't free since it is perm mem */
                            /* besides, we may reuse it        */
                        }
                    }
                }
 
                /* Also need to check for any room affects */
                if(IS_SET(pRoomIndex->room_flags, ROOM_AFFECTED_BY) )
                {
                    ROOM_AFF_DATA      *pAffPrev = NULL, *pAffNext = NULL;
                    for (pRoomAff =  room_aff_list;
                         pRoomAff != NULL;
                         pRoomAff =  pAffNext)
                    {
                        pAffNext = pRoomAff->next;
                        if (pRoomAff->room == pRoomIndex)
                            break;
                        pAffPrev = pRoomAff;
                    }
                    if (pRoomAff != NULL)
                    {
                        if ( pAffPrev == NULL )
                            room_aff_list = pAffNext;
                        else
                        {
                            pAffPrev->next = pAffNext;
                            /* can't free since it is perm mem */
                            /* besides, we may reuse it        */
                        }
                    }    
                }
            }       
        }
        else
        {
            pRoomIndex                  = alloc_perm( sizeof(*pRoomIndex) );
        }
        fBootDb = tempFlag;
 
        if (fBootDb)
        {
            pRoomIndex->people              = NULL;
            pRoomIndex->contents            = NULL;
            pRoomIndex->extra_descr         = NULL;
        }
        pRoomIndex->area                = area_last;
        pRoomIndex->vnum                = vnum;
        pRoomIndex->name                = fread_string( fp );
        pRoomIndex->description         = fread_string( fp );
        pRoomIndex->number              = fread_number( fp );
        pRoomIndex->room_flags          = (int)(fread_flag( fp ));
        if(IS_SET(pRoomIndex->room_flags,ROOM_FLAGS2) )
          pRoomIndex->room_flags2       = (int)(fread_flag( fp ));
        /* horrible hack */
        pRoomIndex->sector_type         = (sh_int)(fread_number( fp ));
        pRoomIndex->light               = 0;
 
        /* If it is a teleporting room, we need to load the info for it */
        if (IS_SET(pRoomIndex->room_flags, ROOM_RIVER) ||
            IS_SET(pRoomIndex->room_flags, ROOM_TELEPORT) )
        {
            if (pTeleportRoom == NULL)
                pTeleportRoom           = alloc_perm( sizeof(*pTeleportRoom) );
            pTeleportRoom->room         = pRoomIndex;
            pTeleportRoom->to_room      = fread_number( fp );
            pTeleportRoom->speed        = (sh_int)(fread_number( fp ));
            pTeleportRoom->timer        = pTeleportRoom->speed;
            pTeleportRoom->visible      = fread_number( fp );
 
            pTeleportRoom->next         = teleport_room_list;
            teleport_room_list          = pTeleportRoom;
        }
 
        if(IS_SET(pRoomIndex->room_flags, ROOM_AFFECTED_BY) )
        {
            if (pRoomAff == NULL)
                pRoomAff         = alloc_perm(sizeof(*pRoomAff) );
            pRoomAff->room       = pRoomIndex;
            pRoomAff->timer      = -1;
            {
                /* The type names an entry of room_aff_type; one outside it
                   read before or past the table (fuzzing, 2026-11-12). */
                int type = fread_number( fp );

                if ( type < 0
                  || type >= ROOM_AFF_TYPES )
                {
                    bug( "Load_rooms: vnum %d has a bad room affect type.", vnum );
                    exit( 1 );
                }
                pRoomAff->type   = (sh_int) type;
            }
            pRoomAff->level      = (sh_int)(fread_number( fp ));
            pRoomAff->name       = room_aff_type[pRoomAff->type];
            pRoomAff->bitvector  = (int)(fread_flag( fp ));
            pRoomAff->bitvector2 = (int)(fread_flag( fp ));
            pRoomAff->modifier   = (sh_int)(fread_number( fp ));
            pRoomAff->location   = (sh_int)(fread_number( fp ));
            pRoomAff->duration   = (sh_int)(fread_number( fp ));
            pRoomAff->aff_exit   = 10;
            pRoomAff->dam_dice   = (sh_int)(fread_number( fp ));
            pRoomAff->dam_number = (sh_int)(fread_number( fp ));
            pRoomIndex->affected = pRoomAff;
 
            pRoomAff->next       = room_aff_list;
            room_aff_list        = pRoomAff;
        }
        else
          pRoomIndex->affected = NULL;
 
        for ( door = 0; door <= 9; door++ )
        {
            if (fBootDb && pRoomIndex->exit[door] != NULL)
            {   /* Try to free mem */
                free_string(pRoomIndex->exit[door]->description);
                free_string(pRoomIndex->exit[door]->keyword);
                free_mem(pRoomIndex->exit[door], sizeof(EXIT_DATA));
            }
            pRoomIndex->exit[door] = NULL;
        }
 
        for ( ; ; )
        {
            letter = fread_letter( fp );
 
            if ( letter == 'S' )
                break;
 
            if ( letter == 'D' )
            {
                EXIT_DATA *pexit;
 
                door = fread_number( fp );
                if ( door < 0 || door > 9 )
                {
                    bug( "Fread_rooms: vnum %d has bad door number.", vnum );
                    exit( 1 );
                }
 
                pexit                   = alloc_perm( sizeof(*pexit) );
                pexit->description      = fread_string( fp );
                pexit->keyword          = fread_string( fp );
                pexit->exit_info        = 0;
                pexit->trap             = 0;
                pexit->lock             = (sh_int)(fread_number( fp ));
                pexit->key              = fread_number( fp );
                pexit->u1.vnum          = fread_number( fp );
                if ( !str_prefix("secret", pexit->keyword) )
                    pexit->lock = 4; /* Make it a secret exit */
 
 
                switch ( pexit->lock )
                {
                case 1: pexit->exit_info = EX_ISDOOR;                break;
                case 2: pexit->exit_info = EX_ISDOOR | EX_PICKPROOF; break;
                case 3: pexit->exit_info = EX_ISDOOR;                break;
                case 4: pexit->exit_info = EX_ISDOOR;                break;
                case 5: pexit->exit_info = EX_ISDOOR | EX_PICKPROOF; break;
                }
 
                pRoomIndex->exit[door]  = pexit;
                top_exit++;
 
            }
            else if ( letter == 'E' )
            {
                EXTRA_DESCR_DATA *ed;
 
                ed                      = alloc_perm( sizeof(*ed) );
                ed->keyword             = fread_string( fp );
                ed->description         = fread_string( fp );
                ed->next                = pRoomIndex->extra_descr;
                pRoomIndex->extra_descr = ed;
                top_ed++;
            }
            else
            {
                bug( "Load_rooms: vnum %d has flag not 'DES'.", vnum );
                exit( 1 );
            }
        }
 
        room_index_link( pRoomIndex );
        top_room++;
        top_vnum_room = UMAX( top_vnum_room, vnum );
    }
 
    return;
}
 
 
 
/*
 * Snarf a shop section.
 */
void load_shops( FILE *fp )
{
    SHOP_DATA *pShop;
 
    for ( ; ; )
    {
        MOB_INDEX_DATA *pMobIndex;
        int iTrade;
 
        pShop                   = alloc_perm( sizeof(*pShop) );
        pShop->keeper           = fread_number( fp );
        if ( pShop->keeper == 0 )
            break;
        for ( iTrade = 0; iTrade < MAX_TRADE; iTrade++ )
            pShop->buy_type[iTrade]     = (sh_int)(fread_number( fp ));
        pShop->profit_buy       = (sh_int)(fread_number( fp ));
        pShop->profit_sell      = (sh_int)(fread_number( fp ));
        pShop->open_hour        = (sh_int)(fread_number( fp ));
        pShop->close_hour       = (sh_int)(fread_number( fp ));
                                  fread_to_eol( fp );
        pMobIndex               = get_mob_index( pShop->keeper );
        if ( pMobIndex == NULL )
        {
            bug( "Load_shops: bad keeper vnum %d.", pShop->keeper );
            break;
        }
        pMobIndex->pShop        = pShop;
 
        if ( shop_first == NULL )
            shop_first = pShop;
        if ( shop_last  != NULL )
            shop_last->next = pShop;
 
        shop_last       = pShop;
        pShop->next     = NULL;
        top_shop++;
    }
 
    return;
}
 
 
/*
 * Snarf spec proc declarations.
 */
void load_specials( FILE *fp )
{
    for ( ; ; )
    {
        MOB_INDEX_DATA *pMobIndex;
        char letter;
 
        switch ( letter = fread_letter( fp ) )
        {
        default:
            bug( "Load_specials: letter '%c' not *MS.", letter );
            exit( 1 );
 
        case 'S':
            return;
 
        case '*':
            break;
 
        case 'M':
            pMobIndex = get_mob_index ( fread_number ( fp ) );
            if ( pMobIndex == NULL )
            {
                bug( "Load_specials: 'M': mob vnum not found.", 0 );
                exit( 1 );
            }
            pMobIndex->spec_fun = spec_lookup   ( fread_word   ( fp ) );
            if ( pMobIndex->spec_fun == 0 )
            {
                bug( "Load_specials: 'M': vnum %d.", pMobIndex->vnum );
                exit( 1 );
            }
            break;
        }
 
        fread_to_eol( fp );
    }
}
 
 
/*
 * The note board (notes.txt), read a line at a time.
 *
 * It used to be read keyword by keyword with fread_string, which ends a
 * field at the first tilde, and the first keyword out of place stopped
 * the boot: a mortal's "note + a~b" was enough (review, 2026-11-29). The
 * writers now never put a tilde in a field (save_notes), and this reader
 * no longer trusts that the file is whole. Each note is
 *
 *     Sender  <name>~
 *     Date    <date>~
 *     Stamp   <seconds>
 *     Seq     <number>
 *     To      <names>~
 *     Subject <subject>~
 *     Text
 *     <lines>
 *     ~
 *
 * A field is the rest of its line up to its last tilde, and a tilde
 * inside it is read as '-'. The text runs to a line that is only "~", or
 * to a whole next header (notes_header_at) when that "~" was lost. A
 * line between notes that is not a Sender line is the tail of a text an
 * early "~" cut short, and is put back on the note before it. A note
 * missing a field keeps an empty one. Nothing is dropped, and the boot
 * goes on: when anything had to be mended, the file as it was is kept as
 * notes.txt.malformed-<seconds> and a clean board is written over it.
 *
 * Seq (2026-12-02) is the note's place in the order notes were posted,
 * which Stamp alone could not give: two replies posted in the same second
 * shared a stamp, and NOTE READ, which moves a cursor of stamps, skipped
 * the second (note_unread). A board written before it has no Seq lines;
 * its notes are numbered in board order as they load (notes_number), and
 * the next save writes them; the numbering is the same at every boot until
 * then, as the board is. notes_number never
 * moves a note behind a saved cursor (finding 12, 2026-12-02). A binary older than Seq reads the line as a
 * stray one, drops it and mends the board once; no note or text is lost.
 */
static char *notes_line_value( const char *line, size_t keyword, bool *mended )
{
    char value[MAX_STRING_LENGTH];
    const char *start = line + keyword;
    const char *last;
    size_t n, i;

    while ( *start == ' ' || *start == '\t' )
        start++;
    last = strrchr( start, '~' );
    if ( last == NULL )
    {
        *mended = true;                 /* no end mark: the line is the value */
        last = start + strlen( start );
    }
    n = (size_t) ( last - start );
    if ( n >= sizeof(value) )
        n = sizeof(value) - 1;
    memcpy( value, start, n );
    value[n] = '\0';
    for ( i = 0; i < n; i++ )
        if ( value[i] == '~' )
        {
            value[i] = '-';
            *mended = true;
        }
    while ( n > 0 && ( value[n - 1] == '\r' || value[n - 1] == '\n' ) )
        value[--n] = '\0';
    return str_dup( value );
}

/* Whether the line is this field: the word (any case), then a space, a
   tab, a tilde or the end -- so a text line "Tomorrow ..." is no To line.
   *length is where the value starts looking. */
static bool notes_keyword( const char *line, const char *word, size_t *length )
{
    size_t lead = strspn( line, " \t" );
    size_t n = strlen( word );
    char after;

    if ( strncasecmp( line + lead, word, n ) )
        return false;
    after = line[lead + n];
    if ( after != '\0' && after != ' ' && after != '\t' && after != '~' && after != '\r' )
        return false;
    *length = lead + n;
    return true;
}

/* Text grows as lines are added: buf is owned here, len is its length. */
static void notes_text_add( char **buf, size_t *len, size_t *cap, const char *line,
                            bool *mended )
{
    size_t n = strlen( line );
    size_t i;

    if ( *len + n + 2 > *cap )
    {
        size_t want = ( *len + n + 2 ) * 2;
        char *grown = realloc( *buf, want );

        if ( grown == NULL )
            return;
        *buf = grown;
        *cap = want;
    }
    if ( *len > 0 )
        (*buf)[(*len)++] = '\n';
    for ( i = 0; i < n; i++ )
    {
        char c = line[i];

        if ( c == '~' )
        {
            c = '-';
            *mended = true;
        }
        (*buf)[(*len)++] = c;
    }
    (*buf)[*len] = '\0';
}

static void notes_finish_text( NOTE_DATA *pnote, char *text )
{
    char *cut;

    if ( pnote == NULL )
        return;
    free_string( pnote->text );
    /* str_dup's strings live within MAX_STRING_LENGTH; a longer text (a
       board edited by hand) keeps its first part. */
    if ( text != NULL && strlen( text ) >= MAX_STRING_LENGTH - 1 )
    {
        text[MAX_STRING_LENGTH - 2] = '\0';
        if ( ( cut = strrchr( text, '\n' ) ) != NULL )
            *cut = '\0';
    }
    pnote->text = str_dup( text != NULL ? text : "" );
}

static NOTE_DATA *notes_new( void )
{
    NOTE_DATA *pnote = alloc_mem( sizeof(*pnote) );

    memset( pnote, 0, sizeof(*pnote) );
    pnote->sender  = str_dup( "" );
    pnote->date    = str_dup( "" );
    pnote->to_list = str_dup( "" );
    pnote->subject = str_dup( "" );
    pnote->text    = str_dup( "" );
    return pnote;
}

/* A field line as save_notes writes it: the keyword, and a value that
   ends in a tilde. No text line can look like that -- every writer turns
   a tilde in a text into '-' -- so a run of them is a note's header. */
static bool notes_field_line( const char *line, const char *word )
{
    size_t kw;
    const char *end;

    if ( !notes_keyword( line, word, &kw ) )
        return false;
    end = line + strlen( line );
    while ( end > line && ( end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t' ) )
        end--;
    return end > line + kw && end[-1] == '~';
}

/* Whether lines[i] begins a whole note header: Sender, Date, Stamp and
   Seq (old boards may lack either), To and Subject, each a field line, then a bare
   Text. A note whose "~" was lost ran on into the next one, which was
   read as the first one's text, and its subject and recipients were lost
   (review, 2026-11-30). A text line that merely starts "Sender" or "To"
   is no header: it is one line, without the tilde. */
static bool notes_header_at( char **lines, int count, int i )
{
    size_t kw;

    if ( i + 4 >= count || !notes_field_line( lines[i], "Sender" )
    ||   !notes_field_line( lines[i + 1], "Date" ) )
        return false;
    i += 2;
    if ( notes_keyword( lines[i], "Stamp", &kw ) )
        i++;
    if ( notes_keyword( lines[i], "Seq", &kw ) )
        i++;
    if ( i + 2 >= count || !notes_field_line( lines[i], "To" )
    ||   !notes_field_line( lines[i + 1], "Subject" ) )
        return false;
    return notes_keyword( lines[i + 2], "Text", &kw )
        && lines[i + 2][kw + strspn( lines[i + 2] + kw, " \t\r" )] == '\0';
}

/* The whole file, a line to an entry, in *lines (count in *count). Lines
   past the buffer are cut, and that is a mend. */
static bool notes_read_lines( FILE *fp, char ***lines, int *count, bool *mended )
{
    char line[MAX_STRING_LENGTH * 2];
    int cap = 0;

    *lines = NULL;
    *count = 0;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        size_t n = strcspn( line, "\n" );
        char *copy;

        if ( line[n] != '\n' && !feof( fp ) )
        {
            int c;

            *mended = true;             /* a line too long: the rest is dropped */
            while ( ( c = getc( fp ) ) != EOF && c != '\n' )
                ;
        }
        line[n] = '\0';
        if ( *count >= cap )
        {
            int want = cap > 0 ? cap * 2 : 256;
            char **grown = realloc( *lines, sizeof(char *) * (size_t) want );

            if ( grown == NULL )
                return false;
            *lines = grown;
            cap = want;
        }
        if ( ( copy = malloc( n + 1 ) ) == NULL )
            return false;
        memcpy( copy, line, n + 1 );
        (*lines)[(*count)++] = copy;
    }
    return true;
}

/* The board at path onto note_list. False when it could not be read at
   all (then nothing was added, and nothing should be written over it). */
static bool notes_parse( const char *path, int *notes_read, bool *was_mended )
{
    FILE *fp;
    char **lines = NULL;
    int count = 0, i;
    NOTE_DATA *pnote = NULL, *last = NULL;
    char *text = NULL;
    size_t text_len = 0, text_cap = 0;
    bool in_text = false, mended = false;
    int notes = 0;

    *notes_read = 0;
    *was_mended = false;
    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return false;
    if ( !notes_read_lines( fp, &lines, &count, &mended ) )
    {
        /* Out of memory reading it: the board is left on the disk as it
           is, never rewritten from a part of it. */
        fclose( fp );
        for ( i = 0; i < count; i++ )
            free( lines[i] );
        free( lines );
        bug( "Load_notes: out of memory reading the board; it is left as it was.", 0 );
        return false;
    }
    fclose( fp );

    for ( i = 0; i < count; i++ )
    {
        const char *line = lines[i];
        size_t kw;

        if ( in_text )
        {
            if ( !strcmp( line, "~" ) || !strcmp( line, "\r~" ) )
            {
                notes_finish_text( pnote, text );
                in_text = false;
                text_len = 0;
                if ( text != NULL )
                    text[0] = '\0';
                continue;
            }
            if ( !notes_header_at( lines, count, i ) )
            {
                notes_text_add( &text, &text_len, &text_cap, line, &mended );
                continue;
            }
            /* The next note begins and this text was never ended: it ends
               here, and the header below is read as the note it is. */
            notes_finish_text( pnote, text );
            in_text = false;
            text_len = 0;
            if ( text != NULL )
                text[0] = '\0';
            mended = true;
        }

        if ( notes_keyword( line, "Sender", &kw ) )
        {
            pnote = notes_new( );
            free_string( pnote->sender );
            pnote->sender = notes_line_value( line, kw, &mended );
            if ( note_list == NULL )
                note_list = pnote;
            else
                last->next = pnote;
            last = pnote;
            notes++;
            continue;
        }
        if ( pnote == NULL )
        {
            if ( line[strspn( line, " \t\r" )] != '\0' )
                mended = true;          /* before any note: nothing to keep it with */
            continue;
        }
        if ( notes_keyword( line, "Date", &kw ) )
        {
            free_string( pnote->date );
            pnote->date = notes_line_value( line, kw, &mended );
        }
        else if ( notes_keyword( line, "Stamp", &kw ) )
        {
            long stamp = 0;

            if ( !parse_long( line + kw + strspn( line + kw, " \t" ), 0, LONG_MAX, &stamp ) )
                mended = true;
            pnote->date_stamp = (time_t) stamp;
        }
        else if ( notes_keyword( line, "Seq", &kw ) )
        {
            long seq = 0;

            if ( !parse_long( line + kw + strspn( line + kw, " \t" ), 1, LONG_MAX - 1, &seq ) )
            {
                mended = true;          /* numbered with the unnumbered below */
                seq = 0;
            }
            pnote->seq = seq;
        }
        else if ( notes_keyword( line, "To", &kw ) )
        {
            free_string( pnote->to_list );
            pnote->to_list = notes_line_value( line, kw, &mended );
        }
        else if ( notes_keyword( line, "Subject", &kw ) )
        {
            free_string( pnote->subject );
            pnote->subject = notes_line_value( line, kw, &mended );
        }
        else if ( notes_keyword( line, "Text", &kw ) && line[kw + strspn( line + kw, " \t\r" )] == '\0' )
        {
            in_text = true;
            text_len = 0;
            if ( text != NULL )
                text[0] = '\0';
        }
        else if ( line[strspn( line, " \t\r" )] != '\0' )
        {
            /* Between notes, and no field: the tail of a text that an
               early "~" cut short. It goes back on the end of that text. */
            text_len = 0;
            if ( text != NULL )
                text[0] = '\0';
            if ( pnote->text != NULL && pnote->text[0] != '\0' )
                notes_text_add( &text, &text_len, &text_cap, pnote->text, &mended );
            notes_text_add( &text, &text_len, &text_cap, line, &mended );
            notes_finish_text( pnote, text );
            mended = true;
        }
    }
    if ( in_text )
    {
        notes_finish_text( pnote, text );   /* the file ended inside a text */
        mended = true;
    }
    for ( i = 0; i < count; i++ )
        free( lines[i] );
    free( lines );
    free( text );
    *notes_read = notes;
    *was_mended = mended;
    return true;
}

/*
 * Every note its place in the posting order, repaired without moving any
 * note behind a reader's saved cursor (review finding 12, 2026-12-02). A
 * cursor is (stamp, seq) (note_unread), so a repair may only ever move a
 * note later in that order, never earlier:
 *
 *  - A note's Seq, read from the board, is kept.
 *  - A note with no Seq (a board from before Seq, a bad Seq line) or the
 *    second of two with one Seq gets a new one above the highest, in board
 *    order. Its stamp keeps it where it was for every cursor at another
 *    second; at its own second it is after every cursor, so it is unread
 *    there -- the repeated Seq hid it from a cursor on the first.
 *  - A note posted after a later-stamped one -- after it on the board and
 *    in Seq, so posted after it, with the clock behind -- is moved up to
 *    that stamp: it was behind the cursor of everybody who had read the
 *    note before it, and never shown to them.
 *
 * Board order is posting order (NOTE SEND and the replies append), and
 * NOTE READ takes the first unread note in (stamp, seq) order, not board
 * order, so a new Seq ahead of a later note of the same second no longer
 * moves the cursor past it. Nothing is written here: the same board gives
 * the same repair at every boot, and the next save of the board (a post,
 * a removal) writes it. note_seq_top is where NOTE SEND and the replies
 * go on.
 */
static void notes_number( void )
{
    NOTE_DATA *pnote, *prev;
    long top = 0;
    int renumbered = 0, raised = 0;

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
        if ( pnote->seq > top )
            top = pnote->seq;
    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
        bool repeated = false;

        if ( pnote->seq > 0 )
            for ( prev = note_list; prev != pnote; prev = prev->next )
                if ( prev->seq == pnote->seq )
                {
                    repeated = true;
                    break;
                }
        if ( pnote->seq <= 0 || repeated )
        {
            if ( top < LONG_MAX - 1 )
                top++;
            pnote->seq = top;
            renumbered++;
        }
    }
    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
        time_t before = pnote->date_stamp;

        /* Every note before it on the board and before it in Seq was
           posted before it (stamps as already moved up). */
        for ( prev = note_list; prev != pnote; prev = prev->next )
            if ( prev->seq < pnote->seq && prev->date_stamp > before )
                before = prev->date_stamp;
        if ( before > pnote->date_stamp )
        {
            pnote->date_stamp = before;
            raised++;
        }
    }
    note_seq_top = top;
    if ( renumbered > 0 || raised > 0 )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Load_notes: %d note%s given a new Seq (none, or one "
                  "repeated) and %d posted with the clock behind moved up to the stamp "
                  "before them.", renumbered, renumbered == 1 ? "" : "s", raised );
        log_string( buf );
    }
}

/*
 * A copy of the board as it was, at aside, flushed to the disk with its
 * directory entry before anything is written over the board. The copy is
 * made beside the original, never by moving it: until a whole clean board
 * is in place, notes.txt stays the board (review, 2026-12-02 -- the old
 * repair renamed notes.txt away first, and a crash or a full disk before
 * the clean board was written left a boot with no board at all). aside is
 * filled with the name used; a name already taken is never overwritten.
 */
static bool notes_copy_aside( const char *from, char *aside, size_t aside_size )
{
    FILE *in;
    char block[8192];
    size_t got;
    bool ok = true;
    int fd = -1, attempt;

    if ( ( in = fopen( from, "rb" ) ) == NULL )
        return false;
    for ( attempt = 0; attempt < 10 && fd < 0; attempt++ )
    {
        if ( attempt == 0 )
            snprintf( aside, aside_size, "%s.malformed-%ld", from, (long) current_time );
        else
            snprintf( aside, aside_size, "%s.malformed-%ld.%d", from, (long) current_time,
                      attempt );
        fd = open( aside, O_WRONLY | O_CREAT | O_EXCL, 0644 );
        if ( fd < 0 && errno != EEXIST )
            break;
    }
    if ( fd < 0 )
    {
        int err = errno;

        fclose( in );
        errno = err;
        return false;
    }
    while ( ok && ( got = fread( block, 1, sizeof(block), in ) ) > 0 )
    {
        size_t done = 0;

        while ( done < got )
        {
            ssize_t put = write( fd, block + done, got - done );

            if ( put < 0 && errno == EINTR )
                continue;
            if ( put <= 0 )
            {
                ok = false;
                break;
            }
            done += (size_t) put;
        }
    }
    if ( ferror( in ) )
        ok = false;
    fclose( in );
    if ( ok && ( recovery_fault( "fsync" ) || fsync( fd ) != 0 ) )
        ok = false;
    if ( close( fd ) != 0 )
        ok = false;
    if ( ok && !durable_dir_sync( aside ) )
        ok = false;
    if ( !ok )
    {
        int err = errno;

        remove( aside );
        errno = err;
    }
    return ok;
}

/* The newest notes.txt.malformed-<seconds> in the area directory, in
   *found; false when there is none. */
static bool notes_newest_aside( char *found, size_t found_size )
{
    DIR *dir;
    struct dirent *entry;
    const char *prefix = NOTE_FILE ".malformed-";
    size_t plen = strlen( prefix );
    long best = -1;

    found[0] = '\0';
    if ( ( dir = opendir( "." ) ) == NULL )
        return false;
    while ( ( entry = readdir( dir ) ) != NULL )
    {
        char *end;
        long when;

        if ( strncmp( entry->d_name, prefix, plen ) || !isdigit( (unsigned char) entry->d_name[plen] ) )
            continue;
        errno = 0;
        when = strtol( entry->d_name + plen, &end, 10 );
        if ( errno != 0 || ( *end != '\0' && *end != '.' ) )
            continue;
        if ( when > best || ( when == best && strcmp( entry->d_name, found ) > 0 ) )
        {
            best = when;
            toc_strlcpy( found, entry->d_name, found_size );
        }
    }
    closedir( dir );
    return best >= 0 && found[0] != '\0';
}

void load_notes( void )
{
    int notes = 0;
    bool mended = false;
    char buf[MAX_STRING_LENGTH];
    char aside[MAX_INPUT_LENGTH];
    struct stat st;

    if ( stat( NOTE_FILE, &st ) != 0 && errno == ENOENT )
    {
        /* No board, but a board set aside as malformed: what an older
           binary left when it stopped between renaming notes.txt away and
           writing the clean one. NOTE LIST was empty although every note
           was in the copy. The newest copy is the board: it is read,
           mended, and a clean board written from it; the copy stays. */
        if ( !notes_newest_aside( aside, sizeof(aside) ) )
            return;
        if ( !notes_parse( aside, &notes, &mended ) )
            return;
        notes_number( );
        if ( save_notes( ) )
            snprintf( buf, sizeof(buf), "Load_notes: there was no %s, so the board was "
                      "read from %s (%d note%s), which is kept, and a clean board written.",
                      NOTE_FILE, aside, notes, notes == 1 ? "" : "s" );
        else
            snprintf( buf, sizeof(buf), "Load_notes: there was no %s, so the board was "
                      "read from %s (%d note%s), but a clean board could not be written; "
                      "the next boot reads it again.",
                      NOTE_FILE, aside, notes, notes == 1 ? "" : "s" );
        log_string( buf );
        return;
    }

    if ( !notes_parse( NOTE_FILE, &notes, &mended ) )
        return;
    notes_number( );

    if ( mended )
    {
        /* The file as it was is copied aside and flushed; then a clean
           board is written to a temp file, flushed, and renamed over
           notes.txt (save_notes). notes.txt is the board at every moment
           between: a crash leaves the original, which the next boot mends
           again. A clean board that cannot be written leaves notes.txt
           exactly as it was and takes its copy back (review, 2026-11-30,
           2026-12-02). */
        if ( !notes_copy_aside( NOTE_FILE, aside, sizeof(aside) ) )
            snprintf( buf, sizeof(buf), "Load_notes: %s was malformed; read %d note%s, "
                      "but could not keep a copy of it (%s), so it is left as it was.",
                      NOTE_FILE, notes, notes == 1 ? "" : "s", strerror( errno ) );
        else
        {
            /* The test of a stop between the copy and the clean board. */
            if ( recovery_fault( "notes-repair-crash" ) )
                _exit( 3 );
            if ( save_notes( ) )
                snprintf( buf, sizeof(buf), "Load_notes: %s was malformed; read %d note%s, "
                          "kept the file as it was in %s and wrote a clean board.",
                          NOTE_FILE, notes, notes == 1 ? "" : "s", aside );
            else
            {
                remove( aside );
                snprintf( buf, sizeof(buf), "Load_notes: %s was malformed; read %d note%s, "
                          "but the clean board could not be written, so the file is left as "
                          "it was and the next boot mends it again.",
                          NOTE_FILE, notes, notes == 1 ? "" : "s" );
            }
        }
        log_string( buf );
    }
}

void load_ban( void )
{
    BAN_DATA *pban;
    FILE     *fp;

    if( !( fp = fopen( BAN_FILE,"r" ) ) )
	return;

    for( ; ; ) {
	char letter;

	do {
	    letter = (char)(getc( fp ));
	    if( feof( fp ) ) {
		fclose( fp );
		return;
	    }
	}
	while( isspace( letter ) ) ;
	ungetc( letter, fp );

	pban = alloc_mem( sizeof( *pban ) );

	pban->name	= fread_string( fp );
	pban->next	= ban_list;
	ban_list	= pban;
    }
}

/*
 * Translate all room exits from virtual to real.
 * Has to be done after all rooms are read in.
 * Check for bad reverse exits.
 */
void fix_exits( void )
{
    EXIT_DATA *pexit;
    ROOM_INDEX_DATA *pRoomIndex;
    TELEPORT_ROOM_DATA *pRoom, *pRoomNext;
    int iHash;
    int door;
 
    for ( iHash = 0; iHash < MAX_KEY_HASH; iHash++ )
    {
        for ( pRoomIndex  = room_index_hash[iHash];
              pRoomIndex != NULL;
              pRoomIndex  = pRoomIndex->next )
        {
            bool fexit;
 
            fexit = false;
            for ( door = 0; door <= 9; door++ )
            {
                if ( ( pexit = pRoomIndex->exit[door] ) != NULL )
                {
                    if ( pexit->u1.vnum <= 0
                    || get_room_index(pexit->u1.vnum) == NULL)
                        pexit->u1.to_room = NULL;
                    else
                    {
                        fexit = true;
                        pexit->u1.to_room = get_room_index( pexit->u1.vnum );
                    }
                }
            }
            if (!fexit)
                SET_BIT(pRoomIndex->room_flags,ROOM_NO_MOB);
        }
    }
 
    fBootDb = false;
    for (pRoom = teleport_room_list; pRoom != NULL; pRoom = pRoomNext)
    {
        pRoomNext = pRoom->next;
 
        if (IS_SET(pRoom->room->room_flags, ROOM_TELEPORT))
        {
            if (get_room_index(pRoom->to_room) == NULL)
            {
                bug("Bad to_room for teleporting room vnum: %d",
                        pRoom->room->vnum);
                exit(1);
            }
        } else if (IS_SET(pRoom->room->room_flags, ROOM_RIVER))
        {
            if ( (pRoom->to_room < 0) || (pRoom->to_room > 9) ||
                 (pRoom->room->exit[pRoom->to_room] == NULL) )
            {
                bug("Bad direction for river to flow in vnum: %d",
                        pRoom->room->vnum);
                exit(1);
            }
        }
    }
 
    return;
}
 
 
 
/*
 * Work out, for every 'M' reset, how many copies of that mobile its area
 * actually asks for in that room.
 *
 * ROM's reset limit (arg2) is a cap on the mobile vnum across the whole world,
 * not within the room, and reset_area never clears survivors before
 * repopulating.  An area that resets while its mobiles are still alive
 * therefore adds another copy to the same room on every cycle, and keeps doing
 * so until the world-wide cap is reached: a room stocked with two wolves can
 * end up holding sixty.  Recording the per-room intent lets reset_area stop
 * once a room already holds what the builder wrote.
 *
 * Every matching reset is counted rather than consecutive runs, because 85 of
 * the duplicated (mobile, room) pairs in the shipped world are not adjacent
 * inside their area file.
 */
void fix_reset_room_limits( void )
{
    AREA_DATA *pArea;
    RESET_DATA *pReset;
    RESET_DATA *pOther;
    sh_int wanted;

    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
        for ( pReset = pArea->reset_first; pReset != NULL;
              pReset = pReset->next )
        {
            if ( pReset->command != 'M' || pReset->room_max > 0 )
                continue;

            wanted = 0;
            for ( pOther = pReset; pOther != NULL; pOther = pOther->next )
            {
                if ( pOther->command == 'M'
                &&   pOther->arg1 == pReset->arg1
                &&   pOther->arg3 == pReset->arg3 )
                    wanted++;
            }

            /* Give every twin the same tally so they all stop together. */
            for ( pOther = pReset; pOther != NULL; pOther = pOther->next )
            {
                if ( pOther->command == 'M'
                &&   pOther->arg1 == pReset->arg1
                &&   pOther->arg3 == pReset->arg3 )
                    pOther->room_max = wanted;
            }
        }
    }
}


/*
 * Repopulate areas periodically.
 */
void area_update( void )
{
    AREA_DATA *pArea;
 
    for ( pArea = area_first; pArea != NULL; pArea = pArea->next )
    {
 
        if ( ++pArea->age < 3 )
            continue;
 
        /*
         * Check age and reset.
         * Note: Mud School resets every 3 minutes (not 15).
         */
        if ( (!pArea->empty && (pArea->nplayer == 0 || pArea->age >= 15))
        ||    pArea->age >= 31)
        {
            ROOM_INDEX_DATA *pRoomIndex;
 
            reset_area( pArea );
            pArea->age = (sh_int)(number_range( 0, 3 ));
            pRoomIndex = get_room_index( ROOM_VNUM_SCHOOL );
            if ( pRoomIndex != NULL && pArea == pRoomIndex->area )
                pArea->age = 15 - 2;
            else if (pArea->nplayer == 0)
                pArea->empty = true;
        }
    }
 
    return;
}
 
 
 
/*
 * Reset one area.
 */
/* Whether a player stands in room. */
static bool room_holds_player( ROOM_INDEX_DATA *room )
{
    CHAR_DATA *rch;

    if ( room == NULL )
        return false;
    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( !IS_NPC(rch) )
            return true;
    return false;
}

void reset_area( AREA_DATA *pArea )
{
    RESET_DATA *pReset;
    CHAR_DATA *mob;
    bool last;
    int level;
 
    mob         = NULL;
    last        = true;
    level       = 0;
    for ( pReset = pArea->reset_first; pReset != NULL; pReset = pReset->next )
    {
        ROOM_INDEX_DATA *pRoomIndex;
        MOB_INDEX_DATA *pMobIndex;
        OBJ_INDEX_DATA *pObjIndex;
        OBJ_INDEX_DATA *pObjToIndex;
        EXIT_DATA *pexit;
        OBJ_DATA *obj;
        OBJ_DATA *obj_to;
 
        switch ( pReset->command )
        {
        default:
            bug( "Reset_area: bad command %c.", pReset->command );
            break;
 
        case 'M':
            if ( ( pMobIndex = get_mob_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'M': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            if ( ( pRoomIndex = get_room_index( pReset->arg3 ) ) == NULL )
            {
                bug( "Reset_area: 'R': bad vnum %d.", pReset->arg3 );
                continue;
            }
 
            if ( pMobIndex->count >= pReset->arg2 )
            {
                last = false;
                break;
            }

            /*
             * The world-wide cap above says nothing about this room, and
             * survivors are never cleared before a reset, so without this the
             * room gains another copy every cycle until that cap is hit.
             * Stop once the room already holds what the area asked for.
             */
            if ( pReset->room_max > 0 )
            {
                CHAR_DATA *rch;
                int in_room;

                in_room = 0;
                for ( rch = pRoomIndex->people; rch != NULL;
                      rch = rch->next_in_room )
                {
                    if ( IS_NPC( rch ) && rch->pIndexData == pMobIndex )
                        in_room++;
                }

                if ( in_room >= pReset->room_max )
                {
                    last = false;
                    break;
                }
            }

            mob = create_mobile( pMobIndex );
 
            /*
             * Check for pet shop.
             */
            {
                ROOM_INDEX_DATA *pRoomIndexPrev;
                pRoomIndexPrev = get_room_index( pRoomIndex->vnum - 1 );
                if ( pRoomIndexPrev != NULL
                &&   IS_SET(pRoomIndexPrev->room_flags, ROOM_PET_SHOP) )
                    SET_BIT(mob->act, ACT_PET);
            }
 
            if ( room_is_dark( pRoomIndex ) )
                SET_BIT(mob->affected_by, AFF_INFRARED);
 
            char_to_room( mob, pRoomIndex );
            /* A foe back in a Hyrule room owes its clearing reward again. */
            hyrule_room_populated( pRoomIndex, mob );
            level = URANGE( 0, mob->level - 2, LEVEL_HERO2 - 1 );
            last  = true;
            break;
 
        case 'O':
            if ( ( pObjIndex = get_obj_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'O': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            if ( ( pRoomIndex = get_room_index( pReset->arg3 ) ) == NULL )
            {
                bug( "Reset_area: 'R': bad vnum %d.", pReset->arg3 );
                continue;
            }
 
            if ( pArea->nplayer > 0
            ||   count_obj_list( pObjIndex, pRoomIndex->contents ) > 0 )
            {
                last = false;
                break;
            }
 
            obj       = create_object( pObjIndex, number_fuzzy(level) );
            obj->cost = 0;
            obj_to_room( obj, pRoomIndex );
            last = true;
            break;
 
        case 'P':
            if ( ( pObjIndex = get_obj_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'P': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            if ( ( pObjToIndex = get_obj_index( pReset->arg3 ) ) == NULL )
            {
                bug( "Reset_area: 'P': bad vnum %d.", pReset->arg3 );
                continue;
            }
 
            /*
             * A Hyrule treasure chest refills even with players about:
             * Hyrule is one area, so with anybody anywhere in it nothing
             * would come back, and each guardian's chest holds the one
             * Triforce piece every member of a group needs in turn. Its
             * guardian repops with a fresh key at the same reset.
             */
            if ( ( pArea->nplayer > 0 && !IS_HYRULE_CHEST(pObjToIndex->vnum) )
            || ( obj_to = get_obj_type( pObjToIndex ) ) == NULL
            || ( obj_to->in_room == NULL && !last) )
            {
                last = false;
                break;
            }

            /*
             * But not a chest somebody is standing at: a reset between their
             * UNLOCK and their OPEN locked it in their face (found walking
             * the chain, 2026-10-04). It refills once they have gone.
             */
            if ( IS_HYRULE_CHEST(pObjToIndex->vnum) && obj_to->in_room != NULL )
            {
                CHAR_DATA *watcher;
                bool watched = false;

                for ( watcher = obj_to->in_room->people; watcher != NULL;
                      watcher = watcher->next_in_room )
                    if ( !IS_NPC(watcher) )
                        watched = true;
                if ( watched )
                {
                    last = false;
                    break;
                }
            }

            /*
             * ROM 2.4's "fix object lock state": a container standing in a
             * room is closed and locked again as its builder wrote it, so
             * a looted chest is shut at the next reset rather than left
             * hanging open for ever. Never a container somebody carries.
             */
            if ( obj_to->item_type == ITEM_CONTAINER && obj_to->in_room != NULL )
                obj_to->value[1] = obj_to->pIndexData->value[1];

            if ( count_obj_list( pObjIndex, obj_to->contains ) > 0 )
            {
                last = false;
                break;
            }
 
 
            obj = create_object( pObjIndex, number_fuzzy(obj_to->level) );
            obj_to_obj( obj, obj_to );
            last = true;
            break;
 
        case 'G':
        case 'E':
            if ( ( pObjIndex = get_obj_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'E' or 'G': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            if ( !last )
                break;
 
            if ( mob == NULL )
            {
                bug( "Reset_area: 'E' or 'G': null mob for vnum %d.",
                    pReset->arg1 );
                last = false;
                break;
            }
 
            if ( mob->pIndexData->pShop != NULL )
            {
                int olevel;
 
                switch ( pObjIndex->item_type )
                {
                default:                olevel = 0;                      break;
                case ITEM_PILL:         olevel = number_range(  0, 10 ); break;
                case ITEM_POTION:       olevel = number_range(  0, 10 ); break;
                case ITEM_SCROLL:       olevel = number_range(  5, 15 ); break;
                case ITEM_WAND:         olevel = number_range( 10, 20 ); break;
                case ITEM_STAFF:        olevel = number_range( 15, 25 ); break;
                case ITEM_ARMOR:        olevel = number_range(  5, 15 ); break;
                case ITEM_WEAPON:       olevel = number_range(  5, 15 ); break;
                case ITEM_TREASURE:     olevel = number_range( 10, 20 ); break;
                }
 
                obj = create_object( pObjIndex, olevel );
                SET_BIT( obj->extra_flags, ITEM_INVENTORY );
            }
 
            else
            {
                int limit;
                if (pReset->arg2 > 50) /* old format */
                    limit = 6;
                else if (pReset->arg2 == -1) /* no limit */
                    limit = 999;
                else
                    limit = pReset->arg2;
                if (pObjIndex->count < limit || number_range(0,4) == 0)
                  obj=create_object(pObjIndex,number_fuzzy(level) );
                else
                    break;
 
            }
            obj_to_char( obj, mob );
            if ( pReset->command == 'E' )
                equip_char( mob, obj, pReset->arg3 );
            last = true;
            break;
 
        case 'D':
            if ( ( pRoomIndex = get_room_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'D': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            if ( ( pexit = pRoomIndex->exit[pReset->arg2] ) == NULL )
                break;

            /* No longer a door -- a builder made it an open way (RLINK OPEN)
               since this reset was placed. Closing it now would block a
               doorway nobody can open. load_resets demands a door for
               every 'D' it reads, so only a building session gets here. */
            if ( !IS_SET( pexit->exit_info, EX_ISDOOR ) )
                break;

            /*
             * A Hyrule seal that somebody has opened -- a bombed wall, a
             * burned bush -- stays open while anybody is in Hyrule. The
             * object it was opened at only comes back with an 'O' reset,
             * which waits for the area to empty; resealing the way before
             * that would leave it shut with nothing to open it by.
             */
            if ( pReset->arg3 == 4 && pArea->nplayer > 0
            &&   IS_HYRULE_ROOM_VNUM(pRoomIndex->vnum) )
                break;

            /*
             * Nor is a treasure door locked again on somebody standing at
             * it, on either side, as a chest is not: claiming the chest's
             * prize spends the guardian's key (hyrule_chest_claim), and a
             * player in the treasure room when it relocked had no way out
             * of a no-recall dungeon (review, 2026-11-10).
             */
            if ( pReset->arg3 == 3 && IS_HYRULE_ROOM_VNUM(pRoomIndex->vnum)
            &&   ( room_holds_player( pRoomIndex )
                || room_holds_player( pexit->u1.to_room ) ) )
                break;

            switch ( pReset->arg3 )
            {
            case 0:
                REMOVE_BIT( pexit->exit_info, EX_CLOSED );
                REMOVE_BIT( pexit->exit_info, EX_LOCKED );
                break;
 
            case 1:
                SET_BIT(    pexit->exit_info, EX_CLOSED );
                REMOVE_BIT( pexit->exit_info, EX_LOCKED );
                break;
 
            case 2:
                SET_BIT(    pexit->exit_info, EX_CLOSED );
                SET_BIT(    pexit->exit_info, EX_LOCKED );
                break;
 
            case 3:
                SET_BIT(    pexit->exit_info, EX_CLOSED    );
                SET_BIT(    pexit->exit_info, EX_LOCKED    );
                SET_BIT(    pexit->exit_info, EX_WIZLOCKED );
                break;
 
            case 4:
                SET_BIT(    pexit->exit_info, EX_CLOSED );
                SET_BIT(    pexit->exit_info, EX_SECRET );
                if (pexit->key > 0)
                    SET_BIT(    pexit->exit_info, EX_LOCKED    );
                break;
            case 5:
                SET_BIT( pexit->exit_info,EX_CLOSED);
                SET_BIT( pexit->exit_info, EX_LOCKED);
               if(IS_SET(pexit->exit_info, EX_PICKPROOF) )
                 REMOVE_BIT(pexit->exit_info, EX_PICKPROOF);
                SET_BIT( pexit->exit_info,EX_TRAPPED);
                pexit->trap = (sh_int)(dice(1,10));
                break;
            }
               /* set some random traps */
            if( !IS_SET(pexit->exit_info, EX_TRAPPED)
             &&  IS_SET(pexit->exit_info, EX_CLOSED)
             &&  IS_SET(pexit->exit_info, EX_LOCKED)
             && !IS_SET(pexit->exit_info, EX_WIZLOCKED)
             && !IS_SET(pRoomIndex->room_flags, ROOM_NEWBIES_ONLY)
             /* Not Hyrule's: a trap takes PICKPROOF off a small-key door,
                and a teleport trap carried a player out of a no-recall
                dungeon (audit, 2026-11-10). Its doors are its puzzle. */
             && !IS_HYRULE_ROOM_VNUM(pRoomIndex->vnum)
             && number_percent () <= 1
             && number_range(1,200) <= 1)
            {
               char trap_buf[MAX_STRING_LENGTH];
               if(IS_SET(pexit->exit_info, EX_PICKPROOF) )
                 REMOVE_BIT(pexit->exit_info, EX_PICKPROOF);
               SET_BIT( pexit->exit_info, EX_TRAPPED);
               pexit->trap = (sh_int)(dice(1,10));
               /* Where it is and what it does (owner, 2026-11-12: it gave
                  a bare room number). */
               snprintf( trap_buf, sizeof(trap_buf),
                         "New %s trap on the %s door of %s [room %d], %s.",
                         trap_kind_name( pexit->trap ),
                         pReset->arg2 >= 0 && pReset->arg2 <= 9 ? dir_name[pReset->arg2] : "a",
                         pRoomIndex->name != NULL ? pRoomIndex->name : "a room",
                         pRoomIndex->vnum,
                         pRoomIndex->area != NULL
                             ? area_shown_name( pRoomIndex->area->name ) : "no area" );
               wizinfo(trap_buf,LEVEL_IMMORTAL);
             }
            last = true;
            break;
 
        case 'R':
            if ( ( pRoomIndex = get_room_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'R': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            {
                int d0;
                int d1;
 
                for ( d0 = 0; d0 < pReset->arg2 - 1; d0++ )
                {
                    d1                   = number_range( d0, pReset->arg2-1 );
                    pexit                = pRoomIndex->exit[d0];
                    pRoomIndex->exit[d0] = pRoomIndex->exit[d1];
                    pRoomIndex->exit[d1] = pexit;
                }
            }
            break;
        case 'H':
            if ( ( pObjToIndex = get_obj_index( pReset->arg1 ) ) == NULL )
            {
                bug( "Reset_area: 'H': bad vnum %d.", pReset->arg1 );
                continue;
            }
 
            if ( pArea->nplayer > 0
            || ( obj_to = get_obj_type( pObjToIndex ) ) == NULL
            || ( obj_to->in_room == NULL && !last)
            ||   obj_to->trapped != NULL )
            {
                last = false;
                break;
            }
 
            if ( ( pMobIndex = get_mob_index( pReset->arg3 ) ) == NULL )
            {
                bug( "Reset_area: 'H': bad vnum %d.", pReset->arg3 );
                continue;
            }
            mob = create_mobile( pMobIndex );
            char_to_obj( mob, obj_to );
            last = true;
 
            if( pReset->arg2 == 0)
              continue;
 
            if ( ( pObjIndex = get_obj_index( pReset->arg2 ) ) == NULL )
                continue;
 
            obj = create_object(pObjIndex,number_fuzzy(level) );
            obj_to_char( obj, mob );
            SET_BIT( obj->extra_flags, ITEM_INVENTORY );
            break;
        }
    }
 
    return;
}
 
 
 
/*
 * Create a new room
 */
void create_room( int vnum )
{
    int door;
    ROOM_INDEX_DATA *pRoomIndex;
    char *defaultRoomName = "An Empty Room";
    char *defaultRoomDesc = "A newly created room.\n\r";
 
    pRoomIndex                  = alloc_perm( sizeof(*pRoomIndex) );
    pRoomIndex->people          = NULL;
    pRoomIndex->contents        = NULL;
    pRoomIndex->extra_descr     = NULL;
    /* A room built inside a declared ANEW range belongs to that area; one
       made loose with GOTO falls to the builder workshop (new_area). */
    {
        AREA_DATA *owner = area_for_vnum( vnum );
        pRoomIndex->area            = owner != NULL ? owner : new_area;
    }
    pRoomIndex->vnum            = vnum;
    pRoomIndex->name            = alloc_mem( (int)(strlen(defaultRoomName) + 1) );
    pRoomIndex->description     = alloc_mem( (int)(strlen(defaultRoomDesc) + 1) );
    toc_strlcpy(pRoomIndex->name, defaultRoomName, strlen(defaultRoomName) + 1);
    toc_strlcpy(pRoomIndex->description, defaultRoomDesc, strlen(defaultRoomDesc) + 1);
    pRoomIndex->room_flags      = 0;
    pRoomIndex->room_flags2     = 0;
    pRoomIndex->sector_type     = 0;
    pRoomIndex->light           = 0;
    pRoomIndex->affected        = 0;
    for ( door = 0; door <= 9; door++ )
        pRoomIndex->exit[door] = NULL;
 
    room_index_link( pRoomIndex );
    top_room++;
    top_vnum_room = UMAX( top_vnum_room, vnum );
}
 
/*
 * ------------------------------------------------------------------------
 * Writing areas back out, so building done in game survives a reboot.
 * ------------------------------------------------------------------------
 */

/*
 * Can this room be written back without losing anything?
 *
 * Teleport destinations and room affects are not held in the room; they
 * hang off teleport_room_list and room_aff_list, and load_rooms reads them
 * as extra fields only when the matching flag is set. Rather than write a
 * room whose flags promise fields the writer does not emit -- which would
 * make the loader read the *next* room's data as this one's -- the save
 * stops and says which room is in the way.
 */
static bool room_is_saveable( ROOM_INDEX_DATA *room, char *why, size_t why_size )
{
    if ( IS_SET( room->room_flags, ROOM_RIVER )
      || IS_SET( room->room_flags, ROOM_TELEPORT ) )
    {
        snprintf( why, why_size,
            "room %d is a river or teleport room, and its destination is not "
            "stored in the room", room->vnum );
        return false;
    }

    if ( IS_SET( room->room_flags, ROOM_AFFECTED_BY ) )
    {
        snprintf( why, why_size,
            "room %d carries a room affect, which is not stored in the room",
            room->vnum );
        return false;
    }

    /* fread_flag reads no minus sign: a negative word written out would
       desync load_rooms, which then exits, and the game would not boot. */
    if ( room->room_flags < 0 || room->room_flags2 < 0 )
    {
        snprintf( why, why_size,
            "room %d has a flag word the file format cannot hold", room->vnum );
        return false;
    }

    return true;
}


/*
 * A string terminated the way fread_string expects.
 *
 * Text read from an area file ends in "\n\r"; text typed at `set room desc'
 * does not end in anything. Both have to come out as a line followed by the
 * tilde, so a missing newline is supplied and a present one is not doubled.
 */
static void write_area_text( FILE *fp, const char *text );

static void write_string_block( FILE *fp, const char *text )
{
    size_t len;

    if ( text == NULL || text[0] == '\0' )
    {
        fprintf( fp, "~\n" );
        return;
    }

    write_area_text( fp, text );

    /* The carriage returns were not written, so look past them. */
    len = strlen( text );
    while ( len > 0 && text[len - 1] == '\r' )
        len--;
    if ( len == 0 || text[len - 1] != '\n' )
        fputc( '\n', fp );

    fprintf( fp, "~\n" );
}


/* One room, in the shape load_rooms() reads. */
static void write_room( FILE *fp, ROOM_INDEX_DATA *room )
{
    EXTRA_DESCR_DATA *ed;
    int door;

    fprintf( fp, "#%d\n", room->vnum );
    write_area_text( fp, room->name );
    fputs( "~\n", fp );
    write_string_block( fp, room->description );
    /* The second flag word goes between the first and the sector, and
       only when the first says it is there -- exactly how load_rooms
       reads it. */
    if ( IS_SET( room->room_flags, ROOM_FLAGS2 ) )
        fprintf( fp, "%d %d %d %d\n",
                 (int) room->number, room->room_flags,
                 room->room_flags2, (int) room->sector_type );
    else
        fprintf( fp, "%d %d %d\n",
                 (int) room->number, room->room_flags,
                 (int) room->sector_type );

    for ( door = 0; door <= 9; door++ )
    {
        EXIT_DATA *pexit = room->exit[door];

        if ( pexit == NULL )
            continue;

        fprintf( fp, "D%d\n", door );
        write_string_block( fp, pexit->description );
        write_area_text( fp, pexit->keyword );
        fputs( "~\n", fp );
        fprintf( fp, "%d %d %d\n",
                 (int) pexit->lock, (int) pexit->key,
                 pexit->u1.to_room != NULL
                     ? (int) pexit->u1.to_room->vnum : -1 );
    }

    for ( ed = room->extra_descr; ed != NULL; ed = ed->next )
    {
        fprintf( fp, "E\n" );
        write_area_text( fp, ed->keyword );
        fputs( "~\n", fp );
        write_string_block( fp, ed->description );
    }

    fprintf( fp, "S\n" );
}


/* Every room belonging to one area. */
static void write_area_rooms( FILE *fp, AREA_DATA *pArea )
{
    int vnum;

    fprintf( fp, "#ROOMS\n" );

    /* In vnum order rather than hash order, so a saved file stays readable
       and does not reshuffle itself on every write. Up to the highest room
       vnum in use: this stopped at 30,000 (WORLD_SIZE), and dropped every
       room above it from the file. */
    for ( vnum = 0; vnum <= top_vnum_room; vnum++ )
    {
        ROOM_INDEX_DATA *room = get_room_index( vnum );

        if ( room != NULL && room->area == pArea )
            write_room( fp, room );
    }

    fprintf( fp, "#0\n\n" );
}


/* Is this line the "#0" that ends a #ROOMS section? */
static bool is_rooms_terminator( const char *line )
{
    if ( line[0] != '#' || line[1] != '0' )
        return false;

    for ( line += 2; *line != '\0'; line++ )
    {
        if ( !isspace( (unsigned char) *line ) )
            return false;
    }

    return true;
}


/*
 * Put a whole temp file in place of an area file, keeping what was there
 * beside it with a timestamp. If the last step fails the old file is put
 * back, so a failure never leaves the area without its file.
 */
static bool replace_area_file( const char *temp_path, const char *path,
                               bool existed, char *why, size_t why_size )
{
    char backup_path[MAX_INPUT_LENGTH + 32];
    bool backed_up = false;

    /* Keep what was there. Whoever breaks a room wants the old file back,
       and so does whoever notices a week later. */
    if ( existed )
    {
        snprintf( backup_path, sizeof(backup_path), "%s.%ld.bak",
                  path, (long) current_time );
        backed_up = rename( path, backup_path ) == 0;
    }

    if ( rename( temp_path, path ) != 0 )
    {
        if ( backed_up )
            rename( backup_path, path );
        remove( temp_path );
        snprintf( why, why_size, "could not replace %s", path );
        return false;
    }

    snprintf( why, why_size, "%s", path );
    return true;
}

/*
 * Save one area's rooms to its file. Returns false with a reason in `why',
 * and on success puts the path written there instead.
 */
bool save_area_rooms( AREA_DATA *pArea, char *why, size_t why_size )
{
    char path[MAX_INPUT_LENGTH];
    /* Room for the suffix below without the compiler fretting. */
    char temp_path[MAX_INPUT_LENGTH + 32];
    char line[MAX_STRING_LENGTH];
    FILE *in;
    FILE *out;
    bool existed;
    int vnum;

    if ( pArea == NULL || pArea->file_name == NULL
      || pArea->file_name[0] == '\0' )
    {
        snprintf( why, why_size, "that area has no file to save to" );
        return false;
    }

    /* Check every room before touching the disk, so a refusal leaves the
       file exactly as it was. */
    for ( vnum = 0; vnum <= top_vnum_room; vnum++ )
    {
        ROOM_INDEX_DATA *room = get_room_index( vnum );

        if ( room != NULL && room->area == pArea
          && !room_is_saveable( room, why, why_size ) )
            return false;
    }

    toc_strlcpy( path, pArea->file_name, sizeof(path) );
    snprintf( temp_path, sizeof(temp_path), "%s.tmp", path );

    if ( ( out = fopen( temp_path, "w" ) ) == NULL )
    {
        snprintf( why, why_size, "cannot write %s", temp_path );
        return false;
    }

    in      = fopen( path, "r" );
    existed = ( in != NULL );

    if ( !existed )
    {
        /* First save of an area with no file yet. */
        fprintf( out, "#AREA\n%s~\n\n",
                 pArea->name != NULL ? pArea->name : "{ 1 70} Builder" );
        write_area_rooms( out, pArea );
        fprintf( out, "#$\n" );
    }
    else
    {
        bool in_rooms = false;
        bool written  = false;

        while ( fgets( line, sizeof(line), in ) != NULL )
        {
            if ( !in_rooms && !strncmp( line, "#ROOMS", 6 ) )
            {
                /* Drop the stored section and put the live rooms here. */
                write_area_rooms( out, pArea );
                written  = true;
                in_rooms = true;
                continue;
            }

            if ( in_rooms )
            {
                /* Everything up to and including the section's "#0" is the
                   old room data, already replaced. */
                if ( is_rooms_terminator( line ) )
                    in_rooms = false;
                continue;
            }

            fputs( line, out );
        }

        /* A read that stopped early would cut the area short. */
        if ( ferror( in ) )
        {
            fclose( in );
            fclose( out );
            remove( temp_path );
            snprintf( why, why_size, "could not read all of %s", path );
            return false;
        }
        fclose( in );

        if ( !written )
        {
            bug( "Save_area_rooms: no #ROOMS section found, appending.", 0 );
            write_area_rooms( out, pArea );
            fprintf( out, "#$\n" );
        }
    }

    /* Only a whole file goes in. On a full disk fclose is the write that
       fails; RSAVE said "Wrote N rooms" over an empty area file that the
       next boot could not load (audit, 2026-10-22). */
    if ( !file_write_finished( out ) )
    {
        int err = errno;

        remove( temp_path );
        bug( "Save_area_rooms: the area could not be written; the old file is kept.", 0 );
        snprintf( why, why_size, "could not finish writing %s (%s)",
                  temp_path, strerror( err ) );
        return false;
    }

    return replace_area_file( temp_path, path, existed, why, why_size );
}


/*
 * ------------------------------------------------------------------------
 * Saving a whole area: the inverse of load_mobiles, load_objects,
 * load_rooms, load_resets, load_shops and load_specials, in the order the
 * loader needs them. Only an area with a declared vnum range (ANEW) is
 * written this way, because only such an area knows which mobiles and
 * objects are its own: they are the ones whose vnums fall in its range.
 *
 * The test of this code is a round trip. Save, reboot, save again, and the
 * two files are byte for byte the same (tests/test_building_mobs_objs.py).
 * ------------------------------------------------------------------------
 */

/* Text as fread_string reads it back: carriage returns dropped (the loader
   puts one after every newline itself) and a tilde, which would end the
   string early and desync the rest of the file, turned into a dash. */
static void write_area_text( FILE *fp, const char *text )
{
    for ( ; text != NULL && *text != '\0'; text++ )
    {
        if ( *text == '\r' )
            continue;
        fputc( *text == '~' ? '-' : *text, fp );
    }
}

/* A one-line string and its tilde. */
static void write_line_string( FILE *fp, const char *text )
{
    write_area_text( fp, text );
    fputs( "~\n", fp );
}

/* Does the area owning this vnum load no later than pArea? A reset that
   names something loaded after its own area stops the boot, because the
   loader looks every reset's targets up as it reads them. A vnum in no
   declared range belongs to a shipped area, which loads first. */
static bool loads_by( AREA_DATA *owner, AREA_DATA *pArea )
{
    AREA_DATA *scan;

    if ( owner == NULL )
        return true;

    for ( scan = area_first; scan != NULL; scan = scan->next )
    {
        if ( scan == owner )
            return true;
        if ( scan == pArea )
            return false;
    }

    return false;
}

static bool mob_ok_for( int vnum, AREA_DATA *pArea )
{
    return get_mob_index( vnum ) != NULL && loads_by( area_for_vnum( vnum ), pArea );
}

static bool obj_ok_for( int vnum, AREA_DATA *pArea )
{
    return get_obj_index( vnum ) != NULL && loads_by( area_for_vnum( vnum ), pArea );
}

static bool room_ok_for( int vnum, AREA_DATA *pArea )
{
    ROOM_INDEX_DATA *room = get_room_index( vnum );

    return room != NULL && loads_by( room->area, pArea );
}


/*
 * Would load_resets accept this reset when this area loads? It checks each
 * reset's targets as it reads them and exits the game on a bad one, so a
 * reset whose mobile was never saved, or whose door was taken out since,
 * would stop the next boot. Such a reset is left out of the file and
 * counted, rather than written.
 */
static bool reset_is_writable( RESET_DATA *r, AREA_DATA *pArea )
{
    ROOM_INDEX_DATA *room;
    EXIT_DATA *pexit;

    switch ( r->command )
    {
    case 'M':
        return mob_ok_for( r->arg1, pArea ) && room_ok_for( r->arg3, pArea );
    case 'O':
        return obj_ok_for( r->arg1, pArea ) && room_ok_for( r->arg3, pArea );
    case 'P':
        return obj_ok_for( r->arg1, pArea ) && obj_ok_for( r->arg3, pArea );
    case 'G':
    case 'E':
        return obj_ok_for( r->arg1, pArea );
    case 'D':
        if ( !room_ok_for( r->arg1, pArea ) || r->arg2 < 0 || r->arg2 > 9
          || r->arg3 < 0 || r->arg3 > 5 )
            return false;
        room  = get_room_index( r->arg1 );
        pexit = room->exit[r->arg2];
        return pexit != NULL && IS_SET( pexit->exit_info, EX_ISDOOR );
    case 'R':
        return room_ok_for( r->arg1, pArea ) && r->arg2 >= 0 && r->arg2 <= 6;
    case 'H':
        return obj_ok_for( r->arg1, pArea )
            && ( r->arg2 == 0 || obj_ok_for( r->arg2, pArea ) )
            && mob_ok_for( r->arg3, pArea );
    }

    return false;
}


/* fread_flag reads digits and letters but never a minus sign, so a flag
   word or object value that has gone negative cannot be written back. */
static bool mobile_is_saveable( MOB_INDEX_DATA *m, char *why, size_t why_size )
{
    if ( m->act < 0 || m->act2 < 0 || m->affected_by < 0 || m->affected_by2 < 0
      || m->off_flags < 0 || m->off_flags2 < 0 || m->imm_flags < 0
      || m->imm_flags2 < 0 || m->res_flags < 0 || m->res_flags2 < 0
      || m->vuln_flags < 0 || m->vuln_flags2 < 0 || m->form < 0 || m->parts < 0 )
    {
        snprintf( why, why_size,
                  "mobile %d has a flag word the file format cannot hold",
                  m->vnum );
        return false;
    }
    return true;
}

static int obj_file_value( OBJ_INDEX_DATA *o, int i );

static bool object_is_saveable( OBJ_INDEX_DATA *o, char *why, size_t why_size )
{
    int i;

    if ( o->extra_flags < 0 || o->extra_flags2 < 0 )
    {
        snprintf( why, why_size,
                  "object %d has a flag word the file format cannot hold",
                  o->vnum );
        return false;
    }

    for ( i = 0; i < 5; i++ )
    {
        if ( obj_file_value( o, i ) < 0 )
        {
            snprintf( why, why_size,
                      "object %d has a negative value %d (v%d), which the "
                      "file format cannot hold", o->vnum, o->value[i], i );
            return false;
        }
    }
    return true;
}


/* One mobile, in the shape load_mobiles() reads. */
static void write_mobile( FILE *fp, MOB_INDEX_DATA *m )
{
    static const char size_letter[] = "TSMLHG";
    MOB_ACTION_DATA *action;
    const char *material;
    long act  = m->act;
    long aff  = m->affected_by;
    long off  = m->off_flags;
    long imm  = m->imm_flags;
    long res  = m->res_flags;
    long vuln = m->vuln_flags;

    /* A second flag word is read only when the first carries its marker,
       so a second word in use gets the marker whether it had one or not. */
    if ( m->act2 != 0 )         SET_BIT( act,  ACT_FLAGS2 );
    if ( m->affected_by2 != 0 ) SET_BIT( aff,  AFF_FLAGS2 );
    if ( m->off_flags2 != 0 )   SET_BIT( off,  OFF_FLAGS2 );
    if ( m->imm_flags2 != 0 )   SET_BIT( imm,  IMM_FLAGS2 );
    if ( m->res_flags2 != 0 )   SET_BIT( res,  RES_FLAGS2 );
    if ( m->vuln_flags2 != 0 )  SET_BIT( vuln, VULN_FLAGS2 );

    fprintf( fp, "#%d\n", m->vnum );
    write_line_string( fp, m->player_name );
    write_line_string( fp, m->short_descr );
    write_string_block( fp, m->long_descr );
    write_string_block( fp, m->description );
    write_line_string( fp, race_table[m->race].name );

    fprintf( fp, "%ld", act );
    if ( IS_SET( act, ACT_FLAGS2 ) )
        fprintf( fp, " %ld", m->act2 );
    fprintf( fp, " %ld", aff );
    if ( IS_SET( aff, AFF_FLAGS2 ) )
        fprintf( fp, " %ld", m->affected_by2 );
    fprintf( fp, " %d %c\n", (int) m->alignment, m->action != NULL ? 'M' : 'S' );

    fprintf( fp, "%d %d %dd%d+%d %dd%d+%d %dd%d+%d %d\n",
             (int) m->level, (int) m->hitroll,
             m->hit[DICE_NUMBER], m->hit[DICE_TYPE], m->hit[DICE_BONUS],
             (int) m->mana[DICE_NUMBER], (int) m->mana[DICE_TYPE],
             (int) m->mana[DICE_BONUS],
             (int) m->damage[DICE_NUMBER], (int) m->damage[DICE_TYPE],
             (int) m->damage[DICE_BONUS],
             (int) m->dam_type );

    fprintf( fp, "%d %d %d %d\n",
             (int) m->ac[AC_PIERCE], (int) m->ac[AC_BASH],
             (int) m->ac[AC_SLASH], (int) m->ac[AC_EXOTIC] );

    fprintf( fp, "%ld", off );
    if ( IS_SET( off, OFF_FLAGS2 ) )
        fprintf( fp, " %ld", m->off_flags2 );
    fprintf( fp, " %ld", imm );
    if ( IS_SET( imm, IMM_FLAGS2 ) )
        fprintf( fp, " %ld", m->imm_flags2 );
    fprintf( fp, " %ld", res );
    if ( IS_SET( res, RES_FLAGS2 ) )
        fprintf( fp, " %ld", m->res_flags2 );
    fprintf( fp, " %ld", vuln );
    if ( IS_SET( vuln, VULN_FLAGS2 ) )
        fprintf( fp, " %ld", m->vuln_flags2 );
    fputc( '\n', fp );

    fprintf( fp, "%d %d %d %ld\n",
             (int) m->start_pos, (int) m->default_pos, (int) m->sex, m->wealth );

    /* The mobile's material is read as one word; fread_word takes a quoted
       one, which "spell component" needs. */
    material = material_name( m->material );
    fprintf( fp, strchr( material, ' ' ) != NULL ? "%ld %ld %c '%s'\n"
                                                 : "%ld %ld %c %s\n",
             m->form, m->parts,
             m->size >= 0 && m->size <= SIZE_GIANT ? size_letter[m->size] : 'M',
             material );

    if ( m->action != NULL )
    {
        fputs( "{\n", fp );
        for ( action = m->action; action != NULL; action = action->next )
        {
            fprintf( fp, "A %d\n", (int) action->level );
            write_line_string( fp, action->not_vict_action );
            write_line_string( fp, action->vict_action );
        }
        fputs( "}\n", fp );
    }
}


/* The letter load_objects turns back into this condition. */
static char condition_letter( int condition )
{
    if ( condition >= 100 ) return 'P';
    if ( condition >=  90 ) return 'G';
    if ( condition >=  75 ) return 'A';
    if ( condition >=  50 ) return 'W';
    if ( condition >=  25 ) return 'D';
    if ( condition >=  10 ) return 'B';
    return 'R';
}

/* An object value as the file holds it. Spells are stored by slot and
   held by skill number, and an infinite light is written 999, because
   fread_flag cannot read the -1 it means. */
static int obj_file_value( OBJ_INDEX_DATA *o, int i )
{
    int v = o->value[i];
    bool spell = false;

    switch ( o->item_type )
    {
    case ITEM_PILL:
    case ITEM_POTION:
    case ITEM_SCROLL:
        spell = ( i >= 1 && i <= 3 );
        break;
    case ITEM_STAFF:
    case ITEM_WAND:
        spell = ( i == 3 );
        break;
    case ITEM_LIGHT:
        if ( i == 2 && v == -1 )
            return 999;
        break;
    }

    if ( spell )
        return ( v > 0 && v < MAX_SKILL && skill_table[v].slot > 0 )
            ? skill_table[v].slot : 0;

    return v;
}

/* load_objects puts each trailer at the head of its list, so the lists are
   written last to first to come back in the order they are in now. */
static void write_obj_affects( FILE *fp, AFFECT_DATA *paf )
{
    if ( paf == NULL )
        return;
    write_obj_affects( fp, paf->next );
    if ( paf->bitvector != 0 )
        fprintf( fp, "F\nA %d %d %d\n",
                 (int) paf->location, (int) paf->modifier, paf->bitvector );
    else
        fprintf( fp, "A\n%d %d\n", (int) paf->location, (int) paf->modifier );
}

static void write_obj_extras( FILE *fp, EXTRA_DESCR_DATA *ed )
{
    if ( ed == NULL )
        return;
    write_obj_extras( fp, ed->next );
    fputs( "E\n", fp );
    write_line_string( fp, ed->keyword );
    write_string_block( fp, ed->description );
}

static void write_obj_actions( FILE *fp, OBJ_ACTION_DATA *action )
{
    if ( action == NULL )
        return;
    write_obj_actions( fp, action->next );
    fputs( "T\n", fp );
    write_line_string( fp, action->not_vict_action );
    write_line_string( fp, action->vict_action );
}

/* One object, in the shape load_objects() reads. */
static void write_object( FILE *fp, OBJ_INDEX_DATA *o )
{
    int extra = o->extra_flags;

    if ( o->extra_flags2 != 0 )
        SET_BIT( extra, ITEM_FLAGS2 );

    fprintf( fp, "#%d\n", o->vnum );
    write_line_string( fp, o->name );
    write_line_string( fp, o->short_descr );
    write_line_string( fp, o->description );
    write_line_string( fp, material_name( o->material ) );

    fprintf( fp, "%d %d", (int) o->item_type, extra );
    if ( IS_SET( extra, ITEM_FLAGS2 ) )
        fprintf( fp, " %d", o->extra_flags2 );
    /* Wear flags are a short; write the bits, not a sign. */
    fprintf( fp, " %u\n", (unsigned int) (unsigned short) o->wear_flags );

    fprintf( fp, "%d %d %d %d %d\n",
             obj_file_value( o, 0 ), obj_file_value( o, 1 ),
             obj_file_value( o, 2 ), obj_file_value( o, 3 ),
             obj_file_value( o, 4 ) );

    fprintf( fp, "%d %d %ld %c\n",
             (int) o->level, (int) o->weight, o->cost,
             condition_letter( o->condition ) );

    write_obj_affects( fp, o->affected );
    write_obj_extras( fp, o->extra_descr );
    write_obj_actions( fp, o->action );
}


/* The whole area file. Returns how many resets were left out. */
static int write_area_file( FILE *fp, AREA_DATA *pArea )
{
    RESET_DATA *r;
    int vnum;
    int dropped = 0;

    fputs( "#AREADATA\nName ", fp );
    write_line_string( fp, pArea->name );
    fputs( "Builders ", fp );
    write_line_string( fp, pArea->builders != NULL && pArea->builders[0] != '\0'
                           ? pArea->builders : "All" );
    fprintf( fp, "VNUMs %d %d\nEnd\n\n", pArea->min_vnum, pArea->max_vnum );

    fputs( "#MOBILES\n", fp );
    for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
    {
        MOB_INDEX_DATA *m = get_mob_index( vnum );
        if ( m != NULL )
            write_mobile( fp, m );
    }
    fputs( "#0\n\n", fp );

    fputs( "#OBJECTS\n", fp );
    for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
    {
        OBJ_INDEX_DATA *o = get_obj_index( vnum );
        if ( o != NULL )
            write_object( fp, o );
    }
    fputs( "#0\n\n", fp );

    write_area_rooms( fp, pArea );

    fputs( "#RESETS\n", fp );
    for ( r = pArea->reset_first; r != NULL; r = r->next )
    {
        if ( !reset_is_writable( r, pArea ) )
        {
            dropped++;
            continue;
        }
        if ( r->command == 'G' || r->command == 'R' )
            fprintf( fp, "%c 0 %d %d\n", r->command, (int) r->arg1, (int) r->arg2 );
        else
            fprintf( fp, "%c 0 %d %d %d\n", r->command,
                     (int) r->arg1, (int) r->arg2, (int) r->arg3 );
    }
    fputs( "S\n\n", fp );

    fputs( "#SHOPS\n", fp );
    for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
    {
        MOB_INDEX_DATA *m = get_mob_index( vnum );
        SHOP_DATA *s;
        int i;

        if ( m == NULL || ( s = m->pShop ) == NULL )
            continue;
        fprintf( fp, "%d", m->vnum );
        for ( i = 0; i < MAX_TRADE; i++ )
            fprintf( fp, " %d", (int) s->buy_type[i] );
        fprintf( fp, " %d %d %d %d\n", (int) s->profit_buy, (int) s->profit_sell,
                 (int) s->open_hour, (int) s->close_hour );
    }
    fputs( "0\n\n", fp );

    fputs( "#SPECIALS\n", fp );
    for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
    {
        MOB_INDEX_DATA *m = get_mob_index( vnum );
        const char *name;

        if ( m == NULL || m->spec_fun == NULL )
            continue;
        name = special_name( m->spec_fun );
        if ( name == NULL || !str_cmp( name, "none" ) )
            continue;
        fprintf( fp, "M %d %s\n", m->vnum, name );
    }
    fputs( "S\n\n#$\n", fp );

    return dropped;
}


/*
 * Save everything an ANEW area holds. Returns false with a reason in `why';
 * on success `why' holds the path written, and a note if any reset had to
 * be left out. The file is written to a temp and renamed over the old one,
 * which is kept beside it with a timestamp, as RSAVE does.
 */
bool save_area_full( AREA_DATA *pArea, char *why, size_t why_size )
{
    char path[MAX_INPUT_LENGTH];
    char temp_path[MAX_INPUT_LENGTH + 32];
    FILE *fp;
    bool existed;
    int vnum;
    int dropped;

    if ( !area_is_built( pArea ) )
    {
        snprintf( why, why_size, "only an area made with ANEW is saved whole" );
        return false;
    }
    if ( pArea->file_name == NULL || pArea->file_name[0] == '\0' )
    {
        snprintf( why, why_size, "that area has no file to save to" );
        return false;
    }

    /* Refuse before touching the disk, so a refusal leaves the file as it
       was. */
    for ( vnum = 0; vnum <= top_vnum_room; vnum++ )
    {
        ROOM_INDEX_DATA *room = get_room_index( vnum );

        if ( room != NULL && room->area == pArea
          && !room_is_saveable( room, why, why_size ) )
            return false;
    }
    for ( vnum = pArea->min_vnum; vnum <= pArea->max_vnum; vnum++ )
    {
        MOB_INDEX_DATA *m = get_mob_index( vnum );
        OBJ_INDEX_DATA *o = get_obj_index( vnum );

        if ( m != NULL && !mobile_is_saveable( m, why, why_size ) )
            return false;
        if ( o != NULL && !object_is_saveable( o, why, why_size ) )
            return false;
    }

    toc_strlcpy( path, pArea->file_name, sizeof(path) );
    snprintf( temp_path, sizeof(temp_path), "%s.tmp", path );

    if ( ( fp = fopen( temp_path, "w" ) ) == NULL )
    {
        snprintf( why, why_size, "cannot write %s", temp_path );
        return false;
    }
    dropped = write_area_file( fp, pArea );
    /* ferror and a flush as well as fclose: an error set by an earlier
       fprintf is not always fclose's to report (audit, 2026-10-22). */
    if ( !file_write_finished( fp ) )
    {
        int err = errno;

        remove( temp_path );
        bug( "Save_area_full: the area could not be written; the old file is kept.", 0 );
        snprintf( why, why_size, "could not finish writing %s (%s)",
                  temp_path, strerror( err ) );
        return false;
    }

    existed = ( ( fp = fopen( path, "r" ) ) != NULL );
    if ( existed )
        fclose( fp );

    if ( !replace_area_file( temp_path, path, existed, why, why_size ) )
        return false;

    if ( dropped > 0 )
        snprintf( why, why_size,
                  "%s (left out %d reset%s naming something that is gone or "
                  "loads after this area)", path, dropped, dropped == 1 ? "" : "s" );
    else
        snprintf( why, why_size, "%s", path );
    return true;
}


/* The attack_table index of an attack name, or 0 ("hit"). */
static int attack_index( const char *name )
{
    int i;

    for ( i = 0; i <= MAX_DAMAGE_MESSAGE; i++ )
        if ( !str_cmp( name, attack_table[i].name ) )
            return i;
    return 0;
}


/*
 * A new mobile prototype at `vnum': a copy of `copy_from' if given, or a
 * plain level 1 human to be described with SET MOB. The caller has checked
 * that the vnum is free and that the builder may use it. A copied
 * shopkeeper gets a shop of its own, and copied actions are copied, not
 * shared, so editing one mobile never changes the other.
 *
 * Every prototype string goes through str_perm (see there for why), which
 * hands back a boot string as it is -- so a copy can share its source's
 * text. Editing a prototype string replaces the pointer with a new
 * str_perm; it never writes through it, and never frees it.
 */
MOB_INDEX_DATA *new_mob_index( int vnum, MOB_INDEX_DATA *copy_from )
{
    MOB_INDEX_DATA *m;

    m = alloc_perm( sizeof(*m) );

    if ( copy_from != NULL )
    {
        MOB_ACTION_DATA *a, *last = NULL;

        *m = *copy_from;
        m->player_name = str_perm( copy_from->player_name );
        m->short_descr = str_perm( copy_from->short_descr );
        m->long_descr  = str_perm( copy_from->long_descr );
        m->description = str_perm( copy_from->description );

        m->action = NULL;
        for ( a = copy_from->action; a != NULL; a = a->next )
        {
            MOB_ACTION_DATA *c = alloc_perm( sizeof(*c) );

            c->level           = a->level;
            c->not_vict_action = str_perm( a->not_vict_action );
            c->vict_action     = str_perm( a->vict_action );
            c->next            = NULL;
            if ( last == NULL )
                m->action = c;
            else
                last->next = c;
            last = c;
        }

        m->pShop = NULL;
        if ( copy_from->pShop != NULL )
        {
            SHOP_DATA *s = alloc_perm( sizeof(*s) );

            *s        = *copy_from->pShop;
            s->keeper = vnum;
            s->next   = NULL;
            if ( shop_first == NULL )
                shop_first = s;
            if ( shop_last != NULL )
                shop_last->next = s;
            shop_last = s;
            top_shop++;
            m->pShop  = s;
        }
    }
    else
    {
        int race = race_lookup( "human" );

        m->player_name = str_perm( "mobile new" );
        m->short_descr = str_perm( "a new mobile" );
        m->long_descr  = str_perm( "A new mobile stands here, waiting to be described.\n\r" );
        m->description = str_perm( "" );
        m->race        = (sh_int) race;
        m->level       = 1;
        m->act         = ACT_IS_NPC | race_table[race].act;
        m->affected_by = race_table[race].aff;
        m->off_flags   = race_table[race].off;
        m->imm_flags   = race_table[race].imm;
        m->res_flags   = race_table[race].res;
        m->vuln_flags  = race_table[race].vuln;
        m->form        = race_table[race].form;
        m->parts       = race_table[race].parts;
        m->hit[DICE_NUMBER]    = 2;
        m->hit[DICE_TYPE]      = 6;
        m->hit[DICE_BONUS]     = 10;
        m->mana[DICE_NUMBER]   = 1;
        m->mana[DICE_TYPE]     = 10;
        m->mana[DICE_BONUS]    = 100;
        m->damage[DICE_NUMBER] = 1;
        m->damage[DICE_TYPE]   = 4;
        m->damage[DICE_BONUS]  = 0;
        m->dam_type    = (sh_int) attack_index( "punch" );
        /* The armour cap load_mobiles applies at this level. */
        m->ac[AC_PIERCE] = m->ac[AC_BASH] = m->ac[AC_SLASH]
                         = m->ac[AC_EXOTIC] = sh_int_clamp( 100 - 6 * m->level );
        m->start_pos   = POS_STANDING;
        m->default_pos = POS_STANDING;
        m->sex         = SEX_NEUTRAL;
        m->size        = SIZE_MEDIUM;
        m->material    = (sh_int) material_lookup( "unknown" );
        mob_index_set_wealth( m, 0 );
    }

    m->vnum       = vnum;
    m->new_format = true;
    m->count      = 0;
    m->killed     = 0;

    mob_index_link( m );
    top_mob_index++;
    top_vnum_mob = UMAX( top_vnum_mob, vnum );
    newmobs++;
    kill_table[URANGE(0, m->level, MAX_LEVEL-1)].number++;
    return m;
}


/*
 * A new object prototype at `vnum': a copy of `copy_from' if given, or a
 * piece of trash that can be picked up, to be described with SET OBJ. The
 * affects, extra descriptions and wear actions are copied, not shared.
 */
OBJ_INDEX_DATA *new_obj_index( int vnum, OBJ_INDEX_DATA *copy_from )
{
    OBJ_INDEX_DATA *o;
    int iHash;

    o = alloc_perm( sizeof(*o) );

    if ( copy_from != NULL )
    {
        AFFECT_DATA *paf, *plast = NULL;
        EXTRA_DESCR_DATA *ed, *elast = NULL;
        OBJ_ACTION_DATA *a, *alast = NULL;

        *o = *copy_from;
        o->name        = str_perm( copy_from->name );
        o->short_descr = str_perm( copy_from->short_descr );
        o->description = str_perm( copy_from->description );
        if ( copy_from->action_to_room != NULL )
            o->action_to_room = str_perm( copy_from->action_to_room );
        if ( copy_from->action_to_char != NULL )
            o->action_to_char = str_perm( copy_from->action_to_char );

        o->affected = NULL;
        for ( paf = copy_from->affected; paf != NULL; paf = paf->next )
        {
            AFFECT_DATA *c = alloc_perm( sizeof(*c) );

            *c      = *paf;
            c->next = NULL;
            if ( plast == NULL )
                o->affected = c;
            else
                plast->next = c;
            plast = c;
            top_affect++;
        }

        o->extra_descr = NULL;
        for ( ed = copy_from->extra_descr; ed != NULL; ed = ed->next )
        {
            EXTRA_DESCR_DATA *c = alloc_perm( sizeof(*c) );

            c->keyword     = str_perm( ed->keyword );
            c->description = str_perm( ed->description );
            c->next        = NULL;
            if ( elast == NULL )
                o->extra_descr = c;
            else
                elast->next = c;
            elast = c;
            top_ed++;
        }

        o->action = NULL;
        for ( a = copy_from->action; a != NULL; a = a->next )
        {
            OBJ_ACTION_DATA *c = alloc_perm( sizeof(*c) );

            c->not_vict_action = str_perm( a->not_vict_action );
            c->vict_action     = str_perm( a->vict_action );
            c->next            = NULL;
            if ( alast == NULL )
                o->action = c;
            else
                alast->next = c;
            alast = c;
            top_new_action++;
        }
    }
    else
    {
        o->name        = str_perm( "object new" );
        o->short_descr = str_perm( "a new object" );
        o->description = str_perm( "A new object lies here, waiting to be described." );
        o->material    = (sh_int) material_lookup( "unknown" );
        o->item_type   = ITEM_TRASH;
        o->wear_flags  = ITEM_TAKE;
        o->level       = 1;
        o->weight      = 1;
        o->cost        = 0;
        o->condition   = 100;
    }

    o->vnum       = vnum;
    o->new_format = true;
    o->reset_num  = 0;
    o->count      = 0;

    iHash          = vnum % MAX_KEY_HASH;
    o->next        = obj_index_hash[iHash];
    obj_index_hash[iHash] = o;
    top_obj_index++;
    top_vnum_obj = UMAX( top_vnum_obj, vnum );
    newobjs++;
    return o;
}


/* Is this line area.lst's '$' terminator (first non-space is '$')? */
static bool is_area_list_terminator( const char *line )
{
    while ( *line != '\0' && isspace( (unsigned char) *line ) )
        line++;
    return *line == '$';
}


/*
 * Put an area file into an area list (area.lst, or the built areas' own
 * list) so it loads at the next boot, inserted just before the '$'
 * terminator. A no-op if it is already listed; a list that does not exist
 * yet is made. The file is rewritten through a temp and renamed, like the
 * room saver, so a failure leaves the list exactly as it was.
 */
bool append_area_to_list( const char *list, const char *basename,
                          char *why, size_t why_size )
{
    char temp_path[MAX_INPUT_LENGTH + 32];
    char line[MAX_STRING_LENGTH];
    FILE *in;
    FILE *out;
    bool inserted = false;

    if ( basename == NULL || basename[0] == '\0' )
    {
        snprintf( why, why_size, "no file name" );
        return false;
    }

    if ( ( in = fopen( list, "r" ) ) == NULL )
    {
        /* The first built area makes the built list. */
        if ( ( out = fopen( list, "w" ) ) == NULL )
        {
            snprintf( why, why_size, "cannot write %s", list );
            return false;
        }
        fprintf( out, "%s\n$\n", basename );
        if ( !file_write_finished( out ) )
        {
            /* Nothing was there before, so nothing half-written stays. */
            remove( list );
            bug( "Append_area_to_list: a new list could not be written.", 0 );
            snprintf( why, why_size, "could not finish writing %s", list );
            return false;
        }
        snprintf( why, why_size, "%s", list );
        return true;
    }

    snprintf( temp_path, sizeof(temp_path), "%s.tmp", list );
    if ( ( out = fopen( temp_path, "w" ) ) == NULL )
    {
        fclose( in );
        snprintf( why, why_size, "cannot write %s", temp_path );
        return false;
    }

    while ( fgets( line, sizeof(line), in ) != NULL )
    {
        char name[MAX_INPUT_LENGTH];
        int i = 0;

        /* First whitespace-delimited token on the line, to spot a dup. */
        const char *p = line;
        while ( *p != '\0' && isspace( (unsigned char) *p ) )
            p++;
        while ( *p != '\0' && !isspace( (unsigned char) *p )
                && i < (int) sizeof(name) - 1 )
            name[i++] = *p++;
        name[i] = '\0';

        if ( !str_cmp( name, basename ) )
        {
            /* Already listed: nothing to do, keep the file untouched. */
            fclose( in );
            fclose( out );
            unlink( temp_path );
            snprintf( why, why_size, "already listed" );
            return true;
        }

        if ( !inserted && is_area_list_terminator( line ) )
        {
            fprintf( out, "%s\n", basename );
            inserted = true;
        }

        fputs( line, out );
    }

    if ( ferror( in ) )
    {
        /* Copying half a list would unlist the rest at the next boot. */
        fclose( in );
        fclose( out );
        remove( temp_path );
        snprintf( why, why_size, "could not read all of %s", list );
        return false;
    }
    fclose( in );

    if ( !inserted )
    {
        /* No '$' found -- append the entry and a terminator. */
        fprintf( out, "%s\n$\n", basename );
    }

    /* Only a whole list replaces the old one (audit, 2026-10-22). */
    if ( !temp_file_commit( out, temp_path, list ) )
    {
        snprintf( why, why_size, "could not finish writing %s", temp_path );
        return false;
    }

    snprintf( why, why_size, "%s", list );
    return true;
}


/*
 * Create an instance of a mobile.
 */
CHAR_DATA *create_mobile( MOB_INDEX_DATA *pMobIndex )
{
    CHAR_DATA *mob;
    int i;
 
    mobile_count++;
 
    if ( pMobIndex == NULL )
    {
        bug( "Create_mobile: NULL pMobIndex.", 0 );
        exit( 1 );
    }
 
    mob = char_data_new( );
    clear_char( mob );
    mob->pIndexData     = pMobIndex;
 
    mob->name           = pMobIndex->player_name;
    mob->short_descr    = pMobIndex->short_descr;
    mob->long_descr     = pMobIndex->long_descr;
    mob->description    = pMobIndex->description;
    mob->spec_fun       = pMobIndex->spec_fun;
    mob->hates          = NULL;
 
    /* read from prototype */
    mob->act               = pMobIndex->act;
    if(IS_SET(mob->act,ACT_FLAGS2) )
      mob->act2            = pMobIndex->act2;
    mob->comm              = COMM_NOCHANNELS|COMM_NOSHOUT|COMM_NOTELL;
    mob->affected_by       = (int)(pMobIndex->affected_by);
    if(IS_SET(mob->affected_by,AFF_FLAGS2) )
      mob->affected_by2    = (int)(pMobIndex->affected_by2);
    mob->alignment         = pMobIndex->alignment;
    mob->level             = pMobIndex->level;
    mob->hitroll           = pMobIndex->hitroll;
    mob->damroll           = pMobIndex->damage[DICE_BONUS];
    mob->max_hit           = (int)(dice(pMobIndex->hit[DICE_NUMBER],
                               pMobIndex->hit[DICE_TYPE])
                           + pMobIndex->hit[DICE_BONUS]);
    mob->hit               = mob->max_hit;
    mob->max_mana          = (int)(dice(pMobIndex->mana[DICE_NUMBER],
                               pMobIndex->mana[DICE_TYPE])
                           + pMobIndex->mana[DICE_BONUS]);
    mob->mana              = mob->max_mana;
    mob->damage[DICE_NUMBER]= pMobIndex->damage[DICE_NUMBER];
    mob->damage[DICE_TYPE] = pMobIndex->damage[DICE_TYPE];
    mob->dam_type          = pMobIndex->dam_type;
    /* Area files write a mobile's armour in stock ROM units, which stock
       ROM's loader multiplied by ten; this one never did, and capped it at
       the worst a level allows (100 - 6 * level, in the ten-times units)
       instead. Above about level 16 the cap decides and nothing changed,
       but below it a builder's poorly armoured beast -- Mud School's
       educated goblin wrote 8, meaning 80 -- wore armour of 8: a level 4
       fighter missed seven blows in ten (Ravagger's logs, 2026-11-19;
       measured live, every class alike). A positive figure is read as its
       builder meant it, times ten and still under the level's cap; a
       negative one, and Hyrule's generated figures, stay as they always
       were, so no mobile is harder to hit than it was. The prototype keeps
       the file's figure, which the area writer, MSHOW and SET MOB use. */
    for (i = 0; i < 4; i++)
        mob->armor[i]   = pMobIndex->ac[i] > 0
                        ? (int) UMIN( 100L - 6L * pMobIndex->level, 10L * pMobIndex->ac[i] )
                        : pMobIndex->ac[i];
    mob->off_flags         = pMobIndex->off_flags;
    if(IS_SET(mob->off_flags,OFF_FLAGS2) )
     mob->off_flags2       = pMobIndex->off_flags2;
    mob->imm_flags         = pMobIndex->imm_flags;
    if(IS_SET(mob->imm_flags,IMM_FLAGS2) )
      mob->imm_flags2      = pMobIndex->imm_flags2;
    mob->res_flags         = pMobIndex->res_flags;
    if(IS_SET(mob->res_flags,RES_FLAGS2) )
      mob->res_flags2      = pMobIndex->res_flags2;
    mob->vuln_flags        = pMobIndex->vuln_flags;
    if(IS_SET(mob->vuln_flags,VULN_FLAGS2) )
      mob->vuln_flags2     = pMobIndex->vuln_flags2;
    mob->start_pos         = pMobIndex->start_pos;
    mob->default_pos       = pMobIndex->default_pos;
    mob->sex               = pMobIndex->sex;
    if (mob->sex == 3) /* random sex */
        mob->sex = (sh_int)(number_range(1,2));
    mob->race              = pMobIndex->race;
    mob->form              = pMobIndex->form;
    mob->parts             = pMobIndex->parts;
    mob->size              = pMobIndex->size;
    mob->material          = pMobIndex->material;
 
    mob->new_platinum	   = pMobIndex->new_platinum;
    mob->new_gold	   = pMobIndex->new_gold;
    mob->new_silver	   = pMobIndex->new_silver;
    mob->new_copper	   = pMobIndex->new_copper;

        /* computed on the spot */
 
    for (i = 0; i < MAX_STATS; i ++)
        /* At most MAX_STAT; a sh_int level / 4 + 11 fits below it. */
        mob->perm_stat[i] = (sh_int) UMIN(MAX_STAT,11 + mob->level/4);
 
    if (IS_SET(mob->act,ACT_WARRIOR))
    {
        mob->perm_stat[STAT_STR] = sh_int_clamp( mob->perm_stat[STAT_STR] + 3 );
        mob->perm_stat[STAT_INT] = sh_int_clamp( mob->perm_stat[STAT_INT] - 1 );
        mob->perm_stat[STAT_CON] = sh_int_clamp( mob->perm_stat[STAT_CON] + 2 );
    }
 
    if (IS_SET(mob->act,ACT_THIEF))
    {
        mob->perm_stat[STAT_DEX] = sh_int_clamp( mob->perm_stat[STAT_DEX] + 3 );
        mob->perm_stat[STAT_INT] = sh_int_clamp( mob->perm_stat[STAT_INT] + 1 );
        mob->perm_stat[STAT_WIS] = sh_int_clamp( mob->perm_stat[STAT_WIS] - 1 );
    }
 
    if (IS_SET(mob->act,ACT_CLERIC))
    {
        mob->perm_stat[STAT_WIS] = sh_int_clamp( mob->perm_stat[STAT_WIS] + 3 );
        mob->perm_stat[STAT_DEX] = sh_int_clamp( mob->perm_stat[STAT_DEX] - 1 );
        mob->perm_stat[STAT_STR] = sh_int_clamp( mob->perm_stat[STAT_STR] + 1 );
    }
 
    if (IS_SET(mob->act,ACT_MAGE))
    {
        mob->perm_stat[STAT_INT] = sh_int_clamp( mob->perm_stat[STAT_INT] + 3 );
        mob->perm_stat[STAT_STR] = sh_int_clamp( mob->perm_stat[STAT_STR] - 1 );
        mob->perm_stat[STAT_DEX] = sh_int_clamp( mob->perm_stat[STAT_DEX] + 1 );
    }
 
    if (IS_SET(mob->off_flags,OFF_FAST))
          mob->perm_stat[STAT_DEX] = sh_int_clamp( mob->perm_stat[STAT_DEX] + 2 );
 
    mob->perm_stat[STAT_STR] = sh_int_clamp( mob->perm_stat[STAT_STR]
                                             + mob->size - SIZE_MEDIUM );
    mob->perm_stat[STAT_CON] = sh_int_clamp( mob->perm_stat[STAT_CON]
                                             + (mob->size - SIZE_MEDIUM) / 2 );
 
    mob->position = mob->start_pos;
 
 
    /* link the mob to the world list */
    register_character( mob );
    pMobIndex->count++;
    return mob;
}
 
/* duplicate a mobile exactly -- except inventory */
void clone_mobile(CHAR_DATA *parent, CHAR_DATA *clone)
{
    int i;
    AFFECT_DATA *paf;
 
    if ( parent == NULL || clone == NULL || !IS_NPC(parent))
        return;
 
    /* start fixing values */
    clone->name         = str_dup(parent->name);
    clone->version      = parent->version;
    clone->short_descr  = str_dup(parent->short_descr);
    clone->long_descr   = str_dup(parent->long_descr);
    clone->description  = str_dup(parent->description);
    clone->sex          = parent->sex;
    clone->class        = parent->class;
    clone->race         = parent->race;
    clone->level        = parent->level;
    clone->trust        = 0;
    clone->timer        = parent->timer;
    clone->wait         = parent->wait;
    clone->hit          = parent->hit;
    clone->max_hit      = parent->max_hit;
    clone->mana         = parent->mana;
    clone->max_mana     = parent->max_mana;
    clone->move         = parent->move;
    clone->max_move     = parent->max_move;
    clone->new_gold     = parent->new_gold;
    clone->new_platinum = parent->new_platinum;
    clone->new_silver   = parent->new_silver;
    clone->new_copper   = parent->new_copper; 
    clone->exp          = parent->exp;
    clone->act          = parent->act;
    if(IS_SET(clone->act,ACT_FLAGS2) )
          clone->act2   = parent->act2;
    clone->comm         = parent->comm;
    clone->off_flags    = parent->off_flags;
    if(IS_SET(clone->off_flags,OFF_FLAGS2) )
      clone->off_flags2 = parent->off_flags2;
    clone->imm_flags    = parent->imm_flags;
    if(IS_SET(clone->imm_flags,IMM_FLAGS2) )
      clone->imm_flags2 = parent->imm_flags2;
    clone->res_flags    = parent->res_flags;
    if(IS_SET(clone->res_flags,RES_FLAGS2) )
      clone->res_flags2 = parent->res_flags2;
    clone->vuln_flags   = parent->vuln_flags;
    if(IS_SET(clone->vuln_flags,VULN_FLAGS2) )
     clone->vuln_flags2 = parent->vuln_flags2;
    clone->invis_level  = parent->invis_level;
    clone->affected_by  = parent->affected_by;
    if(IS_SET(clone->affected_by,AFF_FLAGS2) )
    clone->affected_by2 = parent->affected_by2;
    clone->ridden       = false;
    clone->position     = parent->position;
    clone->practice     = parent->practice;
    clone->train        = parent->train;
    clone->saving_throw = parent->saving_throw;
    clone->alignment    = parent->alignment;
    clone->hitroll      = parent->hitroll;
    clone->damroll      = parent->damroll;
    clone->wimpy        = parent->wimpy;
    clone->form         = parent->form;
    clone->parts        = parent->parts;
    clone->size         = parent->size;
    clone->material     = parent->material;
    clone->dam_type     = parent->dam_type;
    clone->start_pos    = parent->start_pos;
    clone->default_pos  = parent->default_pos;
    clone->spec_fun     = parent->spec_fun;
 
    for (i = 0; i < 4; i++)
        clone->armor[i] = parent->armor[i];
 
    for (i = 0; i < MAX_STATS; i++)
    {
        clone->perm_stat[i]     = parent->perm_stat[i];
        clone->mod_stat[i]      = parent->mod_stat[i];
    }
 
    for (i = 0; i < 3; i++)
        clone->damage[i]        = parent->damage[i];
 
    /* now add the affects */
    for (paf = parent->affected; paf != NULL; paf = paf->next)
        affect_to_char(clone,paf);
 
}
 
/*
 * Modification, 21 March 1999, Blackbird
 * Calculate the modifier of an affect of an object, based on the APPLY_AFFECT (LIKE STR)
 * First roll a hundred sided die for the determination of the modifier.
 * After that adjust it according the type of APPLY.
 * After that return the value to the calling function.
 */
int calc_modifier(int apply_stats, int item_type, int nr_rolls)
{ int result1,result;
  int modi;
  int i;

  modi = 1;
  result = number_percent();

  for (i=1;i<nr_rolls;i++)  
  { result1 = number_percent();
    if (result1 > result) result = result1;
  }

  if (result < 10) modi = -5;
  else
  if (result < 30) modi = -4;
  else
  if (result < 50) modi = -3;
  else
  if (result < 60) modi = -2;
  else
  if (result < 80) modi = -1;
  else
  if (result < 90) modi = 1;
  else
  if (result < 95) modi = 2;
  else
  if (result < 97) modi = 3;
  else
  if (result < 98) modi = 4;
  else modi = 5;
  switch(apply_stats) {
  case APPLY_STR:;
  case APPLY_DEX:;
  case APPLY_CON:;
  case APPLY_INT:;
  case APPLY_WIS:
    if (modi > 0) modi = UMAX( 1, ((modi + 1)/2));
    break;
  case APPLY_MANA:;
  case APPLY_HIT:;
  case APPLY_MOVE:
    modi = modi + ((1 + modi) * number_bits(3));
    break;
  case APPLY_HITROLL:;
  case APPLY_DAMROLL:
    if ((item_type != ITEM_WEAPON) && (modi > 0)) modi = UMAX( 1, ((modi + 1)/2));
    break;
  case APPLY_SAVING_PARA:;
  case APPLY_SAVING_ROD:;
  case APPLY_SAVING_PETRI:;
  case APPLY_SAVING_BREATH:;
  case APPLY_SAVING_SPELL:
    modi = (-1) * modi;
    break;
  case APPLY_AC:
    modi = (-1) * (modi + ((1 + modi) * number_bits(2)));
    break;
  }
  return modi;
}
 
/*
 * Modification, 21 March 1999, Blackbird
 * Roll dice to determine APPLY.
 */
int calc_apply_stats(void)
{ int result;

  result = number_bits(5);

  switch(result) {
  case 0:  return APPLY_STR;
  case 16: return APPLY_STR;
  case 1:  return APPLY_DEX;
  case 17: return APPLY_DEX;
  case 2:  return APPLY_INT;
  case 18: return APPLY_INT;
  case 3:  return APPLY_CON;
  case 19: return APPLY_CON;
  case 4:  return APPLY_WIS;
  case 20: return APPLY_WIS;
  case 5:  return APPLY_MANA;
  case 21: return APPLY_MANA;
  case 6:  return APPLY_HIT;
  case 22: return APPLY_HIT;
  case 7:  return APPLY_MOVE;
  case 23: return APPLY_MOVE;
  case 8:  return APPLY_HITROLL;
  case 9:  return APPLY_DAMROLL;
  case 10: return APPLY_SAVING_PARA;
  case 24: return APPLY_SAVING_PARA;
  case 11: return APPLY_SAVING_ROD;
  case 25: return APPLY_SAVING_ROD;
  case 12: return APPLY_SAVING_PETRI;
  case 26: return APPLY_SAVING_PETRI;
  case 13: return APPLY_SAVING_BREATH;
  case 27: return APPLY_SAVING_BREATH;
  case 14: return APPLY_SAVING_SPELL;
  case 28: return APPLY_SAVING_SPELL;
  case 15: return APPLY_MOVE;
  case 29: return APPLY_MOVE;
  case 30: return APPLY_AC;
  case 31: return APPLY_AC;
  }
  return APPLY_MOVE;
}
 
 
/*
 * Create an instance of an object.
 */
/*
 * One room out of the world, or out of one area, chosen evenly.
 *
 * The thing that wanted this picked a random vnum between 0 and 65535 and
 * hoped: with 7,781 rooms in play that finds a room about one try in
 * eight, and a room inside an area already chosen about one try in eight
 * hundred. The inner loop gave up after a hundred tries, which it did
 * roughly nine times in ten, so most of what component_update() meant to
 * scatter was never placed at all.
 *
 * A single sweep of the world's rooms with reservoir sampling costs one
 * pass over 7,781 rooms and always answers. It walks the room list
 * random_room_index() draws from, so a pocket room (rope trick, haven) is
 * never chosen.
 */
ROOM_INDEX_DATA *random_scatter_room( const AREA_DATA *area )
{
    ROOM_INDEX_DATA *room;
    ROOM_INDEX_DATA *chosen = NULL;
    int seen = 0;
    int i;

    for ( i = 0; i < room_index_list.count; i++ )
    {
	room = (ROOM_INDEX_DATA *) room_index_list.items[i];
	if ( area != NULL && room->area != area )
	    continue;

	/* Somewhere a thing can lie and somebody can pick it up. */
	if ( IS_SET(room->room_flags, ROOM_DT)
	||   IS_SET(room->room_flags, ROOM_JAIL)
	||   IS_SET(room->room_flags, ROOM_PRIVATE)
	||   IS_SET(room->room_flags, ROOM_SOLITARY)
	||   IS_SET(room->room_flags, ROOM_IMP_ONLY)
	||   IS_SET(room->room_flags, ROOM_GODS_ONLY) )
	    continue;

	if ( number_range( 1, ++seen ) == 1 )
	    chosen = room;
    }

    return chosen;
}

/* Where a random portal (value[0] 1) may open when it is made. */
static bool random_portal_room_ok( ROOM_INDEX_DATA *room )
{
    return !IS_SET(room->room_flags, ROOM_GODS_ONLY)
        && !IS_SET(room->room_flags, ROOM_NO_RECALL)
        && !IS_SET(room->room_flags, ROOM_JAIL)
        && !IS_SET(room->room_flags2, ROOM2_NO_TPORT)
        && !IS_SET(room->room_flags, ROOM_IMP_ONLY);
}

OBJ_DATA *create_object( OBJ_INDEX_DATA *pObjIndex, int level )
{
    ROOM_INDEX_DATA *to_room;
    static OBJ_DATA obj_zero;
    OBJ_DATA *obj;
    int do_randomize = 1;

 
    if ( pObjIndex == NULL )
    {
        bug( "Create_object: NULL pObjIndex.", 0 );
        exit( 1 );
    }
 
    obj                 = obj_data_new( );
    *obj                = obj_zero;
    obj->mem_magic      = MEM_ALIVE_OBJ;    /* recycle.c */
    obj->pIndexData     = pObjIndex;
    obj->in_room        = NULL;
    obj->enchanted      = false;
 
    if( level > 52 )
      level = 52;

    if (level <= -1) {
      do_randomize = 0;
      level = -1 * level;
    }
 
    if (pObjIndex->level == -1)
        obj->level      = (sh_int)(UMAX(0,level));
    else
        obj->level      = pObjIndex->level;
 
    obj->wear_loc       = -1;
 
    obj->name           = pObjIndex->name;
    obj->short_descr    = pObjIndex->short_descr;
    obj->description    = pObjIndex->description;
    obj->material       = pObjIndex->material;
    obj->item_type      = pObjIndex->item_type;
    obj->extra_flags    = pObjIndex->extra_flags;
    if(IS_SET(obj->extra_flags,ITEM_FLAGS2) )
      obj->extra_flags2 = pObjIndex->extra_flags2;
    obj->wear_flags     = pObjIndex->wear_flags;
    obj->value[0]       = pObjIndex->value[0];
    obj->value[1]       = pObjIndex->value[1];
    obj->value[2]       = pObjIndex->value[2];
    obj->value[3]       = pObjIndex->value[3];
    obj->value[4]       = pObjIndex->value[4];
    obj->weight         = pObjIndex->weight;
    obj->condition	= pObjIndex->condition;
    obj->cost   = pObjIndex->cost;

    /*
     * Mess with object properties.
     */
    switch ( obj->item_type )
    {
    default:
        bug( "Read_object: vnum %d bad type.", pObjIndex->vnum );
	break;
 
    case ITEM_LIGHT:
        if (obj->value[2] == 999 || obj->value[2] == -1)
                obj->value[2] = -1;
        break;
 
   case ITEM_CONTAINER:
            if( IS_SET(obj->value[1], CONT_TRAPPED) )
              obj->value[4] = dice(1,10);
    break;
 
    case ITEM_TREASURE:
    case ITEM_POTION:
    case ITEM_FURNITURE:
    case ITEM_TRASH:
    case ITEM_DRINK_CON:
    case ITEM_KEY:
    case ITEM_FOOD:
    case ITEM_MONEY:
    case ITEM_BOAT:
    case ITEM_CORPSE_NPC:
    case ITEM_CORPSE_PC:
    case ITEM_FOUNTAIN:
    case ITEM_MAP:
    case ITEM_CLOTHING:
    case ITEM_SCUBA_GEAR:
    case ITEM_MANIPULATION:
    case ITEM_SADDLE:
    case ITEM_HERB:
    case ITEM_SPELL_COMPONENT:
    case ITEM_SOUL_CONTAINER:
    case ITEM_ACTION:
    case ITEM_CAKE:
    case ITEM_CASTLE_RELIC:
    case ITEM_PROTECT:
        break;
 
    case ITEM_PORTAL:
         switch (obj->value[0] )
         {
         case 1:
          /* Any room the portal may open on, drawn from the rooms there
             are: two hundred vnum guesses missed in a sparse world, and
             then the last rejected guess was used anyway (review,
             2026-11-12). */
          if ( ( to_room = random_room_where( random_portal_room_ok ) ) == NULL )
              break;
          obj->value[1] = to_room->vnum;
          break;
        }
        break;
    case ITEM_SCROLL:
/*      if (level != -1 && !pObjIndex->new_format)  EC */
        if(pObjIndex->level == -1 || pObjIndex->value[0] == -1)
            obj->value[0]       = number_fuzzy( obj->value[0] );
        break;
 
    case ITEM_WAND:
    case ITEM_STAFF:
	if( pObjIndex->value[0] == -1 || pObjIndex->level == -1)
	{
	    obj->value[0]       = number_fuzzy( level );
	    obj->value[1]       = number_fuzzy( dice(2,2) );
	    obj->value[2]       = obj->value[1];
	}
	break;

    case ITEM_WEAPON:
	if( pObjIndex->level == -1)
        {
          int alter_stat;
          int safe_level = level < 62 ? level : 62;  /* cap at 62so [+1]<=63 (last valid index) */
 
	  alter_stat = number_percent ();

            if(alter_stat < 50)
            {                         /* average weapon */
 
                obj->value[1] = dice_thrown[safe_level];
                obj->value[2] = dice_size[safe_level];
            }
            else if( alter_stat < 85)
            {
                                      /* alter average weapon a little */
		obj->value[1] = dice_thrown[safe_level];
                obj->value[2] = dice_size[safe_level + 1];
 

            }
	    else
	    {
                                     /* alter average weapon alot */
             
	      obj->value[1] = dice_thrown[safe_level + 1];
	      obj->value[2] = dice_size[safe_level + 1];
	    }

	}
        break;
 
    case ITEM_ARMOR:
	if(pObjIndex->level == -1)
	{
	    obj->value[0]       = number_fuzzy( level / 5 + 3 );
	    obj->value[1]       = number_fuzzy( level / 5 + 3 );
	    obj->value[2]       = number_fuzzy( level / 5 + 3 );
	}
	break;

    case ITEM_PILL:
	if(pObjIndex->level == -1 || pObjIndex->value[0] == -1)
	    obj->value[0] = number_fuzzy( number_fuzzy( level ) );
	break;

    }
/*
 * Modification, 21 March 1999, Blackbird
 * Make random affects.
 */
    { int result;
      int obj_apply;
      int obj_modifier;
      AFFECT_DATA *paf;

      result = number_percent();

      /*
       * Accept the result if not loaded from pfile and we've reached the random factor.
       */
      if ((do_randomize == 1) && (obj->level + result > 85) &&
          ((obj->item_type == ITEM_WEAPON) ||
           (obj->item_type == ITEM_LIGHT) ||
           (obj->item_type == ITEM_WAND) ||
           (obj->item_type == ITEM_STAFF) ||
           (obj->item_type == ITEM_ARMOR))) {
        result = number_percent();
        if (result > 98) {
          obj_apply = calc_apply_stats();
          obj_modifier = calc_modifier(obj_apply, obj->item_type, 0);
          paf                     = new_affect( );
          paf->type               = -1;
          paf->level              = obj->level;
          paf->duration           = -1;
          paf->location           = (sh_int)(obj_apply);
          paf->modifier           = (obj_modifier);
          paf->bitvector          = 0;
          paf->bitvector2         = 0;
          paf->next               = obj->affected;
          obj->affected           = paf;
        }


        if (result > 95) {
          obj_apply = calc_apply_stats();
          obj_modifier = calc_modifier(obj_apply, obj->item_type, 0);
          paf                     = new_affect( );
          paf->type               = -1;
          paf->level              = obj->level;
          paf->duration           = -1;
          paf->location           = (sh_int)(obj_apply);
          paf->modifier           = (obj_modifier);
          paf->bitvector          = 0;
          paf->bitvector2         = 0;
          paf->next               = obj->affected;
          obj->affected           = paf;
        }

        if (result > 85) {
          obj_apply = calc_apply_stats();
          obj_modifier = calc_modifier(obj_apply, obj->item_type, 0);
          paf                     = new_affect( );
          paf->type               = -1;
          paf->level              = obj->level;
          paf->duration           = -1;
          paf->location           = (sh_int)(obj_apply);
          paf->modifier           = (obj_modifier);
          paf->bitvector          = 0;
          paf->bitvector2         = 0;
          paf->next               = obj->affected;
          obj->affected           = paf;
        }

        obj_apply = calc_apply_stats();
        obj_modifier = calc_modifier(obj_apply, obj->item_type, 0);
        paf                     = new_affect( );
        paf->type               = -1;
        paf->level              = obj->level;
        paf->duration           = -1;
        paf->location           = (sh_int)(obj_apply);
        paf->modifier           = (obj_modifier);
        paf->bitvector          = 0;
        paf->bitvector2         = 0;
        paf->next               = obj->affected;
        obj->affected           = paf;
      }
    }
 
    register_object( obj );
    pObjIndex->count++;

    return obj;
}
 
/* duplicate an object exactly -- except contents */
void clone_object(OBJ_DATA *parent, OBJ_DATA *clone)
{
    int i;
    AFFECT_DATA *paf;

    if (parent == NULL || clone == NULL)
	return;

    /* start fixing the object */
    clone->name         = str_dup(parent->name);
    clone->short_descr  = str_dup(parent->short_descr);
    clone->description  = str_dup(parent->description);
    clone->item_type    = parent->item_type;
    clone->extra_flags  = parent->extra_flags;
    if(IS_SET(clone->extra_flags,ITEM_FLAGS2) )
    clone->extra_flags2 = parent->extra_flags2;
    clone->wear_flags   = parent->wear_flags;
    clone->weight       = parent->weight;
    clone->cost         = parent->cost;
    clone->level        = parent->level;
    clone->condition    = parent->condition;
    clone->material     = parent->material;
    clone->timer        = parent->timer;
    /* Copies, never the parent's own: extracting the two freed one
       string twice (OSET ACTION gives an object a string of its own). */
    if (parent->action_to_room != NULL)
    clone->action_to_room = str_dup(parent->action_to_room);
    if (parent->action_to_char != NULL)
    clone->action_to_char = str_dup(parent->action_to_char);
    for (i = 0;  i < 5; i ++)
	clone->value[i] = parent->value[i];
    for (i = 0;  i < 4; i ++)
	clone->armor_lost[i] = parent->armor_lost[i];

    /* affects */
    clone->enchanted    = parent->enchanted;

    for (paf = parent->affected; paf != NULL; paf = paf->next)
	affect_to_obj(clone,paf);

}


/*
 * Clear a new character.
 */
void clear_char( CHAR_DATA *ch )
{
    static CHAR_DATA ch_zero;
    int i;

    *ch                         = ch_zero;
    ch->mem_magic               = MEM_ALIVE_CHAR;   /* recycle.c */
    ch->name                    = &str_empty[0];
    ch->short_descr             = &str_empty[0];
    ch->long_descr              = &str_empty[0];
    ch->description             = &str_empty[0];
    ch->rreply			= &str_empty[0];
    ch->prompt			= &str_empty[0];
    ch->logon                   = current_time;
    ch->last_note               = 0;
    ch->last_note_seq           = NOTE_SEQ_ALL;
    ch->lines                   = PAGELEN;
    for (i = 0; i < 4; i++)
	ch->armor[i]            = 100;
    ch->comm                    = 0;
    ch->ridden                  = false;
    ch->position                = POS_STANDING;
    ch->practice                = 0;
    ch->hit                     = 20;
    ch->max_hit                 = 20;
    ch->mana                    = 100;
    ch->max_mana                = 100;
    ch->move                    = 100;
    ch->max_move                = 100;
    for (i = 0; i < MAX_STATS; i ++)
    {
	ch->perm_stat[i] = 13;
	ch->mod_stat[i] = 0;
    }
    return;
}


/*
 * Free a character.
 */
void free_char( CHAR_DATA *ch )
{
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    AFFECT_DATA *paf;
    AFFECT_DATA *paf_next;
    int i;

    if ( char_data_released( ch ) )
    {
        bug( "Free_char: freed twice.", 0 );
        return;
    }

    if (IS_NPC(ch))
        mobile_count--;

    /* A descriptor's last-sent character is compared by address only, but
       is never left pointing at freed memory: a character can be freed
       without extract_char (a copy loaded at the name prompt). */
    {
        DESCRIPTOR_DATA *d;

        for ( d = descriptor_list; d != NULL; d = d->next )
            if ( d->gmcp_last_character == ch )
                d->gmcp_last_character = NULL;
    }

    /* A character loaded and never entered -- a wrong password, a dropped
       connection at the prompt, the copy a link-dead reconnect replaces --
       still holds the stash and the pet its file gave it. Both were left
       registered in the world for good, every time somebody typed the
       name. A quit has already taken both. */
    if ( !IS_NPC(ch) && ch->pcdata != NULL )
    {
        if ( ch->pet != NULL && ch->pet->in_room == NULL )
            nuke_pets( ch );
        stash_extract( ch );
    }
 
    for ( obj = ch->carrying; obj != NULL; obj = obj_next )
    {
        obj_next = obj->next_content;
/* A player's things leave quietly at a quit (extract_obj_player). */
        if (IS_NPC(ch))
          extract_obj( obj );
        else
          extract_obj_player( obj );
    }
 
    for ( paf = ch->affected; paf != NULL; paf = paf_next )
    {
        paf_next = paf->next;
        affect_remove( ch, paf );
    }

    /* A mobile's hates, a note left unsent and a creation left part way
       were never freed with their character (review, Dec 4, 2026). */
    remove_all_hates( ch );
    if ( ch->pnote != NULL )
        note_discard( ch );
    if ( ch->gen_data != NULL )
    {
        free_mem( ch->gen_data, sizeof(*ch->gen_data) );
        ch->gen_data = NULL;
    }
 
    /* Named for the quarantine while the name is still readable: a stale
       pointer found later is reported by this label (recycle.c). */
    recycle_label_char( ch );
    free_string( ch->name               );
    free_string( ch->short_descr        );
    free_string( ch->long_descr         );
    free_string( ch->description        );
    free_string( ch->rreply		);
 
    if ( ch->pcdata != NULL )
    {
        free_string( ch->pcdata->pwd            );
        free_string( ch->pcdata->bamfin         );
        free_string( ch->pcdata->bamfout        );
        free_string( ch->pcdata->trans          );
        free_string( ch->pcdata->arrive         );
        free_string( ch->pcdata->depart         );
        free_string( ch->pcdata->title          );
        free_string( ch->pcdata->psionic_grant_spec );
        free_string( ch->pcdata->psionic_known  );
        free_string( ch->pcdata->changes_seen   );
        free_string( ch->pcdata->fixes_done     );
        free_string( ch->pcdata->black_market_bought );
        achievement_free( ch );
        diary_free( ch );
        encounter_free( ch );
        for ( i = 0; i < TELL_HISTORY_LINES; i++ )
        {
            if ( ch->pcdata->tell_history[i] != NULL )
            {
                free_string( ch->pcdata->tell_history[i] );
                ch->pcdata->tell_history[i] = NULL;
            }
        }
        ch->pcdata->tell_history_next = 0;
        ch->pcdata->tell_history_held = 0;
        free_string( ch->pcdata->stash_links    );
        free_string( ch->pcdata->stash_offers   );
        free_string( ch->pcdata->stash_blocks   );
        free_string( ch->pcdata->list_remorts   );
        free_string( ch->pcdata->afk_msg        );
        free_string( ch->pcdata->ignore         );
        for ( i = 0; i < MAX_ALIASES; i++ )
        {
            free_string( ch->pcdata->alias[i].first  );
            free_string( ch->pcdata->alias[i].second );
        }
    }

    free_string(ch->prompt);

    /* Freed, with its pcdata, at the top of the next pass (recycle.c). */
    char_data_release( ch );
    return;
}
 
 
 
/*
 * Get an extra description from a list.
 */
char *get_extra_descr( const char *name, EXTRA_DESCR_DATA *ed )
{
    for ( ; ed != NULL; ed = ed->next )
    {
        if ( is_name( name, ed->keyword ) )
            return ed->description;
    }
    return NULL;
}
 
 
 
/*
 * Translates mob virtual number to its mob index struct.
 * Hash table lookup.
 */
MOB_INDEX_DATA *get_mob_index( int vnum )
{
    MOB_INDEX_DATA *pMobIndex;

    /* vnum % MAX_KEY_HASH is negative for a negative vnum, and indexes
       before the table. is_number() accepts a leading minus, so a typed
       "-5" reached here from MSHOW, OSHOW and PLACE (2026-10-11). */
    if ( vnum < 0 )
        return NULL;
 
    for ( pMobIndex  = mob_index_hash[vnum % MAX_KEY_HASH];
          pMobIndex != NULL;
	  pMobIndex  = pMobIndex->next )
    {
        if ( pMobIndex->vnum == vnum )
            return pMobIndex;
    }
 
    if ( fBootDb )
    {
        bug( "Get_mob_index: bad vnum %d.", vnum );
        exit( 1 );
    }
 
    return NULL;
}
 
 
 
/*
 * Translates mob virtual number to its obj index struct.
 * Hash table lookup.
 */
OBJ_INDEX_DATA *get_obj_index( int vnum )
{
    OBJ_INDEX_DATA *pObjIndex;

    /* vnum % MAX_KEY_HASH is negative for a negative vnum, and indexes
       before the table. is_number() accepts a leading minus, so a typed
       "-5" reached here from MSHOW, OSHOW and PLACE (2026-10-11). */
    if ( vnum < 0 )
        return NULL;
 
    for ( pObjIndex  = obj_index_hash[vnum % MAX_KEY_HASH];
          pObjIndex != NULL;
          pObjIndex  = pObjIndex->next )
    {
        if ( pObjIndex->vnum == vnum )
            return pObjIndex;
    }
 
    if ( fBootDb )
    {
        bug( "Get_obj_index: bad vnum %d.", vnum );
        exit( 1 );
    }
 
    return NULL;
}
 
 
 
/*
 * Translates mob virtual number to its room index struct.
 * Hash table lookup.
 */
ROOM_INDEX_DATA *get_room_index( int vnum )
{
    ROOM_INDEX_DATA *pRoomIndex;

    /* vnum % MAX_KEY_HASH is negative for a negative vnum, and indexes
       before the table. is_number() accepts a leading minus, so a typed
       "-5" reached here from MSHOW, OSHOW and PLACE (2026-10-11). */
    if ( vnum < 0 )
        return NULL;
 
    for ( pRoomIndex  = room_index_hash[vnum % MAX_KEY_HASH];
          pRoomIndex != NULL;
          pRoomIndex  = pRoomIndex->next )
    {
        if ( pRoomIndex->vnum == vnum )
            return pRoomIndex;
    }
 
    if ( fBootDb )
    {
        bug( "Get_room_index: bad vnum %d.", vnum );
        exit( 1 );
    }
 
    return NULL;
}
 
 
 
/*
 * Read a letter from a file.
 */
char fread_letter( FILE *fp )
{
    char c;
 
    do
    {
	c = (char)(getc( fp ));
    }
    while ( isspace(c) );
 
    return c;
}
 
 
 
/*
 * Read a number from a file.
 */
/*
 * A number that is not one. In an area file at boot that is fatal, as it
 * always was: the world must load whole or not at all. While a player file
 * is read (load_char_obj arms fread_player_trap) it abandons that one file
 * instead -- one malformed number in one character's file used to exit the
 * game at that player's name prompt, and every reconnect retried it
 * (modernization review, 2026-11-09). The login is refused and the file is
 * never written over (pcdata->load_failed).
 */
jmp_buf *fread_player_trap = NULL;
/* Armed while objects are read aside from a corpse or a snapshot
   (save.c, read_objects_aside): a malformed value there makes that one
   file unreadable -- a corpse renamed .unreadable, a restore refused --
   never the game's end, at boot or from a staff command (review,
   2026-11-12). Only fread_malformed answers to it: a damaged record that
   fread_obj_refuse would refuse a player for keeps its old, trapless
   handling here. */
jmp_buf *fread_aside_trap = NULL;

static void fread_malformed( const char *what )
{
    bug( what, 0 );
    if ( fread_player_trap != NULL )
        longjmp( *fread_player_trap, 1 );
    if ( fread_aside_trap != NULL )
        longjmp( *fread_aside_trap, 1 );
    exit( 1 );
}

/* A string read after boot is str_dup'd, and alloc_mem's largest block
   is 32768-64 (rgSizeList): a longer one in a player or corpse file
   aborted the game there, past the load traps above. Malformed instead,
   so the traps answer it (review, Dec 4, 2026). */
static char *fread_string_dup( const char *text )
{
    if ( strlen( text ) + 1u > (size_t) ( 32768 - 64 ) )
    {
        fread_malformed( "Fread_string: a string too long to keep." );
        return &str_empty[0];
    }
    return str_dup( text );
}

/*
 * The digits of a number, checked as they are read (review of d19b0e92,
 * 2026-11-12). The readers used to accumulate `number * 10 + digit` in an
 * int with no check, so a record #4295367296 overflowed -- undefined
 * behaviour -- and wrapped to 400000, inside every range check after it,
 * and loaded as somebody else's number. Now a number past its type's
 * range is malformed like any other: at boot it stops the game with the
 * file and line (bug), in a player file it refuses that character
 * (fread_player_trap). Every digit is still read, so nothing of the
 * number is left for the next read.
 */
static char fread_digits( FILE *fp, char c, unsigned long limit, unsigned long *mag,
                          bool *over )
{
    *mag = 0;
    *over = false;
    while ( isdigit(c) )
    {
        if ( !*over && !digit_append( mag, c - '0', limit ) )
            *over = true;
        c = (char)(getc( fp ));
    }
    return c;
}

/* The sign put back: -(mag) without ever negating the type's minimum's
   magnitude in a signed type. mag is no more than the limit it was read
   against. */
static long fread_signed( unsigned long mag, bool sign )
{
    if ( !sign || mag == 0 )
        return (long) mag;
    return -(long) ( mag - 1UL ) - 1L;
}

int fread_number( FILE *fp )
{
    unsigned long mag;
    bool sign, over;
    int number, rest;
    char c;
 
    do
    {
	c = (char)(getc( fp ));
    }
    while ( isspace(c) );
 
    sign   = false;
    if ( c == '+' )
    {
        c = (char)(getc( fp ));
    }
    else if ( c == '-' )
    {
        sign = true;
        c = (char)(getc( fp ));
    }
 
    if ( !isdigit(c) )
        fread_malformed( "Fread_number: bad format." );
 
    c = fread_digits( fp, c, sign ? (unsigned long) INT_MAX + 1UL : (unsigned long) INT_MAX,
                      &mag, &over );
    if ( over )
        fread_malformed( "Fread_number: number out of range." );
    number = (int) fread_signed( mag, sign );
 
    if ( c == '|' )
    {
        rest = fread_number( fp );
        if ( !int_add_checked( number, rest, &number ) )
            fread_malformed( "Fread_number: number out of range." );
    }
    else if ( c != ' ' )
        ungetc( c, fp );
 
    return number;
}

/*
 * Read a long from a file.
 */
long fread_long( FILE *fp )
{
    unsigned long mag;
    bool sign, over;
    char c;
 
    do
    {
	c = (char)(getc( fp ));
    }
    while ( isspace(c) );
 
    sign   = false;
    if ( c == '+' )
    {
        c = (char)(getc( fp ));
    }
    else if ( c == '-' )
    {
        sign = true;
        c = (char)(getc( fp ));
    }
 
    if ( !isdigit(c) )
        fread_malformed( "Fread_number: bad format." );
 
    c = fread_digits( fp, c, sign ? (unsigned long) LONG_MAX + 1UL : (unsigned long) LONG_MAX,
                      &mag, &over );
    if ( over )
        fread_malformed( "Fread_long: number out of range." );
 
    if ( c != ' ' )
       ungetc( c, fp );
 
    return fread_signed( mag, sign );
}


/*
 * Flags: letters (flag_convert) or digits, joined by '|'. The letters are
 * read as they always were; the digits and the sum are checked against
 * int's range, like fread_number's, since the result is an int.
 */
long fread_flag( FILE *fp)
{
    long long wide;
    int number;
    char c;
 
    do
    {
        c = (char)(getc(fp));
    }
    while ( isspace(c));
 
    number = 0;
 
    if (!isdigit(c))
    {
        while (('A' <= c && c <= 'Z') || ('a' <= c && c <= 'z'))
        {
            /* Bit arithmetic, as it always was: 'f' is bit 31, the sign
               bit of an int, and a letter past it has no bit in one. */
            number = (int) ( (unsigned int) number
                             + (unsigned int) flag_convert(c) );
            c = (char)(getc(fp));
        }
    }
 
    while (isdigit(c))
    {
        wide = (long long) number * 10 + ( c - '0' );
        if ( wide > INT_MAX || wide < INT_MIN )
        {
            while ( isdigit(c) )
                c = (char)(getc(fp));
            fread_malformed( "Fread_flag: number out of range." );
        }
        number = (int) wide;
        c = (char)(getc(fp));
    }
 
    if (c == '|')
    {
        wide = (long long) number + fread_flag(fp);
        if ( wide > INT_MAX || wide < INT_MIN )
            fread_malformed( "Fread_flag: number out of range." );
        number = (int) wide;
    }
 
    else if  ( c != ' ')
        ungetc(c,fp);
 
    return number;
}
 
long flag_convert(char letter )
{
    long bitsum = 0;
    char i;
 
    if ('A' <= letter && letter <= 'Z') 
    {
        bitsum = 1;
        for (i = letter; i > 'A'; i--)
            bitsum *= 2;
    }
    else if ('a' <= letter && letter <= 'z')
    {
        bitsum = 67108864; /* 2^26 */
        for (i = letter; i > 'a'; i --)
            bitsum *= 2;
    }
 
    return bitsum;
}
 
 
 

/*
 * Read and allocate space for a string from a file.
 * These strings are read-only and shared.
 * Strings are hashed:
 *   each string prepended with hash pointer to prev string,
 *   hash code is simply the string length.
 *   this function takes 40% to 50% of boot-up time.
 */
char *fread_string( FILE *fp )
{
    char *plast;
    int c;
 
    plast = top_string + sizeof(char *);
    if ( plast > &string_space[MAX_STRING - MAX_STRING_LENGTH] )
    {
        bug( "Fread_string: MAX_STRING %d exceeded.", MAX_STRING );
        exit( 1 );
    }

    /*
     * Skip blanks.
     * Read first char.
     */
    do
    {
        c = getc( fp );
    }
    while ( isspace(c) );
 
    if ( ( *plast++ = (char)(c) ) == '~' )
        return &str_empty[0];
 
    for ( ;; )
    {
        /*
         * Back off the char type lookup,
         *   it was too dirty for portability.
         *   -- Furey
	 */

        c = getc(fp);
        if (c == EOF)
        {
            /* temp fix */
            bug( "Fread_string: EOF", 0 );
            return str_empty;
            /* exit( 1 ); */
        }

        /* Never past the string space (review, 2026-11-12). The check
           above only promised MAX_STRING_LENGTH of room, and a string
           longer than what was left -- six megabytes in a corpse file --
           was written straight off the end of string_space and took the
           boot down. Room is kept for two bytes and the terminator. */
        if ( plast > &string_space[MAX_STRING - 3] )
        {
            fread_malformed( "Fread_string: a string longer than the string space." );
            return str_empty;
        }

        switch ( *plast = (char)(c) )
        {
        default:
            plast++;
            break;
 
        case '\n':
            plast++;
            *plast++ = '\r';
            break;
 
	case '\r':
            break;
 
        case '~':
            plast++;
            {
                union
                {
                    char *      pc;
                    char        rgc[sizeof(char *)];
                } u1;
                int ic;
                int iHash;
                char *pHash;
                char *pHashPrev;
                char *pString;
 
                plast[-1] = '\0';
                iHash     = (int)(UMIN( MAX_KEY_HASH - 1, plast - 1 - top_string ));
                for ( pHash = string_hash[iHash]; pHash; pHash = pHashPrev )
                {
                    for ( ic = 0; ic < (int)sizeof(char *); ic++ )
                        u1.rgc[ic] = pHash[ic];
                    pHashPrev = u1.pc;
                    pHash    += sizeof(char *);
 
                    if ( top_string[sizeof(char *)] == pHash[0]
                    &&   !strcmp( top_string+sizeof(char *)+1, pHash+1 ) )
                        return pHash;
                }
 
                if ( fBootDb )
                {
                    pString             = top_string;
                    top_string          = plast;
                    u1.pc               = string_hash[iHash];
                    for ( ic = 0; ic < (int)sizeof(char *); ic++ )
                        pString[ic] = u1.rgc[ic];
                    string_hash[iHash]  = pString;
 
		    nAllocString += 1;
                    /* One string's length: the string space is far below INT_MAX. */
                    sAllocString += (int) ( top_string - pString );
                    return pString + sizeof(char *);
                }
                else
                {
                    return fread_string_dup( top_string + sizeof(char *) );
                }
            }
        }
    }
}
 
char *fread_string_eol( FILE *fp )
{
    static bool char_special[256-EOF];
    char *plast;
    int c;
 
    if ( char_special[EOF-EOF] != true )
    {
        char_special[EOF -  EOF] = true;
        char_special['\n' - EOF] = true;
        char_special['\r' - EOF] = true;
    }
 
    plast = top_string + sizeof(char *);
    if ( plast > &string_space[MAX_STRING - MAX_STRING_LENGTH] )
    {
        bug( "Fread_string: MAX_STRING %d exceeded.", MAX_STRING );
        exit( 1 );
    }
 
    /*
     * Skip blanks.
     * Read first char.
     */
    do
    {
        c = getc( fp );
    }
    while ( isspace(c) );

    if ( ( *plast++ = (char) c ) == '\n')
        return &str_empty[0];
 
    for ( ;; )
    {
        c = getc(fp);
        if (c == EOF)
            fread_malformed( "Fread_string_eol  EOF" );

        /* Never past the string space, as fread_string. */
        if ( plast > &string_space[MAX_STRING - 2] )
        {
            fread_malformed( "Fread_string_eol: a line longer than the string space." );
            return str_empty;
        }

        *plast++ = (char) c;
        if ( !char_special[ c - EOF ] )
            continue;
 
        switch ( plast[-1] )
        {
        default:
            break;

        case '\n':  case '\r':
            {
                union
                {
                    char *      pc;
                    char        rgc[sizeof(char *)];
                } u1;
                int ic;
                int iHash;
                char *pHash;
                char *pHashPrev;
                char *pString;
 
                plast[-1] = '\0';
                iHash     = (int)(UMIN( MAX_KEY_HASH - 1, plast - 1 - top_string ));
                for ( pHash = string_hash[iHash]; pHash; pHash = pHashPrev )
                {
                    for ( ic = 0; ic < (int)sizeof(char *); ic++ )
                        u1.rgc[ic] = pHash[ic];
                    pHashPrev = u1.pc;
                    pHash    += sizeof(char *);
 
                    if ( top_string[sizeof(char *)] == pHash[0]
                    &&   !strcmp( top_string+sizeof(char *)+1, pHash+1 ) )
                        return pHash;
                }
 
                if ( fBootDb )
                {
                    pString             = top_string;
                    top_string          = plast;
                    u1.pc               = string_hash[iHash];
                    for ( ic = 0; ic < (int)sizeof(char *); ic++ )
                        pString[ic] = u1.rgc[ic];
                    string_hash[iHash]  = pString;
 
                    nAllocString += 1;
                    /* One string's length: the string space is far below INT_MAX. */
                    sAllocString += (int) ( top_string - pString );
                    return pString + sizeof(char *);
		}
                else
                {
                    return fread_string_dup( top_string + sizeof(char *) );
                }
            }
        }
    }
}
 
 
 
/*
 * Read to end of line (for comments).
 */
void fread_to_eol( FILE *fp )
{
    int c;
 
    do
    {
        c = getc( fp );
    }
    while ( c != '\n' && c != '\r' && c != EOF );

    if ( c == EOF )
        return;

    do
    {
        c = getc( fp );
    }
    while ( c == '\n' || c == '\r' );

    if ( c != EOF )
        ungetc( c, fp );
    return;
}
 
 
 
/*
 * Read one word (into static buffer).
 */
char *fread_word( FILE *fp )
{
    static char word[MAX_INPUT_LENGTH];
    char *pword;
    int cEnd;
    int c;
 
    do
    {
        cEnd = getc( fp );
    }
    while ( cEnd != EOF && isspace( (unsigned char)cEnd ) );

    if ( cEnd == EOF )
    {
        word[0] = '\0';
        return word;
    }

    if ( cEnd == '\'' || cEnd == '"' )
    {
        pword   = word;
    }
    else
    {
        word[0] = (char) cEnd;
        pword   = word+1;
        cEnd    = ' ';
    }

    for ( ; pword < word + MAX_INPUT_LENGTH; pword++ )
    {
        c = getc( fp );
        if ( c == EOF )
        {
            *pword = '\0';
            return word;
        }
        *pword = (char)c;
        if ( cEnd == ' ' ? isspace((unsigned char)c) : c == cEnd )
        {
            if ( cEnd == ' ' )
                ungetc( c, fp );
            *pword = '\0';
            return word;
        }
    }
 
    bug( "Fread_word: word too long.", 0 );
    /* Recover: drain the rest of the oversized token instead of crashing */
    while ( TRUE )
    {
        c = getc( fp );
        if ( c == EOF || ( cEnd == ' ' ? isspace(c) : c == cEnd ) )
            break;
    }
    word[0] = '\0';
    return word;
}
 

 
/*
 * AddressSanitizer gets every request at its exact size, so a write past
 * the end of one is reported; an ordinary build keeps the size class's
 * slack, exactly as the pool always gave it.
 */
#if defined(__SANITIZE_ADDRESS__)
#define TOC_EXACT_ALLOC 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TOC_EXACT_ALLOC 1
#endif
#endif

/*
 * Allocate some ordinary memory,
 *   with the expectation of freeing it someday.
 * Zeroed, from the system allocator: the pool that handed a freed block to
 * the next caller hid every use after free and double free from ASan.
 */
void *alloc_mem( int sMem )
{
    void *pMem;
    size_t size;
    int iList;

    for ( iList = 0; iList < MAX_MEM_LIST; iList++ )
    {
        if ( sMem <= rgSizeList[iList] )
            break;
    }

    if ( iList == MAX_MEM_LIST )
    {
        bug( "Alloc_mem: size %d too large.", sMem );
        bug( "Most likely caused by an infinite loop somewhere.", 0);
/*	exit( 1 );*/
        abort();
    }

#if defined(TOC_EXACT_ALLOC)
    size = sMem > 0 ? (size_t) sMem : 1;
#else
    size = (size_t) rgSizeList[iList];
#endif
    if ( ( pMem = calloc( 1, size ) ) == NULL )
    {
        perror( "Alloc_mem" );
        exit( 1 );
    }

    return pMem;
}



/*
 * Free some memory.
 * Permanent memory is never freed: a block alloc_perm gave out -- a
 * prototype's affect, an exit read at boot -- is left where it is.
 */
void free_mem( void *pMem, int sMem )
{
    int iList;

    for ( iList = 0; iList < MAX_MEM_LIST; iList++ )
    {
        if ( sMem <= rgSizeList[iList] )
            break;
    }

    if ( iList == MAX_MEM_LIST )
    {
        bug( "Free_mem: size %d too large.", sMem );
        exit( 1 );
    }

    if ( pMem == NULL || is_perm_memory( pMem ) )
        return;

    free( pMem );
    return;
}



/*
 * The blocks alloc_perm has carved, in address order, so free_mem can tell
 * permanent memory from the system allocator's. A few hundred at most.
 * Kept and searched as integers (memrange.c): comparing an ordinary heap
 * pointer with a block's bounds is undefined in C -- they are different
 * objects -- and ASan's pointer-compare check reports it (review,
 * 2026-11-12). An interior pointer counts; one past a block's end does not.
 */
static MEM_BLOCK_SET    perm_blocks = { NULL, 0, 0, MAX_PERM_BLOCK };

static void perm_block_note( char *block )
{
    if ( !mem_block_set_add( &perm_blocks, block ) )
    {
        perror( "Alloc_perm" );
        exit( 1 );
    }
}

bool is_perm_memory( const void *pMem )
{
    return mem_block_set_has( &perm_blocks, pMem );
}

/*
 * Whether a string lies in the boot string space, which nothing frees. As
 * integers, for the same reason: the string asked about is usually a heap
 * string, a different object from string_space.
 */
static bool in_string_space( const char *str )
{
    return string_space != NULL
        && mem_addr_in( str, string_space, (size_t) ( top_string - string_space ) );
}
 
 
 
/*
 * Allocate some permanent memory.
 * Permanent memory is never freed,
 *   pointers into it may be copied safely.
 */
/* The block alloc_perm is carving and how far into it. At file scope only
   so the fuzz build's rewind (TOC_FUZZ, below) can reach them. */
static char *pMemPerm;
static int iMemPerm;

void *alloc_perm( int sMem )
{
    void *pMem;
 
    {
        size_t aligned = (size_t) sMem;

        while ( aligned % sizeof(long) != 0 )
            aligned++;

        sMem = ( aligned > (size_t) INT_MAX ) ? INT_MAX : (int) aligned;
    }
    if ( sMem > MAX_PERM_BLOCK )
    {
        bug( "Alloc_perm: %d too large.", sMem );
        exit( 1 );
    }
 
    if ( pMemPerm == NULL || iMemPerm + sMem > MAX_PERM_BLOCK )
    {
        iMemPerm = 0;
        if ( ( pMemPerm = calloc( 1, MAX_PERM_BLOCK ) ) == NULL )
        {
            perror( "Alloc_perm" );
            exit( 1 );
        }
        perm_block_note( pMemPerm );
    }

    pMem        = pMemPerm + iMemPerm;
    iMemPerm   += sMem;
    nAllocPerm += 1;
    sAllocPerm += sMem;
    return pMem;
}
 
 
 
/*
 * Duplicate a string into dynamic memory.
 * Fread_strings are read-only and shared.
 */
char *str_dup( const char *str )
{
    char *str_new;
    size_t len;
    int alloc_len;

    if ( str == NULL || str[0] == '\0' )
        return &str_empty[0];

    len = strlen(str) + 1;
    alloc_len = ( len > (size_t) INT_MAX ) ? INT_MAX : (int) len;

    if ( in_string_space( str ) )
    {
        str_new = alloc_mem( alloc_len );
        toc_strlcpy( str_new, str, (size_t)alloc_len );
        return str_new;
    }

    str_new = alloc_mem( alloc_len );
    toc_strlcpy( str_new, str, (size_t)alloc_len );
    return str_new;
}
 
 
 
/*
 * A copy of `str' that nothing will ever free, for a prototype made after
 * boot. create_object and create_mobile give each instance its prototype's
 * strings by pointer, and extracting the instance frees them -- harmless
 * for a prototype read at boot, whose strings live in string_space, which
 * free_string leaves alone, and fatal for one built in game with str_dup:
 * the first object purged freed its prototype's name. This puts the copy
 * where fread_string puts boot strings.
 */
char *str_perm( const char *str )
{
    size_t len;
    char *pString;

    if ( str == NULL || str[0] == '\0' )
        return &str_empty[0];

    /* Already permanent: the same string, reached through string_space
       (one object, so the subtraction is defined) rather than a cast. */
    if ( in_string_space( str ) )
        return string_space + ( str - string_space );

    len = strlen( str ) + 1;
    /* As an offset: top_string + len could point past the array. */
    if ( len > (size_t) ( &string_space[MAX_STRING - MAX_STRING_LENGTH] - top_string ) )
    {
        bug( "Str_perm: string space is full (MAX_STRING %d).", MAX_STRING );
        return &str_empty[0];
    }

    pString     = top_string;
    memcpy( pString, str, len );
    top_string += len;
    nAllocString += 1;
    sAllocString += (int) len;
    return pString;
}


/*
 * Free a string.
 * Null is legal here to simplify callers.
 * Read-only shared strings are not touched.
 */
void free_string( char *pstr )
{
    size_t len;
    int alloc_len;

    if ( pstr == NULL
    ||   pstr == &str_empty[0]
    ||   in_string_space( pstr ) )
        return;

    len = strlen(pstr) + 1;
    alloc_len = ( len > (size_t) INT_MAX ) ? INT_MAX : (int) len;
    free_mem( pstr, alloc_len );
    return;
}

 
 
void do_areas( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    AREA_DATA *pArea1;
    AREA_DATA *pArea2;
    int iArea;
    int iAreaHalf;

    feature_used( ch, FEAT_AREAS );
    if ( argument[0] != '\0' )
    {
        char arg1[MAX_INPUT_LENGTH];
        char arg2[MAX_INPUT_LENGTH];
        char arg3[MAX_INPUT_LENGTH];
        char *dash;
        int min_lvl = 0;
        int max_lvl = 0;
        int count = 0;
        AREA_DATA *matches[512];
        AREA_DATA *pArea;

        argument = one_argument( argument, arg1 );
        argument = one_argument( argument, arg2 );
        one_argument( argument, arg3 );

        /* Accept 'areas 10', 'areas 10 20', 'areas 10 to 20', or 'areas 10-20'. */
        if ( ( dash = strchr( arg1, '-' ) ) != NULL && dash != arg1 && dash[1] != '\0' && arg2[0] == '\0' )
        {
            *dash = '\0';
            if ( !parse_int( arg1, 0, MAX_LEVEL, &min_lvl )
            ||   !parse_int( dash + 1, 0, MAX_LEVEL, &max_lvl ) )
            {
                send_to_char( "Syntax: areas   or   areas <level>   or   areas <min> <max> (e.g. areas 10 20)\n\r", ch );
                return;
            }
        }
        else if ( parse_int( arg1, 0, MAX_LEVEL, &min_lvl ) )
        {
            if ( arg2[0] == '\0' )
            {
                max_lvl = min_lvl;
            }
            else if ( !str_cmp( arg2, "to" ) && arg3[0] != '\0' )
            {
                if ( !parse_int( arg3, 0, MAX_LEVEL, &max_lvl ) )
                {
                    send_to_char( "Syntax: areas   or   areas <level>   or   areas <min> <max> (e.g. areas 10 20)\n\r", ch );
                    return;
                }
            }
            else if ( !parse_int( arg2, 0, MAX_LEVEL, &max_lvl ) )
            {
                send_to_char( "Syntax: areas   or   areas <level>   or   areas <min> <max> (e.g. areas 10 20)\n\r", ch );
                return;
            }
        }
        else
        {
            send_to_char( "Syntax: areas   or   areas <level>   or   areas <min> <max> (e.g. areas 10 20)\n\r", ch );
            return;
        }

        if ( min_lvl > max_lvl )
        {
            int tmp = min_lvl;
            min_lvl = max_lvl;
            max_lvl = tmp;
        }

        for ( pArea = area_first; pArea != NULL && count < 512; pArea = pArea->next )
        {
            int low = 0;
            int high = 0;

            if ( walkto_area_level_range( pArea, &low, &high )
            &&   high >= min_lvl && low <= max_lvl )
            {
                matches[count++] = pArea;
            }
        }

        if ( count == 0 )
        {
            snprintf( buf, sizeof(buf),
                      "No areas match levels %d to %d.  Try HUNTING %d for suggestions.\n\r",
                      min_lvl, max_lvl, min_lvl );
            send_to_char( buf, ch );
            return;
        }

        if ( min_lvl == max_lvl )
            snprintf( buf, sizeof(buf), "Areas covering level %d:\n\r", min_lvl );
        else
            snprintf( buf, sizeof(buf), "Areas covering levels %d to %d:\n\r", min_lvl, max_lvl );
        send_to_char( buf, ch );

        iAreaHalf = ( count + 1 ) / 2;
        for ( iArea = 0; iArea < iAreaHalf; iArea++ )
        {
            pArea1 = matches[iArea];
            pArea2 = ( iArea + iAreaHalf < count ) ? matches[iArea + iAreaHalf] : NULL;
            snprintf( buf, sizeof(buf), "%-39s%-39s\n\r",
                      area_shown_name( pArea1->name ),
                      pArea2 != NULL ? area_shown_name( pArea2->name ) : "" );
            send_to_char( buf, ch );
        }
        return;
    }

    iAreaHalf = (top_area + 1) / 2;
    pArea1    = area_first;
    pArea2    = area_first;
    for ( iArea = 0; iArea < iAreaHalf; iArea++ )
        pArea2 = pArea2->next;

    for ( iArea = 0; iArea < iAreaHalf; iArea++ )
    {
        snprintf(buf, sizeof(buf), "%-39s%-39s\n\r",
            area_shown_name( pArea1->name ), (pArea2 != NULL) ? area_shown_name( pArea2->name ) : "" );
        send_to_char( buf, ch );
        pArea1 = pArea1->next;
        if ( pArea2 != NULL )
            pArea2 = pArea2->next;
    }

    return;
}
 
 
 
void do_memory( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    char buf[MAX_STRING_LENGTH];
 
    snprintf(buf, sizeof(buf), "Affects %5d\n\r", top_affect    ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Areas   %5d\n\r", top_area      ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "ExDes   %5d\n\r", top_ed        ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Exits   %5d\n\r", top_exit      ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Helps   %5d\n\r", top_help      ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Socials %5d\n\r", social_count  ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Mobs    %5d(%d new format)\n\r", top_mob_index,newmobs ); 
    send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "(in use)%5d\n\r", mobile_count  ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Objs    %5d(%d new format)\n\r", top_obj_index,newobjs ); 
    send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Resets  %5d\n\r", top_reset     ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Rooms   %5d\n\r", top_room      ); send_to_char( buf, ch );
    snprintf(buf, sizeof(buf), "Shops   %5d\n\r", top_shop      ); send_to_char( buf, ch );
 
    snprintf(buf, sizeof(buf), "Strings %5d strings of %7d bytes (max %d).\n\r",
        nAllocString, sAllocString, MAX_STRING );
    send_to_char( buf, ch );

    snprintf(buf, sizeof(buf), "Perms   %5d blocks  of %7d bytes.\n\r",
        nAllocPerm, sAllocPerm );
    send_to_char( buf, ch );
 
    return;
}
 
 
 
 
 
 
/*
 * Stick a little fuzz on a number.
 */
int number_fuzzy( int number )
{
    switch ( number_bits( 2 ) )
    {
    case 0:  number -= 1; break;
    case 3:  number += 1; break;
    }
 
    return UMAX( 1, number );
}
 
 
 
/*
 * Generate a random number.
 */
int number_range( int from, int to )
{
    int power;
    int number;
 
    if (from == 0 && to == 0)
        return 0;
 
    if ( ( to = to - from + 1 ) <= 1 )
        return from;
 
    for ( power = 2; power < to; power <<= 1 )
        ;

    while ( ( number = number_mm() & (power -1 ) ) >= to )
        ;
 
    return from + number;
}
 
 
 
/*
 * Generate a percentile roll.
 */
int number_percent( void )
{
    int percent;
 
    while ( (percent = number_mm() & (128-1) ) > 99 )
        ;
 
    return 1 + percent;
}
 
 
 
/*
 * Generate a random door.
 */
int number_door( void )
{
    int door;
 
    /* Ten directions, so four bits and a retry above 9. It was & 7,
       which never chose southeast or southwest: FLEE and wimpy from a
       room whose only ways out were those said PANIC every time. */
    while ( ( door = number_mm() & 15 ) > 9 )
        ;
 
    return door;
}
 
int number_bits( int width )
{
    return number_mm( ) & ( ( 1 << width ) - 1 );
}
 
 
 
 
/*
 * I've gotten too many bad reports on OS-supplied random number generators.
 * This is the Mitchell-Moore algorithm from Knuth Volume II.
 * Best to leave the constants alone unless you've read Knuth.
 * -- Furey
 */
static  int     rgiState[2+55];
 
void init_mm(void)
{
    int *piState;
    int iState;
 
    piState     = &rgiState[2];
 
    piState[-2] = 55 - 55;
    piState[-1] = 55 - 24;
 
    piState[0]  = ((int) current_time) & ((1 << 30) - 1);
    piState[1]  = 1;
    for ( iState = 2; iState < 55; iState++ )
    {
        piState[iState] = (piState[iState-1] + piState[iState-2])
                        & ((1 << 30) - 1);
    }
    return;
}
 
 
 
int number_mm( void )
{
    int *piState;
    int iState1;
    int iState2;
    int iRand;
 
    piState             = &rgiState[2];
    iState1             = piState[-2];
    iState2             = piState[-1];
    iRand               = (piState[iState1] + piState[iState2])
                        & ((1 << 30) - 1);
    piState[iState1]    = iRand;
    if ( ++iState1 == 55 )
        iState1 = 0;
    if ( ++iState2 == 55 )
        iState2 = 0;
    piState[-2]         = iState1;
    piState[-1]         = iState2;
    return iRand >> 6;
}
 
 
/*
 * Roll some dice.
 */
int dice( int number, int size )
{
    int idice;
    int sum;
 
    switch ( size )
    {
    case 0: return 0;
    case 1: return number;
    }
 
    for ( idice = 0, sum = 0; idice < number; idice++ )
        sum += number_range( 1, size );
 
    return sum;
}
 
 
 
/*
 * Simple linear interpolation.
 */
int interpolate( int level, int value_00, int value_32 )
{
    return value_00 + level * (value_32 - value_00) / 32;
}
 
 
 
/*
 * Removes the tildes from a string.
 * Used for player-entered strings that go into disk files.
 */
void smash_tilde( char *str )
{
    for ( ; *str != '\0'; str++ )
    {
        if ( *str == '~' )
            *str = '-';
    }
 
    return;
}
 
 
 
/*
 * Compare strings, case insensitive.
 * Return true if different
 *   (compatibility with historical functions).
 */
bool str_cmp( const char *astr, const char *bstr )
{
    if ( astr == NULL )
    {
        bug( "Str_cmp: null astr.", 0 );
        return true;
    }
 
    if ( bstr == NULL )
    {
        bug( "Str_cmp: null bstr.", 0 );
        return true;
    }
 
    for ( ; *astr || *bstr; astr++, bstr++ )
    {
        if ( LOWER(*astr) != LOWER(*bstr) )
            return true;
    }
 
    return false;
}
 
 
 
/*
 * Compare strings, case insensitive, for prefix matching.
 * Return true if astr not a prefix of bstr
 *   (compatibility with historical functions).
 */
bool str_prefix( const char *astr, const char *bstr )
{
    if ( astr == NULL )
    {
        bug( "Strn_cmp: null astr.", 0 );
        return true;
    }
 
    if ( bstr == NULL )
    {
        bug( "Strn_cmp: null bstr.", 0 );
        return true;
    }
 
    for ( ; *astr; astr++, bstr++ )
    {
        if ( LOWER(*astr) != LOWER(*bstr) )
            return true;
    }
 
    return false;
}
 
 
 
/* Extra string comparison added to count up the occurances of one string
   inside another - Rico 11/10/98 */
int str_counter(const char *astr, const char *bstr)
{
    int sstr1;
    int sstr2;
    int ichar;
    char c0;
    int count;

    if ( ( c0 = LOWER(astr[0]) ) == '\0' )
        return 0;

    sstr1 = (int) strlen(astr);
    sstr2 = (int) strlen(bstr);

    count = 0;

    for ( ichar = 0; ichar <= sstr2 - sstr1; ichar++ )
    {
        if ( c0 == LOWER(bstr[ichar]) && !str_prefix( astr, bstr + ichar ) )
            count++;
    }

    return count;
}


/*
 * Compare strings, case insensitive, for match anywhere.
 * Returns true is astr not part of bstr.
 *   (compatibility with historical functions).
 */
bool str_infix( const char *astr, const char *bstr )
{
    int sstr1;
    int sstr2;
    int ichar;
    char c0;
 
    if ( ( c0 = LOWER(astr[0]) ) == '\0' )
	return false;
 
    sstr1 = (int) strlen(astr);
    sstr2 = (int) strlen(bstr);
 
    for ( ichar = 0; ichar <= sstr2 - sstr1; ichar++ )
    {
        if ( c0 == LOWER(bstr[ichar]) && !str_prefix( astr, bstr + ichar ) )
            return false;
    }
 
    return true;
}
 
 
 
/*
 * Compare strings, case insensitive, for suffix matching.
 * Return true if astr not a suffix of bstr
 *   (compatibility with historical functions).
 */
bool str_suffix( const char *astr, const char *bstr )
{
    int sstr1;
    int sstr2;
 
    sstr1 = (int) strlen(astr);
    sstr2 = (int) strlen(bstr);
    if ( sstr1 <= sstr2 && !str_cmp( astr, bstr + sstr2 - sstr1 ) )
        return false;
    else
        return true;
}
 
 
 
/*
 * Returns an initial-capped string, in one of a ring of static buffers:
 * the copy is good for CAPITALIZE_RING more calls, which is more than any
 * one expression or format needs (two is the most any caller passes). It
 * was a fresh str_dup nobody freed -- a leak at every login, save, file
 * path and display that capitalised a name (fuzzing, 2026-11-12). Every
 * caller uses the result at once or copies it; none keeps the pointer.
 */
#define CAPITALIZE_RING 16
char *capitalize( const char *str )
{
    static char ring[CAPITALIZE_RING][MAX_STRING_LENGTH];
    static int next;
    char *out = ring[next];
    int i;

    next = ( next + 1 ) % CAPITALIZE_RING;
    if ( str == NULL )
        str = "";
    for ( i = 0; str[i] != '\0' && i < MAX_STRING_LENGTH - 1; i++ )
        out[i] = i == 0 ? UPPER( str[i] ) : LOWER( str[i] );
    out[i] = '\0';
    return out;
}
 
 
/*
 * Append a string to a file.
 */
/*
 * A player's report (BUG, TYPO, IDEA, the Oracle's WRONG) onto its file.
 * True only when the line is stored: written, flushed and closed without
 * an error (review, 2026-11-27: an empty line was skipped and a file that
 * would not open was reported only as "Could not open the file!", and the
 * callers said "logged" either way; write and close errors were ignored).
 * Callers say what happened; this says nothing to the player.
 * "report-file" is the tests' fault point (recovery.c).
 */
bool append_file( CHAR_DATA *ch, char *file, char *str )
{
    FILE *fp;
    bool stored = false;

    if ( ch == NULL || IS_NPC(ch) || str == NULL || str[0] == '\0' )
	return false;

    reserve_release();
    if ( recovery_fault( "report-file" ) || ( fp = fopen( file, "a" ) ) == NULL )
        perror( file );
    else
    {
        bool wrote = fprintf( fp, "[%5d] %s: %s\n",
                              ch->in_room ? ch->in_room->vnum : 0, ch->name, str ) > 0
                  && fflush( fp ) == 0 && !ferror( fp );

        stored = fclose( fp ) == 0 && wrote;
        if ( !stored )
            perror( file );
    }

    fpReserve = fopen( NULL_FILE, "r" );
    return stored;
}
 
 

/*
 * Reports a bug.
 */
static bool bug_is_nonfatal_act( const char *str )
{
    if ( str == NULL )
        return false;

    if ( strncmp( str, "Act:", 4 ) == 0 )
        return true;

    return false;
}

void bug( const char *str, int param )
{
    char buf[MAX_STRING_LENGTH];
    FILE *fp;
 
    if ( fpArea != NULL )
    {
        int iLine;
        int iChar;
 
        if ( fpArea == stdin )
        {
            iLine = 0;
        }
        else
        {
	    iChar = (int)(ftell( fpArea ));
            fseek( fpArea, 0, 0 );
            /* EOF ends the count: a file whose last line has no newline
               -- one cut off mid-string -- read past its end for ever
               here, and the boot hung instead of failing (fuzzing,
               2026-11-12; tests/test_fuzz_findings.py). */
            for ( iLine = 0; ftell( fpArea ) < iChar; iLine++ )
            {
                int c;

                while ( ( c = getc( fpArea ) ) != '\n' && c != EOF )
                    ;
                if ( c == EOF )
                    break;
            }
            fseek( fpArea, iChar, 0 );
        }
 
        snprintf( buf, sizeof(buf), "[*****] FILE: %s LINE: %d", strArea, iLine );
        log_string( buf );
 
        if ( !bug_is_nonfatal_act( str )
        &&   ( fp = fopen( "shutdown.txt", "a" ) ) != NULL )
        {
            fprintf( fp, "[*****] %s\n", buf );
            fclose( fp );
        }
    }

    toc_strlcpy( buf, "[*****] BUG: ", sizeof(buf) );
    snprintf( buf + strlen(buf), sizeof(buf) - strlen(buf), str, param );
    /* Which command, whose, and where: a BUG line with none of that was
       a puzzle (playlog.c). Not at boot, where FILE/LINE above says it. */
    if ( fpArea == NULL )
    {
        char context[MAX_INPUT_LENGTH];

        playlog_bug_context( context, sizeof(context) );
        toc_strlcat( buf, context, sizeof(buf) );
        playlog_bug( buf + strlen( "[*****] BUG: " ) );
    }
    log_string( buf );

    return;
}


/*
 * Writes a string to the log.
 */
void log_string( const char *str )
{
    /*
     * The handle is held open rather than reopened per line: log_string runs
     * on every connection, command and bug, and an open/close each time is a
     * synchronous filesystem round trip in the middle of the game loop.
     */
    static FILE *log_fp = NULL;
    static bool  log_tried = FALSE;
    char *strtime;

    strtime                    = ctime( &current_time );
    strtime[strlen(strtime)-1] = '\0';

    /* stderr keeps the journal copy. */
    fprintf( stderr, "%s :: %s\n", strtime, str );

    /*
     * And a file, because the dashboard cannot tail the journal. The game
     * runs from area/, so log/ is a sibling that may not exist yet.
     */
    if ( !log_tried )
    {
        log_tried = TRUE;
        mkdir( "../log", 0750 );
        log_fp = fopen( GAME_LOG_FILE, "a" );
        if ( log_fp != NULL )
            setvbuf( log_fp, NULL, _IOLBF, 0 );
    }

    if ( log_fp != NULL )
    {
        static int since_check = 0;

        /* Line buffered at open, so the newline already flushes it. */
        fprintf( log_fp, "%s :: %s\n", strtime, str );

        /* Kept to its newest half past log_trim_limit() (review,
           2026-11-22): it only ever grew -- 23 MB by Nov 22, two and a half
           a week -- and the state sync commits it whole, and GitHub refuses
           any push holding a file over 100 MB: every player save would have
           stopped reaching GitHub with nothing saying why, the way the full
           disk stopped them that morning. What is cut is in git's history. */
        /* Asked every 256 lines; every line under a test's small limit. */
        if ( ++since_check >= ( log_trim_limit( ) < GAME_LOG_MAX ? 1 : 256 ) )
        {
            long size = ftell( log_fp );

            since_check = 0;
            if ( size > log_trim_limit( ) )
            {
                int cut;

                /* NULL while it is closed: a failed cut says so through
                   bug() and log_string, which must find no handle rather
                   than write through a closed one. */
                fclose( log_fp );
                log_fp = NULL;
                cut = log_file_keep_tail( GAME_LOG_FILE, log_trim_limit( ) / 2, LOG_DIGEST_GAME );
                log_fp = fopen( GAME_LOG_FILE, "a" );
                if ( log_fp != NULL )
                    setvbuf( log_fp, NULL, _IOLBF, 0 );
                if ( log_fp != NULL && cut != LOG_TRIM_SKIPPED )
                {
                    fprintf( log_fp, "%s :: Log: toc.log %s at %ld bytes; the older "
                             "lines are summed in log/toc-summary.tsv and kept in "
                             "git's history.\n", strtime,
                             cut == LOG_TRIM_CUT ? "trimmed to its newest half"
                             : "could not be trimmed (tried again in ten minutes)",
                             size );
                }
            }
        }
    }

    return;
}

/* An affect of its own, zeroed: alloc_mem is the system allocator. */
AFFECT_DATA *new_affect( void )
{
    return alloc_mem( sizeof(AFFECT_DATA) );
}


/* A prototype's affects are permanent memory, which free_mem leaves. */
void free_affect( AFFECT_DATA* pAf )
{
    if ( pAf == NULL )
        return;
    free_mem( pAf, sizeof(*pAf) );
    return;
}

 
/*
 * This function is here to aid in debugging.
 * If the last expression in a function is another function call,
 *   gcc likes to generate a JMP instead of a CALL.
 * This is called "tail chaining."
 * It hoses the debugger call stack for that call.
 * So I make this the last call in certain critical functions,
 *   where I really need the call stack to be right for debugging!
 *
 * If you don't understand this, then LEAVE IT ALONE.
 * Don't remove any calls to tail_chain anywhere.
 *
 * -- Furey
 */
void tail_chain( void )
{
    return;
}

// Ungrim: To dump a list of where area's connect.

void do_dump_exits( CHAR_DATA *ch , char *argument )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(argument);
    ROOM_INDEX_DATA *in_room;
    ROOM_INDEX_DATA *to_room;
    FILE *fp;
    EXIT_DATA *pexit;
    int door, i;

    reserve_release();
    fp = fopen("exits.dmp","w");
    if (fp == NULL) { fpReserve = fopen(NULL_FILE, "r"); send_to_char("Could not open exits.dmp for writing.\n\r", ch); return; }

    for(i=0;i <= top_vnum_room;i++) {
        if(!((in_room = get_room_index(i))))
          continue;

        for(door=0;door < 6;door++) {
          if((pexit = in_room->exit[door]) &&
             (to_room = pexit->u1.to_room) &&
             (to_room->area != in_room->area)) {
            fprintf(fp,"%-25s #%-5d -> %-25s #%-5d\n",
              in_room->area->name, in_room->vnum,
              to_room->area->name, to_room->vnum);
          }
        }
    }

    fclose(fp);
    fpReserve = fopen( NULL_FILE, "r" );

    return;
}

void load_relics(void)
{
    OBJ_INDEX_DATA *oi;

    oi = get_obj_index(VNUM_RELIC_1);
    if (!oi) { log_string("load_relics: VNUM_RELIC_1 not found."); return; }
    RELIC_1 = create_object(oi,1);
    RELIC_ROOM_1 = get_room_index(RELIC_1->value[0]);
    if(!RELIC_ROOM_1) {
	log_string("Failed finding Relic_room_1.");
	return;
    } else {
        obj_to_room(RELIC_1,get_room_index(RELIC_1->value[0]));
    }

    oi = get_obj_index(VNUM_RELIC_2);
    if (!oi) { log_string("load_relics: VNUM_RELIC_2 not found."); return; }
    RELIC_2 = create_object(oi,1);
    RELIC_ROOM_2 = get_room_index(RELIC_2->value[0]);
    if(!RELIC_ROOM_2) {
	log_string("Failed finding Relic_room_2.");
	return;
    } else {
        obj_to_room(RELIC_2,get_room_index(RELIC_2->value[0]));
    }

    oi = get_obj_index(VNUM_RELIC_3);
    if (!oi) { log_string("load_relics: VNUM_RELIC_3 not found."); return; }
    RELIC_3 = create_object(oi,1);
    RELIC_ROOM_3 = get_room_index(RELIC_3->value[0]);
    if(!RELIC_ROOM_3) {
	log_string("Failed finding Relic_room_3.");
	return;
    } else {
        obj_to_room(RELIC_3,get_room_index(RELIC_3->value[0]));
    }

    oi = get_obj_index(VNUM_RELIC_4);
    if (!oi) { log_string("load_relics: VNUM_RELIC_4 not found."); return; }
    RELIC_4 = create_object(oi,1);
    RELIC_ROOM_4 = get_room_index(RELIC_4->value[0]);
    if(!RELIC_ROOM_4) {
	log_string("Failed finding Relic_room_4.");
	return;
    } else {
        obj_to_room(RELIC_4,get_room_index(RELIC_4->value[0]));
    }
}

void update_relics(void)
{
    if (RELIC_1 == NULL || RELIC_2 == NULL || RELIC_3 == NULL || RELIC_4 == NULL)
    {
        return;
    }

    if(RELIC_1->in_room != RELIC_ROOM_1 &&
	   RELIC_1->in_room != RELIC_ROOM_2 &&
	   RELIC_1->in_room != RELIC_ROOM_3 &&
	   RELIC_1->in_room != RELIC_ROOM_4) {
	    if(RELIC_1->value[1] == 0)
		RELIC_1->value[1] = 25;
	    else if(RELIC_1->value[1] == 1) {
		obj_to_room(RELIC_1,get_room_index(RELIC_1->value[0]));
		wizinfo("Relic 1 was restored.",LEVEL_IMMORTAL);
	    } else {
		RELIC_1->value[1]--;
	    }
	}

	if(RELIC_2->in_room != RELIC_ROOM_1 &&
	   RELIC_2->in_room != RELIC_ROOM_2 &&
	   RELIC_2->in_room != RELIC_ROOM_3 &&
	   RELIC_2->in_room != RELIC_ROOM_4) {
	    if(RELIC_2->value[1] == 0)
		RELIC_2->value[1] = 25;
	    else if(RELIC_2->value[1] == 1) {
		obj_to_room(RELIC_2,get_room_index(RELIC_2->value[0]));
		wizinfo("Relic 2 was restored.",LEVEL_IMMORTAL);
	    } else {
		RELIC_2->value[1]--;
	    }
	}

        if(RELIC_3->in_room != RELIC_ROOM_1 &&
	   RELIC_3->in_room != RELIC_ROOM_2 &&
	   RELIC_3->in_room != RELIC_ROOM_3 &&
	   RELIC_3->in_room != RELIC_ROOM_4) {
	    if(RELIC_3->value[1] == 0)
		RELIC_3->value[1] = 25;
	    else if(RELIC_3->value[1] == 1) {
		obj_to_room(RELIC_3,get_room_index(RELIC_3->value[0]));
		wizinfo("Relic 3 was restored.",LEVEL_IMMORTAL);
	    } else {
		RELIC_3->value[1]--;
	    }
	}

	if(RELIC_4->in_room != RELIC_ROOM_1 &&
	   RELIC_4->in_room != RELIC_ROOM_2 &&
	   RELIC_4->in_room != RELIC_ROOM_3 &&
	   RELIC_4->in_room != RELIC_ROOM_4) {
	    if(RELIC_4->value[1] == 0)
		RELIC_4->value[1] = 2;
	    else if(RELIC_4->value[1] == 1) {
		obj_to_room(RELIC_4,get_room_index(RELIC_4->value[0]));
		wizinfo("Relic 4 was restored.",LEVEL_IMMORTAL);
	    } else {
		RELIC_4->value[1]--;
	    }
	}
}

void respawn_relic(int i)
{
    OBJ_DATA *obj;
    LIST_ITERATOR iter;

    if(i==1) {
        FOR_EACH_OBJECT( iter, obj )
        {
            if(obj->pIndexData->vnum == VNUM_RELIC_1)
                return;
        }

        {
            OBJ_INDEX_DATA *ri = get_obj_index(VNUM_RELIC_1);
            if (!ri) { log_string("respawn_relic: VNUM_RELIC_1 not found."); return; }
            RELIC_1 = create_object(ri,1);
        }
        RELIC_ROOM_1 = get_room_index(RELIC_1->value[0]);
        if(!RELIC_ROOM_1) {
            log_string("Failed finding Relic_room_1.(update)");
            return;
        } else {
            obj_to_room(RELIC_1,get_room_index(RELIC_1->value[0]));
            wizinfo("Relic 1 respawned.",LEVEL_IMMORTAL);
        }
    } else if(i==2) {
        FOR_EACH_OBJECT( iter, obj )
        {
            if(obj->pIndexData->vnum == VNUM_RELIC_2)
                return;
        }

        {
            OBJ_INDEX_DATA *ri = get_obj_index(VNUM_RELIC_2);
            if (!ri) { log_string("respawn_relic: VNUM_RELIC_2 not found."); return; }
            RELIC_2 = create_object(ri,1);
        }
        RELIC_ROOM_2 = get_room_index(RELIC_2->value[0]);
        if(!RELIC_ROOM_2) {
            log_string("Failed finding Relic_room_2.(update)");
            return;
        } else {
            obj_to_room(RELIC_2,get_room_index(RELIC_2->value[0]));
            wizinfo("Relic 2 respawned.",LEVEL_IMMORTAL);
        }
    } else if(i==3) {
        FOR_EACH_OBJECT( iter, obj )
        {
            if(obj->pIndexData->vnum == VNUM_RELIC_3)
                return;
        }

        {
            OBJ_INDEX_DATA *ri = get_obj_index(VNUM_RELIC_3);
            if (!ri) { log_string("respawn_relic: VNUM_RELIC_3 not found."); return; }
            RELIC_3 = create_object(ri,1);
        }
        RELIC_ROOM_3 = get_room_index(RELIC_3->value[0]);
        if(!RELIC_ROOM_3) {
            log_string("Failed finding Relic_room_3.(update)");
            return;
        } else {
            obj_to_room(RELIC_3,get_room_index(RELIC_3->value[0]));
            wizinfo("Relic 3 respawned.",LEVEL_IMMORTAL);
        }
    } else if(i==4) {
        FOR_EACH_OBJECT( iter, obj )
        {
            if(obj->pIndexData->vnum == VNUM_RELIC_4)
                return;
        }

        {
            OBJ_INDEX_DATA *ri = get_obj_index(VNUM_RELIC_4);
            if (!ri) { log_string("respawn_relic: VNUM_RELIC_4 not found."); return; }
            RELIC_4 = create_object(ri,1);
        }
        RELIC_ROOM_4 = get_room_index(RELIC_4->value[0]);
        if(!RELIC_ROOM_4) {
            log_string("Failed finding Relic_room_4.(update)");
            return;
        } else {
            obj_to_room(RELIC_4,get_room_index(RELIC_4->value[0]));
            wizinfo("Relic 4 respawned.",LEVEL_IMMORTAL);
        }
    } else {
	log_string("Incorrect number in spawn relic");
    }

    return;
}


#if defined(TOC_FUZZ)
/*
 * The fuzz build only (tests/fuzz/build.sh defines TOC_FUZZ; neither the Makefile
 * nor CMake does, so nothing here is in the game). The area-file target
 * (tests/fuzz/fuzz_area.c) loads one fuzzed file into a booted world per input,
 * and must then take every trace of it out again, or the next input would
 * meet its vnums and the world would grow without end. Every loader adds
 * by prepending to a hash chain or appending to a list, so the heads and
 * tails saved here, put back, undo it; the permanent memory and string
 * space it used are zeroed and handed out again, which is what lets a
 * long run stay in bounded memory. Nothing the input built may be reached
 * from anywhere after the rewind: a new global a loader writes belongs here.
 */
static struct
{
    bool                  marked;
    AREA_DATA            *area_last;
    RESET_DATA           *area_reset_first;
    RESET_DATA           *area_reset_last;
    int                   top_area;
    MOB_INDEX_DATA       *mob_hash[MAX_KEY_HASH];
    OBJ_INDEX_DATA       *obj_hash[MAX_KEY_HASH];
    ROOM_INDEX_DATA      *room_hash[MAX_KEY_HASH];
    char                 *string_hash[MAX_KEY_HASH];
    int                   room_list_count;
    int                   mob_list_count;
    char                 *top_string;
    char                 *perm_block;
    int                   perm_used;
    int                   n_alloc_perm, s_alloc_perm, n_alloc_string, s_alloc_string;
    HELP_DATA            *help_first, *help_last;
    char                 *help_greeting;
    SHOP_DATA            *shop_first, *shop_last;
    int                   social_count;
    TELEPORT_ROOM_DATA   *teleport_room_list;
    ROOM_AFF_DATA        *room_aff_list;
    KILL_DATA             kill_table[MAX_LEVEL];
    int                   tops[16];
} fuzz_mark;

void fuzz_world_mark( void )
{
    fuzz_mark.marked            = true;
    fuzz_mark.area_last         = area_last;
    fuzz_mark.area_reset_first  = area_last != NULL ? area_last->reset_first : NULL;
    fuzz_mark.area_reset_last   = area_last != NULL ? area_last->reset_last : NULL;
    fuzz_mark.top_area          = top_area;
    memcpy( fuzz_mark.mob_hash, mob_index_hash, sizeof(mob_index_hash) );
    memcpy( fuzz_mark.obj_hash, obj_index_hash, sizeof(obj_index_hash) );
    memcpy( fuzz_mark.room_hash, room_index_hash, sizeof(room_index_hash) );
    memcpy( fuzz_mark.string_hash, string_hash, sizeof(string_hash) );
    fuzz_mark.room_list_count   = room_index_list.count;
    fuzz_mark.mob_list_count    = mob_index_list.count;
    fuzz_mark.top_string        = top_string;
    fuzz_mark.perm_block        = pMemPerm;
    fuzz_mark.perm_used         = iMemPerm;
    fuzz_mark.n_alloc_perm      = nAllocPerm;
    fuzz_mark.s_alloc_perm      = sAllocPerm;
    fuzz_mark.n_alloc_string    = nAllocString;
    fuzz_mark.s_alloc_string    = sAllocString;
    fuzz_mark.help_first        = help_first;
    fuzz_mark.help_last         = help_last;
    fuzz_mark.help_greeting     = help_greeting;
    fuzz_mark.shop_first        = shop_first;
    fuzz_mark.shop_last         = shop_last;
    fuzz_mark.social_count      = social_count;
    fuzz_mark.teleport_room_list = teleport_room_list;
    fuzz_mark.room_aff_list     = room_aff_list;
    memcpy( fuzz_mark.kill_table, kill_table, sizeof(fuzz_mark.kill_table) );
    fuzz_mark.tops[0]  = top_affect;      fuzz_mark.tops[1]  = top_ed;
    fuzz_mark.tops[2]  = top_new_action;  fuzz_mark.tops[3]  = top_exit;
    fuzz_mark.tops[4]  = top_help;        fuzz_mark.tops[5]  = top_mob_index;
    fuzz_mark.tops[6]  = top_obj_index;   fuzz_mark.tops[7]  = top_reset;
    fuzz_mark.tops[8]  = top_room;        fuzz_mark.tops[9]  = top_vnum_room;
    fuzz_mark.tops[10] = top_vnum_mob;    fuzz_mark.tops[11] = top_vnum_obj;
    fuzz_mark.tops[12] = top_shop;        fuzz_mark.tops[13] = newmobs;
    fuzz_mark.tops[14] = newobjs;
}

void fuzz_world_rewind( void )
{
    if ( !fuzz_mark.marked )
        return;

    if ( fuzz_mark.area_last != NULL )
    {
        fuzz_mark.area_last->next        = NULL;
        fuzz_mark.area_last->reset_first = fuzz_mark.area_reset_first;
        fuzz_mark.area_last->reset_last  = fuzz_mark.area_reset_last;
        if ( fuzz_mark.area_reset_last != NULL )
            fuzz_mark.area_reset_last->next = NULL;
    }
    area_last = fuzz_mark.area_last;
    top_area  = fuzz_mark.top_area;
    memcpy( mob_index_hash, fuzz_mark.mob_hash, sizeof(mob_index_hash) );
    memcpy( obj_index_hash, fuzz_mark.obj_hash, sizeof(obj_index_hash) );
    memcpy( room_index_hash, fuzz_mark.room_hash, sizeof(room_index_hash) );
    memcpy( string_hash, fuzz_mark.string_hash, sizeof(string_hash) );
    room_index_list.count = fuzz_mark.room_list_count;
    mob_index_list.count  = fuzz_mark.mob_list_count;

    /* String space and permanent memory hand out zeroed memory, and the
       loaders rely on it (load_rooms reads a new room's exits). */
    /* Compared as addresses (uintptr_t), as memrange.c does: relational
       operators on pointers are only defined within one object. */
    if ( (uintptr_t) top_string > (uintptr_t) fuzz_mark.top_string )
        memset( fuzz_mark.top_string, 0,
                (size_t) ( (uintptr_t) top_string - (uintptr_t) fuzz_mark.top_string ) );
    top_string = fuzz_mark.top_string;
    if ( pMemPerm == fuzz_mark.perm_block )
    {
        if ( iMemPerm > fuzz_mark.perm_used )
            memset( pMemPerm + fuzz_mark.perm_used, 0,
                    (size_t) ( iMemPerm - fuzz_mark.perm_used ) );
        iMemPerm = fuzz_mark.perm_used;
    }
    else
    {
        /* The input started a block: this input's records are all in it
           (or in the old block's tail, which is simply never used again). */
        memset( pMemPerm, 0, (size_t) iMemPerm );
        iMemPerm = 0;
        fuzz_mark.perm_block = pMemPerm;
        fuzz_mark.perm_used  = 0;
    }
    nAllocPerm   = fuzz_mark.n_alloc_perm;
    sAllocPerm   = fuzz_mark.s_alloc_perm;
    nAllocString = fuzz_mark.n_alloc_string;
    sAllocString = fuzz_mark.s_alloc_string;

    help_first    = fuzz_mark.help_first;
    help_last     = fuzz_mark.help_last;
    if ( help_last != NULL )
        help_last->next = NULL;
    help_greeting = fuzz_mark.help_greeting;
    shop_first    = fuzz_mark.shop_first;
    shop_last     = fuzz_mark.shop_last;
    if ( shop_last != NULL )
        shop_last->next = NULL;
    social_count  = fuzz_mark.social_count;
    teleport_room_list = fuzz_mark.teleport_room_list;
    room_aff_list = fuzz_mark.room_aff_list;
    memcpy( kill_table, fuzz_mark.kill_table, sizeof(fuzz_mark.kill_table) );
    top_affect     = fuzz_mark.tops[0];  top_ed         = fuzz_mark.tops[1];
    top_new_action = fuzz_mark.tops[2];  top_exit       = fuzz_mark.tops[3];
    top_help       = fuzz_mark.tops[4];  top_mob_index  = fuzz_mark.tops[5];
    top_obj_index  = fuzz_mark.tops[6];  top_reset      = fuzz_mark.tops[7];
    top_room       = fuzz_mark.tops[8];  top_vnum_room  = fuzz_mark.tops[9];
    top_vnum_mob   = fuzz_mark.tops[10]; top_vnum_obj   = fuzz_mark.tops[11];
    top_shop       = fuzz_mark.tops[12]; newmobs        = fuzz_mark.tops[13];
    newobjs        = fuzz_mark.tops[14];
    fpArea = NULL;
}
#endif
