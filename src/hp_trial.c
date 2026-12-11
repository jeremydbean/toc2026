/*
 * Trial of Enchantments: an immortal-summoned Harry Potter puzzle chamber.
 *
 * Staff summon a mortal with TRIAL <player>. A majestic silver-feathered
 * hippogriff sweeps them away to the Chamber of Enchantments (room #10,
 * area/limbo.are), where they face three randomized Harry Potter puzzles:
 *   1. The Enchanted Portrait Riddle
 *   2. Snape's Five-Vial Potion Logic Puzzle
 *   3. The Enchanted Spell Lock
 *
 * A snowy owl delivers hints via a wax-sealed parchment envelope (#20309)
 * that the player reads with READ ENVELOPE (automatically after 2 misses on
 * a stage, or on request via TRIAL HINT / TRIAL OWL).
 *
 * Players are never trapped against their will: TRIAL FORFEIT (or TRIAL
 * ESCAPE / TRIAL LEAVE / TRIAL GIVEUP) calls the hippogriff to bring them
 * home empty-handed, and quitting cleanly returns them to their origin room.
 *
 * Winning awards a weighted random prize from the magical prize pool,
 * strongly favoring prizes the player does not already own (weights in
 * hp_trial.h): the endless snack pack and water jug, the holly, willow,
 * vinewood and Elder wands, the Marauder's Map and Hermione's beaded
 * handbag. An owned prize drops to weight 1 and each unowned one is
 * tripled, unless the player owns none or all of them.
 *
 * The four wands never run out: each use starts a long cooldown, kept as
 * the time it is ready again in value[4], so it survives a save.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "merc.h"
#include "interp.h"
#include "hp_trial.h"

#define HP_TRIAL_MAX_ANSWERS 6

typedef struct hp_puzzle_def
{
    const char *title;
    const char *prompt;
    const char *answers[HP_TRIAL_MAX_ANSWERS];
    const char *owl_hint;
} HP_PUZZLE_DEF;

static const HP_PUZZLE_DEF stage1_riddles[] =
{
    {
        "The Enchanted Portrait",
        "The gilt-framed portrait clears its throat and asks:\n\r"
        "  \"I open at the close, though I hold no lock nor hinge;\n\r"
        "   only the lightest touch of memory wakes my golden wings.\n\r"
        "   What am I?\"",
        { "snitch", "golden snitch", "the golden snitch", "the snitch", NULL, NULL },
        "Think of the tiny winged golden ball caught by a Seeker --\n\r"
        "Dumbledore left it to Harry in his will, inscribed 'I open at the close'."
    },
    {
        "The Enchanted Portrait",
        "The gilt-framed portrait leans forward and asks:\n\r"
        "  \"I show not your face, nor your future, nor what you fear --\n\r"
        "   only the deepest, most desperate desire of your heart.\n\r"
        "   Name me.\"",
        { "mirror of erised", "erised", "the mirror of erised", "mirror", NULL, NULL },
        "Spell 'desire' backwards!  Harry first discovered this tall golden\n\r"
        "mirror hidden in an empty classroom during his first year."
    },
    {
        "The Enchanted Portrait",
        "The gilt-framed portrait speaks in a warm, resonant voice:\n\r"
        "  \"What scarlet bird bursts into flame only to rise anew from its\n\r"
        "   own ashes, and sheds tears that heal any wound?\"",
        { "phoenix", "a phoenix", "fawkes", "the phoenix", NULL, NULL },
        "Dumbledore kept one named Fawkes on a golden perch in his office;\n\r"
        "it carried the Sorting Hat into the Chamber of Secrets."
    },
    {
        "The Enchanted Portrait",
        "The gilt-framed portrait lowers its voice to a whisper:\n\r"
        "  \"Three brothers met Death upon a bridge.  One asked for a wand,\n\r"
        "   one for a stone to call back the dead, and the wisest asked for\n\r"
        "   what gift?\"",
        { "cloak", "invisibility cloak", "cloak of invisibility",
          "the invisibility cloak", "a cloak of invisibility", "the cloak" },
        "Ignotus Peverell asked for something to hide himself from Death --\n\r"
        "an heirloom passed down to Harry on his first Christmas at Hogwarts."
    },
    {
        "The Enchanted Portrait",
        "The gilt-framed portrait taps its frame thoughtfully:\n\r"
        "  \"Turn me once for every hour you wish to walk backward through\n\r"
        "   the day, though meddling wizards warn never to be seen by\n\r"
        "   yourself.  What am I?\"",
        { "time turner", "timeturner", "a time turner", "the time turner", NULL, NULL },
        "Hermione wore this small golden hourglass on a fine chain in her\n\r"
        "third year so she could attend two classes at the same time."
    },
    {
        "The Enchanted Portrait",
        "The gilt-framed portrait gazes steadily at you:\n\r"
        "  \"A silver guardian born from your happiest memory, conjured to\n\r"
        "   drive away the cold hooded creatures of Azkaban.  What is it\n\r"
        "   called?\"",
        { "patronus", "a patronus", "the patronus", "patronus charm", NULL, NULL },
        "Professor Lupin taught Harry to conjure this silvery spirit against\n\r"
        "Dementors -- Harry's took the shape of a stag."
    }
};

static const HP_PUZZLE_DEF stage2_potions[] =
{
    {
        "Snape's Five Crystal Vials",
        "Five crystal vials gleam in a row upon the oak table, numbered 1 to 5\n\r"
        "from left to right.  Two hold nettle wine, two hold poison, and one\n\r"
        "holds the clear potion that moves you forward:\n\r"
        "  1. Both ends (vials 1 and 5) hold harmless nettle wine.\n\r"
        "  2. Poison sits directly beside each bottle of nettle wine.\n\r"
        "  3. The potion that moves you forward stands between the two poisons.\n\r"
        "Which vial (1-5) moves you forward?",
        { "3", "three", "vial 3", "third", "middle", "3rd" },
        "Vials 1 and 5 are nettle wine, and vials 2 and 4 beside them are\n\r"
        "poison -- leaving only the vial right in the middle (vial 3)."
    },
    {
        "Snape's Five Crystal Vials",
        "Five crystal vials gleam in a row upon the oak table, numbered 1 to 5\n\r"
        "from left to right.  Two hold nettle wine, two hold poison, and one\n\r"
        "holds the clear potion that moves you forward:\n\r"
        "  1. Both odd-numbered vials after the first (vials 3 and 5) hold\n\r"
        "     nettle wine.\n\r"
        "  2. Vial 1 is poison, and the second poison sits directly between\n\r"
        "     the two bottles of nettle wine.\n\r"
        "Which vial (1-5) moves you forward?",
        { "2", "two", "vial 2", "second", "2nd", NULL },
        "Cross out 3 and 5 (nettle wine), cross out 1 (poison), and cross out\n\r"
        "4 (between 3 and 5, so poison).  Only vial 2 remains!"
    },
    {
        "Snape's Five Crystal Vials",
        "Five crystal vials gleam in a row upon the oak table, numbered 1 to 5\n\r"
        "from left to right.  Two hold nettle wine, two hold poison, and one\n\r"
        "holds the clear potion that moves you forward:\n\r"
        "  1. Vials 1 and 3 hold sweet nettle wine.\n\r"
        "  2. One poison hides directly between the two bottles of nettle\n\r"
        "     wine, and the other poison stands at the far right end.\n\r"
        "Which vial (1-5) moves you forward?",
        { "4", "four", "vial 4", "fourth", "4th", NULL },
        "Vials 1 and 3 are wine, vial 2 between them is poison, and vial 5 at\n\r"
        "the far right is poison.  Reach for vial 4!"
    },
    {
        "Snape's Five Crystal Vials",
        "Five crystal vials gleam in a row upon the oak table, numbered 1 to 5\n\r"
        "from left to right.  Two hold nettle wine, two hold poison, and one\n\r"
        "holds the clear potion that moves you forward:\n\r"
        "  1. Neither poison stands at an end; the two poisons sit on\n\r"
        "     opposite sides of vial 3.\n\r"
        "  2. Vial 3 and the far right vial hold nettle wine.\n\r"
        "Which vial (1-5) moves you forward?",
        { "1", "one", "vial 1", "first", "1st", NULL },
        "Vials 2 and 4 flank vial 3 as poison, while vials 3 and 5 are nettle\n\r"
        "wine.  That leaves vial 1 on the far left!"
    },
    {
        "Snape's Five Crystal Vials",
        "Five crystal vials gleam in a row upon the oak table, numbered 1 to 5\n\r"
        "from left to right.  Two hold nettle wine, two hold poison, and one\n\r"
        "holds the clear potion that moves you forward:\n\r"
        "  1. The two bottles of nettle wine stand side by side starting at\n\r"
        "     the far left.\n\r"
        "  2. Both poisons stand side by side directly to the right of the\n\r"
        "     nettle wine.\n\r"
        "Which vial (1-5) moves you forward?",
        { "5", "five", "vial 5", "fifth", "5th", NULL },
        "Vials 1 and 2 are wine, vials 3 and 4 are poison -- the clear potion\n\r"
        "is waiting at the far right in vial 5!"
    },
    {
        "Snape's Five Crystal Vials",
        "Five crystal vials gleam in a row upon the oak table, numbered 1 to 5\n\r"
        "from left to right.  Two hold nettle wine, two hold poison, and one\n\r"
        "holds the clear potion that moves you forward:\n\r"
        "  1. Danger waits at both ends -- vials 1 and 5 are poison.\n\r"
        "  2. Nettle wine stands directly inward from each poison.\n\r"
        "Which vial (1-5) moves you forward?",
        { "3", "three", "vial 3", "third", "middle", "3rd" },
        "Eliminate 1 and 5 (poison) and 2 and 4 (nettle wine) -- the clear\n\r"
        "potion is vial 3 right in the center!"
    }
};

static const HP_PUZZLE_DEF stage3_spells[] =
{
    {
        "The Enchanted Spell Lock",
        "A heavy brass padlock bars the glowing treasure alcove before you.\n\r"
        "Speak the Unlocking Charm to spring its enchanted tumblers open!",
        { "alohomora", NULL, NULL, NULL, NULL, NULL },
        "Hermione used this famous Unlocking Charm on the locked third-floor\n\r"
        "corridor door -- it begins with 'Aloho...'."
    },
    {
        "The Enchanted Spell Lock",
        "Pitch-black magical darkness swallows the alcove, hiding the final\n\r"
        "rune.  Speak the Wand-Lighting Charm to illuminate the chamber!",
        { "lumos", "lumos maxima", NULL, NULL, NULL, NULL },
        "From the Latin word for light -- a single five-letter charm starting\n\r"
        "with 'L' that lights the tip of a wand."
    },
    {
        "The Enchanted Spell Lock",
        "A stone feather rests below a high pedestal beyond your reach.\n\r"
        "Speak the Levitation Charm to float it effortlessly into place!",
        { "wingardium leviosa", "leviosa", NULL, NULL, NULL, NULL },
        "Remember Hermione's warning in Charms class: 'It's Levi-O-sa, not\n\r"
        "Levio-SA!'  Two words starting with 'Wingardium...'."
    },
    {
        "The Enchanted Spell Lock",
        "An icy chill fills the chamber as a shadowy Dementor glides from\n\r"
        "the alcove!  Speak the incantation that conjures a silver Patronus!",
        { "expecto patronum", NULL, NULL, NULL, NULL, NULL },
        "Two Latin words meaning 'I await a guardian' -- starts with\n\r"
        "'Expecto...'."
    },
    {
        "The Enchanted Spell Lock",
        "An enchanted dueling dummy raises a glowing wand straight at you!\n\r"
        "Speak the Disarming Charm to knock the wand from its wooden hand!",
        { "expelliarmus", NULL, NULL, NULL, NULL, NULL },
        "Harry's signature Disarming Charm -- twelve letters starting with\n\r"
        "'Expelli...'."
    },
    {
        "The Enchanted Spell Lock",
        "A crystal key glints out of reach across a chasm of glowing runes.\n\r"
        "Speak the Summoning Charm to call it straight into your hand!",
        { "accio", "accio key", "accio crystal key", NULL, NULL, NULL },
        "Harry used this one-word Summoning Charm to call his Firebolt broom\n\r"
        "during the Triwizard Tournament -- five letters starting with 'A'."
    }
};

typedef struct hp_prize_def
{
    int         vnum;
    int         base_weight;
    const char *label;
} HP_PRIZE_DEF;

static const HP_PRIZE_DEF hp_prizes[] =
{
    { OBJ_VNUM_ENDLESS_SNACK, HP_PRIZE_WEIGHT_SNACK,    "an endless snack pack"     },
    { OBJ_VNUM_ENDLESS_WATER, HP_PRIZE_WEIGHT_WATER,    "an endless water jug"      },
    { OBJ_VNUM_WAND_HOLLY,    HP_PRIZE_WEIGHT_HOLLY,    "a holly wand"              },
    { OBJ_VNUM_WAND_WILLOW,   HP_PRIZE_WEIGHT_WILLOW,   "a willow wand"             },
    { OBJ_VNUM_MARAUDER_MAP,  HP_PRIZE_WEIGHT_MARAUDER, "the Marauder's Map"        },
    { OBJ_VNUM_WAND_VINEWOOD, HP_PRIZE_WEIGHT_VINEWOOD, "a vinewood wand"           },
    { OBJ_VNUM_EXTENSION_BAG, HP_PRIZE_WEIGHT_HANDBAG,  "Hermione's beaded handbag" },
    { OBJ_VNUM_WAND_ELDER,    HP_PRIZE_WEIGHT_ELDER,    "the Elder Wand"            }
};

#define HP_PRIZE_COUNT ( (int)( sizeof(hp_prizes) / sizeof(hp_prizes[0]) ) )

static int hp_stage_pool_size( int stage )
{
    switch ( stage )
    {
    case HP_TRIAL_STAGE_RIDDLE:  return (int)( sizeof(stage1_riddles) / sizeof(stage1_riddles[0]) );
    case HP_TRIAL_STAGE_POTIONS: return (int)( sizeof(stage2_potions) / sizeof(stage2_potions[0]) );
    case HP_TRIAL_STAGE_SPELL:   return (int)( sizeof(stage3_spells)  / sizeof(stage3_spells[0]) );
    default:                     return 0;
    }
}

static const HP_PUZZLE_DEF *hp_current_puzzle( const CHAR_DATA *ch )
{
    int stage, idx, count;

    if ( !hp_trial_active( ch ) )
        return NULL;

    stage = ch->pcdata->hp_trial_stage;
    count = hp_stage_pool_size( stage );
    if ( count <= 0 )
        return NULL;

    idx = ch->pcdata->hp_trial_puzzle;
    if ( idx < 0 || idx >= count )
        idx = 0;

    switch ( stage )
    {
    case HP_TRIAL_STAGE_RIDDLE:  return &stage1_riddles[idx];
    case HP_TRIAL_STAGE_POTIONS: return &stage2_potions[idx];
    case HP_TRIAL_STAGE_SPELL:   return &stage3_spells[idx];
    default:                     return NULL;
    }
}

/* Normalize an answer: lowercase, collapse whitespace/hyphens/punctuation. */
static void hp_normalize_answer( const char *src, char *dst, size_t size )
{
    size_t out = 0;
    bool in_space = true;

    if ( size == 0 )
        return;

    while ( src != NULL && *src != '\0' && out + 1 < size )
    {
        unsigned char c = (unsigned char)*src++;
        if ( isalnum( c ) )
        {
            dst[out++] = (char)tolower( c );
            in_space = false;
        }
        else if ( ( isspace( c ) || c == '-' ) && !in_space )
        {
            dst[out++] = ' ';
            in_space = true;
        }
    }

    while ( out > 0 && dst[out - 1] == ' ' )
        out--;
    dst[out] = '\0';
}

static bool hp_answer_matches( const HP_PUZZLE_DEF *pz, const char *raw )
{
    char norm[MAX_INPUT_LENGTH];
    int i;

    if ( pz == NULL || raw == NULL )
        return false;

    hp_normalize_answer( raw, norm, sizeof(norm) );
    if ( norm[0] == '\0' )
        return false;

    for ( i = 0; i < HP_TRIAL_MAX_ANSWERS; i++ )
    {
        char want[MAX_INPUT_LENGTH];

        if ( pz->answers[i] == NULL )
            continue;
        hp_normalize_answer( pz->answers[i], want, sizeof(want) );
        if ( want[0] != '\0' && strcmp( norm, want ) == 0 )
            return true;
    }
    return false;
}

static bool obj_list_contains_vnum( const OBJ_DATA *list, int vnum )
{
    const OBJ_DATA *obj;

    for ( obj = list; obj != NULL; obj = obj->next_content )
    {
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == vnum )
            return true;
        if ( obj->contains != NULL && obj_list_contains_vnum( obj->contains, vnum ) )
            return true;
    }
    return false;
}

bool hp_trial_char_owns_vnum( const CHAR_DATA *ch, int vnum )
{
    if ( ch == NULL )
        return false;
    if ( obj_list_contains_vnum( ch->carrying, vnum ) )
        return true;
    if ( !IS_NPC( ch ) && ch->pcdata != NULL
    &&   obj_list_contains_vnum( ch->pcdata->stash, vnum ) )
        return true;
    return false;
}

/*
 * Weighted prize selection that strongly favors items the player does not
 * already own. When roll_override >= 0, uses roll_override % total_weight
 * (deterministic for tests); otherwise rolls randomly.
 */
int hp_trial_pick_prize_vnum( const CHAR_DATA *ch, int roll_override )
{
    bool owned[HP_PRIZE_COUNT];
    int weights[HP_PRIZE_COUNT];
    int owned_count = 0;
    int total = 0;
    int roll, acc, i;

    for ( i = 0; i < HP_PRIZE_COUNT; i++ )
    {
        owned[i] = hp_trial_char_owns_vnum( ch, hp_prizes[i].vnum );
        if ( owned[i] )
            owned_count++;
    }

    for ( i = 0; i < HP_PRIZE_COUNT; i++ )
    {
        if ( owned_count > 0 && owned_count < HP_PRIZE_COUNT )
            weights[i] = owned[i]
                ? HP_PRIZE_OWNED_WEIGHT
                : hp_prizes[i].base_weight * HP_PRIZE_UNOWNED_MULT;
        else
            weights[i] = hp_prizes[i].base_weight;
        total += weights[i];
    }

    if ( total <= 0 )
        return hp_prizes[0].vnum;

    if ( roll_override >= 0 )
        roll = roll_override % total;
    else
        roll = number_range( 0, total - 1 );

    acc = 0;
    for ( i = 0; i < HP_PRIZE_COUNT; i++ )
    {
        acc += weights[i];
        if ( roll < acc )
            return hp_prizes[i].vnum;
    }
    return hp_prizes[HP_PRIZE_COUNT - 1].vnum;
}

static void hp_strip_envelopes_list( OBJ_DATA *list )
{
    OBJ_DATA *obj, *obj_next;

    for ( obj = list; obj != NULL; obj = obj_next )
    {
        obj_next = obj->next_content;
        if ( obj->contains != NULL )
            hp_strip_envelopes_list( obj->contains );
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_TRIAL_ENVELOPE )
            extract_obj( obj );
    }
}

static void hp_trial_strip_envelopes( CHAR_DATA *ch )
{
    if ( ch == NULL )
        return;
    hp_strip_envelopes_list( ch->carrying );
    if ( ch->in_room != NULL && ch->in_room->vnum == ROOM_VNUM_HP_TRIAL )
        hp_strip_envelopes_list( ch->in_room->contents );
}

static bool hp_trial_has_envelope( const CHAR_DATA *ch )
{
    if ( ch == NULL )
        return false;
    return obj_list_contains_vnum( ch->carrying, OBJ_VNUM_TRIAL_ENVELOPE );
}

static void hp_trial_send_owl( CHAR_DATA *ch )
{
    OBJ_INDEX_DATA *idx;
    OBJ_DATA *env;

    if ( !hp_trial_active( ch ) )
        return;

    if ( hp_trial_has_envelope( ch ) )
    {
        send_to_char(
            "You already hold the snowy owl's wax-sealed envelope.  "
            "Type {0BREAD ENVELOPE{00 to read its hint.\n\r", ch );
        return;
    }

    idx = get_obj_index( OBJ_VNUM_TRIAL_ENVELOPE );
    if ( idx == NULL )
    {
        bug( "hp_trial_send_owl: envelope vnum %d missing.", OBJ_VNUM_TRIAL_ENVELOPE );
        return;
    }

    env = create_object( idx, 0 );
    obj_to_char( env, ch );
    ch->pcdata->hp_trial_owl_sent = true;

    send_to_char(
        "\n\r{0FA snowy owl glides silently through the high arched window with a soft hoot,\n\r"
        "drops a wax-sealed parchment envelope right into your hands, and sweeps back\n\r"
        "into the starlit sky.{00\n\r"
        "(Type {0BREAD ENVELOPE{00 to break the wax seal and read its hint.)\n\r", ch );
}

static void hp_trial_show_stage( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    const HP_PUZZLE_DEF *pz = hp_current_puzzle( ch );

    if ( pz == NULL )
        return;

    snprintf( buf, sizeof(buf),
        "\n\r{0B=== Trial of Enchantments -- Stage %d of %d: %s ==={00\n\r"
        "%s\n\r\n\r"
        "Type {0BTRIAL ANSWER <reply>{00 to answer, {0BTRIAL HINT{00 to call the owl, "
        "or {0BTRIAL FORFEIT{00 to leave.\n\r",
        ch->pcdata->hp_trial_stage + 1,
        HP_TRIAL_STAGE_COUNT,
        pz->title,
        pz->prompt );
    send_to_char( buf, ch );
}

static ROOM_INDEX_DATA *hp_trial_return_room( const CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *room = NULL;

    if ( ch != NULL && !IS_NPC( ch ) && ch->pcdata != NULL
    &&   ch->pcdata->hp_trial_return_vnum > 0 )
        room = get_room_index( ch->pcdata->hp_trial_return_vnum );

    if ( room == NULL || room->vnum == ROOM_VNUM_HP_TRIAL )
        room = get_room_index( ROOM_VNUM_TEMPLE );

    return room;
}

static void hp_trial_clear_state( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC( ch ) || ch->pcdata == NULL )
        return;
    ch->pcdata->hp_trial_active      = false;
    ch->pcdata->hp_trial_stage       = 0;
    ch->pcdata->hp_trial_puzzle      = 0;
    ch->pcdata->hp_trial_misses      = 0;
    ch->pcdata->hp_trial_owl_sent    = false;
    ch->pcdata->hp_trial_return_vnum = 0;
}

static void hp_trial_return_by_hippogriff( CHAR_DATA *ch, const char *farewell )
{
    ROOM_INDEX_DATA *dest = hp_trial_return_room( ch );

    hp_trial_strip_envelopes( ch );
    hp_trial_clear_state( ch );

    if ( farewell != NULL && farewell[0] != '\0' )
        send_to_char( farewell, ch );

    if ( dest != NULL )
    {
        if ( ch->in_room != NULL )
            char_from_room( ch );
        char_to_room( ch, dest );
        act( "A majestic silver-feathered hippogriff glides down from above, sets $n gently on the ground, and soars away.",
             ch, NULL, NULL, TO_ROOM );
        do_look( ch, "auto" );
    }
}

static void hp_trial_realm_announce( const char *msg )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        if ( d->connected != CON_PLAYING || d->character == NULL )
            continue;
        if ( IS_SET( d->character->comm, COMM_QUIET ) )
            continue;
        send_to_char( msg, d->character );
    }
}

static void hp_trial_win( CHAR_DATA *ch )
{
    int vnum;
    OBJ_INDEX_DATA *pObjIndex;
    OBJ_DATA *prize = NULL;
    const char *prize_name = "a magical keepsake";
    char buf[MAX_STRING_LENGTH];
    char note[MAX_STRING_LENGTH];

    vnum = hp_trial_pick_prize_vnum( ch, -1 );
    pObjIndex = get_obj_index( vnum );
    if ( pObjIndex != NULL )
    {
        prize = create_object( pObjIndex, 0 );
        obj_to_char( prize, ch );
        prize_name = prize->short_descr != NULL ? prize->short_descr : prize_name;
    }
    else
    {
        bug( "hp_trial_win: missing prize vnum %d.", vnum );
    }

    snprintf( buf, sizeof(buf),
        "\n\r{0B*** The final ward dissolves in a shower of golden sparks! ***{00\n\r"
        "The enchanted alcove swings open and places {0F%s{00 into your hands!\n\r"
        "Outside the archway, the silver-feathered hippogriff bows proudly, sweeps\n\r"
        "you onto its back, and bears you safely home.\n\r\n\r",
        prize_name );

    hp_trial_return_by_hippogriff( ch, buf );
    save_char_obj( ch );

    snprintf( note, sizeof(note),
        "\n\r{0B[Trial of Enchantments]{00 %s conquered the Chamber of Enchantments and won %s!\n\r",
        ch->name, prize_name );
    hp_trial_realm_announce( note );

    snprintf( buf, sizeof(buf), "TRIAL: %s completed the Trial of Enchantments and won %s (#%d).",
              ch->name, prize_name, vnum );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
}

bool hp_trial_active( const CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC( ch ) && ch->pcdata != NULL
        && ch->pcdata->hp_trial_active;
}

bool hp_trial_refuses( CHAR_DATA *ch )
{
    if ( !hp_trial_active( ch ) )
        return false;
    send_to_char(
        "The Chamber of Enchantments holds you until the trial ends.  "
        "Use TRIAL ANSWER <reply>, or TRIAL FORFEIT (or TRIAL ESCAPE) to leave empty-handed.\n\r",
        ch );
    return true;
}

ROOM_INDEX_DATA *hp_trial_hold_room( CHAR_DATA *ch, ROOM_INDEX_DATA *to )
{
    ROOM_INDEX_DATA *chamber;

    if ( to == NULL || ch == NULL || IS_NPC( ch ) )
        return to;

    chamber = get_room_index( ROOM_VNUM_HP_TRIAL );
    if ( chamber == NULL )
        return to;

    /* Nobody outside a trial is left in the chamber: a mortal saved there
       by a crash or a lost link comes back to the Temple. */
    if ( !hp_trial_active( ch ) )
    {
        if ( to == chamber && !IS_IMMORTAL( ch ) )
        {
            ROOM_INDEX_DATA *temple = get_room_index( ROOM_VNUM_TEMPLE );

            return temple != NULL ? temple : to;
        }
        return to;
    }

    return to == chamber ? to : chamber;
}

void hp_trial_on_quit( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *dest;
    char buf[MAX_INPUT_LENGTH];

    if ( !hp_trial_active( ch ) )
        return;

    dest = hp_trial_return_room( ch );
    hp_trial_strip_envelopes( ch );
    hp_trial_clear_state( ch );

    if ( dest != NULL && ch->in_room != dest )
    {
        if ( ch->in_room != NULL )
            char_from_room( ch );
        char_to_room( ch, dest );
    }

    snprintf( buf, sizeof(buf), "TRIAL: %s quit mid-trial and was returned to room %d.",
              ch->name, dest != NULL ? dest->vnum : ROOM_VNUM_TEMPLE );
    log_string( buf );
}

static bool hp_show_envelope_hint( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    const HP_PUZZLE_DEF *pz = hp_current_puzzle( ch );

    if ( pz == NULL )
    {
        send_to_char( "The ink on the parchment has faded away.\n\r", ch );
        return true;
    }

    if ( !IS_NPC( ch ) && ch->pcdata != NULL && ch->pcdata->screenreader )
    {
        snprintf( buf, sizeof(buf),
            "You break the crimson wax seal on the owl's parchment envelope.\n\r"
            "Hint for Stage %d (%s):\n\r"
            "%s\n\r",
            ch->pcdata->hp_trial_stage + 1,
            pz->title,
            pz->owl_hint );
    }
    else
    {
        snprintf( buf, sizeof(buf),
            "{07You break the crimson wax seal and unfold the snowy owl's letter:{00\n\r"
            "{0B+------------------------------------------------------------+{00\n\r"
            "  {0FStage %d Hint -- %s{00\n\r"
            "%s\n\r"
            "{0B+------------------------------------------------------------+{00\n\r",
            ch->pcdata->hp_trial_stage + 1,
            pz->title,
            pz->owl_hint );
    }
    send_to_char( buf, ch );
    return true;
}

bool hp_trial_envelope_look( CHAR_DATA *ch, const char *arg )
{
    char line[MAX_INPUT_LENGTH];
    char word[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;

    if ( ch == NULL || arg == NULL || arg[0] == '\0' )
        return false;

    toc_strlcpy( line, arg, sizeof(line) );
    one_argument( line, word );
    if ( word[0] == '\0' )
        return false;

    obj = get_obj_here( ch, word );
    if ( obj == NULL || obj->pIndexData == NULL
    ||   obj->pIndexData->vnum != OBJ_VNUM_TRIAL_ENVELOPE )
        return false;

    return hp_show_envelope_hint( ch );
}

static void hp_trial_start_for( CHAR_DATA *staff, CHAR_DATA *victim )
{
    ROOM_INDEX_DATA *chamber;
    int pool;
    char buf[MAX_STRING_LENGTH];

    chamber = get_room_index( ROOM_VNUM_HP_TRIAL );
    if ( chamber == NULL )
    {
        send_to_char( "The Chamber of Enchantments (room #71) is missing.\n\r", staff );
        return;
    }

    if ( victim == NULL || IS_NPC( victim ) || victim->pcdata == NULL )
    {
        send_to_char( "Only online players can be summoned to the Trial of Enchantments.\n\r", staff );
        return;
    }

    if ( is_jailed( victim ) )
    {
        send_to_char( "That player is currently serving a jail sentence.\n\r", staff );
        return;
    }

    if ( victim->fighting != NULL )
    {
        send_to_char( "Wait until they finish fighting before summoning them to the trial.\n\r", staff );
        return;
    }

    if ( hp_trial_active( victim ) )
    {
        send_to_char( "That player is already taking the Trial of Enchantments.\n\r", staff );
        return;
    }

    hp_trial_strip_envelopes( victim );
    victim->pcdata->hp_trial_return_vnum =
        ( victim->in_room != NULL && victim->in_room->vnum != ROOM_VNUM_HP_TRIAL )
            ? victim->in_room->vnum
            : ROOM_VNUM_TEMPLE;
    victim->pcdata->hp_trial_active   = true;
    victim->pcdata->hp_trial_stage    = HP_TRIAL_STAGE_RIDDLE;
    pool = hp_stage_pool_size( HP_TRIAL_STAGE_RIDDLE );
    victim->pcdata->hp_trial_puzzle   = (sh_int)( pool > 0 ? number_range( 0, pool - 1 ) : 0 );
    victim->pcdata->hp_trial_misses   = 0;
    victim->pcdata->hp_trial_owl_sent = false;

    act( "{0FA majestic silver-feathered hippogriff swoops down out of the sky, sweeps $n onto its broad back, and soars away into the clouds!{00",
         victim, NULL, NULL, TO_ROOM );

    if ( victim->in_room != NULL )
        char_from_room( victim );
    char_to_room( victim, chamber );

    send_to_char(
        "\n\r{0FA majestic silver-feathered hippogriff swoops down before you, bows its proud\n\r"
        "beak, and sweeps you onto its broad feathered back!  The night wind rushes\n\r"
        "past as you soar through starlit clouds to a hidden tower chamber...{00\n\r\n\r",
        victim );

    do_look( victim, "auto" );
    hp_trial_show_stage( victim );

    snprintf( buf, sizeof(buf),
        "Summoned %s to the Trial of Enchantments (return room #%d).\n\r",
        victim->name, victim->pcdata->hp_trial_return_vnum );
    send_to_char( buf, staff );

    snprintf( buf, sizeof(buf), "TRIAL: %s summoned %s to the Trial of Enchantments.",
              staff->name, victim->name );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
}

static void hp_trial_cancel_for( CHAR_DATA *staff, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];

    if ( victim == NULL || !hp_trial_active( victim ) )
    {
        send_to_char( "That player is not currently in the Trial of Enchantments.\n\r", staff );
        return;
    }

    hp_trial_return_by_hippogriff( victim,
        "\n\r{0FAn immortal calls off the trial.  The silver-feathered hippogriff glides\n\r"
        "through the archway and carries you safely back where you began.{00\n\r\n\r" );

    snprintf( buf, sizeof(buf), "Ended %s's Trial of Enchantments and returned them.\n\r",
              victim->name );
    send_to_char( buf, staff );

    snprintf( buf, sizeof(buf), "TRIAL: %s cancelled %s's Trial of Enchantments.",
              staff->name, victim->name );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
}

static void hp_trial_list_active( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;
    char buf[MAX_STRING_LENGTH];
    int count = 0;

    FOR_EACH_CHARACTER( iter, wch )
    {
        if ( !hp_trial_active( wch ) )
            continue;
        if ( count == 0 )
            send_to_char( "Active Trials of Enchantments:\n\r", ch );
        snprintf( buf, sizeof(buf), "  %-16s  Stage %d/%d  (misses: %d, return room #%d)\n\r",
                  wch->name,
                  wch->pcdata->hp_trial_stage + 1,
                  HP_TRIAL_STAGE_COUNT,
                  wch->pcdata->hp_trial_misses,
                  wch->pcdata->hp_trial_return_vnum );
        send_to_char( buf, ch );
        count++;
    }

    if ( count == 0 )
        send_to_char( "No players are currently in the Trial of Enchantments.\n\r", ch );
}

static void hp_trial_handle_answer( CHAR_DATA *ch, const char *reply )
{
    const HP_PUZZLE_DEF *pz = hp_current_puzzle( ch );

    if ( pz == NULL )
        return;

    if ( reply == NULL || reply[0] == '\0' )
    {
        send_to_char( "Answer what?  Use: TRIAL ANSWER <your reply>\n\r", ch );
        return;
    }

    if ( hp_answer_matches( pz, reply ) )
    {
        hp_trial_strip_envelopes( ch );

        if ( ch->pcdata->hp_trial_stage == HP_TRIAL_STAGE_RIDDLE )
        {
            int pool = hp_stage_pool_size( HP_TRIAL_STAGE_POTIONS );

            send_to_char(
                "\n\r{0BThe gilt portrait beams with approval!  \"Well spoken, clever traveler!\"\n\r"
                "With a soft click, the spotlight shifts to the oak table and its five crystal vials.{00\n\r",
                ch );
            ch->pcdata->hp_trial_stage    = HP_TRIAL_STAGE_POTIONS;
            ch->pcdata->hp_trial_puzzle   = (sh_int)( pool > 0 ? number_range( 0, pool - 1 ) : 0 );
            ch->pcdata->hp_trial_misses   = 0;
            ch->pcdata->hp_trial_owl_sent = false;
            hp_trial_show_stage( ch );
        }
        else if ( ch->pcdata->hp_trial_stage == HP_TRIAL_STAGE_POTIONS )
        {
            int pool = hp_stage_pool_size( HP_TRIAL_STAGE_SPELL );

            send_to_char(
                "\n\r{0BYou unstopper the crystal vial and take a sip -- cool silver fire courses\n\r"
                "through your veins as the flames ahead part!  Only the final ward remains.{00\n\r",
                ch );
            ch->pcdata->hp_trial_stage    = HP_TRIAL_STAGE_SPELL;
            ch->pcdata->hp_trial_puzzle   = (sh_int)( pool > 0 ? number_range( 0, pool - 1 ) : 0 );
            ch->pcdata->hp_trial_misses   = 0;
            ch->pcdata->hp_trial_owl_sent = false;
            hp_trial_show_stage( ch );
        }
        else
        {
            hp_trial_win( ch );
        }
        return;
    }

    ch->pcdata->hp_trial_misses++;

    if ( ch->pcdata->hp_trial_stage == HP_TRIAL_STAGE_RIDDLE )
        send_to_char(
            "The portrait shakes its painted head.  \"Not quite -- think carefully and try again.\"\n\r",
            ch );
    else if ( ch->pcdata->hp_trial_stage == HP_TRIAL_STAGE_POTIONS )
        send_to_char(
            "A wisp of sour smoke curls from that vial -- better not drink it!  Re-read the clues and try again.\n\r",
            ch );
    else
        send_to_char(
            "Your spell fizzles in harmless sparks against the ward.  Try another incantation!\n\r",
            ch );

    if ( ch->pcdata->hp_trial_misses >= 2 && !ch->pcdata->hp_trial_owl_sent )
        hp_trial_send_owl( ch );
    else if ( !hp_trial_has_envelope( ch ) )
        send_to_char( "(Type TRIAL HINT for an owl-delivered hint, or TRIAL FORFEIT to leave.)\n\r", ch );
    else
        send_to_char( "(Remember: type READ ENVELOPE for the snowy owl's hint, or TRIAL FORFEIT to leave.)\n\r", ch );
}

void do_trial( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char *rest;

    if ( IS_NPC( ch ) || ch->pcdata == NULL )
        return;

    rest = one_argument( argument, arg1 );

    /* Player currently taking the Trial of Enchantments */
    if ( hp_trial_active( ch ) )
    {
        if ( arg1[0] == '\0' || !str_cmp( arg1, "show" ) || !str_cmp( arg1, "status" ) )
        {
            hp_trial_show_stage( ch );
            return;
        }

        if ( !str_cmp( arg1, "forfeit" ) || !str_cmp( arg1, "giveup" )
        ||   !str_cmp( arg1, "escape" )  || !str_cmp( arg1, "leave" )
        ||   !str_cmp( arg1, "quit" )    || !str_cmp( arg1, "exit" )
        ||   ( !str_cmp( arg1, "give" ) && !str_cmp( rest, "up" ) ) )
        {
            char buf[MAX_INPUT_LENGTH];

            hp_trial_return_by_hippogriff( ch,
                "\n\r{0FYou decide to leave the Chamber of Enchantments empty-handed.\n\r"
                "The silver-feathered hippogriff glides through the archway, sweeps you onto\n\r"
                "its back, and returns you safely where you began.{00\n\r\n\r" );

            snprintf( buf, sizeof(buf), "TRIAL: %s forfeited the Trial of Enchantments.", ch->name );
            log_string( buf );
            wizinfo( buf, LEVEL_IMMORTAL );
            return;
        }

        if ( !str_cmp( arg1, "hint" ) || !str_cmp( arg1, "owl" ) )
        {
            hp_trial_send_owl( ch );
            return;
        }

        if ( !str_cmp( arg1, "answer" ) || !str_cmp( arg1, "a" ) )
        {
            hp_trial_handle_answer( ch, rest );
            return;
        }

        /* Allow staff who summoned themselves to cancel cleanly too. */
        if ( IS_IMMORTAL( ch ) && !str_cmp( arg1, "cancel" ) )
        {
            hp_trial_cancel_for( ch, ch );
            return;
        }

        /* Shorthand: `trial <answer>` directly submits the answer. */
        hp_trial_handle_answer( ch, argument );
        return;
    }

    /* Not currently in a trial: staff controls */
    if ( !IS_IMMORTAL( ch ) )
    {
        send_to_char(
            "You are not currently in the Trial of Enchantments.  "
            "Only an Immortal can summon a player to the Chamber of Enchantments.\n\r",
            ch );
        return;
    }

    if ( arg1[0] == '\0' )
    {
        send_to_char(
            "Usage:\n\r"
            "  trial <player>          - summon a player by hippogriff to the Chamber of Enchantments\n\r"
            "  trial <player> cancel   - end their trial and return them safely\n\r"
            "  trial status            - list players currently taking the trial\n\r",
            ch );
        return;
    }

    if ( !str_cmp( arg1, "status" ) || !str_cmp( arg1, "list" ) )
    {
        hp_trial_list_active( ch );
        return;
    }

    if ( !str_cmp( arg1, "cancel" ) )
    {
        CHAR_DATA *victim;

        one_argument( rest, arg2 );
        if ( arg2[0] == '\0' )
        {
            send_to_char( "Cancel whose trial?\n\r", ch );
            return;
        }
        victim = get_char_world( ch, arg2 );
        hp_trial_cancel_for( ch, victim );
        return;
    }

    if ( !str_cmp( arg1, "start" ) )
    {
        CHAR_DATA *victim;

        one_argument( rest, arg2 );
        if ( arg2[0] == '\0' )
        {
            send_to_char( "Summon whom to the Trial of Enchantments?\n\r", ch );
            return;
        }
        victim = get_char_world( ch, arg2 );
        hp_trial_start_for( ch, victim );
        return;
    }

    {
        CHAR_DATA *victim = get_char_world( ch, arg1 );

        one_argument( rest, arg2 );
        if ( arg2[0] != '\0' && !str_cmp( arg2, "cancel" ) )
        {
            hp_trial_cancel_for( ch, victim );
            return;
        }
        hp_trial_start_for( ch, victim );
    }
}

/* ------------------------------------------------------------------
 * Prize wands: unlimited uses, each use starts a long cooldown.
 * ------------------------------------------------------------------ */

typedef struct hp_wand_def
{
    int         vnum;
    int         cooldown;       /* seconds */
    bool        targets_item;   /* identify: an item, not a person */
    const char *spells[3];
    const char *incantation;
} HP_WAND_DEF;

static const HP_WAND_DEF hp_wands[] =
{
    { OBJ_VNUM_WAND_HOLLY,    HP_WAND_COOLDOWN_HOLLY,    true,
      { "identify", NULL, NULL },                 "Revelio!" },
    { OBJ_VNUM_WAND_WILLOW,   HP_WAND_COOLDOWN_WILLOW,   false,
      { "fly", "detect invis", "pass door" },     "Vola Revelatus!" },
    { OBJ_VNUM_WAND_VINEWOOD, HP_WAND_COOLDOWN_VINEWOOD, false,
      { "sanctuary", NULL, NULL },                "Protego!" },
    { OBJ_VNUM_WAND_ELDER,    HP_WAND_COOLDOWN_ELDER,    false,
      { "heal", "sanctuary", "haste" },           "Vulnera Sanentur!" }
};

#define HP_WAND_COUNT ( (int)( sizeof(hp_wands) / sizeof(hp_wands[0]) ) )

static const HP_WAND_DEF *hp_wand_def( const OBJ_DATA *obj )
{
    int i;

    if ( obj == NULL || obj->pIndexData == NULL || obj->item_type != ITEM_WAND )
        return NULL;
    for ( i = 0; i < HP_WAND_COUNT; i++ )
        if ( hp_wands[i].vnum == obj->pIndexData->vnum )
            return &hp_wands[i];
    return NULL;
}

bool hp_wand_is_prize( const OBJ_DATA *obj )
{
    return hp_wand_def( obj ) != NULL;
}

/* Seconds until the wand is ready; 0 when it is ready now. */
int hp_wand_cooldown_left( const OBJ_DATA *obj )
{
    long left;

    if ( !hp_wand_is_prize( obj ) )
        return 0;
    left = (long) obj->value[4] - (long) current_time;
    if ( left <= 0 )
        return 0;
    /* A ready-time far past any cooldown (a clock change) is forgiven. */
    if ( left > 24L * 60 * 60 )
        return 0;
    return (int) left;
}

static void hp_wand_span( int secs, char *buf, size_t size );
static bool hp_elder_curse( CHAR_DATA *ch, OBJ_DATA *wand, char *arg );
static void hp_wand_span( int secs, char *buf, size_t size )
{
    int mins = ( secs + 59 ) / 60;

    if ( mins >= 24 * 60 )
        snprintf( buf, size, "%dd %dh %02dm", mins / ( 24 * 60 ),
                  ( mins / 60 ) % 24, mins % 60 );
    else if ( mins >= 60 )
        snprintf( buf, size, "%dh %02dm", mins / 60, mins % 60 );
    else
        snprintf( buf, size, "%dm", mins );
}

/* ------------------------------------------------------------------
 * The Elder Wand's secret (no hint anywhere, like the Marauder's Map):
 * say the Killing Curse with the wand carried and it glows green; the
 * next ZAP kills what it is pointed at outright, then the curse sleeps
 * for a week. Never players, immortals, Hyrule's bosses, the divinely
 * warded or a world event's boss. The curse's ready-time lives in
 * value[1]; the glow is ITEM_GLOW, so both survive a save.
 * ------------------------------------------------------------------ */

int hp_elder_curse_left( const OBJ_DATA *obj )
{
    long left;

    if ( obj == NULL || obj->pIndexData == NULL
    ||   obj->pIndexData->vnum != OBJ_VNUM_WAND_ELDER )
        return 0;
    left = (long) obj->value[1] - (long) current_time;
    if ( left <= 0 || left > (long) HP_ELDER_CURSE_COOLDOWN + 24L * 60 * 60 )
        return 0;
    return (int) left;
}

static void hp_curse_normalize( const char *src, char *dst, size_t size )
{
    size_t out = 0;

    while ( src != NULL && *src != '\0' && out + 1 < size )
    {
        unsigned char c = (unsigned char) *src++;

        if ( isalpha( c ) )
            dst[out++] = (char) tolower( c );
    }
    dst[out] = '\0';
}

void hp_elder_wand_say( CHAR_DATA *ch, const char *said )
{
    char norm[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
    OBJ_DATA *wand = NULL;

    if ( ch == NULL || IS_NPC( ch ) || said == NULL )
        return;
    hp_curse_normalize( said, norm, sizeof(norm) );
    if ( strcmp( norm, "avadakedavra" ) != 0 )
        return;

    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        if ( obj->pIndexData != NULL && obj->pIndexData->vnum == OBJ_VNUM_WAND_ELDER )
        {
            wand = obj;
            break;
        }
    if ( wand == NULL )
        return;

    if ( IS_OBJ_STAT( wand, ITEM_GLOW ) )
    {
        act( "{0A$p already burns with a sickly green light.{00", ch, wand, NULL, TO_CHAR );
        return;
    }
    if ( hp_elder_curse_left( wand ) > 0 )
    {
        act( "$p stays cold and silent in your grasp.", ch, wand, NULL, TO_CHAR );
        return;
    }

    SET_BIT( wand->extra_flags, ITEM_GLOW );
    act( "{0AA sickly green glow kindles along $p, and the air grows deathly still.{00",
         ch, wand, NULL, TO_CHAR );
    act( "{0AA sickly green glow kindles along $p in $n's possession.{00",
         ch, wand, NULL, TO_ROOM );
}

static bool hp_curse_refuses( CHAR_DATA *victim )
{
    int level;

    if ( !IS_NPC( victim ) || IS_IMMORTAL( victim ) || victim->level >= LEVEL_IMMORTAL )
        return true;
    if ( is_divinely_warded( victim ) || victim == event_boss_mob )
        return true;
    if ( hyrule_defies_instant_death( victim ) )
        return true;
    for ( level = 1; level <= 9; level++ )
    {
        const HYRULE_DUNGEON_GATE *gate = hyrule_dungeon_gate( level );

        if ( victim->pIndexData != NULL
        &&   victim->pIndexData->vnum == hyrule_guardian_vnum( level ) )
            return true;
        if ( gate != NULL && victim->in_room != NULL
        &&   victim->in_room->vnum == gate->boss_room )
            return true;
    }
    return false;
}

static bool hp_elder_curse( CHAR_DATA *ch, OBJ_DATA *wand, char *arg )
{
    CHAR_DATA *victim;
    char buf[MAX_STRING_LENGTH];

    if ( arg[0] == '\0' )
        victim = ch->fighting;
    else
        victim = get_char_room( ch, arg );

    if ( victim == NULL )
    {
        send_to_char( arg[0] == '\0' ? "Zap whom?\n\r" : "They aren't here.\n\r", ch );
        return true;
    }
    if ( victim == ch )
    {
        act( "The green light in $p recoils from its master.", ch, wand, NULL, TO_CHAR );
        return true;
    }
    if ( hp_curse_refuses( victim ) )
    {
        REMOVE_BIT( wand->extra_flags, ITEM_GLOW );
        wand->value[1] = (int) ( current_time + HP_ELDER_CURSE_COOLDOWN );
        WAIT_STATE( ch, PULSE_VIOLENCE );

        act( "{0AYou level $p at $N and unleash a blinding jet of green light -- but it rebounds violently off $N and strikes YOU dead!{00",
             ch, wand, victim, TO_CHAR );
        act( "{0A$n levels $p at you in a blinding flash of green light, but the curse rebounds and strikes $m dead!{00",
             ch, wand, victim, TO_VICT );
        act( "{0A$n levels $p at $N in a blinding flash of green light, but the curse rebounds and strikes $n dead!{00",
             ch, wand, victim, TO_NOTVICT );
        act( "$n is DEAD!!", ch, NULL, NULL, TO_ROOM );
        send_to_char( "You have been KILLED!!\n\r\n\r", ch );

        snprintf( buf, sizeof(buf),
                  "%s's Elder Wand curse rebounded off %s and killed %s! [Room: %d]",
                  ch->name,
                  IS_NPC( victim ) && victim->short_descr != NULL ? victim->short_descr : victim->name,
                  ch->name,
                  ch->in_room != NULL ? ch->in_room->vnum : 0 );
        wizinfo( buf, LEVEL_IMMORTAL );
        log_string( buf );

        ch->hit  = 1;
        ch->mana = 1;
        ch->move = 1;
        raw_kill( ch, ch );
        return true;
    }
    if ( is_safe( ch, victim ) || hero_item_spell_refuses( ch, wand ) )
        return true;

    REMOVE_BIT( wand->extra_flags, ITEM_GLOW );
    wand->value[1] = (int) ( current_time + HP_ELDER_CURSE_COOLDOWN );
    WAIT_STATE( ch, PULSE_VIOLENCE );

    act( "{0AYou level $p at $N.  A jet of blinding green light bursts from its tip!{00",
         ch, wand, victim, TO_CHAR );
    act( "{0A$n levels $p at you, and a jet of blinding green light is the last thing you see.{00",
         ch, wand, victim, TO_VICT );
    act( "{0A$n levels $p at $N, and a jet of blinding green light strikes $M down.{00",
         ch, wand, victim, TO_NOTVICT );

    snprintf( buf, sizeof(buf), "%s used the Elder Wand's curse on %s. [Room: %d]",
              ch->name, victim->short_descr != NULL ? victim->short_descr : "something",
              ch->in_room != NULL ? ch->in_room->vnum : 0 );
    wizinfo( buf, LEVEL_IMMORTAL );
    log_string( buf );

    instant_kill_finish( ch, victim );
    return true;
}

bool hp_wand_zap( CHAR_DATA *ch, char *arg )
{
    OBJ_DATA *wand;
    const HP_WAND_DEF *def;
    CHAR_DATA *victim = NULL;
    OBJ_DATA *obj = NULL;
    ROOM_INDEX_DATA *room;
    char buf[MAX_STRING_LENGTH];
    int left, i;

    if ( ch == NULL || ( wand = get_eq_char( ch, WEAR_HOLD ) ) == NULL
    ||   ( def = hp_wand_def( wand ) ) == NULL )
        return false;

    /* Awakened by its secret words, the Elder Wand casts its curse. */
    if ( def->vnum == OBJ_VNUM_WAND_ELDER && IS_OBJ_STAT( wand, ITEM_GLOW ) )
        return hp_elder_curse( ch, wand, arg );

    if ( ( left = hp_wand_cooldown_left( wand ) ) > 0 )
    {
        char span[32];

        hp_wand_span( left, span, sizeof(span) );
        snprintf( buf, sizeof(buf),
            "%s is still gathering its magic; it will be ready in %s.\n\r",
            wand->short_descr, span );
        buf[0] = (char) UPPER( buf[0] );
        send_to_char( buf, ch );
        return true;
    }

    if ( def->targets_item )
    {
        if ( arg[0] == '\0' )
        {
            send_to_char( "Zap which item?  (ZAP <item> reveals what it is.)\n\r", ch );
            return true;
        }
        if ( ( obj = get_obj_carry( ch, arg ) ) == NULL
        &&   ( obj = get_obj_here( ch, arg ) ) == NULL )
        {
            send_to_char( "You can't find it.\n\r", ch );
            return true;
        }
        if ( obj == wand )
        {
            send_to_char( "You cannot zap a wand with itself.\n\r", ch );
            return true;
        }
    }
    else if ( arg[0] == '\0' || !str_cmp( arg, "self" ) || !str_cmp( arg, "me" ) )
        victim = ch;
    else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return true;
    }

    if ( hero_item_spell_refuses( ch, wand ) )
        return true;

    WAIT_STATE( ch, PULSE_VIOLENCE );
    room = ch->in_room;

    snprintf( buf, sizeof(buf), "You raise $p and cry, \"%s\"", def->incantation );
    act( buf, ch, wand, NULL, TO_CHAR );
    snprintf( buf, sizeof(buf), "$n raises $p and cries, \"%s\"", def->incantation );
    act( buf, ch, wand, NULL, TO_ROOM );

    /* The cooldown starts before any spell, so nothing a spell does to
       its caster can leave the wand ready for a second go. */
    wand->value[4] = (int) ( current_time + def->cooldown );

    for ( i = 0; i < 3; i++ )
    {
        int sn;

        if ( def->spells[i] == NULL )
            continue;
        if ( ( sn = skill_lookup( def->spells[i] ) ) <= 0 )
        {
            bug( "hp_wand_zap: unknown spell for wand %d.", def->vnum );
            continue;
        }
        obj_cast_spell( sn, HP_WAND_CAST_LEVEL, ch, victim, obj );
        if ( ch->in_room != room || get_eq_char( ch, WEAR_HOLD ) != wand )
            return true;
        if ( victim != NULL && victim != ch && victim->in_room != room )
            break;
    }

    {
        char span[32];

        hp_wand_span( def->cooldown, span, sizeof(span) );
        snprintf( buf, sizeof(buf), "The glow fades from $p; it will be ready again in %s.", span );
        act( buf, ch, wand, NULL, TO_CHAR );
    }
    return true;
}
