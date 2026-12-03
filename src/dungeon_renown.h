/*
 * dungeon_renown.h -- what the random dungeons pay beyond experience,
 * quest points and loot (owner, 2026-12-02: "expand the dungeons even
 * more. Make this more valuable for players."):
 *
 *   Dungeon Marks   earned a floor cleared and a run finished, more for
 *                   Hard, a Nightmare tier, a party and the first run of
 *                   the day, up to a daily cap (MARKS)
 *   the Warden's shop   Hollis Vane trades Marks for gem pouches, socket
 *                   tokens, portal scrolls, the warden's cache, healing
 *                   draughts and titles (LIST MARKS, BUY <ware>)
 *   REFORGE         Mirabel rerolls one stat line of a dungeon piece
 *                   within its quality's amounts and ceiling
 *   bounties        three daily and one weekly a character, drawn from the
 *                   date and the character (BOUNTY)
 *
 * Every number is a renown.* row of area/dungeon/tuning.dat, checked with
 * the rest of the table. The character's side is merc.h's
 * DUNGEON_RENOWN_DATA, saved as one DRenown line.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_RENOWN_H
#define DUNGEON_RENOWN_H

/* The Warden's goods (area/dungeon.are). */
#define OBJ_VNUM_RENOWN_TOKEN   39880   /* a warden's socket token */
#define OBJ_VNUM_RENOWN_SCROLL  39881   /* a warden's portal scroll */

/* What a kill counts as for a bounty. dungeon.c passes its DROLE_ values
   (dungeon_rules.h: add 0, trash 1, guardian 2, boss 3); champions and
   elites, when packs make them, pass DRENOWN_KILL_ELITE. */
#define DRENOWN_KILL_ELITE      100

/* dungeon.c's hooks, one line each. */
void  dungeon_renown_floor_cleared ( CHAR_DATA *ch, int run_id, bool hard, int party,
                                     bool on_floor );
void  dungeon_renown_run_complete  ( CHAR_DATA *ch, int run_id, bool hard, int party,
                                     const char *theme, long secs, bool on_floor,
                                     bool died );
void  dungeon_renown_kill          ( CHAR_DATA *ch, int kind );
void  dungeon_renown_status        ( CHAR_DATA *ch );          /* DUNGEON STATUS */
bool  dungeon_renown_command       ( CHAR_DATA *ch, const char *arg, char *argument );
/* The renown.* rows of a whole tuning table: present, every field named,
   finite and in range. False with why in err. */
struct dtune_table;
bool  dungeon_renown_validate      ( const struct dtune_table *t, char *err, size_t errsz );
/* dungeon.c's renown block: whether a theme of that key is loaded. */
bool  dungeon_renown_theme_loaded  ( const char *key );

/* Nightmare tiers: the percent more Marks a tier pays (renown.marks tier
   a tier; 0 for tier 0 or below), and the tier a run is at, which the
   tier code sets when it starts one (none set = 0). */
int   dungeon_renown_tier_bonus    ( int tier );
void  dungeon_renown_run_tier      ( int run_id, int tier );
/* Champions and elites exist: the "slay N champions or elites" bounty may
   be drawn (packs call this at boot when they make them). */
void  dungeon_renown_enable_elites ( void );

/* jeweler.c: a piece salvaged (bounties), and ADD SOCKET's token. */
void  dungeon_renown_salvaged      ( CHAR_DATA *ch );
bool  dungeon_renown_token_pays    ( CHAR_DATA *ch, CHAR_DATA *jeweler, OBJ_DATA *obj );
/* dungeon_portal.c: a portal scroll gives a second portal on a floor. */
bool  dungeon_renown_portal_scroll ( CHAR_DATA *ch );
/* act_obj.c: LIST and BUY at Hollis Vane. True when handled. */
bool  dungeon_renown_shop_list     ( CHAR_DATA *ch, char *argument );
void  dungeon_renown_shop_hint     ( CHAR_DATA *ch );
bool  dungeon_renown_shop_buy      ( CHAR_DATA *ch, char *argument, int count );
/* save.c: the DRenown line. */
void  dungeon_renown_save          ( CHAR_DATA *ch, FILE *fp );
void  dungeon_renown_read          ( CHAR_DATA *ch, FILE *fp );

#endif /* DUNGEON_RENOWN_H */
