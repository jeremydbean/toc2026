/***************************************************************************
 * Original Diku Mud copyright (C) 1990, 1991 by Sebastian Hammer,        *
 * Michael Seifert, Hans Henrik St{rfeldt, Tom Madsen, and Katja Nyboe.   *
 * *
 * Merc Diku Mud improvments copyright (C) 1992, 1993 by Michael          *
 * Chastain, Michael Quan, and Mitchell Tse.                              *
 * *
 * In order to use any part of this Merc Diku Mud, you must comply with   *
 * both the original Diku license in 'license.doc' as well as the         *
 * Merc license in 'license.txt'.  In particular, you may not remove      *
 * these copyright notices.                                               *
 * *
 * Much time and thought has gone into this software and you are          *
 * benefitting.  We hope that you share your changes too.  What goes      *
 * around, comes around.                                                  *
 ***************************************************************************/

/***************************************************************************
*	ROM 2.4 is copyright 1993-1998 Russ Taylor			                   *
*	ROM has been brought to you by the ROM consortium		               *
*	    Russ Taylor (rtaylor@hypercube.org)				                   *
*	    Gabrielle Taylor (gtaylor@hypercube.org)			               *
*	    Brian Moore (zump@rom.org)					                       *
*	By using this code, you have agreed to follow the terms of the	       *
*	ROM license, in the file Rom24/doc/rom.license			               *
***************************************************************************/

#include <sys/types.h>
#include <sys/time.h>
#include <errno.h>
#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <stdarg.h>
#include "merc.h"
#include "hp_trial.h"
#include "marauder.h"
#include "interp.h"
#include "db.h" // For resolving declarations
#include "dstring.h"
#include "numparse.h"

static void safe_strcat( char *dest, size_t dest_size, const char *src );


static void safe_strcat( char *dest, size_t dest_size, const char *src )
{
    size_t dest_len;

    if ( dest == NULL || dest_size == 0 || src == NULL )
        return;

    dest_len = toc_strnlen( dest, dest_size - 1 );
    if ( dest_len >= dest_size - 1 )
        return;

    strncat( dest, src, dest_size - dest_len - 1 );
}

/* RT code to delete yourself */

void do_delet( CHAR_DATA *ch, char *argument)
{
    UNUSED_PARAM(argument);

    send_to_char("You must type the full command to delete yourself.\n\r",ch);
}

/* Set by DELETE around its QUIT: the file is already gone and the
   milestone holds the character, so QUIT must not write it back. */
static bool quit_discards_file = FALSE;

void do_delete( CHAR_DATA *ch, char *argument)
{
    char strsave[MAX_INPUT_LENGTH];

    if (IS_NPC(ch))
	return;

    /* A sentence is not ended by deleting the character, nor by a
       deletion asked for before it began (jail.c). */
    if ( is_jailed( ch ) )
    {
	ch->pcdata->confirm_delete = FALSE;
	send_to_char( "You cannot delete yourself while serving a jail sentence.\n\r", ch );
	return;
    }

    if (ch->pcdata->confirm_delete)
    {
	if (argument[0] == '\0')
	{
	    send_to_char("You must provide your password to confirm deletion.\n\r",ch);
	    send_to_char("Syntax: delete <password>\n\r",ch);
	    return;
	}

	if ( !password_matches( argument, ch->pcdata->pwd ) )
	{
	    send_to_char("Wrong password. Delete cancelled.\n\r",ch);
	    ch->pcdata->confirm_delete = FALSE;
	    return;
	}

	ch->pcdata->confirm_delete = FALSE;
	/* QUIT refuses the dying, and a deletion that cannot leave the game
	   would take the file from under a character still in it. */
	if ( ch->position < POS_STUNNED )
	{
	    send_to_char( "You cannot delete yourself while you lie dying.\n\r", ch );
	    return;
	}
        snprintf( strsave, sizeof(strsave), "%s%s", PLAYER_DIR, capitalize( ch->name ) );
	stop_fighting(ch,TRUE);
	/*
	 * Every step must land before the next, and the file goes last
	 * (review, 2026-11-04: a save that failed here left a milestone of
	 * the older file, QUIT's newer save was not copied -- the milestone
	 * had just throttled it -- and the newer file was deleted, taking
	 * the last thing picked up with it):
	 *   1. the "delete" milestone, of the character as they stand now,
	 *      on the disk and in the ledger -- the versions directory
	 *      outlives the file, so a deletion regretted, or done by
	 *      somebody else at the keyboard, can be undone;
	 *   2. the uid retired in the ledger;
	 *   3. the file removed.
	 * Any one failing stops the deletion with the character still here.
	 * QUIT then leaves without saving: the milestone is the character,
	 * and a save would write the file back.
	 */
	if ( !player_milestone_required( ch, ch, "delete" ) )
	{
	    send_to_char( "Delete cancelled.\n\r", ch );
	    playlog_result( ch, "refusal", "snapshot" );
	    return;
	}
	{
	    char uid[24];

	    toc_strlcpy( uid, recovery_uid( ch->name ), sizeof(uid) );
	    if ( !recovery_player_retire( ch->name, "deleted" ) )
	    {
		log_string( "[DELETE] Refused: the uid's retirement could not be recorded." );
		send_to_char( "Your deletion could not be recorded, so nothing has been "
			      "deleted. Delete cancelled.\n\r", ch );
		playlog_result( ch, "failure", "ledger" );
		return;
	    }
	    if ( unlink( strsave ) != 0 && errno != ENOENT )
	    {
		/* The file is still theirs, so the uid is too. */
		if ( uid[0] != '\0' )
		    recovery_reinstate_uid( ch->name, uid,
			"deletion stopped: the file could not be removed" );
		log_string( "[DELETE] Refused: the player file could not be removed." );
		send_to_char( "Your file could not be removed, so nothing has been "
			      "deleted. Delete cancelled.\n\r", ch );
		playlog_result( ch, "failure", "unlink" );
		return;
	    }
	}
	durable_dir_sync( strsave );
	/* The diary is set aside, so the name's next owner starts clean. */
	diary_retire( ch );
	log_string("[DELETE] Character self-deleted.");
	playlog_result( ch, "success", "-" );
	quit_discards_file = TRUE;
	do_quit(ch,"");
	quit_discards_file = FALSE;
	return;
    }

    if (argument[0] != '\0')
    {
	send_to_char("Just type delete. No argument.\n\r",ch);
	return;
    }

    send_to_char("Type delete again with your password to confirm.\n\r",ch);
    send_to_char("WARNING: this command is irreversible.\n\r",ch);
    send_to_char("Syntax: delete <password>\n\r",ch);
    send_to_char("Provide an incorrect password to cancel.\n\r",ch);
    ch->pcdata->confirm_delete = TRUE;
    log_string("[DELETE] Character is contemplating deletion.");
}
	    

void do_channels( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];

    UNUSED_PARAM(argument);

    /* lists all channels and their status */
    send_to_char("   channel     status\n\r",ch);
    send_to_char("---------------------\n\r",ch);
 
    send_to_char("gossip         ",ch);
    if (!IS_SET(ch->comm,COMM_NOGOSSIP))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    send_to_char("music          ",ch);
    if (!IS_SET(ch->comm,COMM_NOMUSIC))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    send_to_char("Q/A            ",ch);
    if (!IS_SET(ch->comm,COMM_NOQUESTION))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    send_to_char("grats          ",ch);
    if (!IS_SET(ch->comm,COMM_NOGRATZ))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    if (IS_IMMORTAL(ch))
    {
      send_to_char("god channel    ",ch);
      if(!IS_SET(ch->comm,COMM_NOWIZ))
        send_to_char("ON\n\r",ch);
      else
        send_to_char("OFF\n\r",ch);
    }

    send_to_char("shouts         ",ch);
    if (!IS_SET(ch->comm,COMM_NOSHOUT))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    send_to_char("tells          ",ch);
    if (!IS_SET(ch->comm,COMM_DEAF))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    send_to_char("quiet mode     ",ch);
    if (IS_SET(ch->comm,COMM_QUIET))
      send_to_char("ON\n\r",ch);
    else
      send_to_char("OFF\n\r",ch);

    if (IS_SET(ch->act,PLR_AFK))
      send_to_char("You are AFK.\n\r",ch);
   
    if (ch->lines != PAGELEN)
    {
      if (ch->lines)
      {
        snprintf(buf, sizeof(buf), "You display %d lines of scroll.\n\r",ch->lines+2);
        send_to_char(buf,ch);
      }
      else
        send_to_char("Scroll buffering is off.\n\r",ch);
    }

    if (ch->prompt != NULL)
    {
      snprintf(buf, sizeof(buf), "Your current prompt is: %s\n\r",ch->prompt);
      send_to_char(buf,ch);
    }

    if (IS_SET(ch->comm,COMM_MUTE))
      send_to_char("You are muted: you cannot speak at all.\n\r",ch);

    if (IS_SET(ch->comm,COMM_SHOUTBAN))
      send_to_char("You cannot shout.\n\r",ch);
  
    if (IS_SET(ch->comm,COMM_NOTELL))
      send_to_char("You cannot use tell.\n\r",ch);
 
    if (IS_SET(ch->comm,COMM_NOCHANNELS))
     send_to_char("You cannot use channels.\n\r",ch);

    if (IS_SET(ch->comm,COMM_NOEMOTE))
      send_to_char("You cannot show emotions.\n\r",ch);

}

void do_color( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    const struct col_table_type *category;
    int idx;

    if ( IS_NPC(ch) )
    {
        send_to_char("NPCs have no use for ANSI settings.\n\r", ch);
        return;
    }

    argument = one_argument( argument, arg1 );
    argument = one_argument( argument, arg2 );

    if ( arg1[0] == '\0' )
    {
        snprintf( buf, sizeof(buf), "Color is currently %s.\n\r",
            ch->pcdata->color ? "ON" : "OFF" );
        send_to_char( buf, ch );
        send_to_char( "Channel settings:\n\r", ch );

        for ( idx = 0; col_table[idx].name != NULL; ++idx )
        {
            const char *sample;
            const char *reset;
            int slot;

            if ( col_table[idx].imm_only && !IS_IMMORTAL(ch) )
                continue;

            slot = ch->pcdata->col_table[col_table[idx].num];
            if ( slot < 0 || slot >= color_display_count() )
                slot = col_table[idx].def;

            /* Raw escapes: send_to_char strips tokens, not these, so a
               player with colour off was sent them anyway. */
            sample = color_is_enabled( ch ) ? col_disp_table[slot].ansi_str : "";
            reset = ( sample != NULL && *sample != '\0' ) ? color_reset_code() : "";

            snprintf( buf, sizeof(buf), "  %-12s : %s%s%s\n\r",
                col_table[idx].name,
                sample != NULL ? sample : "",
                col_disp_table[slot].type,
                reset );
            send_to_char( buf, ch );
        }

        send_to_char(
            "Use 'color on', 'color off', 'color default', 'color defaults',\n\r"
            "'color list', or 'color <group> <color>'.\n\r",
            ch );
        return;
    }

    if ( !str_prefix( arg1, "on" ) )
    {
        ch->pcdata->color = true;
        send_to_char( "ANSI colors enabled.\n\r", ch );
        return;
    }

    if ( !str_prefix( arg1, "off" ) )
    {
        ch->pcdata->color = false;
        send_to_char( "ANSI colors disabled.\n\r", ch );
        return;
    }

    if ( !str_prefix( arg1, "reset" )
      || !str_prefix( arg1, "default" )
      || !str_prefix( arg1, "defaults" ) )
    {
        color_update_defaults( ch, true );
        send_to_char( "Color preferences reset to defaults.\n\r", ch );
        return;
    }

    if ( !str_prefix( arg1, "list" ) )
    {
        /* Three to a line, each name in its own colour, so forty fit one
           screen. The padding counts the name, not the escapes. */
        char line[MAX_STRING_LENGTH];
        int col = 0;

        send_to_char( "Available colors (COLOR <group> <color>):\n\r", ch );
        line[0] = '\0';
        for ( idx = 0; idx < color_display_count(); ++idx )
        {
            const char *sample = col_disp_table[idx].ansi_str;
            const char *name = col_disp_table[idx].type;
            bool coloured = color_is_enabled( ch ) && sample != NULL && *sample != '\0';
            /* One to seventeen spaces: the column is 17 wide (a precision
               on a string of 17, so the compiler sees the bound too). */
            int pad = URANGE( 1, 17 - (int)strlen( name ), 17 );

            snprintf( buf, sizeof(buf), "  %s%s%s%.*s",
                coloured ? sample : "", name,
                coloured ? color_reset_code() : "", pad, "                 " );
            toc_strlcat( line, buf, sizeof(line) );
            if ( ++col == 3 || idx == color_display_count() - 1 )
            {
                toc_strlcat( line, "\n\r", sizeof(line) );
                send_to_char( line, ch );
                line[0] = '\0';
                col = 0;
            }
        }
        send_to_char( "The names after plain need a client with 256 colours.\n\r", ch );
        return;
    }

    if ( arg2[0] == '\0' )
    {
        send_to_char( "Usage: color <group> <color>\n\r", ch );
        return;
    }

    category = color_category_lookup( arg1 );
    if ( category == NULL )
    {
        send_to_char( "Unknown color group. Use 'color' for a full list.\n\r", ch );
        return;
    }

    if ( category->imm_only && !IS_IMMORTAL(ch) )
    {
        send_to_char( "That group is reserved for immortals.\n\r", ch );
        return;
    }

    idx = color_display_lookup( arg2 );
    if ( idx < 0 )
    {
        send_to_char( "Unknown color. Use 'color list' to see valid values.\n\r", ch );
        return;
    }

    ch->pcdata->col_table[category->num] = (sh_int)(idx);

    {
        bool coloured = color_is_enabled( ch ) && col_disp_table[idx].ansi_str[0] != '\0';

        snprintf( buf, sizeof(buf), "%s color set to %s%s%s.\n\r",
            capitalize( category->name ),
            coloured ? col_disp_table[idx].ansi_str : "",
            col_disp_table[idx].type,
            coloured ? color_reset_code() : "" );
    }
    send_to_char( buf, ch );
}


/* RT deaf blocks all tells */

void do_deaf( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    
    if (IS_SET(ch->comm,COMM_DEAF))
    {
      send_to_char("You can now hear tells again.\n\r",ch);
      REMOVE_BIT(ch->comm,COMM_DEAF);
    }
    else 
    {
      send_to_char("From now on, you won't hear tells.\n\r",ch);
      SET_BIT(ch->comm,COMM_DEAF);
    }
}

/* RT quiet blocks the user from communiation */

void do_quiet ( CHAR_DATA *ch, char * argument)
{
    UNUSED_PARAM(argument);

    if (IS_SET(ch->comm,COMM_QUIET))
    {
      send_to_char("Quiet mode removed.\n\r",ch);
      REMOVE_BIT(ch->comm,COMM_QUIET);
    }
   else
   {
     send_to_char("From now on, you will only hear says and emotes.\n\r",ch);
     SET_BIT(ch->comm,COMM_QUIET);
   }
}

/* afk command */

/*
 * Auto-AFK (owner, 2026-11-28: "can the afk marker be auto-enabled and
 * smarter based on if a player clearly isn't playing, but maybe their MUD
 * client is typing repeated commands to keep them from idling out ... and
 * then un-afk them automatically when they begin typing different
 * commands"). Each command line a player types is compared, case and
 * spacing aside, with their last AFK_RECENT different ones: one unlike
 * them all is play (pcdata->played_at); a repeat is not -- an anti-idle
 * trigger cycling a few commands never counts. AUTO_AFK_SECS without
 * play, out of a fight, and the game marks them AFK (pcdata->auto_afk);
 * the next new command takes it off, and so does a step into another room
 * that their own command took (afk_note_moved). An AFK the player set lifts on a new
 * command or a step to another room (AFK itself excepted), and on a tell,
 * so AFK is no hiding place from pickpockets. TOC_AUTOAFK_SECS, for tests.
 */
static unsigned long afk_line_hash( const char *line )
{
    unsigned long h = 5381;
    bool space = false, any = false;

    for ( ; *line != '\0'; line++ )
    {
        unsigned char c = (unsigned char) *line;

        if ( isspace( c ) )
        {
            space = any;
            continue;
        }
        if ( space )
            h = h * 33 + ' ';
        h = h * 33 + (unsigned long) tolower( c );
        space = false;
        any = true;
    }
    return any ? h : 0;
}

static void afk_clear( CHAR_DATA *ch )
{
    REMOVE_BIT( ch->act, PLR_AFK );
    ch->pcdata->auto_afk = false;
    if ( ch->pcdata->afk_msg != NULL )
    {
        free_string( ch->pcdata->afk_msg );
        ch->pcdata->afk_msg = NULL;
    }
}

/* The first word of a typed line, lower case, in buf. */
static void afk_first_word( const char *line, char *buf, size_t size )
{
    size_t n = 0;

    while ( *line != '\0' && isspace( (unsigned char) *line ) )
        line++;
    while ( *line != '\0' && !isspace( (unsigned char) *line ) && *line != ';'
         && n + 1 < size )
        buf[n++] = (char) tolower( (unsigned char) *line++ );
    buf[n] = '\0';
}

/* Whether a typed line walks the player somewhere: a direction, as the
   interpreter takes it (any prefix of the name, or ne/nw/se/sw), or
   WALKTO. Being led by a group leader is not typed, and does not count. */
static bool afk_line_moves( const char *word )
{
    static const char *const ways[] = { "north", "east", "south", "west", "up", "down",
                                        "northeast", "northwest", "southeast", "southwest",
                                        NULL };
    int i;

    if ( word[0] == '\0' )
        return false;
    if ( !str_cmp( word, "ne" ) || !str_cmp( word, "nw" ) || !str_cmp( word, "se" )
    ||   !str_cmp( word, "sw" ) || !str_cmp( word, "walkto" ) || !str_cmp( word, "walk" ) )
        return true;
    for ( i = 0; ways[i] != NULL; i++ )
        if ( !str_prefix( word, ways[i] ) )
            return true;
    return false;
}

void afk_note_command( CHAR_DATA *ch, const char *line )
{
    PC_DATA *pc;
    unsigned long h;
    char word[32];
    bool fresh = true, afk_word, moves;
    int i;

    if ( ch == NULL || IS_NPC(ch) || ( pc = ch->pcdata ) == NULL || line == NULL )
        return;
    if ( !IS_SET(ch->act, PLR_AFK) )
        pc->auto_afk = false;
    if ( ( h = afk_line_hash( line ) ) == 0 )
        return;                             /* a bare Enter is not play */
    for ( i = 0; i < AFK_RECENT; i++ )
        if ( pc->afk_recent[i] == h )
            fresh = false;                  /* a repeat */
    if ( fresh )
    {
        memmove( pc->afk_recent + 1, pc->afk_recent,
                 sizeof(pc->afk_recent[0]) * ( AFK_RECENT - 1 ) );
        pc->afk_recent[0] = h;
        pc->played_at = current_time;
        pc->afk_activity++;
    }
    if ( !IS_SET(ch->act, PLR_AFK) )
        return;
    afk_first_word( line, word, sizeof(word) );
    afk_word = word[0] != '\0' && !str_prefix( word, "afk" );   /* AFK itself toggles */
    moves = afk_line_moves( word );
    if ( afk_word )
        return;
    /* The game's AFK lifts on a new command. One the player set lifts on a
       new command too, or on walking off (owner, 2026-11-29: "so they can't
       avoid thieves and such by just sitting AFK by choice"). */
    if ( pc->auto_afk ? fresh : ( fresh || moves ) )
    {
        bool was_auto = pc->auto_afk;

        afk_clear( ch );
        send_to_char( was_auto ? "Welcome back: you are no longer marked AFK.\n\r"
                               : "You are back: AFK mode removed.\n\r", ch );
    }
}

/*
 * A step into another room that the player's own command took (owner's
 * review, 2026-11-30: someone walking north and south was marked AFK while
 * they changed rooms -- the repeats were not new lines, but the walking
 * was play). Set by the game loop around the player's own typed line, and
 * by WALKTO's steps; a follower led along, a player FORCEd or shoved, or a
 * client re-sending a command that goes nowhere, moves nobody here.
 */
CHAR_DATA *afk_typed_mover = NULL;

void afk_note_moved( CHAR_DATA *ch )
{
    PC_DATA *pc;

    if ( ch == NULL || IS_NPC(ch) || ( pc = ch->pcdata ) == NULL )
        return;
    pc->played_at = current_time;
    pc->afk_activity++;
    if ( pc->auto_afk && IS_SET(ch->act, PLR_AFK) )
    {
        afk_clear( ch );
        send_to_char( "Welcome back: you are no longer marked AFK.\n\r", ch );
    }
}

/*
 * WIMPY AFK (owner, 2026-11-30: "allow AFK players to set an instant
 * 'wimpy' allowing them, if attacked, to either flee automatically or
 * recall (let them choose)"). Called at the top of multi_hit and from
 * damage() for every blow, missed or landed, that someone else aims at a
 * player. An AFK player who chose FLEE flees at once, with no wait to run
 * out first; one who chose RECALL recalls. Each is the ordinary command
 * with its ordinary rules: a flee can fail, and is tried again at the
 * next blow; a room that forbids recall forbids it here, as do a curse,
 * jail, stasis, battleticks and a bladestorm; and what freezes every
 * typed command (FREEZE, petrify, being trapped in an object) freezes
 * this too. AFK stays on -- they are still away. True when it tried, so
 * the ordinary wimpy is not tried on top of it.
 *
 * Review, 2026-12-02: an attack is a fight. The first swing comes before
 * the victim is fighting back, so the victim is put in the fight first,
 * for RECALL as for FLEE: FLEE needs someone to flee from, and a recall
 * out of the attack costs what a recall from a fight costs (25, or 50
 * without a link; it cost nothing at the first blow). And the line that
 * says they got away comes only once they did -- they are in another
 * room, alive; a flee that panicked or a recall the room refused says
 * so instead of claiming an escape.
 */
extern void set_fighting( CHAR_DATA *ch, CHAR_DATA *victim );   /* fight.c */

bool afk_escape_attack( CHAR_DATA *victim, CHAR_DATA *attacker )
{
    ROOM_INDEX_DATA *was_in;
    long deaths;
    int escape;

    if ( victim == NULL || attacker == NULL || victim == attacker || IS_NPC(victim)
    ||   victim->pcdata == NULL || !IS_SET(victim->act, PLR_AFK)
    ||   ( escape = victim->pcdata->afk_escape ) == 0
    ||   victim->hit <= 0 || victim->position <= POS_STUNNED
    ||   ( was_in = victim->in_room ) == NULL
    ||   bladestorm_holds( victim )     /* no way out of one (abilities_hero.c) */
    ||   IS_SET(victim->act, PLR_FREEZE) || is_affected( victim, gsn_petrify )
    ||   victim->in_object != NULL )    /* what stops every command (interp.c) */
        return false;

    if ( victim->fighting == NULL )
    {
        if ( attacker->in_room == was_in )
            set_fighting( victim, attacker );
        else if ( escape == AFK_ESCAPE_FLEE )
            return false;   /* struck from afar: nobody here to flee from */
    }

    deaths = victim->pcdata->achievement_deaths;
    if ( escape == AFK_ESCAPE_FLEE )
        do_flee( victim, "" );
    else
        do_recall( victim, "" );

    /* A way out that killed them (a trap) is no escape, and says nothing. */
    if ( victim->in_room == NULL || victim->position == POS_DEAD
    ||   victim->pcdata->achievement_deaths != deaths )
        return true;
    if ( victim->in_room != was_in )
        send_to_char( escape == AFK_ESCAPE_FLEE
                      ? "{0BAttacked while you are AFK: you fled (WIMPY AFK).{00\n\r"
                      : "{0BAttacked while you are AFK: you recalled (WIMPY AFK).{00\n\r",
                      victim );
    else
        send_to_char( "{0BAttacked while you are AFK: WIMPY AFK could not get you away.{00\n\r",
                      victim );
    return true;
}

bool afk_playing_within( const CHAR_DATA *ch, int seconds )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
        && ch->pcdata->played_at > 0 && current_time - ch->pcdata->played_at < seconds;
}

/* Each tick, for a mortal with a connection. */
void afk_auto_check( CHAR_DATA *ch )
{
    const char *env;
    int secs = AUTO_AFK_SECS;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ch->desc == NULL
    ||   IS_SET(ch->act, PLR_AFK) || ch->fighting != NULL || ch->pcdata->played_at <= 0 )
        return;
    if ( ( env = getenv( "TOC_AUTOAFK_SECS" ) ) != NULL && env[0] != '\0' )
        (void) parse_int( env, 1, 86400, &secs );
    if ( afk_playing_within( ch, secs ) )
        return;
    SET_BIT( ch->act, PLR_AFK );
    ch->pcdata->auto_afk = true;
    send_to_char( "You have not typed anything new for a while, so you are marked AFK. "
                  "Type any new command to come back.\n\r", ch );
}

void do_afk ( CHAR_DATA *ch, char * argument)
{
    char buf[MAX_STRING_LENGTH];

    if (IS_NPC(ch))
        return;

    if (IS_SET(ch->act,PLR_AFK))
    {
        /* Toggle off */
        send_to_char("AFK mode removed.\n\r",ch);
        REMOVE_BIT(ch->act,PLR_AFK);
        if (ch->pcdata->afk_msg != NULL)
        {
            free_string(ch->pcdata->afk_msg);
            ch->pcdata->afk_msg = NULL;
        }
    }
    else
    {
        if (argument[0] != '\0')
        {
            if (ch->pcdata->afk_msg != NULL)
                free_string(ch->pcdata->afk_msg);
            ch->pcdata->afk_msg = str_dup(argument);
            snprintf(buf, sizeof(buf), "You are now AFK: %s\n\r", argument);
            send_to_char(buf, ch);
        }
        else
        {
            if (ch->pcdata->afk_msg != NULL)
            {
                free_string(ch->pcdata->afk_msg);
                ch->pcdata->afk_msg = NULL;
            }
            send_to_char("You are now in AFK mode.\n\r",ch);
        }
        SET_BIT(ch->act,PLR_AFK);
        ch->pcdata->auto_afk = false;
    }
}

void do_replay (CHAR_DATA *ch, char *argument)
{
    /* REPLAY was a stub that said nothing was available and was never
       registered. It is HISTORY now, so anybody who remembers the old
       name gets what they were after. */
    do_history( ch, argument );
}

/*
 * ------------------------------------------------------------------------
 * Channel history.
 *
 * A player asked for this because their client stopped capturing chat
 * part way through a session and there was no way to get it back. The
 * game keeps the last few lines of every public channel and hands them
 * over on request.
 *
 * In memory only. A reboot loses it, which is the right trade: this is
 * a scrollback for somebody who missed something, not a transcript, and
 * a transcript of every channel is a different feature with different
 * consequences.
 *
 * Tells do not go in the shared rings. They are private, so each
 * character keeps their own copy of the ones they sent and received,
 * and nobody else can read them back.
 * ------------------------------------------------------------------------
 */

typedef struct history_line HISTORY_LINE;
struct history_line
{
    char *  name;
    char *  text;
    time_t  when;
};

typedef struct channel_meta CHANNEL_META;
struct channel_meta
{
    const char *    name;       /* what HISTORY takes as its argument */
    const char *    verb;       /* so the line reads the way it did */
    int             colour;
    int             hear_level; /* trust needed to read it back */
};

/*
 * The verb here is the plain one. Immtalk and godtalk prefix the
 * speaker's rank when live; the history does not, because the rank a
 * character held at the time is not recorded and guessing it now would
 * be a lie.
 */
static const CHANNEL_META channel_meta_table[] =
{
    { "gossip",    "gossips",       COL_GOSSIP,    0 },
    { "shout",     "shouts",        COL_SHOUTS,    0 },
    { "yell",      "yells",         COL_SHOUTS,    0 },
    { "question",  "questions",     COL_QUESTION,  0 },
    { "music",     "MUSIC:",        COL_SOCIALS,   0 },
    { "hero",      "heroes",        COL_HERO,      LEVEL_HERO },
    { "leveling",  "congratulates", COL_HIGHLIGHT, 0 },
    { "immtalk",   "immtalks",      COL_IMMTALK,   LEVEL_IMMORTAL },
    { "godtalk",   "godtalks",      COL_IMMTALK,   MAX_LEVEL - 1 },
    { NULL,        NULL,            0,             0 }
};

/*
 * The colour category a channel is printed in, for a client drawing it
 * somewhere else. The register has most of them; say and tell are not in
 * it, because HISTORY does not replay either.
 */
int channel_color_category( const char *channel )
{
    int i;

    if ( channel == NULL )
        return COL_REGULAR;
    if ( !str_cmp( channel, "say" ) )
        return COL_SAYS;
    if ( !str_cmp( channel, "tell" ) )
        return COL_TELL;
    for ( i = 0; channel_meta_table[i].name != NULL; i++ )
        if ( !str_cmp( channel, channel_meta_table[i].name ) )
            return channel_meta_table[i].colour;
    return COL_REGULAR;
}


#define CHANNEL_LOG_MAX 10

static HISTORY_LINE channel_log[CHANNEL_LOG_MAX][CHANNEL_HISTORY_LINES];
static int channel_log_next[CHANNEL_LOG_MAX];
static int channel_log_held[CHANNEL_LOG_MAX];

static int channel_history_index( const char *name )
{
    int i;

    if ( name == NULL || name[0] == '\0' )
        return -1;

    for ( i = 0; channel_meta_table[i].name != NULL; i++ )
        if ( !str_prefix( name, channel_meta_table[i].name ) )
            return i;

    return -1;
}

/*
 * The in-memory rings answer HISTORY for a player who missed something.
 * They cannot answer the dashboard: that is a separate process, and the
 * rings are gone on a reboot besides.  So every line that reaches a
 * shared channel is also appended here, tab separated, the same shape
 * the login journal uses:
 *
 *      <epoch>\t<channel>\t<speaker>\t<text>
 *
 * **Tells are not in this file and must never be put in it.**  They do
 * not come through the shared register below -- each character keeps
 * their own in pcdata->tell_history -- and that separation is the whole
 * reason a global channel journal is safe to write at all.  log/ is
 * committed to a public repository within seconds; what is in here
 * was said to a room full of people, and nothing else may be.
 */
static void channel_journal_sanitize( char *dest, size_t size,
                                      const char *source )
{
    size_t length;
    unsigned char value;

    length = 0;
    if ( source == NULL || source[0] == '\0' )
        source = "(unknown)";

    while ( *source != '\0' && length + 1 < size )
    {
        value = (unsigned char)*source++;
        dest[length++] = ( value == '\t' || value == '\r' || value == '\n'
            || value < 32 || value == 127 ) ? ' ' : (char)value;
    }
    dest[length] = '\0';
}


/*
 * Chatter is not rare the way logins are, so this rewrites only once the
 * file has grown past CHANNEL_JOURNAL_MAX and then keeps the newest
 * CHANNEL_JOURNAL_KEEP lines -- one rewrite every four hundred lines
 * rather than one per line.
 */
static void channel_journal_trim( void )
{
    static char kept[CHANNEL_JOURNAL_KEEP][CHANNEL_JOURNAL_LINE];
    char line[CHANNEL_JOURNAL_LINE];
    FILE *fp;
    long total;
    int index;
    int count;

    fp = fopen( CHANNEL_JOURNAL_FILE, "r" );
    if ( fp == NULL )
        return;

    total = 0;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        toc_strlcpy( kept[total % CHANNEL_JOURNAL_KEEP], line,
                     CHANNEL_JOURNAL_LINE );
        total++;
    }
    fclose( fp );

    if ( total <= CHANNEL_JOURNAL_MAX )
        return;

    /* Written aside and renamed over: truncating in place lost the whole
       journal to a crash or a full disk mid-write. */
    fp = fopen( CHANNEL_JOURNAL_FILE ".tmp", "w" );
    if ( fp == NULL )
        return;

    count = total < CHANNEL_JOURNAL_KEEP ? (int)total : CHANNEL_JOURNAL_KEEP;
    for ( index = 0; index < count; index++ )
    {
        long slot = ( total - count + index ) % CHANNEL_JOURNAL_KEEP;

        fputs( kept[slot], fp );
    }
    temp_file_commit( fp, CHANNEL_JOURNAL_FILE ".tmp", CHANNEL_JOURNAL_FILE );
}


/* Who said it, as a reader would name them: a mobile by its short
   description. Its name is its keyword list, and the dashboard's Chat
   view showed a shopkeeper speaking as "merchant shopkeeper moustache
   moustached" (2026-10-09). */
static const char *channel_speaker( CHAR_DATA *ch )
{
    if ( ch == NULL )
        return "someone";
    if ( IS_NPC( ch ) && ch->short_descr != NULL && ch->short_descr[0] != '\0' )
        return ch->short_descr;
    return ch->name != NULL ? ch->name : "someone";
}


static void channel_journal_record( const char *channel, const char *name,
                                    const char *text )
{
    char safe_channel[32];
    char safe_name[MAX_INPUT_LENGTH];
    char safe_text[CHANNEL_JOURNAL_LINE];
    FILE *fp;

    if ( channel == NULL || text == NULL )
        return;

    channel_journal_sanitize( safe_channel, sizeof(safe_channel), channel );
    channel_journal_sanitize( safe_name, sizeof(safe_name), name );
    channel_journal_sanitize( safe_text, sizeof(safe_text), text );

    fp = fopen( CHANNEL_JOURNAL_FILE, "a" );
    if ( fp == NULL )
        return;

    fprintf( fp, "%ld\t%s\t%s\t%s\n", (long)current_time,
             safe_channel, safe_name, safe_text );
    fclose( fp );

    channel_journal_trim();
}


void channel_history_add( const char *channel, CHAR_DATA *ch,
                          const char *text )
{
    HISTORY_LINE *line;
    int index;

    if ( ch == NULL || text == NULL || text[0] == '\0' )
        return;

    index = channel_history_index( channel );
    if ( index < 0 || index >= CHANNEL_LOG_MAX )
        return;

    line = &channel_log[index][channel_log_next[index]];

    /* Reusing a slot: let go of what was in it. */
    if ( line->name != NULL )
        free_string( line->name );
    if ( line->text != NULL )
        free_string( line->text );

    line->name = str_dup( channel_speaker( ch ) );
    line->text = str_dup( text );
    line->when = current_time;

    channel_log_next[index] =
        ( channel_log_next[index] + 1 ) % CHANNEL_HISTORY_LINES;
    if ( channel_log_held[index] < CHANNEL_HISTORY_LINES )
        channel_log_held[index]++;

    /* One register, so the journal cannot drift from the rings. */
    channel_journal_record( channel, line->name, text );
}

void tell_history_add( CHAR_DATA *ch, const char *line )
{
    int slot;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || line == NULL )
        return;

    /* Called once for the teller and once for the told, so the
       audience is already exactly right and needs no filtering. The
       line carries who and when, which is why no speaker is sent
       beside it. */
    gmcp_send_channel( ch->desc, "tell", "", line );

    slot = ch->pcdata->tell_history_next;
    if ( slot < 0 || slot >= TELL_HISTORY_LINES )
        slot = 0;

    if ( ch->pcdata->tell_history[slot] != NULL )
        free_string( ch->pcdata->tell_history[slot] );

    ch->pcdata->tell_history[slot] = str_dup( line );
    ch->pcdata->tell_history_when[slot] = current_time;
    ch->pcdata->tell_history_next =
        (sh_int)( ( slot + 1 ) % TELL_HISTORY_LINES );
    if ( ch->pcdata->tell_history_held < TELL_HISTORY_LINES )
        ch->pcdata->tell_history_held++;
}

/* hh:mm, so a line can be placed against when somebody remembers it. */
static void history_stamp( time_t when, char *dest, size_t size )
{
    struct tm *broken = localtime( &when );

    if ( broken == NULL )
    {
        toc_strlcpy( dest, "--:--", size );
        return;
    }

    snprintf( dest, size, "%02d:%02d", URANGE( 0, broken->tm_hour, 23 ),
              URANGE( 0, broken->tm_min, 59 ) );
}

/*
 * One line on its way to the screen, wherever it came from.
 *
 * The merged view has to interleave ten channels and a private tell
 * history, so everything is gathered into one of these, sorted by the
 * clock, and the tail printed. `meta` is the channel it came from, or
 * NULL for a tell, which is already a whole sentence by then.
 */
typedef struct history_entry HISTORY_ENTRY;
struct history_entry
{
    time_t                  when;
    const CHANNEL_META *    meta;
    const char *            name;
    const char *            text;
};

#define HISTORY_GATHER_MAX  ( CHANNEL_LOG_MAX * CHANNEL_HISTORY_LINES \
                              + TELL_HISTORY_LINES )

static bool history_may_read( CHAR_DATA *ch, int index )
{
    /* Read back at the rank hearing it live needs: staff by level, so a
       trusted mortal reads no staff channel (owner, 2026-11-12). */
    return staff_trust( ch ) >= channel_meta_table[index].hear_level;
}

/* Oldest first: the tail of the sort is the most recent. */
static int history_compare( const void *a, const void *b )
{
    const HISTORY_ENTRY *left  = (const HISTORY_ENTRY *) a;
    const HISTORY_ENTRY *right = (const HISTORY_ENTRY *) b;

    if ( left->when < right->when )
        return -1;
    if ( left->when > right->when )
        return 1;
    return 0;
}

/*
 * Every line this character could have seen.
 *
 * "Could have seen" is about rank and privacy, not about which channels
 * they happen to have switched off: somebody catching up after their
 * client stopped capturing wants what was said, and a channel they
 * cannot read is never gathered at all.
 */
#define HISTORY_ALL_CHANNELS  (-1)
#define HISTORY_NO_CHANNELS   (-2)   /* HISTORY TELL: the tells alone */

static int history_gather( CHAR_DATA *ch, HISTORY_ENTRY *out, int limit,
                           int only_channel, bool want_tells, time_t since )
{
    int count = 0;
    int index;
    int i;

    for ( index = 0; channel_meta_table[index].name != NULL; index++ )
    {
        int held, start;

        /* HISTORY TELL passed -2 and this asked only ">= 0", so it
           gathered every channel too, and the gossip ate the count the
           tells were asked for (audit, 2026-10-21). */
        if ( only_channel == HISTORY_NO_CHANNELS )
            break;
        if ( only_channel >= 0 && index != only_channel )
            continue;
        if ( !history_may_read( ch, index ) )
            continue;

        held  = channel_log_held[index];
        start = ( channel_log_next[index] - held + CHANNEL_HISTORY_LINES )
                % CHANNEL_HISTORY_LINES;

        for ( i = 0; i < held && count < limit; i++ )
        {
            const HISTORY_LINE *line =
                &channel_log[index][( start + i ) % CHANNEL_HISTORY_LINES];

            if ( line->text == NULL )
                continue;
            if ( since != 0 && line->when <= since )
                continue;
            if ( line->name != NULL && ignore_has_name( ch, line->name ) )
                continue;

            out[count].when = line->when;
            out[count].meta = &channel_meta_table[index];
            out[count].name = line->name != NULL ? line->name : "someone";
            out[count].text = line->text;
            count++;
        }
    }

    if ( want_tells && !IS_NPC(ch) && ch->pcdata != NULL )
    {
        int held  = ch->pcdata->tell_history_held;
        int start = ( ch->pcdata->tell_history_next - held
                      + TELL_HISTORY_LINES ) % TELL_HISTORY_LINES;

        for ( i = 0; i < held && count < limit; i++ )
        {
            int slot = ( start + i ) % TELL_HISTORY_LINES;

            if ( ch->pcdata->tell_history[slot] == NULL )
                continue;
            if ( since != 0 && ch->pcdata->tell_history_when[slot] <= since )
                continue;

            out[count].when = ch->pcdata->tell_history_when[slot];
            out[count].meta = NULL;
            out[count].name = NULL;
            out[count].text = ch->pcdata->tell_history[slot];
            count++;
        }
    }

    if ( count > 1 )
        qsort( out, (size_t)count, sizeof(HISTORY_ENTRY), history_compare );

    return count;
}

/*
 * Print the last `wanted` of them, oldest first.
 *
 * Built into one buffer and paged, because a hundred lines is well past
 * a screen. The guard is the usual one: stop adding rather than run off
 * the end.
 */
static void history_print( CHAR_DATA *ch, HISTORY_ENTRY *entry, int count,
                           int wanted, const char *what )
{
    /* Grown as it is written: HISTORY 100 ran past a 4,096-byte array and
       left the newest lines off (growable output buffers, 2026-11-12). */
    DString out;
    char line[MAX_STRING_LENGTH];
    char stamp[16];
    int first;
    int i;

    if ( count == 0 )
    {
        snprintf( line, sizeof(line), "Nothing has been said on %s.\n\r",
                  what );
        send_to_char( line, ch );
        return;
    }

    first = count > wanted ? count - wanted : 0;

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
    dstring_printf( &out, "{%02XThe last %d on %s:{00\n\r",
                    COL_HIGHLIGHT, count - first, what );

    for ( i = first; i < count; i++ )
    {
        /*
         * Mark where they were not here.
         *
         * Nothing is pushed at a player on arrival -- they asked for
         * that to stay quiet -- so this is how HISTORY answers "what
         * did I miss": a line drawn at the moment they last left, with
         * everything below it said while they were away.
         */
        if ( !IS_NPC(ch) && ch->pcdata != NULL
        &&   ch->pcdata->last_logout > 0
        &&   entry[i].when > (time_t)ch->pcdata->last_logout
        &&   ( i == first
            || entry[i - 1].when <= (time_t)ch->pcdata->last_logout ) )
        {
            snprintf( line, sizeof(line),
                "{%02X--- while you were away ---{00\n\r", COL_HIGHLIGHT );
            if ( dstring_fits( &out, strlen( line ) + 64 ) )
                dstring_append_cstr( &out, line );
        }

        history_stamp( entry[i].when, stamp, sizeof(stamp) );

        if ( entry[i].meta == NULL )
            snprintf( line, sizeof(line), "{%02X[%s] %s{00\n\r",
                      COL_TELL, stamp, entry[i].text );
        else
            snprintf( line, sizeof(line), "{%02X[%s] %s %s '%s'{00\n\r",
                      entry[i].meta->colour, stamp, entry[i].name,
                      entry[i].meta->verb, entry[i].text );

        if ( !dstring_fits( &out, strlen( line ) + 64 ) )
        {
            dstring_append_cstr( &out, "... the rest is older than this screen.\n\r" );
            break;
        }

        dstring_append_cstr( &out, line );
    }

    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

void do_history( CHAR_DATA *ch, char *argument )
{
    HISTORY_ENTRY gathered[HISTORY_GATHER_MAX];
    char arg[MAX_INPUT_LENGTH];
    char rest[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    int wanted = HISTORY_DEFAULT_LINES;
    int index;
    int count;

    if ( IS_NPC(ch) )
        return;

    argument = one_argument( argument, arg );
    one_argument( argument, rest );

    /* HISTORY LIST: what is held, and how much of it. */
    if ( !str_cmp( arg, "list" ) )
    {
        int i;

        send_to_char( "Held right now:\n\r", ch );
        for ( i = 0; channel_meta_table[i].name != NULL; i++ )
        {
            if ( !history_may_read( ch, i ) )
                continue;
            snprintf( buf, sizeof(buf), "  %-10s %3d line%s\n\r",
                      channel_meta_table[i].name, channel_log_held[i],
                      channel_log_held[i] == 1 ? "" : "s" );
            send_to_char( buf, ch );
        }
        snprintf( buf, sizeof(buf), "  %-10s %3d line%s\n\r", "tell",
                  ch->pcdata != NULL ? ch->pcdata->tell_history_held : 0,
                  ( ch->pcdata != NULL && ch->pcdata->tell_history_held == 1 )
                      ? "" : "s" );
        send_to_char( buf, ch );
        send_to_char( "\n\rHistory is kept in memory and is lost on a "
                      "reboot.\n\r", ch );
        return;
    }

    /* HISTORY <number>: that many, across everything. */
    if ( arg[0] != '\0' && is_number( arg ) )
    {
        if ( !parse_int( arg, INT_MIN, INT_MAX, &wanted ) )
        {
            send_to_char( "That is not a valid number.\n\r", ch );
            return;
        }
        wanted = URANGE( 1, wanted, HISTORY_MAX_LINES );
        arg[0] = '\0';
    }
    else if ( rest[0] != '\0' && is_number( rest ) )
    {
        /* HISTORY <channel> <number> */
        if ( !parse_int( rest, INT_MIN, INT_MAX, &wanted ) )
        {
            send_to_char( "That is not a valid number.\n\r", ch );
            return;
        }
        wanted = URANGE( 1, wanted, HISTORY_MAX_LINES );
    }

    /* HISTORY TELL: the character's own, and nobody else's. */
    if ( !str_cmp( arg, "tell" ) || !str_cmp( arg, "tells" ) )
    {
        count = history_gather( ch, gathered, HISTORY_GATHER_MAX,
                               HISTORY_NO_CHANNELS, true, 0 );
        history_print( ch, gathered, count, wanted, "your tells" );
        return;
    }

    /* HISTORY: everything this character could have heard. */
    if ( arg[0] == '\0' )
    {
        count = history_gather( ch, gathered, HISTORY_GATHER_MAX,
                               HISTORY_ALL_CHANNELS, true, 0 );
        if ( count == 0 )
        {
            send_to_char( "Nothing has been said on any channel.\n\r", ch );
            return;
        }
        history_print( ch, gathered, count, wanted, "every channel" );
        return;
    }

    index = channel_history_index( arg );
    if ( index < 0 )
    {
        send_to_char( "No channel by that name keeps a history.  Type "
                      "HISTORY LIST for the ones that do.\n\r", ch );
        return;
    }

    if ( !history_may_read( ch, index ) )
    {
        send_to_char( "That channel is not yours to read.\n\r", ch );
        return;
    }

    count = history_gather( ch, gathered, HISTORY_GATHER_MAX, index, false,
                            0 );
    history_print( ch, gathered, count, wanted,
                   channel_meta_table[index].name );
}


/*
 * ------------------------------------------------------------------------
 * Channels.
 *
 * Every channel in the game repeats the same shape: an empty argument
 * toggles it, quiet and revoked privileges refuse it, speaking turns it
 * back on, and then it walks the descriptors skipping anyone who has it
 * off. What differs is the flag, the colour, the wording, and who is
 * allowed to hear. So that shape lives here once.
 * ------------------------------------------------------------------------
 */

static void channel_toggle( CHAR_DATA *ch, int flag, const char *label )
{
    char buf[MAX_STRING_LENGTH];

    if ( IS_SET( ch->comm, flag ) )
    {
        REMOVE_BIT( ch->comm, flag );
        snprintf( buf, sizeof(buf), "%s channel is now ON.\n\r", label );
    }
    else
    {
        SET_BIT( ch->comm, flag );
        snprintf( buf, sizeof(buf), "%s channel is now OFF.\n\r", label );
    }

    send_to_char( buf, ch );
}


/*
 * Can this character speak on a channel at all?
 */
static bool channel_may_speak( CHAR_DATA *ch )
{
    if ( IS_SET( ch->comm, COMM_QUIET ) )
    {
        send_to_char( "You must turn off quiet mode first.\n\r", ch );
        return false;
    }

    if ( COMM_BARRED( ch, COMM_NOCHANNELS ) )
    {
        send_to_char( "The gods have revoked your channel privileges.\n\r", ch );
        return false;
    }

    return true;
}


/*
 * Send on a channel heard by everyone of at least `hear_level'.
 *
 * `self_verb' and `other_verb' are the words either side of the message --
 * "immtalk" and "immtalks" -- so the caller can put a rank or a castle
 * name in them without this needing to know about either.
 */
static void channel_say( CHAR_DATA *ch, char *argument, int flag, int colour,
                         const char *label, const char *self_verb,
                         const char *other_verb, int hear_level,
                         const char *history )
{
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;

    if ( argument[0] == '\0' )
    {
        channel_toggle( ch, flag, label );
        return;
    }

    if ( !channel_may_speak( ch ) )
        return;

    REMOVE_BIT( ch->comm, flag );

    /* Swedish and drunk slurring, applied once so the history, the GMCP
       feed and every listener all carry the same filtered text. */
    argument = speak_filter( ch, argument );

    channel_history_add( history, ch, argument );

    snprintf( buf, sizeof(buf), "{%02XYou %s '%s'{00\n\r",
              colour, self_verb, argument );
    send_to_char( buf, ch );
    gmcp_send_channel( ch->desc, history, channel_speaker( ch ), argument );

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *victim = d->original != NULL ? d->original : d->character;

        if ( d->connected != CON_PLAYING || d->character == ch
          || victim == NULL )
            continue;

        /* Staff hear the staff channels; a mortal given trust does not
           (owner, 2026-11-12: "let trusted players act as mortals across
           the board"). The command table still lets their trust speak on
           one; hearing is staff_trust's -- their trust when staff by
           level, their level otherwise. */
        if ( staff_trust( victim ) < hear_level )
            continue;

        if ( IS_SET( victim->comm, flag )
          || IS_SET( victim->comm, COMM_QUIET )
          || is_ignoring( victim, ch ) )
            continue;

        snprintf( buf, sizeof(buf), "{%02X$n %s '$t'{00", colour, other_verb );
        act_new_cstr( buf, ch, argument, d->character, TO_VICT, POS_SLEEPING );
        gmcp_send_channel( d, history, channel_speaker( ch ), argument );
    }
}


void do_immtalk( CHAR_DATA *ch, char *argument )
{
    char verb[64];

    /* The help promises the sender's rank, so staff can tell at a glance
       who is talking without a WHO. */
    snprintf( verb, sizeof(verb), "[%d] immtalks", get_trust( ch ) );

    channel_say( ch, argument, COMM_NOWIZ, COL_IMMTALK,
                 "Immortal", "immtalk", verb, LEVEL_IMMORTAL, "immtalk" );
}


void do_godtalk( CHAR_DATA *ch, char *argument )
{
    char verb[64];

    snprintf( verb, sizeof(verb), "[%d] godtalks", get_trust( ch ) );

    channel_say( ch, argument, COMM_NOGOD, COL_IMMTALK,
                 "God", "godtalk", verb, MAX_LEVEL - 1, "godtalk" );
}


void do_hero( CHAR_DATA *ch, char *argument )
{
    channel_say( ch, argument, COMM_NOHERO, COL_HERO,
                 "Hero", "hero", "heroes", LEVEL_HERO, "hero" );
}


void do_leveling( CHAR_DATA *ch, char *argument )
{
    channel_say( ch, argument, COMM_NOGRATZ, COL_HIGHLIGHT,
                 "Leveling", "congratulate", "congratulates", 0,
                 "leveling" );
}


/*
 * INFO carries the game's own announcements, so there is nothing to say on
 * it -- only whether you want to hear it.
 */
void do_info( CHAR_DATA *ch, char *argument )
{
    if ( argument[0] != '\0' )
    {
        send_to_char( "The info channel carries announcements, not "
                      "conversation.\n\r", ch );
        send_to_char( "Type INFO on its own to turn it off or on, or use "
                      "LEVELING to reply.\n\r", ch );
        return;
    }

    channel_toggle( ch, COMM_NOINFO, "Info" );
}


/*
 * Castle chat, and the same across every castle.
 *
 * Membership rather than level decides who hears these, so they do their
 * own walk instead of going through channel_say.
 */
static void castle_say( CHAR_DATA *ch, char *argument, int flag,
                        const char *label, const char *self_verb,
                        const char *other_verb, bool own_castle_only )
{
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;

    if ( argument[0] == '\0' )
    {
        channel_toggle( ch, flag, label );
        return;
    }

    if ( IS_NPC( ch ) || ch->pcdata == NULL || ch->pcdata->castle <= 0 )
    {
        send_to_char( "You belong to no castle.\n\r", ch );
        return;
    }

    if ( !channel_may_speak( ch ) )
        return;

    REMOVE_BIT( ch->comm, flag );

    snprintf( buf, sizeof(buf), "{%02XYou %s '%s'{00\n\r",
              COL_CASTLE, self_verb, argument );
    send_to_char( buf, ch );

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *victim = d->original != NULL ? d->original : d->character;

        if ( d->connected != CON_PLAYING || d->character == ch
          || victim == NULL || IS_NPC( victim ) || victim->pcdata == NULL )
            continue;

        if ( victim->pcdata->castle <= 0 )
            continue;

        if ( own_castle_only
          && victim->pcdata->castle != ch->pcdata->castle )
            continue;

        if ( IS_SET( victim->comm, flag )
          || IS_SET( victim->comm, COMM_QUIET )
          || is_ignoring( victim, ch ) )
            continue;

        snprintf( buf, sizeof(buf), "{%02X$n %s '$t'{00",
                  COL_CASTLE, other_verb );
        act_new_cstr( buf, ch, argument, d->character, TO_VICT, POS_SLEEPING );
    }
}


void do_castle( CHAR_DATA *ch, char *argument )
{
    castle_say( ch, argument, COMM_NOCASTLE, "Castle",
                "tell your castle", "tells the castle", true );
}


void do_cgos( CHAR_DATA *ch, char *argument )
{
    castle_say( ch, argument, COMM_NOCGOS, "Castle gossip",
                "gossip to the castles", "gossips to the castles", false );
}


/*
 * SOUND [ON|OFF]: the game's sounds in a client that plays them (Mudlet's
 * Client.Media, gmcp_play_sound in gmcp.c), on by default.
 */
void do_sound( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    bool plays = ch->desc != NULL && ch->desc->gmcp_enabled && ch->desc->gmcp_media;

    if ( IS_NPC(ch) )
        return;
    one_argument( argument, arg );
    if ( !str_cmp( arg, "on" ) )
        REMOVE_BIT( ch->comm, COMM_NOSOUND );
    else if ( !str_cmp( arg, "off" ) )
        SET_BIT( ch->comm, COMM_NOSOUND );
    else if ( arg[0] != '\0' )
    {
        send_to_char( "Syntax: sound [on|off]\n\r", ch );
        return;
    }
    send_to_char( IS_SET( ch->comm, COMM_NOSOUND )
        ? "Game sounds are {0FOFF{00. SOUND ON turns them back on.\n\r"
        : "Game sounds are {0FON{00: a level, a quest, an achievement, a tell, a death\n\r"
          "and a Hyrule secret each have one. SOUND OFF silences them.\n\r", ch );
    if ( !plays )
        send_to_char( "Your client has not said it plays sounds; Mudlet does.\n\r", ch );
}

/*
 * Get one immortal's attention even when they have the staff channel off.
 * That is the whole point of it, so COMM_NOWIZ is deliberately not checked
 * -- only the victim's own COMM_NOBEEP.
 */
void do_beep( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        channel_toggle( ch, COMM_NOBEEP, "Beep" );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC( victim ) )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( IS_SET( victim->comm, COMM_NOBEEP ) )
    {
        send_to_char( "They are not accepting beeps.\n\r", ch );
        return;
    }

    snprintf( buf, sizeof(buf), "\a{%02X%s beeps you.{00\n\r",
              COL_IMMTALK, ch->name );
    send_to_char( buf, victim );

    snprintf( buf, sizeof(buf), "You beep %s.\n\r", victim->name );
    send_to_char( buf, ch );
}


/*
 * Silence one player's tells, rather than MUTE's everything at once.
 */
void do_notell( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Syntax: notell <player>\n\r", ch );
        return;
    }

    if ( ( victim = get_char_world( ch, arg ) ) == NULL || IS_NPC( victim ) )
    {
        send_to_char( "They aren't here.\n\r", ch );
        return;
    }

    if ( rank_protects( ch, victim ) )
    {
        send_to_char( "They are beyond your reach.\n\r", ch );
        return;
    }

    if ( IS_SET( victim->comm, COMM_NOTELL ) )
    {
        REMOVE_BIT( victim->comm, COMM_NOTELL );
        send_to_char( "You may send tells again.\n\r", victim );
        snprintf( buf, sizeof(buf), "%s may send tells again.\n\r",
                  victim->name );
    }
    else
    {
        SET_BIT( victim->comm, COMM_NOTELL );
        send_to_char( "You cannot send tells any more.\n\r", victim );
        snprintf( buf, sizeof(buf), "%s can no longer send tells.\n\r",
                  victim->name );
    }

    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "%s changed NOTELL on %s.",
              ch->name, victim->name );
    wizinfo( buf, LEVEL_IMMORTAL );
}


/*
 * IGNORE: who a player will not hear.
 *
 * The list is pcdata->ignore, capitalised player names one space apart,
 * saved as `Ignore <names>~' (fread_char, case 'I'). Files from the old
 * game carry an `Ignoring' line in the same shape, and it is read into the
 * same list, tidied by ignore_load(). What an ignored player says, emotes,
 * tells, group-tells and puts on a channel does not reach the one ignoring
 * them, and their notes and HISTORY lines drop out of that player's view;
 * staff are never ignored. Nothing else is touched: a blow, a social, a
 * spell or an arrival still lands.
 */

/* The next word of a list, or false at its end. */
static bool ignore_next_word( const char **list, char *word, size_t size )
{
    const char *p = *list;
    size_t len = 0;

    while ( *p == ' ' )
        p++;
    if ( *p == '\0' )
    {
        *list = p;
        return false;
    }
    while ( *p != '\0' && *p != ' ' )
    {
        if ( len + 1 < size )
            word[len++] = *p;
        p++;
    }
    word[len] = '\0';
    *list = p;
    return true;
}


/* A player name: two to twelve letters, nothing else. */
static bool ignore_name_ok( const char *name )
{
    size_t len = 0;

    if ( name == NULL )
        return false;
    for ( ; name[len] != '\0'; len++ )
        if ( !isalpha( (unsigned char) name[len] ) )
            return false;
    return len >= 2 && len <= 12;
}


static int ignore_count( const char *list )
{
    char word[MAX_INPUT_LENGTH];
    int count = 0;

    if ( list == NULL )
        return 0;
    while ( ignore_next_word( &list, word, sizeof(word) ) )
        count++;
    return count;
}


bool ignore_has_name( CHAR_DATA *listener, const char *name )
{
    char word[MAX_INPUT_LENGTH];
    const char *list;

    if ( listener == NULL || IS_NPC(listener) || listener->pcdata == NULL
      || name == NULL || name[0] == '\0' )
        return false;

    list = listener->pcdata->ignore;
    if ( list == NULL )
        return false;
    while ( ignore_next_word( &list, word, sizeof(word) ) )
        if ( !str_cmp( word, name ) )
            return true;
    return false;
}


/* The list as the file gave it, tidied: valid names, capitalised, each
   once, at most IGNORE_MAX -- the old game's lines held repeats. A name a
   rename gave up becomes the name it went to (renames.c): IGNORE follows
   the player, and a list saved before the rename stopped filtering them
   (review of 2b6b5826d, 2026-11-23). Called by the loader, so it says
   nothing; the file keeps names, as it always has. */
void ignore_load( CHAR_DATA *ch, const char *text )
{
    char word[MAX_INPUT_LENGTH];
    char list[MAX_STRING_LENGTH];
    const char *p = text;
    int count = 0;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;

    list[0] = '\0';
    while ( p != NULL && count < IGNORE_MAX
         && ignore_next_word( &p, word, sizeof(word) ) )
    {
        char have[MAX_INPUT_LENGTH];
        char now[MAX_INPUT_LENGTH];
        const char *q = list;
        bool repeat = false;

        if ( !ignore_name_ok( word ) )
            continue;
        if ( rename_current_name( word, now, sizeof(now) ) )
            toc_strlcpy( word, now, sizeof(word) );
        if ( ch->name != NULL && !str_cmp( word, ch->name ) )
            continue;
        while ( ignore_next_word( &q, have, sizeof(have) ) )
            if ( !str_cmp( have, word ) )
                repeat = true;
        if ( repeat )
            continue;

        if ( list[0] != '\0' )
            toc_strlcat( list, " ", sizeof(list) );
        toc_strlcat( list, capitalize( word ), sizeof(list) );
        count++;
    }

    free_string( ch->pcdata->ignore );
    ch->pcdata->ignore = str_dup( list );
}


/* At a rename, every list in memory: the game's players, link-dead ones
   and those at the login prompts. A list on disk follows at its next
   load (ignore_load), so nobody's file is opened here. */
void ignore_follow_renames( void )
{
    DESCRIPTOR_DATA *d;
    CHAR_DATA *wch;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, wch )
        if ( !IS_NPC(wch) && wch->pcdata != NULL && wch->pcdata->ignore != NULL
          && wch->pcdata->ignore[0] != '\0' )
        {
            char *was = str_dup( wch->pcdata->ignore );

            ignore_load( wch, was );
            free_string( was );
        }
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        wch = d->character;
        if ( d->connected == CON_PLAYING || wch == NULL || IS_NPC(wch)
          || wch->pcdata == NULL || wch->pcdata->ignore == NULL
          || wch->pcdata->ignore[0] == '\0' )
            continue;
        {
            char *was = str_dup( wch->pcdata->ignore );

            ignore_load( wch, was );
            free_string( was );
        }
    }
}


/* The player behind a character: a switched immortal's own body. */
static CHAR_DATA *ignore_person( CHAR_DATA *ch )
{
    if ( ch != NULL && IS_NPC(ch) && ch->desc != NULL
      && ch->desc->original != NULL )
        return ch->desc->original;
    return ch;
}


bool is_ignoring( CHAR_DATA *listener, CHAR_DATA *speaker )
{
    listener = ignore_person( listener );
    speaker  = ignore_person( speaker );

    if ( listener == NULL || speaker == NULL || listener == speaker
      || IS_NPC(listener) || listener->pcdata == NULL
      || listener->pcdata->ignore == NULL
      || listener->pcdata->ignore[0] == '\0'
      || IS_NPC(speaker) )
        return false;

    /* Staff are always heard: a warning or an answer from them is the
       one thing nobody may shut out. */
    if ( is_staff( speaker ) )
        return false;

    return ignore_has_name( listener, speaker->name );
}


/* A player in the game by that exact name whom ch can see, or NULL. */
static CHAR_DATA *ignore_find_online( CHAR_DATA *ch, const char *name )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *wch = d->original != NULL ? d->original : d->character;

        if ( d->connected != CON_PLAYING || wch == NULL || IS_NPC(wch) )
            continue;
        if ( !str_cmp( wch->name, name ) && can_see( ch, wch ) )
            return wch;
    }
    return NULL;
}


void do_ignore( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *rch = ignore_person( ch );
    CHAR_DATA *victim;
    char *list;

    if ( rch == NULL || IS_NPC(rch) || rch->pcdata == NULL )
    {
        send_to_char( "Only players can ignore anybody.\n\r", ch );
        return;
    }

    one_argument( argument, arg );
    list = rch->pcdata->ignore;

    if ( arg[0] == '\0' )
    {
        if ( list == NULL || list[0] == '\0' )
        {
            send_to_char( "You are ignoring nobody.\n\r", ch );
            send_to_char( "IGNORE <name> stops you hearing a player; "
                          "HELP IGNORE says what it covers.\n\r", ch );
            return;
        }
        snprintf( buf, sizeof(buf), "You are ignoring (%d of %d): %s\n\r",
                  ignore_count( list ), IGNORE_MAX, list );
        send_to_char( buf, ch );
        send_to_char( "IGNORE <name> again stops ignoring them; "
                      "IGNORE CLEAR stops ignoring everybody.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg, "clear" ) )
    {
        if ( list == NULL || list[0] == '\0' )
        {
            send_to_char( "You are ignoring nobody already.\n\r", ch );
            return;
        }
        free_string( rch->pcdata->ignore );
        rch->pcdata->ignore = str_dup( "" );
        send_to_char( "You stop ignoring everybody.\n\r", ch );
        return;
    }

    if ( !ignore_name_ok( arg ) )
    {
        send_to_char( "A player's name is two to twelve letters.\n\r", ch );
        return;
    }

    /* A name a rename gave up is the player it went to (renames.c). */
    {
        char now[MAX_INPUT_LENGTH];

        if ( rename_current_name( arg, now, sizeof(now) ) )
            toc_strlcpy( arg, now, sizeof(arg) );
    }

    if ( !str_cmp( arg, rch->name ) )
    {
        send_to_char( "You cannot ignore yourself.\n\r", ch );
        return;
    }

    if ( ignore_has_name( rch, arg ) )
    {
        char kept[MAX_STRING_LENGTH];
        char word[MAX_INPUT_LENGTH];
        const char *p = list;

        /* Built before the old list is let go: it is read here. */
        kept[0] = '\0';
        while ( ignore_next_word( &p, word, sizeof(word) ) )
        {
            if ( !str_cmp( word, arg ) )
                continue;
            if ( kept[0] != '\0' )
                toc_strlcat( kept, " ", sizeof(kept) );
            toc_strlcat( kept, word, sizeof(kept) );
        }
        free_string( rch->pcdata->ignore );
        rch->pcdata->ignore = str_dup( kept );
        snprintf( buf, sizeof(buf), "You stop ignoring %s.\n\r",
                  capitalize( arg ) );
        send_to_char( buf, ch );
        return;
    }

    if ( ignore_count( list ) >= IGNORE_MAX )
    {
        snprintf( buf, sizeof(buf),
                  "You are ignoring %d players already, the most there "
                  "can be. Stop ignoring one first.\n\r", IGNORE_MAX );
        send_to_char( buf, ch );
        return;
    }

    if ( ( victim = ignore_find_online( rch, arg ) ) != NULL
      && is_staff( victim ) )
    {
        send_to_char( "The staff cannot be ignored. If one of them is "
                      "troubling you, tell another.\n\r", ch );
        return;
    }

    {
        char grown[MAX_STRING_LENGTH];

        toc_strlcpy( grown, list != NULL ? list : "", sizeof(grown) );
        if ( grown[0] != '\0' )
            toc_strlcat( grown, " ", sizeof(grown) );
        toc_strlcat( grown, capitalize( arg ), sizeof(grown) );
        free_string( rch->pcdata->ignore );
        rch->pcdata->ignore = str_dup( grown );
    }

    snprintf( buf, sizeof(buf),
              "You are ignoring %s now: you will not hear what they say, "
              "emote, tell or put on a channel.\n\r", capitalize( arg ) );
    send_to_char( buf, ch );
}


/*
 * "qui" is one keystroke from "quit" and used to be neither.
 */
void do_qui( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    send_to_char( "If you want to QUIT, you have to spell it out.\n\r", ch );
}


void do_roll( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char *sides;
    int number, faces, total;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Syntax: roll <number>d<sides>, as in 'roll 2d6'.\n\r",
                      ch );
        return;
    }

    if ( ( sides = strchr( arg, 'd' ) ) == NULL
      && ( sides = strchr( arg, 'D' ) ) == NULL )
    {
        send_to_char( "Rolls look like 2d6.\n\r", ch );
        return;
    }

    *sides++ = '\0';
    /* Whole numbers either side of the d: "2d6+3" was rolled as 2d6. */
    if ( !parse_int( arg, INT_MIN, INT_MAX, &number )
      || !parse_int( sides, INT_MIN, INT_MAX, &faces ) )
    {
        send_to_char( "Rolls look like 2d6.\n\r", ch );
        return;
    }

    if ( number < 1 || number > 20 || faces < 2 || faces > 1000 )
    {
        send_to_char( "Between 1 and 20 dice, of 2 to 1000 sides.\n\r", ch );
        return;
    }

    total = dice( number, faces );

    snprintf( buf, sizeof(buf), "You roll %dd%d: {%02X%d{00\n\r",
              number, faces, COL_HIGHLIGHT, total );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "$n rolls %dd%d: %d", number, faces, total );
    act_new_cstr( buf, ch, NULL, NULL, TO_ROOM, POS_RESTING );
}


void do_gossip( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
 
    if (argument[0] == '\0' )
    {
      if (IS_SET(ch->comm,COMM_NOGOSSIP))
      {
        send_to_char("Gossip channel is now ON.\n\r",ch);
        REMOVE_BIT(ch->comm,COMM_NOGOSSIP);
      }
      else
      {
        send_to_char("Gossip channel is now OFF.\n\r",ch);
        SET_BIT(ch->comm,COMM_NOGOSSIP);
      }
    }
    else  /* gossip message sent, turn gossip on if it is off */
    {
        if (IS_SET(ch->comm,COMM_QUIET))
        {
          send_to_char("You must turn off quiet mode first.\n\r",ch);
          return;
        }
 
        if (COMM_BARRED(ch,COMM_NOCHANNELS))
        {
          send_to_char("The gods have revoked your channel privileges.\n\r",ch);
          return;
 
        }
 
      REMOVE_BIT(ch->comm,COMM_NOGOSSIP);
 
      channel_history_add( "gossip", ch, argument );


      snprintf( buf, sizeof(buf), "{%02XYou gossip '%s'{00\n\r",
          COL_GOSSIP, argument );
      send_to_char( buf, ch );
      gmcp_send_channel( ch->desc, "gossip", channel_speaker( ch ), argument );
      for ( d = descriptor_list; d != NULL; d = d->next )
      {
        CHAR_DATA *victim;
 
        victim = d->original ? d->original : d->character;
 
        if ( d->connected == CON_PLAYING &&
             d->character != ch &&
             !IS_SET(victim->comm,COMM_NOGOSSIP) &&
             !IS_SET(victim->comm,COMM_QUIET) &&
             !is_ignoring( victim, ch ) )
        {
            snprintf( buf, sizeof(buf), "{%02X$n gossips '$t'{00", COL_GOSSIP );
            act_new_cstr( buf,
                     ch,argument, d->character, TO_VICT,POS_SLEEPING );
                     gmcp_send_channel( d, "gossip", channel_speaker( ch ), argument );
        }
      }
    }
}


void do_question( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
 
    if (argument[0] == '\0' )
    {
      if (IS_SET(ch->comm,COMM_NOQUESTION))
      {
        send_to_char("Q/A channel is now ON.\n\r",ch);
        REMOVE_BIT(ch->comm,COMM_NOQUESTION);
      }
      else
      {
        send_to_char("Q/A channel is now OFF.\n\r",ch);
        SET_BIT(ch->comm,COMM_NOQUESTION);
      }
    }
    else  /* question message sent, turn question on if it is off */
    {
        if (IS_SET(ch->comm,COMM_QUIET))
        {
          send_to_char("You must turn off quiet mode first.\n\r",ch);
          return;
        }
 
        if (COMM_BARRED(ch,COMM_NOCHANNELS))
        {
          send_to_char("The gods have revoked your channel privileges.\n\r",ch);
          return;
 
        }
 
      REMOVE_BIT(ch->comm,COMM_NOQUESTION);
 
      channel_history_add( "question", ch, argument );


      snprintf( buf, sizeof(buf), "{%02XYou question '%s'{00\n\r",
          COL_QUESTION, argument );
      send_to_char( buf, ch );
      gmcp_send_channel( ch->desc, "question", channel_speaker( ch ), argument );
      for ( d = descriptor_list; d != NULL; d = d->next )
      {
        CHAR_DATA *victim;
 
        victim = d->original ? d->original : d->character;
 
        if ( d->connected == CON_PLAYING &&
             d->character != ch &&
             !IS_SET(victim->comm,COMM_NOQUESTION) &&
             !IS_SET(victim->comm,COMM_QUIET) &&
             !is_ignoring( victim, ch ) )
        {
            snprintf( buf, sizeof(buf), "{%02X$n questions '$t'{00", COL_QUESTION );
            act_new_cstr( buf,
                     ch,argument, d->character, TO_VICT,POS_SLEEPING );
                     gmcp_send_channel( d, "question", channel_speaker( ch ), argument );
        }
      }
    }
}


void do_music( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
 
    if (argument[0] == '\0' )
    {
      if (IS_SET(ch->comm,COMM_NOMUSIC))
      {
        send_to_char("Music channel is now ON.\n\r",ch);
        REMOVE_BIT(ch->comm,COMM_NOMUSIC);
      }
      else
      {
        send_to_char("Music channel is now OFF.\n\r",ch);
        SET_BIT(ch->comm,COMM_NOMUSIC);
      }
    }
    else  /* music message sent, turn music on if it is off */
    {
        if (IS_SET(ch->comm,COMM_QUIET))
        {
          send_to_char("You must turn off quiet mode first.\n\r",ch);
          return;
        }
 
        if (COMM_BARRED(ch,COMM_NOCHANNELS))
        {
          send_to_char("The gods have revoked your channel privileges.\n\r",ch);
          return;
 
        }
 
      REMOVE_BIT(ch->comm,COMM_NOMUSIC);
 
      channel_history_add( "music", ch, argument );


      snprintf( buf, sizeof(buf), "{%02XYou MUSIC: '%s'{00\n\r",
          COL_SOCIALS, argument );
      send_to_char( buf, ch );
      gmcp_send_channel( ch->desc, "music", channel_speaker( ch ), argument );
      for ( d = descriptor_list; d != NULL; d = d->next )
      {
        CHAR_DATA *victim;
 
        victim = d->original ? d->original : d->character;
 
        if ( d->connected == CON_PLAYING &&
             d->character != ch &&
             !IS_SET(victim->comm,COMM_NOMUSIC) &&
             !IS_SET(victim->comm,COMM_QUIET) &&
             !is_ignoring( victim, ch ) )
        {
            snprintf( buf, sizeof(buf), "{%02X$n MUSIC: '$t'{00", COL_SOCIALS );
            act_new_cstr( buf,
                     ch,argument, d->character, TO_VICT,POS_SLEEPING );
                     gmcp_send_channel( d, "music", channel_speaker( ch ), argument );
        }
      }
    }
}


/*
 * ------------------------------------------------------------------------
 * Notes.
 *
 * Only load_notes() survived the port: the struct and the globals were
 * still here and the game read area/notes.txt at every boot into a list
 * nothing could reach, while do_note was a stub. This is the rest of it.
 *
 * Composition is explicit -- `note to', `note subject', `note +' -- rather
 * than the editor mode stock ROM drops you into. A draft then survives
 * anything short of a reboot, and nothing about it depends on the client
 * behaving well with a raw text-entry mode.
 * ------------------------------------------------------------------------
 */

/* Is this note addressed to ch, or from them? */
bool is_note_to( CHAR_DATA *ch, NOTE_DATA *pnote )
{
    if ( ch == NULL || pnote == NULL || pnote->to_list == NULL )
        return FALSE;

    if ( pnote->sender != NULL && !str_cmp( ch->name, pnote->sender ) )
        return TRUE;

    /* IGNORE: an ignored player's notes leave this board altogether, so
       the numbers LIST prints and READ takes still agree. */
    if ( pnote->sender != NULL && ignore_has_name( ch, pnote->sender ) )
        return FALSE;

    if ( is_name( "all", pnote->to_list ) )
        return TRUE;

    /* Staff by level (owner, 2026-11-12: "staff-only should ONLY apply
       to actual immortals level 60+"): a mortal given trust to run some
       staff commands is not addressed by mail to the immortals. */
    if ( is_staff( ch )
    &&   is_name( "immortal", pnote->to_list ) )
        return TRUE;

    return is_name( ch->name, pnote->to_list );
}


/*
 * Write the list back out in exactly the shape load_notes() reads.
 * Called after every change: the file is small and a note lost to a crash
 * is a note the sender believes was delivered.
 */
/* One field of notes.txt. A tilde ends a field there (fread_string), so
   one inside a sender, subject or text cut the field short and left the
   rest to be read as the next keyword: a mortal's "note + a~b" stopped
   the next boot (review, 2026-11-29). Written as '-', whatever path made
   the note -- the input paths smash it too, so what is shown is what is
   kept. */
static void note_put_field( FILE *fp, const char *text )
{
    for ( ; text != NULL && *text != '\0'; text++ )
        fputc( *text == '~' ? '-' : *text, fp );
}

/* True only when the board on the disk is now the board in memory. Every
   caller that tells somebody a note went out asks first: a board that
   could not be written said "Note sent." and the note was gone at the
   next boot (review, 2026-11-30). */
bool save_notes( void )
{
    FILE *fp;
    NOTE_DATA *pnote;

    /* Written aside, flushed to the disk and renamed over, so a crash, a
       power cut or a full disk part way through keeps the board as it was
       instead of truncating it. */
    if ( ( fp = fopen( NOTE_FILE ".tmp", "w" ) ) == NULL )
    {
        bug( "save_notes: cannot open " NOTE_FILE ".tmp", 0 );
        return false;
    }

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
        fputs( "Sender  ", fp );  note_put_field( fp, pnote->sender );  fputs( "~\n", fp );
        fputs( "Date    ", fp );  note_put_field( fp, pnote->date );    fputs( "~\n", fp );
        fprintf( fp, "Stamp   %ld\n", (long) pnote->date_stamp );
        fprintf( fp, "Seq     %ld\n", pnote->seq );
        fputs( "To      ", fp );  note_put_field( fp, pnote->to_list ); fputs( "~\n", fp );
        fputs( "Subject ", fp );  note_put_field( fp, pnote->subject ); fputs( "~\n", fp );
        fputs( "Text\n", fp );    note_put_field( fp, pnote->text );    fputs( "\n~\n\n", fp );
    }

    /* Uncertain is renamed into place, only not confirmed on the disk:
       the board the game reads is this one. */
    return durable_commit( fp, NOTE_FILE ".tmp", NOTE_FILE ) != DURABLE_FAILED;
}

/*
 * The order notes were posted in, and how far a character has read.
 *
 * A note's place is (date_stamp, seq): seq numbers every note on the board
 * in the order it was posted (note_next_seq). The stamp alone is a second,
 * and two replies queued together are posted in the same one; NOTE READ
 * moved the reader's cursor to the first one's stamp and the second, no
 * later, was never shown (review, 2026-12-02). The cursor is
 * (last_note, last_note_seq) and every check of what is unread -- LIST,
 * UNREAD, READ, CATCHUP, the login count -- asks note_unread. A cursor
 * from a player file saved before seq has NOTE_SEQ_ALL: everything up to
 * and at its stamp is read, as it was.
 */
long note_seq_top = 0;

long note_next_seq( void )
{
    if ( note_seq_top < LONG_MAX - 1 )
        note_seq_top++;
    return note_seq_top;
}

/* The stamp a note posted now takes: the clock, but never below the
   board's newest stamp. A note posted while the clock was behind took a
   stamp below notes posted before it, and was behind the cursor of
   everybody who had read those (review finding 12, 2026-12-02). */
time_t note_next_stamp( void )
{
    const NOTE_DATA *pnote;
    time_t stamp = current_time;

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
        if ( pnote->date_stamp > stamp )
            stamp = pnote->date_stamp;
    return stamp;
}

/* The unread note to ch that comes first in (stamp, seq) order, or NULL:
   what NOTE READ shows next. The board's own order can differ (a Seq
   given at load to a note ahead of a later one of the same second), and
   reading in board order moved the cursor past a note never shown. */
NOTE_DATA *note_next_unread( CHAR_DATA *ch )
{
    NOTE_DATA *pnote, *best = NULL;

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
        if ( !is_note_to( ch, pnote ) || !note_unread( ch, pnote ) )
            continue;
        if ( best == NULL || pnote->date_stamp < best->date_stamp
        ||   ( pnote->date_stamp == best->date_stamp && pnote->seq < best->seq ) )
            best = pnote;
    }
    return best;
}

bool note_unread( const CHAR_DATA *ch, const NOTE_DATA *pnote )
{
    if ( pnote->date_stamp != ch->last_note )
        return pnote->date_stamp > ch->last_note;
    return pnote->seq > ch->last_note_seq;
}

/* Read up to and including pnote; never moves the cursor back. */
void note_mark_read( CHAR_DATA *ch, const NOTE_DATA *pnote )
{
    if ( !note_unread( ch, pnote ) )
        return;
    ch->last_note     = pnote->date_stamp;
    ch->last_note_seq = pnote->seq;
}

/* Take a note off the board and free it. The board is not saved here. */
void note_unpost( NOTE_DATA *pnote )
{
    NOTE_DATA *prev;

    if ( pnote == NULL )
        return;
    if ( note_list == pnote )
        note_list = pnote->next;
    else
    {
        for ( prev = note_list; prev != NULL && prev->next != pnote; prev = prev->next )
            ;
        if ( prev != NULL )
            prev->next = pnote->next;
    }
    free_string( pnote->text );
    free_string( pnote->subject );
    free_string( pnote->to_list );
    free_string( pnote->date );
    free_string( pnote->sender );
    free_mem( pnote, sizeof(*pnote) );
}


/*
 * A note's names as the characters go by now (renames.c): every name in
 * its To line that a rename gave up becomes the name it went to, and so
 * does its sender. Notes are mail addressed by name, and an old name left
 * on one let whoever took the name next read it, while the renamed player
 * could not (review of 2b6b5826d, 2026-11-23). True when it changed.
 */
static bool note_follow_renames( NOTE_DATA *pnote )
{
    char now[MAX_STRING_LENGTH];
    bool changed = false;

    if ( pnote == NULL )
        return false;
    if ( pnote->to_list != NULL
    &&   rename_follow_words( pnote->to_list, now, sizeof(now) ) )
    {
        free_string( pnote->to_list );
        pnote->to_list = str_dup( now );
        changed = true;
    }
    if ( pnote->sender != NULL
    &&   rename_current_name( pnote->sender, now, sizeof(now) ) )
    {
        free_string( pnote->sender );
        pnote->sender = str_dup( now );
        changed = true;
    }
    return changed;
}

/* Every note on the board, and the board saved when one changed: at a
   rename, and at boot for a rename a crash cut off before this. Returns
   how many notes changed. */
int notes_follow_renames( void )
{
    NOTE_DATA *pnote;
    int changed = 0;

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
        if ( note_follow_renames( pnote ) )
            changed++;
    if ( changed > 0 && !save_notes( ) )
        log_string( "Notes: a rename's change to the board could not be saved yet; "
                    "the next save of the board writes it." );
    return changed;
}


/* A blank draft on ch, ready for to/subject/text. */
static void note_start( CHAR_DATA *ch )
{
    NOTE_DATA *pnote;

    if ( ch->pnote != NULL )
        return;

    pnote = alloc_mem( sizeof(*pnote) );

    pnote->next       = NULL;
    pnote->sender     = str_dup( ch->name );
    pnote->date       = str_dup( "" );
    pnote->to_list    = str_dup( "" );
    pnote->subject    = str_dup( "" );
    pnote->text       = str_dup( "" );
    pnote->old_text   = NULL;
    pnote->date_stamp = 0;
    pnote->seq        = 0;              /* given at NOTE SEND */

    ch->pnote = pnote;
}


/* Also from free_char: a draft a player quit with was never freed
   (review, Dec 4, 2026). */
void note_discard( CHAR_DATA *ch )
{
    NOTE_DATA *pnote = ch->pnote;

    if ( pnote == NULL )
        return;

    free_string( pnote->text );
    free_string( pnote->subject );
    free_string( pnote->to_list );
    free_string( pnote->date );
    free_string( pnote->sender );

    pnote->text = pnote->subject = pnote->to_list = NULL;
    pnote->date = pnote->sender = NULL;

    free_mem( pnote, sizeof(*pnote) );
    ch->pnote   = NULL;
}


/*
 * The Nth note addressed to this character, counted the way the list
 * numbers them -- so a number a player read off the screen means the
 * same thing to every command that takes one.
 */
static NOTE_DATA *note_by_number( CHAR_DATA *ch, int number )
{
    NOTE_DATA *pnote;
    int count = 0;

    if ( number < 1 )
        return NULL;

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
        if ( !is_note_to( ch, pnote ) )
            continue;
        if ( ++count == number )
            return pnote;
    }

    return NULL;
}

/* Case-insensitive substring, for searching a board by hand. */
static bool note_contains( const char *haystack, const char *needle )
{
    size_t span;
    size_t left;

    if ( haystack == NULL || needle == NULL || needle[0] == '\0' )
        return false;

    span = strlen( needle );
    left = strlen( haystack );

    /* Walk the remaining length down rather than measuring it again
       each step: a note runs to two kilobytes and this is called
       three times per note per search. */
    while ( left >= span )
    {
        if ( !str_prefix( needle, haystack ) )
            return true;
        haystack++;
        left--;
    }

    return false;
}

/*
 * One lister behind LIST, UNREAD and SEARCH, so the numbering can never
 * disagree between them: the number shown is always the note's place in
 * the full list, never its place in the filtered one. A player who
 * searches and then reads the number they were shown gets the note they
 * were looking at.
 */
#define NOTE_FILTER_ALL     0
#define NOTE_FILTER_UNREAD  1
#define NOTE_FILTER_MATCH   2

static void note_list_filtered( CHAR_DATA *ch, int filter, const char *needle )
{
    /* Grown as it is written: the board lists oldest first, and a
       4,096-byte array left the newest notes off (growable output
       buffers, 2026-11-12). */
    DString out;
    char line[MAX_INPUT_LENGTH];
    NOTE_DATA *pnote;
    int number = 0;
    int shown = 0;
    bool full = false;

    dstring_init_limit( &out, DSTRING_OUTPUT_MAX );

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
        bool unread;

        if ( !is_note_to( ch, pnote ) )
            continue;

        number++;
        unread = note_unread( ch, pnote );

        if ( filter == NOTE_FILTER_UNREAD && !unread )
            continue;
        if ( filter == NOTE_FILTER_MATCH
        &&   !note_contains( pnote->sender, needle )
        &&   !note_contains( pnote->subject, needle )
        &&   !note_contains( pnote->text, needle ) )
            continue;

        snprintf( line, sizeof(line), "%3d)%s %-12s %-28s %s\n\r",
            number,
            unread ? " {0FN{00" : "  ",
            pnote->sender  ? pnote->sender  : "(nobody)",
            pnote->subject ? pnote->subject : "(no subject)",
            pnote->date    ? pnote->date    : "" );

        if ( !dstring_fits( &out, strlen( line ) + 128 ) )
        {
            full = true;
            break;
        }
        dstring_append_cstr( &out, line );
        shown++;
    }

    if ( shown == 0 )
    {
        if ( filter == NOTE_FILTER_UNREAD )
            send_to_char( "You have read everything addressed to you.\n\r", ch );
        else if ( filter == NOTE_FILTER_MATCH )
            send_to_char( "No note of yours mentions that.\n\r", ch );
        else
            send_to_char( "There are none.\n\r", ch );
        dstring_free( &out );
        return;
    }

    snprintf( line, sizeof(line),
        "\n\r%d note%s%s. Read one with '{0Fnote read <number>{00'%s\n\r",
        shown, shown == 1 ? "" : "s",
        full ? " (more would not fit)" : "",
        filter == NOTE_FILTER_ALL
            ? ", or reply with '{0Fnote reply <number>{00'." : "." );
    dstring_append_cstr( &out, line );

    page_to_char( dstring_cstr( &out ), ch );
    dstring_free( &out );
}

void do_note( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    NOTE_DATA *pnote;
    int number;
    int count;

    if ( IS_NPC(ch) )
        return;

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' || !str_cmp( arg, "list" ) )
    {
        send_to_char( "Notes addressed to you:\n\r", ch );
        note_list_filtered( ch, NOTE_FILTER_ALL, NULL );
        return;
    }

    if ( !str_cmp( arg, "unread" ) || !str_cmp( arg, "new" ) )
    {
        send_to_char( "Waiting for you:\n\r", ch );
        note_list_filtered( ch, NOTE_FILTER_UNREAD, NULL );
        return;
    }

    if ( !str_cmp( arg, "search" ) || !str_cmp( arg, "find" ) )
    {
        if ( argument[0] == '\0' )
        {
            send_to_char( "Search your notes for what?\n\r", ch );
            return;
        }

        snprintf( buf, sizeof(buf), "Notes mentioning '%s':\n\r", argument );
        send_to_char( buf, ch );
        note_list_filtered( ch, NOTE_FILTER_MATCH, argument );
        return;
    }

    if ( !str_cmp( arg, "catchup" ) )
    {
        count = 0;
        for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
        {
            if ( is_note_to( ch, pnote ) && note_unread( ch, pnote ) )
                count++;
        }

        if ( count == 0 )
        {
            send_to_char( "Nothing is waiting.\n\r", ch );
            return;
        }

        /* Up to the last note on the board, not to the clock: a note
           posted later in this same second is still new. */
        for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
            note_mark_read( ch, pnote );
        snprintf( buf, sizeof(buf),
            "%d note%s marked as read without opening %s.\n\r",
            count, count == 1 ? "" : "s", count == 1 ? "it" : "them" );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_cmp( arg, "reply" ) || !str_cmp( arg, "forward" ) )
    {
        bool forwarding = ( arg[0] == 'f' || arg[0] == 'F' );
        char who[MAX_INPUT_LENGTH];
        const char *subject;
        NOTE_DATA *source;

        argument = one_argument( argument, arg2 );

        if ( !parse_int( arg2, INT_MIN, INT_MAX, &number ) )
        {
            send_to_char( forwarding
                ? "Syntax: note forward <number> <player>\n\r"
                : "Syntax: note reply <number>\n\r", ch );
            return;
        }

        if ( ( source = note_by_number( ch, number ) ) == NULL )
        {
            send_to_char( "There is no note by that number.\n\r", ch );
            return;
        }

        if ( forwarding )
        {
            one_argument( argument, who );
            if ( who[0] == '\0' )
            {
                send_to_char( "Forward it to whom?\n\r", ch );
                return;
            }
        }
        else
        {
            /* Back to whoever wrote it, which is the whole point. */
            toc_strlcpy( who, source->sender != NULL ? source->sender : "",
                sizeof(who) );
            if ( who[0] == '\0' )
            {
                send_to_char( "That note has no sender to answer.\n\r", ch );
                return;
            }
        }

        note_start( ch );

        free_string( ch->pnote->to_list );
        ch->pnote->to_list = str_dup( who );

        subject = source->subject != NULL ? source->subject : "(no subject)";
        /* One Re: is a reply; four is a mess. */
        if ( forwarding )
            snprintf( buf, sizeof(buf), "Fwd: %s", subject );
        else if ( !str_prefix( "Re:", subject ) )
            snprintf( buf, sizeof(buf), "%s", subject );
        else
            snprintf( buf, sizeof(buf), "Re: %s", subject );

        free_string( ch->pnote->subject );
        ch->pnote->subject = str_dup( buf );

        if ( forwarding && source->text != NULL )
        {
            /* Carry the original across, marked as somebody else's
               words rather than silently becoming yours. */
            snprintf( buf, sizeof(buf), "--- forwarded from %s ---\n\r%s"
                "--- ends ---\n\r",
                source->sender != NULL ? source->sender : "somebody",
                source->text );
            if ( strlen( buf ) < MAX_STRING_LENGTH / 2 )
            {
                free_string( ch->pnote->text );
                ch->pnote->text = str_dup( buf );
            }
        }

        snprintf( buf, sizeof(buf),
            "%s %s, subject '%s'.\n\r"
            "Add lines with '{0Fnote +{00' and send it with '{0Fnote send{00'.\n\r",
            forwarding ? "Forwarding to" : "Replying to",
            who, ch->pnote->subject );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_cmp( arg, "read" ) )
    {
        /* `note read next', or a bare `note read', walks the unread ones --
           which is how the help has always described it. */
        if ( argument[0] == '\0' || !str_prefix( argument, "next" ) )
        {
            /* The first unread in (stamp, seq) order, never board order. */
            if ( ( pnote = note_next_unread( ch ) ) != NULL )
            {
                snprintf( buf, sizeof(buf),
                    "From:    %s\n\rTo:      %s\n\rDate:    %s\n\rSubject: %s\n\r\n\r",
                    pnote->sender  ? pnote->sender  : "(nobody)",
                    pnote->to_list ? pnote->to_list : "",
                    pnote->date    ? pnote->date    : "",
                    pnote->subject ? pnote->subject : "(no subject)" );
                send_to_char( buf, ch );
                page_to_char( pnote->text ? pnote->text : "", ch );
                note_mark_read( ch, pnote );
                return;
            }

            send_to_char( "You have no unread notes.\n\r", ch );
            return;
        }

        if ( !parse_int( argument, INT_MIN, INT_MAX, &number ) )
        {
            send_to_char( "Read which note? Use its number from 'note list'.\n\r", ch );
            return;
        }

        count  = 0;

        for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
        {
            if ( !is_note_to( ch, pnote ) )
                continue;

            if ( ++count != number )
                continue;

            snprintf( buf, sizeof(buf),
                "From:    %s\n\rTo:      %s\n\rDate:    %s\n\rSubject: %s\n\r\n\r",
                pnote->sender  ? pnote->sender  : "(nobody)",
                pnote->to_list ? pnote->to_list : "",
                pnote->date    ? pnote->date    : "",
                pnote->subject ? pnote->subject : "(no subject)" );
            send_to_char( buf, ch );
            page_to_char( pnote->text ? pnote->text : "", ch );

            /* Reading the newest note you have seen is what clears the
               unread marker; an older one leaves it alone. */
            note_mark_read( ch, pnote );
            return;
        }

        send_to_char( "There is no note by that number.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg, "to" ) )
    {
        if ( argument[0] == '\0' )
        {
            send_to_char( "Address the note to whom? 'all' reaches everybody.\n\r", ch );
            return;
        }

        smash_tilde( argument );    /* notes.txt's field end (save_notes) */
        note_start( ch );
        free_string( ch->pnote->to_list );
        ch->pnote->to_list = str_dup( argument );
        snprintf( buf, sizeof(buf), "Addressed to: %s\n\r", argument );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_cmp( arg, "subject" ) )
    {
        if ( argument[0] == '\0' )
        {
            send_to_char( "Give the note a subject.\n\r", ch );
            return;
        }

        smash_tilde( argument );
        note_start( ch );
        free_string( ch->pnote->subject );
        ch->pnote->subject = str_dup( argument );
        snprintf( buf, sizeof(buf), "Subject: %s\n\r", argument );
        send_to_char( buf, ch );
        return;
    }

    if ( !str_cmp( arg, "+" ) || !str_cmp( arg, "text" ) )
    {
        if ( argument[0] == '\0' )
        {
            send_to_char( "Add what? 'note + <line of text>'.\n\r", ch );
            return;
        }

        smash_tilde( argument );
        note_start( ch );

        /* Bounded: a note is written to a shared file that every player
           can list, so one person cannot make it unbounded. */
        if ( strlen( ch->pnote->text ) + strlen( argument ) + 2
             >= MAX_STRING_LENGTH / 2 )
        {
            send_to_char( "This note is already as long as it can be.\n\r", ch );
            return;
        }

        snprintf( buf, sizeof(buf), "%s%s\n\r", ch->pnote->text, argument );
        free_string( ch->pnote->text );
        ch->pnote->text = str_dup( buf );
        send_to_char( "Line added.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg, "-" ) )
    {
        char *cut;

        if ( ch->pnote == NULL || ch->pnote->text[0] == '\0' )
        {
            send_to_char( "There is nothing to take back.\n\r", ch );
            return;
        }

        toc_strlcpy( buf, ch->pnote->text, sizeof(buf) );

        /* Drop the trailing newline pair, then everything after the one
           before it -- which is the start of the last line. */
        {
            size_t length = strlen( buf );

            while ( length > 0 && ( buf[length - 1] == '\n'
                                 || buf[length - 1] == '\r' ) )
                buf[--length] = '\0';

            cut = strrchr( buf, '\n' );
            if ( cut == NULL )
                buf[0] = '\0';
            else
                *(cut + 1) = '\0';
        }

        free_string( ch->pnote->text );
        ch->pnote->text = str_dup( buf );
        send_to_char( "Last line removed.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg, "show" ) )
    {
        if ( ch->pnote == NULL )
        {
            send_to_char( "You are not writing a note.\n\r", ch );
            return;
        }

        snprintf( buf, sizeof(buf), "To:      %s\n\rSubject: %s\n\r\n\r",
            ch->pnote->to_list[0] != '\0' ? ch->pnote->to_list : "(nobody yet)",
            ch->pnote->subject[0] != '\0' ? ch->pnote->subject : "(none yet)" );
        send_to_char( buf, ch );
        send_to_char( ch->pnote->text[0] != '\0'
                          ? ch->pnote->text : "(no text yet)\n\r", ch );
        return;
    }

    if ( !str_cmp( arg, "clear" ) )
    {
        if ( ch->pnote == NULL )
        {
            send_to_char( "You are not writing a note.\n\r", ch );
            return;
        }

        note_discard( ch );
        send_to_char( "Note discarded.\n\r", ch );
        return;
    }

    if ( !str_cmp( arg, "send" ) || !str_cmp( arg, "post" ) )
    {
        NOTE_DATA *last = NULL;

        if ( ch->pnote == NULL )
        {
            send_to_char( "You are not writing a note.\n\r", ch );
            return;
        }

        /* NONOTE (staff) took the right away; the draft is kept. */
        if ( IS_SET( ch->comm, COMM_NONOTE ) )
        {
            send_to_char( "Your note privileges have been revoked; the note "
                          "is kept as your draft.\n\r", ch );
            return;
        }

        if ( ch->pnote->to_list[0] == '\0' )
        {
            send_to_char( "Address it first: 'note to <name>'.\n\r", ch );
            return;
        }

        if ( ch->pnote->subject[0] == '\0' )
        {
            send_to_char( "Give it a subject first: 'note subject <text>'.\n\r", ch );
            return;
        }

        if ( ch->pnote->text[0] == '\0' )
        {
            send_to_char( "Write something first: 'note + <line>'.\n\r", ch );
            return;
        }

        pnote = ch->pnote;
        ch->pnote = NULL;
        /* Whatever path filled it -- a reply or forward copies another
           note's subject and text -- no field keeps a tilde. */
        smash_tilde( pnote->to_list );
        smash_tilde( pnote->subject );
        smash_tilde( pnote->text );
        /* Addressed to a name a rename gave up: it goes to the character
           that name became, never to whoever might hold the name next. */
        note_follow_renames( pnote );

        free_string( pnote->date );
        pnote->date       = str_dup( ctime( &current_time ) );
        pnote->date_stamp = note_next_stamp( );
        pnote->seq        = note_next_seq( );

        /* ctime leaves a newline on the end, which would break the one
           line per field the file format expects. */
        {
            size_t length = strlen( pnote->date );

            while ( length > 0 && ( pnote->date[length - 1] == '\n'
                                 || pnote->date[length - 1] == '\r' ) )
                ((char *) pnote->date)[--length] = '\0';
        }

        pnote->next = NULL;
        if ( note_list == NULL )
            note_list = pnote;
        else
        {
            for ( last = note_list; last->next != NULL; last = last->next )
                ;
            last->next = pnote;
        }

        if ( !save_notes( ) )
        {
            /* Off the board again and back in their hands: told it went,
               it was gone at the next boot; left on, a second SEND would
               post it twice once the board could be written. */
            if ( last != NULL && last->next == pnote )
                last->next = NULL;
            else if ( note_list == pnote )
                note_list = NULL;
            ch->pnote = pnote;
            send_to_char( "The note board could not be saved, so your note was not sent.\n\r"
                          "It is still your draft: NOTE SEND tries again.\n\r", ch );
            snprintf( buf, sizeof(buf), "%s's note to %s was not sent: the board could not "
                      "be saved.", ch->name, pnote->to_list );
            log_string( buf );
            return;
        }
        send_to_char( "Note sent.\n\r", ch );

        /* Who wrote to whom, never what: log/ is published, and a note to
           one person is mail (audit lead, 2026-10-22). */
        snprintf( buf, sizeof(buf), "%s posted a note to %s.",
                  ch->name, pnote->to_list );
        log_string( buf );
        return;
    }

    if ( !str_cmp( arg, "remove" ) )
    {
        NOTE_DATA *prev = NULL;

        if ( !parse_int( argument, INT_MIN, INT_MAX, &number ) )
        {
            send_to_char( "Remove which note? Use its number from 'note list'.\n\r", ch );
            return;
        }

        count  = 0;

        for ( pnote = note_list; pnote != NULL; prev = pnote, pnote = pnote->next )
        {
            if ( !is_note_to( ch, pnote ) )
                continue;

            if ( ++count != number )
                continue;

            /* Your own note, one addressed to you by name, or staff
               clearing the board. A note to all is not yours to delete
               just because you can read it. */
            if ( !is_staff( ch )
              && str_cmp( ch->name, pnote->sender )
              && !is_name( ch->name, pnote->to_list ) )
            {
                send_to_char( "That note is not yours to remove.\n\r", ch );
                return;
            }

            if ( prev == NULL )
                note_list = pnote->next;
            else
                prev->next = pnote->next;

            /* Put back where it was when the board cannot be written:
               "removed" and back again at the next boot is no removal. */
            if ( !save_notes( ) )
            {
                if ( prev == NULL )
                    note_list = pnote;
                else
                    prev->next = pnote;
                send_to_char( "The note board could not be saved, so the note is still "
                              "there. Try again in a moment.\n\r", ch );
                return;
            }

            free_string( pnote->text );
            free_string( pnote->subject );
            free_string( pnote->to_list );
            free_string( pnote->date );
            free_string( pnote->sender );
            pnote->text = pnote->subject = pnote->to_list = NULL;
            pnote->date = pnote->sender = NULL;
            free_mem( pnote, sizeof(*pnote) );

            send_to_char( "Note removed.\n\r", ch );
            return;
        }

        send_to_char( "There is no note by that number.\n\r", ch );
        return;
    }

    send_to_char( "Syntax:\n\r", ch );
    send_to_char( "  note list                 notes addressed to you\n\r", ch );
    send_to_char( "  note read <number>        read one\n\r", ch );
    send_to_char( "  note remove <number>      remove one of yours\n\r", ch );
    send_to_char( "\n\r", ch );
    send_to_char( "  note to <name|all>        start one, or change who it goes to\n\r", ch );
    send_to_char( "  note subject <text>       set the subject\n\r", ch );
    send_to_char( "  note + <line>             add a line of text\n\r", ch );
    send_to_char( "  note show                 read back your draft\n\r", ch );
    send_to_char( "  note clear                throw the draft away\n\r", ch );
    send_to_char( "  note -                    take back the last line\n\r", ch );
    send_to_char( "  note post                 post it\n\r", ch );
}


void do_say( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    bool unheard = false;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Say what?\n\r", ch );
	return;
    }

    if ( !IS_NPC(ch) && IS_SET(ch->comm, COMM_MUTE) )
    {
        send_to_char( "The gods have silenced you!\n\r", ch );
        return;
    }

    /* Swedish and drunk slurring, if either is on the speaker. */
    argument = speak_filter( ch, argument );

    /* Code Safety: snprintf */
    /* What was said goes in as $t, as it does for the room: in the format
       a typed $ was read as an act() code and the echo came back mangled. */
    snprintf( buf, sizeof(buf), "{%02XYou say '$t'{00\n\r", COL_SAYS );
    act( buf, ch, argument, NULL, TO_CHAR );

    snprintf( buf, sizeof(buf), "{%02X$n says '$t'{00", COL_SAYS );
    act_speech( buf, ch, argument, NULL, TO_ROOM, POS_RESTING );

    /*
     * A say is room-local, and that decides how it is recorded.
     *
     * It goes to the journal, which is the staff record of what was
     * said, and to the chat pane of everybody who was standing here
     * to hear it -- the same position gate act() just used, so a
     * sleeper who was not shown the line does not receive it either.
     *
     * It deliberately does NOT go into the shared HISTORY rings.
     * Those are replayed to whoever asks, including people who were
     * nowhere near at the time, and a room conversation replayed to
     * the whole mud is a leak rather than a feature. A say can only
     * honestly be replayed to somebody who was there, and nothing
     * remembers who that was.
     */
    /* Not a questmaster's (owner, 2026-11-24): Questor Thews's quest patter
       -- "Fortune favors the bold", the reward -- was 415 of the 416 says
       in the journal, and buried the players' talk in the website's chat
       log. A shopkeeper's say is still recorded; so is a switched
       immortal's, who has a connection. */
    if ( !IS_NPC( ch ) || ch->desc != NULL || !IS_SET( ch->act, ACT_QUESTM ) )
        channel_journal_record( "say", channel_speaker( ch ), argument );

    if ( ch->in_room != NULL )
    {
        CHAR_DATA *rch;

        for ( rch = ch->in_room->people; rch != NULL;
              rch = rch->next_in_room )
        {
            if ( IS_NPC(rch) || rch->desc == NULL )
                continue;
            if ( rch != ch && rch->position < POS_RESTING )
                continue;
            if ( wizinvis_hides( ch, rch ) )
            {
                unheard = true;
                continue;
            }
            if ( is_ignoring( rch, ch ) )
                continue;
            gmcp_send_channel( rch->desc, "say", channel_speaker( ch ), argument );
        }
    }

    /* act() dropped the line for them, so say so: a wizinvis speaker
       otherwise sees "You say" and believes it was heard. */
    if ( unheard )
    {
        snprintf( buf, sizeof(buf),
            "(You are wizinvis: nobody below level %d here heard that.)\n\r",
            ch->invis_level );
        send_to_char( buf, ch );
    }

    /* Anything said in the Oracle's sanctum is said to her -- it is a
       one-supplicant room, so there is no room chat to filter out.  "done"
       and its kin end the audience; everything else is a question. */
    if ( !IS_NPC(ch) && oracle_here(ch) )
        oracle_listen( ch, argument );

    /* Holding the Marauder's Map and speaking its phrases upgrades it for
       the current login session (marauder.c). */
    if ( !IS_NPC(ch) )
    {
        marauder_map_say( ch, argument );
        hp_elder_wand_say( ch, argument );
    }

    return;
}


void do_shout( CHAR_DATA *ch, char *argument )
{
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];

    if (argument[0] == '\0' )
    {
      if (IS_SET(ch->comm,COMM_NOSHOUT))
      {
        send_to_char("You can hear shouts again.\n\r",ch);
        REMOVE_BIT(ch->comm,COMM_NOSHOUT);
      }
      else
      {
        send_to_char("You will no longer hear shouts.\n\r",ch);
        SET_BIT(ch->comm,COMM_NOSHOUT);
      }
      return;
    }

    /* The staff ban (NOSHOUT) is its own bit, so SHOUT alone above never
       lifts it; MUTE bars it too. */
    if ( COMM_BARRED(ch, COMM_SHOUTBAN) || IS_SET(ch->comm, COMM_NOSHOUT) )
    {
        send_to_char( "You can't shout.\n\r", ch );
        return;
    }

    REMOVE_BIT(ch->comm,COMM_NOSHOUT);

    WAIT_STATE( ch, 12 );
    
    /* Code Safety: snprintf */
    channel_history_add( "shout", ch, argument );

    snprintf( buf, sizeof(buf), "{%02XYou shout '%s'{00\n\r", COL_SHOUTS, argument );
    send_to_char( buf, ch );
    gmcp_send_channel( ch->desc, "shout", channel_speaker( ch ), argument );
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	CHAR_DATA *victim;

	victim = d->original ? d->original : d->character;

	if ( d->connected == CON_PLAYING &&
	     d->character != ch &&
             !IS_SET(victim->comm, COMM_NOSHOUT) &&
	     !IS_SET(victim->comm, COMM_QUIET) &&
	     !is_ignoring( victim, ch ) )
	{
            snprintf( buf, sizeof(buf), "{%02X$n shouts '$t'{00", COL_SHOUTS );
            act_new_cstr(buf,ch,argument,d->character,TO_VICT,POS_SLEEPING);
            gmcp_send_channel( d, "shout", channel_speaker( ch ), argument );
	}
    }

    return;
}


void do_tell( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    char stamp[MAX_STRING_LENGTH];
    CHAR_DATA *victim;

    /* If the sender is AFK, sending a tell means they're back -- auto-clear */
    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_AFK) )
    {
        send_to_char( "AFK mode removed.\n\r", ch );
        REMOVE_BIT(ch->act, PLR_AFK);
        if ( ch->pcdata->afk_msg != NULL )
        {
            free_string( ch->pcdata->afk_msg );
            ch->pcdata->afk_msg = NULL;
        }
    }

    if ( COMM_BARRED(ch, COMM_NOTELL) || IS_SET(ch->comm,COMM_DEAF))
    {
	send_to_char( "Your message didn't get through.\n\r", ch );
	return;
    }

    if ( IS_SET(ch->comm, COMM_QUIET) )
    {
	send_to_char( "You must turn off quiet mode first.\n\r", ch);
	return;
    }

    if (IS_SET(ch->comm,COMM_DEAF))
    {
	send_to_char("You must turn off deaf mode first.\n\r",ch);
	return;
    }

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' || argument[0] == '\0' )
    {
	send_to_char( "Tell whom what?\n\r", ch );
	return;
    }

    /*
     * Can tell to PC's anywhere, but NPC's only in same room.
     * -- Furey
     */
    if ( ( victim = get_char_world( ch, arg ) ) == NULL
    || ( IS_NPC(victim) && victim->in_room != ch->in_room ) )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( is_ignoring( victim, ch ) )
    {
        act( "$N is ignoring you.", ch, NULL, victim, TO_CHAR );
        return;
    }

    if ( !(IS_IMMORTAL(ch) && ch->level > LEVEL_IMMORTAL) && !IS_AWAKE(victim) )
    {
        act( "$E can't hear you.", ch, 0, victim, TO_CHAR );
        return;
    }

    if ((IS_SET(victim->comm,COMM_QUIET) || IS_SET(victim->comm,COMM_DEAF))
    && !IS_IMMORTAL(ch))
    {
	act( "$E is not receiving tells.", ch, 0, victim, TO_CHAR );
  	return;
    }

    /* !IS_NPC first: PLR_AFK is a mobile's ACT_NOALIGN bit, which every
       Mud School monster carries, and a mobile has no pcdata. */
    if (!IS_NPC(victim) && IS_SET(victim->act,PLR_AFK))
    {
        if (victim->pcdata->afk_msg != NULL)
        {
            snprintf( buf, sizeof(buf), "$E is AFK: %s",
                victim->pcdata->afk_msg );
            act(buf, ch, NULL, victim, TO_CHAR);
        }
        else
            act("$E is AFK and may not respond right away.",ch,NULL,victim,TO_CHAR);
    }

    /* Swedish and drunk slurring, so a tell reads like the speaker too. */
    argument = speak_filter( ch, argument );

    /* Code Safety: snprintf and buffer safety */
    snprintf( buf, sizeof(buf), "{%02XYou tell %s '%s'{00\n\r",
        COL_TELL, victim->name, argument );
    send_to_char( buf, ch );

    /* Both sides keep their own copy: a tell is private, so it never
       goes into the shared rings HISTORY reads for a channel. */
    snprintf( stamp, sizeof(stamp), "You tell %s '%s'",
        victim->name, argument );
    tell_history_add( ch, stamp );
    
    {
        /* "An immortal tells you", capitalised: an unseen teller is
           "an immortal" or "someone", and a mobile's short description
           is lower case. Only the first letter, unlike capitalize(). */
        char teller[MAX_INPUT_LENGTH];

        toc_strlcpy( teller, pers_acting_on(ch, victim), sizeof(teller) );
        teller[0] = UPPER( teller[0] );
        snprintf( buf, sizeof(buf), "{%02X%s tells you '%s'{00\n\r",
            COL_TELL, teller, argument );
        send_to_char( buf, victim );

        snprintf( stamp, sizeof(stamp), "%s tells you '%s'",
            teller, argument );
    }
    tell_history_add( victim, stamp );
    gmcp_play_sound( victim, "tell" );
    SET_CHAR_REF( victim, reply, ch );

    return;
}


void do_reply( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *victim;
    char buf[MAX_STRING_LENGTH];
    char stamp[MAX_STRING_LENGTH];

    /* If the sender is AFK, replying means they're back -- auto-clear */
    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_AFK) )
    {
        send_to_char( "AFK mode removed.\n\r", ch );
        REMOVE_BIT(ch->act, PLR_AFK);
        if ( ch->pcdata->afk_msg != NULL )
        {
            free_string( ch->pcdata->afk_msg );
            ch->pcdata->afk_msg = NULL;
        }
    }

    if ( COMM_BARRED(ch, COMM_NOTELL) || IS_SET(ch->comm, COMM_DEAF) )
    {
	send_to_char( "Your message didn't get through.\n\r", ch );
	return;
    }

    if ( IS_SET(ch->comm, COMM_QUIET) )
    {
	send_to_char( "You must turn off quiet mode first.\n\r", ch);
	return;
    }

    if ( argument[0] == '\0' )
    {
	send_to_char( "Reply what?\n\r", ch );
	return;
    }

    /* A reply aimed at somebody already freed is caught, logged and
       cleared, never followed (memguard.c). */
    memguard_reply_ok( ch );
    if ( ( victim = ch->reply ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( is_ignoring( victim, ch ) )
    {
        act( "$N is ignoring you.", ch, NULL, victim, TO_CHAR );
        return;
    }

    if ( !IS_IMMORTAL(ch) && !IS_AWAKE(victim) )
    {
        act( "$E can't hear you.", ch, 0, victim, TO_CHAR );
        return;
    }

    if ((IS_SET(victim->comm,COMM_QUIET) || IS_SET(victim->comm,COMM_DEAF))
    &&  !IS_IMMORTAL(ch))
    {
        act( "$E is not receiving tells.", ch, 0, victim, TO_CHAR );
        return;
    }

    /* !IS_NPC first: PLR_AFK is a mobile's ACT_NOALIGN bit, which every
       Mud School monster carries, and a mobile has no pcdata. */
    if (!IS_NPC(victim) && IS_SET(victim->act,PLR_AFK))
    {
        if (victim->pcdata->afk_msg != NULL)
        {
            snprintf( buf, sizeof(buf), "$E is AFK: %s",
                victim->pcdata->afk_msg );
            act(buf, ch, NULL, victim, TO_CHAR);
        }
        else
            act("$E is AFK and may not respond right away.",ch,NULL,victim,TO_CHAR);
    }

    /* Swedish and drunk slurring, matching say, tell and the channels. */
    argument = speak_filter( ch, argument );

    /* Code Safety: snprintf */
    snprintf( buf, sizeof(buf), "{%02XYou reply to %s '%s'{00\n\r",
        COL_TELL, victim->name, argument );
    send_to_char( buf, ch );

    snprintf( stamp, sizeof(stamp), "You reply to %s '%s'",
        victim->name, argument );
    tell_history_add( ch, stamp );

    {
        char teller[MAX_INPUT_LENGTH];

        toc_strlcpy( teller, pers_acting_on(ch, victim), sizeof(teller) );
        teller[0] = UPPER( teller[0] );
        snprintf( buf, sizeof(buf), "{%02X%s replies '%s'{00\n\r",
            COL_TELL, teller, argument );
        send_to_char( buf, victim );

        snprintf( stamp, sizeof(stamp), "%s replies '%s'",
            teller, argument );
    }
    tell_history_add( victim, stamp );
    gmcp_play_sound( victim, "tell" );
    SET_CHAR_REF( victim, reply, ch );

    return;
}


void do_yell( CHAR_DATA *ch, char *argument )
{
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];

    if ( COMM_BARRED(ch, COMM_SHOUTBAN) || IS_SET(ch->comm, COMM_NOSHOUT) )
    {
	send_to_char( "You can't yell.\n\r", ch );
	return;
    }

    if ( argument[0] == '\0' )
    {
	send_to_char( "Yell what?\n\r", ch );
	return;
    }


    /* Code Safety: snprintf */
    channel_history_add( "yell", ch, argument );

    snprintf( buf, sizeof(buf), "{%02XYou yell '%s'{00\n\r", COL_SHOUTS, argument );
    send_to_char( buf, ch );
    gmcp_send_channel( ch->desc, "yell", channel_speaker( ch ), argument );
    
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if ( d->connected == CON_PLAYING
	&&   d->character != ch
	&&   d->character->in_room != NULL
	&&   ch->in_room != NULL
	&&   d->character->in_room->area == ch->in_room->area 
        &&   !IS_SET(d->character->comm,COMM_QUIET)
        &&   !is_ignoring( d->character, ch ) )
	{
            snprintf( buf, sizeof(buf), "{%02X$n yells '$t'{00", COL_SHOUTS );
            act_new_cstr(buf,ch,argument,d->character,TO_VICT,POS_SLEEPING);
            gmcp_send_channel( d, "yell", channel_speaker( ch ), argument );
        }
    }

    return;
}


void do_emote( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char *plast;

    if ( !IS_NPC(ch) && COMM_BARRED(ch, COMM_NOEMOTE) )
    {
	send_to_char( "You can't show your emotions.\n\r", ch );
	return;
    }

    if ( argument[0] == '\0' )
    {
	send_to_char( "Emote what?\n\r", ch );
	return;
    }

    if ( isalpha(argument[0]) || isdigit(argument[0]) )
    {
        /* Code Safety: snprintf */
        snprintf( buf, sizeof(buf), "$n %s", argument );
    }
    else
    {
        /* Code Safety: snprintf */
        snprintf( buf, sizeof(buf), "$n%s", argument );
    }

    /*
     * Buffer overflow safety check for punctuation appendage
     */
    if ( strlen(buf) < MAX_STRING_LENGTH - 2 ) // Ensure space for punctuation + null
    {
        plast = buf + strlen(buf) - 1;
        if ( isalpha(*plast) )
            safe_strcat( buf, sizeof(buf), "." );
    }

    act_speech( buf, ch, NULL, NULL, TO_ROOM, POS_RESTING );
    act( buf, ch, NULL, NULL, TO_CHAR );
    return;
}


/*
 * All the posing stuff.
 */
struct	pose_table_type
{
    char *	message[2*MAX_CLASS];
};

const	struct	pose_table_type	pose_table	[]	=
{
    {
	{
	    "You sizzle with energy.",
	    "$n sizzles with energy.",
	    "You feel very holy.",
	    "$n looks very holy.",
	    "You perform a small theatrical pose.",
	    "$n performs a small theatrical pose.",
	    "You show your bulging muscles.",
	    "$n shows $s bulging muscles."
	}
    },

    {
	{
	    "You turn into a butterfly, then return to your normal shape.",
	    "$n turns into a butterfly, then returns to $s normal shape.",
	    "You nonchalantly turn wine into water.",
	    "$n nonchalantly turns wine into water.",
	    "You wiggle your ears alternately.",
	    "$n wiggles $s ears alternately.",
	    "You crack knuckles.",
	    "$n cracks $s knuckles."
	}
    },

    {
	{
	    "Blue sparks fly from your fingers.",
	    "Blue sparks fly from $n's fingers.",
	    "A halo appears over your head.",
	    "A halo appears over $n's head.",
	    "You perform a dazzling pirouette.",
	    "$n performs a dazzling pirouette.",
	    "You flex your biceps.",
	    "$n flexes $s biceps."
	}
    },

    {
	{
	    "Little red lights dance in your eyes.",
	    "Little red lights dance in $n's eyes.",
	    "You recite words of wisdom.",
	    "$n recites words of wisdom.",
	    "You pull a white rabbit out of your hat.",
	    "$n pulls a white rabbit out of $s hat.",
	    "You do a back flip.",
	    "$n does a back flip."
	}
    },

    {
	{
	    "A slimy green monster appears before you and bows.",
	    "A slimy green monster appears before $n and bows.",
	    "Deep in prayer, you levitate.",
	    "Deep in prayer, $n levitates.",
	    "You twirl your whiskers.",
	    "$n twirls $s whiskers.",
	    "You stand on your hands.",
	    "$n stands on $s hands."
	}
    },

    {
	{
	    "You turn your hands into the claws of a dragon.",
	    "$n turns $s hands into the claws of a dragon.",
	    "An angel consults you.",
	    "An angel consults $n.",
	    "You wiggle your nose.",
	    "$n wiggles $s nose.",
	    "You pump your chest.",
	    "$n pumps $s chest."
	}
    },

    {
	{
	    "You write runes in the air with a finger.",
	    "$n writes runes in the air with a finger.",
	    "Your body glows with an unearthly light.",
	    "$n's body glows with an unearthly light.",
	    "You spider-walk up the wall.",
	    "$n spider-walks up the wall.",
	    "You grab your head and scream in pain.",
	    "$n grabs $s head and screams in pain."
	}
    },

    {
	{
	    "You open a door to another dimension.",
	    "$n opens a door to another dimension.",
	    "A spot light hits you.",
	    "A spot light hits $n.",
	    "You grab your rose and put it in your teeth.",
	    "$n grabs $s rose and puts it in $s teeth.",
	    "You flex your pectorals.",
	    "$n flexes $s pectorals."
	}
    },

    {
	{
	    "A huge eye opens behind you.",
	    "A huge eye opens behind $n.",
	    "Everyone levitates as you pray.",
	    "You levitate as $n prays.",
	    "You juggle with daggers, apples, and eyeballs.",
	    "$n juggles with daggers, apples, and eyeballs.",
	    "You say 'Waaaaaah'.",
	    "$n says 'Waaaaaah'."
	}
    },

    {
	{
	    "Green swirls surround you.",
	    "Green swirls surround $n.",
	    "A fire breath of a dragon lands in front of you.",
	    "A fire breath of a dragon lands in front of $n.",
	    "You steal the underwear of every person in the room.",
	    "Your underwear is gone!  $n stole it!",
	    "You do a front flip.",
	    "$n does a front flip."
	}
    },

    {
	{
	    "The electricity snaps and crackles around you.",
	    "The electricity snaps and crackles around $n.",
	    "A divine breeze blows past you.",
	    "A divine breeze blows past $n.",
	    "The dice roll ... and you win again.",
	    "The dice roll ... and $n wins again.",
	    "You jump over your own head.",
	    "$n jumps over $s own head."
	}
    },

    {
	{
	    "You turn everybody into a little pink elephant.",
	    "You turn into a little pink elephant by $n.",
	    "A small cloud of pollen falls over you.",
	    "A small cloud of pollen falls over $n.",
	    "You count the money in everyone's pockets.",
	    "Check your money, $n is counting it.",
	    "You watch your muscles grow.",
	    "$n watches $s muscles grow."
	}
    },

    {
	{
	    "A small ball of light appears in your hands.",
	    "A small ball of light appears in $n's hands.",
	    "The sunlight shines in your eyes.",
	    "The sunlight shines in $n's eyes.",
	    "You balance a pocket knife on your tongue.",
	    "$n balances a pocket knife on $s tongue.",
	    "You strain your shirt.",
	    "$n strains $s shirt."
	}
    },

    {
	{
	    "The smoke of your pipe forms the shape of a dragon.",
	    "The smoke of $n's pipe forms the shape of a dragon.",
	    "Your head glows with a blue light.",
	    "$n's head glows with a blue light.",
	    "You produce a coin from everyone's ear.",
	    "$n produces a coin from your ear.",
	    "You groan, and show your heavy muscles.",
	    "$n groans, and shows $s heavy muscles."
	}
    },

    {
	{
	    "You conjure a cloud of smoke.",
	    "$n conjures a cloud of smoke.",
	    "The light of the gods surround you.",
	    "The light of the gods surround $n.",
	    "You step behind your shadow.",
	    "$n steps behind $s shadow.",
	    "You tear your shirt into little bits.",
	    "$n tears $s shirt into little bits."
	}
    },

    {
	{
	    "You float mid-air.",
	    "$n floats mid-air.",
	    "A bucket of water lands on your head.",
	    "A bucket of water lands on $n's head.",
	    "Your eyes dance with greed.",
	    "$n's eyes dance with greed.",
	    "You try to break a rock with your head.",
	    "$n tries to break a rock with $s head."
	}
    }
};

void do_pose( CHAR_DATA *ch, char *argument )
{
    int level;
    int pose;
    size_t pose_entries;

    UNUSED_PARAM(argument);

    if ( IS_NPC(ch) )
	return;

    pose_entries = sizeof(pose_table) / sizeof(pose_table[0]);
    if (pose_entries == 0)
        return;

    level = ch->level;
    if (level > (int)(pose_entries - 1))
        level = (int)(pose_entries - 1);

    pose  = number_range(0, level);

    act( pose_table[pose].message[2*ch->class+0], ch, NULL, NULL, TO_CHAR );
    act_speech( pose_table[pose].message[2*ch->class+1], ch, NULL, NULL,
                TO_ROOM, POS_RESTING );

    return;
}


/*
 * BUG, TYPO and IDEA reports, and telling somebody they exist.
 *
 * The three commands have always appended a line each to a flat file and
 * said nothing more about it. Nothing in the game announced a report and
 * nothing read one back, so the only way to see what players had filed
 * was to open the files on the host -- and mostly nobody did. The three
 * files on the live server had grown to 135, 106 and 500 lines.
 *
 * Most of that is not a report at all. A player who types BUG and then
 * their next command on the same line files the command, so the files
 * are full of "wear all", "here" and "short sword". That is why CLEAR
 * exists: a backlog nobody can clear is a backlog nobody reads.
 */
static const char *const report_files[REPORT_KINDS] =
{
    BUG_FILE, TYPO_FILE, IDEA_FILE
};

static const char *const report_names[REPORT_KINDS] =
{
    "bug", "typo", "idea"
};

/* What the syntax line offers, and what anyone would actually type.
   Matching is done against these because a prefix test against the
   singular rejects the plural: "bugs" is not a prefix of "bug", so the
   documented spelling was the one spelling that did not work. The
   singular above is for prose, where "1 new bug" reads properly. */
static const char *const report_plurals[REPORT_KINDS] =
{
    "bugs", "typos", "ideas"
};

const char *report_kind_name( int kind )
{
    if ( kind < 0 || kind >= REPORT_KINDS )
	return "report";

    return report_names[kind];
}

/*
 * How many reports of this kind exist. One line is one report: that is
 * the shape append_file writes and nothing else appends to these.
 */
int report_line_count( int kind )
{
    FILE *fp;
    int count = 0;
    int c;
    int last = '\n';

    if ( kind < 0 || kind >= REPORT_KINDS )
	return 0;

    reserve_release();
    if ( ( fp = fopen( report_files[kind], "r" ) ) != NULL )
    {
	while ( ( c = getc( fp ) ) != EOF )
	{
	    if ( c == '\n' )
		count++;
	    last = c;
	}
	/* A last line somebody left unterminated is still a report. */
	if ( last != '\n' )
	    count++;
	fclose( fp );
    }
    fpReserve = fopen( NULL_FILE, "r" );

    return count;
}

/*
 * Notes waiting for this character that they have not read.
 */
int unread_note_count( CHAR_DATA *ch )
{
    NOTE_DATA *pnote;
    int count = 0;

    if ( ch == NULL || IS_NPC(ch) )
	return 0;

    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
    {
	if ( is_note_to( ch, pnote ) && note_unread( ch, pnote ) )
	    count++;
    }

    return count;
}

/*
 * Said once, at login, and meant to be hard to scroll past.
 */
void report_login_notice( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char label[32];
    int notes;
    int fresh[REPORT_KINDS];
    int kind;
    int total = 0;

    if ( ch == NULL || IS_NPC(ch) || ch->desc == NULL )
	return;

    notes = unread_note_count( ch );

    if ( notes > 0 )
    {
	/* The box is 52 wide inside. Pad by what is shown -- the colour
	   codes take no room; the pad is a precision on 52 spaces, so it can
	   never run past the box -- counting the digits of the number. */
	static const char box_pad[] =
	    "                                                    ";
	char digits[16];
	int shown1, shown2;

	snprintf( digits, sizeof(digits), "%d", notes );
	shown1 = 32 + (int)strlen( digits ) + ( notes == 1 ? 0 : 1 );
	shown2 = 26 + ( notes == 1 ? 2 : 4 );
	snprintf( buf, sizeof(buf),
	    "\n\r{0E+----------------------------------------------------+{00\n\r"
	    "{0E|{00  You have {0F%d{00 unread note%s waiting.%.*s{0E|{00\n\r"
	    "{0E|{00  Type {0FNOTE READ{00 to read %s.%.*s{0E|{00\n\r"
	    "{0E+----------------------------------------------------+{00\n\r",
	    notes, notes == 1 ? "" : "s",
	    URANGE( 0, 52 - shown1, 52 ), box_pad,
	    notes == 1 ? "it" : "them",
	    URANGE( 0, 52 - shown2, 52 ), box_pad );
	send_to_char( buf, ch );
    }

    /* Somebody waiting on an answer about a shared stash. */
    stash_offer_notice( ch );

    /* The report files are staff business. */
    if ( !is_staff( ch ) )
	return;

    for ( kind = 0; kind < REPORT_KINDS; kind++ )
    {
	fresh[kind] = report_line_count( kind ) - ch->pcdata->reports_seen[kind];
	if ( fresh[kind] < 0 )
	{
	    /* Somebody cleared the file since this character last looked.
	       Their marker is ahead of what exists; start it over rather
	       than reporting a negative backlog. */
	    ch->pcdata->reports_seen[kind] = report_line_count( kind );
	    fresh[kind] = 0;
	}
	total += fresh[kind];
    }

    if ( total < 1 )
	return;

    send_to_char(
	"\n\r{0C+----------------------------------------------------+{00\n\r"
	"{0C|{00  {0FNEW PLAYER REPORTS{00                                "
	"{0C|{00\n\r", ch );

    for ( kind = 0; kind < REPORT_KINDS; kind++ )
    {
	if ( fresh[kind] < 1 )
	    continue;

	/*
	 * Pad the whole label, not the plural.
	 *
	 * This was "%s%-6s" with the name and then the "s", so the
	 * six-wide field padded the plural marker rather than the
	 * word, and the row's length moved with the length of the
	 * name. bug, typo and idea are 3, 4 and 4 characters, so all
	 * three rows came out different widths and ran past the
	 * border. The box is 52 wide inside: four spaces, a
	 * four-digit count, " new ", and the label fills the rest.
	 */
	snprintf( label, sizeof(label), "%s%s",
	    report_kind_name( kind ), fresh[kind] == 1 ? "" : "s" );

	snprintf( buf, sizeof(buf),
	    "{0C|{00    {0F%4d{00 new %-39s{0C|{00\n\r",
	    fresh[kind], label );
	send_to_char( buf, ch );
    }

    send_to_char(
	"{0C|{00  Type {0FREPORTS{00 to read them.                        "
	"{0C|{00\n\r"
	"{0C+----------------------------------------------------+{00\n\r", ch );
}

/*
 * REPORTS: read what players have filed, and clear it when it is dealt
 * with.
 */
void do_reports( CHAR_DATA *ch, char *argument )
{
    char arg1[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    FILE *fp;
    int kind = -1;
    int i;

    if ( IS_NPC(ch) )
	return;

    argument = one_argument( argument, arg1 );

    /* REPORTS REPLY <player> <text>: a note to them, now (bugreply.c). */
    if ( arg1[0] != '\0' && !str_prefix( arg1, "reply" ) )
    {
	char why[MAX_STRING_LENGTH];

	argument = one_argument( argument, arg2 );
	if ( arg2[0] == '\0' || argument[0] == '\0' )
	{
	    send_to_char( "Syntax: reports reply <player> <short answer>\n\r", ch );
	    return;
	}
	bug_reply_now( ch, NULL, arg2, argument, why, sizeof(why) );
	send_to_char( why, ch );
	send_to_char( "\n\r", ch );
	return;
    }
    one_argument( argument, arg2 );

    if ( arg1[0] != '\0' && !str_prefix( arg1, "clear" ) )
    {
	char stamp[64];
	char archive[MAX_INPUT_LENGTH];
	time_t now = current_time;
	struct tm *when;

	for ( i = 0; i < REPORT_KINDS; i++ )
	{
	    if ( arg2[0] != '\0' && !str_prefix( arg2, report_plurals[i] ) )
		kind = i;
	}

	if ( kind < 0 )
	{
	    send_to_char( "Clear which: bugs, typos or ideas?\n\r", ch );
	    return;
	}

	if ( report_line_count( kind ) < 1 )
	{
	    snprintf( buf, sizeof(buf), "There are no %s reports to clear.\n\r",
		report_kind_name( kind ) );
	    send_to_char( buf, ch );
	    return;
	}

	/* Renamed rather than deleted. These are the only record of what
	   players told us, and a mistyped command should not destroy
	   them. */
	when = localtime( &now );
	if ( when == NULL || strftime( stamp, sizeof(stamp), "%Y%m%d-%H%M%S",
		when ) == 0 )
	    toc_strlcpy( stamp, "archive", sizeof(stamp) );

	snprintf( archive, sizeof(archive), "%s.%s",
	    report_files[kind], stamp );

	if ( rename( report_files[kind], archive ) != 0 )
	{
	    send_to_char( "Could not set that file aside.\n\r", ch );
	    return;
	}

	ch->pcdata->reports_seen[kind] = 0;
	snprintf( buf, sizeof(buf),
	    "The %s reports are set aside in %s.\n\r",
	    report_kind_name( kind ), archive );
	send_to_char( buf, ch );

	snprintf( buf, sizeof(buf), "%s cleared the %s reports into %s.",
	    ch->name, report_kind_name( kind ), archive );
	wizinfo( buf, get_trust( ch ) );
	/* wizinfo reaches whoever is online at the time and nobody
	   afterwards, which is no use when the question comes up a week
	   later. */
	log_string( buf );
	return;
    }

    for ( i = 0; i < REPORT_KINDS; i++ )
    {
	if ( arg1[0] != '\0' && !str_prefix( arg1, report_plurals[i] ) )
	    kind = i;
    }

    if ( kind < 0 )
    {
	/* A summary, and what is new since this character last looked. */
	send_to_char( "Syntax: reports <bugs|typos|ideas> [count]\n\r"
		      "        reports clear <bugs|typos|ideas>\n\r"
		      "        reports reply <player> <short answer>\n\r\n\r", ch );

	for ( i = 0; i < REPORT_KINDS; i++ )
	{
	    int have = report_line_count( i );
	    int fresh = have - ch->pcdata->reports_seen[i];

	    if ( fresh < 0 )
		fresh = 0;

	    snprintf( buf, sizeof(buf), "  %-6s %4d filed, {0F%d{00 new\n\r",
		report_plurals[i], have, fresh );
	    send_to_char( buf, ch );
	}
	return;
    }

    {
	int want = 20;
	int have = report_line_count( kind );
	int shown = 0;
	int line = 0;
	bool full = false;
	char record[MAX_INPUT_LENGTH];
	DString output;

	if ( is_number( arg2 ) && !parse_int( arg2, INT_MIN, INT_MAX, &want ) )
	{
	    send_to_char( "That is not a valid number.\n\r", ch );
	    return;
	}
	if ( want < 1 )
	    want = 1;
	/* Forty is the page staff asked for; the buffer grows to hold it
	   (growable output buffers, 2026-11-12: forty long reports ran
	   past the 4,096-byte array this used to be). */
	if ( want > 40 )
	    want = 40;

	if ( have < 1 )
	{
	    snprintf( buf, sizeof(buf), "No %s reports have been filed.\n\r",
		report_kind_name( kind ) );
	    send_to_char( buf, ch );
	    return;
	}

	dstring_init_limit( &output, DSTRING_OUTPUT_MAX );
	dstring_printf( &output,
	    "The %d most recent of %d %s report%s:\n\r",
	    UMIN( want, have ), have, report_kind_name( kind ),
	    have == 1 ? "" : "s" );

	reserve_release();
	if ( ( fp = fopen( report_files[kind], "r" ) ) != NULL )
	{
	    while ( !full && fgets( record, (int)sizeof(record), fp ) != NULL )
	    {
		char *nl;

		line++;
		if ( line <= have - want )
		    continue;

		if ( ( nl = strchr( record, '\n' ) ) != NULL )
		    *nl = '\0';
		if ( ( nl = strchr( record, '\r' ) ) != NULL )
		    *nl = '\0';

		/* Players wrote these, so they are shown as text. Any
		   colour token in one is left as the literal characters
		   the player typed rather than interpreted. */
		snprintf( buf, sizeof(buf), "  %s\n\r", record );
		if ( !dstring_fits( &output, strlen( buf ) + 64 ) )
		{
		    full = true;
		    break;
		}
		dstring_append_cstr( &output, buf );
		shown++;
	    }
	    fclose( fp );
	}
	fpReserve = fopen( NULL_FILE, "r" );

	if ( shown < 1 )
	    dstring_append_cstr( &output, "  (nothing readable in the file)\n\r" );
	else if ( full )
	    dstring_append_cstr( &output,
		"  ... the rest would not fit; ask for fewer.\n\r" );

	page_to_char( dstring_cstr( &output ), ch );
	dstring_free( &output );

	/* Everything up to here has now been seen, so the login notice
	   should not raise it again. Only what was actually shown: a
	   truncated page leaves the remainder new. */
	if ( !full )
	    ch->pcdata->reports_seen[kind] = have;
	else
	    ch->pcdata->reports_seen[kind] = have - want + shown;
    }
}

/*
 * BUG, TYPO and IDEA (review, 2026-11-27): each said "logged" whether or
 * not anything was -- an empty one was skipped without a word (one reached
 * the journal anyway), and a file that would not take the line was not
 * noticed. A blank report is refused with the syntax; "logged" is said
 * only when the line is on the file (append_file), and a report that
 * could not be stored says so and asks for another try.
 */
static void report_command( CHAR_DATA *ch, char *argument, char *file, const char *kind,
                            const char *what, const char *example )
{
    char buf[MAX_STRING_LENGTH];

    while ( isspace( (unsigned char) *argument ) )
        argument++;
    if ( argument[0] == '\0' )
    {
        snprintf( buf, sizeof(buf), "Syntax: %s <%s>\n\r  e.g. %s %s\n\r", kind, what, kind,
                  example );
        send_to_char( buf, ch );
        return;
    }
    if ( !append_file( ch, file, argument ) )
    {
        send_to_char( "Your report could not be saved just now.  Please try again in a\n\r"
                      "moment, or ask on the QUESTION channel.\n\r", ch );
        snprintf( buf, sizeof(buf), "%s's %s report could not be written to %s.",
                  ch->name, kind, file );
        log_string( buf );
        return;
    }
    playlog_report( ch, kind, argument );   /* with the last few commands */
    snprintf( buf, sizeof(buf), "%c%s logged -- thank you.\n\r", UPPER( kind[0] ), kind + 1 );
    send_to_char( buf, ch );
}

void do_bug( CHAR_DATA *ch, char *argument )
{
    report_command( ch, argument, BUG_FILE, "bug", "what went wrong",
                    "the shopkeeper in Dresden takes my coins but gives no sword" );
}

void do_typo( CHAR_DATA *ch, char *argument )
{
    report_command( ch, argument, TYPO_FILE, "typo", "the misspelling and where",
                    "'recieve' in the bank's description" );
}

void do_idea( CHAR_DATA *ch, char *argument )
{
    report_command( ch, argument, IDEA_FILE, "idea", "your idea",
                    "a WHO option that shows only my group" );
}

/*
 * Aliases.
 *
 * The storage, the save format and the substitution in interp.c all survived;
 * only the command to read and write them was a stub, so players kept the
 * aliases already in their files and could neither list nor change them.
 *
 *   alias                 list them
 *   alias <name>          show one
 *   alias <name> <text>   set one
 *   unalias <name>        remove one
 */
void do_alias( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    int slot;
    int free_slot;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    argument = one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        /* Twenty aliases of up to an input line each pass 4K, which a
           fixed buffer cut short: a bounded DString, as every listing is. */
        DString out;
        int shown = 0;

        dstring_init_limit( &out, DSTRING_OUTPUT_MAX );
        dstring_append_cstr( &out, "Your aliases:\n\r" );
        for ( slot = 0; slot < MAX_ALIASES; slot++ )
        {
            if ( ch->pcdata->alias[slot].first == NULL
              || ch->pcdata->alias[slot].second == NULL )
                continue;

            dstring_printf( &out, "    %-12s %s\n\r",
                ch->pcdata->alias[slot].first,
                ch->pcdata->alias[slot].second );
            shown++;
        }

        if ( shown == 0 )
            send_to_char( "You have no aliases defined.\n\r", ch );
        else
            send_to_char( dstring_cstr( &out ), ch );
        dstring_free( &out );
        return;
    }

    /* The documented removal form; unalias does the same thing. */
    if ( !str_cmp( arg, "delete" ) && argument[0] != '\0' )
    {
        do_unalias( ch, argument );
        return;
    }

    if ( !str_cmp( arg, "alias" ) || !str_cmp( arg, "unalias" ) )
    {
        send_to_char( "Aliasing that would leave you no way to undo it.\n\r",
                      ch );
        return;
    }

    /* No argument beyond the name: report what it expands to. */
    if ( argument[0] == '\0' )
    {
        for ( slot = 0; slot < MAX_ALIASES; slot++ )
        {
            if ( ch->pcdata->alias[slot].first != NULL
              && !str_cmp( arg, ch->pcdata->alias[slot].first ) )
            {
                snprintf( buf, sizeof(buf), "%s aliases to '%s'.\n\r",
                    ch->pcdata->alias[slot].first,
                    ch->pcdata->alias[slot].second );
                send_to_char( buf, ch );
                return;
            }
        }

        send_to_char( "That alias is not defined.\n\r", ch );
        return;
    }

    /* A tilde ends a string in the player file, and one inside the alias
       would cut it short and misalign everything read after it. */
    smash_tilde( argument );

    /* The name is saved as one word ahead of the text; a quoted name with
       a space in it would load back as a different alias. */
    {
        const char *p;

        for ( p = arg; *p != '\0'; p++ )
            if ( isspace( (unsigned char)*p ) || *p == '~' )
            {
                send_to_char( "An alias name is one word.\n\r", ch );
                return;
            }
        /* And it may not start with a quote: the file reader takes one as
           an opening quote, so ALIAS "'X" LOOK read the rest of the
           character's file out of step and the next login refused them
           (fuzzing, 2026-11-12). */
        if ( arg[0] == '\'' || arg[0] == '"' )
        {
            send_to_char( "An alias name may not start with a quote.\n\r", ch );
            return;
        }
    }

    {
        int commands = alias_split( argument, NULL, 0 );

        if ( commands <= 0 )
        {
            send_to_char( "An alias needs a command to run.\n\r", ch );
            return;
        }
        if ( commands > ALIAS_MAX_COMMANDS )
        {
            snprintf( buf, sizeof(buf),
                "An alias can hold at most %d commands; that one has %d.\n\r",
                ALIAS_MAX_COMMANDS, commands );
            send_to_char( buf, ch );
            return;
        }
    }

    /* Replace an existing one, otherwise take the first free slot. */
    free_slot = -1;
    for ( slot = 0; slot < MAX_ALIASES; slot++ )
    {
        if ( ch->pcdata->alias[slot].first == NULL )
        {
            if ( free_slot == -1 )
                free_slot = slot;
            continue;
        }

        if ( !str_cmp( arg, ch->pcdata->alias[slot].first ) )
        {
            free_slot = slot;
            free_string( ch->pcdata->alias[slot].first );
            free_string( ch->pcdata->alias[slot].second );
            ch->pcdata->alias[slot].first  = NULL;
            ch->pcdata->alias[slot].second = NULL;
            break;
        }
    }

    if ( free_slot == -1 )
    {
        send_to_char( "You have too many aliases; remove one first.\n\r", ch );
        return;
    }

    ch->pcdata->alias[free_slot].first  = str_dup( arg );
    ch->pcdata->alias[free_slot].second = str_dup( argument );

    snprintf( buf, sizeof(buf), "%s is now aliased to '%s'.\n\r",
        arg, argument );
    send_to_char( buf, ch );
    return;
}


void do_unalias( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    int slot;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
        send_to_char( "Remove which alias?\n\r", ch );
        return;
    }

    for ( slot = 0; slot < MAX_ALIASES; slot++ )
    {
        if ( ch->pcdata->alias[slot].first != NULL
          && !str_cmp( arg, ch->pcdata->alias[slot].first ) )
        {
            free_string( ch->pcdata->alias[slot].first );
            free_string( ch->pcdata->alias[slot].second );
            ch->pcdata->alias[slot].first  = NULL;
            ch->pcdata->alias[slot].second = NULL;
            send_to_char( "Alias removed.\n\r", ch );
            return;
        }
    }

    send_to_char( "That alias is not defined.\n\r", ch );
    return;
}


/*
 * QUIT's first save, before anything about leaving has happened (review,
 * 2026-11-27): it announced the departure, abandoned the quest -- whose
 * items are extracted, so that cannot be taken back -- and only then saved,
 * ignoring the result, and closed the connection; a save that failed lost
 * whatever had changed since the last one. Now:
 *
 *   - saved: go on;
 *   - in place but not confirmed on the disk (the rename happened, the
 *     directory sync did not answer): go on, said to staff -- the file is
 *     the new one, and staying would not make it any surer;
 *   - held back on purpose (save_char_obj_was_held: a file that could not be read is
 *     never written over, and a death's file waits for its corpse): go on,
 *     as QUIT always did -- the file on the disk is the record, and staying
 *     would not change that;
 *   - not saved: stay. Nothing has been announced or abandoned; the player
 *     is told to try again, and staff are told. FORCE, the idle and limbo
 *     sweeps and link loss all quit through here, and simply try again on
 *     a later tick.
 */
static bool quit_save_first( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];

    if ( save_char_obj( ch ) )
        return true;
    if ( save_char_obj_was_held( ) )
        return true;
    if ( save_char_obj_status( ) == DURABLE_UNCERTAIN )
    {
        snprintf( buf, sizeof(buf), "%s's save on quitting is in place but the disk did not "
                  "confirm it; quitting anyway.", ch->name );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
        return true;
    }
    send_to_char( "{0BYour character could not be saved, so you have not left the game -- "
                  "nothing is lost while you stay. Try QUIT again in a moment.{00\n\r", ch );
    snprintf( buf, sizeof(buf), "%s tried to quit, but could not be saved: still in the game.",
              ch->name );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
    return false;
}

void do_quit( CHAR_DATA *ch, char *argument )
{
    DESCRIPTOR_DATA *d,*d_next;
    char quitter_name[MAX_INPUT_LENGTH];

    UNUSED_PARAM(argument);

    /*
     * A lycanthrope in were form is an NPC as far as every command is
     * concerned, so quit silently did nothing and the only way out of the
     * game was to drop the connection. Hand them back their own body and
     * let them try again.
     */
    if ( IS_NPC(ch) && IS_SWITCHED(ch) && IS_SET(ch->act2, ACT2_LYCANTH) )
    {
	send_to_char( "You cannot leave while the beast has you.\n\r", ch );
	do_return( ch, "" );
	return;
    }

    /* Switched (SWITCH, a projection): QUIT did nothing and said nothing,
       and a switched character whose trust had been lowered could not
       RETURN either. Back to their own body first (review, 2026-11-13). */
    if ( IS_NPC(ch) && IS_SWITCHED(ch) )
    {
	send_to_char( "You return to your own body first; QUIT again to leave.\n\r", ch );
	do_return( ch, "" );
	return;
    }

    /* A connection left in a mobile with no body to go back to (the body
       was extracted under a switch: extract_char clears the original).
       RETURN is beyond the mobile's own trust, so QUIT lets the
       connection go; the character was saved when its body left. */
    if ( IS_NPC(ch) && ch->desc != NULL && ch->desc->original == NULL )
    {
	send_to_char( "You have no body to return to. Goodbye.\n\r", ch );
	close_socket( ch->desc );
	return;
    }

    if ( IS_NPC(ch) )
	return;

    /* A body whose player is switched out of it, made to quit (FORCE,
       DENY): the player goes back into it first and quits with it, rather
       than being left in the mobile with no body to return to. */
    if ( ch->desc == NULL )
    {
	DESCRIPTOR_DATA *dsw;

	for ( dsw = descriptor_list; dsw != NULL; dsw = dsw->next )
	    if ( dsw->original == ch && dsw->character != NULL )
	    {
		do_return( dsw->character, "" );
		break;
	    }
    }

    if ( ch->position == POS_FIGHTING )
    {
	send_to_char( "No way! You are fighting.\n\r", ch );
	return;
    }

    if ( ch->position  < POS_STUNNED  )
    {
	send_to_char( "You're not DEAD yet.\n\r", ch );
	return;
    }

    /* Saved before anything about leaving happens (quit_save_first). A
       self-delete has removed the file on purpose and writes none. */
    if ( !quit_discards_file && !quit_save_first( ch ) )
	return;

    send_to_char( 
	"Alas, all good things must come to an end.\n\r",ch);
    act( "$n has left the game.", ch, NULL, NULL, TO_ROOM );
    snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "%s has quit.", ch->name );
    log_string( log_buf );
    log_string("[QUIT] Player rejoined the real world.");

    quest_handle_logout(ch);
    /* Where they lay down decides whether they come back rested. */
    /* Out of the Trial of Enchantments first, so the save is home. */
    hp_trial_on_quit( ch );
    rest_xp_on_quit( ch );
    
    /* What the sitting came to, for the play journal (playlog.c). */
    playlog_session( ch, "quit" );

    /* Snapshot session stats so they can be viewed offline */
    {
        long dur = (long)(current_time - ch->pcdata->session_logon);
        /* HISTORY reads this to work out what they missed. */
        ch->pcdata->last_logout           = (long)current_time;
        ch->pcdata->last_session_login    = (long)ch->pcdata->session_logon;
        ch->pcdata->last_session_dur      = dur;
        ch->pcdata->last_session_exp_gain = ch->exp - ch->pcdata->session_start_exp;
        ch->pcdata->last_session_lvl_gain = (int)ch->level - ch->pcdata->session_start_level;
        ch->pcdata->last_session_kills    = ch->pcdata->session_kills;
        ch->pcdata->last_session_pk_kills = ch->pcdata->session_pk_kills;
        ch->pcdata->last_session_deaths   = ch->pcdata->session_deaths;
        ch->pcdata->last_session_quests   = ch->pcdata->session_quests;

        /* The same value the character sheet shows, so the journal and
           the sheet cannot disagree about one session. */
        record_logout( ch->name,
            ch->desc != NULL ? ch->desc->host : "(unknown)", "quit", dur );

        /* Staff saw them arrive; they should see them go. Connecting,
           entering, reconnecting and losing link all reach wizinfo, and
           a clean quit was the one gap, so people appeared to pile up
           and never leave. The session length comes free here and is
           the part worth reading. */
        {
            char note[MAX_INPUT_LENGTH];
            char spent[32];

            if ( dur >= 3600 )
                snprintf( spent, sizeof(spent), "%ldh %02ldm",
                          dur / 3600, ( dur % 3600 ) / 60 );
            else if ( dur >= 60 )
                snprintf( spent, sizeof(spent), "%ldm", dur / 60 );
            else
                snprintf( spent, sizeof(spent), "%lds", dur );

            snprintf( note, sizeof(note), "%s has left the game (%s).",
                      ch->name, spent );
            wizinfo( note, staff_notice_level( ch, ch->level ) );
        }
    }

    /*
     * After extract_char the ch is no longer valid!
     */
    /* save_char_obj now takes a post-mv snapshot internally, so the final
       quit state (with session stats) is always captured without a separate
       call here. */
    /* Again, with what leaving changed: the quest given up, the session's
       numbers, where they lay down. If this one fails the file is the save
       just above -- every bit of progress, the quest still theirs. */
    if ( !quit_discards_file && !save_char_obj( ch ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "%s quit; the last save, with the session's "
                  "numbers, %s.", ch->name, save_char_obj_status( ) == DURABLE_UNCERTAIN
                  ? "is in place but not confirmed on the disk"
                  : "failed (the file holds the save from a moment before)" );
        log_string( log_buf );
    }
    /* extract_char frees ch, so take the name while it is still there. */
    toc_strlcpy( quitter_name, ch->name != NULL ? ch->name : "",
                 sizeof(quitter_name) );
    d = ch->desc;
    extract_char( ch, TRUE );
    if ( d != NULL )
	close_socket( d );

    /*
     * Close any *other* descriptor still holding this same character --
     * a duplicate login that the reconnect handling in nanny missed.
     *
     * This compared CHAR_DATA.id until 2026-09-18. Nothing in the
     * codebase ever assigns that field; it was only ever read, right
     * here. So every character's id was 0, the test was 0 == 0, and one
     * player typing `quit' silently disconnected everyone else online.
     *
     * Only a duplicate in the game. A connection still at the name or
     * password prompt holds a fresh copy loaded from the file, not this
     * character: closing it hung up, without a word, on somebody logging
     * in as the quitter -- a player reconnecting while their own lagged
     * QUIT was still queued -- and extracted a copy that was never in the
     * world. The login throttle tests lost "Wrong password." to it in CI
     * (2026-10-05).
     */
    for (d = descriptor_list; d != NULL; d = d_next)
    {
	CHAR_DATA *tch;

	d_next = d->next;
	if (d->connected != CON_PLAYING)
	    continue;
	tch = d->original ? d->original : d->character;
	if (tch != NULL && !IS_NPC(tch) && tch->name != NULL
	 && quitter_name[0] != '\0'
	 && !str_cmp(tch->name, quitter_name))
	{
	    extract_char(tch,TRUE);
	    close_socket(d);
	} 
    }

    return;
}


void do_save( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);

    /* Switched, SAVE saves the player behind the mobile: it did nothing
       and said nothing (review, 2026-11-13). */
    if ( IS_NPC(ch) && IS_SWITCHED(ch) && !IS_NPC(ch->desc->original) )
    {
        save_char_obj( ch->desc->original );
        send_to_char( "Your own character is saved.\n\r", ch );
        WAIT_STATE(ch, 2 * PULSE_VIOLENCE);
        return;
    }

    if ( IS_NPC(ch) )
        return;

    save_char_obj( ch );
    send_to_char("Saving. Remember that ROM has automatic saving now.\n\r", ch);
    WAIT_STATE(ch, 2 * PULSE_VIOLENCE); // Safety: prevent save spamming
    return;
}


void do_follow( CHAR_DATA *ch, char *argument )
{
/* char arg[MAX_INPUT_LENGTH]; */
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	send_to_char( "Follow whom?\n\r", ch );
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( IS_AFFECTED(ch, AFF_CHARM) && ch->master != NULL )
    {
	act( "But you'd rather follow $N!", ch, NULL, ch->master, TO_CHAR );
	return;
    }

    if ( victim == ch )
    {
	if ( ch->master == NULL )
	{
	    send_to_char( "You already follow yourself.\n\r", ch );
	    return;
	}
	stop_follower( ch );
	return;
    }

    /* The goblin's chase and the dealer's wandering are the point of
       them; following either would make both automatic. */
    if ( is_unfindable_mob( victim ) )
    {
	act( "$N is far too slippery to follow.", ch, NULL, victim, TO_CHAR );
	return;
    }

    if ( !IS_NPC(victim) && IS_SET(victim->act, PLR_NOFOLLOW) && !IS_IMMORTAL(ch) )
    {
	act( "$N doesn't seem to want any followers.\n\r",
             ch, NULL, victim, TO_CHAR );
        return;
    }

    REMOVE_BIT(ch->act, PLR_NOFOLLOW);
    
    if ( ch->master != NULL )
	stop_follower( ch );

    add_follower( ch, victim );
    return;
}


void add_follower( CHAR_DATA *ch, CHAR_DATA *master )
{
    if ( ch->master != NULL )
    {
	bug( "Add_follower: non-null master.", 0 );
	return;
    }

    SET_CHAR_REF( ch, master, master );
    SET_CHAR_REF( ch, leader, NULL );

    if ( can_see( master, ch ) )
	act( "$n now follows you.", ch, NULL, master, TO_VICT );

    act( "You now follow $N.",  ch, NULL, master, TO_CHAR );

    return;
}


void stop_follower( CHAR_DATA *ch )
{
    if ( ch->master == NULL )
    {
	bug( "Stop_follower: null master.", 0 );
	return;
    }

    if ( IS_AFFECTED(ch, AFF_CHARM) )
    {
	REMOVE_BIT( ch->affected_by, AFF_CHARM );
	affect_strip( ch, gsn_charm_person );
    }

    /* Rooms first: can_see reads the looker's room, and a copy loaded from
       a file and never placed has none -- a file with a pet and no Room
       line, refused, crashed the game in free_char's nuke_pets (fuzzing,
       2026-11-12). Nobody hears anything there anyway. */
    if ( ch->in_room != NULL && ch->master->in_room != NULL
    &&   can_see( ch->master, ch ) )
    {
	act( "$n stops following you.",     ch, NULL, ch->master, TO_VICT );
    	act( "You stop following $N.",      ch, NULL, ch->master, TO_CHAR );
    }
    if (ch->master->pet == ch)
	SET_CHAR_REF( ch->master, pet, NULL );

    SET_CHAR_REF( ch, master, NULL );
    SET_CHAR_REF( ch, leader, NULL );
    return;
}

/* nukes charmed monsters and pets */
void nuke_pets( CHAR_DATA *ch )
{
    CHAR_DATA *pet;

    if ((pet = ch->pet) != NULL)
    {
    	stop_follower(pet);
    	if (pet->in_room != NULL)
    	    act("$N slowly fades away.",ch,NULL,pet,TO_NOTVICT);
	else
	    /* Loaded from a file and never placed -- an offline load, or a
	       login that never finished. extract_char refuses a character
	       with no room, so it leaked into the character list. */
	    char_to_room( pet, get_room_index( ROOM_VNUM_LIMBO ) );
    	extract_char(pet,TRUE);
    }
    SET_CHAR_REF( ch, pet, NULL );

    return;
}


/*
 * Why och will not take ch's order, or NULL when it will. One test for
 * ORDER <name> and ORDER ALL: rank was asked of a single follower only,
 * so ORDER ALL reached what ORDER <name> refused.
 *
 * An order runs at the follower's own trust (interpret asks get_trust of
 * whoever runs it), so nobody may be ordered who holds authority their
 * master lacks: an immortal of rank, a mortal given trust above their
 * master's, or a mobile somebody is in -- a switched immortal's trust is
 * the mobile's (review, 2026-11-13: a mortal ADVANCEd themselves through
 * a charmed guard an immortal had switched into). A player is a
 * descriptor's owner, never "somebody in them".
 */
static const char *order_refusal( CHAR_DATA *ch, CHAR_DATA *och )
{
    if ( !IS_AFFECTED(och, AFF_CHARM) || och->master != ch )
        return "Do it yourself!\n\r";
    if ( IS_NPC(och) && och->desc != NULL )
        return "answers";
    if ( IS_IMMORTAL(och) && rank_protects( ch, och ) )
        return "Do it yourself!\n\r";
    if ( !IS_NPC(och) && get_trust( och ) > get_trust( ch ) )
        return "Do it yourself!\n\r";
    return NULL;
}

void do_order( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    CHAR_DATA *och;
    CHAR_DATA *och_next;
    bool found;
    bool fAll;

    argument = one_argument( argument, arg );
    one_argument(argument,arg2);

    if ( arg[0] == '\0' || argument[0] == '\0' )
    {
	send_to_char( "Order whom to do what?\n\r", ch );
	return;
    }

    if ( IS_AFFECTED( ch, AFF_CHARM ) )
    {
	send_to_char( "You feel like taking, not giving, orders.\n\r", ch );
	return;
    }

    if ( !str_cmp( arg, "all" ) )
    {
	fAll   = TRUE;
	victim = NULL;
    }
    else
    {
	fAll   = FALSE;
	if ( ( victim = get_char_room( ch, arg ) ) == NULL )
	{
	    send_to_char( "They aren't here.\n\r", ch );
	    return;
	}

	if ( victim == ch )
	{
	    send_to_char( "Aye aye, right away!\n\r", ch );
	    return;
	}

	{
	    const char *why = order_refusal( ch, victim );

	    if ( why != NULL && !str_cmp( why, "answers" ) )
	    {
		act( "$N answers to the one inside $M, not to you.", ch, NULL, victim, TO_CHAR );
		return;
	    }
	    if ( why != NULL )
	    {
		send_to_char( why, ch );
		return;
	    }
	}
    }

    found = FALSE;
    for ( och = ch->in_room->people; och != NULL; och = och_next )
    {
	och_next = och->next_in_room;

	if ( ( fAll || och == victim ) && order_refusal( ch, och ) == NULL )
	{
	    found = TRUE;
	    act( "$n orders you to '$t'.", ch, argument, och, TO_VICT );
	    /* A player obeys only in what a charm can reach: interpret
	       refuses the rest (order_refuses_command). */
	    interp_ordered = !IS_NPC(och);
	    interpret( och, argument );
	    interp_ordered = FALSE;
	}
    }

    if ( found )
    {
        WAIT_STATE(ch, PULSE_VIOLENCE);
        send_to_char( "Ok.\n\r", ch );
    }
    else
        send_to_char( "You have no followers here.\n\r", ch );
    return;
}


/*
 * Who a group member is, to the rest of the group. You chose them and
 * share their kills, so stealth, shadowmeld, invisibility or a dark room
 * do not make them "Someone" in your own GROUP list -- Trentlin's showed
 * a stealthed Alaric that way (2026-10-24), while the Mudlet group panel,
 * fed by name, showed him. Only wizinvis still hides, as everywhere.
 */
static const char *group_member_name( CHAR_DATA *gch, CHAR_DATA *ch )
{
    if ( gch == ch )
        return gch->name;
    if ( !IS_NPC(gch) && wizinvis_hides( gch, ch ) )
        return PERS( gch, ch );
    return IS_NPC(gch) ? gch->short_descr : gch->name;
}

void do_group( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    LIST_ITERATOR iter;

    one_argument( argument, arg );

    if ( arg[0] == '\0' )
    {
	CHAR_DATA *gch;
	CHAR_DATA *leader;

	leader = (ch->leader != NULL) ? ch->leader : ch;
	/* Code Safety: snprintf */
	snprintf( buf, sizeof(buf), "%s's group:\n\r", group_member_name(leader, ch) );
	send_to_char( buf, ch );

        FOR_EACH_CHARACTER( iter, gch )
        {
            if ( is_same_group( gch, ch ) )
            {
                /* Code Safety: snprintf */
		snprintf( buf, sizeof(buf),
                "[%2d %s] %-16s %4d/%4d hp %4d/%4d mana %4d/%4d mv %5ld xp\n\r",
                    gch->level,
                    IS_NPC(gch) ? "Mob" : class_table[gch->class].who_name,
                    capitalize( group_member_name(gch, ch) ),
                    gch->hit,   gch->max_hit,
                    gch->mana,  gch->max_mana,
                    gch->move,  gch->max_move,
                    gch->exp    );
		send_to_char( buf, ch );
	    }
	}
	return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
	return;
    }

    if ( ch->master != NULL || ( ch->leader != NULL && ch->leader != ch ) )
    {
	send_to_char( "But you are following someone else!\n\r", ch );
	return;
    }

    if ( victim->master != ch && ch != victim )
    {
	act( "$N isn't following you.", ch, NULL, victim, TO_CHAR );
	return;
    }
    
    if (IS_AFFECTED(victim,AFF_CHARM))
    {
        send_to_char("You can't remove charmed mobs from your group.\n\r",ch);
        return;
    }

    if (IS_AFFECTED(ch,AFF_CHARM))
    {
    	act("You like your master too much to leave $m!",ch,NULL,victim,TO_VICT);
    	return;
    }

    if ( is_same_group( victim, ch ) && ch != victim )
    {
	SET_CHAR_REF( victim, leader, NULL );
	act( "$n removes $N from $s group.",   ch, NULL, victim, TO_NOTVICT );
	act( "$n removes you from $s group.",  ch, NULL, victim, TO_VICT    );
	act( "You remove $N from your group.", ch, NULL, victim, TO_CHAR    );
	return;
    }

    if ( ch->level - victim->level < -5
    ||   ch->level - victim->level >  5 )
    {
	act( "$N cannot join $n's group.",     ch, NULL, victim, TO_NOTVICT );
	act( "You cannot join $n's group.",    ch, NULL, victim, TO_VICT    );
	act( "$N cannot join your group.",     ch, NULL, victim, TO_CHAR    );
	return;
    }

    SET_CHAR_REF( victim, leader, ch );
    act( "$N joins $n's group.", ch, NULL, victim, TO_NOTVICT );
    act( "You join $n's group.", ch, NULL, victim, TO_VICT    );
    act( "$N joins your group.", ch, NULL, victim, TO_CHAR    );
    lfg_group_formed( ch, victim );
    return;
}


/*
 * 'Split' originally by Gnort, then inspired by Russ.
 */
void do_split( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    CHAR_DATA *gch;
    int members;
    long amount;
    long share;
    long extra;
    char *endptr;
    int coin_type;
    const char *coin_name;

    argument = one_argument( argument, arg );
    one_argument( argument, arg2 );

    if ( corpse_registry_refuses_trade( ch, NULL ) )
	return;

    if ( arg[0] == '\0' )
    {
	send_to_char( "Split how much?\n\r", ch );
	return;
    }
    
    errno = 0;
    amount = strtol( arg, &endptr, 10 );

    if ( errno == ERANGE || *endptr != '\0' )
    {
	send_to_char( "That is not a valid coin amount.\n\r", ch );
	return;
    }

    if ( amount < 0 )
    {
	send_to_char( "Your group wouldn't like that.\n\r", ch );
	return;
    }

    if ( amount == 0 )
    {
	send_to_char( "You hand out zero coins, but no one notices.\n\r", ch );
	return;
    }

    /* Determine coin type from optional second arg; default to gold. */
    if ( arg2[0] == '\0' || !str_prefix( arg2, "gold" ) )
        { coin_type = TYPE_GOLD;     coin_name = "gold";     }
    else if ( !str_prefix( arg2, "platinum" ) )
        { coin_type = TYPE_PLATINUM; coin_name = "platinum"; }
    else if ( !str_prefix( arg2, "silver" ) )
        { coin_type = TYPE_SILVER;   coin_name = "silver";   }
    else if ( !str_prefix( arg2, "copper" ) )
        { coin_type = TYPE_COPPER;   coin_name = "copper";   }
    else
    {
        send_to_char("Choose platinum, gold, silver, or copper.\n\r", ch);
        return;
    }

    /* Check the player has enough of the right coin type. */
    switch ( coin_type )
    {
    case TYPE_PLATINUM:
        if ( ch->new_platinum < amount )
            { send_to_char( "You don't have that much platinum.\n\r", ch ); return; }
        break;
    case TYPE_SILVER:
        if ( ch->new_silver < amount )
            { send_to_char( "You don't have that much silver.\n\r", ch ); return; }
        break;
    case TYPE_COPPER:
        if ( ch->new_copper < amount )
            { send_to_char( "You don't have that much copper.\n\r", ch ); return; }
        break;
    default: /* gold */
        if ( !has_enough_gold( ch, amount ) )
            { send_to_char( "You don't have that much gold.\n\r", ch ); return; }
        break;
    }

    members = 0;
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ( is_same_group( gch, ch ) && !IS_AFFECTED(gch,AFF_CHARM))
	    members++;
    }

    if ( members < 2 )
    {
	send_to_char( "Just keep it all.\n\r", ch );
	return;
    }
	    
    share = amount / members;
    extra = amount % members;

    if ( share == 0 )
    {
	send_to_char( "Don't even bother, cheapskate.\n\r", ch );
	return;
    }

    /* Validate every recipient before moving any coins. A member whose
       file is held still (an unsettled death) would lose their share when
       it comes back, so the whole split is refused (review, 2026-11-03);
       an autosplit after looting goes through here too, and the looter
       then keeps it all. */
    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
        if ( gch == ch || !is_same_group( gch, ch ) || IS_AFFECTED( gch, AFF_CHARM ) )
            continue;
        if ( corpse_registry_refuses_trade( ch, gch ) )
            return;
        if ( query_carry_coins( gch, share ) > can_carry_w( gch )
          || !can_adjust_coin_balance(gch, share, coin_type) )
        {
            act( "$N cannot carry a share that heavy.",
                 ch, NULL, gch, TO_CHAR );
            playlog_result( ch, "refusal", "share-too-heavy" );
            return;
        }
    }

    /* Deduct from splitter, credit their own share back. */
    switch ( coin_type )
    {
    case TYPE_PLATINUM:
        adjust_coin_balance(ch, share + extra - amount, TYPE_PLATINUM);
        break;
    case TYPE_SILVER:
        adjust_coin_balance(ch, share + extra - amount, TYPE_SILVER);
        break;
    case TYPE_COPPER:
        adjust_coin_balance(ch, share + extra - amount, TYPE_COPPER);
        break;
    default: /* gold */
        add_money(ch, share + extra - amount);
        break;
    }

    /* Code Safety: snprintf */
    snprintf( buf, sizeof(buf),
        "You split %ld %s coins.  Your share is %ld %s.\n\r",
        amount, coin_name, share + extra, coin_name );
    send_to_char( buf, ch );

    snprintf( buf, sizeof(buf), "$n splits %ld %s coins.  Your share is %ld %s.",
        amount, coin_name, share, coin_name );

    for ( gch = ch->in_room->people; gch != NULL; gch = gch->next_in_room )
    {
	if ( gch != ch && is_same_group( gch, ch ) && !IS_AFFECTED(gch,AFF_CHARM))
	{
	    act( buf, ch, NULL, gch, TO_VICT );
            switch ( coin_type )
            {
            case TYPE_PLATINUM:
                adjust_coin_balance(gch, share, TYPE_PLATINUM); break;
            case TYPE_SILVER:
                adjust_coin_balance(gch, share, TYPE_SILVER); break;
            case TYPE_COPPER:
                adjust_coin_balance(gch, share, TYPE_COPPER); break;
            default:            add_money(gch, share);      break;
            }
        }
    }

    {
        char detail[160];

        snprintf( detail, sizeof(detail), "split=%ld %s members=%d share=%ld kept=%ld",
                  amount, coin_name, members, share, share + extra );
        playlog_outcome( ch, "split", "success", "-", NULL, detail );
    }
    return;
}


void do_gtell( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *gch;
    LIST_ITERATOR iter;

    if ( argument[0] == '\0' )
    {
	send_to_char( "Tell your group what?\n\r", ch );
	return;
    }

    if ( COMM_BARRED( ch, COMM_NOTELL ) )
    {
	send_to_char( "Your message didn't get through.\n\r", ch );
	return;
    }

    /* Code Safety: snprintf */
    snprintf( buf, sizeof(buf), "You tell the group '%s'\n\r", argument );
    send_to_char( buf, ch );

    FOR_EACH_CHARACTER( iter, gch )
    {
        if ( is_same_group( gch, ch ) && ch != gch
          && !is_ignoring( gch, ch ) )
        {
            /* Code Safety: snprintf */
	    snprintf( buf, sizeof(buf), "%s tells the group '%s'\n\r", pers_acting_on(ch, gch), argument );
	    buf[0] = UPPER(buf[0]);
	    send_to_char( buf, gch );
	}
    }

    return;
}


/*
 * It is very important that this be an equivalence relation:
 * (1) A ~ A
 * (2) if A ~ B then B ~ A
 * (3) if A ~ B  and B ~ C, then A ~ C
 */
bool is_same_group( CHAR_DATA *ach, CHAR_DATA *bch )
{
    if ( ach == NULL || bch == NULL)
	return FALSE;

    if ( ach->leader != NULL ) ach = ach->leader;
    if ( bch->leader != NULL ) bch = bch->leader;
    return ach == bch;
}
