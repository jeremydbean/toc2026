/*
 * dungeon_portal.c -- the random dungeons' town portal, phase 3b
 * (wiki/dungeon-design.md, sections 10 and 12; AGENTS.md, "Dungeons phase
 * 3b").
 *
 * The design named a town portal for phase 3 and left it unspecified; the
 * rules filled in (2026-12-02):
 *   - DUNGEON PORTAL inside a run: a run member, standing, not fighting,
 *     the boss still alive, once a floor. The portal opens, the member (and
 *     a pet beside them) steps through to the warden's hall, and it waits
 *     there DPORTAL_MINUTES ticks (a tick is a minute; counted by
 *     dungeon_update, so the test clock's TESTCLOCK TICK drives it).
 *   - DUNGEON PORTAL (or DUNGEON RETURN) in the hall while it waits: back to
 *     the very room it opened in, if that room is still the run's, else the
 *     start of the party's floor. Once: the portal closes behind them.
 *   - Vault keys and the tattered map never go through: they are left in
 *     the room the portal opened in (the rule of dungeon_strip_keys -- they
 *     never leave a run -- without destroying them, since the member comes
 *     back for them).
 *   - While a portal waits, its member counts as inside: a solo run does
 *     not collapse as "nobody inside" until the portal closes.
 *   - Every open, return and expiry is a `portal` row of the run's detail
 *     log, by serial.
 * Nothing is saved: runs never outlive a reboot.
 */
#include <sys/types.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "dungeon.h"
#include "dungeon_map.h"
#include "dungeon_portal.h"
#include "dungeon_renown.h"   /* renown: a portal scroll, a second portal */

#define DPORTAL_MAX ( DUNGEON_MAX_RUNS * DUNGEON_MAX_PARTY )

typedef struct dportal
{
    int    run_id;              /* 0: a free slot */
    char   name[32];
    int    serial;
    int    floor;               /* where it opened, 0-based */
    int    vnum;
    int    ticks;               /* left while open: one a tick (a minute) */
    bool   open;
    int    used;                /* floors a portal was opened on, a bit each */
} DPORTAL;

static DPORTAL dportals[DPORTAL_MAX];

static DPORTAL *dportal_of( int run_id, const char *name, bool make )
{
    DPORTAL *free_slot = NULL;
    int i;

    for ( i = 0; i < DPORTAL_MAX; i++ )
    {
        if ( dportals[i].run_id == 0 )
        {
            if ( free_slot == NULL )
                free_slot = &dportals[i];
            continue;
        }
        if ( dportals[i].run_id == run_id && !str_cmp( dportals[i].name, name ) )
            return &dportals[i];
    }
    if ( !make || free_slot == NULL )
        return NULL;
    memset( free_slot, 0, sizeof(*free_slot) );
    free_slot->run_id = run_id;
    toc_strlcpy( free_slot->name, name, sizeof(free_slot->name) );
    return free_slot;
}

static void dportal_log( const DPORTAL *p, const char *action, int extra )
{
    char fields[160];

    snprintf( fields, sizeof(fields), "member=%d floor=%d action=%s left=%d", p->serial,
              p->floor + 1, action, extra );
    dungeon_log_event( p->run_id, "portal", fields );
}

static CHAR_DATA *dportal_char( const char *name )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    FOR_EACH_CHARACTER( iter, wch )
        if ( !IS_NPC(wch) && wch->name != NULL && !str_cmp( wch->name, name ) )
            return wch;
    return NULL;
}

static bool dportal_stays( const OBJ_DATA *obj )
{
    return dungeon_map_item_is( obj )
        || ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_DUNGEON_KEY );
}

/* Keys and maps at any depth of a list, into the room; how many. */
static int dportal_leave_list( CHAR_DATA *ch, OBJ_DATA *list, ROOM_INDEX_DATA *room )
{
    OBJ_DATA *obj, *next;
    int n = 0;

    for ( obj = list; obj != NULL; obj = next )
    {
        next = obj->next_content;
        if ( dportal_stays( obj ) )
        {
            if ( ch != NULL )
                act( "$p stays behind: the portal will not carry it.", ch, obj, NULL, TO_CHAR );
            if ( obj->carried_by != NULL )
                obj_from_char( obj );
            else if ( obj->in_obj != NULL )
                obj_from_obj( obj );
            obj_to_room( obj, room );
            n++;
            continue;
        }
        if ( obj->contains != NULL )
            n += dportal_leave_list( ch, obj->contains, room );
    }
    return n;
}

static int dportal_leave_behind( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *room = ch->in_room;
    CHAR_DATA *pet = ch->pet;
    int n;

    n = dportal_leave_list( ch, ch->carrying, room );
    if ( pet != NULL && pet->in_room == room )      /* the pet goes too (dungeon_move) */
        n += dportal_leave_list( ch, pet->carrying, room );
    return n;
}

/* Inside the run: open one and step through. */
static void dportal_open( CHAR_DATA *ch, const DUNGEON_PORTAL_INFO *info )
{
    DPORTAL *p;
    ROOM_INDEX_DATA *hall = dungeon_portal_hall();
    char buf[MAX_STRING_LENGTH];
    int left;

    if ( info->complete )
    {
        send_to_char( "The boss is slain and the light home is open: DUNGEON LEAVE.\n\r", ch );
        return;
    }
    if ( ch->fighting != NULL )
    {
        send_to_char( "Not while you are fighting.\n\r", ch );
        return;
    }
    if ( ch->position < POS_STANDING )
    {
        send_to_char( "Stand up first.\n\r", ch );
        return;
    }
    if ( ( p = dportal_of( info->run_id, ch->name, true ) ) == NULL || hall == NULL )
    {
        send_to_char( "The air will not open here.\n\r", ch );
        return;
    }
    if ( info->floor >= 0 && info->floor < 31 && ( p->used & ( 1 << info->floor ) )
    &&   !dungeon_renown_portal_scroll( ch ) )      /* renown: a Warden's portal scroll */
    {
        send_to_char( "You have opened a portal on this floor already: one a floor.\n\r", ch );
        return;
    }
    p->serial = info->serial;
    p->floor = info->floor;
    p->vnum = ch->in_room->vnum;
    p->open = true;
    p->ticks = DPORTAL_MINUTES;
    if ( info->floor >= 0 && info->floor < 31 )
        p->used |= 1 << info->floor;
    left = dportal_leave_behind( ch );
    send_to_char( "You trace the way home in the air.  A shimmering portal opens, and you "
                  "step through.\n\r", ch );
    act( "$n traces a sign in the air; a shimmering portal opens, and $e steps through it.",
         ch, NULL, NULL, TO_ROOM );
    dungeon_portal_go( ch, hall );
    snprintf( buf, sizeof(buf), "Your portal waits here for %d minutes: DUNGEON PORTAL takes you "
              "back to where you stood, once.\n\r", DPORTAL_MINUTES );
    send_to_char( buf, ch );
    dportal_log( p, "open", left );
}

/* In the hall, with one waiting: back through it. */
static bool dportal_back( CHAR_DATA *ch, const DUNGEON_PORTAL_INFO *info, DPORTAL *p )
{
    ROOM_INDEX_DATA *to;

    if ( ch->in_room != dungeon_portal_hall() )
    {
        send_to_char( "Your portal waits in the warden's hall.\n\r", ch );
        return true;
    }
    if ( ch->fighting != NULL || ch->position < POS_STANDING )
    {
        send_to_char( "Stand up and stop fighting first.\n\r", ch );
        return true;
    }
    if ( info->over || ( to = dungeon_portal_room( info->run_id, p->vnum ) ) == NULL )
    {
        p->open = false;
        send_to_char( "That run is over; your portal flickers out.\n\r", ch );
        return true;
    }
    p->open = false;
    send_to_char( "You step back through your portal.\n\r", ch );
    dungeon_portal_go( ch, to );
    dportal_log( p, to->vnum == p->vnum ? "back" : "back-entry", 0 );
    return true;
}

void dungeon_portal( CHAR_DATA *ch )
{
    DUNGEON_PORTAL_INFO info;
    DPORTAL *p;

    if ( ch == NULL || IS_NPC(ch) || !dungeon_portal_member( ch, &info ) )
    {
        send_to_char( "You are not in a dungeon.\n\r", ch );
        return;
    }
    if ( info.inside )
    {
        dportal_open( ch, &info );
        return;
    }
    if ( ( p = dportal_of( info.run_id, ch->name, false ) ) != NULL && p->open )
    {
        dportal_back( ch, &info, p );
        return;
    }
    send_to_char( "You have no portal open.  DUNGEON RETURN takes you back to the start of "
                  "your floor.\n\r", ch );
}

bool dungeon_portal_return( CHAR_DATA *ch )
{
    DUNGEON_PORTAL_INFO info;
    DPORTAL *p;

    if ( ch == NULL || IS_NPC(ch) || !dungeon_portal_member( ch, &info ) || info.inside
    ||   ( p = dportal_of( info.run_id, ch->name, false ) ) == NULL || !p->open
    ||   ch->in_room != dungeon_portal_hall() )
        return false;
    return dportal_back( ch, &info, p );
}

int dungeon_portal_minutes( CHAR_DATA *ch )
{
    DUNGEON_PORTAL_INFO info;
    DPORTAL *p;

    if ( ch == NULL || IS_NPC(ch) || !dungeon_portal_member( ch, &info ) || info.inside
    ||   ( p = dportal_of( info.run_id, ch->name, false ) ) == NULL || !p->open )
        return 0;
    return UMAX( 0, p->ticks );
}

void dungeon_portal_status( CHAR_DATA *ch )
{
    char buf[256];
    int left = dungeon_portal_minutes( ch );

    if ( left <= 0 )
        return;
    snprintf( buf, sizeof(buf), "Your portal waits in the warden's hall for %d more minute%s: "
              "DUNGEON PORTAL there takes you back to where you stood.\n\r", left,
              left == 1 ? "" : "s" );
    send_to_char( buf, ch );
}

void dungeon_portal_tick( void )
{
    int i;

    for ( i = 0; i < DPORTAL_MAX; i++ )
    {
        DPORTAL *p = &dportals[i];
        CHAR_DATA *ch;
        DUNGEON_PORTAL_INFO info;

        if ( p->run_id == 0 )
            continue;
        if ( !dungeon_map_run_live( p->run_id ) )
        {
            memset( p, 0, sizeof(*p) );         /* the run is gone */
            continue;
        }
        if ( !p->open )
            continue;
        if ( !dungeon_portal_still_member( p->run_id, p->name ) )
        {
            p->open = false;                    /* they left the run */
            continue;
        }
        ch = dportal_char( p->name );
        if ( ch != NULL && dungeon_portal_member( ch, &info ) && info.inside )
        {
            p->open = false;                    /* back in another way */
            continue;
        }
        if ( --p->ticks <= 0 )
        {
            p->open = false;
            if ( ch != NULL )
                send_to_char( "Your portal flickers out.  DUNGEON RETURN still takes you to "
                              "the start of your floor.\n\r", ch );
            dportal_log( p, "expired", 0 );
        }
    }
}

bool dungeon_portal_holds( int run_id )
{
    int i;

    for ( i = 0; i < DPORTAL_MAX; i++ )
        if ( dportals[i].run_id == run_id && dportals[i].open && dportals[i].ticks > 0
        &&   dungeon_portal_still_member( run_id, dportals[i].name ) )
            return true;
    return false;
}
