/*
 * dungeon_portal.h -- the random dungeons' town portal and the Oracle's
 * live dungeon context, phase 3b (wiki/dungeon-design.md, sections 10 and
 * 12; AGENTS.md, "Dungeons phase 3b").
 *
 * DUNGEON PORTAL, inside a run, opens a shimmering portal and takes the
 * member to the warden's hall; it waits there DPORTAL_MINUTES, and DUNGEON
 * PORTAL (or RETURN) in the hall takes them back to the room they left,
 * once. One a floor for each member, never in a fight, never once the boss
 * is dead; vault keys and the tattered map stay behind in that room. While
 * a portal waits, the run counts its member as inside (no collapse).
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_PORTAL_H
#define DUNGEON_PORTAL_H

#define DPORTAL_MINUTES 10

/* A member's run as the portal needs it (dungeon.c's phase 3b hooks). */
typedef struct dungeon_portal_info
{
    int  run_id;
    int  serial;
    int  current;       /* the party's floor, 0-based */
    int  floor;         /* the floor ch stands on, or -1 outside the run */
    bool inside;
    bool complete;      /* the boss is dead */
    bool over;          /* complete, or out of time: no way back down */
} DUNGEON_PORTAL_INFO;

/* dungeon.c, its "phase 3b hooks" block. */
bool  dungeon_portal_member  ( CHAR_DATA *ch, DUNGEON_PORTAL_INFO *out );
bool  dungeon_portal_still_member ( int run_id, const char *name );
/* The room a portal opened in, if it is still that run's; else the start
   of the run's floor now; NULL when the run is gone. */
ROOM_INDEX_DATA *dungeon_portal_room ( int run_id, int vnum );
/* Through a portal: into the run (the floor marked as set foot on, any
   vault rolls owed made) or out to the hall. */
void  dungeon_portal_go      ( CHAR_DATA *ch, ROOM_INDEX_DATA *to );
ROOM_INDEX_DATA *dungeon_portal_hall ( void );
/* oracle.c: "dungeon=...;" for the question's STATE, or "" (nothing to say). */
void  dungeon_oracle_state   ( CHAR_DATA *ch, char *out, size_t size );

/* dungeon_portal.c. */
void  dungeon_portal         ( CHAR_DATA *ch );        /* DUNGEON PORTAL */
bool  dungeon_portal_return  ( CHAR_DATA *ch );        /* DUNGEON RETURN in the hall */
void  dungeon_portal_status  ( CHAR_DATA *ch );        /* DUNGEON STATUS's line */
void  dungeon_portal_tick    ( void );                 /* dungeon_update */
bool  dungeon_portal_holds   ( int run_id );           /* a portal keeps it open */
/* Minutes left on ch's open portal, 0 for none (the Oracle's context). */
int   dungeon_portal_minutes ( CHAR_DATA *ch );

#endif /* DUNGEON_PORTAL_H */
