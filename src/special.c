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
#endif
 
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "magic.h"
#include "interp.h"
 
 
 
 
 
/*
 * The following special functions are available for mobiles.
 */
DECLARE_DO_FUN  (do_wake                        );
 
DECLARE_SPEC_FUN(       spec_breath_any         );
DECLARE_SPEC_FUN(       spec_breath_acid        );
DECLARE_SPEC_FUN(       spec_breath_dispel      );
DECLARE_SPEC_FUN(       spec_breath_fire        );
DECLARE_SPEC_FUN(       spec_breath_frost       );
DECLARE_SPEC_FUN(       spec_breath_gas         );
DECLARE_SPEC_FUN(       spec_breath_lightning   );
DECLARE_SPEC_FUN(       spec_dominion_ward      );
DECLARE_SPEC_FUN(       spec_ganon              );
DECLARE_SPEC_FUN(       spec_hyrule_guardian    );
DECLARE_SPEC_FUN(       spec_hyrule_patra       );
DECLARE_SPEC_FUN(       spec_hyrule_fairy       );
DECLARE_SPEC_FUN(       spec_training_dummy     );
DECLARE_SPEC_FUN(       spec_dungeon_herald     );   /* dungeon_herald.c */
DECLARE_SPEC_FUN(       spec_cast_adept         );
DECLARE_SPEC_FUN(       spec_cast_cleric        );
DECLARE_SPEC_FUN(       spec_cast_judge         );
DECLARE_SPEC_FUN(       spec_cast_mage          );
DECLARE_SPEC_FUN(       spec_cast_undead        );
DECLARE_SPEC_FUN(       spec_cast_necro         );
DECLARE_SPEC_FUN(       spec_executioner        );
DECLARE_SPEC_FUN(       spec_fido               );
DECLARE_SPEC_FUN(       spec_guard              );
DECLARE_SPEC_FUN(       spec_janitor            );
DECLARE_SPEC_FUN(       spec_mayor              );
DECLARE_SPEC_FUN(       spec_poison             );
DECLARE_SPEC_FUN(       spec_thief              );
DECLARE_SPEC_FUN(       spec_guild_guard        );
DECLARE_SPEC_FUN(       spec_guild_clerk        );
DECLARE_SPEC_FUN(       spec_castle_guard       );
DECLARE_SPEC_FUN(       spec_castle_guard_agg   );
DECLARE_SPEC_FUN(       spec_pet_shop_owner     );
DECLARE_SPEC_FUN(       spec_pawn_shop_owner    );
DECLARE_SPEC_FUN(       spec_psionic            );
DECLARE_SPEC_FUN(       spec_xp_converter       );
DECLARE_SPEC_FUN(       spec_club_bouncer       );
DECLARE_SPEC_FUN(       spec_club_clerk         );
DECLARE_SPEC_FUN(       spec_club_bartender     );
DECLARE_SPEC_FUN(       spec_club_dj            );
DECLARE_SPEC_FUN(       spec_paramedic          );
DECLARE_SPEC_FUN(       spec_quest_master       );
DECLARE_SPEC_FUN(       spec_monk               );
DECLARE_SPEC_FUN(       spec_oracle             );
DECLARE_SPEC_FUN(       spec_banker             );

struct quest_type
{
  int    quest_item;
  char * quest_clue;
};
 
const struct quest_type quest_table [] =
{
  {8002, "Get the organ of great health from Bert's little buddy.\n\r"},
  {2327, "Retrieve the item for which one step taken equals ten steps made.\n\r"},
  {9587, "Retrieve the object used in a game where the target a steel spike.\n\r"},
  {8729, "Retrieve the mantle of reverie from she who transcribes.\n\r"},
  {9305, "You don't need to decapitate me, but you do need my head.\n\r"},
  {100,  "Male/Female/Neuter, I come in many flavors.\n\r"},
  {29043, "Bring the band of liquid that circles the organ of touch whilst quenching one's thirst.\n\r"},
  {11020, "Gravestone is a naughty boy and needs a beating.. bring an appropriate object.\n\r"},
  {6517, "Find the stone that all girls want, but don't have the time to wait for.\n\r"},
  {8714,  "You might need this if your fishing on the River of Wonders.\n\r"},
  {1804, "Find this breezy shield on she who's calmness could charm you.\n\r"},
  {7221, "Roses are red, violets are blue, I'm a shield to protect you.\n\r"},
  {11008, "Return to me a stone that can be found in veins.\n\r"},
  {2004, "Bring to me the weapon that will neutralize your foes.\n\r"},
  {13269, "I am a vegetable, but do not eat me, as I am best used as a weapon.\n\r"},
  {1522,  "Monkey see, monkey do, they slipped on one and so can you.\n\r"},
  {28006, "Retrieve for me a jar that is sticky and smells really bad.\n\r"},
  {312,   "You many not be able to read this item, but the protective druids can.\n\r"},
  {6516,  "This key is MINE!! Bring it to me now!!!.\n\r"},
  {1803,  "Return to me this axe of flame, wielded by a snowy white dame.\n\r"},
  {17123, "Blow in a pipe, squeeze on a bag, and soon the whine will start to drag.\n\r"},
  {310,   "Pass the ancient monoliths to find this strange scroll.\n\r"},
  {5005,  "Retrieve the bone from a pile of bones.\n\r"},
  {2902,  "While some might think it disgusting to drink from, ewe have no choice.\n\r"},
  {7200,  "Retrieve this black and purple rod from he with the 4 tentacles.\n\r"},
  {5022,  "Only she of brass can decipher this.\n\r"},
  {8307,  "Retrieve the disgusting, smelly liquid from the swamp.\n\r"},
  {9206,  "Wear this on your head and you may feel a bit more than a draft.\n\r"},
  {6649,  "Ever see a bear bounce? The one with this object can.\n\r"},
  {12001, "When this capital object is used on people, they need to find new employment.\n\r"},
  {9311,  "Retrieve the object worn only by a stellar semi-virgin.\n\r"},
  {8904,  "When popped, these items are favored by movie lovers.\n\r"},
  {2107,  "Retrieve the footwear favored by ladies of the evening.\n\r"},
  {5226,  "This key had to have been made from a pachyderm's tooth.\n\r"}, 
  {1344,  "This ring will oft times assist in crossing bodies of water.\n\r"},
  {914,   "Bring me some young raisins.\n\r"},
  {1337,  "Find the altared heart encased in medal.\n\r"},
  {1342,  "This object will help you blend in.\n\r"},
  {2309,  "This weapon guards against the coming of dawn.\n\r"},
  {2314,  "This weapon guards against the coming of night.\n\r"},
  {13003, "Find the staff whose bladed head is ornamented with a gem.\n\r"},
  {5300,  "This collar can be found on a very strange pet.\n\r"},
  {4000,  "This ring of two colors has been known to make knees weak.\n\r"},
  {15010, "You'd have to be pretty strong to lift these bells.\n\r"},
  {2202,  "This weapon is forged from the tooth of a large animal.\n\r"},
  {6507,  "You can find these long black items lying on the ground.\n\r"},
  {1306,  "This type of food, often served as an appetizer at parties, is also quite appealing to carnivores.\n\r"},
  {1502,  "This object always returns to it's wielder.\n\r"},
  {8903,  "This powder is often know for it's ability to make you sneeze.\n\r"},
  {6106,  "This stool is edible and will not poison you.\n\r"},
  {11016, "Find the one with many legs who wears the hand of music.\n\r"},
  {7513,  "Bring me the flaming stone from the dragon.\n\r"},
  {29024, "Retrieve the ring of many colors worn by a visitor.\n\r"},
  {19106, "Return to me the fruit that banished the Garden of Eden.\n\r"},
  {13259, "Bring to me the forbidden fruit.\n\r"},
  {15047, "Bring to me the message that should have arrived a loooong time ago.\n\r"},
  {9226,  "Retrieve the weapon that burns blue.\n\r"},
  {2011,  "Bring to me armor that will defend you.\n\r"},
  {6114,  "Bring to me all that a brownie has to give.\n\r"},
  {29029, "Bring to me the item that makes children feel secure in the night.\n\r"},
  {1333,  "Without this, Cyclops would be just another empty face.\n\r"},
  {9107,  "To stir the cauldron, one must have the proper tool for the job.\n\r"},
  {9301,  "You won't find this tail on an animal, nor on the lips of a story teller.\n\r"},
  {12000, "Find the object which contains a fluid that tickles the palate.\n\r"},
  {5030,  "The 'Eye of the Tiger!'\n\r"},
  {10041, "To go to a dance, one must wear the right clothing, especially if female.\n\r"},
  {1509,  "Objects of this type were often traded with American Indians.\n\r"},
  {15055, "Bring to me that which is nothing.\n\r"},
  {8902,  "A container cooks should never be without.\n\r"},
  {6000,  "Often useful in chopping down trees.\n\r"},
  {1802,  "It's dragon owner thinks it great for starting fires!\n\r"},
  {29018, "Long of leg, short of sight, and just about as black as night\n\r"},
  {11025, "Find the pile of junk and return to me the silver within it.\n\r"},
  {7524,  "Bring to me the symbol that holds at bay those of the lower planes.\n\r"},
  {29049, "Star light, Star bright, first star I see tonight...\n\r"},
  {5011,  "To climb, having this object might be helpful.\n\r"},
  {9322,  "It conceals the power of the universe, and is worn by the master of it.\n\r"},

  /* add aracnos item here */
  /* try and come up with one for 'a rope' 5011 in eastern.are */
  /* add a shovel or a pick */
  /* this object might help you see things you otherwise couldn't, spectacles/glasses, mahn-tor/htower/smurf */

 
    /*
     * End of list.
     */
  { 0, ""  }
};

static int hero_quest_table_count( void )
{
  return (int)(sizeof(quest_table) / sizeof(quest_table[0])) - 1;
}

static int hero_quest_index_for_item( int item_vnum )
{
  int index;

  for ( index = 0; index < hero_quest_table_count(); index++ )
    if ( quest_table[index].quest_item == item_vnum )
      return index;

  return -1;
}

static bool send_hero_quest_clue( CHAR_DATA *ch, int item_vnum,
                                  bool include_heading )
{
  char buf[MAX_STRING_LENGTH];
  int index = hero_quest_index_for_item( item_vnum );

  if ( index < 0 )
  {
    snprintf(buf, sizeof(buf),
        "Hero quest item %d for %s has no clue entry.",
        item_vnum, ch != NULL ? ch->name : "(null)");
    log_string(buf);
    if ( ch != NULL )
      send_to_char("Your Hero Quest data is invalid; an immortal has been notified.\n\r", ch);
    return false;
  }

  if ( include_heading )
    send_to_char("Your clue is:\n\r\n\r", ch);
  send_to_char(quest_table[index].quest_clue, ch);
  return true;
}
 
/* New spec structure by Jason Dinkel */
struct spec_type
{
    char *      spec_name;
    SPEC_FUN *  spec_fun;
};
 
/* New spec structure by Jason Dinkel */
const   struct  spec_type       spec_table      [ ] =
{
    /*
     * Special function commands.
     */
    { "spec_breath_any",        spec_breath_any         },
    { "spec_breath_acid",       spec_breath_acid        },
    { "spec_breath_fire",       spec_breath_fire        },
    { "spec_breath_frost",      spec_breath_frost       },
    { "spec_breath_gas",        spec_breath_gas         },
    { "spec_breath_dispel",     spec_breath_dispel      },
    { "spec_breath_lightning",  spec_breath_lightning   },
    { "spec_dominion_ward",     spec_dominion_ward      },
    { "spec_ganon",             spec_ganon              },
    { "spec_hyrule_guardian",   spec_hyrule_guardian    },
    { "spec_hyrule_patra",      spec_hyrule_patra       },
    { "spec_hyrule_fairy",      spec_hyrule_fairy       },
    { "spec_training_dummy",    spec_training_dummy     },
    { "spec_dungeon_herald",    spec_dungeon_herald     },
    { "spec_cast_adept",        spec_cast_adept         },
    { "spec_cast_cleric",       spec_cast_cleric        },
    { "spec_cast_judge",        spec_cast_judge         },
    { "spec_cast_mage",         spec_cast_mage          },
    { "spec_cast_undead",       spec_cast_undead        },
    { "spec_cast_necro",        spec_cast_necro         },
    { "spec_executioner",       spec_executioner        },
    { "spec_fido",              spec_fido               },
    { "spec_guard",             spec_guard              },
    { "spec_janitor",           spec_janitor            },
    { "spec_mayor",             spec_mayor              },
    { "spec_poison",            spec_poison             },
    { "spec_thief",             spec_thief              },
    { "spec_guild_guard",       spec_guild_guard        },
    { "spec_guild_clerk",       spec_guild_clerk        },
    { "spec_castle_guard",      spec_castle_guard       },
    { "spec_castle_guard_agg",  spec_castle_guard_agg   },
    { "spec_pet_shop_owner",    spec_pet_shop_owner     },
    { "spec_pawn_shop_owner",   spec_pawn_shop_owner    },
    { "spec_psionic",           spec_psionic            },
    { "spec_xp_converter",      spec_xp_converter       },
    { "spec_club_bouncer",      spec_club_bouncer       },
    { "spec_club_clerk",        spec_club_clerk         },
    { "spec_club_bartender",    spec_club_bartender     },
    { "spec_club_dj",           spec_club_dj            },
    { "spec_paramedic",         spec_paramedic          },
    { "spec_quest_master",      spec_quest_master       },
    { "spec_monk",              spec_monk               },
    { "spec_oracle",            spec_oracle             },
    { "spec_banker",            spec_banker             },
    /*
     * End of list.
     */
    { "",                       0                       }
};
 
/* New spec_lookup by Jason Dinkel */
SPEC_FUN *spec_lookup( const char *name )
{
    int cmd;
 
    for ( cmd = 0; spec_table[cmd].spec_name[0] != '\0'; cmd++ )
	if ( !str_cmp( name, spec_table[cmd].spec_name ) )
	    return spec_table[cmd].spec_fun;
 
    return 0;
}
 
char* special_name( SPEC_FUN *spec )
{
  int cmd;
 
    for( cmd = 0; spec_table[cmd].spec_name[0] != '\0'; cmd++)
     if( spec_table[cmd].spec_fun == spec )
       return spec_table[cmd].spec_name;
 
    return "none";
}
 
/*
 * Core procedure for dragons.
 */
static bool dragon( CHAR_DATA *mob, char *spell_name )
{
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    int sn;
 
    if ( is_silenced( mob ) )
	return false;
    if ( mob->position != POS_FIGHTING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    if ( ( sn = skill_lookup( spell_name ) ) < 0 )
	return false;
    act("$n rears back...inhales....and BREATHES!",mob,NULL,NULL,TO_ROOM);
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, victim );
    return true;
}
 
 
 
/*
 * Special procedures for mobiles.
 */
bool spec_breath_any( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    if ( cmd != NULL)
        return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    switch ( number_bits( 3 ) )
    {
    case 0: return spec_breath_fire             ( mob, NULL, NULL, NULL );
    case 1: return spec_breath_dispel           ( mob, NULL, NULL, NULL );
    case 2: return spec_breath_lightning        ( mob, NULL, NULL, NULL );
    case 3: return spec_breath_gas              ( mob, NULL, NULL, NULL );
    case 4: return spec_breath_acid             ( mob, NULL, NULL, NULL );
    case 5: return spec_breath_dispel           ( mob, NULL, NULL, NULL );
    case 6:
    case 7: return spec_breath_frost            ( mob, NULL, NULL, NULL );
    }
 
    return false;
}
 
 
 
bool spec_breath_acid( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    if ( cmd != NULL)
        return false;
 
    return dragon( mob, "acid breath" );
}
 
bool spec_breath_dispel( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    if ( cmd != NULL)
        return false;
 
    return dragon( mob, "dispel breath" );
}
 
 
bool spec_breath_fire( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    if ( cmd != NULL)
        return false;
 
    return dragon( mob, "fire breath" );
}
 
 
 
bool spec_breath_frost( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    if ( cmd != NULL)
        return false;
 
    return dragon( mob, "frost breath" );
}
 
 
 
bool spec_breath_gas( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    int sn;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    if ( ( sn = skill_lookup( "gas breath" ) ) < 0 )
	return false;
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, NULL );
    return true;
}
 
 
 
bool spec_breath_lightning( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    if ( cmd != NULL)
        return false;
 
    return dragon( mob, "lightning breath" );
}
 
 
 
/*
 * A monster that wards itself.
 *
 * Two abilities, both of which no class can learn:
 *
 *   a bloody aura, from level 40, turns magic aside. Steel still works,
 *   so the fight goes on -- it is a problem for the casters in the room
 *   rather than a pause.
 *
 *   a dominion shield, from level 60, turns aside everything, and is
 *   deliberately a last stand: it is only raised below half health, it
 *   lasts a single tick, and it cannot be raised twice while it holds.
 *   It should read as a phase of the fight, not as a broken monster,
 *   which is why both it and its wearing off are announced.
 *
 * On the odds. This runs every PULSE_MOBILE, four seconds, and the
 * `!is_affected` test means a roll only counts while the ward is down.
 * So the uptime is duration / (duration + expected downtime), and at the
 * one-in-eight I first wrote the aura came back about thirty seconds
 * after a ninety second affect -- up three quarters of the fight, which
 * is not a ward, it is a permanent immunity to magic on four end-game
 * mobiles. One in sixty-four puts the downtime past four minutes and the
 * uptime near a quarter, which is the occasional thing the help
 * describes. The shield keeps a shorter fuse because it can only be lit
 * below half health, and there it should read as the last stand.
 */
bool spec_dominion_ward( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    int sn;

    if ( cmd != NULL )
	return false;

    /* Silenced (Throat Jab): no ward is raised either (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;

    if ( mob->position != POS_FIGHTING || mob->fighting == NULL )
	return false;

    if ( mob->level >= 60
    &&   (long long) mob->hit * 2 < mob->max_hit
    &&   number_bits( 4 ) == 0
    &&   ( sn = skill_lookup( "dshield" ) ) >= 0
    &&   !is_affected( mob, sn ) )
    {
	(*skill_table[sn].spell_fun) ( sn, mob->level, mob, mob );
	return true;
    }

    if ( mob->level >= 40
    &&   number_bits( 6 ) == 0
    &&   ( sn = skill_lookup( "baura" ) ) >= 0
    &&   !is_affected( mob, sn ) )
    {
	(*skill_table[sn].spell_fun) ( sn, mob->level, mob, mob );
	return true;
    }

    return false;
}

/*
 * Ganon, at the top of Death Mountain.
 *
 * In the NES he blinks out of sight, reappears somewhere else in the
 * room and throws fireballs, and leaving the room undoes every wound you
 * gave him. Both are here:
 *
 *   - Every mobile pulse (four seconds) he vanishes and hurls
 *     GANON_FIREBALLS fireballs, each at a random player in the fight --
 *     anybody fighting him or grouped with somebody who is. A fireball
 *     is a spell blow (dt below TYPE_HIT), so no parry, dodge or shield
 *     turns it; sanctuary halves it, the Red Ring takes a fifth, the
 *     Blue Ring a further tenth, and the Mirror Shield three twentieths,
 *     as with any other fire. His melee
 *     is ordinary, and a level 59 with every defence learned turns
 *     aside most of it: the fireballs are the fight.
 *
 *   - Out of a fight he heals a tenth of his health each pulse, so wounds
 *     cannot be banked by running out to rest and coming back. Not once he has collapsed: a stunned Ganon (one hit
 *     point and HYRULE_GANON_STUNNED in his hyrule_state -- never a bare
 *     AFF2_NO_RECOVER, which NERVE DAMAGE and NIGHTMARE lay too) stays down
 *     for the finishing shot.
 *
 * The numbers must match scripts/build_hyrule_area.py's BOSS_VOLLEYS.
 * They were 1,400-1,900, which nobody met until his hit points stopped
 * overflowing in October 2026; then one pulse through sanctuary was more
 * than a typical level 59 holds. Three at 250-350 (125-175 through
 * sanctuary) were sized, with his 45,000 hit points, so that a buffed
 * group of three median level 59s wins narrowly and two lose (owner,
 * 2026-10-28: the calibrated point plus a quarter); then half as hard
 * again (owner, 2026-11-03): four at 290-385 (145-192 through
 * sanctuary) and 67,500 hit points. All of that was for players buffed
 * by Hermie; since 2026-11-13 (owner) he is sized for three median
 * level 59s without her: four at 130-170. On 2026-11-18 (owner: "a team
 * of ~3-4 of the highest geared mortals") copies of the four best-geared
 * mortals' own characters, buffed by Hermie, were played against him:
 * one thief with the Silver Arrow won alone in under half a minute. The
 * arrow's share went from a tenth to a thirty-fifth and the fireballs to
 * four at 250-305 (at most about 152 through sanctuary); 200-245 (about 122)
 * since 2026-11-24, measured below. On 2026-11-24
 * (owner) the arrow's share went altogether: it hits as a weapon during
 * the fight and only its SHOOT at the collapsed Ganon is special; his
 * hit points went from 67,500 to 12,000 and the fireballs to 200-245, so
 * three or four still win (measured, "Measured, 2026-11-24" in the wiki);
 * 15,000 since 2026-11-25 (owner: a top-geared player still tore through
 * him; a quarter more, not double), with each player's share a round held
 * in fight.c. Add fireballs rather
 * than enlarge them: none may read UNSPEAKABLE through sanctuary. See
 * "Ganon's Fight" in wiki/hyrule-area.md.
 */
#define GANON_FIREBALLS          4
#define GANON_FIREBALL_MIN    200
#define GANON_FIREBALL_MAX    245
#define GANON_REGEN_DIVISOR     10

static bool ganon_may_target( CHAR_DATA *mob, CHAR_DATA *victim )
{
    if ( victim == mob || IS_NPC(victim) || victim->in_room != mob->in_room )
	return false;
    /* Whoever is fighting it, seen or not: sight decided this, so a kick of
       dirt in its eyes, an invisible attacker or one with no light in
       Ganon's dark chamber was never thrown at (simulation, 2026-11-18).
       Only staff wizinvis above it are passed over. */
    if ( victim->position <= POS_STUNNED || wizinvis_hides( victim, mob ) )
	return false;
    return victim->fighting == mob
	|| ( mob->fighting != NULL && is_same_group( victim, mob->fighting ) );
}

static CHAR_DATA *ganon_pick_target( CHAR_DATA *mob )
{
    CHAR_DATA *rch;
    int count = 0;
    int pick;

    for ( rch = mob->in_room->people; rch != NULL; rch = rch->next_in_room )
	if ( ganon_may_target( mob, rch ) )
	    count++;
    if ( count == 0 )
	return NULL;

    pick = number_range( 1, count );
    for ( rch = mob->in_room->people; rch != NULL; rch = rch->next_in_room )
	if ( ganon_may_target( mob, rch ) && --pick == 0 )
	    return rch;
    return NULL;
}

/* One of Hyrule's nine guardians, by the special that fights for it
   (BOSS_MOBS in the generator gives Levels 1-8 spec_hyrule_guardian and
   Ganon spec_ganon). A guardian holds its chamber: the chamber's entry
   asks for the tool its fight needs, and its shutters stay shut while it
   lives, so nothing but its death may take it out of the room. */
bool is_hyrule_guardian( const CHAR_DATA *mob )
{
    return mob != NULL && IS_NPC(mob)
        && ( mob->spec_fun == spec_hyrule_guardian
          || mob->spec_fun == spec_ganon );
}

bool spec_ganon( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    CHAR_DATA *victim;
    int sn;
    int i;

    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);

    if ( cmd != NULL || mob->in_room == NULL )
	return false;

    /* Stunned at one hit point he stays there: a heal or cure cast on him
       lifted him above it with the stun's mark still on him, so he could
       be neither shot nor wounded back down -- and never regenerated. */
    if ( mob->hyrule_state == HYRULE_GANON_STUNNED && mob->hit > 1 )
    {
	mob->hit = 1;
	stop_fighting( mob, true );
	mob->position = POS_STUNNED;
    }

    /* Out of the fight only when nobody is in it with him. Knocked down
       -- his own bash missed, or he was tripped or bashed -- he is still
       fighting, merely not on his feet: he neither heals nor casts until
       he is up. Reading "not POS_FIGHTING" as out of the fight healed him
       a tenth a pulse on the floor, to full mid-fight (2026-11-24). */
    if ( mob->fighting == NULL )
    {
	if ( mob->position > POS_STUNNED
	&&   mob->hyrule_state != HYRULE_GANON_STUNNED
	&&   !IS_AFFECTED2(mob, AFF2_NO_RECOVER)
	&&   mob->hit < mob->max_hit )
	{
	    mob->hit = UMIN( mob->max_hit,
			     mob->hit + UMAX( 1, mob->max_hit / GANON_REGEN_DIVISOR ) );
	    if ( mob->hit == mob->max_hit )
		act( "The darkness folds in on itself, and every wound Ganon bore is gone.",
		     mob, NULL, NULL, TO_ROOM );
	}
	return false;
    }

    if ( mob->position != POS_FIGHTING )
	return false;

    if ( ( sn = skill_lookup( "fireball" ) ) < 0 )
	return false;

    for ( i = 0; i < GANON_FIREBALLS; i++ )
    {
	if ( mob->in_room == NULL || mob->position != POS_FIGHTING
	||   ( victim = ganon_pick_target( mob ) ) == NULL )
	    break;

	if ( i == 0 )
	    act( "Ganon blinks out of sight, and reappears somewhere else in the dark!",
		 mob, NULL, NULL, TO_ROOM );
	act( "Ganon hurls a ball of fire straight at you!", mob, NULL, victim, TO_VICT );
	act( "Ganon hurls a ball of fire at $N!", mob, NULL, victim, TO_NOTVICT );
	damage( mob, victim,
		number_range( GANON_FIREBALL_MIN, GANON_FIREBALL_MAX ),
		sn, DAM_FIRE );
    }
    return true;
}

/*
 * The other eight guardians of Hyrule, each with the attack the NES gave
 * it, in the style of spec_ganon: every mobile pulse a volley of spell
 * blows at random members of the fight, which no parry stops and which
 * sanctuary halves. Three of them change as they are hurt:
 *
 *   - Manhandla spits from however many of its four heads are left;
 *   - Gleeok's heads tear free and fly loose below half its health;
 *   - Digdogger splits in two below half, each half rolling for half.
 *
 * The counts and damage are BOSS_VOLLEYS in scripts/build_hyrule_area.py,
 * played live so that a median player at the top of the dungeon's band,
 * without Hermie's buffs, wins about two fights in three (Level 8: two
 * such players) -- owner, 2026-11-13; wiki/hyrule-area.md has the numbers.
 * tests/test_hyrule_progression.py holds the two tables together, and
 * CONSIDER counts the volley (guardian_special_expected_per_round).
 */
typedef struct hyrule_guardian_volley
{
    int         vnum;
    int         count;
    int         dam_min;
    int         dam_max;
    int         dam_type;
    const char *noun;           /* the skill whose name the blow carries */
    const char *volley;         /* to the room, once a pulse */
    const char *to_vict;
    const char *to_notvict;
} HYRULE_GUARDIAN_VOLLEY;

static const HYRULE_GUARDIAN_VOLLEY hyrule_guardian_volleys[] =
{
    { 30222, 3,   1,   2, DAM_FIRE, "fireball",
      "Aquamentus rears back and spits a fan of three fireballs!",
      "A fireball from the fan streaks straight at you!",
      "A fireball from the fan streaks at $N!" },
    { 30218, 1,  10,  14, DAM_BASH, "bash",
      "Dodongo lowers its great head and charges!",
      "Dodongo tramples you underfoot!",
      "Dodongo tramples $N underfoot!" },
    { 30305, 4,   4,   6, DAM_FIRE, "fireball",
      "Manhandla's heads snap open and spit fire every way at once!",
      "A spitting head finds you!",
      "A spitting head finds $N!" },
    { 30307, 2,   5,   8, DAM_FIRE, "fireball",
      "Gleeok's two heads weave on their long necks and spit fire!",
      "A gout of fire from a Gleeok head hits you!",
      "A gout of fire from a Gleeok head hits $N!" },
    { 30309, 1,  47,  63, DAM_BASH, "bash",
      "Digdogger rolls its great spiny bulk across the den!",
      "Digdogger's spines roll right over you!",
      "Digdogger's spines roll right over $N!" },
    { 30223, 1,  15,  20, DAM_FIRE, "fireball",
      "Gohma's great eye snaps open, and a bolt of fire lances out!",
      "The bolt from Gohma's eye sears you!",
      "The bolt from Gohma's eye sears $N!" },
    { 30314, 3,   8,  12, DAM_FIRE, "fireball",
      "The ancient Aquamentus spits a roaring fan of three fireballs!",
      "A fireball from the fan streaks straight at you!",
      "A fireball from the fan streaks at $N!" },
    { 30316, 4,  12,  18, DAM_FIRE, "fireball",
      "The ashen Gleeok's four heads rear back and spit fire!",
      "A gout of fire from a Gleeok head hits you!",
      "A gout of fire from a Gleeok head hits $N!" },
};

/* Guardians past Level 6 heal when left alone, as Ganon does (owner,
   2026-11-03): the ashen Gleeok, sized for two, fell to one player who
   fled at 13% and 28% of his own health, healed in town and came back to
   find its wounds still open -- three tries wore its 35,000 hit points
   down. Levels 7 and 8 here; Ganon, Level 9, heals in spec_ganon at the
   same rate. Must match BOSS_MOBS[7] and [8] in the generator
   (tests/test_hyrule_progression.py). */
static const int hyrule_guardians_that_heal[] = { 30314, 30316 };
#define GUARDIAN_REGEN_DIVISOR  10

static bool hyrule_guardian_heals( const CHAR_DATA *mob )
{
    size_t n;

    for ( n = 0; n < sizeof(hyrule_guardians_that_heal) / sizeof(hyrule_guardians_that_heal[0]); n++ )
	if ( mob->pIndexData->vnum == hyrule_guardians_that_heal[n] )
	    return true;
    return false;
}

/* This guardian's row of hyrule_guardian_volleys, or NULL. */
static const HYRULE_GUARDIAN_VOLLEY *hyrule_guardian_volley_of( const CHAR_DATA *mob )
{
    size_t n;

    if ( mob == NULL || !IS_NPC(mob) || mob->pIndexData == NULL )
	return NULL;
    for ( n = 0; n < sizeof(hyrule_guardian_volleys) / sizeof(hyrule_guardian_volleys[0]); n++ )
	if ( hyrule_guardian_volleys[n].vnum == mob->pIndexData->vnum )
	    return &hyrule_guardian_volleys[n];
    return NULL;
}

/* The volley a guardian throws at its health now: how many blows and
   their range. Three change as they are hurt -- Manhandla spits from the
   heads it has left, harder for each one gone; Digdogger, split, rolls
   twice at half each; Gleeok's loose heads change only the words. One
   function for the fight and for CONSIDER
   (guardian_special_expected_per_round), so the two cannot drift. Returns
   which words to say: 0 the volley's own, 1 Manhandla's heads (*heads
   of them), 2 Gleeok's loose heads, 3 Digdogger split. */
static int hyrule_guardian_volley_now( const CHAR_DATA *mob, const HYRULE_GUARDIAN_VOLLEY *volley,
                                       int *count, int *dam_min, int *dam_max, int *heads )
{
    *count = volley->count;
    *dam_min = volley->dam_min;
    *dam_max = volley->dam_max;
    *heads = 0;

    if ( volley->vnum == 30305 )
    {
	/* Manhandla: a head falls with each quarter of its health, and each
	   one lost speeds up the rest (UpdateManhandla, Z_04.asm:7832): the
	   heads left spit that many times, each harder -- half again for
	   every head gone -- and the last one whirls twice as often. It
	   used to say how many heads were left and spit four times anyway. */
	*heads = URANGE( 1, pool_scale( 4LL * mob->hit + mob->max_hit - 1, 1, UMAX( 1, mob->max_hit ), 4 ), 4 );
	*count = *heads == 1 ? 2 : *heads;
	*dam_min = *dam_min * ( 6 - *heads ) / 2;
	*dam_max = UMAX( *dam_min, *dam_max * ( 6 - *heads ) / 2 );
	return 1;
    }
    if ( ( volley->vnum == 30307 || volley->vnum == 30316 )
    &&   (long long) mob->hit * 2 < mob->max_hit )
	return 2;
    if ( volley->vnum == 30309 && (long long) mob->hit * 2 < mob->max_hit )
    {
	/* Digdogger has split: two smaller urchins, each half the weight. */
	*count = 2;
	*dam_min = UMAX( 1, *dam_min / 2 );
	*dam_max = UMAX( *dam_min, *dam_max / 2 );
	return 3;
    }
    return 0;
}

bool spec_hyrule_guardian( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    const HYRULE_GUARDIAN_VOLLEY *volley;
    CHAR_DATA *victim;
    char buf[MAX_STRING_LENGTH];
    int count;
    int dam_min;
    int dam_max;
    int heads;
    int sn;
    int i;

    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);

    if ( cmd != NULL || mob->in_room == NULL || mob->pIndexData == NULL )
	return false;

    /* Out of a fight: the later guardians close their wounds, a tenth of
       their health a pulse, so the fight must be won in one go. Knocked
       down is still in the fight -- no healing and no volley until it is
       up again (as spec_ganon, 2026-11-24). */
    if ( mob->fighting == NULL )
    {
	if ( mob->position > POS_STUNNED && mob->hit < mob->max_hit
	&&   hyrule_guardian_heals( mob ) )
	{
	    mob->hit = UMIN( mob->max_hit,
			     mob->hit + UMAX( 1, mob->max_hit / GUARDIAN_REGEN_DIVISOR ) );
	    if ( mob->hit == mob->max_hit )
		act( "$n's wounds close over, and it stands whole again.",
		     mob, NULL, NULL, TO_ROOM );
	}
	return false;
    }

    if ( mob->position != POS_FIGHTING )
	return false;

    volley = hyrule_guardian_volley_of( mob );
    if ( volley == NULL || ( sn = skill_lookup( volley->noun ) ) < 0 )
	return false;

    switch ( hyrule_guardian_volley_now( mob, volley, &count, &dam_min, &dam_max, &heads ) )
    {
    case 1:
	snprintf( buf, sizeof(buf),
		  heads == 1 ? "Manhandla's last head whirls about the chamber, spitting fire!"
			     : "Manhandla's %d remaining heads snap open and spit fire!",
		  heads );
	act( buf, mob, NULL, NULL, TO_ROOM );
	break;
    case 2:
	act( "Severed Gleeok heads fly loose about the chamber, still spitting fire!",
	     mob, NULL, NULL, TO_ROOM );
	break;
    case 3:
	act( "Digdogger has split in two, and both smaller urchins roll at you!",
	     mob, NULL, NULL, TO_ROOM );
	break;
    default:
	act( volley->volley, mob, NULL, NULL, TO_ROOM );
	break;
    }

    for ( i = 0; i < count; i++ )
    {
	if ( mob->in_room == NULL || mob->position != POS_FIGHTING
	||   ( victim = ganon_pick_target( mob ) ) == NULL )
	    break;
	act( volley->to_vict, mob, NULL, victim, TO_VICT );
	act( volley->to_notvict, mob, NULL, victim, TO_NOTVICT );
	damage( mob, victim, number_range( dam_min, dam_max ), sn, volley->dam_type );
    }
    return true;
}

/*
 * What a guardian's special attack costs target a fight round, as
 * CONSIDER counts it (owner, 2026-11-13: CONSIDER on Digdogger said
 * "about 12 rounds" just before it killed a level 40 in about three, its
 * roll uncounted). The special fires every mobile pulse and a round is a
 * violence pulse, so PULSE_VIOLENCE / PULSE_MOBILE volleys a round. Each
 * blow goes to a random member of the fight, so target takes its share
 * -- itself, its group in the room and anybody already fighting the
 * guardian. Each is a spell blow, which no parry, dodge or shield block
 * stops, taken through damage()'s own steps (blow_landed_expected:
 * sanctuary, armour, a Hyrule ring) and averaged over the range the
 * special rolls from. The volley is the one the fight would throw now
 * (hyrule_guardian_volley_now; Ganon's fireballs). A patra's ring is
 * counted too, below. 0 for anything else.
 */
#define GUARDIAN_EXPECT_SAMPLES 64

/* What one lash of a patra's ring rolls from, with eyes left in it: the
   special and CONSIDER's model both read it, so they cannot drift. */
static void patra_ring_range( CHAR_DATA *mob, int eyes, int *lo, int *hi )
{
    *lo = UMAX( 1, mob->level * eyes / ( 2 * HYRULE_PATRA_EYES ) );
    *hi = UMAX( 1, mob->level * eyes / HYRULE_PATRA_EYES );
}

/* The expected landed blow over [dam_min, dam_max], every value equally
   likely, as damage() would take it from target. */
static double guardian_expected_blow( CHAR_DATA *mob, CHAR_DATA *target,
				      int dam_min, int dam_max, int dam_type )
{
    double sum = 0.0;
    int samples, i;

    samples = UMIN( dam_max - dam_min + 1, GUARDIAN_EXPECT_SAMPLES );
    if ( samples < 1 )
	samples = 1;
    for ( i = 0; i < samples; i++ )
    {
	/* Evenly across [dam_min, dam_max], both ends included. */
	double blow = samples > 1
	    ? dam_min + (double) ( dam_max - dam_min ) * i / ( samples - 1 )
	    : (double) dam_min;

	sum += blow_landed_expected( mob, target, blow, dam_type, NULL );
    }
    return sum / samples;
}

double guardian_special_expected_per_round( CHAR_DATA *mob, CHAR_DATA *target )
{
    const HYRULE_GUARDIAN_VOLLEY *volley;
    CHAR_DATA *rch;
    int count, dam_min, dam_max, heads, dam_type, eyes;
    int targets = 0;

    if ( mob == NULL || target == NULL || mob == target || !IS_NPC(mob)
    ||   mob->pIndexData == NULL )
	return 0.0;

    /* A patra's ring lashes every player fighting it, each its own blow
       (spec_hyrule_patra): nothing is shared, so target takes a whole lash
       a pulse, as hard as the eyes left make it, and none once the ring
       is broken (review, 2026-11-20: CONSIDER warned of the ring and
       counted none of it). Players only, as the ring strikes; a fight not
       begun yet is counted as the one CONSIDER asks about. */
    if ( mob->spec_fun == spec_hyrule_patra )
    {
	if ( ( eyes = hyrule_patra_eyes_left( mob ) ) <= 0 || IS_NPC(target)
	||   target->position <= POS_STUNNED || wizinvis_hides( target, mob ) )
	    return 0.0;
	patra_ring_range( mob, eyes, &dam_min, &dam_max );
	return (double) PULSE_VIOLENCE / PULSE_MOBILE
	     * guardian_expected_blow( mob, target, dam_min, dam_max, DAM_ENERGY );
    }

    if ( mob->spec_fun == spec_ganon )
    {
	count = GANON_FIREBALLS;
	dam_min = GANON_FIREBALL_MIN;
	dam_max = GANON_FIREBALL_MAX;
	dam_type = DAM_FIRE;
    }
    else if ( mob->spec_fun == spec_hyrule_guardian
    &&        ( volley = hyrule_guardian_volley_of( mob ) ) != NULL )
    {
	hyrule_guardian_volley_now( mob, volley, &count, &dam_min, &dam_max, &heads );
	dam_type = volley->dam_type;
    }
    else
	return 0.0;

    if ( mob->in_room != NULL && mob->in_room == target->in_room )
	for ( rch = mob->in_room->people; rch != NULL; rch = rch->next_in_room )
	    if ( !IS_NPC(rch) && rch->position > POS_STUNNED
	    &&   ( rch == target || is_same_group( rch, target ) || rch->fighting == mob ) )
		targets++;
    targets = UMAX( 1, targets );

    return (double) PULSE_VIOLENCE / PULSE_MOBILE * count
	 * guardian_expected_blow( mob, target, dam_min, dam_max, dam_type ) / targets;
}

/*
 * A patra: a great eye at the heart of a ring of smaller ones that orbit
 * it and lash at everything near. Each pulse in a fight, the ring strikes
 * every player fighting it, up to its level, less for every eye cut down.
 * The great eye cannot be touched until the ring is broken: each landed
 * blow cuts down an eye instead (hyrule_blow_turned_aside, as the NES's
 * Patra cannot be hurt while children remain, Z_04.asm:10044).
 */
/*
 * A fountain fairy of Hyrule: as on the NES, the pond restores whoever
 * comes to it -- every pulse, everyone at her pond who is not fighting is
 * made whole (hyrule_fairy_restores in hyrule.c).
 */
bool spec_hyrule_fairy( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);

    if ( cmd != NULL || mob->in_room == NULL )
	return false;
    return hyrule_fairy_restores( mob );
}

bool spec_hyrule_patra( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    CHAR_DATA *rch;
    CHAR_DATA *rch_next;
    int sn;
    int eyes;
    int lo, hi;
    bool struck = false;

    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);

    if ( cmd != NULL || mob->in_room == NULL
    ||   mob->fighting == NULL || mob->position != POS_FIGHTING
    ||   ( sn = skill_lookup( "magic missile" ) ) < 0 )
	return false;

    /* The ring lashes as hard as the eyes left in it: a broken ring
       leaves the great eye to fight alone (hyrule_patra_eyes_left). */
    if ( ( eyes = hyrule_patra_eyes_left( mob ) ) <= 0 )
	return false;

    for ( rch = mob->in_room->people; rch != NULL; rch = rch_next )
    {
	rch_next = rch->next_in_room;
	if ( !ganon_may_target( mob, rch ) )
	    continue;
	if ( !struck )
	    act( "The ring of eyes orbiting $n tightens and lashes outward!",
		 mob, NULL, NULL, TO_ROOM );
	struck = true;
	patra_ring_range( mob, eyes, &lo, &hi );
	damage( mob, rch, number_range( lo, hi ), sn, DAM_ENERGY );
	if ( mob->in_room == NULL || mob->position != POS_FIGHTING )
	    break;
    }
    return struck;
}

bool spec_cast_adept( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
 
    if ( cmd != NULL)
	return false;
 
    if ( !IS_AWAKE(mob) )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim != mob && can_see( mob, victim ) && number_bits( 1 ) == 0
	     && !IS_NPC(victim) && victim->level < 11)
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    switch ( number_bits( 4 ) )
    {
    case 0:
	act( "$n utters the word 'abrazak'.", mob, NULL, NULL, TO_ROOM );
	spell_armor( skill_lookup( "armor" ), mob->level, mob, victim );
	return true;
 
    case 1:
	act( "$n utters the word 'fido'.", mob, NULL, NULL, TO_ROOM );
	spell_bless( skill_lookup( "bless" ), mob->level, mob, victim );
	return true;
 
    case 2:
	act( "$n utters the word 'judicandus noselacri'.", mob, NULL, NULL, TO_ROOM );
	spell_cure_blindness( skill_lookup( "cure blindness" ),
	    mob->level, mob, victim );
	return true;
 
    case 3:
	act( "$n utters the word 'judicandus dies'.", mob, NULL, NULL, TO_ROOM );
	spell_cure_light( skill_lookup( "cure light" ),
	    mob->level, mob, victim );
	return true;
 
    case 4:
	act( "$n utters the words 'judicandus sausabru'.", mob, NULL, NULL, TO_ROOM );
	spell_cure_poison( skill_lookup( "cure poison" ),
	    mob->level, mob, victim );
	return true;
 
    case 5:
	act( "$n utters the words 'candusima'.", mob, NULL, NULL, TO_ROOM );
	spell_refresh( skill_lookup( "refresh" ), mob->level, mob, victim );
	return true;
 
    }
 
    return false;
}
 
 
 
/* No-recall rooms and Hyrule dungeons: avoid blinding players who cannot
   recall out to a healer. */
static bool spec_no_blind_room( const CHAR_DATA *mob )
{
    if ( mob == NULL || mob->in_room == NULL )
        return false;
    return IS_SET( mob->in_room->room_flags, ROOM_NO_RECALL )
        || IS_HYRULE_ROOM_VNUM( mob->in_room->vnum );
}

bool spec_cast_cleric( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char *spell __attribute__((unused)) = NULL;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;

    int sn;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    for ( ;; )
    {
	int min_level;
 
	switch ( number_bits( 4 ) )
	{
	case  0: min_level =  0; spell = spec_no_blind_room( mob ) ? "cause light" : "blindness"; break;
	case  1: min_level =  3; spell = "cause serious";  break;
	case  2: min_level =  7; spell = "earthquake";     break;
	case  3: min_level =  9; spell = "cause critical"; break;
	case  4: min_level = 10; spell = "dispel evil";    break;
	case  5: min_level = 12; spell = "curse";          break;
	case  6: min_level = 12; spell = "change sex";     break;
	case  7: min_level = 13; spell = "flamestrike";    break;
	case  8:
	case  9:
	case 10: min_level = 15; spell = "harm";           break;
	case 11: min_level = 15; spell = "plague";         break;
	case 12: min_level = 20;
			if(mob->alignment > 500)
			  spell = "dispel evil";
		    else if(mob->alignment < -500)
			  spell = "dispel good";
		    else
			 spell = "heat metal";
		    break;
	case 13: min_level = 25; spell = "icicle";         break;
	case 14: min_level = 30; spell = "sunray";         break;
	default: min_level = 16; spell = "dispel magic";   break;
	}
 
	if ( mob->level >= min_level )
	    break;
    }
 
    if ( ( sn = skill_lookup( spell ) ) < 0 )
	return false;
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, victim );
    return true;
}
 
bool spec_cast_judge( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char *spell __attribute__((unused)) = NULL;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;

    int sn;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    spell = "high explosive";
    if ( ( sn = skill_lookup( spell ) ) < 0 )
	return false;
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, victim );
    return true;
}
 
 
 
bool spec_cast_mage( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char *spell __attribute__((unused)) = NULL;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;

    int sn;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    for ( ;; )
    {
	int min_level;
	int shield = 0;
 
	switch ( number_bits( 4 ) )
	{
	case  0: min_level =  0; spell = spec_no_blind_room( mob ) ? "magic missile" : "blindness"; break;
	case  1: min_level =  3; spell = "chill touch";    break;
	case  2: min_level =  7; spell = "weaken";         break;
	case  3: min_level =  8; spell = "teleport";       break;
	case  4: min_level = 11; spell = "colour spray";   break;
	case  5: min_level = 12; spell = "change sex";     break;
	case  6: min_level = 13; spell = "energy drain";   break;
	case  7: min_level = 15; spell = "fireball";       break;
	case  8: min_level = 20; spell = "plague";         break;
	case  9: min_level = 25; spell = "blizzard";       break;
	case 10: min_level = 30;
		  if(mob->level >= min_level 
		  && !IS_AFFECTED2(mob, AFF2_FLAMING_COLD)
		  && !IS_AFFECTED2(mob, AFF2_FLAMING_HOT) )
		  {
		    victim = mob;
		    shield = ( number_percent () );
		    if(shield > 50)
			spell = "fire shield";
 
		    else
		       spell = "frost shield";
		    break;
		  }
		  else
		  {
		    min_level = 1;
		    spell = "magic missile";
		    break;
		  }
	case 11: min_level = 35; spell = "cone of cold";   break;
	case 12: min_level = 45; spell = "meteor swarm";   break;
	default: min_level = 20; spell = "acid blast";     break;
	}
 
	if ( mob->level >= min_level )
	    break;
    }
 
    if ( ( sn = skill_lookup( spell ) ) < 0 )
	return false;
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, victim );
    return true;
}
 
 
 
bool spec_cast_undead( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char *spell __attribute__((unused)) = NULL;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;

    int sn;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    for ( ;; )
    {
	int min_level;
 
	switch ( number_bits( 4 ) )
	{
	case  0: min_level =  0; spell = "curse";          break;
	case  1: min_level =  3; spell = "weaken";         break;
	case  2: min_level =  6; spell = "chill touch";    break;
	case  3: min_level =  9; spell = spec_no_blind_room( mob ) ? "chill touch" : "blindness"; break;
	case  4: min_level = 12; spell = "poison";         break;
	case  5: min_level = 15; spell = "energy drain";   break;
	case  6: min_level = 18; spell = "harm";           break;
	case  7: min_level = 20; spell = "plague";         break;
	case  8: min_level = 21; spell = "teleport";       break;
	case  9: min_level = 22; spell = "icicle";         break;
	case 10: min_level = 25; spell = "moonbeam";       break;
	default: min_level = 18; spell = "harm";           break;
	}
 
	if ( mob->level >= min_level )
	    break;
    }
 
    if ( ( sn = skill_lookup( spell ) ) < 0 )
	return false;
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, victim );
    return true;
}
 
bool spec_psionic( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char *spell __attribute__((unused)) = NULL;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;

    int do_protect;
    int chance;
 
    if ( cmd != NULL)
	   return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    chance = mob->level + 50;
 
    if(number_percent () > chance)
	 return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    spell = NULL;

    {
        int psi_sel;
        int psi_max;

        if ( mob->level < 13 )
            return true;  /* no ability available */

        if ( mob->level >= 25 )
            psi_max = 9;
        else if ( mob->level >= 22 )
            psi_max = 8;
        else if ( mob->level >= 21 )
            psi_max = 7;
        else if ( mob->level >= 20 )
            psi_max = 5;
        else if ( mob->level >= 18 )
            psi_max = 3;
        else if ( mob->level >= 15 )
            psi_max = 2;
        else
            psi_max = 1;

        psi_sel = number_range( 1, psi_max );

        switch ( psi_sel )
        {
        case  1:
            do_protect = ( number_percent () );
            if ( do_protect <= 60 )
                do_psionic_armor(mob, "");
            else
                do_mindbar(mob, "");
            break;
        case  2: do_torment(mob, victim->name);   break;
        case  3: do_ego_whip( mob, victim->name); break;
        case  4: do_nightmare(mob, victim->name); break;
        case  5: do_pyrotechnics(mob, victim->name); break;
        case  6: do_confuse( mob, victim->name);  break;
        case  7: do_enervate( mob, victim->name); break;
        case  8: do_mindleech( mob, victim->name); break;
        case  9: do_mindblast( mob, victim->name);break;
        default: do_torment(mob,victim->name);    break;
        }
    }
 
    return true;
}
 
bool spec_executioner( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    char *crime;
 
    if ( cmd != NULL)
	return false;
 
    if ( !IS_AWAKE(mob) || mob->fighting != NULL )
	return false;
 
    crime = "";
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
 
	if (!can_see(mob, victim))
	    continue;
 
	if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_TRAITOR) )
	    { crime = "a TRAITOR"; break; }
 
	if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_WANTED) )
	    { crime = "WANTED"; break; }
 
    }
 
    if ( victim != NULL )
    {
	if (victim->hit > 300)
	{
		snprintf(buf, sizeof(buf), "%s is %s!  PROTECT THE INNOCENT!  MORE BLOOOOD!!!",
			victim->name, crime );
		do_yell( mob, buf );
		{
		    ROOM_INDEX_DATA *spawn_room = mob->in_room;
		    multi_hit( mob, victim, TYPE_UNDEFINED );
		    if ( spawn_room != NULL && get_room_index(spawn_room->vnum) != NULL )
		    {
			char_to_room( create_mobile( get_mob_index(MOB_VNUM_CITYGUARD) ),
				spawn_room );
			char_to_room( create_mobile( get_mob_index(MOB_VNUM_CITYGUARD) ),
				spawn_room );
		    }
		}
	} else if (victim->hit > 10 && victim->hit < 301)
	{
		act("$n knocks you around the room!", mob, NULL, victim, TO_VICT);
		act("$n knocks $N around the room!",  mob, NULL, victim, TO_NOTVICT);
		act("$n says to you 'You aren't worth the trouble to kill!'",
						mob, NULL, victim, TO_VICT);
		act("$n says '$N isn't worth the trouble to kill!'",
						mob, NULL, victim, TO_NOTVICT);
 
		victim->hit = (int)(victim->hit * 0.10);
		if (victim->hit < 1)
		victim->hit = 1;
	}
	return true;
    }
 
    /* Check for whiners */
    buf[0] = '\0';
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if (d->connected != CON_PLAYING)
	    continue;
 
	victim = d->original ? d->original : d->character;
 
	if (!can_see(mob, victim)
	    || victim->in_room == NULL
	    || mob->in_room == NULL
	    || victim->in_room->area != mob->in_room->area)
	    continue;
 
	if ( IS_SET(victim->comm,COMM_WHINE) )
	{
	    switch(number_range(0,100))
	    {
		default:
		    continue;
		    break;
 
		case 1:
		    snprintf(buf, sizeof(buf),"Hey, %s, it's time for your bottle!",
			    victim->name);
		    break;
 
		case 2:
		    snprintf(buf, sizeof(buf),"%s don't make me have to give you a spanking!",
			    victim->name);
		    break;
 
		case 3:
		    snprintf(buf, sizeof(buf),"%s, just wait 'till your parents get home!",
			    victim->name);
		    break;
 
		case 4:
		    snprintf(buf, sizeof(buf),"I think %s needs a nap!", victim->name);
		    break;
 
		case 5:
		    snprintf(buf, sizeof(buf),"%s must be having a bad hair day!", victim->name);
		    break;
 
		case 6:
		    snprintf(buf, sizeof(buf),"%s has been a bad child!", victim->name);
		    break;
 
		case 7:
		    snprintf(buf, sizeof(buf),"%s....Baby baby suck your thumb!",
			    victim->name);
		    break;
 
		case 8:
		    snprintf(buf, sizeof(buf),"Awwwww.....%s, mommy can make it all better for you!",
			    victim->name);
		    break;
 
		case 9:
		    snprintf(buf, sizeof(buf),"%s, want a sucker?", victim->name);
		    break;
 
		case 10:
		    snprintf(buf, sizeof(buf),"%s, time for bed!", victim->name);
		    break;
 
		case 11:
		    snprintf(buf, sizeof(buf),"%s, did you eat your vegetables?", victim->name);
		    break;
 
		case 12:
		    snprintf(buf, sizeof(buf),"%s, would you like a little cheese with that WINE?",
			victim->name);
		    break;
 
		case 13:
                    snprintf(buf, sizeof(buf),"%s, don't make me turn this carriage around and go home?",
                        victim->name);
		    break;
 
		case 14:
		    snprintf(buf, sizeof(buf),"Did baby %s make a stinky?", victim->name);
		    break;
 
		case 15:
		    snprintf(buf, sizeof(buf),"%s, come here and let me kiss your boo-boo?",
			victim->name);
		    break;
 
		case 16:
		    snprintf(buf, sizeof(buf),"Grow up %s!", victim->name);
		    break;
	    }
	    break;
	}
    }
 
    if ( (victim != NULL) && (buf[0] != '\0') )
	do_yell(mob,buf);
 
    return false;
}
 
 
bool spec_fido( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    OBJ_DATA *corpse;
    OBJ_DATA *c_next;
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
 
    if ( cmd != NULL)
	return false;
 
    if ( !IS_AWAKE(mob) )
	return false;
 
    for ( corpse = mob->in_room->contents; corpse != NULL; corpse = c_next )
    {
	c_next = corpse->next_content;
	if ( corpse->item_type != ITEM_CORPSE_NPC )
	    continue;
 
	act( "$n savagely devours a corpse.", mob, NULL, NULL, TO_ROOM );
	for ( obj = corpse->contains; obj; obj = obj_next )
	{
	    obj_next = obj->next_content;
	    obj_from_obj( obj );
	    obj_to_room( obj, mob->in_room );
	}
	extract_obj( corpse );
	return true;
    }
 
    return false;
}
 
 
 
bool spec_guard( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    CHAR_DATA *ech;
    char *crime;
    int max_evil;
 
    if ( cmd != NULL)
	return false;
 
    if ( !IS_AWAKE(mob) || mob->fighting != NULL )
	return false;
 
    max_evil = 300;
    ech      = NULL;
    crime    = "";
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
 
	if (!can_see(mob, victim) ||  (number_bits(1) == 0))
	    continue;
 
	if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_TRAITOR) )
	    { crime = "a TRAITOR"; break; }
 
	if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_WANTED) )
	    { crime = "WANTED"; break; }
 
	if ( IS_SET(victim->comm,COMM_WHINE) ) 
	{
	    act("$n asks you 'Do you need your diaper changed?",
		   mob, NULL, victim, TO_VICT);
	    act("$n asks $N 'Do you need your diaper changed?'",
		   mob, NULL, victim, TO_NOTVICT);
	    return false;
	}
 
	if ( victim->fighting != NULL
	&&   victim->fighting != mob
	&&   victim->alignment < max_evil )
	{
	    max_evil = victim->alignment;
	    ech      = victim;
	}
    }
 
    if ( victim == NULL )
    {
	if ( ech == NULL )
	    return false;

	act( "$n screams 'PROTECT THE INNOCENT!!  BANZAI!!'",
	    mob, NULL, NULL, TO_ROOM );
	multi_hit( mob, ech, TYPE_UNDEFINED );
	return true;
    }
 
    if ( victim->level < mob->level - 5)
    {
	if (victim->hit > 10)
	{
	    act("$n punches you in the chest and says 'Who could you hurt?'",
		mob, NULL, victim, TO_VICT);
	    act("$n punches $N in the chest and says 'Who could you hurt?'",
		mob, NULL, victim, TO_NOTVICT);
	    victim->hit -= 5;
	} else
	{
	    act("$n trips you and says 'Don't hurt yourself now?'",
		mob, NULL, victim, TO_VICT);
	    act("$n trips $N and says 'Don't hurt yourself now?'",
		mob, NULL, victim, TO_NOTVICT);
	    victim->position = POS_RESTING;
	}
	return true;
    }
 
    snprintf(buf, sizeof(buf), "%s is %s!  PROTECT THE INNOCENT!!  BANZAI!!",
	  victim->name, crime );
    do_yell( mob, buf );
    multi_hit( mob, victim, TYPE_UNDEFINED );
    return true;
}
 
 
 
bool spec_janitor( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    OBJ_DATA *trash;
    OBJ_DATA *trash_next;
 
    if ( cmd != NULL)
	return false;
 
    if ( !IS_AWAKE(mob) )
	return false;
 
    for ( trash = mob->in_room->contents; trash != NULL; trash = trash_next )
    {
	trash_next = trash->next_content;
	if ( !IS_SET( trash->wear_flags, ITEM_TAKE ) || !can_loot(mob,trash))
	    continue;
	/* Noblegarden's eggs are cheap, so Dresden's janitors swept up
	   the hunt the players were meant to find (CI, 2026-11-03). */
	if ( trash->pIndexData->vnum == OBJ_VNUM_PAINTED_EGG )
	    continue;
	if ( trash->item_type == ITEM_DRINK_CON
	||   trash->item_type == ITEM_TRASH
	||   trash->cost < 10L * COPPER_PER_GOLD )
	{
	    act( "$n picks up some trash.", mob, NULL, NULL, TO_ROOM );
	    obj_from_room( trash );
	    obj_to_char( trash, mob );
	    return true;
	}
    }
 
    return false;
}
 
 
 
bool spec_mayor( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    static const char open_path[] =
        "WY3a3003b33000c111d0d111Oe333333Oe22c222112212111a1YS.";
 
    static const char close_path[] =
	"WY3a3003b33000c111d0d111CE333333CE22c222112212111a1YS.";
 
    static const char *path;
    static int pos;
    static bool move;
    char buf[MAX_STRING_LENGTH];

    if ( cmd != NULL)
	return false;
 
    if ( !move )
    {
	if ( time_info.hour ==  6 )
	{
	    path = open_path;
	    move = true;
	    pos  = 0;
	}
 
	if ( time_info.hour == 20 )
	{
	    path = close_path;
	    move = true;
	    pos  = 0;
	}
    }
 
    if ( mob->fighting != NULL )
	return spec_cast_cleric( mob, NULL, NULL, NULL );
    if ( !move || mob->position < POS_SLEEPING )
	return false;
 
    switch ( path[pos] )
    {
    case '0':
    case '1':
    case '2':
    case '3':
	move_char( mob, path[pos] - '0', false );
	break;
 
    case 'W':
	mob->position = POS_STANDING;
	act( "$n awakens and groans loudly.", mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'Y':
        mob->position = POS_STANDING;
        snprintf(buf, sizeof(buf),"Get me the hell out of this room!!");
        do_yell(mob,buf);
        break;

    case 'S':
	mob->position = POS_SLEEPING;
	act( "$n lies down and falls asleep.", mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'a':
	act( "$n says 'Hello Honey!'", mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'b':
	act( "$n says 'What a view!  I must do something about that dump!'",
	    mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'c':
	act( "$n says 'Vandals!  Youngsters have no respect for anything!'",
	    mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'd':
	act( "$n says 'Good day, citizens!'", mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'e':
	act( "$n says 'I hereby declare the city of Midgaard open!'",
	    mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'E':
	act( "$n says 'I hereby declare the city of Midgaard closed!'",
	    mob, NULL, NULL, TO_ROOM );
	break;
 
    case 'O':
/*      do_unlock( mob, "gate" ); */
	do_open( mob, "gate" );
	break;
 
    case 'C':
	do_close( mob, "gate" );
/*      do_lock( mob, "gate" ); */
	break;
 
    case '.' :
	move = false;
	break;
    }
 
    pos++;
    return false;
}
 
 
 
bool spec_poison( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    CHAR_DATA *victim;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING
    || ( victim = mob->fighting ) == NULL
    ||   number_percent( ) > 2 * mob->level )
	return false;
 
    act( "You bite $N!",  mob, NULL, victim, TO_CHAR    );
    act( "$n bites $N!",  mob, NULL, victim, TO_NOTVICT );
    act( "$n bites you!", mob, NULL, victim, TO_VICT    );
    spell_poison( gsn_poison, mob->level, mob, victim );
    return true;
}
 
 
 
static long thief_percentage(long balance, int percent)
{
    if (balance <= 0 || percent <= 0)
        return 0;

    return (balance / 100L) * percent
         + ((balance % 100L) * percent) / 100L;
}

bool spec_thief( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    long gold;
    long balance;
    long cap;
    int coin_type;
    int percent;
    int type;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_STANDING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
 
	/* Not from someone marked AFK, by themselves or by the game
	   (owner, 2026-11-28/29: a player idle where the giant turkey had
	   dropped them was picked clean four times over). */
	if ( IS_NPC(victim)
	||   victim->level >= LEVEL_IMMORTAL
	||   IS_SET(victim->act, PLR_AFK)
	||   number_bits( 5 ) != 0
	||   !can_see(mob,victim))
	    continue;

        if (is_safe(mob,victim))
            continue;
 
	if ( IS_AWAKE(victim) && number_range( 0, mob->level ) == 0 )
	{
	    act( "You discover $n's hands in your wallet!",
		mob, NULL, victim, TO_VICT );
	    act( "$N discovers $n's hands in $S wallet!",
		mob, NULL, victim, TO_NOTVICT );
	    return true;
	}
	else
	{
            type = number_range(1,4);
            switch(type)
            {
              case 1:
                balance = victim->new_gold;
                coin_type = TYPE_GOLD;
                break;
              case 2:
                balance = victim->new_platinum;
                coin_type = TYPE_PLATINUM;
                break;
              case 3:
                balance = victim->new_silver;
                coin_type = TYPE_SILVER;
                break;
              default:
                balance = victim->new_copper;
                coin_type = TYPE_COPPER;
                break;
            }

            percent = UMIN(number_range(1, 20), mob->level);
            gold = thief_percentage(balance, percent);
            cap = (long)mob->level * (long)mob->level * 20L;
            gold = UMIN(gold, cap);
            if (gold > 0 && can_adjust_coin_balance(mob, gold, coin_type))
            {
                /* Named in the coin row (2026-11-22: three players' losses
                   read "spent (mobile_update)" with no thief named). */
                const char *was = playlog_reason( "stolen" );

                playlog_from( mob->short_descr );
                playlog_coin_as( "stolen" );
                adjust_coin_balance(mob, gold, coin_type);
                adjust_coin_balance(victim, -gold, coin_type);
                playlog_coin_as( NULL );
                playlog_from( NULL );
                playlog_reason( was );
            }
            return true;

	}
    }
 
    return false;
}
 
 
 
/*
 * Who each guild guard lets past, and where. File scope so the quest
 * master can ask the same table which rooms a character cannot reach.
 */
struct gg_struct {
	   int mob_num;         /* Mobs vnum                    */
	   int room_num;        /* Room number where effective  */
	   DO_FUN *cmd;         /* Command to block             */
	   int class;           /* Class to allow               */
	   int guild;           /* Guild to allow               */
	   char msg[255];       /* Message to send character when cmd blocked*/
};

static const struct gg_struct gg_table[] =
	{
	  { 4200,       4211,   do_north,       CLASS_CLERIC,   GUILD_ANY,
	  "The $n stands immovable before you blocking your way." },
	  { 4300,       4319,   do_north,       CLASS_ANY,      GUILD_MAGE,
	  "An unseen force blocks your way." },
	  { 4300,       4323,   do_south,       CLASS_ANY,      GUILD_MAGE,
	  "An unseen force blocks your way." },
	  { 4300,       4321,   do_east,        CLASS_ANY,      GUILD_MAGE,
	  "An unseen force blocks your way." },
	  { 4400,       4401,   do_north,       CLASS_ANY,      GUILD_WARRIOR,
	  "The $n draws his sword and blocks your way." },
	  { 4500,       4501,   do_north,       CLASS_ANY,      GUILD_THIEF,
	  "Someone steps from the shadows and blocks your way." },
	  { 4600,       4601,   do_north,       CLASS_ANY,      GUILD_CLERIC,
	  "The $n stands immovable before you blocking your way." },
	  { 4600,       4601,   do_north,       CLASS_ANY,      GUILD_CLERIC,
	  "The $n stands immovable before you blocking your way." },
	  { 4700,       4700,   do_north,       CLASS_NECRO,    GUILD_NECRO,
	  "$n draws its sword and says, 'You will not pass.'"},
	  { 4801,       4802,   do_south,       CLASS_MONK,     GUILD_MONK,
	  "$n holds up a hand and says, 'You are not enlightened enough to enter.'"},
	  { 0, 0, NULL, 0, 0, ""}

	};

static bool guild_guard_admits( const struct gg_struct *entry, CHAR_DATA *ch )
{
    return ( entry->class == CLASS_ANY || entry->class == ch->class )
        && ( entry->guild == GUILD_ANY
          || ( ch->pcdata != NULL && entry->guild == ch->pcdata->guild ) );
}

static int guild_guard_door( DO_FUN *cmd )
{
    if ( cmd == do_north ) return DIR_NORTH;
    if ( cmd == do_east  ) return DIR_EAST;
    if ( cmd == do_south ) return DIR_SOUTH;
    if ( cmd == do_west  ) return DIR_WEST;
    if ( cmd == do_up    ) return DIR_UP;
    if ( cmd == do_down  ) return DIR_DOWN;
    return -1;
}

/*
 * Every room that lies behind a guild guard who would turn `ch` away,
 * written to `out` (at most `max`); returns how many.
 *
 * The quest master used to send players to kill a servant or a priest
 * inside a guild hall they could not enter, which is a quest that can
 * only end in failure. A hall is found by walking from the room past
 * the guard without ever stepping back through a guard post that would
 * refuse this character.
 * If that walk grows past GUILD_HALL_MAX_ROOMS the hall has another way
 * in, nothing is closed off, and none of it is reported.
 */
#define GUILD_HALL_MAX_ROOMS 160

#define GUILD_GUARD_POSTS    32

/* ch NULL: nobody is admitted, so every hall is walked. */
static int guild_rooms_behind( CHAR_DATA *ch, ROOM_INDEX_DATA **out, int max );

int guild_closed_rooms( CHAR_DATA *ch, ROOM_INDEX_DATA **out, int max )
{
    if ( ch == NULL || IS_NPC(ch) || out == NULL || max <= 0 )
        return 0;
    return guild_rooms_behind( ch, out, max );
}

/* Every room inside any guild hall: where somebody could not follow.
   The black market dealer never stands in one. */
int guild_hall_rooms( ROOM_INDEX_DATA **out, int max )
{
    if ( out == NULL || max <= 0 )
        return 0;
    return guild_rooms_behind( NULL, out, max );
}

static int guild_rooms_behind( CHAR_DATA *ch, ROOM_INDEX_DATA **out, int max )
{
    ROOM_INDEX_DATA *hall[GUILD_HALL_MAX_ROOMS];
    ROOM_INDEX_DATA *posts[GUILD_GUARD_POSTS];
    int post_count = 0;
    int total = 0;
    int i;

    /* Every post that would turn this character away. A hall can have
       several doors -- the University has three -- and the walk inside
       must not leave through any of them. */
    for ( i = 0; gg_table[i].mob_num != 0 && post_count < GUILD_GUARD_POSTS; i++ )
    {
        ROOM_INDEX_DATA *post;

        if ( ( ch == NULL || !guild_guard_admits( &gg_table[i], ch ) )
        &&   ( post = get_room_index( gg_table[i].room_num ) ) != NULL )
            posts[post_count++] = post;
    }

    for ( i = 0; gg_table[i].mob_num != 0; i++ )
    {
        ROOM_INDEX_DATA *guard_room;
        EXIT_DATA *pexit;
        int door, count, head, j;
        bool open_world = false;

        if ( ch != NULL && guild_guard_admits( &gg_table[i], ch ) )
            continue;
        if ( ( door = guild_guard_door( gg_table[i].cmd ) ) < 0
        ||   ( guard_room = get_room_index( gg_table[i].room_num ) ) == NULL
        ||   ( pexit = guard_room->exit[door] ) == NULL
        ||   pexit->u1.to_room == NULL
        ||   pexit->u1.to_room == guard_room )
            continue;

        /* Another door into a hall already walked. */
        for ( j = 0; j < total; j++ )
            if ( out[j] == pexit->u1.to_room )
                break;
        if ( j < total )
            continue;

        hall[0] = pexit->u1.to_room;
        count = 1;
        for ( head = 0; head < count && !open_world; head++ )
        {
            int d;

            for ( d = 0; d <= DIR_SOUTHWEST; d++ )
            {
                ROOM_INDEX_DATA *next;
                int k;
                bool seen = false;

                if ( hall[head]->exit[d] == NULL
                ||   ( next = hall[head]->exit[d]->u1.to_room ) == NULL )
                    continue;
                for ( k = 0; k < post_count; k++ )
                    if ( posts[k] == next ) { seen = true; break; }
                if ( seen )
                    continue;
                for ( k = 0; k < count; k++ )
                    if ( hall[k] == next ) { seen = true; break; }
                if ( seen )
                    continue;
                if ( count >= GUILD_HALL_MAX_ROOMS )
                {
                    open_world = true;
                    break;
                }
                hall[count++] = next;
            }
        }

        if ( open_world )
            continue;
        for ( j = 0; j < count && total < max; j++ )
            out[total++] = hall[j];
    }

    return total;
}

bool spec_guild_guard( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);
    int i;

    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
 
    if ( !IS_AWAKE(mob) )
	return false;
 
    if (cmd == NULL)
    {
	for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
	{
	    v_next = victim->next_in_room;
 
	    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_TRAITOR)
	    && (victim->position > POS_STUNNED) )
		break;
	}
 
	if ( victim != NULL )
	{
	    snprintf(buf, sizeof(buf),"%s the TRAITOR is in our midst!!! KILL!!!!", victim->name);
	    do_yell( mob, buf );
	    act("$n knocks $N into a wall.", mob, NULL, victim, TO_NOTVICT);
	    act("$n knocks you into a wall.", mob, NULL, victim, TO_VICT);
	    victim->position = POS_STUNNED;
	    if (victim->hit > 10)
		victim->hit = 10;
	    return true;
	}
    }
 
    if (cmd == NULL) return false;
 
    if (IS_NPC(ch)) return false;
 
    for (i=0; gg_table[i].mob_num!=0; i++)
	if ((gg_table[i].mob_num == mob->pIndexData->vnum)
	&& (gg_table[i].room_num == mob->in_room->vnum)
	&& (gg_table[i].cmd == cmd))
	    break;
 
    if (gg_table[i].mob_num == 0) return false;
 
    if (((gg_table[i].class==CLASS_ANY) || (gg_table[i].class==ch->class)) &&
    ((gg_table[i].guild==GUILD_ANY) || (gg_table[i].guild==ch->pcdata->guild)))
    {
	if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_TRAITOR) )
	{
	    snprintf(buf, sizeof(buf),"%s the TRAITOR is in our midst!!! KILL!!!!",
		       ch->name);
	    do_yell( mob, buf );
	    act("$n knocks $N into a wall.", mob, NULL, ch, TO_NOTVICT);
	    act("$n knocks you into a wall.", mob, NULL, ch, TO_VICT);
	    ch->position = POS_STUNNED;
	    if (ch->hit > 10)
		ch->hit = 10;
	    return true;
	}
 
	return false;
    }
 
    act(gg_table[i].msg, mob, NULL, ch, TO_VICT);
    return true;
}
 
 
 
bool spec_guild_clerk( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    int guild, cost;
    char buf[255];
 
    if (cmd != do_join) return false;
 
    if (IS_NPC(ch)) return false;

    /* JOIN SWITCH <guild> [CONFIRM]: one change of guild (abilities.c). */
    {
        char word[MAX_INPUT_LENGTH];
        char *rest = one_argument( arg, word );

        if ( word[0] != '\0' && !str_cmp( word, "switch" ) )
        {
            guild_switch( mob, ch, rest );
            return true;
        }
    }

    /* Monks and necromancers have their class's own guild, from level 6:
       joined to another, their own guildmaster turned them away (review,
       2026-12-01; own_guild_login in abilities.c moves any already in
       one). JOIN SWITCH, above, refuses them with its own rule. */
    if ( ch->class == CLASS_MONK || ch->class == CLASS_NECRO )
    {
        snprintf( buf, sizeof(buf), "$n tells you 'A %s joins no guild here: the %s guild takes "
                  "you in at level 6.'", class_table[ch->class].name,
                  get_guildname( ch->class == CLASS_MONK ? GUILD_MONK : GUILD_NECRO ) );
        act( buf, mob, NULL, ch, TO_VICT );
        return true;
    }
 
    if (ch->level < 3)
    {
	act("$n tells you 'Come back when you are more experienced.'",
	    mob, NULL, ch, TO_VICT);
	return true;
    }
 
    if (ch->pcdata->guild != GUILD_NONE)
    {
	act("$n tells you 'We only accept people who have never"
		     " been in a guild before.'",mob, NULL, ch, TO_VICT);
	if ( !ch->pcdata->guild_switched && ch->pcdata->num_remorts == 0 && ch->level <= 15 )
	    act("$n tells you 'You may change guild once, though: JOIN SWITCH <guild>.'",
		mob, NULL, ch, TO_VICT);
	return true;
    }
 
    if( ch->level > 6 )
    {
      act("$n tells you 'I'm sorry, but you can't join a guild after level 6.'",
	mob,NULL,ch,TO_VICT);
      act("$n whispers to you, 'I'd suggest you start over so you can join one.'",
	mob,NULL,ch,TO_VICT);
      return true;
    }
 
    cost = 1;
 
    if (arg[0] == '\0')
    {
	char price[64];

	/* A price, never a bare number (it read "It will cost you 1"), and
	   a line ending: the tell ran into the prompt. */
	format_price( (long) cost * COPPER_PER_GOLD, price, sizeof(price) );
	snprintf(buf, sizeof(buf), "%s tells you 'It will cost you %s to join a guild.'\n\r",
	    mob->short_descr, price);
	send_to_char(buf, ch);
	return true;
    }
 
    guild = guild_lookup(arg);
    /* Monk and necromancer come with the class; they are not for sale. */
    if ( guild == -1 || guild == GUILD_ANY || guild == GUILD_NONE
      || guild == GUILD_MONK || guild == GUILD_NECRO )
    {
	act("$n tells you 'I am not familiar with that guild.  "
	    "Are they registered?'", mob, NULL, ch, TO_VICT);
	return true;
    }
 
    if (!has_enough_gold(ch, cost))
    {
        act("$n tells you 'You don't have enough money to join a guild.'",
            mob, NULL, ch, TO_VICT);
        return true;
    }

    add_money(ch,-1 * cost);
    ch->pcdata->guild = (sh_int)(guild);
    act("$n tells you 'You are now a member of the $t guild.'",
	mob, get_guildname(guild), ch, TO_VICT);
 
    grant_heros_grip( ch );

    /* One mapping, shared with remort and with the load-time repair,
       rather than an array indexed by a guild number that can be 5. */
    {
        const char *guild_group = guild_group_name( guild );

        if ( guild_group != NULL )
        {
            group_add(ch, guild_group, false);
            snprintf(buf, sizeof(buf),
                "You will receive free introductory training in the %s.\n\r",
                guild_group);
            send_to_char(buf, ch);
        }
    }
 
    return true;
}
 
 
 
/*
 * A pet is priced in gold -- add_money() takes gold -- but the list
 * printed the bare number, and every other shop in the world prints
 * copper as "5g 20s". A level 20 pet listed as "4000" read as forty
 * silver and cost four thousand gold, which is how the pet shop came to
 * be reported as the game stealing gold coins.
 */
static void pet_price( long gold, char *buf, size_t size )
{
    gold = URANGE( 0, gold, 200000L );   /* keeps the multiply in a long */
    format_price( gold * COPPER_PER_GOLD, buf, size );
}

bool spec_pet_shop_owner( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd,
         char *argument)
{
    UNUSED_PARAM(mob);
    char buf[MAX_STRING_LENGTH];
    char price_buf[MAX_INPUT_LENGTH];

    if ( (cmd==NULL) || (ch == NULL) || (ch->in_room == NULL)
    || (!IS_SET(ch->in_room->room_flags, ROOM_PET_SHOP) ) )
	return false;
 
    if ( cmd == do_list)
    {
	ROOM_INDEX_DATA *pRoomIndexNext;
	CHAR_DATA *pet;
	bool found;
 
	pRoomIndexNext = get_room_index( ch->in_room->vnum + 1 );
	if ( pRoomIndexNext == NULL )
	{
	    bug( "Do_list: bad pet shop at vnum %d.", ch->in_room->vnum );
	    send_to_char( "You can't do that here.\n\r", ch );
	    return true;
	}
 
	found = false;
	for ( pet = pRoomIndexNext->people; pet; pet = pet->next_in_room )
	{
	    if ( IS_SET(pet->act, ACT_PET) )
	    {
		if ( !found )
		{
		    found = true;
		    send_to_char( "Pets for sale:\n\r", ch );
		}
		pet_price( 10L * pet->level * pet->level,
		           price_buf, sizeof(price_buf) );
		snprintf(buf, sizeof(buf), "[%2d] %10s - %s\n\r",
		    pet->level,
		    price_buf,
		    pet->short_descr );
		send_to_char( buf, ch );
	    }
	}
	if ( !found )
	    send_to_char( "Sorry, we're out of pets right now.\n\r", ch );
	return true;
    }
 
    if ( cmd == do_buy )
    {
	char arg[MAX_INPUT_LENGTH];
	CHAR_DATA *pet;
	ROOM_INDEX_DATA *pRoomIndexNext;
	ROOM_INDEX_DATA *in_room;
	int cost, roll;
 
	if ( IS_NPC(ch) )
	    return true;
 
	argument = one_argument(argument,arg);
 
	pRoomIndexNext = get_room_index( ch->in_room->vnum + 1 );
	if ( pRoomIndexNext == NULL )
	{
	    bug( "Do_buy: bad pet shop at vnum %d.", ch->in_room->vnum );
	    send_to_char( "Sorry, you can't buy that here.\n\r", ch );
	    return true;
	}
 
	in_room     = ch->in_room;
	ch->in_room = pRoomIndexNext;
	pet         = get_char_room( ch, arg );
	ch->in_room = in_room;
 
	if ( pet == NULL || !IS_SET(pet->act, ACT_PET) )
	{
	    send_to_char( "Sorry, you can't buy that here.\n\r", ch );
	    return true;
	}
 
	if ( ch->pet != NULL )
	{
	    send_to_char("You already own a pet.\n\r",ch);
	    return true;
	}
 
	cost = 10 * pet->level * pet->level;
 
        if (!has_enough_gold(ch, cost))
        {
            send_to_char( "You can't afford it.\n\r", ch );
            return true;
        }
 
	if ( ch->level < pet->level )
	{
	    send_to_char( "You're not powerful enough to master this pet.\n\r",
			 ch );
	    return true;
	}
 
	/* haggle */
 
	roll = number_percent();
 
	if (!IS_NPC(ch) && roll < ch->pcdata->learned[gsn_haggle])
	{
	    cost -= cost / 2 * roll / 100;
	    pet_price( cost, price_buf, sizeof(price_buf) );
	    snprintf(buf, sizeof(buf),"You haggle the price down to %s.\n\r",
	             price_buf);
	    send_to_char(buf,ch);
	    check_improve(ch,gsn_haggle,true,4);
	}
        add_money(ch,-1 * cost);
	pet                     = create_mobile( pet->pIndexData );
	SET_BIT(ch->act, PLR_BOUGHT_PET);
	SET_BIT(pet->act, ACT_PET);
	SET_BIT(pet->affected_by, AFF_CHARM);
	pet->comm = COMM_NOTELL|COMM_NOSHOUT|COMM_NOCHANNELS;
 
	argument = one_argument( argument, arg );
	if ( arg[0] != '\0' )
	{
	    snprintf(buf, sizeof(buf), "%s %s", pet->name, arg );
	    free_string( pet->name );
	    pet->name = str_dup( buf );
	}
 
	snprintf(buf, sizeof(buf), "%sA neck tag says 'I belong to %s'.\n\r",
	    pet->description, ch->name );
	free_string( pet->description );
	pet->description = str_dup( buf );
 
	char_to_room( pet, ch->in_room );
	add_follower( pet, ch );
	SET_CHAR_REF( pet, leader, ch );
	SET_CHAR_REF( ch, pet, pet );
	send_to_char( "Enjoy your pet.\n\r", ch );
	act( "$n bought $N as a pet.", ch, NULL, pet, TO_ROOM );
	return true;
    }
 
    return false;
}
 
 
bool spec_pawn_shop_owner( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *argument)
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    OBJ_DATA *obj;
 
    int cost,roll;
 
    if (cmd == NULL) return false;
 
    if ( (cmd != do_list)  && (cmd != do_buy) &&
	 (cmd != do_value) && (cmd != do_sell) )
	return false;
 
    if (cmd == do_list)
    {
	act("$n tells you 'Sorry, not much to sell today.'", mob, NULL, ch,
			 TO_VICT);
	return true;
    }
 
    if (cmd == do_buy)
    {
	act("$n tells you 'Sorry, sold my last one this morning.'", mob, NULL,
			ch, TO_VICT);
	return true;
    }
 
    if (cmd == do_value)
    {
	one_argument( argument, arg );
 
	if ( arg[0] == '\0' )
	{
	    send_to_char( "Value what?\n\r", ch );
	    return true;
	}
 
	if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
	{
	    act( "$n tells you 'You don't have that item'.",
		mob, NULL, ch, TO_VICT );
	    SET_CHAR_REF( ch, reply, mob );
	    return true;
	}
 
	if (!can_see_obj(mob,obj))
	{
	    act("$n doesn't see what you are offering.",mob,NULL,ch,TO_VICT);
	    return true;
	}
 
	if ( !can_drop_obj( ch, obj ) )
	{
	    act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	    return true;
	}
 
	/* Prices are copper now, so the divisor and the ceiling both
	   move by COPPER_PER_GOLD to go on meaning what they meant. */
	if (obj->cost / (1000L * COPPER_PER_GOLD) > 50000)
	{
	    act("$n tells you 'I can't afford that.'", mob, NULL, ch, TO_VICT);
	    return true;
	}
 
	cost = (int)(obj->cost / (1000L * COPPER_PER_GOLD));
 
	snprintf(buf, sizeof(buf), "$n tells you 'I'll give you between "
		"%d and %d gold coins for $p'.", cost*30, cost*50 );
	act( buf, mob, obj, ch, TO_VICT );
	SET_CHAR_REF( ch, reply, mob );
 
	return true;
    }
 
    if (cmd == do_sell)
    {
	one_argument( argument, arg );
 
	if ( arg[0] == '\0' )
	{
	    send_to_char( "Sell what?\n\r", ch );
	    return true;
	}
 
	if ( ( obj = get_obj_carry( ch, arg ) ) == NULL )
	{
	    act( "$n tells you 'You don't have that item'.",
		mob, NULL, ch, TO_VICT );
	    SET_CHAR_REF( ch, reply, mob );
	    return true;
	}
 
	if ( !can_drop_obj( ch, obj ) )
	{
	    act( "You can't let go of $p.", ch, obj, NULL, TO_CHAR );
	    return true;
	}
 
	if (!can_see_obj(mob,obj))
	{
	    act("$n doesn't see what you are offering.",mob,NULL,ch,TO_VICT);
	    return true;
	}
 
	/* Prices are copper now, so the divisor and the ceiling both
	   move by COPPER_PER_GOLD to go on meaning what they meant. */
	if (obj->cost / (1000L * COPPER_PER_GOLD) > 50000)
	{
	    act("$n tells you 'I can't afford that.'", mob, NULL, ch, TO_VICT);
	    return true;
	}
 
	cost = (int)(obj->cost / (1000L * COPPER_PER_GOLD));
	cost *= number_range(30, 50);
 
	/* won't buy rotting goods */
	if ( obj->timer )
	{
	    act( "$n looks uninterested in $p.", mob, obj, ch, TO_VICT );
	    return true;
	}
 
	act( "$n sells $p.", ch, obj, NULL, TO_ROOM );
	/* haggle */
	roll = number_percent();
	if (!IS_NPC(ch) && roll < ch->pcdata->learned[gsn_haggle])
	{
	    send_to_char("You haggle with the shopkeeper.\n\r",ch);
	    cost = (int)(cost * 1.1);
	    check_improve(ch,gsn_haggle,true,4);
	}
	snprintf(buf, sizeof(buf), "You sell $p for %d gold piece%s.",
	    cost, cost == 1 ? "" : "s" );
	act( buf, ch, obj, NULL, TO_CHAR );
        add_money(ch,cost);
 
	extract_obj( obj );
 
	return true;
    }
 
    return false;
}
 
 
bool spec_castle_guard( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);
    struct cg_struct {
	   int mob_num;         /* Mobs vnum                    */
	   int room_num;        /* Room number where effective  */
	   DO_FUN *cmd;         /* Command to block             */
	   int castle;          /* Castle to allow              */
	   char msg[255];       /* Message to send character when cmd blocked*/
	   } cg_table[] =
	{

	  { 9900,       9903,   do_north,       CASTLE_VALHALLA,
	  "$n steps infront of you with his arms crossed on his chest." },
 
	  { 9901,       9906,   do_north,       CASTLE_VALHALLA,
	  "$n glares at you with his evil red eyes, daring you to pass."},
 
	  { 9904,       9924,   do_north,       CASTLE_VALHALLA,
	  "$n draws his large sword with godlike quickness and bars your way." },
 
 
	  { 0, 0, NULL, 0, ""}
	};
 
    int i;
 
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    DESCRIPTOR_DATA *d;
 
    if ( !IS_AWAKE(mob) )
	return false;
 
    if (cmd == NULL)
    {
	for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
	{
	    v_next = victim->next_in_room;
 
	    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_TRAITOR)
	    && (victim->position > POS_STUNNED) )
		break;
	}
 
	if ( victim != NULL )
	{
	    snprintf(buf, sizeof(buf),"%s the TRAITOR is in our midst!!! KILL!!!!",
				 victim->name);
	    do_yell( mob, buf );
	    act("$n knocks $N into a wall.", mob, NULL, victim, TO_NOTVICT);
	    act("$n knocks you into a wall.", mob, NULL, victim, TO_VICT);
	    victim->position = POS_STUNNED;
	    if (victim->hit > 10)
		victim->hit = 10;
	    return true;
	}
    }
 
    if (cmd == NULL) return false;
 
    if (IS_NPC(ch)) return false;
 
    for (i=0; cg_table[i].mob_num!=0; i++)
	if ((cg_table[i].mob_num == mob->pIndexData->vnum)
	&& (cg_table[i].room_num == mob->in_room->vnum)
	&& (cg_table[i].cmd == cmd))
	    break;
 
    if (cg_table[i].mob_num == 0) return false;
 
    if ( (cg_table[i].cmd==cmd) && (cg_table[i].castle==ch->pcdata->castle))
    {
	if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_TRAITOR) )
	   {
	    snprintf(buf, sizeof(buf),"%s the TRAITOR is in our midst!!! KILL!!!!",
		       ch->name);
	    do_yell( mob, buf );
	    act("$n knocks $N into a wall.", mob, NULL, ch, TO_NOTVICT);
	    act("$n knocks you into a wall.", mob, NULL, ch, TO_VICT);
	    ch->position = POS_STUNNED;
	    if (ch->hit > 10)
		ch->hit = 10;
	    return true;
	}
 
	return false;
    }
 
    act(cg_table[i].msg, mob, NULL, ch, TO_VICT);
 
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *listener;

        listener = d->original ? d->original : d->character;

        if ( d->connected == CON_PLAYING &&
             d->character != ch &&
             !IS_NPC(listener) &&
             !IS_SET(listener->comm,COMM_NOCASTLE) &&
             !IS_SET(listener->comm,COMM_QUIET) &&
             cg_table[i].castle == listener->pcdata->castle)
        {
            act_new_cstr("$n castle chats '$t just tried to enter the castle!'",
                    mob,ch->name,d->character,TO_VICT,POS_DEAD);
        }
    }
 
    return true;
}
 
 
bool spec_castle_guard_agg( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);
    struct {
	   int mob_num;         /* Mobs vnum                    */
	   int castle;          /* Castle to allow              */
	   } cg_table[] =
	{
	   { 9905, CASTLE_VALHALLA },
	   { 9906, CASTLE_VALHALLA },
	   { 9907, CASTLE_VALHALLA },
	   { 9908, CASTLE_VALHALLA },
	   { 9909, CASTLE_VALHALLA },
	   { 9910, CASTLE_VALHALLA },
           {15475, CASTLE_FORSAKEN },
	   {    0, 0 }
	};
 
    int my_castle;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    DESCRIPTOR_DATA *d;
    int i;
 
    if (cmd != NULL)
	return false;
 
    my_castle = -1;
    for (i = 0; cg_table[i].mob_num != 0; i++)
	if (cg_table[i].mob_num == mob->pIndexData->vnum)
	{ my_castle = cg_table[i].castle;    break; }
 
    if (my_castle == -1)
	return false;

    /* A sleeping, charmed or already-fighting guard does not cry the
       alarm and charge, nor at somebody it cannot see (review, Dec 4,
       2026): it struck from its sleep and through invisibility. */
    if ( mob->in_room == NULL || !IS_AWAKE(mob) || mob->fighting != NULL
    ||   IS_AFFECTED(mob, AFF_CHARM) )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
 
	if ( !IS_NPC(victim) && victim->pcdata->castle != my_castle
	&& !IS_IMMORTAL(victim) && can_see( mob, victim ) )
	    break;
    }
 
    if (victim == NULL )
	return false;
 
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	CHAR_DATA *member;
 
	member = d->original ? d->original : d->character;
 
	if ( d->connected == CON_PLAYING &&
	     d->character != ch &&
	     !IS_NPC(member) &&
	     !IS_SET(member->comm,COMM_NOCASTLE) &&
	     !IS_SET(member->comm,COMM_QUIET) &&
	     cg_table[i].castle == member->pcdata->castle)
	{
	    if (cg_table[i].castle == CASTLE_OUTCAST)
		act_new_cstr("$n castle chats '$t is invading the ruins!'",
		    mob,victim->name,d->character,TO_VICT,POS_DEAD);
	    else
		act_new_cstr("$n castle chats '$t is inside the castle!'",
		    mob,victim->name,d->character,TO_VICT,POS_DEAD);
	}
    }
    if (cg_table[i].castle == CASTLE_OUTCAST)
    {
	do_yell(mob, "There is an intruder, slay the unbelievers!");
    } else
    {
	do_yell(mob, "We have an intruder in the castle!");
    }
    multi_hit( mob, victim, TYPE_UNDEFINED );
 
    return true;
}
 
 
bool spec_xp_converter( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);
    char buf[MAX_STRING_LENGTH];
  int xp = 0;
  int practices = 0;
 
   if( cmd == NULL) return false;
   if( cmd != do_exchange) return false;
   if(ch->level < LEVEL_HERO) return false;

   if( ch->practice >= SHRT_MAX )
   {
     send_to_char("You cannot retain any more practices.\n\r",ch);
     return true;
   }

   ch->level = sh_int_clamp( ch->level - 1 );
   xp = (int)(next_xp_level(ch) + 5000); 
   ch->level = sh_int_clamp( ch->level + 1 );

   if( ch->exp >= xp )
   {
     practices = UMIN(dice(1,3) + 4, SHRT_MAX - ch->practice);
     snprintf(buf, sizeof(buf),"$N gives you %d practices for your experience.",practices);
     act( buf, ch, NULL, mob, TO_CHAR    );
     ch->practice = (sh_int)(ch->practice + practices);
     ch->exp -= 5000;
     playlog_exp_as( "exchange" );
     playlog_exp( ch, -5000, false );
     save_char_obj(ch);
   }
   else
   {
     snprintf(buf, sizeof(buf), "You need %ld experience points for an exchange.\n\r",
	      xp - ch->exp );
     send_to_char( buf, ch );
     return true;
   }
 
   return true;
 
 
}
 
 
/*
 * Routines for the social club.
 * If the social club ever changes numbers, be sure to change
 * the CLUB_ENTRANCE define.
 */
#define CLUB_ENTRANCE   80
#define CLUB_BAR        87
#define CLUB_DANCEFLOOR 84
bool spec_club_bouncer( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    ROOM_INDEX_DATA *to_room;
 
    if ( !IS_AWAKE(mob) )
	return false;
 
    if (mob->in_room->vnum != CLUB_ENTRANCE)
	return false;
 
    if (cmd == NULL || cmd == do_south)
    {
	if (cmd != NULL)
	{
	    if ( !IS_NPC(ch)
	    && ( IS_SET(ch->act, PLR_TRAITOR) ||
		 IS_SET(ch->act, PLR_WANTED)))
		victim = ch;
	    else
		victim = NULL;
	}
	else
	{
	    for ( victim = mob->in_room->people;
		  victim != NULL;
		  victim = v_next )
	    {
		v_next = victim->next_in_room;
 
		if ( !IS_NPC(victim)
		&& ( IS_SET(victim->act, PLR_TRAITOR) ||
		     IS_SET(victim->act, PLR_WANTED)))
		    break;
	    }
	}
 
	if ( victim != NULL )
	{
	    EXIT_DATA *north_exit = victim->in_room->exit[DIR_NORTH];
	    if ( north_exit == NULL || north_exit->u1.to_room == NULL )
	        return false;  /* no north exit to throw them out of */
	    to_room = north_exit->u1.to_room;
 
	    act("$n notices that $N is one of the undesireables and "
		"lets him know about it.", mob, NULL, victim, TO_NOTVICT);
	    act("$n yells at you 'Hey, we run a peaceful club here."
		"  We don't want you here!'", mob, NULL, victim, TO_VICT);
	    act("$n picks $N up and throws him out the door.",
		mob, NULL, victim, TO_NOTVICT);
	    act("$n shows you the door.", mob, NULL, victim, TO_VICT);
 
	    char_from_room(victim);
	    char_to_room( victim, to_room );
 
	    act("$n lands on his butt after being thrown out of the club.",
		victim, NULL, victim, TO_ROOM);
 
	    victim->position = POS_SITTING;
 
	    return (victim==ch && cmd==do_south);
	}
    }
 
    if (cmd == NULL) return false;
 
    return false;
}
 
 
bool spec_club_clerk( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);

    if ( !IS_AWAKE(mob) )
        return false;
 
    if (mob->in_room->vnum != CLUB_ENTRANCE)
	return false;
 
    if (cmd != do_south)
	return false;
 
    /* No NPCs in the club */
    if (IS_NPC(ch))
	return true;
 
    if (!has_enough_gold(ch, 10))
    {
        act("$n wants to enter the club but $e is to broke.",
                ch, NULL, ch, TO_ROOM);
	send_to_char("The clerk tells you, 'You don't have the "
			"10 coins for the cover charge.'\n\r",ch);
	return true;
    }
 
    /* take the money from the patron and let them in */
    add_money(ch,-10);
 
    send_to_char("You give the clerk the 10 coin cover charge "
		 "and enter the elevator.\n\r", ch);
 
    move_char(ch, DIR_SOUTH, true);
 
    return true;
}
 
bool spec_club_bartender( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);
    int action;
 
    if (cmd == NULL)
    {
	action = number_range(1, 100);
 
	if (action < 5)
	{
	    act("$n does a fancy juggling act with the bar glasses.",
		mob, NULL, mob, TO_ROOM);
	    return true;
	}
	if (action < 10)
	{
	    act("$n wipes the bar down while he is waiting for a customer.",
		mob, NULL, mob, TO_ROOM);
	    return true;
	}
	if (action < 15)
	{
	    act("$n starts singing to the music.",
		mob, NULL, mob, TO_ROOM);
	    return true;
	}
	if (action < 20)
	{
	    act("You start to laugh as $n starts dancing behind the bar.",
		mob, NULL, mob, TO_ROOM);
	    return true;
	}
	if (action < 25)
	{
	    act("$n pulls out a mirror and checks his hair.",
		mob, NULL, mob, TO_ROOM);
	    return true;
	}
	return false;
    }
 
    if (cmd == do_buy)
    {
	if (get_age(ch) < 21)
	{
	    if (ch->level < LEVEL_IMMORTAL)
	    {
		act("$n tells you, 'Take that lousy fake ID someplace else.'",
			mob, NULL, ch, TO_VICT);
		act("$n cards $N and $N is BUSTED!",
			mob, NULL, ch, TO_NOTVICT);
		return true;
	    } else
	    {
		act("You manage to slip your fake ID past $n.",
			mob, NULL, ch, TO_VICT);
		act("$N manages to slip a fake ID pas $n.",
			mob, NULL, ch, TO_NOTVICT);
		return false;
	    }
	}
    }
 
    return false;
}
 
 
bool spec_club_dj( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    static int cur_line=0;
 
    char song_list[][100] =
    {
	"If you see a faded sign at the side of the road that says\n\r",
	"15 miles to the....Love Shack!  Love Shack yeah\n\r",
	"I'm headin' down the Atlanta highway, lookin' for the love getaway\n\r",
	"Heading for the love getaway, love getaway\n\r",
	"I got me a car, it's as big as a whale and we're headin' on down\n\r",
	"To the Love Shack\n\r",
	"I got me a Chrysler, it seats about 20\n\r",
	"So hurry up and bring your jukebox money\n\r",
	"The Love Shack is a little old place where we can get together\n\r",
	"Love Shack baby, Love shack bay-bee.\n\r",
	"Love baby, that's where it's at.  Ooo love baby,\n\r",
	"That's where it's at.\n\r",
	"Sign says...Woo..Stay away fools,\n\r",
	"Cause love rules at the Love Shack!\n\r",
	"Well it's set way back int eh middle of a field,\n\r",
	"Just a funky old shack and I gotta get back\n\r",
	"Glittler on the mattress\n\r",
	"Glittler on the highway\n\r",
	"Glitter onthe front porch\n\r",
	"Glitter on the hallway\n\r",
	"The Love Shack is a little old place where we can get together\n\r",
	"Love Shcak baby! Love Shack that's where it's at!\n\r",
	"Huggin' and a kissin', dancin' and a lovin',\n\r",
	"wearin' next to nothing Cause it's hot as an oven\n\r",
	"The whole shack shimmies!\n\r",
	"The whole shack shimmies when everybody's\n\r",
	"When everybody's movin' around and around and around!\n\r",
	"Everybody's movin', everybody's groovin' baby!\n\r",
	"Folks linin' up outside just to get down\n\r",
	"Everybody's movin', everybody's groovin' baby\n\r",
	"Funky little shack!  Funky little shack!\n\r",
	"Hop in my Chrysler, it's as big as a whale and\n\r",
	"and it's about to set sail!\n\r",
	"I got me a car, it seats about 20\n\r",
	"So hurry up and bring your jukebox money.\n\r",
	"Bang bang bang on the door baby!\n\r",
	"Knock a little louder baby!\n\r",
	"Bang bang bang on the door baby!\n\r",
	"I can't hear you\n\r",
	"Your What?...Tin roof, ruster!\n\r",
	"Love shack, baby Love shack!\n\r",
	"Love baby, that's where it's at\n\r",
	"Huggin' and a kissin', dancin' and lovin' at the love shack!\n\r",
	""
    };
 
    if (cmd == NULL)
    {
	if (song_list[++cur_line][0] == '\0')
	    cur_line = 0;
 
	send_to_room(song_list[cur_line], mob->in_room->vnum);
	send_to_room(song_list[cur_line], CLUB_DANCEFLOOR);
	return true;
    }
 
    return false;
}
 
/*
 * Herbie's visit, from the beating of wings to the last word back home.
 *
 * spec_paramedic and the immortal HERBIE command both come through here. A
 * player being able to tell which one they got defeats the point of giving
 * saints the command, and two copies of a dozen act() lines were never
 * going to stay identical.
 */
void herbie_visit( CHAR_DATA *mob, CHAR_DATA *victim )
{
    ROOM_INDEX_DATA *home_room;
    bool travelled;
    int pulses;
    int sn;

    if ( mob == NULL || victim == NULL
      || mob->in_room == NULL || victim->in_room == NULL )
        return;

    home_room = mob->in_room;
    travelled = ( home_room != victim->in_room );

    if ( travelled )
    {
        act("$n says, 'I am needed!' and takes to the sky.",
            mob, NULL, NULL, TO_ROOM);
        char_from_room(mob);
        char_to_room(mob, victim->in_room);
    }

    act("You hear the beating of mighty wings. Looking up you see...",
        mob, NULL, NULL, TO_ROOM);
    act("An angelic figure with beautiful white wings lands in front of $N.",
        mob, NULL, victim, TO_NOTVICT);

    if ( victim->position == POS_SLEEPING )
        do_wake(mob, victim->name);

    act("An angelic figure with beautiful white wings lands in front of you.",
        mob, NULL, victim, TO_VICT);
    act("$n looks at $N.", mob, NULL, victim, TO_NOTVICT);
    act("$n looks at you.", mob, NULL, victim, TO_VICT);
    act("$n says, 'Hmm. Ya know, bleeding all over the place isn't very polite.'",
        mob, NULL, victim, TO_VICT);
    act("$n says, 'Someone eventually has to clean up the mess!'",
        mob, NULL, victim, TO_VICT);
    act("$n says, 'Can't have that now, can we?'",
        mob, NULL, victim, TO_VICT);
    act("$n says to $N, 'Can't have you bleeding all over the place like that.'",
        mob, NULL, victim, TO_NOTVICT);

    victim->hit = victim->max_hit;
    update_pos( victim );
    send_to_char("A warm feeling fills your body.\n\r", victim);

    /*
     * One pulse of restore mana is dice(5,10) and it says so each time, so
     * how much of the screen this fills follows how empty the caster was.
     * Capped, because fifteen thousand mana would otherwise scroll for a
     * very long time; whatever the cap leaves is topped up quietly.
     */
    sn = skill_lookup("restore mana");
    if ( sn >= 0 )
    {
        for ( pulses = 0; pulses < 12; pulses++ )
        {
            (*skill_table[sn].spell_fun) (sn, mob->level, mob, victim);
            if ( victim->mana >= victim->max_mana )
                break;
        }
        victim->mana = victim->max_mana;
    }

    sn = skill_lookup("refresh");
    if ( sn >= 0 )
        (*skill_table[sn].spell_fun) (sn, mob->level, mob, victim);

    act("$n says, 'Well, I have to be off, others to heal ya know.'",
        mob, NULL, victim, TO_ROOM);
    act("$n says, 'A piece of advice....try getting hit less!' $n smiles.",
        mob, NULL, victim, TO_ROOM);
    act("With a mighty beating of wings, $e disappears into the sky.",
        mob, NULL, victim, TO_ROOM);

    if ( travelled )
    {
        char_from_room(mob);
        char_to_room(mob, home_room);
        act("$n says, 'Ahhh. Another mortal patched up. Tis a good feeling.'",
            mob, NULL, NULL, TO_ROOM);
    }
}


bool spec_paramedic( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
  UNUSED_PARAM(ch);
  UNUSED_PARAM(arg);
  CHAR_DATA *vch;
  CHAR_DATA *most_hurt = NULL;
  LIST_ITERATOR iter;
  int health_percent;
  int lowest_health_percent = 101;
  int missing_hit;
  int most_missing_hit = -1;
  int chance;
  int chancez;
  char buf[MAX_STRING_LENGTH];
 
  if ( cmd != NULL || mob == NULL || mob->in_room == NULL
  ||   mob->fighting != NULL )
	return false;

  /* Test worlds turn the random visit off (TOC_NO_HERBIE, set by
     tests/live_mud.py): it heals the most hurt player in the world, and
     a test that set somebody to one hit point was healed before its next
     command (CI, 2026-11-03). Staff's HERBIE still sends him. */
  if ( getenv( "TOC_NO_HERBIE" ) != NULL )
	return false;
 
  chancez = number_percent();

  if( chancez < 95 )
      return false;


  FOR_EACH_CHARACTER( iter, vch )
  {
     if ( IS_NPC(vch) || IS_IMMORTAL(vch)
     ||   vch->desc == NULL || vch->desc->connected != CON_PLAYING
     ||   vch->in_room == NULL
     ||   IS_SET(vch->in_room->room_flags, ROOM_DT)
     ||   vch->battleticks > 0 || vch->position == POS_FIGHTING
     ||   vch->position == POS_DEAD || IS_AFFECTED2(vch, AFF2_GHOST)
     ||   vch->max_hit <= 0 )
       continue;

     health_percent = pool_percent( UMAX(0, vch->hit), vch->max_hit );
     if ( health_percent >= 50 )
       continue;

     missing_hit = vch->max_hit - vch->hit;
     if ( health_percent < lowest_health_percent
     || ( health_percent == lowest_health_percent
       && missing_hit > most_missing_hit ) )
     {
	lowest_health_percent = health_percent;
	most_missing_hit = missing_hit;
	most_hurt = vch;
     }
  }

  chance=0; 

  if(most_hurt != NULL)
  {
     if (most_hurt->level > 15)
         chance = 97;

     if (most_hurt->level > 22)
         chance = 98;

     if (most_hurt->level > 30)
         chance = 99;

     /* A clover's luck brings the angel sooner (holiday.c). */
     if ( chance > 0 )
         chance -= CLOVER_HERBIE_STEP * clover_luck( most_hurt );

     if( chancez < chance )
         return false;

     snprintf(buf, sizeof(buf),"%s has been touched by an angel.",most_hurt->name);
     wizinfo(buf,65);
     herbie_visit( mob, most_hurt );
     /* Wings of Mercy: only this natural visit, never staff's HERBIE. */
     if ( most_hurt->in_room != NULL && !IS_NPC(most_hurt) )
         achievement_record_event( most_hurt, ACHIEVEMENT_EVENT_WINGS_OF_MERCY, true );
  }
  else
    return false;
 
  return true;
}
 
 
bool spec_quest_master( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *argument )
{
    UNUSED_PARAM(mob);
    OBJ_DATA *obj = NULL, *obj_next;
  char buf[MAX_STRING_LENGTH];
  char arg[MAX_INPUT_LENGTH];
  int  seeker = 0;
  int assign = 0, holder_1 = 0, holder_2 = 0;
  bool found = false;
 
   if( cmd == NULL) return false;
   if( IS_NPC(ch) ) return false;
 
   if(ch->level < 50 || ch->level >= 51) return false;
 
   if( (cmd != do_heroquest) && (cmd != do_retrieved) && (cmd != do_endquest) &&
	  (cmd != do_listclue) && (ch->pcdata->on_quest) )
       return false;
 
   if( cmd == do_heroquest )
   {
     if(ch->pcdata->on_quest)
     {
       send_to_char("Your already on a quest!\n\r",ch);
       return true;
     }
 
      if(!(ch->pcdata->quest_pause < current_time - 7*24*60*60))
      {
	long quest_timer = ch->pcdata->quest_pause - (current_time - 7*24*60*60);
	long quest_day = quest_timer / 86400;
	long quest_hour = (quest_timer - (quest_day * 86400)) / 3600;
	long quest_min = (quest_timer - (quest_day * 86400) - (quest_hour * 3600) ) / 60;
	send_to_char("The Master refuses your offer to quest.\n",ch);
        snprintf(buf, sizeof(buf),
                 "Come back in %ld days %ld hours %ld minutes Real Time.\n\r",
                 quest_day, quest_hour, quest_min);
	send_to_char(buf,ch);
	return true;
      }
      else
	ch->pcdata->quest_pause = 0;
 
     SET_CHAR_REF( ch, master, NULL );
     SET_CHAR_REF( ch, leader, NULL );
     SET_BIT(ch->act,PLR_NOFOLLOW);
     free_string(ch->pcdata->title);
     ch->pcdata->title = str_dup(" is (HERO QUESTING) <Nochanneled>");
     ch->pcdata->title_custom = false;   /* a level-up may replace it */
 
     send_to_char("You now embark on a quest for the honor of becoming a Hero.\n\r",ch);
     send_to_char("Your tasks will not be easy. Remember to check the help file on\n\r",ch);
     send_to_char("heroquests if ya get stumped. It won't give ya any answers but it might\n\r",ch);
     send_to_char("joggle your memory enough for you to solve the riddles.\n\r",ch);
     send_to_char("Good luck! Your on your own from here. And remember, ending a Hero Quest\n\r",ch);
     send_to_char("is costly, so do your best to finish it.\n\r",ch);
     snprintf(buf, sizeof(buf),"%s has embarked on a Hero Quest.", ch->name);
     send_info(buf);
     ch->pcdata->on_quest = true;
     /* A source immunity_sources counts, so it is given again at every
        login (immunity_rebuild) and outlives a magic ward wearing off. */
     SET_BIT(ch->imm_flags, IMM_MAGIC);

     /* assign quest items, give first clue */
     for(holder_1 = 0; holder_1 < 10; holder_1++)
     {
       assign = number_range(0, hero_quest_table_count() - 1);
 
       for(holder_2 = 0; holder_2 < 10; holder_2++)
	 if( ch->pcdata->questor[holder_2] == quest_table[assign].quest_item)
	   found = true;
 
       if(found)
	  --holder_1;
       else
	 ch->pcdata->questor[holder_1] = quest_table[assign].quest_item;
 
       found = false;
     }

      for(holder_1 = 0; holder_1 < 10; holder_1++)
	  if(ch->pcdata->questor[holder_1] > 0)
	    break;

       send_hero_quest_clue(ch, ch->pcdata->questor[holder_1], true);
       save_char_obj(ch);
       return true;
   }
	       /* may replace with do_give */
   if( cmd == do_retrieved)
   {
     if(!ch->pcdata->on_quest)
     {
       send_to_char("Your not on a quest!\n\r",ch);
       return false;
     }

     argument = one_argument( argument, arg );
 
     if( ( obj = get_obj_here(ch, arg) ) == NULL )
     {
       send_to_char("You don't have that item",ch);
       return true;
     }
 
     for(holder_1 = 0; holder_1 < 10; holder_1++)
     {
       seeker = ch->pcdata->questor[holder_1];
       if(seeker > 0)
	 break;
     }
 
/*     if(seeker == NULL)*/

/* Above line commented out because it gives a pointer error
   and replaced with the below if statement - Rico */

     if (!seeker)
     {
       send_to_char("You are not on a hero quest.\n\r",ch);
       return true;
     }
 
     if(obj->pIndexData->vnum == seeker)
     {
	extract_obj(obj);
	ch->pcdata->questor[holder_1] = 0;
	send_to_char("\n\rCongratulations! The clue for your next item is:\n\r\n\r",ch);
 
	if(holder_1 + 1 > 9)
	{
	  for(holder_1 = 0; holder_1 < 10; holder_1++)
	    ch->pcdata->questor[holder_1] = 0;
	  ch->pcdata->on_quest = false;
 
	  send_to_char("Congratulations. It's not an easy task to complete a Hero Quest!\n\r",ch);
	  send_to_char("You should feel great pride for what you have accomplishment.\n\r",ch);
	  snprintf(buf, sizeof(buf),"%s has completed a Hero Quest!!!!",ch->name);
	  send_info(buf);
	  ch->level = 51;
	  advance_level(ch,false);
	  /* Off only if nothing else gives it (on_quest is false now). */
	  immunity_lift( ch, IMM_MAGIC, NULL );
	  REMOVE_BIT(ch->act, PLR_NOFOLLOW);
	  save_char_obj(ch);
	  return true;
	}
 
	send_hero_quest_clue(ch, ch->pcdata->questor[holder_1 + 1], false);
	save_char_obj(ch);
	return true;
     }
     else
     {
       send_to_char("That is not the correct Item. Please continue your quest.\n\r",ch);
       return true;
     }
   }
 
   if( cmd == do_listclue )
   {
     if(!ch->pcdata->on_quest)
     {
       send_to_char("Your not on a quest!\n\r",ch);
       return false;
     }

      for(holder_1 = 0; holder_1 < 10; holder_1++)
	  if(ch->pcdata->questor[holder_1] > 0)
	    break;
 
     if( holder_1 >= 10 || ch->pcdata->questor[holder_1] <= 0 )
     {
       send_to_char("Somethings not right, get an Immortal.\n\r",ch);
       return true;
     }
     else
     {
       send_hero_quest_clue(ch, ch->pcdata->questor[holder_1], true);
       return true;
     }
   }
 
   if( cmd == do_endquest )
   {
     if(!ch->pcdata->on_quest)
     {
       send_to_char("Your not on a quest!\n\r",ch);
       return false;
     }

     send_to_char("ZZZZZZZZZZZZZAAAAAAAAAAAAAPPPPPPPPPPPPPPPPPPPPP!!!!!!!!!!\n\r",ch);
     found = false;
     while(!found)
     {
       switch(dice(1,4) )
       {
	 case 1:
	 if( ch->carrying != NULL )
	 {
	  for ( obj = ch->carrying; obj != NULL; obj = obj_next )
	  {
	    obj_next = obj->next_content;
	    extract_obj( obj );
	  }
	  found = true;
	  send_to_char("All your equipment has been revoked.\n\r",ch);
	 }
	 break;
	 case 2:
	 if(ch->train > 2)
	 {
	   ch->train = sh_int_clamp( ch->train - 2 );
	   send_to_char("You have lost some training sessions.\n\r",ch);
	   found = true;
	 }
	 break;
	 case 3:
	 if( ch->practice > 5)
	 {
	   ch->practice = sh_int_clamp( ch->practice - 5 );
	   send_to_char("You have lost some practices.\n\r",ch);
	   found = true;
	 }
	 break;
	 case 4:
	 if( number_percent () > 50 )
	 {
	  int lost;

	  lost = number_range(0, MAX_STATS - 1);
	  ch->perm_stat[lost] = (sh_int)UMAX(3, ch->perm_stat[lost] - 2);
	  send_to_char("One of your stats has been reduced.\n\r",ch);
	  found = true;
	 }
	 else
	 {
	   ch->pcdata->perm_hit = UMAX(1,
	       ch->pcdata->perm_hit - 20);
	   ch->max_hit = (int)UMAX(1, ch->max_hit - 20);
	   ch->hit = (int)URANGE(1, ch->hit - 20, ch->max_hit);
	   send_to_char("You have lost some hit points.\n\r",ch);
	   found = true;
	 }
	 break;
       }
     }
     ch->pcdata->on_quest = false;

     ch->pcdata->quest_pause = current_time;

     for(holder_1 = 0; holder_1 < 10; holder_1++)
	ch->pcdata->questor[holder_1] = 0;

     snprintf(buf, sizeof(buf),"%s has shamefully QUIT a Hero Quest.",ch->name);
     send_info(buf);
     free_string(ch->pcdata->title);
     ch->pcdata->title = str_dup(" has not lived up to the challenge!");
     ch->pcdata->title_custom = false;   /* a level-up may replace it */
     /* Off only if nothing else gives it (on_quest is false now): a
        baura or a worn ward keeps it (review, 2026-11-22). */
     immunity_lift( ch, IMM_MAGIC, NULL );
     REMOVE_BIT(ch->act, PLR_NOFOLLOW);
     save_char_obj(ch);
     return true;
   }

   return false;
}
 
bool spec_monk( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    CHAR_DATA *victim;
    CHAR_DATA *v_next;
    int chance;
 
    if ( cmd != NULL)
	   return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    chance = mob->level + 50;
 
    if(number_percent () > chance)
	 return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    for ( ;; )
    {
        DO_FUN *skill_fn  = NULL;
        char   *skill_arg = NULL;
        int     min_level = 0;
        int     tries     = 0;

        while ( tries++ < 200 )
        {
            switch ( number_range( 0, 17 ) )
            {
            case  1: min_level = 18; skill_fn = do_blinding_fists; skill_arg = victim->name; break;
            case  2: min_level = 20; skill_fn = do_stunning_blow;  skill_arg = victim->name; break;
            case  3: min_level = 21; skill_fn = do_steel_fist;     skill_arg = mob->name;    break;
            case  4: min_level = 24; skill_fn = do_fists_of_fury;  skill_arg = victim->name; break;
            case  5: min_level = 25; skill_fn = do_iron_skin;      skill_arg = mob->name;    break;
            case  6: min_level = 35; skill_fn = do_crane_dance;    skill_arg = victim->name; break;
            default: min_level = 15; skill_fn = do_nerve_damage;   skill_arg = victim->name; break;
            }

            if ( mob->level >= min_level )
                break;

            skill_fn = NULL;
        }

        if ( skill_fn == NULL )
            break;   /* no appropriate skill found within 200 tries */

        skill_fn( mob, skill_arg );
        break;
    }
    return true;

}

bool spec_cast_necro( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    /* Silenced (Throat Jab): no spell, no breath (abilities_round.c). */
    if ( is_silenced( mob ) )
	return false;
    UNUSED_PARAM(ch);
    UNUSED_PARAM(arg);
    char *spell __attribute__((unused)) = NULL;
    CHAR_DATA *victim;
    CHAR_DATA *v_next;

    int sn;
 
    if ( cmd != NULL)
	return false;
 
    if ( mob->position != POS_FIGHTING )
	return false;
 
    for ( victim = mob->in_room->people; victim != NULL; victim = v_next )
    {
	v_next = victim->next_in_room;
	if ( victim->fighting == mob && number_bits( 2 ) == 0 )
	    break;
    }
 
    if ( victim == NULL )
	return false;
 
    for ( ;; )
    {
	int min_level;
 
	switch ( number_bits( 4 ) )
	{
	case  0: min_level =  0; spell = spec_no_blind_room( mob ) ? "magic missile" : "blindness"; break;
	case  1: min_level =  3; spell = "magic missile";      break;
	case  2: min_level =  7; spell = "weaken";             break;
	case  3: min_level =  9; spell = "chill touch";        break;
	case  4: min_level = 13; spell = "skeletal hands";     break;
	case  6: min_level = 15; spell = "vampiric touch";     break;
	case  5: min_level = 16; spell = "shock sphere";       break;
	case  7: min_level = 18; spell = "cause serious";      break;
	case  8: min_level = 19; spell = "dust devil";         break;
	case  9: min_level = 20; spell = "evil eye";           break;
	case 10: min_level = 21; spell = "icicle";	       break;
	case 11: min_level = 22; spell = "curse";	       break;
	case 12: min_level = 27; spell = "moonbeam";	       break;
	case 13: min_level = 28; spell = "energy drain";       break;
	case 14: min_level = 35; spell = "cone of cold";       break;
	case 15: min_level = 38; spell = "maze";	       break;
	case 16: min_level = 40; spell = "neutrality field";   break;
	case 17: min_level = 42; spell = "tentacles";          break;
	default: min_level = 44; spell = "vortex";             break;
	}
 
	if ( mob->level >= min_level )
	    break;
    }
 
    if ( ( sn = skill_lookup( spell ) ) < 0 )
	return false;
    (*skill_table[sn].spell_fun) ( sn, mob->level, mob, victim );
    return true;
}



/*
 * spec_banker: gives the bank mob personality.
 *
 * Periodic (cmd==NULL): occasionally greets players or performs idle actions.
 * On banking commands (deposit/withdraw/balance/convert): refuses service
 *   outright if the player is an active PKer (pk_state == 1).
 */
bool spec_banker( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    UNUSED_PARAM(arg);

    /* ------------------------------------------------------------------ */
    /* Periodic idle tick -- no command being processed                    */
    /* ------------------------------------------------------------------ */
    if ( cmd == NULL )
    {
        CHAR_DATA *rch;
        bool has_player = false;

        if ( !IS_AWAKE(mob) || mob->in_room == NULL )
            return false;

        /* Only behave as a banker when actually standing in a bank room */
        if ( !IS_SET(mob->in_room->room_flags2, ROOM2_BANK) )
            return false;

        /* Only act 1-in-8 ticks to avoid being spammy */
        if ( number_bits(3) != 0 )
            return false;

        /* Check if any players are in the room */
        for ( rch = mob->in_room->people; rch != NULL; rch = rch->next_in_room )
        {
            if ( !IS_NPC(rch) )
            {
                has_player = true;
                break;
            }
        }

        if ( !has_player )
            return false;

        switch ( number_range(0, 5) )
        {
        case 0:
            act( "$n says 'Welcome!  How may I assist you today?'",
                 mob, NULL, NULL, TO_ROOM );
            break;
        case 1:
            act( "$n carefully counts a stack of coins and sets them aside.",
                 mob, NULL, NULL, TO_ROOM );
            break;
        case 2:
            act( "$n says 'Deposit, withdraw, balance -- just say the word.'",
                 mob, NULL, NULL, TO_ROOM );
            break;
        case 3:
            act( "$n reviews a thick ledger, muttering quietly to $mself.",
                 mob, NULL, NULL, TO_ROOM );
            break;
        case 4:
            act( "$n polishes the brass counter with a small cloth.",
                 mob, NULL, NULL, TO_ROOM );
            break;
        default:
            /* Stay silent this tick */
            break;
        }

        return false;  /* never block a command on a periodic tick */
    }

    /* ------------------------------------------------------------------ */
    /* A player in the same room is issuing a command                      */
    /* ------------------------------------------------------------------ */
    if ( ch == NULL || IS_NPC(ch) || ch->in_room != mob->in_room )
        return false;

    /* Mob must actually be in a bank room */
    if ( mob->in_room == NULL || !IS_SET(mob->in_room->room_flags2, ROOM2_BANK) )
        return false;

    /* Only care about banking commands */
    if ( cmd != do_deposit && cmd != do_withdraw
      && cmd != do_balance  && cmd != do_convert )
        return false;

    /* Refuse service to active PKers */
    if ( ch->pcdata != NULL && ch->pcdata->pk_state == 1 )
    {
        act( "$n eyes you coldly and says 'We do not serve outlaws here.'",
             mob, NULL, ch, TO_VICT );
        act( "$n refuses to serve $N.",
             mob, NULL, ch, TO_NOTVICT );
        return true;   /* block the command */
    }

    /* Let the command execute normally */
    return false;
}
