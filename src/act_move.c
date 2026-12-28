/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/

#if defined(macintosh)
#include <types.h>
#include <time.h>
#else
#include <sys/types.h>
#include <sys/time.h>
#endif
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include "merc.h"
#include "hp_trial.h"
#include "marauder.h"
#include "interp.h"
#include "dungeon.h"
#include "dungeon_loot.h"   /* dungeon_history_shown */
#include "dungeon_events.h" /* dungeon events: ambushes, traps, chests */

/* command procedures needed */
DECLARE_DO_FUN(do_look		);
DECLARE_DO_FUN(do_recall	);
DECLARE_DO_FUN(do_stand		);
DECLARE_DO_FUN(do_wear          );
DECLARE_DO_FUN(do_dismount      );
DECLARE_DO_FUN( do_exits        );

char *	const	dir_name	[]		=
{
    "north", "east", "south", "west", "up", "down",
    "northeast", "northwest", "southeast", "southwest"
};

char *	const	arrive_dir_name	[]		=
{
    "the south", "the west", "the north", "the east", "below", "above",
    "the northeast", "the northwest", "the southeast", "the southwest"
};

char *	const	depart_dir_name	[]		=
{
    "the north", "the east", "the south", "the west", "up", "down",
    "the northeast", "the northwest", "the southeast", "the southwest"
};

const	int16_t	rev_dir		[]		=
{
    2, 3, 0, 1, 5, 4, 9, 8, 7, 6
};

const	int16_t	movement_loss	[SECT_MAX]	=
{
    1, 2, 2, 3, 4, 6, 4, 6, 6, 10, 4, 4
};

char *  const   sector_type     []              =
{
  "Inside",     "City",         "Field",      "Forest",
  "Hills",      "Mountains",    "Water-Swim", "Water-Noswim",
  "Underwater", "Air",          "Desert",     "Underground",
  "Max"
};


/*
 * Local functions.
 */
int	find_door	args( ( CHAR_DATA *ch, char *argument ) );
bool	has_key		args( ( CHAR_DATA *ch, int key ) );
void    do_search       args( ( CHAR_DATA *ch, char * argument ) );
static bool recall_misfires( CHAR_DATA *ch, int chance, bool fated, bool sure );
void    trapped         args( ( CHAR_DATA *ch, OBJ_DATA *obj, int trap ) );
void    do_riding       args( ( CHAR_DATA *ch, int door, bool skip_special_check) );
void    show_list_to_char       args( ( OBJ_DATA *list, CHAR_DATA *ch,
                                    bool fShort, bool fShowNothing ) );
void    show_pit_list_to_char   args( ( OBJ_DATA *list, CHAR_DATA *ch,
                                    char *key_type, char *key_word,
                                    bool fShort, bool fShowNothing ) );
void    show_char_to_char_1     args( ( CHAR_DATA *victim, CHAR_DATA *ch ) );
void    show_char_to_char       args( ( CHAR_DATA *list, CHAR_DATA *ch ) );
bool    check_blind             args( ( CHAR_DATA *ch ) );

#define HYRULE_ROOM_MIN             30200
#define HYRULE_ROOM_MAX             30799
#define HYRULE_SMALL_KEY_VNUM       30227
#define HYRULE_RAFT_VNUM            30411
#define HYRULE_STEPLADDER_VNUM      30412
#define HYRULE_MAGICAL_KEY_VNUM     30416
#define HYRULE_TRIFORCE_FIRST_VNUM  30400
#define HYRULE_TRIFORCE_LAST_VNUM   30407
#define HYRULE_REPAIR_TOKEN_FIRST   30555


/*
 * Global to this procedure only variables
 */
static int runner = 0; /* used for function do_run and move_char */
static bool shove = false;   /* used for shove in move_char */

static bool is_hyrule_room( ROOM_INDEX_DATA *room )
{
    return room != NULL
        && room->vnum >= HYRULE_ROOM_MIN
        && room->vnum <= HYRULE_ROOM_MAX;
}

/*
 * The order of Hyrule's dungeons.
 *
 * Each dungeon is done in turn, and each needs something only the one
 * before it gives. Two gates per dungeon, both asked of the character
 * who is moving, so nobody can hold a door open for anybody else:
 *
 *   - its entrance: coming in from outside the dungeon needs the
 *     previous dungeon's Triforce piece (or The Triforce, made whole,
 *     which is all nine);
 *   - its guardian's chamber: coming in from inside the dungeon,
 *     anywhere but the treasure room behind it, needs a tool found
 *     before it, where the NES keeps it (TOOL_SOURCES in the generator).
 *
 * Every boss drops its dungeon's key; the key opens the treasure room
 * behind the boss and the chest in it, and the chest holds the piece. scripts/build_hyrule_area.py
 * places all of it and wiki/hyrule-area.md has the plan as a table;
 * tests/test_hyrule_progression.py holds this table to both.
 *
 * Carrying means in the inventory, worn, or one bag down -- never the
 * stash, which is not on the character. Staff pass by level, and a pet or
 * a charmed follower is asked about its master. The piece vnums are
 * HYRULE_PIECE_FIRST_VNUM to HYRULE_PIECE_LAST_VNUM in merc.h.
 */

/* HYRULE_DUNGEON_GATE is in merc.h: the dungeon maps and compasses in
   hyrule.c read the same rows through hyrule_dungeon_gate(). */
static const HYRULE_DUNGEON_GATE hyrule_progress_gate[] =
{
    { 1, 30400, 30417, 30401, 30413, 30414,
      0, NULL,
      0, 0, NULL },
    { 2, 30418, 30435, 30418, 30435, 30434,
      30400,
      "A seal shaped like the Triforce bars the way into the Moon. It opens\n\r"
      "only for one who carries the first Triforce piece, from Level 1: The\n\r"
      "Eagle.  Hyrule's dungeons are done in order.\n\r",
      30232, 30410,
      "A lever on the far side of a pit holds Dodongo's door shut. Throw a\n\r"
      "boomerang to trip it -- Level 1's goriyas carry one.\n\r" },
    { 3, 30436, 30454, 30437, 30449, 30451,
      30401,
      "A seal shaped like the Triforce bars the way into the Manji. It opens\n\r"
      "only for one who carries the second Triforce piece, from Level 2: The\n\r"
      "Moon.  Hyrule's dungeons are done in order.\n\r",
      30410, 0,
      "A chasm far too wide for a thrown stick lies before Manhandla's door,\n\r"
      "and its lever is on the far side.  Only the Magical Boomerang, which\n\r"
      "Level 2's goriyas carry, flies far enough to trip it.\n\r" },
    { 4, 30455, 30475, 30456, 30470, 30474,
      30402,
      "A seal shaped like the Triforce bars the way into the Snake. It opens\n\r"
      "only for one who carries the third Triforce piece, from Level 3: The\n\r"
      "Manji.  Hyrule's dungeons are done in order.\n\r",
      30411, 0,
      "Black water floods the hall before the Gleeok's lair.  The water is too\n\r"
      "deep to cross without the raft from Level 3's cellar.\n\r" },
    { 5, 30476, 30499, 30476, 30489, 30493,
      30403,
      "A seal shaped like the Triforce bars the way into the Lizard. It opens\n\r"
      "only for one who carries the fourth Triforce piece, from Level 4: The\n\r"
      "Snake.  Hyrule's dungeons are done in order.\n\r",
      30412, 0,
      "A one-square moat cuts across Digdogger's doorway, too wide to jump.\n\r"
      "The stepladder from Level 4's cellar would bridge it.\n\r" },
    { 6, 30500, 30525, 30501, 30519, 30524,
      30404,
      "A seal shaped like the Triforce bars the way into the Dragon. It opens\n\r"
      "only for one who carries the fifth Triforce piece, from Level 5: The\n\r"
      "Lizard.  Hyrule's dungeons are done in order.\n\r",
      30222, 0,
      "Gohma's eye is armoured against everything but an arrow, and you have\n\r"
      "no bow to loose one.  The bow is in Level 1's cellar.\n\r" },
    { 7, 30526, 30559, 30527, 30546, 30547,
      30405,
      "A seal shaped like the Triforce bars the way into the Demon. It opens\n\r"
      "only for one who carries the sixth Triforce piece, from Level 6: The\n\r"
      "Dragon.  Hyrule's dungeons are done in order.\n\r",
      30413, 0,
      "Two Digdoggers roll back and forth across the way to the Demon's\n\r"
      "guardian, and no blade moves them.  Only the Recorder from Level 5's\n\r"
      "cellar shrinks them.\n\r" },
    { 8, 30560, 30586, 30562, 30574, 30578,
      30406,
      "A seal shaped like the Triforce bars the way into the Lion. It opens\n\r"
      "only for one who carries the seventh Triforce piece, from Level 7: The\n\r"
      "Demon.  Hyrule's dungeons are done in order.\n\r",
      30414, 0,
      "The way to the Lion's guardian is utterly, unnaturally dark.  You need\n\r"
      "the Red Candle from Level 7's cellar to light it.\n\r" },
    { 9, 30587, 30645, 30590, 30607, 30615,
      30407,
      "A seal shaped like the Triforce bars the way into Death Mountain. It\n\r"
      "opens only for one who carries the eighth Triforce piece, from Level 8:\n\r"
      "The Lion.  Hyrule's dungeons are done in order.\n\r",
      30416, 0,
      "The doors before Ganon's lair are sealed with a lock no small key\n\r"
      "fits.  The Magical Key from Level 8's cellar turns it.\n\r" },
};

/* One dungeon's row of the table, by its level (1-9), or NULL. */
const HYRULE_DUNGEON_GATE *hyrule_dungeon_gate( int level )
{
    size_t i;

    for ( i = 0; i < sizeof(hyrule_progress_gate) / sizeof(hyrule_progress_gate[0]); i++ )
        if ( hyrule_progress_gate[i].level == level )
            return &hyrule_progress_gate[i];
    return NULL;
}

bool hyrule_carries( CHAR_DATA *ch, int vnum )
{
    OBJ_DATA *obj;
    OBJ_DATA *inner;

    if ( vnum <= 0 )
        return true;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData == NULL )
            continue;
        if ( obj->pIndexData->vnum == vnum )
            return true;
        if ( obj->item_type != ITEM_CONTAINER )
            continue;
        for ( inner = obj->contains; inner != NULL; inner = inner->next_content )
            if ( inner->pIndexData != NULL && inner->pIndexData->vnum == vnum )
                return true;
    }
    /* The Triforce, made whole, is all nine pieces at once. */
    if ( vnum >= HYRULE_PIECE_FIRST_VNUM && vnum <= HYRULE_PIECE_LAST_VNUM )
        return hyrule_carries( ch, OBJ_VNUM_HYRULE_TRIFORCE );
    return false;
}

/* What a dead player's corpse holds is still theirs, and a dungeon's gate
   counts it (bug report, 2026-11-12: Trentlin died in Level 5 with his
   pieces, and every entrance then asked for a piece lying in his own
   corpse inside -- the only way back to it). Their own corpse only, by
   name, anywhere it lies; nothing anybody else holds counts. */
static bool hyrule_list_holds( OBJ_DATA *list, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return true;
        if ( obj->contains != NULL && hyrule_list_holds( obj->contains, vnum ) )
            return true;
    }
    return false;
}

static bool hyrule_own_corpse_holds( CHAR_DATA *ch, int vnum )
{
    LIST_ITERATOR iter;
    OBJ_DATA *obj;

    if ( ch == NULL || IS_NPC(ch) || ch->name == NULL || vnum <= 0 )
        return false;
    FOR_EACH_OBJECT( iter, obj )
    {
        if ( obj->item_type != ITEM_CORPSE_PC || obj->owner == NULL
        ||   str_cmp( obj->owner, ch->name ) )
            continue;
        if ( hyrule_list_holds( obj->contains, vnum ) )
            return true;
        if ( vnum >= HYRULE_PIECE_FIRST_VNUM && vnum <= HYRULE_PIECE_LAST_VNUM
        &&   hyrule_list_holds( obj->contains, OBJ_VNUM_HYRULE_TRIFORCE ) )
            return true;
    }
    return false;
}

/* Carried, or lying in the character's own corpse: what a gate asks. */
static bool hyrule_holds_for_gate( CHAR_DATA *ch, int vnum )
{
    return hyrule_carries( ch, vnum ) || hyrule_own_corpse_holds( ch, vnum );
}

/*
 * Whether Hyrule's order refuses this move, and if so say why. from may
 * be NULL (a character placed with no room to come from is never asked).
 */
static bool hyrule_gate_check( CHAR_DATA *ch, ROOM_INDEX_DATA *from,
                               ROOM_INDEX_DATA *to, bool speak );

bool hyrule_gate_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *from,
                          ROOM_INDEX_DATA *to )
{
    return hyrule_gate_check( ch, from, to, true );
}

/* The same question asked in silence, by WALKTO choosing a route: a
   dungeon this character has not earned is not a way through. */
bool hyrule_gate_would_refuse( CHAR_DATA *ch, ROOM_INDEX_DATA *from,
                               ROOM_INDEX_DATA *to )
{
    return hyrule_gate_check( ch, from, to, false );
}

/*
 * Whether a spell that carries ch into `to` -- earth travel, gate -- would
 * break a rule that walking in keeps: another class's guild room, a room
 * behind a guild guard who would turn this character away, or Hyrule's
 * order. The spells already ask can_see_room, which keeps staff and Mud
 * School's rooms, and the room flags. Owner, 2026-10-04: these spells do
 * not skip room rules.
 */
/* A Hyrule room every way out of which is a closed secret exit -- a
   cave behind a wall still to be bombed, a bush still to be burned: it
   is reached only by opening its seal (audit, 2026-11-10: ASTRAL WALK
   to the old woman stood a level 20 in a sealed Heart Container cave). */
static bool hyrule_room_sealed( ROOM_INDEX_DATA *room )
{
    int door, exits = 0;

    if ( room == NULL || !IS_HYRULE_ROOM_VNUM( room->vnum ) )
        return false;
    for ( door = 0; door <= DIR_SOUTHWEST; door++ )
    {
        EXIT_DATA *pexit = room->exit[door];

        if ( pexit == NULL || pexit->u1.to_room == NULL )
            continue;
        exits++;
        if ( !IS_SET(pexit->exit_info, EX_CLOSED) || !IS_SET(pexit->exit_info, EX_SECRET) )
            return false;
    }
    return exits > 0;
}

bool travel_spell_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *to )
{
    ROOM_INDEX_DATA *closed[512];
    int count, i, iClass, iGuild;

    if ( to == NULL )
        return true;
    /* A prisoner goes nowhere by magic, rank or not (jail.c). */
    if ( is_jailed( ch ) && to->vnum != ROOM_VNUM_JAIL )
        return true;
    if ( is_staff( ch ) )
        return false;
    /* Nobody into or out of a dungeon by magic (dungeon.c). */
    if ( dungeon_travel_refuses( ch, to ) )
        return true;
    /* A sealed Hyrule room takes nobody by magic, a mobile sent there
       included (review, 2026-11-10: TELEPORT cast at a mobile). */
    if ( hyrule_room_sealed( to ) )
        return true;
    if ( IS_NPC(ch) )
        return false;

    for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
    {
        if ( iClass == ch->class )
            continue;
        for ( iGuild = 0; iGuild < MAX_GUILD; iGuild++ )
            if ( class_table[iClass].guild[iGuild] == to->vnum )
                return true;
    }

    count = guild_closed_rooms( ch, closed, 512 );
    for ( i = 0; i < count; i++ )
        if ( closed[i] == to )
            return true;

    return hyrule_gate_check( ch, ch->in_room, to, false );
}

static bool hyrule_gate_check( CHAR_DATA *ch, ROOM_INDEX_DATA *from,
                               ROOM_INDEX_DATA *to, bool speak )
{
    const HYRULE_DUNGEON_GATE *gate = NULL;
    CHAR_DATA *subject = ch;
    bool from_inside;
    size_t i;

    if ( ch == NULL || from == NULL || to == NULL )
        return false;

    /* Any room of a dungeon, not only its entrance and its guardian's
       chamber: a resurrection at a corpse somebody else carried in put a
       character with no pieces in Gohma's nest (audit, 2026-11-10). */
    for ( i = 0; i < sizeof(hyrule_progress_gate) / sizeof(hyrule_progress_gate[0]); i++ )
        if ( to->vnum == hyrule_progress_gate[i].entrance
        ||   to->vnum == hyrule_progress_gate[i].boss_room
        ||   ( to->vnum >= hyrule_progress_gate[i].first_room
            && to->vnum <= hyrule_progress_gate[i].last_room ) )
        {
            gate = &hyrule_progress_gate[i];
            break;
        }
    if ( gate == NULL )
        return false;

    /* A pet or a charmed follower goes where its master may. */
    if ( IS_NPC(subject) && subject->master != NULL )
        subject = subject->master;
    /* Immortals by level pass; a trusted mortal plays by the order. */
    if ( IS_NPC(subject) || IS_IMMORTAL(subject) )
        return false;

    from_inside = from->vnum >= gate->first_room && from->vnum <= gate->last_room;

    /* Coming in from outside, by the entrance or any other way. */
    if ( !from_inside
    &&   gate->entry_need != 0 && !hyrule_holds_for_gate( subject, gate->entry_need ) )
    {
        if ( speak )
        {
            send_to_char( gate->entry_refusal, ch );
            hylog_gate( ch, gate->level, "entry", gate->entry_need );
        }
        return true;
    }

    /* The guardian's chamber, from wherever: only its own treasure room
       behind it comes back in free. */
    if ( to->vnum == gate->boss_room
    &&   from->vnum != gate->goal_room && gate->boss_need != 0
    &&   !hyrule_holds_for_gate( subject, gate->boss_need )
    &&   ( gate->boss_also == 0 || !hyrule_holds_for_gate( subject, gate->boss_also ) ) )
    {
        if ( speak )
        {
            send_to_char( gate->boss_refusal, ch );
            hylog_gate( ch, gate->level, "guardian", gate->boss_need );
        }
        return true;
    }

    return false;
}

static bool has_complete_hyrule_triforce( CHAR_DATA *ch )
{
    int vnum;

    if ( has_key( ch, OBJ_VNUM_HYRULE_TRIFORCE ) )
        return true;

    for ( vnum = HYRULE_TRIFORCE_FIRST_VNUM;
          vnum <= HYRULE_TRIFORCE_LAST_VNUM; vnum++ )
    {
        if ( !has_key( ch, vnum ) )
            return false;
    }
    return true;
}

static bool wears_hyrule_pegasus_boots( CHAR_DATA *ch )
{
    OBJ_DATA *boots;

    boots = get_eq_char( ch, WEAR_FEET );
    return boots != NULL && boots->pIndexData != NULL
        && boots->pIndexData->vnum == OBJ_VNUM_HYRULE_PEGASUS_BOOTS;
}

static bool hyrule_object_list_has_vnum( OBJ_DATA *list, int vnum )
{
    OBJ_DATA *obj;

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return true;
        if ( obj->contains != NULL
        &&   hyrule_object_list_has_vnum( obj->contains, vnum ) )
            return true;
    }
    return false;
}

static void charge_hyrule_door_repair( CHAR_DATA *ch )
{
    OBJ_INDEX_DATA *receipt_index;
    OBJ_DATA *receipt;
    long charge;
    int receipt_vnum;

    if ( IS_NPC(ch) || IS_IMMORTAL(ch) || ch->in_room == NULL
    ||   ch->in_room->vnum < HYRULE_REPAIR_ROOM_FIRST
    ||   ch->in_room->vnum > HYRULE_REPAIR_ROOM_LAST )
        return;

    receipt_vnum = HYRULE_REPAIR_TOKEN_FIRST
                 + ch->in_room->vnum - HYRULE_REPAIR_ROOM_FIRST;
    if ( hyrule_object_list_has_vnum( ch->carrying, receipt_vnum ) )
        return;

    charge = UMIN( HYRULE_DOOR_REPAIR_GOLD, query_gold(ch) );
    if ( charge > 0 )
        add_money( ch, -charge );

    receipt_index = get_obj_index( receipt_vnum );
    if ( receipt_index != NULL )
    {
        receipt = create_object( receipt_index, 0 );
        obj_to_char( receipt, ch );
    }

    if ( charge == HYRULE_DOOR_REPAIR_GOLD )
        send_to_char( "The old man collects 20 gold for the door repair.\n\r", ch );
    else if ( charge > 0 )
        send_to_char( "The old man takes your remaining gold coins for the door repair.\n\r", ch );
    else
        send_to_char( "The old man marks the repair charge paid, though you have no gold coins.\n\r", ch );
}

/* One of Hyrule's enemies or guardians: not its people and not anybody's
   pet. Nothing in Hyrule is aggressive (owner, 2026-10-04), so the
   aggressive bit this used to read no longer tells an enemy apart. */
bool hyrule_foe( CHAR_DATA *victim )
{
    int vnum;

    if ( !IS_NPC(victim) || victim->pIndexData == NULL
    ||   IS_AFFECTED(victim, AFF_CHARM) || is_hyrule_bystander( victim )
    ||   hyrule_enemy_is_invincible( victim ) )
        return false;
    vnum = victim->pIndexData->vnum;
    return ( vnum >= 30200 && vnum <= 30799 )
        || ( vnum >= HYRULE_TIER_FIRST_VNUM && vnum <= HYRULE_TIER_LAST_VNUM );
}

/* Any of Hyrule's own mobiles -- enemy, guardian, person -- charmed or
   not. What a spell or skill may not do to them (charm, steal from) is
   asked of this, since hyrule_foe stops counting a charmed one. */
bool hyrule_native_vnum( int vnum )
{
    return ( vnum >= 30200 && vnum <= 30799 )
        || ( vnum >= HYRULE_TIER_FIRST_VNUM && vnum <= HYRULE_TIER_LAST_VNUM )
        || ( vnum >= HYRULE_NPC_FIRST && vnum <= HYRULE_NPC_LAST );
}

bool hyrule_native( CHAR_DATA *victim )
{
    if ( victim == NULL || !IS_NPC(victim) || victim->pIndexData == NULL )
        return false;
    return hyrule_native_vnum( victim->pIndexData->vnum )
        || is_hyrule_bystander( victim );
}

/* Hyrule bosses/guardians, named NPCs/bystanders, and invincible hazards
   cannot be shoved, shot from outside, or lured; regular Hyrule foes can. */
bool hyrule_named_or_boss( CHAR_DATA *victim )
{
    int vnum;

    if ( !hyrule_native( victim ) )
        return false;
    vnum = victim->pIndexData->vnum;
    return is_hyrule_guardian( victim )
        || is_hyrule_bystander( victim )
        || hyrule_enemy_is_invincible( victim )
        || ( vnum >= HYRULE_NPC_FIRST && vnum <= HYRULE_NPC_LAST );
}

static bool hyrule_room_has_guardian( ROOM_INDEX_DATA *room )
{
    CHAR_DATA *victim;

    for ( victim = room->people; victim != NULL; victim = victim->next_in_room )
        if ( hyrule_foe( victim ) )
            return true;
    return false;
}

/*
 * Hyrule's hidden ways are not doors. A cracked wall, a bush, an Armos, a
 * block, the lake and the hungry Goriya each open only to the act the NES
 * asked for -- BOMB, BURN, PUSH, PLAY, FEED -- with the tool in hand
 * (hyrule.c and act_obj.c), and until then the exit is secret. OPEN by its
 * keyword, PICK, DOORBASH and UNLOCK would each walk round that, so they
 * ask here first; so does a shutter, which opens when the room's enemies
 * are dead and not before.
 */
static bool hyrule_seal_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *room,
                                 EXIT_DATA *pexit )
{
    const char *keyword;

    if ( !is_hyrule_room(room) || pexit == NULL || pexit->keyword == NULL
    ||   IS_IMMORTAL(ch) )
        return false;

    keyword = pexit->keyword;
    if ( IS_SET(pexit->exit_info, EX_CLOSED)
    &&   is_name( "shutter", keyword ) && hyrule_room_has_guardian(room) )
    {
        send_to_char( "The shutter is sealed fast, and will not open while enemies remain here.\n\r", ch );
        return true;
    }
    if ( !IS_SET(pexit->exit_info, EX_SECRET) )
        return false;

    if ( is_name( "bomb", keyword ) || is_name( "cracked", keyword )
    ||   is_name( "triforce", keyword ) )
        send_to_char( "Your hands find only stone. A cracked surface like that wants a bomb.\n\r", ch );
    else if ( is_name( "burn", keyword ) )
        send_to_char( "Branches and leaves knot over it. A candle's flame would clear them.\n\r", ch );
    else if ( is_name( "armos", keyword ) || is_name( "block", keyword )
         ||   is_name( "grave", keyword ) )
        send_to_char( "There is no handle to it. Something here has to be pushed aside.\n\r", ch );
    else if ( is_name( "bracelet", keyword ) )
        send_to_char( "The stone over it is far too heavy to shift without a Power Bracelet.\n\r", ch );
    else if ( is_name( "recorder", keyword ) )
        send_to_char( "Water fills the way. Only a certain melody will drain it.\n\r", ch );
    else if ( is_name( "hungry", keyword ) )
        send_to_char( "A hungry Goriya plants itself in the way. It wants feeding, not opening:\n\rbring enemy bait and FEED GORIYA.\n\r", ch );
    else
        send_to_char( "You find no way to open it with your hands.\n\r", ch );
    return true;
}

/* A shutter has no lock: once its room is clear, walking through it opens
   it (move_char) and so does OPEN. UNLOCK, PICK and DOORBASH answered
   "You lack the key." -- a player stood in Level 2 trying keys on a
   shutter that only wanted walking through (2026-11-12). Asked after
   hyrule_seal_refuses, which speaks while enemies remain. */
static bool hyrule_shutter_needs_no_key( CHAR_DATA *ch, EXIT_DATA *pexit )
{
    if ( pexit == NULL || pexit->keyword == NULL || ch->in_room == NULL
    ||   !is_hyrule_room(ch->in_room)
    ||   !IS_SET(pexit->exit_info, EX_CLOSED)
    ||   IS_SET(pexit->exit_info, EX_LOCKED)
    ||   !is_name( "shutter", pexit->keyword ) )
        return false;
    send_to_char( "The shutter has no lock. Now that the room is clear, just walk through it\n\r"
                  "(or OPEN it).\n\r", ch );
    return true;
}

static void open_hyrule_shutter( ROOM_INDEX_DATA *room, EXIT_DATA *pexit,
                                 int door )
{
    EXIT_DATA *reverse;

    REMOVE_BIT( pexit->exit_info, EX_CLOSED );
    REMOVE_BIT( pexit->exit_info, EX_LOCKED );
    if ( pexit->u1.to_room == NULL )
        return;

    reverse = pexit->u1.to_room->exit[rev_dir[door]];
    if ( reverse != NULL && reverse->u1.to_room == room )
    {
        REMOVE_BIT( reverse->exit_info, EX_CLOSED );
        REMOVE_BIT( reverse->exit_info, EX_LOCKED );
    }
}

/* Random room generation by gravestone */

/*
 * A random room somebody may be carried to: never a death trap, a jail, a
 * private or staff room (random_scatter_room), nor anywhere this character
 * could not walk into (travel_spell_refuses, can_see_room), nor out of
 * reach of recall. allow_safe lets a safe room count. Recall misfires,
 * tornadoes and teleport traps all used to guess vnums, check fewer rules,
 * and -- after two hundred misses -- use the last rejected room anyway.
 */
ROOM_INDEX_DATA *random_travel_room( CHAR_DATA *ch, bool allow_safe )
{
    int attempts;

    for ( attempts = 0; attempts < 50; attempts++ )
    {
	ROOM_INDEX_DATA *room = random_scatter_room( NULL );

	if ( room == NULL )
	    break;
	if ( !can_see_room( ch, room )
	||   IS_SET(room->room_flags, ROOM_NO_RECALL)
	||   ( !allow_safe && IS_SET(room->room_flags, ROOM_SAFE) )
	||   ( !IS_NPC(ch) && newbie_room_refuses( ch, room ) )
	||   travel_spell_refuses( ch, room ) )
	    continue;
	return room;
    }
    return get_room_index( ROOM_VNUM_TEMPLE );
}

/*
 * One guess for a selector that picks rooms at random (TELEPORT,
 * get_random_room): a world room, every one equally likely. It guessed a
 * vnum between 0 and top_vnum_room and hoped, and vnums are sparse -- one
 * room at 999,999 left two hundred guesses all missing about one time in
 * five, so TELEPORT fizzled and a misfire fell back to the Temple with
 * eligible rooms to spare (review, 2026-11-12). TOC_RANDOM_ROOM, for tests
 * only, makes the first guess that room, so a test can ask whether a given
 * room would be taken without retrying a random draw.
 */
ROOM_INDEX_DATA *random_room_candidate( int attempt )
{
    static int forced = -1;

    if ( forced < 0 )
    {
        const char *env = getenv( "TOC_RANDOM_ROOM" );

        if ( env == NULL || !parse_int( env, INT_MIN, INT_MAX, &forced ) )
            forced = 0;
    }
    if ( attempt == 0 && forced > 0 )
        return get_room_index( forced );
    return random_room_index( );
}

/*
 * Where a recall misfire (and FLING) throws a character: the old pool --
 * no private, solitary, jail, safe or no-recall room, nor one they cannot
 * see -- and now nothing travel_spell_refuses for them (review,
 * 2026-11-10): another class's guild, a hall its guard would turn them
 * from, a sealed Hyrule cave, a dungeon not yet theirs.
 */
ROOM_INDEX_DATA *get_random_room(CHAR_DATA *ch)
{
    ROOM_INDEX_DATA *room;
    ROOM_INDEX_DATA *candidate;

    room = NULL;
    {
	int attempts;
	for ( attempts = 0; attempts < 200; attempts++ )
	{
	    candidate = random_room_candidate( attempts );
	    if ( candidate != NULL
	    &&   can_see_room(ch, candidate)
	    &&   !travel_spell_refuses(ch, candidate)
	    &&   !IS_SET(candidate->room_flags, ROOM_PRIVATE )
	    &&   !IS_SET(candidate->room_flags, ROOM_SOLITARY )
	    &&   !IS_SET(candidate->room_flags, ROOM_JAIL )
	    &&   !IS_SET(candidate->room_flags, ROOM_SAFE )
	    &&   !IS_SET(candidate->room_flags, ROOM_NO_RECALL ) )
	    {
		room = candidate;
		break;
	    }
	}
	if ( room == NULL )
	    room = get_room_index( ROOM_VNUM_TEMPLE );
    }
    return room;
}

/* Mob is type M - Haiku */
static void do_mob_action(CHAR_DATA *mobile, CHAR_DATA *vict)
{
    MOB_ACTION_DATA *action;

    action = mobile->pIndexData->action;

    while (action != NULL)
    {
        if ((action->level == -1) || (action->level >= vict->level))
        {
		  act(action->not_vict_action, mobile, NULL, vict, TO_NOTVICT);
            act(action->vict_action, mobile, NULL, vict, TO_VICT);
            return;
        }

	action = action->next;
    }
}

/* 'look direction': what lies that way, and its door. */
static void look_at_exit( CHAR_DATA *ch, int door )
{
    EXIT_DATA *pexit;

    if ( ( pexit = ch->in_room->exit[door] ) == NULL )
    {
        send_to_char( "Nothing special there.\n\r", ch );
        return;
    }

    if ( pexit->description != NULL && pexit->description[0] != '\0' )
        send_to_char( pexit->description, ch );
    else
        send_to_char( "Nothing special there.\n\r", ch );

    if ( pexit->keyword    != NULL
    &&   pexit->keyword[0] != '\0'
    &&   pexit->keyword[0] != ' '
    &&   !IS_SET(pexit->exit_info, EX_SECRET) )
    {
        if ( IS_SET(pexit->exit_info, EX_CLOSED) )
        {
            act( "The $d is closed.", ch, NULL, pexit->keyword, TO_CHAR );
        }
        else if ( IS_SET(pexit->exit_info, EX_ISDOOR) )
        {
            act( "The $d is open.",   ch, NULL, pexit->keyword, TO_CHAR );
        }
    }
}

/* Whether one of the room's own LOOK details has `word` as a whole
   keyword -- equal to it, not merely begun by it (do_look's directions). */
static bool room_detail_names_word( const ROOM_INDEX_DATA *room, const char *word )
{
    const EXTRA_DESCR_DATA *ed;
    const char *cursor;
    char name[MAX_INPUT_LENGTH];

    if ( room == NULL || word == NULL || word[0] == '\0' )
        return false;
    for ( ed = room->extra_descr; ed != NULL; ed = ed->next )
    {
        if ( ed->keyword == NULL )
            continue;
        cursor = ed->keyword;
        for ( ; ; )
        {
            cursor = one_argument_const( cursor, name );
            if ( name[0] == '\0' )
                break;
            if ( !str_cmp( word, name ) )
                return true;
        }
    }
    return false;
}

void do_look( CHAR_DATA *ch, char *argument )
{
    char buf  [MAX_STRING_LENGTH];
    char hist [MAX_STRING_LENGTH];
    char arg1 [MAX_INPUT_LENGTH];
    char arg2 [MAX_INPUT_LENGTH];
    char arg3 [MAX_INPUT_LENGTH];
    char key_type [MAX_INPUT_LENGTH];
    char key_word [MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *to_room, *original;
    EXIT_DATA *pexit;
    CHAR_DATA *victim;
    OBJ_DATA *obj;
    char *pdesc;
    int door;
    int number,count;

    if ( ch->desc == NULL )
        return;

    if ( ch->position < POS_SLEEPING )
    {
        send_to_char( "You can't see anything but stars!\n\r", ch );
        return;
    }

    if ( ch->position == POS_SLEEPING )
    {
        send_to_char( "You can't see anything, you're sleeping!\n\r", ch );
        return;
    }

    if ( !check_blind( ch ) )
        return;

    if ( !IS_NPC(ch)
    &&   !IS_SET(ch->act, PLR_HOLYLIGHT)
    &&   !triforce_sight( ch )
    &&   room_is_dark( ch->in_room ) && !IS_AFFECTED(ch,AFF_INFRARED))
    {
        send_to_char( "It is pitch black ... \n\r", ch );
        show_char_to_char( ch->in_room->people, ch );
        return;
    }

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );
    /* LOOK AT SKELETON is LOOK SKELETON: "at" was taken for the thing to
       look at and nothing answered to it (Rockcrusher, 2026-10-30). */
    if ( !str_cmp( arg1, "at" ) && arg2[0] != '\0' )
    {
        toc_strlcpy( arg1, arg2, sizeof(arg1) );
        argument = one_argument( argument, arg2 );
    }
    number = number_argument(arg1,arg3);
    count = 0;

    if ( arg1[0] == '\0' || !str_cmp(arg1, "auto") || !str_cmp(arg1, "room") )
    {
        /* 'look' or 'look auto' */
        if(IS_IMMORTAL(ch) && IS_SET(ch->act, PLR_HOLYLIGHT) )
        {
        snprintf(buf, sizeof(buf), "\x02\x10%s\x02\x01\n\r", ch->in_room->name);
        send_to_char( buf, ch );
        /* The vnum is the one thing you always want here and the only
           way to get it used to be a separate `stat room'. */
        snprintf(buf, sizeof(buf),
                "[Room: %d]     [Sector: %s]     [Flags: %s]\n\r",
                ch->in_room->vnum,
                sector_type[ch->in_room->sector_type],
                room_flag_name( ch->in_room->room_flags) );
        send_to_char( buf, ch );
        }
        else
        {
          snprintf(buf, sizeof(buf), "\x02\x10%s\x02\x01\n\r",ch->in_room->name);
          send_to_char( buf, ch );
        }

        if ( arg1[0] == 'r'
        || (( !IS_NPC(ch) && !IS_SET(ch->comm, COMM_BRIEF) && runner != 1)) )
        {
            send_to_char( "  ",ch);
            send_to_char( ch->in_room->description, ch );
        }

        if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_AUTOEXIT) )
        {
            send_to_char("\n\r",ch);
            do_exits( ch, "auto" );
        }
        if (runner != 1)
        {
           show_list_to_char( ch->in_room->contents, ch, false, false );
           show_char_to_char( ch->in_room->people,   ch );
           /* What the player was just shown (encounter.c). */
           encounter_room_seen( ch, !str_cmp( arg1, "auto" ) );
           tutorial_room_seen( ch, !str_cmp( arg1, "auto" ) );
           errand_room_seen( ch );
        }
/*      if ((ch->hunting != NULL)  && (!IS_NPC(ch)))
            do_track(ch,ch->hunting->name);
*/      return;
    }

    if ( !str_cmp( arg1, "i" ) || !str_cmp( arg1, "in" ) )
    {
        /* 'look in' */
        if ( arg2[0] == '\0' )
        {
            send_to_char( "Look in what?\n\r", ch );
            return;
        }

        obj = get_obj_here( ch, arg2 );
        if ( stash_meant( ch, arg2, obj ) )
        {
            do_stash( ch, "" );
            return;
        }
        if ( obj == NULL )
        {
            send_to_char( "You do not see that here.\n\r", ch );
            return;
        }

        switch ( obj->item_type )
        {

        default:
            if(obj->trapped != NULL)
              send_to_char("It is closed.\n\r",ch);
            else
              send_to_char( "That is not a container.\n\r", ch );
            break;

        case ITEM_PORTAL:
          if( obj->value[0] == 1)
          {
            if(!IS_IMMORTAL(ch) )
            {
              if (!has_enough_gold(ch, 50))
              {
                act("You don't have enough gold to activate the $p.",ch,
                  obj, NULL, TO_CHAR);
                return;
              }
              else
                add_money(ch, -50);
            }
          }

            to_room = get_room_index( obj->value[1] );
            if ( to_room == NULL )
                break;
            act("\n\rLooking into $p reveals:\n\r", ch,
                 obj, NULL, TO_CHAR);
            /* A peek, the way CLAIRVOYANCE peeks: only the room pointer
               is borrowed. It moved the character there and back with
               char_from_room/char_to_room, so every arrival fired --
               room achievements, plague, a broken shadowmeld, an ended
               dummy run, the watch log (audit, 2026-10-22). The
               character is never in the far room's list, so nothing
               there sees them, and do_look cannot move or free them. */
            original = ch->in_room;
            ch->in_room = to_room;
            do_look(ch,"auto");
            ch->in_room = original;

             break;

        case ITEM_DRINK_CON:
            if ( obj->value[1] <= 0 )
            {
                send_to_char( "It is empty.\n\r", ch );
                break;
            }

            snprintf( buf, sizeof(buf), "It's %s full of a %s liquid.\n\r",
                obj->value[1] <     obj->value[0] / 4
                    ? "less than" :
                obj->value[1] < 3 * obj->value[0] / 4
                    ? "about"     : "more than",
                liq_table[obj->value[2]].liq_color
                );

            send_to_char( buf, ch );
            break;

        case ITEM_CONTAINER:
        case ITEM_CORPSE_NPC:
        case ITEM_CORPSE_PC:
            if ( IS_SET(obj->value[1], CONT_CLOSED) )
            {
                send_to_char( "It is closed.\n\r", ch );
                break;
            }

            act( "$p contains:", ch, obj, NULL, TO_CHAR );
            argument = one_argument( argument, key_type );
            argument = one_argument( argument, key_word );
            if (obj->pIndexData != NULL
            &&  obj->pIndexData->vnum == OBJ_VNUM_PIT) {
                show_pit_list_to_char( obj->contains, ch, key_type, key_word,
                         true, true );
            }
            else
            {
                show_list_to_char( obj->contains, ch, true, true );
            }
            break;
        }
        return;
    }

    /* A direction with a way out is that way, before anybody or anything
       whose name the word also begins (owner, 2026-11-10: directions are
       prioritized): LOOK S is south, not the sword in your pack. A
       secret exit is not given away by it, LOOK 2.S is a thing, and a
       room's own detail by that word still answers first -- eleven rooms
       describe a wall or a shutter as "north" or "west wall". By that
       word whole: Hyrule's rooms answer to WALL, STAIRS and STATUE
       (2026-11-13), and LOOK W and LOOK S must still be west and south. */
    if ( number == 1
    &&   ( door = door_direction_word( arg1 ) ) >= 0
    &&   ( pexit = ch->in_room->exit[door] ) != NULL
    &&   !IS_SET(pexit->exit_info, EX_SECRET)
    &&   !room_detail_names_word( ch->in_room, arg1 ) )
    {
        look_at_exit( ch, door );
        return;
    }

    if ( ( victim = get_char_room( ch, arg1 ) ) != NULL )
    {
        show_char_to_char_1( victim, ch );
        return;
    }

    /* The Marauder's Map in hand comes before any other map it shares a
       word with (marauder_map_held_named). */
    if ( marauder_map_held_named( ch, arg1 ) && marauder_map_look( ch, arg1 ) )
        return;

    /* A Hyrule dungeon map draws its floor plan, and a compass points. */
    if ( hyrule_look_tool( ch, arg1 ) )
        return;

    /* The Marauder's Map: dynamic local map and footsteps (marauder.c). */
    if ( marauder_map_look( ch, arg1 ) )
        return;

    /* The trial owl's envelope reads its hint (hp_trial.c). */
    if ( hp_trial_envelope_look( ch, arg1 ) )
        return;

    /* An area map scroll: draw the area's local ASCII chart (maps.c). */
    if ( map_item_look( ch, arg1 ) )
        return;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( can_see_obj( ch, obj ) )
        {
            pdesc = get_extra_descr( arg3, obj->extra_descr );
            if ( pdesc != NULL ) {
                if (++count == number)
                {
                    /* A dungeon piece's history without its ids, but
                       for staff (dungeon_loot.c). */
                    send_to_char( dungeon_history_shown( ch, obj, pdesc, hist,
                                                         sizeof(hist) ), ch );
                    dungeon_tooltip( ch, obj );     /* a dungeon item's (wave B) */
                    return;
                }
                else continue;
	    }

            if ( obj->pIndexData == NULL )
                pdesc = NULL;
            else
                pdesc = get_extra_descr( arg3, obj->pIndexData->extra_descr );
            if ( pdesc != NULL ) {
                if (++count == number)
                {
                    send_to_char( pdesc, ch );
                    dungeon_tooltip( ch, obj );     /* a dungeon item's (wave B) */
                    return;
                }
                else continue;
	    }

            if ( is_name( arg3, obj->name ) )
                if (++count == number)
                {
                    send_to_char( obj->description, ch );
                    send_to_char( "\n\r",ch);
		    show_obj_condition(obj,ch);
                    dungeon_tooltip( ch, obj );     /* a dungeon item's (wave B) */
                    return;
                }
        }
    }

    for ( obj = ch->in_room->contents; obj != NULL; obj = obj->next_content )
    {
        if ( can_see_obj( ch, obj ) /*&& !IS_SET(obj-> no can see */)
        {
            pdesc = get_extra_descr( arg3, obj->extra_descr );
            if ( pdesc != NULL )
                if (++count == number)
                {
                    send_to_char( dungeon_history_shown( ch, obj, pdesc, hist,
                                                         sizeof(hist) ), ch );
                    dungeon_tooltip( ch, obj );     /* a dungeon item's (wave B) */
                    return;
                }

            if ( obj->pIndexData == NULL )
                pdesc = NULL;
            else
                pdesc = get_extra_descr( arg3, obj->pIndexData->extra_descr );
            if ( pdesc != NULL )
                if (++count == number)
                {
                    send_to_char( pdesc, ch );
                    dungeon_tooltip( ch, obj );     /* a dungeon item's (wave B) */
                    return;
                }
        }

        if ( is_name( arg3, obj->name ) )
            if (++count == number)
            {
                if (obj->item_type == ITEM_MONEY) {
                  switch(obj->value[1]) {
                    case TYPE_PLATINUM:
                      if (obj->value[0] == 1)
                        snprintf(buf, sizeof(buf), "A platinum coin.\n\r");
                      else if (obj->value[0] < 10)
                        snprintf(buf, sizeof(buf), "A pile of %d platinum coins.\n\r",obj->value[0]);
                      else
                        snprintf(buf, sizeof(buf), "A heap of %d platinum coins.\n\r",obj->value[0]);
                      break;
                    case TYPE_GOLD:
                      if (obj->value[0] == 1)
                        snprintf(buf, sizeof(buf), "A gold coin.\n\r");
                      else if (obj->value[0] < 10)
                        snprintf(buf, sizeof(buf), "A pile of %d gold coins.\n\r",obj->value[0]);
                      else
                        snprintf(buf, sizeof(buf), "A heap of %d gold coins.\n\r",obj->value[0]);
                      break;
                    case TYPE_SILVER:
                      if (obj->value[0] == 1)
                        snprintf(buf, sizeof(buf), "A silver coin.\n\r");
                      else if (obj->value[0] < 10)
                        snprintf(buf, sizeof(buf), "A pile of %d silver coins.\n\r",obj->value[0]);
                      else
                        snprintf(buf, sizeof(buf), "A heap of %d silver coins.\n\r",obj->value[0]);
                      break;
                    case TYPE_COPPER:
                      if (obj->value[0] == 1)
                        snprintf(buf, sizeof(buf), "A copper coin.\n\r");
                      else if (obj->value[0] < 10)
                        snprintf(buf, sizeof(buf), "A pile of %d copper coins.\n\r",obj->value[0]);
                      else
                        snprintf(buf, sizeof(buf), "A heap of %d copper coins.\n\r",obj->value[0]);
                      break;
                    default:
                      snprintf(buf, sizeof(buf), "You non valuable coins.\n\r");
                  }
                  send_to_char(buf,ch);
                }
                else {
                  send_to_char( obj->description, ch );
                  send_to_char("\n\r",ch);
                  dungeon_tooltip( ch, obj );     /* a dungeon item's (wave B) */
                }
                return;
            }
    }

    if (count > 0 && count != number)
    {
        if (count == 1)
            snprintf(buf, sizeof(buf), "You only see one %s here.\n\r",arg3);
        else
            snprintf(buf, sizeof(buf), "You only see %d %s's here.\n\r",count,arg3);

        send_to_char(buf,ch);
        return;
    }

    /* The Hall of Heroes' plaque lists every hero there is, drawn when
       it is read; the area file's text is only the fallback. */
    if ( ch->in_room->vnum == ROOM_VNUM_HERO_HALL
    &&   is_name( arg1, "plaque" ) && show_hero_plaque( ch ) )
        return;
    /* Beside it, the reborn (heroes.c). */
    if ( ch->in_room->vnum == ROOM_VNUM_HERO_HALL
    &&   is_name( arg1, "tablet stone reborn remorts" ) && show_remort_tablet( ch ) )
        return;

    pdesc = get_extra_descr( arg1, ch->in_room->extra_descr );
    if ( pdesc != NULL )
    {
        send_to_char( pdesc, ch );
        return;
    }
    /* Any start of a direction's name (door_direction_word). */
    door = door_direction_word( arg1 );
    if ( door < 0 )
    {
        send_to_char( "You do not see that here.\n\r", ch );
        return;
    }

    look_at_exit( ch, door );
}


/*
 * The tools Hyrule's ways ask for -- the Raft, the Stepladder, the whole
 * Triforce of Wisdom -- asked of a walker and a rider alike. Riding used
 * to skip all three, so a mount crossed the raft water with no Raft.
 */
static bool hyrule_tool_refuses( CHAR_DATA *ch, ROOM_INDEX_DATA *in_room,
                                 EXIT_DATA *pexit )
{
    if ( !is_hyrule_room(in_room) || pexit == NULL || pexit->keyword == NULL )
        return false;
    if ( is_name( "raft", pexit->keyword )
    &&   !has_key( ch, HYRULE_RAFT_VNUM ) )
    {
        send_to_char( "You need the Raft to cross that water.\n\r", ch );
        return true;
    }
    if ( is_name( "stepladder", pexit->keyword )
    &&   !has_key( ch, HYRULE_STEPLADDER_VNUM ) )
    {
        send_to_char( "You need the Stepladder to cross that gap.\n\r", ch );
        return true;
    }
    if ( is_name( "triforce", pexit->keyword )
    &&   !has_complete_hyrule_triforce( ch ) )
    {
        send_to_char( "Only one who carries all eight pieces of the Triforce of Wisdom can open the way.\n\r", ch );
        return true;
    }
    return false;
}

void move_char( CHAR_DATA *ch, int door, bool skip_special_check )
{
    CHAR_DATA *fch;
    CHAR_DATA *fch_next;
    ROOM_INDEX_DATA *in_room;
    ROOM_INDEX_DATA *to_room;
    EXIT_DATA *pexit;
    int move;

    if ( door < 0 || door > 9 )
    {
	bug( "Do_move: bad door %d.", door );
	return;
    }

    /* pick a random direction to move */
    if(is_affected(ch,skill_lookup("confuse") )||
       is_affected(ch,skill_lookup("maze") ) )
    {
       int pick_door, rand_door[10];
       int count = -1;

       for( pick_door = 0; pick_door < 10; pick_door++)
	      if ( ( pexit = ch->in_room->exit[pick_door] ) != NULL &&  !IS_SET(pexit->exit_info, EX_CLOSED) )
	       {
	          count++;
	          rand_door[count] = pick_door;
	       }
	 /* No open exits: confused character cannot move; avoid UB rand_door access */
	 if ( count < 0 )
	     return;
	 pick_door = number_range(0,count);
	 door = rand_door[pick_door];
    }

    /* A mount that is not here is not under you. Teleports, portals,
       recall, shift, tornadoes and traps all moved the rider alone, and the
       next step through do_riding then dragged the mount from wherever it
       was -- across the world, into Hyrule. */
    if ( !IS_NPC(ch) && ch->pcdata->mounted
    &&   ( ch->pet == NULL || ch->pet->in_room != ch->in_room ) )
	release_mount( ch );

    /* Held is held, mounted or not: riding used to come first. */
    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_STASIS) )
    {
	send_to_char( "You are held in place and cannot move!\n\r", ch );
	return;
    }

    /* A sentence is not served by walking, ridden or not, whatever exits
       the cell has (jail.c; char_to_room holds them too). */
    if ( jail_refuses( ch ) || hp_trial_refuses( ch ) )
    {
	runner = 2;
	return;
    }

    if(ch->pet != NULL)
    {
      if(!IS_NPC(ch) && ch->pcdata->mounted)
      {
	       ROOM_INDEX_DATA *was_in = ch->in_room;

	       do_riding(ch,door, skip_special_check);
	       /* A refused step ends a run, as it does on foot: a mounted RUN
	          into a wall said "you cannot take a mount that way" thirty
	          times. */
	       if ( ch->in_room == was_in )
		   runner = 2;
	       return;
      }
     }

    if(IS_NPC(ch) && ch->ridden)
       return;

    if (ch->in_room == NULL) {
      if (IS_NPC(ch)) {
        char buf[1000];
        snprintf(buf, sizeof(buf), "Mob %s has no in_room",ch->name);
        log_string(buf);
        log_string("MOB going to limbo");
        char_to_room(ch, get_room_index( 9992 ) );
        return;

      }
      else {
        send_to_char("Sorry, bug occured that shouldn't happen. Transporting you.\n\r",ch);
        send_to_char("Could you please note immortal about your last actions?\n\r",ch);
        send_to_char("With kind regards, Blackbird\n\r",ch);
        char_to_room( ch, get_room_index( ROOM_VNUM_ALTAR ) );
        return;
      }
    }

    in_room = ch->in_room;

    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_STASIS) )
    {
	send_to_char( "You are held in place and cannot move!\n\r", ch );
	return;
    }

    /* A dungeon's stair down makes the floor below the first time it is
       taken, and the light home leads out (dungeon.c). */
    if ( dungeon_move_refused( ch, door ) )
    {
	runner = 2;
	return;
    }

    /* Mud School says why it turns a player away, before can_see_room
       hides the way in: asked after can_see_room, as it was, the refusal
       below could never be reached and a level 11 was told only "Alas"
       (review, 2026-11-12). The flag, not a vnum range: school.are spans
       3200-3795 but midennir.are and dkforest.are are interleaved inside
       it, and its Arena is deliberately not flagged. */
    if ( !IS_NPC(ch)
    &&   ( pexit = in_room->exit[door] ) != NULL
    &&   ( to_room = pexit->u1.to_room ) != NULL
    &&   !IS_SET(pexit->exit_info, EX_SECRET)
    &&   newbie_room_refuses( ch, to_room ) )
    {
	send_to_char( "The entrance shimmers and repels you -- Mud School is for newbies only.\n\r", ch );
	runner = 2;
	return;
    }

    if ( (( pexit   = in_room->exit[door] ) == NULL)
    ||   (( to_room = pexit->u1.to_room   ) == NULL)
    ||	 !can_see_room(ch,pexit->u1.to_room)
    ||   IS_SET(pexit->exit_info, EX_SECRET) )
    {
	if ( runner == 1 )
	  {
		send_to_char( "\nYou slam into a wall!.\n\r", ch );
		act( "$n slams into a wall!.\n\r", ch, NULL, NULL, TO_ROOM);
		ch->position = POS_RESTING;
		runner = 2;
		return;
	  }
	else
	  {
	    send_to_char( "Alas, you cannot go that way.\n\r", ch );
	    return;
	  }
    }

    if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) )
    {
        if ( ch->level >= 68 )
        {
            act( "The $d shudders and parts before you as you step through.",
                 ch, NULL, pexit->keyword, TO_CHAR );
            act( "The $d shudders and parts as $n steps through, sealing shut behind them.",
                 ch, NULL, pexit->keyword, TO_ROOM );
            /* fall through -- allow movement */
        }
        else if (IS_AFFECTED(ch, AFF_PASS_DOOR) )
        {
		  if ( runner == 1 )
		    {
			 act( "\nYou run right into a glowing $d.\n\r",
				ch, NULL, pexit->keyword, TO_CHAR );
			 act( " $n runs smack into a glowing $d.\n\r",
				ch, NULL, pexit->keyword, TO_ROOM );
			 runner = 2;
			 ch->position = POS_RESTING;
			 return;
		    }
		  else
		    act( "\nThe $d has been Wizard Locked. You can not pass\r",
				 ch, NULL, pexit->keyword, TO_CHAR );
		  return;
        }
        else
        {
		   if ( runner == 1 )
			{
			  act( "\nYou run right into a closed $d.\n\r",
				 ch, NULL, pexit->keyword, TO_CHAR );
			  act( " $n runs smack into the closed $d.\n\r",
				 ch, NULL, pexit->keyword, TO_ROOM );
			 runner = 2;
			 ch->position = POS_RESTING;
			  return;
			}
		   else
		   {
			act( "The $d is closed.", ch, NULL, pexit->keyword, TO_CHAR );
			tutorial_door( ch );
		   }
		   return;
        }
    }

    if ( is_hyrule_room(in_room) && pexit->keyword != NULL )
    {
        if ( hyrule_tool_refuses( ch, in_room, pexit ) )
            return;
        /* Asked of the gate first, and the gate says why: a player the
           guardian's chamber turned away left its shutter standing open
           behind them (audit, 2026-11-10). */
        if ( IS_SET(pexit->exit_info, EX_CLOSED)
        &&   is_name( "shutter", pexit->keyword )
        &&   !hyrule_room_has_guardian(in_room)
        &&   hyrule_gate_refuses( ch, in_room, pexit->u1.to_room ) )
        {
            runner = 2;
            return;
        }
        if ( IS_SET(pexit->exit_info, EX_CLOSED)
        &&   is_name( "shutter", pexit->keyword )
        &&   !hyrule_room_has_guardian(in_room) )
        {
            open_hyrule_shutter( in_room, pexit, door );
            act( "The $d opens now that the chamber is clear.",
                 ch, NULL, pexit->keyword, TO_CHAR );
            act( "The $d opens with a heavy stone scrape.",
                 ch, NULL, pexit->keyword, TO_ROOM );
        }
        /* Not even a ghost slips a shutter while the room's enemies live. */
        if ( hyrule_seal_refuses( ch, in_room, pexit ) )
            return;
        /* Nor a locked door: its small key is the way through (audit,
           2026-11-10: PASS DOOR and ghost form walked through them). */
        if ( IS_SET(pexit->exit_info, EX_CLOSED)
        &&   IS_SET(pexit->exit_info, EX_LOCKED)
        &&   !is_staff( ch )
        &&   ( IS_AFFECTED(ch, AFF_PASS_DOOR) || IS_AFFECTED2(ch, AFF2_GHOST) ) )
        {
            act( "The $d is bound shut by an old magic: only its key will open it.",
                 ch, NULL, pexit->keyword, TO_CHAR );
            return;
        }
    }

    if ( IS_SET(pexit->exit_info, EX_CLOSED)
    &&   !IS_AFFECTED(ch, AFF_PASS_DOOR)
    &&   !IS_AFFECTED2(ch, AFF2_GHOST) )
    {
	if ( runner == 1 )
	  {
	    act( "\nYou run right into a closed $d.\n\r",
		  ch, NULL, pexit->keyword, TO_CHAR );
	    act( " $n runs smack into the closed $d.\n\r",
		ch, NULL, pexit->keyword, TO_ROOM );
	    runner = 2;
	    ch->position = POS_RESTING;
	    return;
	  }
	else
	  {
	    act( "The $d is closed.", ch, NULL, pexit->keyword, TO_CHAR );
	    tutorial_door( ch );
	    return;
	  }
    }

    if ( IS_SET(pexit->exit_info, EX_CLOSED)
      && IS_SET(pexit->exit_info, EX_TRAPPED)
      && IS_AFFECTED(ch, AFF_PASS_DOOR)
      && IS_AFFECTED2(ch, AFF2_GHOST) )

    {
      if(number_percent () < 10 )
      {
	trapped( ch,NULL, pexit->trap);
	runner = 2;
	return;
      }
    }

    if ( IS_AFFECTED(ch, AFF_CHARM)
    &&   ch->master != NULL
    &&   in_room == ch->master->in_room )
    {
	send_to_char( "What?  And leave your beloved master?\n\r", ch );
	runner = 2;
	return;
    }

    if ( !can_enter_private_room( ch, to_room ) )
    {
	/* The training yard is the one-person room players meet most,
	   and "private" does not tell them to wait their turn. */
	send_to_char( to_room->vnum == ROOM_VNUM_TRAINING_YARD
	    ? "Somebody is already training in the yard.  Wait for them to "
	      "come out.\n\r"
	    : "That room is private right now.\n\r", ch );
	runner = 2;
	return;
    }

    /* Hyrule's dungeons are done in order: see hyrule_progress_gate. */
    if ( hyrule_gate_refuses( ch, in_room, to_room ) )
    {
	runner = 2;
	return;
    }


    if (!skip_special_check && check_specials(ch, (*move_table[door]), ""))
	return;

    if ( !IS_NPC(ch) )
    {
	int iClass, iGuild;

	for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
	{
	    for ( iGuild = 0; iGuild < MAX_GUILD; iGuild ++)
	    {
		 if ( iClass != ch->class
		 &&   to_room->vnum == class_table[iClass].guild[iGuild] )
		  {
		    send_to_char( "You aren't allowed in there.\n\r", ch );
		    runner = 2;
		    return;
		  }
	    }
	}
    }

    if ( in_room->sector_type == SECT_AIR
    ||   to_room->sector_type == SECT_AIR )
    {
	   if ( !IS_AFFECTED(ch, AFF_FLYING) && !IS_IMMORTAL(ch))
	   {
		 send_to_char( "You can't fly.\n\r", ch );
		runner = 2;
		return;
	   }
    }

    if (( in_room->sector_type == SECT_WATER_NOSWIM
    ||    to_room->sector_type == SECT_WATER_NOSWIM )
    &&    !IS_AFFECTED(ch,AFF_FLYING))
    {
	   OBJ_DATA *obj;
	   bool found;

	   /*
	    * Look for a boat.
	    */
	   found = false;

	   if (IS_IMMORTAL(ch))
		  found = true;

	   for ( obj = ch->carrying; obj!=NULL && !found; obj = obj->next_content )
	   {
		  if ( obj->item_type == ITEM_BOAT )
		  {
		   found = true;
		   break;
	    }
	   }
	   if ( !found )
	   {
		send_to_char( "You need a boat to go there, or to fly.\n\r", ch );
		runner = 2;
		return;
	   }
    }


    move = movement_loss[UMIN(SECT_MAX-1, in_room->sector_type)]
            + movement_loss[UMIN(SECT_MAX-1, to_room->sector_type)] ;

    move /= 2;  /* i.e. the average */

    if (IS_AFFECTED(ch, AFF_FLYING))
	move = 1;

    if ( wears_hyrule_pegasus_boots(ch) )
        move = UMAX( 1, move * 3 / 4 );

    if ( ch->move < move )
    {
	   send_to_char( "You are too exhausted.\n\r", ch );
	   runner = 2;
	   return;
    }

    WAIT_STATE( ch, 1 );
    ch->move -= move;    /* an int: (int16_t) wrapped past 32,767 (2026-11-13) */

    if ( (!IS_AFFECTED(ch, AFF_SNEAK) && !IS_AFFECTED2(ch,AFF2_STEALTH) )
    && ( IS_NPC(ch) || !IS_SET(ch->act, PLR_WIZINVIS) )
    && !shove )
    {
      if (!IS_NPC(ch))
      {
	  if ( runner == 1 )
	    act( "$n dashes off $Tward.", ch, NULL,
		    dir_name[door], TO_ROOM );
	  else	if (ch->pcdata->depart[0] != '\0')
	  {
	      act( ch->pcdata->depart, ch, dir_name[door],
		 depart_dir_name[door], TO_ROOM );
	  }
	  else
	     act( "$n leaves $t.", ch, dir_name[door], NULL, TO_ROOM );
      }
      else
	act(race_table[ch->race].depart, ch, dir_name[door],
			 depart_dir_name[door], TO_ROOM );
    }

    if(IS_SET(ch->in_room->room_flags, ROOM_AFFECTED_BY) )
    {
      ROOM_INDEX_DATA *trap_room = ch->in_room;

      room_affect(ch,ch->in_room, door);
      /* A trap that kills a player moves them to the death room rather
	 than leaving in_room NULL, so asking for NULL let the dead walk
	 on through the exit (audit, 2026-10-21). */
      if ( gone_after_blow( ch, trap_room ) )
          return;
    }

    char_from_room( ch );
    char_to_room( ch, to_room );

    /* Update trail ring-buffer for player characters */
    if ( !IS_NPC(ch) && ch->pcdata != NULL )
    {
        ch->pcdata->trail[ch->pcdata->trail_head] = to_room->vnum;
        ch->pcdata->trail_head = (sh_int)((ch->pcdata->trail_head + 1) % TRAIL_LEN);
    }

    /* Walking is play when the walker's own command did it (act_comm.c):
       followers below, the FORCEd and the shoved are moved by somebody
       else's. */
    if ( ch == afk_typed_mover && !shove )
        afk_note_moved( ch );

    if ( ( !IS_AFFECTED(ch, AFF_SNEAK) && !IS_AFFECTED2(ch,AFF2_STEALTH) )
    && ( IS_NPC(ch) || !IS_SET(ch->act, PLR_WIZINVIS) )
    && !shove )
    {
       if (!IS_NPC(ch))
       {
	 /* arrive_dir_name, not "the" + dir_name: going up you arrive
	    from below, and "from the down" is what the old way printed. */
	 if ( runner == 1 )
	    act( "$n arrives in a cloud of dust from $T.", ch,
		  NULL, arrive_dir_name[door], TO_ROOM );
	 else if (ch->pcdata->arrive[0] != '\0')
	 {
	    act( ch->pcdata->arrive, ch, dir_name[rev_dir[door]],
				arrive_dir_name[door], TO_ROOM );
	 }
	 else
	  act( "$n has arrived from $T.", ch, NULL,
					  arrive_dir_name[door], TO_ROOM );
       }
       else
	 act( race_table[ch->race].arrive, ch, dir_name[rev_dir[door]],
					  arrive_dir_name[door], TO_ROOM );
    }

    if(shove)
	 act( "$n has been shoved into the room from $T.", ch,
		  NULL, arrive_dir_name[door], TO_ROOM );

    charge_hyrule_door_repair( ch );

    do_look( ch, "auto" );

    /* A money cave's moblin pays as you walk in, once (hyrule.c). */
    hyrule_enter_room( ch );

    /* Bank room entry hint */
    if ( !IS_NPC(ch) && IS_SET(ch->in_room->room_flags2, ROOM2_BANK) )
        send_to_char( "\n\rThe bank offers: BALANCE, DEPOSIT <amount>, WITHDRAW <amount>, CONVERT.\n\r", ch );

    if(IS_SET(ch->in_room->room_flags, ROOM_AFFECTED_BY) )
    {
      room_affect(ch,ch->in_room, rev_dir[door]);
      if ( gone_after_blow( ch, to_room ) )  /* killed by an arrival trap */
          return;
    }

    /* A random dungeon's ambush or corridor trap, and the runner or the
       merchant seen (dungeon_events.c). */
    dungeon_events_entered( ch );
    if ( gone_after_blow( ch, to_room ) )
        return;
    dungeon_ward_notice( ch );      /* Normal: the entry's warding shrine */

    /* The dungeon herald rings his bell and hands a newcomer his
       pamphlet, once a character (dungeon_herald.c). */
    dungeon_herald_entered( ch );

    /* Check for mob actions (Haiku) */
    for ( fch = to_room->people; fch != NULL; fch = fch_next )
    {
	fch_next = fch->next_in_room;

	/*
	 * Running past an aggressive mobile is riskier than walking
	 * past it, which is the point. But the mobile still has to be
	 * one that would attack at all: aggr_update will not send a
	 * wimpy one after anybody awake, nor a calmed, charmed or
	 * sleeping one, nor anything in a safe room. This path skipped
	 * all of that, so a fido or a bruiser -- both wimpy -- jumped
	 * players who were only running through.
	 */
	if(runner == 1)    /* check for agro when run, Eclipse */
	  {
	    if( !IS_NPC(ch) && IS_NPC(fch) &&
                !IS_AFFECTED2(ch, AFF2_GHOST) &&
                IS_SET(fch->act,ACT_AGGRESSIVE) &&
                !IS_SET(fch->act, ACT_WIMPY) &&
                !IS_SET(to_room->room_flags, ROOM_SAFE) &&
                !IS_AFFECTED(fch, AFF_CALM) &&
                !IS_AFFECTED(fch, AFF_CHARM) &&
                !is_cowering(fch) &&           /* Intimidating Roar */
                !escape_grace_holds(ch) &&     /* abilities_hero.c */
                !dungeon_arrival_grace(fch, ch) &&     /* dungeon.c */
                IS_AWAKE(fch) )
		 {
		   if ( ch->level < LEVEL_IMMORTAL
		   &&   fch->level >= ch->level - 7
		   &&   can_see( fch, ch )
		   &&   fch->fighting == NULL)
			 if(number_percent () >= 25)
			   {
				if(check_aggrostab( ch, fch ) )
				  aggrostab( ch, fch);
				else  /* guess the mob wins after all :) */
				   multi_hit( fch, ch, TYPE_UNDEFINED );
				runner = 2;
				return;
			   }
		 }
	  }

	 if (IS_NPC(fch) && (fch->pIndexData->action != NULL))
		  do_mob_action(fch, ch);
    }

    if (in_room == to_room) /* no circular follows */
	return;

    /* Followers are taken from the room as it stood, then moved one at a
       time. Walking the room list while moving them sent the walk on into
       the new room's list, and a follower whose own pet had just come
       along was moved a second time -- a room past the leader. */
    {
    CHAR_DATA *followers[64];
    int nfollow = 0;
    int k;

    for ( fch = in_room->people; fch != NULL && nfollow < 64; fch = fch->next_in_room )
	if ( fch->master == ch )
	    followers[nfollow++] = fch;

    for ( k = 0; k < nfollow; k++ )
    {
	fch = followers[k];
	if ( fch->in_room != in_room || fch->master != ch )
	    continue;

	if ( fch->master == ch && IS_AFFECTED(fch,AFF_CHARM)
	&&   fch->position < POS_STANDING)
	    do_stand(fch,"");

	if ( fch->master == ch && fch->position == POS_STANDING )
	{

	    if (IS_SET(ch->in_room->room_flags,ROOM_LAW)
	    &&  (IS_NPC(fch) && IS_SET(fch->act,ACT_AGGRESSIVE)))
	    {
		act("You can't bring $N into the city.",
		    ch,NULL,fch,TO_CHAR);
		act("You aren't allowed in the city.",
		    fch,NULL,NULL,TO_CHAR);
		return;
	    }

	    act( "You follow $N.", fch, NULL, ch, TO_CHAR );
	    move_char(fch, door, false);
	}
    }
    }

    return;
}



void do_north( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_NORTH, false );
    return;
}



void do_east( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_EAST, false );
    return;
}



void do_south( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_SOUTH, false );
    return;
}



void do_west( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_WEST, false );
    return;
}



void do_up( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_UP, false );
    return;
}



void do_down( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_DOWN, false );
    return;
}

void do_northeast( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_NORTHEAST, false );
    return;
}

void do_northwest( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_NORTHWEST, false );
    return;
}

void do_southeast( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_SOUTHEAST, false );
    return;
}

void do_southwest( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    move_char( ch, DIR_SOUTHWEST, false );
    return;
}

/* added by Eclipse */
void do_run( CHAR_DATA *ch, char *argument )
{
  char arg[MAX_INPUT_LENGTH];
  char arg1[MAX_INPUT_LENGTH];
  int distance = 0;
  int door = 0;
  int room_vnum, room_vnum2;

  runner = 1;

  argument = one_argument (argument, arg);
  argument = one_argument( argument, arg1 );

  /* Guard against being called while ch has no room (e.g. from a trap). */
  if ( ch->in_room == NULL )
  {
      runner = 0;
      return;
  }

  if (arg[0] == '\0')
    {
	 send_to_char( "Specify a direction.\n\r", ch);
         runner = 0;
	 return;
    }

   /* crash bug fix - Rico 8/2/98 */
    if(is_affected(ch,skill_lookup("confuse") )||
       is_affected(ch,skill_lookup("maze") ) )
    {
       send_to_char("You can't run until you regain your sense of direction.\n\r",ch);
       runner = 0;
       return;
    }


    /* Any start of a direction's name (door_direction_word). */
    door = door_direction_word( arg );
    if ( door < 0 )
    {
	/* door starts at 0, so anything unrecognised used to run north. */
	send_to_char( "Run in which direction?\n\r", ch );
	runner = 0;
	return;
    }

  if( arg1[0] == '\0')
	distance = 30;
  else if( is_number(arg1) )
    {
	/* Long enough to overflow is capped, or refused if negative. */
	if ( strlen( arg1 ) > 4 )
	    distance = arg1[0] == '-' ? -1 : 30;
	else if ( !parse_int( arg1, INT_MIN, INT_MAX, &distance ) )
	    distance = -1;
    }
  else
    {
	 send_to_char("Distance must be a number from 1 to 30.\n\r",ch);
         runner = 0;
	 return;
    }

  /*
   * is_number() accepts a sign, and the loop below counts down to zero,
   * so RUN EAST -1 never reached zero: it ran until a wall stopped it,
   * however far that was. That is the "run ignores its maximum" report.
   */
  if (distance < 1)
    {
	 send_to_char("Distance must be a number from 1 to 30.\n\r",ch);
         runner = 0;
	 return;
    }

  if (distance > 30)
        distance = 30;

  /* The below variables added to keep people from running around in rooms
     that lead back to themselves, it tended to crash the mud - Rico */

  room_vnum = ch->in_room->vnum;
  room_vnum2 = 0;


  while( distance != 0 )
  {
	distance -= 1;

	if ( runner == 2 )
	  {
	    runner = 0;
	    break;
	  }

        if (room_vnum == room_vnum2)
          {
            runner = 0;
            break;
          }

	switch( door )
	{
	case 0: move_char( ch, DIR_NORTH, false );
	break;

	case 1: move_char( ch, DIR_EAST, false );
	break;

	case 2: move_char( ch, DIR_SOUTH, false );
	break;

	case 3: move_char( ch, DIR_WEST, false );
	break;

	case 4: move_char( ch, DIR_UP, false );
	break;

	case 5: move_char( ch, DIR_DOWN, false );
	break;

	case 6: move_char( ch, DIR_NORTHEAST, false );
	break;

	case 7: move_char( ch, DIR_NORTHWEST, false );
	break;

	case 8: move_char( ch, DIR_SOUTHEAST, false );
	break;

	case 9: move_char( ch, DIR_SOUTHWEST, false );
	break;

	}

     /* Crash fix: if ch was killed by an arrival trap, in_room is NULL;
        move_char returns without setting runner=2 in that path. */
     if ( ch->in_room == NULL )
     {
         runner = 0;
         return;
     }

     room_vnum2 = ch->in_room->vnum;

  }

  runner=0;
  return;

}

/*
 * Speedwalk: parse compact direction strings like 5n2e3s into sequential moves.
 * Accepts any mix of [count][dir] tokens where dir is n/e/s/w/u/d/ne/nw/se/sw.
 * Example: "speedwalk 3n2e1s" moves north 3, east 2, south 1.
 * The individual steps use do_run internally so confusion/maze checks still apply.
 */
void do_speedwalk( CHAR_DATA *ch, char *argument )
{
    char runarg[16];
    const char *p;
    int count;
    char dir[4];
    int dlen;

    if ( IS_NPC(ch) )
        return;

    if ( argument[0] == '\0' )
    {
        send_to_char( "Speedwalk where?  Example: speedwalk 3n2esw\n\r", ch );
        return;
    }

    p = argument;

    while ( *p != '\0' )
    {
        /* skip whitespace between tokens */
        while ( *p == ' ' ) p++;
        if ( *p == '\0' ) break;

        /* optional leading count */
        count = 0;
        while ( *p >= '0' && *p <= '9' )
        {
            /* Stop growing past the cap so a long digit run cannot
               overflow into a negative count. */
            if ( count <= 30 )
                count = count * 10 + (*p - '0');
            p++;
        }
        if ( count == 0 ) count = 1;
        if ( count > 30 ) count = 30;   /* cap matches do_run's 30-step limit */

        /* direction token: up to 2 chars (ne/nw/se/sw) */
        dlen = 0;
        while ( dlen < 3 && *p != '\0'
                && ( *p == 'n' || *p == 'e' || *p == 's'
                  || *p == 'w' || *p == 'u' || *p == 'd' ) )
        {
            dir[dlen++] = *p++;
            /* two-char diagonal: consume second char only if it completes one */
            if ( dlen == 1
              && ( dir[0] == 'n' || dir[0] == 's' )
              && ( *p == 'e' || *p == 'w' ) )
            {
                dir[dlen++] = *p++;
            }
            break;
        }
        dir[dlen] = '\0';

        if ( dlen == 0 )
        {
            /* unrecognised character -- skip it */
            p++;
            continue;
        }

        /* build the argument for do_run: "<dir> <count>" */
        snprintf( runarg, sizeof(runarg), "%s %d", dir, count );

        /* do_run handles multi-step movement internally */
        do_run( ch, runarg );

        /* stop if killed/extracted */
        if ( ch->in_room == NULL )
            return;

        /* stop if combat broke out */
        if ( ch->fighting != NULL )
            return;
    }
}


/*
 * The direction a word names, or -1: ne, nw, se and sw, or any start of
 * a direction's name, the way the movement commands take one (owner,
 * 2026-11-10: "op wes doesn't work for open west"). dir_name lists the
 * plain directions before the diagonals, as the command table does, so
 * a start two of them share is the plain one -- "no" and "nor" are
 * north, "so" south -- and a diagonal by name needs the letter that
 * parts it ("northe", "southw") or its two-letter form. Every command
 * that reads a direction a player typed asks this.
 */
int door_direction_word( const char *arg )
{
    static const char *const shorts[] = { "ne", "nw", "se", "sw" };
    int door;

    if ( arg == NULL || arg[0] == '\0' )
	return -1;
    for ( door = 0; door < 4; door++ )
	if ( !str_cmp( arg, shorts[door] ) )
	    return DIR_NORTHEAST + door;
    for ( door = 0; door <= DIR_SOUTHWEST; door++ )
	if ( !str_prefix( arg, dir_name[door] ) )
	    return door;
    return -1;
}

/* Whether `word` names a direction with a door the character can see:
   then it is that door, before any object it might also begin the name
   of ("open s" with a sack in the pack, a south door in the room).
   A secret door is never named by its direction. */
static bool door_word_names_door( CHAR_DATA *ch, const char *word )
{
    EXIT_DATA *pexit;
    int door;

    if ( ch->in_room == NULL || ( door = door_direction_word( word ) ) < 0 )
	return false;
    pexit = ch->in_room->exit[door];
    return pexit != NULL
        && IS_SET(pexit->exit_info, EX_ISDOOR)
        && !IS_SET(pexit->exit_info, EX_SECRET);
}

/*
 * Takes the command's whole argument, not just its first word.
 *
 * "open door east" used to read only "door", match it against the
 * room's exits in direction order and open the first door it found --
 * so in a room with two doors the second could only be reached as
 * "open east" or "open 2.door", and the direction the player named was
 * silently ignored. A direction after the keyword now says which door.
 */
int find_door( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char dir_arg[MAX_INPUT_LENGTH];
    char arg2[MAX_STRING_LENGTH];
    EXIT_DATA *pexit;
    int door;

    argument = one_argument( argument, arg );
    one_argument( argument, dir_arg );

    door = door_direction_word( arg );
    if ( door < 0 && dir_arg[0] != '\0'
    &&   ( door = door_direction_word( dir_arg ) ) >= 0 )
	toc_strlcpy( arg, dir_arg, sizeof(arg) );

    if ( door < 0 )
    {
	int number;

	number = number_argument(arg, arg2);
	if (number == 0)
	    number = 1;

	for ( door = 0; door <= 9; door++ )
	{
	    if ( ( pexit = ch->in_room->exit[door] ) != NULL
	    &&   IS_SET(pexit->exit_info, EX_ISDOOR)
	    &&   pexit->keyword != NULL
	    &&   is_full_name( arg2, pexit->keyword ) )
	    {
		number--;
		if (number == 0)
		    return door;
	    }
	}
	act( "I see no $T here.", ch, NULL, arg, TO_CHAR );
	return -1;
    }

    if ( ( ( pexit = ch->in_room->exit[door] ) == NULL )
    ||     ( IS_SET(pexit->exit_info, EX_SECRET) ) )
    {
	act( "I see no door $T here.", ch, NULL, arg, TO_CHAR );
	return -1;
    }

    /* Say why: "You can't do that." read like a refusal, and players
       tried the same exit three times running (play journal, 2026-10-22). */
    if ( !IS_SET(pexit->exit_info, EX_ISDOOR) )
    {
	char where[MAX_INPUT_LENGTH];

	if ( door == DIR_UP || door == DIR_DOWN )
	    toc_strlcpy( where, door == DIR_UP ? "above you" : "below you",
	                 sizeof(where) );
	else
	    snprintf( where, sizeof(where), "to the %s", dir_name[door] );
	act( "There is no door $T, just open passage.", ch, NULL, where, TO_CHAR );
	return -1;
    }

    return door;
}



void do_open( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int door;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Open what?\n\r", ch );
	return;
    }

    if ( !door_word_names_door( ch, arg )
    &&   ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	/* 'open object' */

	/* The Magic Book opens on its recipes (magic2.c). */
	if ( craft_recipe_book( ch, obj ) )
	    return;

	/* The trial owl's wax-sealed envelope opens to its hint (hp_trial.c). */
	if ( hp_trial_envelope_look( ch, arg ) )
	    return;

	/* Winter Veil wrapped gifts unwrap to a festive surprise (holiday.c). */
	if ( holiday_open_gift( ch, obj ) )
	    return;

	  if(obj->trapped != NULL)
	  {
	    CHAR_DATA *temp_ch;

	    act("$N has been let out of $p!",ch,obj,obj->trapped,TO_CHAR);
	    act("$N has been let out of $p!",ch,obj,obj->trapped,TO_ROOM);
	    temp_ch = obj->trapped;
	    char_from_obj(obj);
	    act("$n has let you out of $p!",ch,obj,temp_ch,TO_VICT);
	    extract_obj(obj);
	    if(IS_NPC(temp_ch) && IS_SET(temp_ch->act,ACT_AGGRESSIVE) )
	    {
	      act("$N says, 'Thanks for letting me out,'",ch,NULL,temp_ch,TO_CHAR);
	      act("'but I was in there for a reason.' $N grins evilly at you.",
		  ch,NULL,temp_ch,TO_CHAR);
	      one_hit(temp_ch,ch,TYPE_UNDEFINED);
	    }
	    return;
	  }

        if (obj->item_type == ITEM_SOUL_CONTAINER && obj->value[3] != 0)
        {
            MOB_INDEX_DATA *pMobIndex;
            CHAR_DATA *temp_ch;
            char buf[MAX_STRING_LENGTH];
            bool attacks_opener;
            pMobIndex = get_mob_index( obj->value[3]);
            if (pMobIndex == NULL)
            {
              send_to_char("BUG!! There's not a valid mob in the bottle!\n\r",ch);
              extract_obj(obj);
              snprintf(buf, sizeof(buf), "BUG!!!  %s had a soul container without a valid mob!", ch->name);
              wizinfo(buf,LEVEL_IMMORTAL);
              log_string(buf);
              return;
            }

            /* A bottle filled before Hyrule refused the spell (review,
               2026-11-10) let a guardian loose anywhere, and after the
               next reset there were two. Hyrule takes its own back. */
            /* So does a wanderer or the herald, one of a kind each,
               bottled before the trap refused them (review, Dec 4,
               2026): the one in the world stays the only one. */
            if ( hyrule_native_vnum( pMobIndex->vnum )
            ||   pMobIndex->vnum == MOB_VNUM_TREASURE_GOBLIN
            ||   pMobIndex->vnum == MOB_VNUM_CARTOGRAPHER
            ||   pMobIndex->vnum == MOB_VNUM_BLACK_MARKET
            ||   pMobIndex->vnum == MOB_VNUM_DUNGEON_HERALD )
            {
                act( hyrule_native_vnum( pMobIndex->vnum )
                     ? "The essence in $p slips free and is gone, back to Hyrule."
                     : "The essence in $p slips free and is gone.",
                     ch, obj, NULL, TO_CHAR );
                act( "Something slips out of $p and is gone.", ch, obj, NULL, TO_ROOM );
                extract_obj( obj );
                if ( !IS_NPC(ch) )
                    save_char_obj( ch );
                return;
            }

            temp_ch = create_mobile( pMobIndex );
            char_to_room( temp_ch, ch->in_room );
            act("$N has been let out of $p!",ch,obj,temp_ch,TO_CHAR);
            act("$N has been let out of $p!",ch,obj,temp_ch,TO_ROOM);

            attacks_opener = number_percent() > 70
                && !IS_SET(ch->in_room->room_flags, ROOM_SAFE);
            extract_obj(obj);
            if ( !IS_NPC(ch) )
                save_char_obj(ch);
            if ( attacks_opener )
                one_hit(temp_ch,ch,TYPE_UNDEFINED);
            return;
        }

        if (obj->item_type == ITEM_SOUL_CONTAINER && obj->value[3] == 0)
        {
            send_to_char("There is no mob in the bottle.\n\r",ch);
            return;
        }



	if ( obj->item_type == ITEM_MANIPULATION)
	    { act( "I see no $T here.", ch, NULL, arg, TO_CHAR ); return; }

	if ( obj->item_type == ITEM_SCROLL )
	    { send_to_char( "You can't open a scroll -- try RECITE or READ.\n\r", ch ); return; }
	if ( obj->item_type == ITEM_MAP )
	    { send_to_char( "You can't open a map -- try READ.\n\r", ch ); return; }
	if ( obj->item_type != ITEM_CONTAINER )
	    { send_to_char( "That's not a container.\n\r", ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSED) )
	    { send_to_char( "It's already open.\n\r",      ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSEABLE) )
	    { send_to_char( "You can't do that.\n\r",      ch ); return; }
	if ( IS_SET(obj->value[1], CONT_LOCKED) )
	    { send_to_char( "It's locked.\n\r",            ch ); return; }
	/* A dungeon's mimic or cursed chest (dungeon_events.c). */
	if ( dungeon_events_open( ch, obj ) )
	    return;

	REMOVE_BIT(obj->value[1], CONT_CLOSED);
	send_to_char( "Ok.\n\r", ch );
	act( "$n opens $p.", ch, obj, NULL, TO_ROOM );
	/* A dungeon's treasure chest, opened by one who beat its guardian. */
	if ( obj->pIndexData != NULL
	&&   obj->pIndexData->vnum >= 30640 && obj->pIndexData->vnum <= 30648 )
	    achievement_record_hyrule_chest( ch, obj->pIndexData->vnum - 30640 );
	return;
    }

    if ( ( door = find_door( ch, argument ) ) >= 0 )
    {
	/* 'open door' */
	ROOM_INDEX_DATA *to_room;
	EXIT_DATA *pexit;
	EXIT_DATA *pexit_rev;

	pexit = ch->in_room->exit[door];
	if ( hyrule_seal_refuses( ch, ch->in_room, pexit ) )
	    return;
	if ( !IS_SET(pexit->exit_info, EX_CLOSED) )
	    { send_to_char( "It's already open.\n\r",      ch ); return; }
	if (  IS_SET(pexit->exit_info, EX_LOCKED) ||
	      IS_SET(pexit->exit_info, EX_WIZLOCKED) )
	    { send_to_char( "It's locked.\n\r",            ch ); return; }

	if ( IS_SET(pexit->exit_info, EX_SECRET) )
	{
          if(is_full_name(arg,pexit->keyword))
	  {
	    act( "$n opens a secret door.", ch, NULL, NULL, TO_ROOM );
	    send_to_char( "You open a secret door.\n\r", ch );
	    REMOVE_BIT(pexit->exit_info, EX_CLOSED);
	    REMOVE_BIT(pexit->exit_info, EX_SECRET);
	  }
	  else
	  {
	    act("You see no $T here.",ch,NULL,argument,TO_CHAR);
	    return;
	  }
	}
	else
	{
	    REMOVE_BIT(pexit->exit_info, EX_CLOSED);
	    act( "$n opens the $d.", ch, NULL, pexit->keyword, TO_ROOM );
	    send_to_char( "Ok.\n\r", ch );
	}

	/* open the other side */
	if ( ( to_room   = pexit->u1.to_room            ) != NULL
	&&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != NULL
	&&   pexit_rev->u1.to_room == ch->in_room )
	{
	    CHAR_DATA *rch;
	    char *msg = "The $d opens.";

	    REMOVE_BIT( pexit_rev->exit_info, EX_CLOSED );
	    if ( IS_SET(pexit_rev->exit_info, EX_SECRET) )
	    {
		REMOVE_BIT( pexit_rev->exit_info, EX_SECRET );
		msg = "A previously unseen door opens.";
	    }
	    for ( rch = to_room->people; rch != NULL; rch = rch->next_in_room )
	      act( msg, rch, NULL, pexit_rev->keyword, TO_CHAR );

	    {
		CHAR_DATA *rch_next;
		for ( rch = to_room->people; rch != NULL; rch = rch_next )
		{
		    rch_next = rch->next_in_room;
		if(IS_NPC(rch) && IS_SET(rch->off_flags, OFF_ATTACK_DOOR_OPENER) )
		{
		  char_from_room(rch);
		  char_to_room(rch,ch->in_room);

		  if(IS_SET(rch->act, ACT_AGGRESSIVE) )
		  {
		    act("Didn't anyone ever teach you to KNOCK $N!",rch,NULL,ch,TO_NOTVICT);
		    act("Didn't anyone ever teach you to KNOCK $N!",rch,NULL,ch,TO_VICT);
		    one_hit(rch,ch,TYPE_UNDEFINED);
		    if ( ch->in_room == NULL )
		        break;  /* ch was killed; ch->in_room is invalid */
		  }
		  else
		  {
		    act("Didn't your parents teach you to KNOCK $N!",rch,NULL,ch,TO_NOTVICT);
		    act("Didn't your parents teach you to KNOCK $N!",rch,NULL,ch,TO_VICT);
		    act("$n slaps $N for $e's impoliteness.",rch,NULL,ch,TO_NOTVICT);
		    act("$n slaps you for your impoliteness.",rch,NULL,ch,TO_VICT);
		  }
		}
		}  /* end for rch_next loop */
	    }  /* end attack-door-opener block */
	}
    }

    return;
}



void do_close( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int door;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Close what?\n\r", ch );
	return;
    }

    if ( !door_word_names_door( ch, arg )
    &&   ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	/* 'close object' */
	if ( obj->item_type != ITEM_CONTAINER )
	    { send_to_char( "That's not a container.\n\r", ch ); return; }
	if ( IS_SET(obj->value[1], CONT_CLOSED) )
	    { send_to_char( "It's already closed.\n\r",    ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSEABLE) )
	    { send_to_char( "You can't do that.\n\r",      ch ); return; }

	SET_BIT(obj->value[1], CONT_CLOSED);
	send_to_char( "Ok.\n\r", ch );
	act( "$n closes $p.", ch, obj, NULL, TO_ROOM );
	return;
    }

    if ( ( door = find_door( ch, argument ) ) >= 0 )
    {
	/* 'close door' */
	ROOM_INDEX_DATA *to_room;
	EXIT_DATA *pexit;
	EXIT_DATA *pexit_rev;

	pexit	= ch->in_room->exit[door];
	if ( IS_SET(pexit->exit_info, EX_CLOSED) && pexit->lock != 4)
	    { send_to_char( "It's already closed.\n\r",    ch ); return; }

	SET_BIT(pexit->exit_info, EX_CLOSED);
	if ( pexit->lock == 3 )
	{
	    act( "There is a bright flash of light as $n closes the $d",
		ch, NULL, pexit->keyword, TO_ROOM );
	    act( "There is a bright flash of light as you close the $d",
		ch, NULL, pexit->keyword, TO_CHAR );
	    SET_BIT(pexit->exit_info, EX_WIZLOCKED);
	} else if ( pexit->lock == 4 )
	{
	  if(is_full_name(arg,pexit->keyword))
	  {
	    act( "$n closes a secret door which becomes almost hidden.",
		ch, NULL, pexit->keyword, TO_ROOM );
	    act( "You close a secret door which is now almost hidden.",
		ch, NULL, pexit->keyword, TO_CHAR );
	    SET_BIT(pexit->exit_info, EX_SECRET);
	  }
	  else
	  {
	    act("You see no $T here.",ch,NULL,argument, TO_CHAR);
	    return;
	  }
	} else
	{
	    act( "$n closes the $d.", ch, NULL, pexit->keyword, TO_ROOM );
	    send_to_char( "Ok.\n\r", ch );
	}

	/* close the other side */
	if ( ( to_room   = pexit->u1.to_room            ) != NULL
	&&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != 0
	&&   pexit_rev->u1.to_room == ch->in_room )
	{
	    CHAR_DATA *rch;

	    SET_BIT( pexit_rev->exit_info, EX_CLOSED );
	    if ( pexit_rev->lock == 3 )
		SET_BIT(pexit_rev->exit_info, EX_WIZLOCKED);
	    else if ( pexit_rev->lock == 4 )
	        SET_BIT(pexit_rev->exit_info, EX_SECRET);
	    else
                for ( rch=to_room->people; rch!=NULL; rch=rch->next_in_room )
		    act( "The $d closes.", rch, NULL, pexit_rev->keyword,
				 TO_CHAR );
	}
    }

    return;
}



/* A key that opens Hyrule's small-key doors: the dungeons' own, and the
   two the shops sell. The Magical Key opens them too, and is never used up. */
static bool is_hyrule_small_key( int vnum )
{
    return vnum == HYRULE_SMALL_KEY_VNUM
        || vnum == OBJ_VNUM_HYRULE_SHOP_KEY
        || vnum == OBJ_VNUM_HYRULE_SHOP_KEY_CHEAP;
}

/*
 * What a lock wants, named (players' logs, 2026-11-15: UNLOCK answered "You
 * lack the key." seventeen times in a week, and players tried every key
 * they held). The key is named by its short description, never where it
 * lies; a lock whose key exists nowhere in the world says so, since no
 * search will find it.
 */
static void lack_key_message( CHAR_DATA *ch, int key, const char *verb )
{
    OBJ_INDEX_DATA *pkey = key > 0 ? get_obj_index( key ) : NULL;
    char buf[MAX_STRING_LENGTH];

    if ( pkey == NULL || pkey->short_descr == NULL || pkey->short_descr[0] == '\0' )
    {
        send_to_char( "No key you could find fits this lock.\n\r", ch );
        return;
    }
    snprintf( buf, sizeof(buf), "You lack the key: it takes %s to %s it.\n\r",
              pkey->short_descr, verb );
    send_to_char( buf, ch );
}

bool has_key( CHAR_DATA *ch, int key )
{
    OBJ_DATA *obj;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
	if ( obj->pIndexData != NULL && obj->pIndexData->vnum == key
	/* A vault key opens its own run's vaults only (dungeon.c). */
	&&   ( key != OBJ_VNUM_DUNGEON_KEY || dungeon_key_fits( obj, ch->in_room ) ) )
	    return true;
	if ( key == HYRULE_SMALL_KEY_VNUM
	&&   obj->pIndexData != NULL
	&&   ( obj->pIndexData->vnum == HYRULE_MAGICAL_KEY_VNUM
	    || is_hyrule_small_key( obj->pIndexData->vnum ) ) )
	    return true;
    }

    return false;
}

static void consume_hyrule_small_key( CHAR_DATA *ch, int key )
{
    OBJ_DATA *obj;

    if ( key != HYRULE_SMALL_KEY_VNUM || !is_hyrule_room(ch->in_room)
    ||   has_key( ch, HYRULE_MAGICAL_KEY_VNUM ) )
        return;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL
        &&   is_hyrule_small_key( obj->pIndexData->vnum ) )
        {
            extract_obj( obj );
            send_to_char( "The small key vanishes into the dungeon lock.\n\r", ch );
            return;
        }
    }
}



void do_lock( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int door;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Lock what?\n\r", ch );
	return;
    }

    if ( !door_word_names_door( ch, arg )
    &&   ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	/* 'lock object' */
	if ( obj->item_type != ITEM_CONTAINER )
	    { send_to_char( "That's not a container.\n\r", ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSED) )
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( obj->value[2] < 0 )
	    { send_to_char( "It can't be locked.\n\r",     ch ); return; }
	if ( !has_key( ch, obj->value[2] ) )
	    { lack_key_message( ch, obj->value[2], "lock" ); return; }
	if ( IS_SET(obj->value[1], CONT_LOCKED) )
	    { send_to_char( "It's already locked.\n\r",    ch ); return; }

	SET_BIT(obj->value[1], CONT_LOCKED);
	send_to_char( "*Click*\n\r", ch );
	act( "$n locks $p.", ch, obj, NULL, TO_ROOM );
	return;
    }

    if ( ( door = find_door( ch, argument ) ) >= 0 )
    {
	/* 'lock door' */
	ROOM_INDEX_DATA *to_room;
	EXIT_DATA *pexit;
	EXIT_DATA *pexit_rev;

	pexit	= ch->in_room->exit[door];
	if ( !IS_SET(pexit->exit_info, EX_CLOSED) )
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( pexit->key < 0 )
	    { send_to_char( "It can't be locked.\n\r",     ch ); return; }
	if ( !has_key( ch, pexit->key) )
	    { lack_key_message( ch, pexit->key, "lock" ); return; }
	if ( IS_SET(pexit->exit_info, EX_LOCKED) )
	    { send_to_char( "It's already locked.\n\r",    ch ); return; }

	SET_BIT(pexit->exit_info, EX_LOCKED);
	send_to_char( "*Click*\n\r", ch );
	act( "$n locks the $d.", ch, NULL, pexit->keyword, TO_ROOM );

	/* lock the other side */
	if ( ( to_room   = pexit->u1.to_room            ) != NULL
	&&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != 0
	&&   pexit_rev->u1.to_room == ch->in_room )
	{
	    SET_BIT( pexit_rev->exit_info, EX_LOCKED );
	}
    }

    return;
}

/* Doorbash coded mostly from the pick lock skill, added on 11/11/97 by Ricochet*/

void do_doorbash( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    int door;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Bash what door?\n\r", ch );
        return;
    }

    if(IS_NPC(ch) )
        return;

    if( ch->fighting != NULL)
    {
      send_to_char("You can't do that, you're fighting!\n\r",ch);
      return;
    }

    if ( ( door = find_door( ch, argument ) ) < 0 )
        return;

    /* Find and validate the door before committing the skill attempt. */
    {
        ROOM_INDEX_DATA *to_room;
        EXIT_DATA *pexit;
        EXIT_DATA *pexit_rev;

        pexit = ch->in_room->exit[door];
        if ( hyrule_seal_refuses( ch, ch->in_room, pexit )
        ||   hyrule_shutter_needs_no_key( ch, pexit ) )
            return;
        if ( !IS_SET(pexit->exit_info, EX_CLOSED) )
            { send_to_char( "It's not closed.\n\r", ch ); return; }
        if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) )
            { send_to_char( "This lock is magical. You can't bash it open.\n\r", ch); return; }
        /* Hyrule's locked doors take their small key, and a bashed one
           stood open for everybody until the next reset (audit,
           2026-11-10). A refusal, before the lag. */
        if ( is_hyrule_room( ch->in_room ) && IS_SET(pexit->exit_info, EX_LOCKED) )
            { send_to_char( "Old magic binds this door; it wants its key, not your shoulder.\n\r", ch ); return; }
        /* Nor a dungeon vault's, from either side (dungeon.c, review
           2026-12-02). */
        if ( dungeon_vault_lock( ch->in_room, pexit ) )
            { send_to_char( "The vault's iron door wants its key, not your shoulder.\n\r", ch ); return; }

        WAIT_STATE( ch, skill_table[gsn_doorbash].beats );
        /* Untrained is never rescued by luck (review, Dec 4, 2026). */
        if ( skill_untrained( ch, ch->pcdata->learned[gsn_doorbash] )
        ||   skill_roll_missed( ch, number_percent( ) > ch->pcdata->learned[gsn_doorbash] ) )
        {
            send_to_char( "You slam into the door but it refuses to budge.\n\r", ch);
            act( "$n slams into a door but nothing happens.", ch, NULL, NULL, TO_ROOM );
            ch->position = POS_RESTING;
            check_improve(ch,gsn_doorbash,false,2);
            return;
        }

        REMOVE_BIT(pexit->exit_info, EX_LOCKED);
        REMOVE_BIT(pexit->exit_info, EX_CLOSED);
        send_to_char( "You slam into the door and it shatters!!\n\r", ch );
        act( "$n slams into a door and it shatters!", ch, NULL, NULL, TO_ROOM );
        check_improve(ch,gsn_doorbash,true,2);

        /* bash open the other side */
        if ( ( to_room   = pexit->u1.to_room            ) != NULL
        &&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != NULL
        &&   pexit_rev->u1.to_room == ch->in_room )
        {
            REMOVE_BIT(pexit_rev->exit_info, EX_CLOSED);
            REMOVE_BIT(pexit_rev->exit_info, EX_LOCKED);
        }
    }

    return;
}



void do_unlock( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    int door;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Unlock what?\n\r", ch );
	return;
    }

    if(IS_NPC(ch) )
	return;

    if( ch->fighting != NULL)
    {
      send_to_char("You can't do that, you're fighting!\n\r",ch);
      return;
    }

    if ( !door_word_names_door( ch, arg )
    &&   ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	/* 'unlock object' */
	if ( obj->trapped != NULL )
	    { send_to_char("It's already unlocked.\n\r",ch); return; }
	if ( obj->item_type != ITEM_CONTAINER )
	    { send_to_char( "That's not a container.\n\r", ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSED) )
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( obj->value[2] < 0 )
	    { send_to_char( "It can't be unlocked.\n\r",   ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_LOCKED) )
	    { send_to_char( "It's already unlocked.\n\r",  ch ); return; }
	if ( !has_key( ch, obj->value[2] ) )
	    { lack_key_message( ch, obj->value[2], "unlock" ); return; }
	if ( IS_SET(obj->value[1], CONT_TRAPPED) )
	    {
	      if(number_percent () > 20)
	      {
	       trapped(ch,obj, obj->value[4]);
	       return;
	      }
	      else
		REMOVE_BIT(obj->value[1], CONT_TRAPPED);
	    }

	REMOVE_BIT(obj->value[1], CONT_LOCKED);
	send_to_char( "*Click*\n\r", ch );
	act( "$n unlocks $p.", ch, obj, NULL, TO_ROOM );
	return;
    }

    if ( ( door = find_door( ch, argument ) ) >= 0 )
    {
	/* 'unlock door' */
	ROOM_INDEX_DATA *to_room;
	EXIT_DATA *pexit;
	EXIT_DATA *pexit_rev;

	pexit = ch->in_room->exit[door];
	if ( hyrule_seal_refuses( ch, ch->in_room, pexit )
	||   hyrule_shutter_needs_no_key( ch, pexit ) )
	    return;
	if ( !IS_SET(pexit->exit_info, EX_CLOSED) )
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( pexit->key < 0 )
	    { send_to_char( "It can't be unlocked.\n\r",   ch ); return; }
	if ( !IS_SET(pexit->exit_info, EX_LOCKED) )
	    { send_to_char( "It's already unlocked.\n\r",  ch ); return; }
	if ( !has_key( ch, pexit->key) )
	    { lack_key_message( ch, pexit->key, "unlock" ); return; }
	if ( IS_SET(pexit->exit_info, EX_TRAPPED) )
	    {
	     if(number_percent () > 20)
	     {
	       trapped(ch,NULL, pexit->trap);
	       return;
	     }
	     else
	       REMOVE_BIT(pexit->exit_info, EX_TRAPPED);
	    }

	REMOVE_BIT(pexit->exit_info, EX_LOCKED);

	if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) )
	{
	    REMOVE_BIT(pexit->exit_info, EX_WIZLOCKED);
	    act("\nThere is a flash of light as you unlock the $d.\r",
		    ch, NULL, pexit->keyword, TO_CHAR );
	    act("\nThere is a flash of light as $n unlocks the $d.\r",
		    ch, NULL, pexit->keyword, TO_ROOM );
	}
	else
        {
	    send_to_char( "*Click*\n\r", ch );
	    act( "$n unlocks the $d.", ch, NULL, pexit->keyword, TO_ROOM );
        }

	/* unlock the other side */
	if ( ( to_room   = pexit->u1.to_room            ) != NULL
	&&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != NULL
	&&   pexit_rev->u1.to_room == ch->in_room )
	{
	    REMOVE_BIT( pexit_rev->exit_info, EX_LOCKED );
            if ( IS_SET(pexit_rev->exit_info, EX_WIZLOCKED) )
		REMOVE_BIT( pexit_rev->exit_info, EX_WIZLOCKED );
	    if ( IS_SET( pexit_rev->exit_info, EX_TRAPPED) )
		REMOVE_BIT( pexit_rev->exit_info, EX_TRAPPED);
	}

	consume_hyrule_small_key( ch, pexit->key );
    }

    return;
}



/* The skill roll, once the lock is known to be one that can open. A
   miss is a fumble, said a different way each time (owner, 2026-10-13);
   a lock that cannot open never gets here and says so instead. */
static bool pick_lock_roll_fails( CHAR_DATA *ch )
{
    static const char *fumble[] =
    {
	"Your pick slips and the tumblers drop back into place.",
	"You fumble at the keyhole and the pick skitters out of it.",
	"The pick catches, bends a little, and the lock holds.",
	"You feel the tumblers begin to give, then lose them again.",
	"A tumbler clicks over... and settles back.  Not this time.",
    };

    if ( IS_NPC(ch) )
	return false;
    /* Untrained is never rescued by luck (review, Dec 4, 2026). */
    if ( skill_untrained( ch, ch->pcdata->learned[gsn_pick_lock] )
    ||   skill_roll_missed( ch, number_percent( ) > ch->pcdata->learned[gsn_pick_lock] ) )
    {
	send_to_char( fumble[number_range( 0, 4 )], ch );
	send_to_char( "\n\r", ch );
	check_improve( ch, gsn_pick_lock, false, 2 );
	return true;
    }
    return false;
}

/* A recall prayer the gods did not answer. */
static void recall_miss_message( CHAR_DATA *ch )
{
    static const char *unheard[] =
    {
	"You stumble over the words of your prayer, and nothing happens.",
	"Your prayer goes up and comes back unanswered.",
    };

    send_to_char( unheard[number_range( 0,
        (int) ( sizeof(unheard) / sizeof(unheard[0]) ) - 1 )], ch );
    send_to_char( "\n\r", ch );
}

void do_pick( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *gch;
    OBJ_DATA *obj;
    int door;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Pick what?\n\r", ch );
	return;
    }

    if(IS_NPC(ch) )
     return;

    if( ch->fighting != NULL )
    {
      send_to_char("You can't do that, you're fightin!\n\r",ch);
      return;
    }


    WAIT_STATE( ch, skill_table[gsn_pick_lock].beats );

    /* look for guards */
    for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
    {
	if ( IS_NPC(gch) && IS_AWAKE(gch) && ch->level + 5 < gch->level )
	{
	    act( "$N is standing too close to the lock.",
		ch, NULL, gch, TO_CHAR );
	    return;
	}
    }

    /* A lock that can never open says so before any roll: the roll used
       to come first, so a pickproof door answered "You failed." like a
       missed roll, and a thief at 75% spent 150 attempts on three such
       doors before filing a bug (Alaric, 2026-10-11). Most locked doors
       in the world are pickproof, so the difference matters. */
    if ( !door_word_names_door( ch, arg )
    &&   ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	/* 'pick object' */
	if ( obj->item_type != ITEM_CONTAINER )
	    { send_to_char( "That's not a container.\n\r", ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSED) )
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( obj->value[2] < 0 )
	    { send_to_char( "It can't be unlocked.\n\r",   ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_LOCKED) )
	    { send_to_char( "It's already unlocked.\n\r",  ch ); return; }
	if ( IS_SET(obj->value[1], CONT_PICKPROOF) )
	    { send_to_char( "This lock is beyond any pick; it cannot be picked.\n\r", ch ); return; }
	if ( pick_lock_roll_fails( ch ) )
	    return;
	if ( IS_SET(obj->value[1], CONT_TRAPPED) )
	    { trapped(ch, obj, obj->value[4]); return; }

	REMOVE_BIT(obj->value[1], CONT_LOCKED);
	send_to_char( "*Click*\n\r", ch );
	check_improve(ch,gsn_pick_lock,true,2);
	act( "$n picks $p.", ch, obj, NULL, TO_ROOM );
	return;
    }

    if ( ( door = find_door( ch, argument ) ) >= 0 )
    {
	/* 'pick door' */
	ROOM_INDEX_DATA *to_room;
	EXIT_DATA *pexit;
	EXIT_DATA *pexit_rev;

	pexit = ch->in_room->exit[door];
	if ( hyrule_seal_refuses( ch, ch->in_room, pexit )
	||   hyrule_shutter_needs_no_key( ch, pexit ) )
	    return;
	if ( !IS_SET(pexit->exit_info, EX_CLOSED) && !IS_IMMORTAL(ch))
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( pexit->key < 0 && !IS_IMMORTAL(ch))
	    { send_to_char( "It can't be picked.\n\r",     ch ); return; }
	if ( !IS_SET(pexit->exit_info, EX_LOCKED) )
	    { send_to_char( "It's already unlocked.\n\r",  ch ); return; }
	if ( IS_SET(pexit->exit_info, EX_PICKPROOF) && !IS_IMMORTAL(ch))
	    { send_to_char( "This lock is beyond any pick; it cannot be picked.\n\r", ch ); return; }
	if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) && !IS_IMMORTAL(ch))
	    { send_to_char( "This lock is magical. You can't pick it.\n\r", ch);
	      return;
	    }
	if ( pick_lock_roll_fails( ch ) )
	    return;
	if ( IS_SET(pexit->exit_info, EX_TRAPPED) )
	  {
	    trapped(ch,NULL, pexit->trap);
	    return;
	  }

	REMOVE_BIT(pexit->exit_info, EX_LOCKED);
	send_to_char( "*Click*\n\r", ch );
	act( "$n picks the $d.", ch, NULL, pexit->keyword, TO_ROOM );
	check_improve(ch,gsn_pick_lock,true,2);

	/* pick the other side */
	if ( ( to_room   = pexit->u1.to_room            ) != NULL
	&&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != NULL
	&&   pexit_rev->u1.to_room == ch->in_room )
	{
	    REMOVE_BIT( pexit_rev->exit_info, EX_LOCKED );
	}
    }

    return;
}




void do_stand( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    if(!IS_NPC(ch) && ch->pcdata->mounted)
    {
      send_to_char("You must dismount first.\n\r",ch);
      return;
    }

    switch ( ch->position )
    {
    case POS_SLEEPING:
	if ( IS_AFFECTED(ch, AFF_SLEEP) )
	    { send_to_char( "You can't wake up!\n\r", ch ); return; }
    if ( !IS_NPC(ch) && ch->pcdata->condition[COND_DRUNK]  > 25)
    {
      send_to_char("You wake up but feel dizzy, you'd better rest awhile.\n\r",ch);
      ch->position = POS_RESTING;
      act("$n wakes up.",ch,NULL,NULL,TO_ROOM);
        affect_strip(ch, gsn_stealth);
        break;
    }

	send_to_char( "You wake and stand up.\n\r", ch );
	act( "$n wakes and stands up.", ch, NULL, NULL, TO_ROOM );
	ch->position = POS_STANDING;
        affect_strip(ch, gsn_stealth);
	break;

    case POS_RESTING: case POS_SITTING:
    if ( !IS_NPC(ch) && ch->pcdata->condition[COND_DRUNK]  > 25)
    {
        send_to_char("You are too drunk to stand.\n\r",ch);
        break;
    }

	send_to_char( "You stand up.\n\r", ch );
	act( "$n stands up.", ch, NULL, NULL, TO_ROOM );
	ch->position = POS_STANDING;
	break;

    case POS_STANDING:
	send_to_char( "You are already standing.\n\r", ch );
	break;

    case POS_FIGHTING:
	send_to_char( "You are already fighting!\n\r", ch );
	break;
    }

    return;
}



void do_rest( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    if(!IS_NPC(ch) && ch->pcdata->mounted)
    {
      send_to_char("You must dismount first.\n\r",ch);
      return;
    }

    switch ( ch->position )
    {
    case POS_SLEEPING:
	if(IS_AFFECTED(ch,AFF_SLEEP) )
	  {send_to_char("You can't wake up!",ch); return;}
	send_to_char( "You wake up and start resting.\n\r", ch );
	act ("$n wakes up and starts resting.",ch,NULL,NULL,TO_ROOM);
	ch->position = POS_RESTING;
        affect_strip(ch, gsn_stealth);
	break;

    case POS_RESTING:
	send_to_char( "You are already resting.\n\r", ch );
	break;

    case POS_STANDING:
	send_to_char( "You rest.\n\r", ch );
	act( "$n sits down and rests.", ch, NULL, NULL, TO_ROOM );
	ch->position = POS_RESTING;
	whoopee_sat( ch );      /* a whoopee cushion here (abilities_trick.c) */
	break;

    case POS_SITTING:
	send_to_char("You rest.\n\r",ch);
	act("$n rests.",ch,NULL,NULL,TO_ROOM);
	ch->position = POS_RESTING;
	break;

    case POS_FIGHTING:
	send_to_char( "You are already fighting!\n\r", ch );
	break;
    }


    return;
}


void do_sit (CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    if(!IS_NPC(ch) && ch->pcdata->mounted)
    {
      send_to_char("You must dismount first.\n\r",ch);
      return;
    }

    switch (ch->position)
    {
	case POS_SLEEPING:
	  if ( IS_AFFECTED(ch, AFF_SLEEP) )
	    { send_to_char( "You can't wake up!\n\r", ch ); return; }
	    send_to_char("You wake up.\n\r",ch);
	    act("$n wakes and sits up.",ch,NULL,NULL,TO_ROOM);
	    ch->position = POS_SITTING;
    	    affect_strip(ch, gsn_stealth);
	    break;
	case POS_RESTING:
	    send_to_char("You stop resting.\n\r",ch);
	    ch->position = POS_SITTING;
	    break;
	case POS_SITTING:
	    send_to_char("You are already sitting down.\n\r",ch);
	    break;
	case POS_FIGHTING:
	    send_to_char("Maybe you should finish this fight first?\n\r",ch);
	    break;
	case POS_STANDING:
	    send_to_char("You sit down.\n\r",ch);
	    act("$n sits down on the ground.",ch,NULL,NULL,TO_ROOM);
	    ch->position = POS_SITTING;
	    whoopee_sat( ch );  /* a whoopee cushion here (abilities_trick.c) */
	    break;
    }
    return;
}


void do_sleep( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    int chance = 0;
    bool fell_asleep = false;

    /* The Oracle's sanctum is no inn (oracle.c). */
    if ( oracle_refuses_sleep( ch ) )
	return;

    if(!IS_NPC(ch) && ch->pcdata->mounted)
    {
      send_to_char("You must dismount first.\n\r",ch);
      return;
    }

    if(is_affected(ch,skill_lookup("nerve damage") ) )
    {
      send_to_char("You're in too much pain to sleep.\n\r",ch);
      return;
    }

    /* Starving or parched: too hungry or thirsty to sleep (update.c).
       The SLEEP spell still works -- magic overrides the body. */
    if ( hunger_refuses_sleep( ch ) )
	return;

    switch ( ch->position )
    {
    case POS_SLEEPING:
	send_to_char( "You are already sleeping.\n\r", ch );
	break;

    case POS_RESTING:
    case POS_SITTING:
    case POS_STANDING:
	send_to_char( "You go to sleep.\n\r", ch );
	act( "$n goes to sleep.", ch, NULL, NULL, TO_ROOM );
	ch->position = POS_SLEEPING;
	fell_asleep = true;
	break;

    case POS_FIGHTING:
	send_to_char( "You are already fighting!\n\r", ch );
	break;
    }

    /* Only a character who has just fallen asleep loses stealth and rolls
       PHASE (code review, 2026-12-01): "already sleeping" and "already
       fighting" rolled it too, and it set the bit bare -- no timer, and
       nothing cleared it on WAKE or STAND.  It is STEALTH's own affect
       now, by STEALTH's rules, so it ends as STEALTH does. */
    if ( !fell_asleep )
	return;

    if( IS_AFFECTED2( ch, AFF2_STEALTH) )
       affect_strip(ch, gsn_stealth);
    vanish_break( ch );     /* asleep, no Vanish (abilities_hero.c) */

    if( ch->battleticks <= 0
    &&  ( chance = get_skill(ch,gsn_phase) ) > 1
    &&  skill_roll_landed( ch, number_percent() < chance ) )
    {
	AFFECT_DATA af;

	af.type      = gsn_stealth;
	af.level     = ch->level;
	af.duration  = 12;
	af.location  = APPLY_NONE;
	af.modifier  = 0;
	af.bitvector = 0;
	af.bitvector2 = AFF2_STEALTH;
	affect_to_char( ch, &af );
	check_improve( ch, gsn_phase,true,1);
    }
    return;
}



void do_wake( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
	{ do_stand( ch, argument ); return; }

    if ( !IS_AWAKE(ch) )
	{ send_to_char( "You are asleep yourself!\n\r",       ch ); return; }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	{ send_to_char( "They aren't here.\n\r",              ch ); return; }

    if ( IS_AWAKE(victim) )
	{ act( "$N is already awake.", ch, NULL, victim, TO_CHAR ); return; }

    if ( IS_AFFECTED(victim, AFF_SLEEP) )
	{ act( "You can't wake $M!",   ch, NULL, victim, TO_CHAR );  return; }

    victim->position = POS_STANDING;
    if ( !IS_NPC(ch) && ch->pcdata->condition[COND_DRUNK]  > 25 )
    victim->position = POS_RESTING;

    act( "You wake $M.", ch, NULL, victim, TO_CHAR );
    act( "$n wakes you.", ch, NULL, victim, TO_VICT );

    affect_strip(victim, gsn_stealth);
    return;
}



void do_sneak( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    AFFECT_DATA af;
    OBJ_DATA *obj;
    int iWear, chance;
    bool found;

    for (iWear=1, found=false; iWear<MAX_WEAR; iWear++)
    {
        obj = get_eq_char( ch, iWear);
        if ( (obj != NULL) && (IS_SET(obj->extra_flags, ITEM_METAL)))
            found=true;
    }

    if(IS_AFFECTED2(ch,AFF2_STEALTH) )
    {
      send_to_char("You can't sneak and stealth at the same time.\n\r",ch);
      return;
    }

    if (IS_NPC(ch))
	chance = number_percent();
    else
	chance = ch->pcdata->learned[gsn_sneak];

    if (found)
    {
        send_to_char("Ok, you try to move silently in that noisy armor.\n\r", ch);
        chance /= 3;
    }
    else
    {
        send_to_char( "You attempt to move silently.\n\r", ch );
    }

    affect_strip( ch, gsn_sneak );

    /* Untrained is never rescued by luck (review, Dec 4, 2026). */
    if ( IS_NPC(ch) || ( !skill_untrained( ch, chance ) && skill_roll_landed( ch, number_percent( ) < chance ) ) )
    {
	check_improve(ch,gsn_sneak,true,3);
	af.type      = gsn_sneak;
	af.level     = ch->level;
	af.duration  = ch->level;
	af.location  = APPLY_NONE;
	af.modifier  = 0;
	af.bitvector = AFF_SNEAK;
	af.bitvector2 = 0;
	affect_to_char( ch, &af );
    }
    else
	check_improve(ch,gsn_sneak,false,3);

    return;
}

void recheck_sneak( CHAR_DATA *ch)
{
    AFFECT_DATA af;
    /* Only stealth already held is rolled again (code review,
       2026-12-01): putting on metal while sneaking gave anybody who knew
       STEALTH a one-in-three chance of it, on top of the sneak. */
    bool had_stealth = IS_AFFECTED2( ch, AFF2_STEALTH );

    affect_strip( ch, gsn_sneak );

    /* Staff keep what they hold; a skill they lack is not theirs to keep. */
    if ( IS_NPC(ch)
    ||   ( ch->pcdata->learned[gsn_sneak] > 0
        && skill_roll_landed( ch, number_percent( ) < (ch->pcdata->learned[gsn_sneak]/3) ) ) )
    {
	af.type      = gsn_sneak;
	af.level     = ch->level;
	af.duration  = ch->level;
	af.location  = APPLY_NONE;
	af.modifier  = 0;
	af.bitvector = AFF_SNEAK;
	af.bitvector2 = 0;
	affect_to_char( ch, &af );
    }

    if ( !had_stealth )
	return;

    affect_strip( ch, gsn_stealth );

    if ( ch->battleticks <= 0
    &&   ( IS_NPC(ch)
        || ( ch->pcdata->learned[gsn_stealth] > 0
          && skill_roll_landed( ch, number_percent( ) < (ch->pcdata->learned[gsn_stealth]/3) ) ) ) )
    {
	af.type      = gsn_stealth;
	af.level     = ch->level;
	af.duration  = 12;
	af.location  = APPLY_NONE;
	af.modifier  = 0;
	af.bitvector = 0;
	af.bitvector2 = AFF2_STEALTH;
	affect_to_char( ch, &af );
    }

    return;
}



/*
 * SHADOWMELD: a fourth-remort gift, and the one thing in the game that
 * is safe to be away from the keyboard in.
 *
 * It is stealth with the timer taken off and the room nailed down:
 * sit, sleep, read, do whatever, and it holds. Moving ends it, and so
 * do striking at somebody and VIS.
 *
 * Mobiles cannot see a melded character at all -- can_see refuses them
 * before the shortcut that gives high level mobiles perfect sight --
 * so nothing will wander in and kill somebody who stepped away.
 */
void shadowmeld_break( CHAR_DATA *ch, const char *why )
{
    if ( ch == NULL || IS_NPC(ch) )
        return;
    if ( !IS_AFFECTED2(ch, AFF2_SHADOWMELD) )
        return;

    REMOVE_BIT( ch->affected_by2, AFF2_SHADOWMELD );

    if ( why != NULL && ch->desc != NULL )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "%s\n\r", why );
        send_to_char( buf, ch );
    }

    /* Guarded: this is called from char_from_room and from extraction
       paths, and act() needs somewhere to speak. */
    if ( ch->in_room != NULL )
        act( "$n melts out of the shadows.", ch, NULL, NULL, TO_ROOM );
}

/*
 * Shadowmeld is an ordinary skill and rolls like one.
 *
 * Knowing it is the whole gate: nothing teaches it, no guildmaster sells
 * it and it is in no group, so it is held only by a character who has
 * taken their fourth remort or by one an immortal has granted it to. The
 * remort count is deliberately not re-checked here, which is what lets a
 * grant work on a character who has never remorted.
 */
void do_shadowmeld( CHAR_DATA *ch, char *argument )
{
    int chance;

    UNUSED_PARAM(argument);

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    /* Stepping out is always allowed, skill roll or no skill roll. */
    if ( IS_AFFECTED2(ch, AFF2_SHADOWMELD) )
    {
        shadowmeld_break( ch, "You step out of the shadows." );
        return;
    }

    chance = get_skill( ch, gsn_shadowmeld );
    if ( chance <= 0 )
    {
        send_to_char( "You know nothing of melting into shadow.\n\r", ch );
        return;
    }

    if ( ch->fighting != NULL )
    {
        send_to_char( "Not in the middle of a fight.\n\r", ch );
        return;
    }

    /* number_percent() is 1..100, so a miss is a roll above the skill:
       ">=" made a skill of 100 fail one time in a hundred, which is also
       why the shadowmeld tests went red now and then. */
    if ( skill_roll_missed( ch, number_percent( ) > chance ) )
    {
        send_to_char( "The shadows slip away from you.\n\r", ch );
        check_improve( ch, gsn_shadowmeld, false, 3 );
        return;
    }

    SET_BIT( ch->affected_by2, AFF2_SHADOWMELD );
    check_improve( ch, gsn_shadowmeld, true, 3 );
    send_to_char( "You draw the shadows around you.  They will hold until "
                  "you move.\n\r", ch );
    act( "$n fades into the shadows.", ch, NULL, NULL, TO_ROOM );
}

void do_hide( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    /* A refusal, not a miss: can_see shows anyone fighting, hidden or
       not, so a good roll mid-fight would have claimed a hiding nobody
       could tell from standing in the open. */
    if ( ch->fighting != NULL )
    {
	send_to_char( "Not while you are fighting -- everyone is watching you.\n\r", ch );
	return;
    }

    if ( IS_AFFECTED(ch, AFF_HIDE) )
	REMOVE_BIT(ch->affected_by, AFF_HIDE);

    /* Say whether it worked. "You attempt to hide." for both outcomes
       left a thief at 1% typing HIDE thirteen times running, hidden in
       none of them (October 2026). AFFECTS shows it either way. */
    if ( IS_NPC(ch)
    ||   ( !skill_untrained( ch, ch->pcdata->learned[gsn_hide] )
        && skill_roll_landed( ch, number_percent( ) < ch->pcdata->learned[gsn_hide] ) ) )
    {
	SET_BIT(ch->affected_by, AFF_HIDE);
	send_to_char( "You slip into the shadows, hidden.\n\r", ch );
	check_improve(ch,gsn_hide,true,3);
    }
    else
    {
	send_to_char( "You look for somewhere to hide, and find nowhere that would cover you.\n\r", ch );
	check_improve(ch,gsn_hide,false,3);
    }

    return;
}



/*
 * Contributed by Alander.
 */
void do_visible( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    affect_strip ( ch, gsn_invis			);
    affect_strip ( ch, gsn_mass_invis			);
    affect_strip ( ch, gsn_sneak			);
    affect_strip ( ch, gsn_stealth                      );
    vanish_break ( ch );
    affect_strip ( ch, gsn_ghostly_presence             );
    REMOVE_BIT   ( ch->affected_by, AFF_HIDE		);
    REMOVE_BIT   ( ch->affected_by, AFF_INVISIBLE	);
    REMOVE_BIT   ( ch->affected_by, AFF_SNEAK		);
    REMOVE_BIT   ( ch->affected_by2, AFF2_STEALTH	);
    REMOVE_BIT   ( ch->affected_by2, AFF2_GHOST         );
    shadowmeld_break( ch, "You step out of the shadows." );
    send_to_char( "Ok.\n\r", ch );
    return;
}


/* The recall this replaced in 1998 sat here, commented out, until
   2026. It had drifted a long way from the live one and was the
   first thing any search for do_recall found. - see git history */

/*
 * Whether a room may be somebody's recall point.
 *
 * This is the same test recall applies on the way out, so a point a
 * character chooses is one recall works in both directions from. A death
 * trap is refused on its own account: arriving there kills you, and a
 * home you die in is a trap rather than a favourite place.
 */
bool room_allows_recall_point( ROOM_INDEX_DATA *room )
{
    if ( room == NULL )
	return false;

    /*
     * Flags only. This used to refuse a private room as well, which was
     * both stricter than recall itself -- the way out tests NO_RECALL
     * and JAIL and nothing else -- and unstable: room_is_private() is an
     * occupancy count, so whether the gods would hear you depended on
     * who happened to be standing there. A player at the quest giver was
     * told "The Gods will not answer a prayer raised in this place"
     * because the questmaster and the player together made two. Worse,
     * the stored vnum is rechecked on every use, so a point set in a
     * quiet moment would have silently fallen back to the Temple the
     * next time somebody else was in the room.
     */
    return !IS_SET(room->room_flags, ROOM_NO_RECALL)
	&& !IS_SET(room->room_flags, ROOM_JAIL)
	&& !IS_SET(room->room_flags, ROOM_DT)
	&& !IS_SET(room->room_flags, ROOM_IMP_ONLY)
	&& !IS_SET(room->room_flags, ROOM_GODS_ONLY);
}

/*
 * Where this character's recall goes.
 *
 * The stored vnum is checked on every use rather than once at load,
 * because the world moves under a saved character: an area edit can take
 * the room away or make it no-recall, and the honest answer then is the
 * Temple, not nowhere.
 */
ROOM_INDEX_DATA *recall_room( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *home = NULL;

    if ( ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
    &&   ch->pcdata->recall_vnum != 0 )
    {
	home = get_room_index( ch->pcdata->recall_vnum );
	/* can_see_room too: a point set in a heroes-only room survived a
	   remort, and recall then walked a level 3 straight past the gate
	   that room keeps. */
	if ( !room_allows_recall_point( home ) || !can_see_room( ch, home ) )
	    home = NULL;
    }

    if ( home == NULL )
	home = get_room_index( ROOM_VNUM_TEMPLE );

    return home;
}

/*
 * A room name with any full stop of its own taken off the end.
 *
 * Some are written "Before the Altar." and some "Oak Tree Square", so a
 * sentence that ends in one reads "at Before the Altar.." for half the
 * world unless the name is trimmed first.
 */
static char *recall_place( ROOM_INDEX_DATA *room, char *buf, size_t size )
{
    size_t len;

    toc_strlcpy( buf, room != NULL && room->name != NULL
	? room->name : "somewhere", size );

    len = strlen( buf );
    while ( len > 0 && ( buf[len - 1] == '.' || isspace((unsigned char)buf[len - 1]) ) )
	buf[--len] = '\0';

    if ( buf[0] == '\0' )
	toc_strlcpy( buf, "somewhere", size );

    return buf;
}

/* Whole minutes left on the wait, or zero if there is none. */
static long recall_move_wait( CHAR_DATA *ch )
{
    long since;

    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->pcdata->recall_set_at == 0 )
	return 0;

    since = (long)current_time - ch->pcdata->recall_set_at;
    if ( since < 0 || since >= RECALL_MOVE_COOLDOWN )
	return 0;

    return ( RECALL_MOVE_COOLDOWN - since + 59 ) / 60;
}

static void recall_report( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char place[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *home;
    long wait;

    if ( ( home = recall_room( ch ) ) == NULL )
    {
	send_to_char( "You are completely lost.\n\r", ch );
	return;
    }

    if ( ch->pcdata->recall_vnum == 0 )
	snprintf( buf, sizeof(buf),
	    "Your recall is where it started, at %s.\n\r",
	    recall_place( home, place, sizeof(place) ) );
    else
	snprintf( buf, sizeof(buf),
	    "Your recall is set to %s.\n\r",
	    recall_place( home, place, sizeof(place) ) );
    send_to_char( buf, ch );

    wait = recall_move_wait( ch );
    if ( wait > 0 )
    {
	snprintf( buf, sizeof(buf),
	    "You may move it again in %ld minute%s.\n\r",
	    wait, wait == 1 ? "" : "s" );
	send_to_char( buf, ch );
	send_to_char(
	    "RECALL DEFAULT puts it back to the Temple at any time.\n\r", ch );
    }
    else
	send_to_char( "You may move it whenever you like.\n\r", ch );
}

static void recall_set_here( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char place[MAX_INPUT_LENGTH];
    long wait;

    if ( ch->in_room == NULL )
    {
	send_to_char( "You are nowhere at all.\n\r", ch );
	return;
    }

    if ( ch->fighting != NULL )
    {
	send_to_char( "Not in the middle of a fight.\n\r", ch );
	return;
    }

    /* Battleticks outlast the fight itself, which is the point here:
       moving your recall is a quiet decision about where home is, not a
       way to reposition while a hunt is still on. */
    if ( ch->battleticks > 0 )
    {
	send_to_char(
	    "Not while the blood is up. Let the fighting settle first.\n\r",
	    ch );
	return;
    }

    if ( !room_allows_recall_point( ch->in_room ) )
    {
	send_to_char(
	    "The Gods will not answer a prayer raised in this place.\n\r", ch );
	return;
    }

    if ( ch->pcdata->recall_vnum == ch->in_room->vnum )
    {
	send_to_char( "Your recall is already set here.\n\r", ch );
	return;
    }

    wait = recall_move_wait( ch );
    if ( wait > 0 )
    {
	snprintf( buf, sizeof(buf),
	    "You moved your recall too recently. Try again in %ld minute%s.\n\r",
	    wait, wait == 1 ? "" : "s" );
	send_to_char( buf, ch );
	send_to_char(
	    "RECALL DEFAULT puts it back to the Temple at any time.\n\r", ch );
	return;
    }

    ch->pcdata->recall_vnum = ch->in_room->vnum;
    ch->pcdata->recall_set_at = (long)current_time;

    snprintf( buf, sizeof(buf),
	"You fix this place in your mind. Recall will bring you to %s.\n\r",
	recall_place( ch->in_room, place, sizeof(place) ) );
    send_to_char( buf, ch );
    act( "$n kneels a moment, committing this place to memory.",
	ch, NULL, NULL, TO_ROOM );
    save_char_obj( ch );
}

static void recall_set_default( CHAR_DATA *ch )
{
    /* Deliberately free of the wait. It is the way back from a choice
       that turned out badly, and a character who cannot reach their own
       recall point has no other way to reset it. */
    if ( ch->pcdata->recall_vnum == 0 )
    {
	send_to_char( "Your recall already points at the Temple.\n\r", ch );
	return;
    }

    ch->pcdata->recall_vnum = 0;
    send_to_char( "Your recall settles back to the Temple.\n\r", ch );
    save_char_obj( ch );
}

/* New recall function recoded by Rico 8/2/98 */
/*
 * The journey itself, once something has decided where it goes.
 *
 * `own_prayer` is the RECALL skill asking. Everything else that sends a
 * character home -- WORD OF RECALL, a scroll or potion of it, the Recall
 * Ring, the rescue of a link-dead player -- passes false, and differs in
 * two ways on purpose:
 *
 *   it goes to the Temple, not to the point the character chose, so a
 *   caster or anyone carrying a scroll has a second way home that does
 *   not move; and
 *
 *   a curse does not stop it. A curse silences your own prayer. It has
 *   no hold over somebody else's magic, which is most of the reason to
 *   keep a scroll in your pack.
 *
 * A room that forbids recall still forbids all of it. That flag is how
 * an area keeps you inside -- Hyrule's nine dungeons rest on it -- and it
 * is a property of the place rather than of the traveller.
 */
static void recall_travel( CHAR_DATA *ch, ROOM_INDEX_DATA *home,
                           bool own_prayer )
{
    char buf[MAX_STRING_LENGTH];
    ROOM_INDEX_DATA *location;
    int lose, skill, chance;
    bool sure, fated;

    if (IS_NPC(ch))
    {
        send_to_char("Only players can recall.\n\r",ch);
        return;
    }

    if ( IS_SET(ch->act, PLR_STASIS) )
    {
        send_to_char( "You are held in place and cannot recall!\n\r", ch );
        return;
    }

    /* Prayer, ring or rescue: no recall serves a sentence (jail.c). */
    if ( jail_refuses( ch ) || hp_trial_refuses( ch ) )
        return;

    if ( ch->battleticks > 0 ) {
        send_to_char( "Not while you're in battletick mode.\n\r", ch );
        return;
    }

/* Crash bug fix - Rico 7/19/98 */
    if ( home == NULL )
    {
        send_to_char( "You are completely lost.\n\r", ch );
        return;
    }
    location = home;

    /* Checked before the prayer, so standing on your own recall point
       does not announce a prayer that then does nothing. It names the
       place: a bare "You are already there." read as one more failed
       recall to a player whose client sends RECALL several times over
       (owner, 2026-10-20). */
    if ( ch->in_room == location )
    {
        char where[MAX_STRING_LENGTH];
        size_t len;

        toc_strlcpy( where, location->name != NULL ? location->name : "here",
                     sizeof(where) );
        len = strlen( where );
        while ( len > 0 && ( where[len - 1] == '.' || where[len - 1] == ' ' ) )
            where[--len] = '\0';
        /* A recall ring or a rescue goes to the Temple, not to the
           point the prayer would choose. */
        snprintf( buf, sizeof(buf), own_prayer
                  ? "You are already standing at your recall point, %s.\n\r"
                  : "You are already at %s.\n\r",
                  where );
        send_to_char( buf, ch );
        if ( own_prayer )
            achievement_record_event( ch, ACHIEVEMENT_EVENT_ALREADY_HOME, true );
        return;
    }

    /* Dismounted only for a journey that is going to happen. */
    if(!IS_NPC(ch) && ch->pcdata->mounted)
      do_dismount(ch,"");

    act( "$n prays for a way out!", ch, 0, 0, TO_ROOM );

    /* Crash bug fix - Rico 8/2/98 */
    if (!IS_NPC(ch))
    {
       if ( IS_SET(ch->in_room->room_flags, ROOM_NO_RECALL) )
       {
          if ( dungeon_room_where( ch->in_room ) != NULL )
             send_to_char( "The Gods have forsaken you.  (You cannot recall from inside a dungeon -- use the entrance portal or DUNGEON LEAVE.)\n\r", ch );
          else
             send_to_char( "The Gods have forsaken you.  (This place blocks recall -- you will have to walk out.)\n\r", ch );
          return;
       }
       if ( own_prayer && IS_AFFECTED(ch, AFF_CURSE) )
       {
          send_to_char( "The Gods have forsaken you.  (A curse blocks your recall -- visit a healer with HEAL UNCURSE.)\n\r", ch );
          return;
       }
    }

    if( IS_SET(ch->in_room->room_flags, ROOM_JAIL) )
    {
      send_to_char("There is no escape from this jail.\n\r",ch);
      return;
    }

    if (IS_NPC(ch))
      skill = 40 + ch->level;
    else
      skill = ch->pcdata->learned[gsn_recall];

    /* From REMORTS_FOR_SURE_RECALL (the third remort): recall always succeeds
       (no chance check, no random room). Staff never miss either
       (skill_roll_sure, owner 2026-11-10). */
    sure = skill_roll_sure( ch )
        || ( !IS_NPC(ch) && ch->pcdata->num_remorts >= REMORTS_FOR_SURE_RECALL );
    if ( sure )
        skill = 101;

    chance = number_percent();

    /* The creator's FATE MISRECALL: this prayer is heard and misfires,
       sure recall or not (fate.c spends it at the misfire below). */
    fated = own_prayer && !IS_NPC(ch) && ch->pcdata->fate_misrecall;
    if ( fated )
    {
        sure = false;
        skill = 101;
        chance = 1;
    }

    if (ch->fighting != NULL)
    {
       if (chance < skill)
       {
          /* A close call: out of a fight on a twentieth of their hit
             points or less, by their own prayer (achievements.c). */
          if ( own_prayer && !IS_NPC(ch) && ch->hit > 0 && ch->max_hit > 0
          &&   pool_at_most( ch->hit, ch->max_hit, 1, 20 ) )
          {
             achievement_record_event( ch, ACHIEVEMENT_EVENT_RECALL_LOW_HP, true );
             diary_close_call( ch, "recalled out of a fight near death" );
          }
          if ( recall_misfires( ch, chance, fated, sure ) )
          {
             location = own_prayer ? fate_take_misrecall(ch) : get_random_room(ch);
             send_to_char("Something is very wrong!\n\r",ch);
             act("$n failed to recall, but $e went somewhere.", ch, NULL, NULL, TO_ROOM);
             lose = (ch->desc != NULL) ? 25 : 50;
             snprintf(buf, sizeof(buf), "You exit combat to another place!  You lose %d exps.\n\r", lose);
             send_to_char(buf,ch);
          }
          else
          location = home;

             if (ch->pet != NULL && !ch->pet->ridden)
             {
                 if (ch->pet->fighting != NULL)
                   stop_fighting(ch->pet, true);

                 char_from_room(ch->pet);
                 char_to_room(ch->pet,location);
             }

             stop_fighting(ch,true);
             act("$n disappears.", ch, NULL, NULL, TO_ROOM);
             char_from_room(ch);
             char_to_room(ch,location);
             ch->move /= 2;
             lose = (ch->desc != NULL) ? 25 : 50;
             playlog_exp_as( "recall" );
             gain_exp(ch, 0 - lose);
             do_look(ch,"auto");

             if (location != home)
             act("$n pops in out of nowhere, cursing like a sailor.", ch, NULL, NULL, TO_ROOM);
             else
             {
             snprintf(buf, sizeof(buf), "You recall from combat!  You lose %d exps.\n\r", lose);
             send_to_char(buf,ch);
             check_improve(ch,gsn_recall,true,5);
             act("$n appears in the room.", ch, NULL, NULL, TO_ROOM);
             }

        return;
        }
      check_improve(ch,gsn_recall,false,5);
      WAIT_STATE(ch,4);
      recall_miss_message(ch);
      return;
   }

   if (chance < skill)
   {
      if ( recall_misfires( ch, chance, fated, sure ) )
      {
         location = own_prayer ? fate_take_misrecall(ch) : get_random_room(ch);
         send_to_char("Something is very wrong!\n\r",ch);
         act("$n failed to recall, but $e went somewhere.", ch, NULL, NULL, TO_ROOM);
      }
      else
      location = home;

             if (ch->pet != NULL && !ch->pet->ridden)
             {
                 if (ch->pet->fighting != NULL)
                   stop_fighting(ch->pet, true);

                 char_from_room(ch->pet);
                 char_to_room(ch->pet,location);
             }
             act("$n disappears.", ch, NULL, NULL, TO_ROOM);
             char_from_room(ch);
             char_to_room(ch,location);
            if (ch->level <= 57)
            {
             ch->move /= 2;
            }
             do_look(ch, "auto");

             if (location != home)
             act("$n pops in out of nowhere, cursing like a sailor.", ch, NULL, NULL, TO_ROOM);
             else
             {
             check_improve(ch,gsn_recall,true,5);
             act("$n appears in the room.", ch, NULL, NULL, TO_ROOM);
             }

       return;
   }

      check_improve(ch,gsn_recall,false,5);
      WAIT_STATE(ch,4);
      recall_miss_message(ch);
      return;
}

/* The odds in a hundred that a heard recall prayer misfires: five, less
   a clover's luck (holiday.c). The creator's FATE MISRECALL is apart. */
int recall_misfire_odds( CHAR_DATA *ch )
{
    return UMAX( 0, RECALL_MISFIRE_BASE - CLOVER_RECALL_STEP * clover_luck( ch ) );
}

/* Whether a prayer that worked misfires: always when fated, never when
   sure, else at recall_misfire_odds. A misfire that only luck turned
   aside is told (luck.c). A fated misrecall misfires whatever luck the
   player holds. */
static bool recall_misfires( CHAR_DATA *ch, int chance, bool fated, bool sure )
{
    if ( sure )
        return false;
    if ( fated || chance < recall_misfire_odds( ch ) )
        return true;
    if ( chance < RECALL_MISFIRE_BASE )
        luck_tell( ch, "your prayer nearly went astray, but it carries you true." );
    return false;
}

/* Being sent home by something other than your own prayer. */
void recall_char_to_temple( CHAR_DATA *ch )
{
    recall_travel( ch, get_room_index( ROOM_VNUM_TEMPLE ), false );
}

void do_recall( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    if (IS_NPC(ch))
    {
        send_to_char("Only players can recall.\n\r",ch);
        return;
    }

    /* Anything that is not one of the three words still recalls. This is
       the command people reach for when something is going badly, and a
       typo should not be what stops it working. */
    one_argument( argument, arg );
    if ( arg[0] != '\0' && ch->pcdata != NULL )
    {
        if ( !str_prefix(arg, "set") )
        {
            recall_set_here( ch );
            return;
        }
        if ( !str_prefix(arg, "default") )
        {
            recall_set_default( ch );
            return;
        }
        if ( !str_prefix(arg, "where") )
        {
            recall_report( ch );
            return;
        }
    }

    recall_travel( ch, recall_room( ch ), true );
}

/* One session's worth of TRAIN. True when something was trained. */
static bool train_once( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *mob;
    int16_t stat = - 1;
    char *pOutput = NULL;
    int cost;

    if ( IS_NPC(ch) )
	return false;

    /*
     * Check for trainer.
     */
    for ( mob = ch->in_room->people; mob; mob = mob->next_in_room )
    {
	if ( IS_NPC(mob) && IS_SET(mob->act, ACT_TRAIN) )
	    break;
    }

    if ( mob == NULL )
    {
	send_to_char( "You can't do that here.\n\r", ch );
	return false;
    }

    /* Trainers refuse a traitor, as guildmasters do at PRACTICE and GAIN
       (help review, 2026-12-01: only PRACTICE refused one). */
    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_TRAITOR) )
    {
	act( "$n tells you 'I don't train TRAITORS!!!'", mob, NULL, ch, TO_VICT );
	return false;
    }

    if ( argument[0] == '\0' )
    {
        snprintf( buf, sizeof(buf), "You have %d training sessions.\n\r", ch->train );
        send_to_char( buf, ch );
        argument = "foo";
    }

    cost = 1;

    if ( !str_cmp( argument, "str" ) )
    {
	if ( class_table[ch->class].attr_prime == STAT_STR )
	    cost    = 1;
	stat        = STAT_STR;
	pOutput     = "strength";
    }

    else if ( !str_cmp( argument, "int" ) )
    {
	if ( class_table[ch->class].attr_prime == STAT_INT )
	    cost    = 1;
	stat	    = STAT_INT;
	pOutput     = "intelligence";
    }

    else if ( !str_cmp( argument, "wis" ) )
    {
	if ( class_table[ch->class].attr_prime == STAT_WIS )
	    cost    = 1;
	stat	    = STAT_WIS;
	pOutput     = "wisdom";
    }

    else if ( !str_cmp( argument, "dex" ) )
    {
	if ( class_table[ch->class].attr_prime == STAT_DEX )
	    cost    = 1;
	stat  	    = STAT_DEX;
	pOutput     = "dexterity";
    }

    else if ( !str_cmp( argument, "con" ) )
    {
	if ( class_table[ch->class].attr_prime == STAT_CON )
	    cost    = 1;
	stat	    = STAT_CON;
	pOutput     = "constitution";
    }

    else if ( !str_cmp( argument, "lck" ) || !str_cmp( argument, "luck" ) )
    {
	/* A session a point, like every stat. */
	stat	    = STAT_LCK;
	pOutput     = "luck";
    }

    else if ( !str_cmp(argument, "hp" ) )
	cost = 1;

    else if ( !str_cmp(argument, "mana" ) )
	cost = 1;

    else
    {
        toc_strlcpy( buf, "You can train:", sizeof(buf) );
        if ( ch->perm_stat[STAT_STR] < get_max_train(ch,STAT_STR))
            toc_strlcat( buf, " str", sizeof(buf) );
        if ( ch->perm_stat[STAT_INT] < get_max_train(ch,STAT_INT))
            toc_strlcat( buf, " int", sizeof(buf) );
        if ( ch->perm_stat[STAT_WIS] < get_max_train(ch,STAT_WIS))
            toc_strlcat( buf, " wis", sizeof(buf) );
        if ( ch->perm_stat[STAT_DEX] < get_max_train(ch,STAT_DEX))
            toc_strlcat( buf, " dex", sizeof(buf) );
        if ( ch->perm_stat[STAT_CON] < get_max_train(ch,STAT_CON))
            toc_strlcat( buf, " con", sizeof(buf) );
        if ( ch->perm_stat[STAT_LCK] < get_max_train(ch,STAT_LCK))
            toc_strlcat( buf, " lck", sizeof(buf) );
        toc_strlcat( buf, " hp mana", sizeof(buf));

        if ( buf[strlen(buf)-1] != ':' )
        {
            toc_strlcat( buf, ".\n\r", sizeof(buf) );
            send_to_char( buf, ch );
        }
	else
	{
	    /*
	     * This message dedicated to Jordan ... you big stud!
	     */
	    act( "You have nothing left to train, you $T!",
		ch, NULL,
		ch->sex == SEX_MALE   ? "big stud" :
		ch->sex == SEX_FEMALE ? "hot babe" :
					"wild thing",
		TO_CHAR );
	}

	return false;
    }

    if (!str_cmp("hp",argument))
    {
    	if ( cost > ch->train )
    	{
       	    send_to_char( "You don't have enough training sessions.\n\r", ch );
	    return false;
        }

	ch->train = (int16_t)(ch->train - cost);
        ch->pcdata->perm_hit = (int) UMIN( (long long) POOL_MAX, (long long) ch->pcdata->perm_hit + 10 );
        pool_max_adjust( ch, APPLY_HIT, 10 );
        ch->hit +=10;
        act( "Your durability increases!",ch,NULL,NULL,TO_CHAR);
        act( "$n's durability increases!",ch,NULL,NULL,TO_ROOM);
        return true;
    }

    if (!str_cmp("mana",argument))
    {
        if ( cost > ch->train )
        {
            send_to_char( "You don't have enough training sessions.\n\r", ch );
            return false;
        }

	ch->train = (int16_t)(ch->train - cost);
        ch->pcdata->perm_mana = (int) UMIN( (long long) POOL_MAX, (long long) ch->pcdata->perm_mana + 10 );
        pool_max_adjust( ch, APPLY_MANA, 10 );
	ch->mana += 10;
        act( "Your power increases!",ch,NULL,NULL,TO_CHAR);
        act( "$n's power increases!",ch,NULL,NULL,TO_ROOM);
        return true;
    }

    if ( ch->perm_stat[stat]  >= get_max_train(ch,stat) )
    {
	act( "Your $T is already at maximum.", ch, NULL, pOutput, TO_CHAR );
	return false;
    }

    if ( cost > ch->train )
    {
	send_to_char( "You don't have enough training sessions.\n\r", ch );
	return false;
    }

    ch->train		= (int16_t)(ch->train - cost);

    ch->perm_stat[stat] = sh_int_clamp( ch->perm_stat[stat] + 1 );
    act( "Your $T increases!", ch, NULL, pOutput, TO_CHAR );
    act( "$n's $T increases!", ch, NULL, pOutput, TO_ROOM );
    return true;
}

/*
 * TRAIN <stat> [n] trains up to n sessions, one at a time through
 * train_once, so each takes every check a single TRAIN does and the first
 * refusal (no sessions left, the stat at its maximum) stops the run.
 * Players trained hit points by typing TRAIN HP twelve times running.
 */
#define TRAIN_MAX_COUNT 100

void do_train( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char num[MAX_INPUT_LENGTH];
    int count = 1;
    int done = 0;

    argument = one_argument( argument, arg );
    one_argument( argument, num );

    if ( num[0] != '\0' )
    {
	/* Bound before converting: is_number takes any run of digits. */
	if ( !is_number( num ) || strlen( num ) > 3 || !parse_int( num, 1, 999, &count ) )
	{
	    send_to_char( "Train how many?\n\r", ch );
	    return;
	}
	count = UMIN( count, TRAIN_MAX_COUNT );
    }
    /* The third time running, say the count exists (players' logs,
       2026-11-13: TRAIN CON twelve times in a row). */
    else if ( ch->desc != NULL && ch->desc->repeat == 2 && arg[0] != '\0' )
	send_to_char( "(Tip: TRAIN <stat> <number> trains several at once.)\n\r", ch );

    while ( done < count && train_once( ch, arg ) )
	done++;

    if ( done > 0 && done < count )
    {
	char buf[MAX_INPUT_LENGTH];

	snprintf( buf, sizeof(buf), "You trained %d of the %d you asked for.\n\r",
		  done, count );
	send_to_char( buf, ch );
    }
}

/* added by Eclipse */
void

do_shove( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char arg1[MAX_INPUT_LENGTH];
    ROOM_INDEX_DATA *in_room;
    ROOM_INDEX_DATA *to_room;
    CHAR_DATA *victim;
    EXIT_DATA *pexit;
    int chance = 0;
    int door;

   argument = one_argument (argument, arg);
   argument = one_argument( argument, arg1 );

   if( !IS_NPC(ch) )
	{
	  if(ch->pcdata->learned[gsn_shove] < 2)
	   {
		send_to_char( "You must learn this skill to use it.\n\r",ch);
		return;
	   }
	}

    if ( arg[0] == '\0' )
    {
	send_to_char( "Shove who?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( victim == ch )
    {
	send_to_char( "You can't shove yourself!\n\r", ch );
	return;
    }

    if( IS_IMMORTAL(victim)
     || victim->ridden
     || (!IS_NPC(victim) && victim->pcdata->mounted)
     || ( IS_NPC(victim) && IS_SET( victim->act, ACT_NOSHOVE) ) )
	 {
	   send_to_char("You can't budge em.\n\r",ch);
	   return;
	 }

    /* Mobile flags, asked of mobiles: on a player ACT_AGGRESSIVE is
       PLR_AUTOSAC and ACT_NOSHOVE PLR_INVULN_ABSORB, so everybody with
       AUTOSAC on was an aggressive monster nobody could shove. Regular
       dungeon trash may be shoved to split rooms; bosses, guardians and
       named uniques remain unshoveable. */
    if( IS_NPC(victim) && IS_SET(victim->act, ACT_AGGRESSIVE)
    &&  !dungeon_trash_mob( victim ) )
    {
      send_to_char("Aggresive monsters can't be shoved around.\n\r",ch);
      return;
    }

    /* Hyrule's bosses, guardians and named characters stand their ground;
       regular Hyrule monsters may be shoved to split packs. */
    if ( hyrule_named_or_boss( victim ) )
    {
      act( "$N stands its ground and cannot be pushed aside.",
           ch, NULL, victim, TO_CHAR );
      return;
    }

    if(victim->position <= POS_RESTING)
	  chance -= 25;

    if( arg1[0] == '\0' )
    {
	send_to_char("Specify a Direction.\n\r",ch);
	return;
    }

    /* Any start of a direction's name, as the movement commands take:
       "shove goriya so" was refused (Trentlin, 2026-10-25). The plain
       directions come first in dir_name, so "no" is north
       (door_direction_word). */
    door = door_direction_word( arg1 );
    if ( door < 0 || door > DIR_SOUTHWEST )
    {
	 send_to_char("That isn't a valid Direction!\n\r",ch);
	 return;
    }

    in_room = ch->in_room;
    if ( ( pexit   = in_room->exit[door] ) == NULL
    ||   ( to_room = pexit->u1.to_room   ) == NULL
    ||	 !can_see_room(ch,pexit->u1.to_room)
    ||   ( IS_SET(pexit->exit_info, EX_SECRET)
		 && !IS_AFFECTED(ch, AFF_PASS_DOOR) ) )
    {
	 send_to_char("There is no egress in that direction.\n\r",ch);
	 return;
    }
/* reiteration of similar code, but was easiest way to do it. */

    if ( in_room->sector_type == SECT_AIR
    ||   to_room->sector_type == SECT_AIR )
    {
	   if ( !IS_AFFECTED(victim, AFF_FLYING) )
	   {
		act( "You can't shove $N into the air! $e doesn't know how to fly.",
			 ch, NULL, victim, TO_CHAR );
		return;
	   }
    }

    if (( in_room->sector_type == SECT_WATER_NOSWIM
    ||    to_room->sector_type == SECT_WATER_NOSWIM )
    &&    !IS_AFFECTED(victim,AFF_FLYING))
    {
	   OBJ_DATA *obj;
	   bool found;

	   /*
	    * Look for a boat.
	    */
	   found = false;


	   for ( obj = victim->carrying; obj!=NULL && !found; obj = obj->next_content )
	   {
		  if ( obj->item_type == ITEM_BOAT )
		  {
		   found = true;
		   break;
	    }
	   }
	   if ( !found )
	   {
		 act( "You can't shove $N into the water! $e can't swim.",
			 ch, NULL, victim, TO_CHAR );
		return;
	   }
    }

    if ( IS_SET(pexit->exit_info, EX_CLOSED)
    &&   !IS_AFFECTED(victim, AFF_PASS_DOOR) )
    {
	    act( "You can't shove anything through a closed $d.", ch,
		NULL, pexit->keyword, TO_CHAR );
	    return;
    }

    if ( IS_AFFECTED(victim, AFF_CHARM)
    &&   victim->master != NULL
    &&   in_room == victim->master->in_room )
    {
	send_to_char( "You can't shove servants around.\n\r", ch );
	return;
    }

/* this part could be taken out, giving palyers another means of getting
   a group into a private room.
*/
    if ( room_is_private( to_room )
    ||   ( IS_NPC(victim) && IS_SET(to_room->room_flags, ROOM_NO_MOB | ROOM_SAFE) ) )
    {
	send_to_char( "You can't shove anything into that room.\n\r", ch );
	return;
    }

    if ( !IS_NPC(victim) )
    {
	int iClass, iGuild;

	for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
	{
	    for ( iGuild = 0; iGuild < MAX_GUILD; iGuild ++)
	    {
		 if ( iClass != victim->class
		 &&   to_room->vnum == class_table[iClass].guild[iGuild] )
		  {
		   act( "You can't shove $N into that room.", ch, NULL, victim,
			  TO_CHAR );
		    return;
		  }
	    }
	}
    }

    if ( victim->move < 15 )
    {
	 act( "$N is too tired to be shoved around.", ch, NULL, victim,
	    TO_CHAR );
	 return;
    }

    if ( is_safe( ch, victim ) )
	 return;

    if ( victim->fighting != NULL)
    {
	   send_to_char("You can't shove someone who is fighting.\n\r",ch);
	   return;
    }

    /* add up the bonus and penalties */
    chance += get_curr_stat(ch,STAT_STR);
    chance -= get_curr_stat(victim,STAT_STR);
    if(victim->size > ch->size)
	 chance -= 10;
    else if(ch->size > victim->size)
	 chance += 10;
    chance += (ch->level - victim->level);
    if(!IS_NPC(ch) )
	 chance += ch->pcdata->learned[gsn_shove]/2;

    if(IS_IMMORTAL(ch))
	 chance = 100;

    /* The skill's own beats, on every real attempt: with no lag at all a
       miss was retried as fast as it could be typed, so any shove came
       good in a second or two. Refusals above cost nothing. */
    WAIT_STATE( ch, skill_table[gsn_shove].beats );

	if( skill_roll_landed( ch, number_percent () < chance ) )
	{
	   act( "You shove $N out of the room!", ch, NULL, victim, TO_CHAR );
	   /*
		 this is either to_notvict or to_room. victim should not get
		 message, nor should ch.
	   */
	   act( "$N has been shoved out of the room!", ch, NULL, victim,
		    TO_NOTVICT );

	   shove = true;
           act( "$n has shoved you out of the room!", ch, NULL, victim, TO_VICT );
           move_char(victim, door, false);
           shove = false;

	}
	else
	{
	  act( "$N resists your efforts to move $M.", ch,
		 NULL, victim, TO_CHAR );
	  act( "$n tried to shove you!", ch, NULL, victim, TO_VICT );
	  check_improve(ch,gsn_shove,false,3);

	  if(number_percent () < 10 + (victim->level - ch->level) )
		{
		  if(IS_NPC(victim) )
		  {
		  act( "$N decides $E's tired of being shoved around!", ch, NULL,
			  victim, TO_CHAR );
		  act( "$N gets tired of $n shoving $M around.", ch, NULL,
			  victim, TO_ROOM );
		  multi_hit( victim, ch, TYPE_UNDEFINED );
		  }
		}
	  }

    return;
}

void do_enter( CHAR_DATA *ch, char *argument )
{
  char arg[MAX_INPUT_LENGTH];
  char buf[MAX_STRING_LENGTH];
  ROOM_INDEX_DATA *to_room;
  OBJ_INDEX_DATA *required;
  OBJ_DATA *obj;
  bool found = false;

   argument = one_argument (argument, arg);

   if(IS_NPC(ch) )
	return;

   if( arg[0] == '\0' )
   {
     send_to_char("Enter what?\n\r",ch);
     return;
   }

   /* No portal serves a sentence (jail.c). */
   if ( jail_refuses( ch ) || hp_trial_refuses( ch ) )
     return;

   /* Nor a fight, a body that cannot stand, or a bladestorm: a portal
      was the way out of each that walking and recall refuse (review,
      Dec 4, 2026). */
   if ( ch->fighting != NULL )
   {
     send_to_char("You are too busy fighting to step through anything.\n\r",ch);
     return;
   }
   if ( ch->position < POS_STANDING || is_held( ch ) || bladestorm_holds( ch ) )
   {
     send_to_char("You cannot get there from here just now.\n\r",ch);
     return;
   }

   if ( ( obj = get_obj_here( ch, arg ) ) == NULL )
   {
     send_to_char("You do not see that here.\n\r",ch);
     return;
   }


   if( !can_see_obj( ch, obj ) )
   {
     send_to_char("You do not see that here.\n\r",ch);
     return;
   }

   if( obj->item_type == ITEM_PORTAL )
       found = true;

   if ( !found )
   {
     act( "You can not enter the $T.", ch, NULL, arg, TO_CHAR );
     return;
   }

   if ( obj->value[0] == 4 )       /* crystal ball */
   {
     act("You can not enter the $p.",ch,obj,NULL,TO_CHAR);
     return;
   }

   to_room = get_room_index( obj->value[1] );
   if ( to_room == NULL )
   {
     send_to_char( "The portal leads nowhere.\n\r", ch );
     return;
   }

   /*
    * The rule walking and riding already obey: a full private or
    * one-person room refuses you whichever way you come at it. A portal
    * was the one way in that never asked, so it walked past every
    * private room in the world. Asked before the fare below, so a
    * refusal costs nothing.
    */
   if ( !can_enter_private_room( ch, to_room ) )
   {
     send_to_char( "That room is private right now.\n\r", ch );
     return;
   }

   /* A portal is a way into a dungeon too -- the raft to the Snake's
      island is one -- so Hyrule's order asks it the same question. */
   if ( hyrule_gate_refuses( ch, ch->in_room, to_room ) )
     return;

   /* And what walking in asks: another class's guild rooms, a guard who
      would turn you away, staff rooms, Mud School past its level. A
      summon portal carried anyone into its caster's guild hall. */
   if ( !IS_NPC(ch) && !is_staff( ch )
   &&   ( !can_see_room( ch, to_room ) || travel_spell_refuses( ch, to_room )
       || newbie_room_refuses( ch, to_room ) ) )
   {
     send_to_char( "Something on the far side turns you back.\n\r", ch );
     return;
   }

   switch( obj->value[0])
   {
   case 1:               /* for windows in hall of hero's */
     if(!IS_IMMORTAL(ch) )
     {
       if(!has_enough_gold(ch, 500))
       {
         act("You don't have enough gold to activate the $p.",ch,
            obj, NULL, TO_CHAR);
         return;
       }
       else
         add_money(ch,-500);
     }
     break;
   case 2:                 /* for summon spell portals */
     obj->value[2] -= 1;
   break;
   case 3:                /* for portal spell */
     obj->value[2] -= 1;
   break;
   case 4:                 /* handled above */
   break;
   case 5:
   break;
   case 6:
     if ( obj->value[4] > 0 && !has_key( ch, obj->value[4] ) )
     {
       required = get_obj_index( obj->value[4] );
       if ( required == NULL )
         send_to_char( "You lack the item required to enter it.\n\r", ch );
       else
       {
         snprintf( buf, sizeof(buf), "You need %s to enter %s.\n\r",
                   required->short_descr, obj->short_descr );
         send_to_char( buf, ch );
       }
       return;
     }
   break;
   }

   act("You enter $p",ch,obj,NULL,TO_CHAR);
   send_to_char("\nYour stomach flip flops. Everything goes black for a moment.\n\r\n\r",ch);

   if(obj->value[0] == 5)
     act("$n walks into $p and is gone.",ch,obj,NULL,TO_ROOM);
   else
     act("$n melds into $p and is gone.",ch,obj,NULL,TO_ROOM);

   if(obj->value[2] < 0)
   {
    act("$p implodes into nonexistence.",ch,obj,NULL,TO_ROOM);
    extract_obj( obj );
   }

   {
     /* Hyrule's owl meets whoever comes out of a dungeon they have won. */
     ROOM_INDEX_DATA *left = ch->in_room;

     /* The mount stays on this side: the rider comes down, or it stayed
        "ridden" and stuck where it stood (review, Dec 4, 2026). */
     release_mount( ch );
     char_from_room( ch );
     char_to_room( ch, to_room );
     act("$n materializes out of nowhere.",ch,NULL,NULL,TO_ROOM);
     do_look(ch,"auto");
     hyrule_owl_after_portal( ch, left );
   }

   return;
}

/* What a trap of this kind does, in a word, for staff notices: the cases
   of trapped() below, in its order. */
const char *trap_kind_name( int kind )
{
    static const char *const names[] =
    {
        "unknown", "fire", "gas", "drunk", "sleep", "teleport",
        "dart", "summon", "stun", "plague", "flash"
    };

    if ( kind < 1 || kind > 10 )
        return names[0];
    return names[kind];
}

void trapped( CHAR_DATA *ch, OBJ_DATA *obj, int find_trap )
{
  int door,darts, count, dam_size, dam;
  int type_gas = 0;
  CHAR_DATA *gch = NULL;
  EXIT_DATA *pexit = NULL;
  AFFECT_DATA af;
  CHAR_DATA *guardian = NULL;
  char buf[MAX_STRING_LENGTH];
  char buf1[MAX_STRING_LENGTH];
  MOB_INDEX_DATA *pMobIndex = NULL;
  ROOM_INDEX_DATA *was_in_room = NULL;
  ROOM_INDEX_DATA *pRoomIndex = NULL;

  if(IS_NPC(ch) )
     return;

   send_to_char("Oops.\n\r",ch);
   act("$n set off a trap!",ch,NULL,NULL,TO_ROOM);

   /* A lucky player's trap fails them (luck.c): nothing happens. Told
      every time, since "Oops." alone would leave them wondering. */
   if ( luck_rescue( ch, NULL ) )
   {
      send_to_char( "{0ALuck is with you: the trap catches, sputters, and does nothing.{00\n\r", ch );
      snprintf( buf, sizeof(buf), "%s set off a trap, and luck foiled it.", ch->name );
      wizinfo( buf, LEVEL_IMMORTAL );
      return;
   }

    switch( find_trap )
    {
       case 1:                              /*  fire trap  (lose 1/2 hp)  */
	 if(number_percent () > 50)
	 {
	   for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
	   {
	     if(obj != NULL && !IS_NPC(gch) )
	     {
	       act( "A hissing sound comes from $p. Seconds later the room explodes in fire!",
		   gch, obj, NULL, TO_CHAR );
	       if(gch->hit > 1)
		 gch->hit /= 2;
	     }
	     else
	     {
	       act( "You hear a hissing sound. Seconds later the room explodes in fire!",
		   gch, NULL, NULL, TO_CHAR );
	       if(gch->hit > 1)
		 gch->hit /= 2;
	     }
	   }
	 }
	 else
	 {
	   if(obj != NULL)
	   {
	     act( "A jet of flame shoots out of $p, burning you!",
		   ch, obj, NULL, TO_CHAR );
	     if(ch->hit > 1)
	       ch->hit /= 2;
	   }
	   else
	   {
	     send_to_char("A flame shoots out of the wall and burns you!\n\r",ch);
	     if(ch->hit > 1)
	       ch->hit /= 2;
	   }
	 }
    snprintf(buf, sizeof(buf), "%s has set off a Fire trap!!!", ch->name);
       break;
       case 2:                    /* gas trap (spreads to connected rooms) */
	 type_gas = dice(1,2);
	 /* get room ch in */
	 for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
	 {
	  if(!IS_NPC(gch) )
	  {

	   if(type_gas == 1)
	   {
	     af.type      = gsn_poison;
	     af.level     = gch->level/2;
              af.duration  = (int16_t)dice(5,5);
	     af.location  = APPLY_DEX;
	     af.modifier  = -6;
	     af.bitvector = AFF_POISON;
	     af.bitvector2 = 0;
	     affect_to_char( gch, &af );
	   act( "You notice a strange smell. Seconds later, you muscles start to spasm.",
	     gch, NULL, NULL, TO_CHAR );
	   }
	   if(type_gas == 2)
	   {
              af.type = (int16_t)skill_lookup("sleep");
	     af.level     = gch->level/2;
	     af.duration  = 12;
	     af.location  = APPLY_NONE;
	     af.modifier  = 0;
	     af.bitvector = AFF_SLEEP;
	     af.bitvector2 = 0;
	     affect_to_char( gch, &af );

	    if ( IS_AWAKE(gch))
	    {
	   act( "You notice a very strange smell.", gch, NULL,
		  NULL, TO_CHAR );
	     send_to_char( "You feel very sleepy ..... zzzzzz.\n\r", gch );
	     act( "$n goes to sleep.", ch, NULL, NULL, TO_ROOM );
	     gch->position = POS_SLEEPING;
	    }
	   }

	  }
	 }

	 was_in_room = ch->in_room;

	 for ( door = 0; door <= 9; door++ )
	 {
	    if ( ( pexit = was_in_room->exit[door] ) != NULL
	    &&   pexit->u1.to_room != NULL
	    &&   pexit->u1.to_room != was_in_room )
	    {
	      ch->in_room = pexit->u1.to_room;
	      for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
	      {
		if(!IS_NPC(gch) )
		{

		 if(type_gas == 1)
		 {
		   af.type      = gsn_poison;
		   af.level     = gch->level/2;
                    af.duration  = (int16_t)dice(5,5);
		   af.location  = APPLY_DEX;
		   af.modifier  = -6;
		   af.bitvector = AFF_POISON;
		   af.bitvector2 = 0;
		   affect_to_char( gch, &af );
		  act( "You notice a strange smell. Seconds later, you muscles start to spasm.",
		   gch, NULL, NULL, TO_CHAR );
		 }
		 if(type_gas == 2)
		 {
                    af.type = (int16_t)skill_lookup("sleep");
		   af.level     = gch->level/2;
		   af.duration  = 12;
		   af.location  = APPLY_NONE;
		   af.modifier  = 0;
		   af.bitvector = AFF_SLEEP;
		   af.bitvector2 = 0;
		   affect_to_char( gch, &af );

		   if ( IS_AWAKE(gch) )
		   {
		     act( "You notice a very strange smell.", gch, NULL,
			 NULL, TO_CHAR );
		    send_to_char( "You feel very sleepy ..... zzzzzz.\n\r", gch );
		    act( "$n goes to sleep.", gch, NULL, NULL, TO_ROOM );
		    gch->position = POS_SLEEPING;
		   }
		 }
		}
	      }

	    }
	 }
	 if(type_gas == 1)
    snprintf(buf, sizeof(buf), "%s has set off a Nerve Gas trap!!!", ch->name);
	 else
    snprintf(buf, sizeof(buf), "%s has set off a Sleep Gas trap!!!", ch->name);

	 ch->in_room = was_in_room;
       break;
       case 3:                              /* drunk trap (48) */
	 send_to_char("A strange mist is sprayed on you.\n\r",ch);
	 ch->pcdata->condition[0] = sh_int_clamp( ch->pcdata->condition[0] + 12 );
    snprintf(buf, sizeof(buf), "%s has set off a Beer trap!!!", ch->name);
       break;
       case 4:                              /* sleep trap (24) */
          af.type = (int16_t)skill_lookup("sleep");
	 af.level     = ch->level/2;
	 af.duration  = 12;
	 af.location  = APPLY_NONE;
	 af.modifier  = 0;
	 af.bitvector = AFF_SLEEP;
	 af.bitvector2 = 0;
	 affect_join( ch, &af );

	 if ( IS_AWAKE(ch) )
	 {
	   send_to_char("Your finger is pricked by a small needle.\n\r",ch);
	   send_to_char( "You feel very sleepy ..... zzzzzz.\n\r", ch );
	   act( "$n goes to sleep.", ch, NULL, NULL, TO_ROOM );
	   ch->position = POS_SLEEPING;
	 }
    snprintf(buf, sizeof(buf), "%s has set off a Sleep trap!!!", ch->name);
       break;
       case 5: /* tport trap (10 on all stats) */
	 {
	   /* Never a death trap: this trap also drops you to 10 hit points,
	      and a death trap kills anyone at 20 or less on arrival. */
	   pRoomIndex = random_travel_room( ch, true );
	   if ( pRoomIndex == NULL )
	     break;
	 }

	send_to_char("You have been teleported!\n\r",ch);

	act( "$n is enveloped in a strange colorful smoke.", ch, NULL, NULL, TO_ROOM );
	act( "When the smoke disipates, $n is gone.", ch, NULL, NULL, TO_ROOM );
	char_from_room( ch );
	char_to_room( ch, pRoomIndex );

	ch->hit  = 10;
	ch->mana = 10;
	ch->move = 10;
         af.type      = (int16_t)skill_lookup("curse");
	af.level     = ch->level/2;
         af.duration  = (int16_t)dice(1,2);
	af.location  = APPLY_HITROLL;
	af.modifier  = -1 * (ch->level / 8);
	af.bitvector = AFF_CURSE;
	af.bitvector2 = 0;
	affect_to_char( ch, &af );

	act( "$n slowly fades into existence.", ch, NULL, NULL, TO_ROOM );
	do_look( ch, "auto" );
    snprintf(buf, sizeof(buf), "%s has set off a Teleport trap!!!", ch->name);
       break;
       case 6:              /* dart trap (poison) */
	 send_to_char("You hear some clicking noises.....\n\r",ch);
	 act( "You hear a clicking sound and darts shoot out at $n.", ch,
		NULL, NULL, TO_ROOM );
	 darts = dice(4,2);
	 dam_size = ch->level/5 + 1;
	 for( count = 0; count < darts; count++)
	 {
	   dam = dice(dam_size, 5);
	   if(ch->hit >= dam - 1)
	   {
	     ROOM_INDEX_DATA *hit_in = ch->in_room;

	     damage( ch, ch, dam, skill_lookup("magic missile"), DAM_MENTAL );
	     if ( gone_after_blow( ch, hit_in ) )
	       return;  /* killed by a dart */
	   }
	 }
	 if(number_percent () > 50)
	 {
	    af.type      = gsn_poison;
	    af.level     = ch->level/2;
             af.duration  = (int16_t)dice(5,5);
	    af.location  = APPLY_DEX;
	    af.modifier  = -5;
	    af.bitvector = AFF_POISON;
	    af.bitvector2 = 0;
	    affect_to_char( ch, &af );
	 }
	 act( "$n looks like a pin cushion.", ch, NULL, NULL, TO_ROOM );
    snprintf(buf, sizeof(buf), "%s has set off a Dart trap!!!", ch->name);
       break;
       case 7: /* summon trap (make a new mob with summoner) */
	  {
	      char save_name[MAX_INPUT_LENGTH];
	      toc_strlcpy( save_name, ch->name, sizeof(save_name) );
	      pMobIndex = get_mob_index( 79 );
	      guardian = create_mobile ( pMobIndex );
	      char_to_room( guardian, ch->in_room );
	      guardian->level = sh_int_clamp( ch->level - 5 );
	      if(ch->level < 51 )
	      {
	          guardian->max_hit = pool_scale( ch->max_hit, 3, 2, POOL_MAX );
	          guardian->hit = guardian->max_hit;
	      }
	      else
	      {
	          guardian->max_hit = pool_scale( ch->max_hit, 3, 1, POOL_MAX );
	          guardian->hit = guardian->max_hit;
	      }
	      guardian->timer = 350;
	      multi_hit( guardian, ch, TYPE_UNDEFINED );
	      snprintf(buf, sizeof(buf), "%s has set off a Guardian trap!!!", save_name);
	      if ( ch->in_room == NULL )  /* ch was killed by guardian */
	      {
	          wizinfo(buf, LEVEL_IMMORTAL);
	          return;
	      }
	  }
       break;
       case 8: /* stun trap */
	 act( "A bold of lightning zaps $n.", ch, NULL, NULL, TO_ROOM );
	 send_to_char("You are zapped by a bolt of lightning!\n\r",ch);
	 dam = dice((1+ch->level/5),10);
	 {
	   ROOM_INDEX_DATA *zapped_in = ch->in_room;

	   damage( ch, ch, ch->hit > dam - 1 ? dam : ch->hit - 1,
	       skill_lookup("lightning bolt"), DAM_LIGHTNING );
	   if ( gone_after_blow( ch, zapped_in ) )
	     return;  /* ch was killed */
	 }
	 if(ch->hit <=1 )
	   ch->hit = 1;
	 ch->position = POS_STUNNED;
    snprintf(buf, sizeof(buf), "%s has set off a Stun trap!!!", ch->name);
       break;
       case 9: /* plague trap */
	 act( "$n yells 'OUCH!'", ch, NULL, NULL, TO_ROOM );
	 send_to_char("Something has been injected into your body!\n\r",ch);
         af.type      = (int16_t)skill_lookup("plague");
	 af.level     = ch->level/2;
	 af.duration  = 12;
	 af.location  = APPLY_STR;
	 af.modifier  = -5;
	 af.bitvector = AFF_PLAGUE;
	 af.bitvector2 = 0;
	 affect_join(ch,&af);
    snprintf(buf, sizeof(buf), "%s has set off a Plague trap!!!", ch->name);
       break;
       case 10:
	 act( "There is a bright flash of light!", ch, NULL, NULL, TO_ROOM );
	 send_to_char("There is a bright flash of light!\n\r",ch);

	 if(number_percent ( ) > 50)
	 {
	   for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
	   {
	    if(!IS_NPC(gch) )
	    {
              af.type      = (int16_t)skill_lookup("blindness");
              af.level     = (int16_t)(gch->level/3);
	      af.location  = APPLY_HITROLL;
	      af.modifier  = -4;
	      af.duration  = gch->level;
	      af.bitvector = AFF_BLIND;
	      af.bitvector2 = 0;
	      affect_to_char( gch, &af );
	      act( "Then there is only darnkess!", gch, NULL, NULL, TO_CHAR );
	    }
	   }
	 }
	 else
	 {
           af.type      = (int16_t)skill_lookup("blindness");
           af.level     = (int16_t)(ch->level/3);
	   af.location  = APPLY_HITROLL;
	   af.modifier  = -4;
	   af.duration  = ch->level;
	   af.bitvector = AFF_BLIND;
	   af.bitvector2 = 0;
	   affect_to_char( ch, &af );
	 send_to_char("Then there is only darnkess!\n\r",ch);
	 }
        snprintf(buf, sizeof(buf), "%s has set off a Blindness trap!!!", ch->name);
       break;
    }
   if(!IS_IMMORTAL(ch) )
    {
      snprintf(buf1, sizeof(buf1), "%s has set off a trap!!!", ch->name);
      send_info(buf1);
    }
    wizinfo(buf,LEVEL_IMMORTAL);
  return;

}

void do_search( CHAR_DATA *ch, char *argument)
{
  int chance, door;
  CHAR_DATA *gch;
  OBJ_DATA *obj = NULL;
  char arg[MAX_INPUT_LENGTH];

    if(IS_NPC(ch) )
       return;

    one_argument( argument, arg );

    /* A run's room: SEARCH alone (or ROOM, WALLS, HERE) looks for a secret
       room's hidden way, skill or no (dungeon.c; Dec 2026). */
    if ( dungeon_search( ch, arg ) )
	return;

    if ( arg[0] == '\0' )
    {
	send_to_char( "Search for traps where?\n\r", ch );
	return;
    }

    /* A refusal, before the lag and the roll (review, 2026-11-12): at 1%
       or less this used to take the lag and return without a word. */
    chance = ch->pcdata->learned[gsn_search];
    if ( chance < 1 )
    {
	send_to_char( "You don't know how to search for traps.\n\r", ch );
	return;
    }
    if ( chance <= 1 )
    {
	send_to_char( "You know too little of searching for traps to try; "
		      "practise SEARCH first.\n\r", ch );
	return;
    }

    WAIT_STATE( ch, skill_table[gsn_search].beats );

    /* look for guards */
    for ( gch = ch->in_room->people; gch; gch = gch->next_in_room )
    {
	if ( IS_NPC(gch) && IS_AWAKE(gch) && ch->level + 5 < gch->level )
	{
	    act( "$N would notice you snooping around.",
		ch, NULL, gch, TO_CHAR );
	    return;
	}
    }


    if( chance > 90)
       chance = 90;

    if ( !door_word_names_door( ch, arg )
    &&   ( obj = get_obj_here( ch, arg ) ) != NULL )
    {
	/* 'check object' */
	if ( obj->item_type != ITEM_CONTAINER )
	    { send_to_char( "That's not a container.\n\r", ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_CLOSED) )
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( obj->value[2] < 0 )
	    { send_to_char( "It can't be trapped.\n\r",   ch ); return; }
	if ( !IS_SET(obj->value[1], CONT_LOCKED) )
	    { send_to_char( "It's already unlocked.\n\r",  ch ); return; }

	if ( IS_SET(obj->value[1], CONT_TRAPPED) )
	{
	  if( !IS_NPC(ch) && skill_roll_missed( ch, number_percent( ) > chance ) )
	  {
	    if(number_percent () > 50)
	      send_to_char( "Well, it might be trapped, but you're not sure.\n\r", ch);
	    else
	      trapped(ch, obj, obj->value[4]);

	    check_improve(ch,gsn_search,false,3);
	    return;
	  }
	}
	else
	{
	  if(!IS_NPC(ch) && skill_roll_missed( ch, number_percent () > chance ) )
	    send_to_char("Well, it might be trapped, but you're not sure.\n\r",ch);
	  else
	    send_to_char("After examining the object, you find no traps.\n\r",ch);
	  return;
	}

	REMOVE_BIT(obj->value[1], CONT_TRAPPED);
	send_to_char( "You remove the trap.\n\r", ch );
	check_improve(ch,gsn_search,true,3);
	act( "$n checks $p for traps, then whispers, 'Yes!'", ch, obj, NULL, TO_ROOM );
	return;
    }

    /* A random dungeon's corridor trap, that way (dungeon_events.c). */
    if ( dungeon_events_search( ch, arg, chance ) )
	return;

    if ( ( door = find_door( ch, argument ) ) >= 0 )
    {
	/* 'pick door' */
	ROOM_INDEX_DATA *to_room;
	EXIT_DATA *pexit;
	EXIT_DATA *pexit_rev;

	pexit = ch->in_room->exit[door];
	if ( !IS_SET(pexit->exit_info, EX_CLOSED) && !IS_IMMORTAL(ch))
	    { send_to_char( "It's not closed.\n\r",        ch ); return; }
	if ( pexit->key < 0 && !IS_IMMORTAL(ch))
	    { send_to_char( "It can't be trapped.\n\r",     ch ); return; }
	if ( !IS_SET(pexit->exit_info, EX_LOCKED) )
	    { send_to_char( "It can't be trapped.\n\r",  ch ); return; }
	if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) )
	    {
	      send_to_char( "It can't be trapped.\n\r", ch);
	      return;
	    }

	if ( IS_SET(pexit->exit_info, EX_TRAPPED) )
	{
	  if( !IS_NPC(ch) && skill_roll_missed( ch, number_percent( ) > chance ) )
	  {
	    if(number_percent () > 50)
	      send_to_char( "Well, it might be trapped, but you're not sure.\n\r", ch);
	    else
	      trapped(ch,NULL,pexit->trap);

	    check_improve(ch,gsn_search,false,3);
	    return;
	  }
	}
	else
	{
	  if(!IS_NPC(ch) && skill_roll_missed( ch, number_percent () > chance ) )
	    send_to_char("Well, it might be trapped, but you're not sure.\n\r",ch);
	  else
	    send_to_char("Your search for traps reveals none.\n\r",ch);
	  return;
	}

	REMOVE_BIT(pexit->exit_info, EX_TRAPPED);
	send_to_char( "You disarm a trap.\n\r", ch );
	act( "$n examines the $d, then whispers, 'Yes!'",
	      ch, NULL, pexit->keyword, TO_ROOM );
	check_improve(ch,gsn_search,true,3);

	/* remove trap on the other side */
	if ( ( to_room   = pexit->u1.to_room            ) != NULL
	&&   ( pexit_rev = to_room->exit[rev_dir[door]] ) != NULL
	&&   pexit_rev->u1.to_room == ch->in_room )
	{
	    REMOVE_BIT( pexit_rev->exit_info, EX_TRAPPED );
	}
    }

    return;



}

void do_ride( CHAR_DATA *ch, char *argument)
{
  int chance;
  CHAR_DATA *victim;
  OBJ_DATA *obj;
  bool found;
  char arg[MAX_INPUT_LENGTH];
  char buf[MAX_STRING_LENGTH];

    if(IS_NPC(ch) )
       return;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "What do you want to ride?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	{ send_to_char( "They aren't here.\n\r",              ch ); return; }

    if( !IS_NPC(victim)
    || victim->fighting != NULL
    || !IS_SET(victim->act, ACT_MOUNTABLE) )
    {
      act("You can't ride $N.",ch,NULL,victim,TO_CHAR);
      return;
    }

    if(!IS_NPC(ch) && ch->pcdata->mounted)
    {
      send_to_char("You must dismount your current steed first.\n\r",ch);
      return;
    }

    if(IS_NPC(victim) && victim->ridden)
    {
      act( "$N already has a rider.", ch, NULL, victim, TO_ROOM );
      return;
    }

    /* One companion at a time. RIDE used to set ch->pet over a bought pet,
       which went on following and fighting, charmed, while DISMOUNT
       cleared the pointer and the shop sold another -- without end. */
    if ( ch->pet != NULL && ch->pet != victim )
    {
        send_to_char( "You already have a companion; you cannot take a mount as well.\n\r", ch );
        return;
    }

    /* A mount already one's own -- one led into a jail cell with its rider
       stays their pet (jail.c), so DISMOUNT there had left it unrideable --
       may be mounted again; anybody else's may not. */
    if ( ( victim->master != NULL && !( victim->master == ch && ch->pet == victim ) )
    ||   ( victim->leader != NULL && victim->leader != victim
           && !( victim->leader == ch && ch->pet == victim ) ) )
    {
        act("You can't ride $N right now.",ch,NULL,victim,TO_CHAR);
        return;
    }


    found = false;
    for ( obj = ch->carrying; obj; obj = obj->next_content )
    {
	if ( obj->item_type == ITEM_SADDLE )
	{
	  found = true;
	  break;
	}

    }

    if(!found)
    {
      found = false;
      for ( obj = victim->carrying; obj; obj = obj->next_content )
      {
	if ( obj->item_type == ITEM_SADDLE && obj->wear_loc == WEAR_BODY)
	{
	  found = true;
	  break;
	}

      }
      if( !found)
      {
	send_to_char("Ride bareback? No way! You need a saddle.\n\r",ch);
	return;
      }
    }

    chance = get_skill(ch, gsn_ride);

    if(chance < 2)
    {
      send_to_char("Best go learn riding a little better before you try it.\n\r",ch);
      return;
    }

    if(chance > 90)
      chance = 90;

    if(IS_IMMORTAL(ch) )
      chance = 100;

    if( skill_roll_missed( ch, number_percent () > chance ) )
    {
      act( "$N bucks as $n tries to ride $m.", ch, NULL, victim, TO_ROOM );
      act( "OOOF! $N bucked and nailed you good!", ch, NULL, victim, TO_CHAR );
      if(ch->hit < 25)
	ch->hit = 1;
      else
	ch->hit -= 25;

      check_improve(ch,gsn_ride,false,6);
      return;
    }

   if(get_eq_char(victim, WEAR_BODY) == NULL)
   {
     obj_from_char(obj);
     obj_to_char(obj,victim);
     snprintf(buf, sizeof(buf), "%s saddles %s and mounts $m.",ch->name,
                  victim->short_descr ? victim->short_descr: victim->name);
     equip_char(victim,obj,WEAR_BODY);
     if(get_eq_char(victim, WEAR_BODY) != obj)
     {
       send_to_char("The saddle will not stay on that mount.\n\r",ch);
       return;
     }
   }
   else
     snprintf(buf, sizeof(buf), "%s mounts %s.",ch->name,
       victim->short_descr ? victim->short_descr : victim->name);
   if(!IS_SET(ch->act,PLR_WIZINVIS) )
     act( buf, ch, NULL, NULL, TO_ROOM );
   send_to_char("You mount your steed.\n\r",ch);

    check_improve(ch,gsn_ride,true,6);

    SET_BIT(victim->act, ACT_PET);
    SET_CHAR_REF( victim, master, ch );
    SET_CHAR_REF( ch, pet, victim );

    ch->pet->ridden = true;
    ch->pcdata->mounted = true;

    WAIT_STATE( ch, skill_table[gsn_ride].beats );
    return;
}

void do_dismount(CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *mount;

   if(IS_NPC(ch) )
     return;

   if(!ch->pcdata->mounted)
   {
     send_to_char("But....you aren't riding anything!\n\r",ch);
     return;
   }

   if(ch->pet == NULL)
   {
     ch->pcdata->mounted = false;
     send_to_char("Your mount is no longer here.\n\r",ch);
     return;
   }

   if(!IS_SET(ch->act,PLR_WIZINVIS) )
   {
     snprintf(buf, sizeof(buf), "%s dismounts from %s.",ch->name,
       ch->pet->short_descr ? ch->pet->short_descr : ch->pet->name);
     act( buf, ch, NULL, NULL, TO_ROOM );
   }
   send_to_char("You dismount.\n\r",ch);

   mount = ch->pet;

   mount->ridden = false;

   ch->pcdata->mounted = false;

    if (mount->master != NULL && mount->master->pet == mount)
	SET_CHAR_REF( mount->master, pet, NULL );

    SET_CHAR_REF( mount, master, NULL );
    REMOVE_BIT(mount->act, ACT_PET);

   return;

}
void do_riding(CHAR_DATA *ch, int door, bool skip_special_check)
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *temp_ch;
    ROOM_INDEX_DATA *in_room;
    ROOM_INDEX_DATA *to_room;
    EXIT_DATA *pexit;
    int move;

    temp_ch = ch;
    ch = ch->pet;

    in_room = temp_ch->in_room;
    if ( ( pexit   = in_room->exit[door] ) == NULL
    ||   ( to_room = pexit->u1.to_room   ) == NULL
    ||	 !can_see_room(temp_ch,pexit->u1.to_room)
    ||   IS_SET(pexit->exit_info, EX_SECRET)
    ||   IS_SET(pexit->exit_info, EX_CLOSED)
    ||   IS_SET(to_room->room_flags,ROOM_LAW)
    ||   IS_SET(ch->act,ACT_AGGRESSIVE) )
    {
       send_to_char( "Alas, you cannot take a mount that way.\n\r", temp_ch );
       return;
    }

    /* Hyrule's tools and its order, as on foot. */
    if ( hyrule_tool_refuses( temp_ch, in_room, pexit )
    ||   hyrule_gate_refuses( temp_ch, in_room, to_room ) )
       return;

    if ( IS_SET(pexit->exit_info, EX_WIZLOCKED) )
    {
        if ( temp_ch->level >= 68 )
        {
            act( "The $d shudders and parts as $n rides through, sealing shut behind them.",
                 temp_ch, NULL, pexit->keyword, TO_ROOM );
            act( "The $d shudders and parts before you as you ride through.",
                 temp_ch, NULL, pexit->keyword, TO_CHAR );
            /* fall through -- allow movement */
        }
        else
        {
            send_to_char( "Alas, you cannot take a mount that way.\n\r", temp_ch );
            return;
        }
    }

    if( IS_SET(to_room->room_flags, ROOM_INDOORS ) && !IS_IMMORTAL(temp_ch) )
    {
      send_to_char("You can't take a mount indoors.\n\r",temp_ch);
      return;
    }


    if ( !can_enter_private_room( temp_ch, to_room ) )
    {
      send_to_char( "That room is private right now.\n\r", temp_ch );
      return;
    }


    if (!skip_special_check && check_specials(temp_ch, (*move_table[door]), ""))
	return;

    if ( !IS_NPC(temp_ch) )
    {
	int iClass, iGuild;

	for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
	{
	    for ( iGuild = 0; iGuild < MAX_GUILD; iGuild ++)
	    {
		 if ( iClass != temp_ch->class
		 &&   to_room->vnum == class_table[iClass].guild[iGuild] )
		  {
		    send_to_char( "You aren't allowed in there.\n\r", temp_ch );
		    return;
		  }
	    }
	}
    }

    if ( in_room->sector_type == SECT_AIR
    ||   to_room->sector_type == SECT_AIR )
    {
	   if ( !IS_AFFECTED(ch, AFF_FLYING) && !IS_IMMORTAL(temp_ch))
	   {
	     send_to_char( "Your mount can't fly.\n\r", temp_ch );
	     return;
	   }
    }

    if (( in_room->sector_type == SECT_WATER_NOSWIM
    ||    to_room->sector_type == SECT_WATER_NOSWIM )
    &&    !IS_AFFECTED(ch,AFF_FLYING)
    &&    !IS_AFFECTED(ch,AFF_SWIM)
    &&    !IS_IMMORTAL(temp_ch) )
    {
      send_to_char("Your mount can not cross water.\n\r",temp_ch);
      return;
    }

    move = movement_loss[UMIN(SECT_MAX-1, in_room->sector_type)]
	    + movement_loss[UMIN(SECT_MAX-1, to_room->sector_type)] ;

    move /= 2;  /* i.e. the average */

    if (IS_AFFECTED(ch, AFF_FLYING))
	move = 1;

    if ( ch->move < move )
    {
      send_to_char( "Your mount is to exhausted to travel further.\n\r", temp_ch );
      return;
    }

    WAIT_STATE( temp_ch, 1 );
    ch->move -= move;    /* an int: (int16_t) wrapped past 32,767 (2026-11-13) */

    if ( IS_NPC(ch) || !IS_SET(temp_ch->act, PLR_WIZINVIS) )
      act( "$n rides off $Tward.", temp_ch, NULL, dir_name[door], TO_ROOM );

    if(IS_SET(temp_ch->in_room->room_flags, ROOM_AFFECTED_BY) )
    {
      ROOM_INDEX_DATA *trap_room = temp_ch->in_room;

      room_affect(temp_ch,temp_ch->in_room, door);
      if ( gone_after_blow( temp_ch, trap_room ) )  /* killed by a departure trap */
          return;
    }

    char_from_room( ch );
    char_to_room( ch, to_room );
    char_from_room(temp_ch);
    char_to_room( temp_ch, to_room);

    ch = temp_ch;

    if( !IS_SET(ch->act, PLR_WIZINVIS) )
    {
      snprintf(buf, sizeof(buf), "$n rides in from $T on %s.",
        ch->pet->short_descr ? ch->pet->short_descr : ch->pet->name);
      act( buf , ch, NULL, arrive_dir_name[door], TO_ROOM );
    }

    do_look( ch, "auto" );

    /* The arrival trap, once, after the look and with the direction
       arrived from -- as move_char runs it for a walker. A rider used to
       set it off twice, before the arrival line with rev_dir[door] and
       again here with door, so a trap on every exit (10) struck twice and
       a one-direction trap was asked about a second exit (review,
       2026-10-22). */
    if(IS_SET(ch->in_room->room_flags, ROOM_AFFECTED_BY) )
    {
      room_affect(ch,ch->in_room, rev_dir[door]);
      if ( gone_after_blow( ch, to_room ) )  /* killed by an arrival trap */
          return;
    }

    if (in_room == to_room) /* no circular follows */
	return;

    return;
}

void do_stealth( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    AFFECT_DATA af;
    OBJ_DATA *obj;
    int iWear, chance;
    bool found;

    if ( ch->battleticks > 0 ) {
        send_to_char( "Not while you're in battletick mode.\n\r", ch );
        return;
    }

    for (iWear=1, found=false; iWear<MAX_WEAR; iWear++)
    {
	obj = get_eq_char( ch, iWear);
	if ( (obj != NULL) && (IS_SET(obj->extra_flags, ITEM_METAL)))
	    found=true;
    }

    if(IS_AFFECTED(ch,AFF_HIDE) )
    {
      send_to_char("You're too busy hiding.\n\r",ch);
      return;
    }

    if(IS_AFFECTED(ch,AFF_SNEAK) )
    {
      send_to_char("You're too busy sneaking around.\n\r",ch);
      return;
    }

    if (IS_NPC(ch))
	chance = number_percent();
    else
    {
	if (get_skill(ch, gsn_stealth) < 1)
	{
	    send_to_char("You don't know how to use stealth.\n\r", ch);
	    return;
	}
	chance = ch->pcdata->learned[gsn_stealth];
    }

    if (found)
    {
	send_to_char("Ok, you try to move silently in that noisy armor.\n\r", ch);
	chance /= 3;
    }

    affect_strip( ch, gsn_stealth );

    /* Untrained is never rescued by luck (review, Dec 4, 2026). */
    if ( IS_NPC(ch) || ( !skill_untrained( ch, chance ) && skill_roll_landed( ch, number_percent( ) < chance ) ) )
    {
	check_improve(ch,gsn_stealth,true,4);
	af.type      = gsn_stealth;
	af.level     = ch->level;
	af.duration  = 12;
	af.location  = APPLY_NONE;
	af.modifier  = 0;
	af.bitvector = 0;
        af.bitvector2 = AFF2_STEALTH;
	affect_to_char( ch, &af );
	send_to_char("You blend into the shadows.\n\r", ch);
	ch->move /= 2;
    }
    else
    {
	check_improve(ch,gsn_stealth,false,4);
	send_to_char("You fail to enter stealth.\n\r", ch);
    }

    return;
}

void do_levitate( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    AFFECT_DATA af;

    if ( IS_AFFECTED(ch, AFF_FLYING) )
    {
	send_to_char("You are already airborne.\n\r",ch);
	return;
    }

    if(get_skill(ch, gsn_levitate) < 1)
    {
      send_to_char("Do what?\n\r",ch);
      return;
    }

    if( ch->mana < 10)
    {
      send_to_char("You don't have the mental energy to rise into the air.\n\r",ch);
      return;
    }
    else
      ch->mana -= 10;

    af.type      = gsn_levitate;
    af.level	 = ch->level;
    af.duration  = ch->level/10;
    af.location  = 0;
    af.modifier  = 0;
    af.bitvector = AFF_FLYING;
    af.bitvector2 = 0;
    affect_to_char( ch, &af );
    send_to_char( "You slowly rise up off the ground.\n\r", ch );
    act( "$n's feet rise up off the ground.", ch, NULL, NULL, TO_ROOM );
    return;
}
