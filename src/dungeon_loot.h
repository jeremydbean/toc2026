/*
 * dungeon_loot.h -- the dungeons' loot, gems and jeweler, wave B part 1
 * (wiki/dungeon-design.md, sections 4 and 5; AGENTS.md, "Dungeons: wave B
 * loot and gems"). dungeon_loot.c makes the pieces and gems and keeps the
 * sockets; jeweler.c is Mirabel Ashgrove's SOCKET and UNSOCKET.
 *
 * Include merc.h first.
 */
#ifndef DUNGEON_LOOT_H
#define DUNGEON_LOOT_H

/* Vnums beside dungeon.h's: the two consumables and the 70 gems, one a
   type and grade, 39900 + 10 x (type - 1) + grade. */
#define OBJ_VNUM_DUNGEON_POTION  39837
#define OBJ_VNUM_DUNGEON_SCROLL  39838
#define OBJ_VNUM_DUNGEON_GEM_LO  39900
#define OBJ_VNUM_DUNGEON_GEM_HI  39969
#define DGEM_TYPES               7       /* ruby ... diamond, 1-7 */
#define DGEM_GRADES              10      /* chipped 0 ... Devotan 9 */
#define DGEM_ID( type, grade )   ( (type) * 10 + (grade) )
#define DGEM_TYPE( id )          ( (id) / 10 )
#define DGEM_GRADE( id )         ( (id) % 10 )
#define DLOOT_MAX_SOCKETS        4

/* A socket is an object affect of the non-player skill 'socket' (const.c's
   last row): an empty one has level 0; a filled one level
   the gem's id with the gem's first bonus, and its further bonuses ride
   in affects of level 100 + id; a weapon flag a gem added is one of level
   200, modifier the flag, so UNSOCKET can lift it. All last for ever.
   A hidden affix (rare, epic, legendary) rides in the same skill at level
   DLOOT_HIDDEN_LEVEL_BASE + real_location, location APPLY_NONE (so it
   applies and scores nothing while hidden), modifier the real bonus;
   revealing converts it in place to a normal live affect (type -1).
   gsn_socket is declared in merc.h and defined in dungeon_loot.c. */
#define DLOOT_HIDDEN_LEVEL_BASE     300
#define DLOOT_HIDDEN_PCT_RARE       0.45
#define DLOOT_HIDDEN_PCT_EPIC       0.70
#define DLOOT_HIDDEN_PCT_LEGENDARY  1.00
#define DLOOT_IDENTIFY_FEE_KILLS    3

/* The tuning in force is dungeon.h's dungeon_tuning_table(). */

/* The drops, from dungeon.c. A context names the run and floor for the
   pieces' history lines until it is cleared (run 0). dungeon_drop rolls
   one member's piece, gem and (for an ordinary enemy) consumable into a
   creature (its corpse) or a container; personal ones carry the member's
   name in obj->owner until they take them. */
void  dungeon_loot_context   ( int run_id, int floor, const char *where );
void  dungeon_drop           ( CHAR_DATA *receiver, int level, int gem_level, int source,
                               CHAR_DATA *to_char, OBJ_DATA *to_obj );

/* What the rest of the game asks. */
bool  dungeon_loot_item      ( const OBJ_DATA *obj );   /* a generated piece */
bool  dungeon_gem_object     ( const OBJ_DATA *obj );
bool  dungeon_bound_object   ( const OBJ_DATA *obj );   /* hyrule_bound_object */
bool  dungeon_loot_refused   ( CHAR_DATA *ch, OBJ_DATA *obj );     /* get_obj */
bool  dungeon_holds_personal ( CHAR_DATA *ch, const OBJ_DATA *container ); /* sacrifice */
void  dungeon_loot_taken     ( CHAR_DATA *ch, OBJ_DATA *obj );     /* get_obj */
bool  dungeon_enchant_refused ( CHAR_DATA *ch, OBJ_DATA *obj );    /* the enchants */
bool  dungeon_has_gems       ( const OBJ_DATA *obj );   /* do_sell */
bool  dungeon_loot_staff     ( CHAR_DATA *ch, const char *arg, char *argument );
/* dungeon_tooltip's (dungeon_compare.c) lines for sockets, gems, the
   legendary power and binding; true for a gem, whose card is only this. */
bool  dloot_card             ( CHAR_DATA *ch, OBJ_DATA *obj, bool reader );

/* For the jeweler. */
int   dloot_quality          ( const OBJ_DATA *obj );   /* -1: not a piece */
const char *dloot_quality_name ( int quality );         /* "junk" ... */
int   dloot_aim_class        ( const OBJ_DATA *obj, const CHAR_DATA *fallback );
int   dloot_sockets          ( const OBJ_DATA *obj, int ids[], int max ); /* 0 empty */
int   dgem_id                ( const OBJ_DATA *gem );   /* 0: not a gem */
int   dgem_min_level         ( int id );
const char *dgem_name        ( int id, char *buf, size_t size );
OBJ_DATA *dgem_create        ( int id );
long  dloot_kill_value       ( int level );
long  dloot_unsocket_fee     ( const OBJ_DATA *obj );
long  dloot_identify_fee     ( const OBJ_DATA *obj );
bool  dloot_has_hidden       ( const OBJ_DATA *obj );
bool  dloot_reveal_hidden    ( CHAR_DATA *ch, OBJ_DATA *obj );
/* Would putting gem `id` in socket `index` (dloot_sockets' order) carry the
   piece past its quality's top share for the class it was made for? The
   share of the ceiling it would reach, in percent, in *pct. */
bool  dloot_socket_fits      ( OBJ_DATA *obj, int index, int id, const CHAR_DATA *ch,
                               double *pct );
void  dloot_socket_set       ( OBJ_DATA *obj, int index, int id );
/* The Gear Finder's score of a piece for a class, its ceiling at the
   piece's level, and the top share for its quality (percent). */
double dloot_score           ( const OBJ_DATA *obj, int cls );
double dloot_ceiling_for     ( const OBJ_DATA *obj, int cls );
double dloot_top_share       ( int quality );
double dloot_top_share_for   ( const OBJ_DATA *obj, int quality );

/* A piece's history (LOOK <piece>, act_move.c) as `ch` may read it:
   staff whole; anyone else without the run number and the serial. */
const char *dungeon_history_shown ( const CHAR_DATA *ch, const OBJ_DATA *obj,
                                    const char *text, char *buf, size_t size );

/* Phase 2b, the jeweler's trade (jeweler.c's COMBINE, GEMS, SALVAGE, ADD
   SOCKET and gem shop; prices in tuning.dat's jeweler, salvage and
   gem.shop rows, kills' worth at a level). */
int   dgem_type_named        ( const char *word );       /* 0: none; plurals too */
int   dgem_grade_named       ( const char *word );       /* -1: none */
const char *dgem_type_word   ( int type );
const char *dgem_grade_word  ( int grade );
const char *dgem_plural      ( int type, char *buf, size_t size );
long  dloot_combine_fee      ( int grade );     /* three of grade -> one up; -1 top */
int   dloot_socket_max       ( const OBJ_DATA *obj );
long  dloot_add_socket_fee   ( const OBJ_DATA *obj );
bool  dloot_socket_add       ( OBJ_DATA *obj );
int   dloot_salvage_roll     ( const OBJ_DATA *obj, const CHAR_DATA *ch, int ids[], int max,
                               long *coin );
long  dloot_shop_price       ( int id );        /* -1: not sold */
void  dloot_gem_gained       ( CHAR_DATA *ch, int id );  /* the gem achievements */
void  dungeon_worn_check     ( CHAR_DATA *ch );          /* equip_char */

/* jeweler.c's hooks: COMBINE <gem>|ALL <type> (act_info.c do_combine),
   LIST and BUY at Mirabel (act_obj.c do_list, do_buy). True when handled. */
bool  jeweler_combine        ( CHAR_DATA *ch, char *argument );
bool  jeweler_shop_list      ( CHAR_DATA *ch, char *argument );
bool  jeweler_shop_buy       ( CHAR_DATA *ch, char *argument, int count );

#endif /* DUNGEON_LOOT_H */
