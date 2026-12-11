#ifndef HP_TRIAL_H
#define HP_TRIAL_H

#include "merc.h"

/* Trial stages */
#define HP_TRIAL_STAGE_RIDDLE   0
#define HP_TRIAL_STAGE_POTIONS  1
#define HP_TRIAL_STAGE_SPELL    2
#define HP_TRIAL_STAGE_COUNT    3

/* Base prize weights (sum = 100): common 50, mid 28, rare 14, ultra 8. */
#define HP_PRIZE_WEIGHT_SNACK     26
#define HP_PRIZE_WEIGHT_WATER     24
#define HP_PRIZE_WEIGHT_HOLLY     15
#define HP_PRIZE_WEIGHT_WILLOW    13
#define HP_PRIZE_WEIGHT_MARAUDER   8
#define HP_PRIZE_WEIGHT_VINEWOOD   6
#define HP_PRIZE_WEIGHT_HANDBAG    4
#define HP_PRIZE_WEIGHT_ELDER      4

/* Prize wands (quest1.are): unlimited uses, one long cooldown each.
   The time the wand is ready again is kept in value[4] (saved). */
#define OBJ_VNUM_WAND_HOLLY     20310   /* identify */
#define OBJ_VNUM_WAND_WILLOW    20311   /* fly, detect invis, pass door */
#define OBJ_VNUM_WAND_VINEWOOD  20312   /* sanctuary */
#define OBJ_VNUM_WAND_ELDER     20313   /* heal, sanctuary, haste */
#define HP_WAND_CAST_LEVEL         50
#define HP_WAND_COOLDOWN_HOLLY     ( 15 * 60 )
#define HP_WAND_COOLDOWN_WILLOW    ( 30 * 60 )
#define HP_WAND_COOLDOWN_VINEWOOD  ( 60 * 60 )
#define HP_WAND_COOLDOWN_ELDER     ( 120 * 60 )
#define HP_ELDER_CURSE_COOLDOWN    ( 7 * 24 * 60 * 60 )

/* Duplicate-aware multiplier for unowned prizes when 1..3 prizes are owned */
#define HP_PRIZE_UNOWNED_MULT      3
#define HP_PRIZE_OWNED_WEIGHT      1

bool             hp_trial_active( const CHAR_DATA *ch );
bool             hp_trial_refuses( CHAR_DATA *ch );
ROOM_INDEX_DATA *hp_trial_hold_room( CHAR_DATA *ch, ROOM_INDEX_DATA *to );
void             hp_trial_on_quit( CHAR_DATA *ch );
bool             hp_trial_envelope_look( CHAR_DATA *ch, const char *arg );
bool             hp_wand_is_prize( const OBJ_DATA *obj );
int              hp_wand_cooldown_left( const OBJ_DATA *obj );
bool             hp_wand_zap( CHAR_DATA *ch, char *arg );
int              hp_elder_curse_left( const OBJ_DATA *obj );
void             hp_elder_wand_say( CHAR_DATA *ch, const char *said );
bool             hp_trial_char_owns_vnum( const CHAR_DATA *ch, int vnum );
int              hp_trial_pick_prize_vnum( const CHAR_DATA *ch, int roll_override );

#endif /* HP_TRIAL_H */
