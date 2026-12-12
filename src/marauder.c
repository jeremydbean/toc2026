/***************************************************************************
 * The Marauder's Map -- an immortal-awarded prize item (OBJ_VNUM_MARAUDER_MAP
 * in area/quest1.are, ITEM_MAP with value[0] = MAP_ITEM_MARAUDER).
 *
 * Looking at or reading the map runs a bounded planar BFS around ch->in_room
 * and draws the nearby rooms, doors, stairs, players, trainers, healers,
 * questmasters, shopkeepers, and important/hostile mobs, followed by a
 * Footsteps & Sightings readout (which also serves screen-reader users).
 *
 * The parchment shows a 9x9 grid (radius 4) and, always, the invisible,
 * hidden, stealthed and sneaking (never wizinvis staff; marauder_can_spot).
 * Carrying the map (held, or in the pack or a bag) and speaking "I solemnly
 * swear that I am up to no good" awakens it for the current login session:
 * the grid expands to 11x11 (radius 5). Saying "Mischief managed" while
 * carrying it folds it back to the quiet 9x9 view.
 ***************************************************************************/

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "merc.h"
#include "dstring.h"
#include "dungeon.h"
#include "dungeon_events.h"
#include "dungeon_unique.h"
#include "marauder.h"

#define MARAUDER_RADIUS_BASE    4
#define MARAUDER_RADIUS_AWAKE   5
#define MARAUDER_MAX_SIDE       ( 2 * MARAUDER_RADIUS_AWAKE + 1 ) /* 11 */
#define MARAUDER_MAX_CELLS      ( MARAUDER_MAX_SIDE * MARAUDER_MAX_SIDE )
#define MARAUDER_MAX_SIGHTINGS  20

/* Sighting categories in priority order (lower number = higher priority on
   the map tile and in the Footsteps list). */
typedef enum marauder_kind
{
    MKIND_NONE = 0,
    MKIND_PLAYER,
    MKIND_QUEST_TARGET,
    MKIND_QUEST_ITEM,
    MKIND_SPECIAL_NPC,
    MKIND_BOSS,
    MKIND_MINIBOSS,
    MKIND_QUESTMASTER,
    MKIND_HEALER,
    MKIND_TRAINER,
    MKIND_SHOP,
    MKIND_HOSTILE
} MARAUDER_KIND;

typedef struct marauder_sighting
{
    MARAUDER_KIND kind;
    int           dx;
    int           dy;
    int           dist;
    bool          hidden_reveal;
    bool          stealth_reveal;
    bool          sneak_reveal;
    bool          invis_reveal;
    char          who[80];
    char          tag[32];
    char          room_name[64];
} MARAUDER_SIGHTING;

typedef struct marauder_node
{
    ROOM_INDEX_DATA *room;
    int              x;
    int              y;
    int              dist;
} MARAUDER_NODE;

bool marauder_map_is( const OBJ_DATA *obj )
{
    return obj != NULL
        && obj->item_type == ITEM_MAP
        && obj->value[0] == MAP_ITEM_MARAUDER;
}

bool marauder_map_awake( const CHAR_DATA *ch )
{
    return ch != NULL
        && !IS_NPC( ch )
        && ch->pcdata != NULL
        && ch->pcdata->marauder_awake;
}

/* A Marauder's Map anywhere in LIST, containers included (a few deep). */
static bool marauder_map_in( const OBJ_DATA *list, int depth )
{
    const OBJ_DATA *obj;

    for ( obj = list; obj != NULL; obj = obj->next_content )
        if ( marauder_map_is( obj )
        ||   ( depth < 4 && obj->contains != NULL && marauder_map_in( obj->contains, depth + 1 ) ) )
            return true;
    return false;
}

/* Held, worn, in the pack or in a bag in it: the vow and MISCHIEF MANAGED
   need only that you have the map (owner, Dec 11, 2026: "you shouldn't
   have to wear the maurader's map to do the triggers with says"). */
static bool marauder_carrying_map( const CHAR_DATA *ch )
{
    return ch != NULL && marauder_map_in( ch->carrying, 0 );
}

/* Strip leading/trailing whitespace and trailing punctuation (. ! ? ,)
   and compare case-insensitively against an exact phrase. */
static bool marauder_phrase_match( const char *said, const char *expected )
{
    char norm[MAX_INPUT_LENGTH];
    size_t len = 0;
    const char *p;

    if ( said == NULL || expected == NULL )
        return false;

    p = said;
    while ( *p != '\0' && isspace( (unsigned char) *p ) )
        p++;

    while ( *p != '\0' && len + 1 < sizeof(norm) )
        norm[len++] = *p++;
    norm[len] = '\0';

    while ( len > 0
    &&      ( isspace( (unsigned char) norm[len - 1] )
           || norm[len - 1] == '.'
           || norm[len - 1] == '!'
           || norm[len - 1] == '?'
           || norm[len - 1] == ',' ) )
        norm[--len] = '\0';

    return !str_cmp( norm, expected );
}

void marauder_map_say( CHAR_DATA *ch, const char *argument )
{
    bool has;

    if ( ch == NULL || IS_NPC( ch ) || ch->pcdata == NULL
    ||   argument == NULL || argument[0] == '\0' )
        return;

    has = marauder_carrying_map( ch );

    if ( marauder_phrase_match( argument, "I solemnly swear that I am up to no good" ) )
    {
        if ( has )
        {
            if ( ch->pcdata->marauder_awake )
            {
                send_to_char(
                    "{09The ink on the Marauder's Map shimmers brightly -- it is already awakened.{00\n\r",
                    ch );
            }
            else
            {
                ch->pcdata->marauder_awake = true;
                send_to_char(
                    "{09Fine spidery ink lines bloom outward across the Marauder's Map!{00\n\r"
                    "{04Its parchment widens to an 11x11 view for this session.{00\n\r",
                    ch );
            }
        }
        return;
    }

    if ( marauder_phrase_match( argument, "Mischief managed" ) )
    {
        if ( has && ch->pcdata->marauder_awake )
        {
            ch->pcdata->marauder_awake = false;
            send_to_char(
                "{0BThe hidden ink fades back into the Marauder's Map, returning it to its quiet 9x9 view.{00\n\r",
                ch );
        }
        /* Owner, Dec 11, 2026: the words should always get an answer. */
        else if ( has )
            send_to_char(
                "{0BThe Marauder's Map lies quiet -- there is no mischief to manage.{00\n\r",
                ch );
    }
}

/* Can the Marauder's Map show victim to viewer? Always through invisibility,
   hiding, stealth, shadowmeld and sneaking -- awake or not (owner, Dec 11,
   2026: "you should see invisible and hidden either way on the map,
   stealth as well"); the vow only widens it. Never wizinvis staff or an
   immortal the viewer cannot see, nothing to a blind viewer, and nobody
   lost in the dark the viewer could not see anyway. */
static bool marauder_can_spot( CHAR_DATA *viewer, CHAR_DATA *victim,
                               bool *hidden_reveal, bool *stealth_reveal,
                               bool *sneak_reveal, bool *invis_reveal )
{
    bool is_stealth, is_invis;

    *hidden_reveal = false;
    *stealth_reveal = false;
    *sneak_reveal = false;
    *invis_reveal = false;

    if ( viewer == NULL || victim == NULL || victim == viewer )
        return false;

    if ( !IS_NPC( victim ) && wizinvis_hides( victim, viewer ) )
        return false;

    if ( !IS_NPC( victim ) && IS_IMMORTAL( victim ) && !can_see( viewer, victim ) )
        return false;

    is_stealth = IS_AFFECTED2( victim, AFF2_STEALTH )
              || IS_AFFECTED2( victim, AFF2_SHADOWMELD );
    is_invis = IS_AFFECTED( victim, AFF_INVISIBLE ) != 0;

    if ( can_see( viewer, victim ) )
    {
        *hidden_reveal = IS_AFFECTED( victim, AFF_HIDE ) != 0;
        *stealth_reveal = is_stealth;
        *sneak_reveal = IS_AFFECTED( victim, AFF_SNEAK ) != 0;
        *invis_reveal = is_invis;
        return true;
    }

    /* Concealment must not undo an unrelated visibility restriction. */
    if ( IS_AFFECTED( viewer, AFF_BLIND )
    ||   ( room_is_dark( viewer->in_room ) && !IS_AFFECTED( viewer, AFF_INFRARED ) )
    ||   is_unfindable_mob( victim )
    ||   ( !IS_NPC( victim ) && IS_SET( victim->act, PLR_CLOAKED )
        && viewer->in_room != victim->in_room && sight_trust( viewer ) < victim->cloak_level ) )
        return false;

    /* A ghost stays to those who can see one. */
    if ( IS_AFFECTED2( victim, AFF2_GHOST )
    &&   !IS_AFFECTED( viewer, AFF_DETECT_INVIS )
    &&   !IS_SET( viewer->act, PLR_HOLYLIGHT )
    &&   !triforce_sight( viewer ) )
        return false;

    if ( IS_AFFECTED( victim, AFF_HIDE ) || is_stealth || IS_AFFECTED( victim, AFF_SNEAK )
    ||   is_invis )
    {
        *hidden_reveal = IS_AFFECTED( victim, AFF_HIDE ) != 0;
        *stealth_reveal = is_stealth;
        *sneak_reveal = IS_AFFECTED( victim, AFF_SNEAK ) != 0;
        *invis_reveal = is_invis;
        return true;
    }

    return false;
}

/* Mini bosses: Hyrule's dungeon guardians (Ganon is the one boss there),
   a random dungeon's floor guardians, named uniques, champions and rare
   elites. Ordinary dungeon foes are never bosses, whatever their health. */
static bool marauder_dungeon_miniboss( const CHAR_DATA *rch )
{
    int kind;

    if ( !dungeon_creature( rch ) )
        return false;
    if ( dungeon_guardian_mob( rch ) || dungeon_unique_mob( rch ) )
        return true;
    kind = DEV_KIND( rch->dungeon_event );
    return rch->dungeon_event != 0 && ( kind == DEV_CHAMPION || kind == DEV_ELITE );
}

static MARAUDER_KIND marauder_classify( CHAR_DATA *viewer, CHAR_DATA *rch,
                                        char *tag_out, size_t tag_size )
{
    int vnum;

    tag_out[0] = '\0';

    if ( !IS_NPC( rch ) )
    {
        toc_strlcpy( tag_out, "Player", tag_size );
        return MKIND_PLAYER;
    }

    vnum = rch->pIndexData != NULL ? rch->pIndexData->vnum : 0;

    if ( !IS_NPC( viewer ) && IS_SET( viewer->act, PLR_QUESTOR )
    &&   viewer->questmob > 0 && vnum == viewer->questmob )
    {
        toc_strlcpy( tag_out, "Quest Target", tag_size );
        return MKIND_QUEST_TARGET;
    }

    if ( vnum == MOB_VNUM_HERBIE )
    {
        toc_strlcpy( tag_out, "Hermie", tag_size );
        return MKIND_SPECIAL_NPC;
    }
    if ( vnum == MOB_VNUM_TREASURE_GOBLIN )
    {
        toc_strlcpy( tag_out, "Treasure Goblin", tag_size );
        return MKIND_SPECIAL_NPC;
    }
    if ( vnum == MOB_VNUM_BLACK_MARKET )
    {
        toc_strlcpy( tag_out, "Black Market", tag_size );
        return MKIND_SPECIAL_NPC;
    }
    if ( vnum == MOB_VNUM_CARTOGRAPHER )
    {
        toc_strlcpy( tag_out, "Cartographer", tag_size );
        return MKIND_SPECIAL_NPC;
    }
    if ( vnum == MOB_VNUM_ORACLE )
    {
        toc_strlcpy( tag_out, "Oracle", tag_size );
        return MKIND_SPECIAL_NPC;
    }
    if ( vnum == MOB_VNUM_EVENT_HORSEMAN || vnum == MOB_VNUM_EVENT_FATHER )
    {
        toc_strlcpy( tag_out, "Event Boss", tag_size );
        return MKIND_BOSS;
    }

    if ( IS_SET( rch->act, ACT_QUESTM ) )
    {
        toc_strlcpy( tag_out, "Questmaster", tag_size );
        return MKIND_QUESTMASTER;
    }
    if ( IS_SET( rch->act, ACT_IS_HEALER ) )
    {
        toc_strlcpy( tag_out, "Healer", tag_size );
        return MKIND_HEALER;
    }
    if ( IS_SET( rch->act, ACT_TRAIN ) || IS_SET( rch->act, ACT_PRACTICE ) )
    {
        toc_strlcpy( tag_out,
            IS_SET( rch->act, ACT_TRAIN ) && IS_SET( rch->act, ACT_PRACTICE ) ? "Trainer/Guild"
            : IS_SET( rch->act, ACT_TRAIN ) ? "Trainer" : "Guildmaster",
            tag_size );
        return MKIND_TRAINER;
    }
    if ( rch->pIndexData != NULL && rch->pIndexData->pShop != NULL )
    {
        toc_strlcpy( tag_out, "Shop", tag_size );
        return MKIND_SHOP;
    }

    if ( vnum == HYRULE_GANON_VNUM )
    {
        toc_strlcpy( tag_out, "Boss", tag_size );
        return MKIND_BOSS;
    }
    if ( is_hyrule_guardian( rch ) )
    {
        toc_strlcpy( tag_out, "Mini Boss", tag_size );
        return MKIND_MINIBOSS;
    }
    if ( dungeon_boss_mob( rch ) )
    {
        toc_strlcpy( tag_out, "Boss", tag_size );
        return MKIND_BOSS;
    }
    if ( marauder_dungeon_miniboss( rch ) )
    {
        toc_strlcpy( tag_out, "Mini Boss", tag_size );
        return MKIND_MINIBOSS;
    }
    if ( rch->max_hit >= 4000 && !IS_SET( rch->act, ACT_NOKILL )
    &&   !hyrule_native( rch ) && !dungeon_creature( rch ) )
    {
        toc_strlcpy( tag_out, "Boss", tag_size );
        return MKIND_BOSS;
    }
    if ( IS_SET( rch->act, ACT_AGGRESSIVE ) && !IS_SET( rch->act, ACT_NOKILL )
    &&   rch->level >= UMAX( 5, viewer->level - 5 ) )
    {
        toc_strlcpy( tag_out, "Hostile", tag_size );
        return MKIND_HOSTILE;
    }

    return MKIND_NONE;
}

static bool marauder_exit_usable( CHAR_DATA *ch, const EXIT_DATA *pexit )
{
    if ( pexit == NULL || pexit->u1.to_room == NULL )
        return false;
    if ( IS_SET( pexit->exit_info, EX_SECRET ) )
        return false;
    if ( IS_SET( pexit->u1.to_room->room_flags, ROOM_DT ) )
        return false;
    if ( !can_see_room( ch, pexit->u1.to_room ) )
        return false;
    return true;
}

static bool marauder_room_has_stairs( CHAR_DATA *ch, const ROOM_INDEX_DATA *room,
                                      bool *has_up, bool *has_down )
{
    *has_up = marauder_exit_usable( ch, room->exit[DIR_UP] );
    *has_down = marauder_exit_usable( ch, room->exit[DIR_DOWN] );
    return *has_up || *has_down;
}

/* Strip color tokens into a clean single-line display name. */
static void marauder_clean_name( const char *src, char *dst, size_t dst_size )
{
    size_t out = 0;
    const char *p = src != NULL ? src : "";

    if ( dst_size == 0 )
        return;

    while ( *p != '\0' && out + 1 < dst_size )
    {
        unsigned char slot;

        if ( color_token_prefix( *p ) && color_parse_slot( p + 1, &slot ) )
        {
            p += 3;
            continue;
        }
        if ( *p == '\n' || *p == '\r' )
        {
            if ( out > 0 && dst[out - 1] != ' ' )
                dst[out++] = ' ';
            p++;
            continue;
        }
        dst[out++] = *p++;
    }
    while ( out > 0 && dst[out - 1] == ' ' )
        out--;
    dst[out] = '\0';
}

static void marauder_area_name( const AREA_DATA *area, char *dst, size_t dst_size )
{
    const char *raw = ( area != NULL && area->name != NULL ) ? area->name : "Unknown Area";
    const char *p = raw;

    while ( *p != '\0' && isspace( (unsigned char) *p ) )
        p++;
    if ( *p == '{' )
    {
        const char *close = strchr( p, '}' );
        if ( close != NULL )
        {
            p = close + 1;
            while ( *p != '\0' && isspace( (unsigned char) *p ) )
                p++;
        }
    }
    /* Strip leading author credit separated by two+ spaces ("Drakk   City of Dresden"). */
    {
        const char *q = p;
        while ( *q != '\0' && !isspace( (unsigned char) *q ) )
            q++;
        if ( q > p && q[0] == ' ' && q[1] == ' ' )
        {
            while ( *q == ' ' )
                q++;
            if ( *q != '\0' )
                p = q;
        }
    }
    marauder_clean_name( *p != '\0' ? p : "Unknown Area", dst, dst_size );
}
/* Link between two adjacent grid rooms along dir (or reverse_dir from dst).
   Returns 0 for no link, 1 for open passage, 2 for closed/locked door. */
static int marauder_pair_link( CHAR_DATA *ch, const ROOM_INDEX_DATA *a,
                               const ROOM_INDEX_DATA *b, int dir, int rev_dir )
{
    const EXIT_DATA *ea;
    const EXIT_DATA *eb;
    bool linked = false;
    bool door = false;

    if ( a == NULL || b == NULL )
        return 0;

    ea = a->exit[dir];
    if ( marauder_exit_usable( ch, ea ) && ea->u1.to_room == b )
    {
        linked = true;
        if ( IS_SET( ea->exit_info, EX_CLOSED ) || IS_SET( ea->exit_info, EX_LOCKED ) )
            door = true;
    }

    eb = b->exit[rev_dir];
    if ( marauder_exit_usable( ch, eb ) && eb->u1.to_room == a )
    {
        linked = true;
        if ( IS_SET( eb->exit_info, EX_CLOSED ) || IS_SET( eb->exit_info, EX_LOCKED ) )
            door = true;
    }

    if ( !linked )
        return 0;
    return door ? 2 : 1;
}

static void marauder_offset_label( int dx, int dy, char *buf, size_t size )
{
    if ( dx == 0 && dy == 0 )
    {
        toc_strlcpy( buf, "here", size );
        return;
    }
    if ( dy != 0 && dx != 0 )
    {
        snprintf( buf, size, "%d%c %d%c",
                  dy < 0 ? -dy : dy, dy < 0 ? 'N' : 'S',
                  dx > 0 ? dx : -dx, dx > 0 ? 'E' : 'W' );
    }
    else if ( dy != 0 )
    {
        snprintf( buf, size, "%d%c", dy < 0 ? -dy : dy, dy < 0 ? 'N' : 'S' );
    }
    else
    {
        snprintf( buf, size, "%d%c", dx > 0 ? dx : -dx, dx > 0 ? 'E' : 'W' );
    }
}

static char marauder_kind_glyph( MARAUDER_KIND kind )
{
    switch ( kind )
    {
    case MKIND_PLAYER:       return 'P';
    case MKIND_QUEST_TARGET: return '!';
    case MKIND_QUEST_ITEM:   return '!';
    case MKIND_SPECIAL_NPC:  return '*';
    case MKIND_BOSS:         return '!';
    case MKIND_MINIBOSS:     return '!';
    case MKIND_QUESTMASTER:  return '?';
    case MKIND_HEALER:       return '+';
    case MKIND_TRAINER:      return 'T';
    case MKIND_SHOP:         return '$';
    case MKIND_HOSTILE:      return '!';
    default:                 return '.';
    }
}

static const char *marauder_kind_colour( CHAR_DATA *ch, MARAUDER_KIND kind )
{
    const char *orange;

    switch ( kind )
    {
    case MKIND_PLAYER:       return "{04"; /* bright cyan */
    case MKIND_QUEST_TARGET: return "{12"; /* bright red */
    case MKIND_QUEST_ITEM:   return "{12"; /* bright red */
    case MKIND_SPECIAL_NPC:  return "{0D"; /* yellow */
    case MKIND_BOSS:         return "{12"; /* bright red */
    case MKIND_MINIBOSS:
        /* Orange, as a legendary piece (no colour category holds it);
           brown on a client without 256 colours; plain red otherwise. */
        orange = dungeon_quality_colour( ch, DQUALITY_LEGENDARY );
        return *orange != '\0' ? orange : "{0A";
    case MKIND_QUESTMASTER:  return "{04"; /* bright cyan */
    case MKIND_HEALER:       return "{11"; /* bright green */
    case MKIND_TRAINER:      return "{05"; /* cyan */
    case MKIND_SHOP:         return "{0D"; /* yellow */
    /* A creature that will attack: yellow, under a mini boss's orange and a
       boss's red (owner, Dec 11, 2026). */
    case MKIND_HOSTILE:      return "{0D"; /* yellow */
    default:                 return "{0B"; /* muted grey */
    }
}

static const char *marauder_sector_colour( int sector )
{
    switch ( sector )
    {
    case SECT_FIELD:
    case SECT_FOREST:       return "{06"; /* green */
    case SECT_WATER_SWIM:
    case SECT_WATER_NOSWIM:
    case SECT_UNDER_WATER:
    case SECT_AIR:          return "{05"; /* cyan */
    case SECT_HILLS:
    case SECT_DESERT:
    case SECT_UNDERGROUND:  return "{10"; /* brown */
    default:                return "{0B"; /* grey */
    }
}

static void marauder_insert_sighting( MARAUDER_SIGHTING *list, int *count, int *dropped,
                                      const MARAUDER_SIGHTING *cand )
{
    int i;
    int pos = *count;

    /* Keep sorted by (kind priority, distance, name). */
    for ( i = 0; i < *count; i++ )
    {
        if ( cand->kind < list[i].kind
        ||   ( cand->kind == list[i].kind && cand->dist < list[i].dist ) )
        {
            pos = i;
            break;
        }
    }

    if ( *count < MARAUDER_MAX_SIGHTINGS )
    {
        for ( i = *count; i > pos; i-- )
            list[i] = list[i - 1];
        list[pos] = *cand;
        (*count)++;
    }
    else if ( pos < MARAUDER_MAX_SIGHTINGS )
    {
        for ( i = MARAUDER_MAX_SIGHTINGS - 1; i > pos; i-- )
            list[i] = list[i - 1];
        list[pos] = *cand;
        (*dropped)++;
    }
    else
    {
        (*dropped)++;
    }
}

/*
 * The thing a recovery quest wants, if it lies in this list: on the floor,
 * in a container there, or carried by a creature (owner, Dec 11, 2026:
 * "add where the item is on the map" -- the map marked a hunt's quarry
 * but not a recovery's prize). A quest token must be this questor's; an
 * area's own item, any copy of it.
 */
static OBJ_DATA *marauder_quest_item( CHAR_DATA *viewer, OBJ_DATA *list, int depth )
{
    OBJ_DATA *obj, *in;

    if ( depth > 8 )
        return NULL;
    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == viewer->questobj
        &&   ( !quest_token_bound( obj ) || quest_token_owned_by( obj, viewer ) ) )
            return obj;
        if ( ( in = marauder_quest_item( viewer, obj->contains, depth + 1 ) ) != NULL )
            return in;
    }
    return NULL;
}

static void marauder_render( CHAR_DATA *ch, bool awake, DString *out )
{
    static const int dir_list[4] = { DIR_NORTH, DIR_EAST, DIR_SOUTH, DIR_WEST };
    static const int dir_dx[4]   = {  0,  1,  0, -1 };
    static const int dir_dy[4]   = { -1,  0,  1,  0 };

    ROOM_INDEX_DATA *grid[MARAUDER_MAX_SIDE][MARAUDER_MAX_SIDE];
    MARAUDER_KIND    tile_kind[MARAUDER_MAX_SIDE][MARAUDER_MAX_SIDE];
    MARAUDER_NODE    queue[MARAUDER_MAX_CELLS];
    int              visited_vnums[MARAUDER_MAX_CELLS];
    int              visited_count = 0;
    int              q_head = 0;
    int              q_tail = 0;
    int              radius = awake ? MARAUDER_RADIUS_AWAKE : MARAUDER_RADIUS_BASE;
    int              side = 2 * radius + 1;
    int              center = radius;
    int              min_x = center, max_x = center;
    int              min_y = center, max_y = center;
    MARAUDER_SIGHTING sightings[MARAUDER_MAX_SIGHTINGS];
    int              sighting_count = 0;
    int              sighting_dropped = 0;
    bool             screenreader;
    int              x, y, i;
    char             area_clean[80];
    char             room_clean[80];

    memset( grid, 0, sizeof(grid) );
    memset( tile_kind, 0, sizeof(tile_kind) );

    screenreader = !IS_NPC( ch ) && ch->pcdata != NULL && ch->pcdata->screenreader;

    /* Seed BFS at center = ch->in_room. */
    grid[center][center] = ch->in_room;
    visited_vnums[visited_count++] = ch->in_room->vnum;
    queue[q_tail].room = ch->in_room;
    queue[q_tail].x = center;
    queue[q_tail].y = center;
    queue[q_tail].dist = 0;
    q_tail++;

    while ( q_head < q_tail )
    {
        MARAUDER_NODE cur = queue[q_head++];
        int d;

        if ( cur.dist >= radius )
            continue;

        for ( d = 0; d < 4; d++ )
        {
            const EXIT_DATA *pexit = cur.room->exit[dir_list[d]];
            ROOM_INDEX_DATA *next_room;
            int nx, ny, v;
            bool seen = false;

            if ( !marauder_exit_usable( ch, pexit ) )
                continue;
            next_room = pexit->u1.to_room;
            nx = cur.x + dir_dx[d];
            ny = cur.y + dir_dy[d];
            if ( nx < 0 || nx >= side || ny < 0 || ny >= side )
                continue;
            if ( grid[ny][nx] != NULL )
                continue;

            for ( v = 0; v < visited_count; v++ )
            {
                if ( visited_vnums[v] == next_room->vnum )
                {
                    seen = true;
                    break;
                }
            }
            if ( seen || visited_count >= MARAUDER_MAX_CELLS )
                continue;

            grid[ny][nx] = next_room;
            visited_vnums[visited_count++] = next_room->vnum;
            if ( nx < min_x ) min_x = nx;
            if ( nx > max_x ) max_x = nx;
            if ( ny < min_y ) min_y = ny;
            if ( ny > max_y ) max_y = ny;

            if ( q_tail < MARAUDER_MAX_CELLS )
            {
                queue[q_tail].room = next_room;
                queue[q_tail].x = nx;
                queue[q_tail].y = ny;
                queue[q_tail].dist = cur.dist + 1;
                q_tail++;
            }
        }
    }

    /* Scan every mapped room for players, trainers, services, and notable mobs. */
    for ( i = 0; i < q_tail; i++ )
    {
        ROOM_INDEX_DATA *rm = queue[i].room;
        CHAR_DATA *rch;

        for ( rch = rm->people; rch != NULL; rch = rch->next_in_room )
        {
            bool hid = false;
            bool stl = false;
            bool snk = false;
            bool inv = false;
            char tag[32];
            MARAUDER_KIND kind;
            MARAUDER_SIGHTING s;

            if ( !marauder_can_spot( ch, rch, &hid, &stl, &snk, &inv ) )
                continue;
            kind = marauder_classify( ch, rch, tag, sizeof(tag) );
            if ( kind == MKIND_NONE )
                continue;

            if ( tile_kind[queue[i].y][queue[i].x] == MKIND_NONE
            ||   kind < tile_kind[queue[i].y][queue[i].x] )
                tile_kind[queue[i].y][queue[i].x] = kind;

            memset( &s, 0, sizeof(s) );
            s.kind = kind;
            s.dx = queue[i].x - center;
            s.dy = queue[i].y - center;
            s.dist = queue[i].dist;
            s.hidden_reveal = hid;
            s.stealth_reveal = stl;
            s.sneak_reveal = snk;
            s.invis_reveal = inv;
            marauder_clean_name(
                IS_NPC( rch ) ? rch->short_descr : rch->name,
                s.who, sizeof(s.who) );
            toc_strlcpy( s.tag, tag, sizeof(s.tag) );
            marauder_clean_name( rm->name, s.room_name, sizeof(s.room_name) );
            marauder_insert_sighting( sightings, &sighting_count, &sighting_dropped, &s );
        }

        /* A recovery quest's prize, on the floor or carried here. */
        if ( !IS_NPC( ch ) && IS_SET( ch->act, PLR_QUESTOR ) && ch->questobj > 0 )
        {
            OBJ_DATA *prize = marauder_quest_item( ch, rm->contents, 0 );
            MARAUDER_SIGHTING s;

            for ( rch = rm->people; prize == NULL && rch != NULL; rch = rch->next_in_room )
                if ( IS_NPC( rch ) )
                    prize = marauder_quest_item( ch, rch->carrying, 0 );
            if ( prize != NULL )
            {
                if ( tile_kind[queue[i].y][queue[i].x] == MKIND_NONE
                ||   MKIND_QUEST_ITEM < tile_kind[queue[i].y][queue[i].x] )
                    tile_kind[queue[i].y][queue[i].x] = MKIND_QUEST_ITEM;
                memset( &s, 0, sizeof(s) );
                s.kind = MKIND_QUEST_ITEM;
                s.dx = queue[i].x - center;
                s.dy = queue[i].y - center;
                s.dist = queue[i].dist;
                marauder_clean_name( prize->short_descr, s.who, sizeof(s.who) );
                toc_strlcpy( s.tag, "Quest Item", sizeof(s.tag) );
                marauder_clean_name( rm->name, s.room_name, sizeof(s.room_name) );
                marauder_insert_sighting( sightings, &sighting_count, &sighting_dropped, &s );
            }
        }
    }

    marauder_area_name( ch->in_room->area, area_clean, sizeof(area_clean) );
    marauder_clean_name( ch->in_room->name, room_clean, sizeof(room_clean) );

    if ( screenreader )
    {
        dstring_printf( out,
            "The Marauder's Map (%dx%d%s) -- %s (%s).\n\r",
            side, side, awake ? ", awakened" : "",
            room_clean, area_clean );
    }
    else
    {
        dstring_printf( out,
            "{09.-[ The Marauder's Map ]----------------------------------------.{00\n\r"
            "{09|{00  {0D%s{00  {0B(%s, %dx%d%s){00\n\r"
            "{09'----------------------------------------------------------------'{00\n\r",
            room_clean, area_clean, side, side,
            awake ? ", awakened" : "" );

        for ( y = min_y; y <= max_y; y++ )
        {
            dstring_append_cstr( out, "  " );
            for ( x = min_x; x <= max_x; x++ )
            {
                ROOM_INDEX_DATA *rm = grid[y][x];
                int east_link = ( x < max_x )
                    ? marauder_pair_link( ch, rm, grid[y][x + 1], DIR_EAST, DIR_WEST )
                    : 0;

                if ( rm == NULL )
                {
                    dstring_append_cstr( out, "   " );
                }
                else if ( x == center && y == center )
                {
                    dstring_append_cstr( out, "{09[@]{00" );
                }
                else
                {
                    MARAUDER_KIND tk = tile_kind[y][x];
                    bool has_up = false, has_down = false;

                    if ( tk != MKIND_NONE )
                    {
                        dstring_printf( out, "%s[%c]{00",
                                        marauder_kind_colour( ch, tk ),
                                        marauder_kind_glyph( tk ) );
                    }
                    else if ( marauder_room_has_stairs( ch, rm, &has_up, &has_down ) )
                    {
                        char st = ( has_up && has_down ) ? '%' : has_up ? '^' : 'v';
                        dstring_printf( out, "{10[%c]{00", st );
                    }
                    else
                    {
                        dstring_printf( out, "%s[.]{00",
                                        marauder_sector_colour( rm->sector_type ) );
                    }
                }

                if ( x < max_x )
                {
                    if ( east_link == 2 )
                        dstring_append_cstr( out, "{0D+{00" );
                    else if ( east_link == 1 )
                        dstring_append_cstr( out, "{0B-{00" );
                    else
                        dstring_append_cstr( out, " " );
                }
            }
            dstring_append_cstr( out, "\n\r" );

            if ( y < max_y )
            {
                dstring_append_cstr( out, "  " );
                for ( x = min_x; x <= max_x; x++ )
                {
                    int south_link = marauder_pair_link(
                        ch, grid[y][x], grid[y + 1][x], DIR_SOUTH, DIR_NORTH );

                    if ( south_link == 2 )
                        dstring_append_cstr( out, " {0D+{00 " );
                    else if ( south_link == 1 )
                        dstring_append_cstr( out, " {0B|{00 " );
                    else
                        dstring_append_cstr( out, "   " );

                    if ( x < max_x )
                        dstring_append_cstr( out, " " );
                }
                dstring_append_cstr( out, "\n\r" );
            }
        }

        dstring_printf( out,
            "\n\r  {09@{00 You  {04P{00 Player  {12!{00 Boss/Quest  %s!{00 Mini Boss  %s!{00 Hostile\n\r"
            "  {0D*{00 Rare NPC  {04?{00 Questmaster  {11+{00 Healer  {05T{00 Trainer  {0D${00 Shop  {10^/v{00 Stairs\n\r",
            marauder_kind_colour( ch, MKIND_MINIBOSS ),
            marauder_kind_colour( ch, MKIND_HOSTILE ) );
    }

    if ( sighting_count == 0 )
    {
        dstring_append_cstr( out, "\n\r  No moving footsteps or notable figures nearby.\n\r" );
    }
    else
    {
        dstring_append_cstr( out, screenreader ? "Nearby:\n\r" : "\n\r  {09Footsteps & Sightings:{00\n\r" );
        for ( i = 0; i < sighting_count; i++ )
        {
            char offset[24];
            char stealth[64];

            marauder_offset_label( sightings[i].dx, sightings[i].dy, offset, sizeof(offset) );
            stealth[0] = '\0';
            if ( sightings[i].stealth_reveal )
                toc_strlcat( stealth, ", stealthed", sizeof(stealth) );
            if ( sightings[i].hidden_reveal )
                toc_strlcat( stealth, ", hidden", sizeof(stealth) );
            if ( sightings[i].sneak_reveal )
                toc_strlcat( stealth, ", sneaking", sizeof(stealth) );
            if ( sightings[i].invis_reveal )
                toc_strlcat( stealth, ", invisible", sizeof(stealth) );

            if ( screenreader )
            {
                dstring_printf( out, "  %s (%s%s) -- %s in %s.\n\r",
                                sightings[i].who, sightings[i].tag, stealth,
                                offset, sightings[i].room_name );
            }
            else
            {
                dstring_printf( out, "  %s%c{00  %-24s {0B[%s%s]{00  %-7s {0B(%s){00\n\r",
                                marauder_kind_colour( ch, sightings[i].kind ),
                                marauder_kind_glyph( sightings[i].kind ),
                                sightings[i].who,
                                sightings[i].tag, stealth,
                                offset, sightings[i].room_name );
            }
        }
        if ( sighting_dropped > 0 )
        {
            dstring_printf( out, "  ...and %d more nearby.\n\r", sighting_dropped );
        }
    }
}

/*
 * Whether ARGUMENT names the Marauder's Map held in hand. LOOK and READ ask
 * this before any other map: one carried with a Hyrule dungeon map drew
 * the dungeon whatever room you were in (Dec 11, 2026), "map" naming both.
 */
bool marauder_map_held_named( CHAR_DATA *ch, const char *argument )
{
    OBJ_DATA *held;
    char arg_buf[MAX_INPUT_LENGTH];
    char arg[MAX_INPUT_LENGTH];

    if ( ch == NULL || argument == NULL || argument[0] == '\0' )
        return false;
    toc_strlcpy( arg_buf, argument, sizeof(arg_buf) );
    one_argument( arg_buf, arg );
    held = get_eq_char( ch, WEAR_HOLD );
    return arg[0] != '\0' && marauder_map_is( held ) && is_name( arg, held->name );
}

bool marauder_map_look( CHAR_DATA *ch, const char *argument )
{
    OBJ_DATA *held;
    OBJ_DATA *obj = NULL;
    DString out;
    char arg_buf[MAX_INPUT_LENGTH];
    char arg[MAX_INPUT_LENGTH];

    if ( ch == NULL || ch->in_room == NULL || argument == NULL || argument[0] == '\0' )
        return false;

    toc_strlcpy( arg_buf, argument, sizeof(arg_buf) );
    one_argument( arg_buf, arg );
    if ( arg[0] == '\0' )
        return false;

    held = get_eq_char( ch, WEAR_HOLD );
    if ( marauder_map_is( held ) && is_name( arg, held->name ) )
        obj = held;
    if ( obj == NULL )
    {
        OBJ_DATA *cand = get_obj_carry( ch, arg );
        if ( marauder_map_is( cand ) )
            obj = cand;
    }
    if ( obj == NULL )
    {
        OBJ_DATA *cand = get_obj_wear( ch, arg );
        if ( marauder_map_is( cand ) )
            obj = cand;
    }
    if ( obj == NULL )
    {
        OBJ_DATA *cand = get_obj_here( ch, arg );
        if ( marauder_map_is( cand ) )
            obj = cand;
    }
    if ( obj == NULL )
        return false;

    if ( !IS_NPC( ch ) && IS_AFFECTED( ch, AFF_BLIND )
    &&   !IS_SET( ch->act, PLR_HOLYLIGHT ) && !triforce_sight( ch ) )
    {
        send_to_char( "You can't see a thing!\n\r", ch );
        return true;
    }

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    marauder_render( ch, marauder_map_awake( ch ), &out );
    send_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
    return true;
}
