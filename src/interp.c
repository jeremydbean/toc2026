/**************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/


#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#endif
#include <ctype.h>
#include <stdarg.h>   /* watch_log takes a format and arguments */
#include <sys/time.h> /* the play journal times each command */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#pragma GCC diagnostic ignored "-Wformat-overflow"
#include "interp.h"
#include "testclock.h"


bool	check_social	args( ( CHAR_DATA *ch, char *command,
			    char *argument ) );

CMD_SECOND_CHAR *cmd_table_index[CMDTABLE_FIRST_HASH];
SOCIAL_SECOND_CHAR *social_table_index[SOCIALTABLE_FIRST_HASH];



/*
 * Command logging types.
 */
#define LOG_NORMAL	0
#define LOG_ALWAYS	1
#define LOG_NEVER	2



/*
 * Log-all switch.
 */
/* Every player is watched by default (owner, 2026-10-04): the world
   changed a great deal at once, and the watch log -- commands with the
   room, every move, coin, level and death -- is how its bugs are
   found. LOG ALL turns it off and on. player_is_watched() is the test. */
bool				fLogAll		= true;



/*
 * Command table.
 */
const	struct	cmd_type	cmd_table	[] =
{
    /*
	* Common movement commands.
	*/
    { "north",		do_north,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "east",		do_east,	POS_STANDING,	 0,  LOG_NEVER,  0 },
    { "south",		do_south,	POS_STANDING,	 0,  LOG_NEVER,  0 },
    { "west",		do_west,	POS_STANDING,	 0,  LOG_NEVER,  0 },
    { "up",		do_up,		POS_STANDING,	 0,  LOG_NEVER,  0 },
    { "down",		do_down,	POS_STANDING,	 0,  LOG_NEVER,  0 },
    { "northeast",	do_northeast,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "ne",		do_northeast,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "northwest",	do_northwest,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "nw",		do_northwest,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "southeast",	do_southeast,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "se",		do_southeast,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "southwest",	do_southwest,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "sw",     	do_southwest,	POS_STANDING,    0,  LOG_NEVER,  0 },
    { "put",            do_put,         POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "run",		do_run,  	POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "speedwalk",      do_speedwalk,   POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "astral walk",    do_astral_walk, POS_RESTING,    15,  LOG_NORMAL, 0 },
    { "project",        do_project,     POS_RESTING,    15,  LOG_NORMAL, 0 },
    { "shift",          do_shift,       POS_RESTING,    15,  LOG_NORMAL, 0 },
    { "enter", 		do_enter,	POS_STANDING,	 0,  LOG_NORMAL, 0 },
    { "ride",           do_ride,        POS_STANDING,    0,  LOG_NORMAL, 0 },
    { "mount",          do_ride,        POS_STANDING,    0,  LOG_NORMAL, 0 },
       /*
	* Common other commands.
	* Placed here so one and two letter abbreviations work.
	*/
    { "at",		do_at,        	POS_DEAD,       L7,  LOG_NORMAL, 1 },
    { "buy",		do_buy,		POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "cast",		do_cast,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "cc",		do_castle,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "-",		do_castle,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "castle",		do_castle,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "cgos",           do_cgos,        POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "channels",  	do_channels,  	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "donate",     	do_donate,    	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "exits",		do_exits,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "exchange",       do_exchange,    POS_RESTING,     0,  LOG_ALWAYS, 1 },
    { "get",		do_get,		POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "goto",       	do_goto,      	POS_DEAD,       IM,  LOG_NORMAL, 1 },
    { "hit",		do_kill,	POS_FIGHTING,	 0,  LOG_NORMAL, 0 },
    { "inventory",	do_inventory,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "iportal",	do_iportal,	POS_DEAD,	L6,  LOG_ALWAYS, 1 },
    { "ignore",         do_ignore,      POS_DEAD,        0,  LOG_ALWAYS, 1 },
    { "kill",		do_kill,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "look",		do_look,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "list",           do_list,        POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "listen",         do_listen,      POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "music",     	do_music,   	POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "order",		do_order,	POS_RESTING,	 0,  LOG_ALWAYS, 1 },
    { "practice",  	do_practice,	POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "pkill",		do_pkill,	POS_SLEEPING,	 0,  LOG_NEVER, 1 },
    { "repair",		do_repair,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "rest",		do_rest,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "rested",		do_rested,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "trial",		do_trial,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "sit",		do_sit,		POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "sockets",   	do_sockets,	POS_DEAD,       L7,  LOG_NORMAL, 1 },
    /* The dungeons' jeweler (jeweler.c, 2026-12-02), just below staff's
       SOCKETS so SOCK and SOCKE stay theirs; staff reach the jeweler
       with SOCKET typed whole (whole_name_first). Mortals, who have no
       SOCKETS, abbreviate it freely. */
    { "socket",         do_socket,      POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "lastlog",	do_lastlog,	POS_DEAD,       L7,  LOG_ALWAYS, 1 },
    { "stand",		do_stand,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "secondary",      do_secondary,   POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "tell",		do_tell,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "telekinesis",    do_telekinesis, POS_RESTING,    15,  LOG_NORMAL, 0 },
    { "tk",             do_telekinesis, POS_RESTING,    15,  LOG_NORMAL, 0 },
    { "wield",		do_wear,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "wizhelp",	do_wizhelp,	POS_DEAD,	IM,  LOG_NORMAL, 1 },

	  /*
	* Informational commands.
	*/
    { "achievements",	do_achievements,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "areas",		do_areas,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "bestiary",	do_bestiary,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "bug",		do_bug,		POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "changes",	do_changes,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "clairvoyance",   do_clairvoyance,POS_RESTING,    15,  LOG_NORMAL, 0 },
    /* COMPARE before COMMANDS, so CO and COM compare: every COMMANDS in
       the play journal was typed with an item after it (COM GAU,
       2026-12-05). COMM still lists the commands. */
    { "compare",	do_compare,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "commands",	do_commands,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "consider",	do_consider,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "concoct",	do_concoct,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "count",		do_count,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "color",          do_color,       POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "credits",	do_credits,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "danger",	        do_danger_sense, POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "equipment",	do_equipment,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "examine",	do_examine,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
/*  { "groups",		do_groups,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 }, */
    { "help",		do_help,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "idea",		do_idea,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "info",           do_info,        POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "lore",           do_lore,        POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "motd",		do_motd,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "news",		do_news,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "update",		do_update,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "read",		do_read,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "report",		do_report,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "rules",		do_rules,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "affect",		do_affect,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    /* What players type in every client, and what the web client's
       Affects button sent: longer than "affect", so no prefix of it. */
    { "affects",        do_affect,      POS_DEAD,        0,  LOG_NORMAL, 0 },
    { "ask",            do_ask,         POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "pray",           do_pray,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "attribute",	do_attribute,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "score",		do_score,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "scan",		do_scan, 	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "skills",		do_skills,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "socials",	do_socials,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "sound",		do_sound,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "spells",		do_spells,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "story",		do_story,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "stop",		do_stop,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "time",		do_time,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "typo",		do_typo,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "weather",	do_weather,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "who",		do_who,		POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "whois",		do_whois,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "wizlist",	do_wizlost,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "worth",		do_worth,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },

    /*
	* Configuration commands.
	*/
    { "alias",		do_alias,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "unalias",	do_unalias,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "arrive",		do_arrive,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "autolist",	do_autolist,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "autoassist",	do_autoassist,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "autoexit",	do_autoexit,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "autogold",	do_autogold,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "autoloot",	do_autoloot,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "autosac",	do_autosac,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "autosplit",	do_autosplit,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "afk",		do_afk,		POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "brief",		do_brief,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "channels",	do_channels,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "color",	        do_color,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "combine",	do_combine,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "compact",	do_compact,	POS_DEAD,        0,  LOG_NORMAL, 1 },
	  { "damagenumbers",	do_damagenumbers,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "depart",		do_depart,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "description",	do_description,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "delet",		do_delet,	POS_DEAD,	 0,  LOG_NEVER,  0 },
    { "delete",		do_delete,	POS_DEAD,	 0,  LOG_NEVER, 1 },
    { "nofollow",	do_nofollow,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "noloot",		do_noloot,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "nosummon",	do_nosummon,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "outfit",		do_outfit,	POS_RESTING,	 0,  LOG_ALWAYS, 1 },
    /* What a new player types for the sub issue kit: Farslayer tried
       ISSUE SUBISSUE and ISSUE REISSUE across two sessions in Mud School
       (watched log, 2026-10-04 and 10-06), and HELP OUTFIT's "see also"
       named a SUBISSUE topic that did not exist. */
    { "issue",          do_outfit,      POS_RESTING,     0,  LOG_ALWAYS, 0 },
    { "reissue",        do_outfit,      POS_RESTING,     0,  LOG_ALWAYS, 0 },
    { "subissue",       do_outfit,      POS_RESTING,     0,  LOG_ALWAYS, 0 },
    { "password",	do_password,	POS_DEAD,	 0,  LOG_NEVER,  1 },
    { "prompt",		do_prompt,	POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "scroll",		do_scroll,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "title",		do_title,	POS_DEAD,	 3,  LOG_NORMAL, 1 },
    { "wimpy",		do_wimpy,	POS_DEAD,	 0,  LOG_NORMAL, 1 },

    /*
	* Communication commands.
	*/
/*  { "board",		do_board,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 }, */
    { "beep",		do_beep,	POS_DEAD,	60,  LOG_NORMAL, 1 },
    { "deaf",		do_deaf,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "emote",		do_emote,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { ".",		do_gossip,	POS_SLEEPING,	 0,  LOG_NORMAL, 0 },
    { "gossip",		do_gossip,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "chat",		do_gossip,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { ",",		do_emote,	POS_RESTING,	 0,  LOG_NORMAL, 0 },
    { "gtell",		do_gtell,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { ";",		do_gtell,	POS_DEAD,	 0,  LOG_NORMAL, 0 },
    { "music",		do_music,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "note",		do_note,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "pose",		do_pose,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "question",	do_question,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    /* QUI is one keystroke from QUIT, so it says to spell QUIT out; it
       sits before QUIET, which it used to run (QUIE is still QUIET). */
    { "qui",		do_qui,		POS_DEAD,	 0,  LOG_NORMAL, 0 },
    { "quiet",		do_quiet,	POS_SLEEPING, 	 0,  LOG_NORMAL, 1 },
    { "reply",		do_reply,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "replay",		do_replay,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "say",		do_say,		POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "'",		do_say,		POS_RESTING,	 0,  LOG_NORMAL, 0 },
    { "shout",		do_shout,	POS_RESTING,	 3,  LOG_NORMAL, 1 },
    { "yell",		do_yell,	POS_RESTING,	 0,  LOG_NORMAL, 1 },

    /*
     * Object manipulation commands.
     */
    { "brandish",	do_brandish,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "bomb",            do_bomb,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "brew",	        do_brew,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "burn",            do_burn,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "close",		do_close,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "climb",          do_climb,       POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "drink",		do_drink,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "crawl",		do_crawl,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "dummy",         do_dummy,       POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "drop",		do_drop,	POS_RESTING,	 0,  LOG_ALWAYS, 1 },
    { "eat",		do_eat,		POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "fill",		do_fill,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "feed",            do_feed,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "flip",		do_flip,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "give",		do_give,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "jump",		do_jump,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "convert",	do_convert,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "deposit",	do_deposit,	POS_RESTING,	 0,  LOG_ALWAYS, 1 },
    /* After ALIAS and every DE- command: prefixes keep finding those. */
    { "alignment",	do_alignment,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "devote",		do_devote,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "accept",		do_accept,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "decline",	do_decline,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "withdraw",	do_withdraw,	POS_RESTING,	 0,  LOG_ALWAYS, 1 },
    { "balance",	do_balance,	POS_RESTING,	 0,  LOG_ALWAYS, 1 },
    { "gamble",        do_gamble,      POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "slots",		do_slots,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "bet",		do_bet,		POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "roulette",	do_roulette,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "poker",		do_poker,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "heal",		do_heal,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "hearts",		do_hearts,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "hold",		do_wear,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "holidays",	do_holidays,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "list",		do_list,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "lock",		do_lock,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "move",		do_move,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "open",		do_open,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "pick",		do_pick,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "play",            do_play,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "pull",		do_pull,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "push",		do_push,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
/*    { "put",		do_put,		POS_RESTING,	 0,  LOG_NORMAL, 1 },*/
    { "quaff",		do_quaff,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "recite",		do_recite,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "remove",		do_remove,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "sell",		do_sell,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "take",		do_get,		POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "sacrifice",	do_sacrifice,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "scribe",		do_scribe,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "shoot",		do_shoot,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "turn",		do_turn,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "junk",           do_sacrifice,   POS_RESTING,     0,  LOG_NORMAL, 0 },
    { "unlock",		do_unlock,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "use",		do_use,		POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "value",		do_value,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "wear",		do_wear,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "zap",		do_zap,		POS_RESTING,	 0,  LOG_NORMAL, 1 },

    /*
	* Combat commands.
	*/
    { "backstab",	do_backstab,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "bash",		do_bash,	POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "bs",		do_backstab,	POS_STANDING,	 0,  LOG_NORMAL, 0 },
    { "berserk",	do_berserk,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "blinding",	do_blinding_fists,POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "blow",		do_play,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "confuse",	do_confuse,	POS_FIGHTING,	15,  LOG_NORMAL, 0 },
    { "crane",		do_crane_dance,	POS_STANDING,	 5,  LOG_NORMAL, 0 },
    { "doorbash",       do_doorbash,    POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "dirt",		do_dirt,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "disarm",		do_disarm,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "dismount",       do_dismount,    POS_DEAD,        0,  LOG_NORMAL, 0 },
    { "ego whip",       do_ego_whip,    POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "flee",		do_flee,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "fists",		do_fists_of_fury,POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "kick",		do_kick,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "mindblast",      do_mindblast,   POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "murde",		do_murde,	POS_FIGHTING,	 0,  LOG_NORMAL, 0 },
    { "murder",		do_murder,	POS_FIGHTING,	 0,  LOG_ALWAYS, 1 },
    { "nerve",		do_nerve_damage,POS_FIGHTING,	 0,  LOG_ALWAYS, 1 },
    { "nightmare",      do_nightmare,   POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "pyrotechnics",   do_pyrotechnics,POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "rescue",		do_rescue,	POS_FIGHTING,	 0,  LOG_NORMAL, 0 },
    { "smite",          do_smite,       POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "stunning",	do_stunning_blow, POS_FIGHTING,	 0,  LOG_NORMAL, 0 },
    { "torment",    	do_torment,     POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "topten",         do_topten,      POS_DEAD,        0,  LOG_NORMAL, 0 },
    { "trip",		do_trip,	POS_FIGHTING,    0,  LOG_NORMAL, 1 },

    /*
	* Miscellaneous commands.
	*/
    { "follow", 		do_follow,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "aquest", 		do_quest,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "join",		do_join,	POS_STANDING,	 0,  LOG_ALWAYS, 1 },
    { "gain",		do_gain,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "gainlist",       do_gainlist,    POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "abilities",      do_gainlist,    POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "practicelist",   do_practicelist, POS_SLEEPING,   5,  LOG_NORMAL, 1 },
    { "teachlist",      do_teachlist,   POS_SLEEPING,    5,  LOG_NORMAL, 1 },
    { "group",		do_group,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "leveling",   	do_leveling,   	POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "groups",		do_groups,	POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "hide",		do_hide,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "iron",		do_iron_skin,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "levitate",	do_levitate,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "mindbar",    	do_mindbar,     POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "mindleech",      do_mindleech,   POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "enervate",       do_enervate,    POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "practice",	do_practice,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "psionic",    	do_psionic_armor,POS_FIGHTING,  15,  LOG_NORMAL, 0 },
    { "psychic",    	do_psychic_shield,POS_STANDING, 15,  LOG_NORMAL, 0 },
    { "shove",       	do_shove,       POS_STANDING,    3,  LOG_NORMAL, 1 },
    { "quit",		do_quit,	POS_DEAD,	 0,  LOG_NORMAL, 1 },
    { "recall",		do_recall,	POS_FIGHTING,	 0,  LOG_NORMAL, 1 },
    { "redeem",		do_redeem,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "/",		do_recall,	POS_FIGHTING,	 0,  LOG_NORMAL, 0 },
    { "roll",		do_roll,	POS_DEAD,	 0,  LOG_ALWAYS, 0 },
    { "save",		do_save,	POS_DEAD,	 0,  LOG_ALWAYS, 1 },
    { "sleep",		do_sleep,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "sneak",		do_sneak,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "split",		do_split,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "steal",		do_steal,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "stealth",	do_stealth,	POS_STANDING,	 0,  LOG_NORMAL, 1 },
    { "steel",		do_steel_fist,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "search",         do_search,      POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "train",		do_train,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    { "track",          do_track,       POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "visible",	do_visible,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "wake",		do_wake,	POS_SLEEPING,	 0,  LOG_NORMAL, 1 },
    { "where",		do_where,	POS_RESTING,	 0,  LOG_NORMAL, 1 },
    /* After WAKE, so WA is still wake; WAL and WALK reach this. */
    { "walkto",		do_walkto,	POS_RESTING,	 0,  LOG_NORMAL, 1 },



    /*
	* Immortal commands.
	*/
    { "advance",	do_advance,	POS_DEAD,	L4,  LOG_ALWAYS, 1 },
    { "allow",          do_allow,       POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "announce",       do_announce,    POS_DEAD,       L6,  LOG_ALWAYS, 1 },
/*  { "areaload",       do_areaload,    POS_DEAD,       L4,  LOG_ALWAYS, 1 }, */
/*  { "areasave",       do_areasave,    POS_DEAD,       L4,  LOG_ALWAYS, 1 }, */
    { "backup",					show_backup,		POS_DEAD,				L1,  LOG_ALWAYS, 1 },
    { "ban",            do_ban,         POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "cloak",          do_cloak,       POS_DEAD,       L8,  LOG_ALWAYS, 1 },
    { "clone",          do_clone,       POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "deny",           do_deny,        POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "diagnostics",    do_diagnostics, POS_DEAD,       L1,  LOG_NORMAL, 1 },
    /* Everyone's, but after DIAGNOSTICS, so staff's DIA is still that;
       a mortal's DIA (DI is DIRT) reaches this (diary.c). */
    { "diary",          do_diary,       POS_DEAD,        0,  LOG_NORMAL, 1 },
/*    { "disconnect",     do_disconnect,  POS_DEAD,       L3,  LOG_ALWAYS, 1 },*/
    { "dns",            do_dns,         POS_DEAD,       ML,  LOG_ALWAYS, 1 },
    { "dump",		do_disconnect,	POS_DEAD,	L3,  LOG_ALWAYS, 1 },
    { "dump_exits",	do_dump_exits,  POS_DEAD,	ML,  LOG_ALWAYS, 1 },
    { "echo",           do_recho,       POS_DEAD,       L6,  LOG_ALWAYS, 1 },
/*    { "edit",           do_edit,        POS_DEAD,       L5,  LOG_ALWAYS, 1 },*/
    { "explode",        do_explode,     POS_DEAD,       L7,  LOG_NORMAL, 1 },
/*    { "finger",         do_finger,      POS_DEAD,       ML,  LOG_NORMAL, 1 },*/
    { "finger",         do_finger,      POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "activity",       do_activity,    POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "prestore",       do_prestore,    POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "fling",          do_bowl,        POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "force",          do_force,       POS_DEAD,       L7,  LOG_ALWAYS, 1 },
    { "fsave",          do_forcesave,   POS_DEAD,       L3,  LOG_ALWAYS, 1 },
    { "freeze",         do_freeze,      POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "gather",         do_gather,      POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "gecho",          do_echo,        POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "gkick",          do_gkick,       POS_DEAD,       L1,  LOG_NORMAL, 1 },
    { "godtalk",        do_godtalk,     POS_DEAD,       L1,  LOG_NORMAL, 1 },
    { "gwhere",         do_gwhere,      POS_DEAD,       L8,  LOG_ALWAYS, 1 },
    { "hero",           do_hero,        POS_DEAD,       HE,  LOG_NORMAL, 1 },
    { "holylight",      do_holylight,   POS_DEAD,      L10,  LOG_NORMAL, 1 },
    { "grantpsi",       do_grantpsi, POS_DEAD,      CR,  LOG_ALWAYS, 1 },
    { "grantmap",       do_grantmap,    POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "hpardon",        do_hpardon,     POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "immtalk",        do_immtalk,     POS_DEAD,       IM,  LOG_NORMAL, 1 },
    { "imotd",          do_imotd,       POS_DEAD,       IM,  LOG_NORMAL, 1 },
    { "invis",          do_invis,       POS_DEAD,       L8,  LOG_NORMAL, 0 },
    { "invuln",         do_invuln,      POS_DEAD,       L8,  LOG_ALWAYS, 1 },
    { "reports",        do_reports,     POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "buff",           do_buff,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "stash",          do_stash,       POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "history",       do_history,     POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "shadowmeld",     do_shadowmeld,  POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    { "itrans",         do_itrans,      POS_DEAD,       L2,  LOG_ALWAYS, 1 },
    { "jail",           do_jail,        POS_DEAD,       L8,  LOG_ALWAYS, 1 },
    { "ksock",          do_ksock,       POS_DEAD,       L6,  LOG_NORMAL, 1 },
    { "load",           do_load,        POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "mirror",         do_mirror,      POS_STANDING,   L5,  LOG_ALWAYS, 1 },
    { "log",            do_log,         POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "memory",         do_memory,      POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "memcheck",       do_memcheck,    POS_DEAD,       IM,  LOG_NORMAL, 1 },
    { "mwhere",         do_mwhere,      POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "mstat",          do_mstat,       POS_DEAD,       L7,  LOG_NORMAL, 1 },
    { "ostat",          do_ostat,       POS_DEAD,       L7,  LOG_NORMAL, 1 },
    { "rstat",          do_rstat,       POS_DEAD,       L7,  LOG_NORMAL, 1 },
    { "pwhere",         do_pwhere,      POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "newlock",        do_newlock,     POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "nochannels",     do_nochannels,  POS_DEAD,       L7,  LOG_ALWAYS, 1 },
    { "noemote",        do_noemote,     POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "nonote",         do_nonote,      POS_DEAD,       L3,  LOG_ALWAYS, 1 },
    { "noshout",        do_noshout,     POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "notell",         do_notell,      POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "notitle",        do_notitle,     POS_DEAD,       L5,  LOG_NORMAL, 1 },
/*    { "offense",        do_offense,     POS_DEAD,       L1,  LOG_NORMAL, 1 },*/
    { "owhere",         do_owhere,      POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "pardon",         do_pardon,      POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "peace",          do_peace,       POS_DEAD,       L6,  LOG_NORMAL, 1 },
    { "pecho",          do_pecho,       POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "poofin",         do_bamfin,      POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "poofout",        do_bamfout,     POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "pstat",          do_pstat,       POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "purge",          do_purge,       POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "qflag",          set_questflag,  POS_DEAD,       L8,  LOG_ALWAYS, 1 },
    { "reboot",         do_reboot,      POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "rename",         do_rename,      POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "repop",          do_repop,       POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "anew",           do_anew,        POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "alist",          do_alist,       POS_DEAD,       L2,  LOG_NORMAL, 1 },
    { "astat",          do_astat,       POS_DEAD,       L2,  LOG_NORMAL, 1 },
    { "asave",          do_asave,       POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "mcreate",        do_mcreate,     POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "mshow",          do_mshow,       POS_DEAD,       L2,  LOG_NORMAL, 1 },
    { "ocreate",        do_ocreate,     POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "oshow",          do_oshow,       POS_DEAD,       L2,  LOG_NORMAL, 1 },
    { "rshow",          do_rshow,       POS_DEAD,       L2,  LOG_NORMAL, 1 },
    { "build",          do_build,       POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "place",          do_place,       POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "resets",         do_resets,      POS_DEAD,       L2,  LOG_NORMAL, 1 },
    { "unplace",        do_unplace,     POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "rlink",          do_rlink,       POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "rsave",          do_rsave,       POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "restore",        do_restore,     POS_DEAD,       L4,  LOG_ALWAYS, 1 },
/*  {"restorechar",    do_restorechar, POS_DEAD,       L3,  LOG_ALWAYS, 1 },*/
    { "herbie",         do_herbie,      POS_DEAD,       L9,  LOG_ALWAYS, 1 },
    { "return",         do_return,      POS_DEAD,       L6,  LOG_NORMAL, 1 },
    { "rwhere",         do_rwhere,      POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "set",            do_set,         POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "showhunt",       do_showhunt,    POS_DEAD,       L8,  LOG_NORMAL, 1 },
    { "shutdown",       do_shutdown,    POS_DEAD,       CR,  LOG_ALWAYS, 1 },
	  { "component",     do_component_update,    POS_DEAD,       L1,  LOG_ALWAYS, 1 },
    { "sla",            do_sla,         POS_DEAD,       L4,  LOG_NORMAL, 0 },
    { "slay",           do_slay,        POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "farslay",        do_farslay,     POS_DEAD,       MAX_LEVEL,  LOG_ALWAYS, 1 },
    { "smash",          do_smash,       POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "stasis",         do_stasis,      POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "mute",           do_mute,        POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "drag",           do_drag,        POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "duel",           do_duel,        POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "iweather",       do_imweather,   POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "lights",         do_lights,      POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "seal",           do_seal,        POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "trail",          do_trail,       POS_DEAD,       L7,  LOG_ALWAYS, 1 },
    { "petrify",        do_petrify,     POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "empower",        do_empower,     POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "titanic",        do_titanic,     POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "hermie",         do_spellup,     POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "spellup",        do_spellup,     POS_DEAD,       L4,  LOG_ALWAYS, 0 },
    { "oracle",         do_oracle,      POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "spellpurge",     do_spellpurge,  POS_DEAD,       L4,  LOG_ALWAYS, 1 },
    { "summonevent",    do_summonevent, POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "blackmarket",    do_blackmarket, POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "fixes",          do_fixes,       POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "goblin",         do_goblin,      POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "cartographer",   do_cartographer,POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "setrested",      do_setrested,   POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    { "disaster",       do_disaster,    POS_DEAD,       L5,  LOG_ALWAYS, 1 },
    /* Read-only staff views (review, 2026-10-22). Below every command a
       shorter word already means (al, align, quest, gear), so typing one
       of those still reaches what it always did. */
    { "questdiag",      do_questdiag,   POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "geardiag",       do_geardiag,    POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "hyrulestatus",   do_hyrulestatus,POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "aligncheck",     do_aligncheck,  POS_DEAD,       L5,  LOG_NORMAL, 1 },
    { "creator",        do_creator,     POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "resetpwd",       do_resetpwd,    POS_DEAD,       L5,  LOG_NEVER,  1 },
    { "newbie",         do_newbie,      POS_DEAD,       L10, LOG_ALWAYS, 1 },
    { "snoop",          do_snoop,       POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "stat",           do_stat,        POS_DEAD,       L7,  LOG_NORMAL, 1 },
    { "string",         do_string,      POS_DEAD,       L7,  LOG_ALWAYS, 1 },
    { "swedish",        do_swedish,     POS_DEAD,       L3,  LOG_NORMAL, 1 },
    { "switch",         do_switch,      POS_DEAD,       L6,  LOG_ALWAYS, 1 },
    { "teleport",       do_transfer,    POS_DEAD,       L7,  LOG_ALWAYS, 0 },
    { "transfer",       do_transfer,    POS_DEAD,       L7,  LOG_ALWAYS, 1 },
    { "trust",		do_trust,	POS_DEAD,	ML,  LOG_ALWAYS, 1 },
/*    { "tset",           do_tset,        POS_DEAD,       L8,  LOG_NORMAL,1},*/
    { "undeny",         do_undeny,      POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "vnum",		do_vnum,	POS_DEAD,	L5,  LOG_NORMAL, 1 },
    { "warn",		do_warn,	POS_DEAD,	L8,  LOG_ALWAYS, 1 },
    { "whiner",         do_whiner,      POS_DEAD,       L3,  LOG_ALWAYS, 1 },
    { "wizcheck",	do_wizcheck,	POS_DEAD,	L8,  LOG_ALWAYS, 1 },
    { "transfusion",	do_transfusion, POS_FIGHTING,   15,  LOG_NORMAL, 0 },
    { "wizinvis",	do_invis,	POS_DEAD,	60,  LOG_NORMAL, 1 },
    { "wizinfo",	do_wizinfo,	POS_DEAD,	60,  LOG_NORMAL, 1 },
    { "wizlock",        do_wizlock,     POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    { "@",              do_godtalk,     POS_DEAD,       L1,  LOG_NORMAL, 0 },
/*    { "heroquest",      do_heroquest,   POS_DEAD,       50,  LOG_NORMAL, 1 },*/
/*    { "endquest",       do_endquest,    POS_DEAD,       50,  LOG_NORMAL, 1 },
    { "retrieved",      do_retrieved,   POS_DEAD,       50,  LOG_NORMAL, 1 },
    { "listclue",       do_listclue,    POS_DEAD,       50,  LOG_NORMAL, 1 },*/
    { "=",		do_hero,	POS_DEAD,	HE,  LOG_NORMAL, 0 },
    { ":",		do_immtalk,	POS_DEAD,	IM,  LOG_NORMAL, 0 },
    { "remort",         do_remort,      POS_STANDING,   54,  LOG_NEVER,  1 },
    /* Exploration maps (maps.c; owner, 2026-11-12). Last, so no shorter
       word that already meant something moves. */
    { "maps",           do_maps,        POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* CROSS is ENTER (players' logs, 2026-11-13: CROSS GAP and CROSS
       WATER at Hyrule's stepladder ledge, which only ENTER crossed). Last,
       so CR still means what it did. */
    { "cross",          do_enter,       POS_STANDING,    0,  LOG_NORMAL, 1 },
    /* The new-player tutorial (tutorial.c). Last, so no shorter word that
       meant something moves (TU, TUR are still what they were). */
    { "tutorial",       do_tutorial,    POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* What next: last, so no shorter word moves (2026-11-15). */
    { "adventure",      do_adventure,   POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* Creatures to hunt at a level (hunting.c): last, so nothing moves. */
    { "hunting",        do_hunting,     POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* Starter errands and expeditions (errand.c): last, so nothing moves. */
    { "errand",         do_errand,      POS_RESTING,     0,  LOG_NORMAL, 1 },
    /* Looking for a group, and helpers (lfg.c): last, so nothing moves. */
    { "lfg",            do_lfg,         POS_DEAD,        0,  LOG_NORMAL, 1 },
    { "helper",         do_helper,      POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* Text for reading aloud (act_info.c): last, so nothing moves. */
    { "screenreader",   do_screenreader, POS_DEAD,       0,  LOG_NORMAL, 1 },
    /* The creator's dice (fate.c): near the end, so nothing moves. */
    { "fate",           do_fate,        POS_DEAD,       CR,  LOG_ALWAYS, 1 },
    /* Keepsakes of explored areas (maps.c): last, so nothing moves. */
    { "souvenirs",      do_souvenirs,   POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* The new abilities, phase 1 (abilities_round.c, 2026-12-01): last,
       so no shorter word that meant something moves. */
    { "provoke",        do_provoke,     POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "hamstring",      do_hamstring,   POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "sweep",          do_sweep,       POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "bulwark",        do_bulwark,     POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "headsman",       do_headsman,    POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "warcry",         do_warcry,      POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "circle",         do_circle,      POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "jab",            do_jab,         POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "tumble",         do_tumble,      POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "stillmind",      do_stillmind,   POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    /* DESPAIR, active since 2026-12-01 (abilities_round.c). */
    { "despair",        do_despair,     POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    /* COOLDOWNS, and CD for it (no command began with CD). */
    { "cooldowns",      do_cooldowns,   POS_DEAD,        1,  LOG_NORMAL, 1 },
    { "cd",             do_cooldowns,   POS_DEAD,        1,  LOG_NORMAL, 0 },
    /* The new abilities, stage 3a (abilities_hero.c, 2026-12-01): the
       heroes' escapes and powers, and Heroism. */
    { "tomb",           do_tomb,        POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "vanish",         do_vanish,      POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "refuge",         do_refuge,      POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "feign",          do_feign,       POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "soulexchange",   do_soulexchange, POS_FIGHTING,   0,  LOG_NORMAL, 1 },
    { "roar",           do_roar,        POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "laststand",      do_laststand,   POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "spellsurge",     do_spellsurge,  POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "hymn",           do_hymn,        POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "shadowdance",    do_shadowdance, POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "bladestorm",     do_bladestorm,  POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "karma",          do_karma,       POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "sevenstrike",    do_sevenstrike, POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "army",           do_army,        POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "heroism",        do_heroism,     POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    /* Vesper's pranks (abilities_trick.c, 2026-12-01): THROW sneezing
       powder, HANDSHAKE (with a joy buzzer on). Last, so no shorter word
       that meant something moves. */
    { "throw",          do_throw,       POS_STANDING,    0,  LOG_NORMAL, 1 },
    { "handshake",      do_handshake,   POS_STANDING,    0,  LOG_NORMAL, 1 },
    /* Stage 4 (2026-12-01): the mastery psionics and Ascendance
       (abilities_mind.c), and LEGACY (legacy.c). */
    { "psychicscream",  do_psychicscream, POS_FIGHTING,  0,  LOG_NORMAL, 1 },
    { "dominate",       do_dominate,    POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "psionicstorm",   do_psionicstorm, POS_FIGHTING,   0,  LOG_NORMAL, 1 },
    { "ascendance",     do_ascendance,  POS_FIGHTING,    0,  LOG_NORMAL, 1 },
    { "legacy",         do_legacy,      POS_SLEEPING,    0,  LOG_NORMAL, 1 },
    /* Random dungeons (dungeon.c, 2026-12-02): last, so no shorter word
       moves -- DU is still DUMMY, and DUN is new. */
    { "dungeon",        do_dungeon,     POS_RESTING,     0,  LOG_NORMAL, 1 },
    /* The dungeons' jeweler's UNSOCKET (jeweler.c, 2026-12-02): last for
       the same reason. SOCKET sits just above staff's SOCKETS. */
    { "unsocket",       do_unsocket,    POS_RESTING,     0,  LOG_NORMAL, 1 },
    /* Dungeons phase 2b (jeweler.c, 2026-12-02): GEMS, SALVAGE and ADD
       SOCKET; last, so no shorter word moves (AD is still ADVENTURE). */
    { "gems",           do_gems,        POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "salvage",        do_salvage,     POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "add",            do_add,         POS_RESTING,     0,  LOG_NORMAL, 1 },
    /* Dungeon renown (dungeon_renown.c, 2026-12-02): MARKS, BOUNTY and
       REFORGE; last, so no shorter word moves. */
    { "marks",          do_marks,       POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "bounty",         do_bounty,      POS_RESTING,     0,  LOG_NORMAL, 1 },
    { "reforge",        do_reforge,     POS_RESTING,     0,  LOG_NORMAL, 1 },
    /* Dungeons: theme mastery (dungeon_mastery.c, 2026-12-02); last, so no
       shorter word moves (MA is still MAPS). */
    { "mastery",        do_mastery,     POS_DEAD,        0,  LOG_NORMAL, 1 },
    /* Dungeons: Mirabel's IDENTIFY for hidden affixes (jeweler.c); last, so
       ID/IDE stays IDEA. */
    { "identify",       do_identify,    POS_RESTING,     0,  LOG_NORMAL, 1 },
    /* Feature-discovery hints (changes.c); last, so no shorter word moves. */
    { "hints",          do_hints,       POS_DEAD,        0,  LOG_NORMAL, 1 },
/* End of list. */
    { "",		0,		POS_DEAD,	 0,  LOG_NORMAL, 0 }
};



/*
 * This procedure checks all of the special procs in the room
 * to see if any handle the command or not
 */
bool check_specials(CHAR_DATA *ch, DO_FUN *cmd, char *arg)
{
    CHAR_DATA *fch, *fch_next;

    if (ch->in_room == NULL)
        return false;

    for ( fch = ch->in_room->people; fch != NULL; fch = fch_next )
    {
        fch_next = fch->next_in_room;

        if (IS_NPC(fch) && (fch->pIndexData->spec_fun != NULL) &&
                 (*fch->pIndexData->spec_fun) ( fch, ch, cmd, arg))
            return true;
    }
    return false;
}

/*
 * The main entry point for executing commands.
 * Can be recursively called from 'at', 'order', 'force'.
 */
/*
 * Record something a watched character did.
 *
 * A command log answers "what did they type". It does not answer where
 * they ended up when nothing was typed -- a portal, a teleport, a recall
 * ring -- nor what they gained, nor what killed them, and those are the
 * questions a bug report or a cheat accusation actually turns on.
 *
 * Costs one bit test for everybody else, which is why it can sit in
 * char_to_room.
 */
/*
 * Whether this character's play is written to the log: LOG <name> sets
 * PLR_LOG on one, and LOG ALL (fLogAll, on by default) covers everybody.
 */
bool player_is_watched( CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch)
        && ( IS_SET(ch->act, PLR_LOG) || fLogAll );
}

/*
 * The words of a private message. log/ is published, and a tell was said
 * to one person: a character watched only because everybody is records
 * that a tell was sent and not what it said. One flagged by name with
 * LOG <name> is under investigation and is recorded in full.
 */
static bool command_is_private( const char *name )
{
    /* HISTORY and REPLAY read tells back. Their words are harmless, but
       the play journal keeps the first lines a command answers, and from
       2026-10-22 that was three: "history tell" put the text of somebody
       else's tell into log/play.tsv, which reaches a public repository
       within five minutes (audit, 2026-10-22). */
    /* NOTE too: a note to one person is mail, and both its writing (the
       subject and every line typed) and its reading (LIST shows subjects)
       reached the watch log and the journal (audit lead, 2026-10-22). */
    static const char * const private_cmds[] =
    { "tell", "reply", "gtell", ";", "history", "replay", "note", NULL };
    int i;

    if ( name == NULL )
        return FALSE;
    for ( i = 0; private_cmds[i] != NULL; i++ )
        if ( !str_cmp( name, private_cmds[i] ) )
            return TRUE;
    return FALSE;
}

/*
 * The black market dealer and the treasure goblin are never logged where
 * they are now: log/ reaches a public repository within five minutes, and
 * a watched buyer's "buy cake" with the room beside it was a map to the
 * dealer (found in review, 2026-10-21). A room holding either is written
 * as "-" in every watched line.
 */
bool room_hides_from_log( ROOM_INDEX_DATA *room )
{
    CHAR_DATA *rch;

    if ( room == NULL )
        return false;
    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( IS_NPC(rch) && is_unfindable_mob( rch ) )
            return true;
    return false;
}

static const char *watch_room_tag( CHAR_DATA *ch, char *buf, size_t size )
{
    if ( ch->in_room == NULL )
        snprintf( buf, size, "0" );
    else if ( room_hides_from_log( ch->in_room ) )
        snprintf( buf, size, "-" );
    else
        snprintf( buf, size, "%d", ch->in_room->vnum );
    return buf;
}

void watch_log( CHAR_DATA *ch, const char *fmt, ... )
{
    char body[2 * MAX_INPUT_LENGTH];
    char line[3 * MAX_INPUT_LENGTH];   /* the body, the name and the room */
    char where[16];
    va_list args;

    if ( !player_is_watched( ch ) )
        return;

    va_start( args, fmt );
    vsnprintf( body, sizeof(body), fmt, args );
    va_end( args );

    snprintf( line, sizeof(line), "Log %s [%s]: %s",
        ch->name, watch_room_tag( ch, where, sizeof(where) ), body );
    log_string( line );
}

/*
 * The commands whose arguments must never reach a log, as opposed to
 * the ones that are merely too noisy for the global one.  PASSWORD and
 * RESETPWD are obvious; REMORT is on the list because its syntax is
 * `remort <password> <class> <guild> <race>` and the password is the
 * first word of it; DELETE takes a confirmation nobody needs written
 * down.  Movement and PKILL are LOG_NEVER for noise and belong nowhere
 * near this list.
 */
static bool command_hides_arguments( const char *name )
{
    /* ALIAS too: its body is any command, a password one included, and
       "alias <name>" answers with the body. Logging it wrote a tell's
       words or a password into the published journal (audit,
       2026-10-21). */
    /* PKILL too: it is confirmed with the character's password
       (do_pkill), and was missing here -- a watched player's PKILL line,
       password and all, went to toc.log and play.tsv (review, 2026-11-30). */
    static const char * const secret[] =
    { "password", "resetpwd", "delete", "delet", "remort", "pkill", "alias", NULL };
    int i;

    if ( name == NULL )
        return FALSE;

    for ( i = 0; secret[i] != NULL; i++ )
        if ( !str_cmp( name, secret[i] ) )
            return TRUE;

    return FALSE;
}


/*
 * How private a typed line is: LINE_SECRET never has its words written
 * anywhere, LINE_PRIVATE only for a character flagged with LOG <name>.
 * AT, FORCE and ORDER carry another command after their first word, and
 * that command's privacy is theirs: "at 3001 tell x ..." is a tell.
 */
#define LINE_PUBLIC  0
#define LINE_PRIVATE 1
#define LINE_SECRET  2

static int line_privacy( const char *name, const char *args )
{
    char skip[MAX_INPUT_LENGTH], inner[MAX_INPUT_LENGTH];
    const char *rest;
    int i;

    if ( command_hides_arguments( name ) )
        return LINE_SECRET;
    if ( command_is_private( name ) )
        return LINE_PRIVATE;
    if ( args == NULL || ( str_cmp( name, "at" ) && str_cmp( name, "force" )
                           && str_cmp( name, "order" ) ) )
        return LINE_PUBLIC;

    rest = one_argument_const( args, skip );
    if ( !isalpha( (unsigned char) rest[0] ) && rest[0] != '\0'
    &&   !isspace( (unsigned char) rest[0] ) )
    {
        inner[0] = rest[0];     /* a punctuation command, like ' */
        inner[1] = '\0';
        rest++;
    }
    else
        rest = one_argument_const( rest, inner );
    if ( inner[0] == '\0' )
        return LINE_PUBLIC;
    /* The first command the word could be, as interpret would take it. */
    for ( i = 0; cmd_table[i].name[0] != '\0'; i++ )
        if ( !str_prefix( inner, cmd_table[i].name ) )
            return line_privacy( cmd_table[i].name, rest );
    return LINE_PUBLIC;
}

/*
 * The social whose name is exactly this word, or -1. A linear walk, but
 * it is only asked when the word was a prefix rather than a name, which
 * is rare.
 */
static int social_exact_index( const char *name )
{
    extern int social_count;
    int i;

    for ( i = 0; i < social_count; i++ )
        if ( !str_cmp( name, social_table[i].name ) )
            return i;
    return -1;
}


/*
 * Set by the game loop for exactly one interpret() call: the line came out
 * of an alias, so it is run as written and never expanded again. That one
 * rule is the whole recursion limit -- an alias cannot reach another alias,
 * or itself, so no chain of them can grow.
 */
bool interp_from_alias = FALSE;

/*
 * Set by ORDER for exactly one interpret() call: a charmed player is
 * running a line their master gave them. The words are taken as typed (no
 * alias of theirs expands), and order_refuses_command() refuses whatever
 * would outlast the charm, speak for them past the room, or is their
 * account's (review, 2026-11-14).
 */
bool interp_ordered = FALSE;


/*
 * Split an alias body into its commands.
 *
 * A semicolon separates commands and a backslash before one ("\;") keeps
 * it as a literal semicolon. Each command is trimmed, empty ones are
 * skipped, and anything that cannot be typed (a newline from a hand-edited
 * player file) becomes a space, so no command can smuggle a line break
 * into the input buffer. At most `max' commands are written to `out',
 * each short enough to pass back through read_from_buffer whole; `out'
 * may be NULL to count only.
 *
 * Returns how many non-empty commands the body holds, which may be more
 * than `max'.
 */
int alias_split( const char *body, char (*out)[MAX_INPUT_LENGTH], int max )
{
    char seg[MAX_INPUT_LENGTH];
    size_t len = 0;
    int count = 0;
    const char *p;

    if ( body == NULL )
        return 0;

    for ( p = body; ; p++ )
    {
        if ( *p == '\0' || *p == ';' )
        {
            size_t start = 0;

            while ( len > 0 && isspace( (unsigned char)seg[len - 1] ) )
                len--;
            seg[len] = '\0';
            while ( seg[start] != '\0' && isspace( (unsigned char)seg[start] ) )
                start++;

            if ( seg[start] != '\0' )
            {
                if ( out != NULL && count < max )
                    toc_strlcpy( out[count], seg + start, MAX_INPUT_LENGTH );
                count++;
            }

            len = 0;
            if ( *p == '\0' )
                break;
            continue;
        }

        if ( *p == '\\' && p[1] == ';' )
            p++;

        /* Room for the line ending read_from_buffer needs, and its own
           MAX_INPUT_LENGTH - 2 cut-off, which would announce itself. */
        if ( len < MAX_INPUT_LENGTH - 3 )
            seg[len++] = isprint( (unsigned char)*p ) ? *p : ' ';
    }

    return count;
}


/*
 * What a command nobody knows is answered with. A bare "Huh?" taught
 * nothing: the October 2026 logs have "comapre" twice, "heall all",
 * "logout" and "logoff" in a row, and a new player at Salir trying "talk
 * salir", "learn" and "speak" before giving up. The words players reach
 * for get the command that does it; anything else within a typo of a
 * command they may use gets a "Did you mean".
 */
static const struct
{
    const char *word;
    const char *hint;
} command_hints[] =
{
    { "logout",  "To leave the game, type QUIT." },
    { "logoff",  "To leave the game, type QUIT." },
    { "learn",   "A trainer teaches with PRACTICE <skill>; GAIN buys a new one. "
                 "GAINLIST shows what you can buy." },
    { "talk",    "To talk to someone here, SAY it; TELL <name> reaches them anywhere." },
    { "speak",   "To talk to someone here, SAY it; TELL <name> reaches them anywhere." },
    /* Players' logs, 2026-11-13: words typed and refused. */
    { "changelog", "CHANGES lists what has changed lately; CHANGES ALL shows everything." },
    { "trains",  "SCORE shows how many trains you have; TRAIN <stat> [number] spends them "
                 "at a trainer." },
    { "land",    "There is no LAND: flying lasts until its spell wears off." },
    /* Players' logs, 2026-11-19: DODGE typed twice in a fight. */
    { "dodge",   "DODGE works on its own in every fight, as often as you know it; "
                 "PRACTICE DODGE at a trainer to get better at it." },
    { "parry",   "PARRY works on its own in every fight while you wield a weapon; "
                 "PRACTICE PARRY at a trainer to get better at it." },
    { NULL,      NULL }
};

/*
 * Skills a player types by their whole name. Commands are looked up on
 * one word and by prefix, so the rest of the name went on as the target
 * -- FISTS OF FURY, EGO WHIP, CRANE DANCE in a fight were each answered
 * "They aren't here." (Rockcrusher, 2026-10-30), PICK LOCK DOOR looked
 * for a lock -- and a name whose first word begins an earlier command ran
 * that one instead: MIND LEECH and MIND BAR ran MINDBLAST and spent its
 * mana (review, 2026-10-30). A whole name typed is that command, chosen
 * before the prefix lookup (full_name_command); a first word abbreviated
 * still has the rest of the name passed over once the lookup has chosen
 * the same command (skip_full_name_rest).
 */
static const struct
{
    const char *phrase;                 /* as typed, whole words */
    const char *command;                /* cmd_table name */
} full_command_names[] =
{
    { "astral walk",    "astral walk" },
    { "blinding fists", "blinding"    },
    { "crane dance",    "crane"       },
    { "danger sense",   "danger"      },
    { "dirt kicking",   "dirt"        },
    { "door bash",      "doorbash"    },
    { "ego whip",       "ego whip"    },
    { "fists of fury",  "fists"       },
    { "iron skin",      "iron"        },
    { "mind bar",       "mindbar"     },
    { "mind blast",     "mindblast"   },
    { "mind leech",     "mindleech"   },
    { "nerve damage",   "nerve"       },
    { "pick lock",      "pick"        },
    { "psionic armor",  "psionic"     },
    { "psychic shield", "psychic"     },
    { "steel fist",     "steel"       },
    { "stunning blow",  "stunning"    },
    { "sweeping strike", "sweep"      },
    { "headsman's blow", "headsman"   },
    { "war cry",        "warcry"      },
    { "throat jab",     "jab"         },
    { "still mind",     "stillmind"   },
    { "frozen tomb",    "tomb"        },
    { "divine refuge",  "refuge"      },
    { "feign death",    "feign"       },
    { "soul exchange",  "soulexchange" },
    { "intimidating roar", "roar"     },
    { "last stand",     "laststand"   },
    { "hymn of renewal", "hymn"       },
    { "shadow dance",   "shadowdance" },
    { "touch of karma", "karma"       },
    { "seven-sided strike", "sevenstrike" },
    { "army of the dead", "army"      },
    { "psychic scream", "psychicscream" },
    { "dominate mind",  "dominate"    },
    { "psionic storm",  "psionicstorm" },
    { NULL,             NULL          }
};

static int command_index_exact( const char *name, int trust );
static bool command_usable( CHAR_DATA *ch, int cmd );

/* Commands whose whole name typed wins over a longer command above them
   in the table that the name begins: SOCKET (the jeweler) under staff's
   SOCKETS. Only a whole name; an abbreviation goes by the table. */
static const char *const whole_name_first[] =
{
    "socket",
    NULL
};

/* The spell a line typed as a command names, when it is one of the
   character's own: the longest leading run of its words, as CAST reads
   them (ARMOR, CURE LIGHT, MAG MIS). -1 when it is not. */
static int command_line_spell( CHAR_DATA *ch, const char *word, const char *argument )
{
    char candidate[MAX_INPUT_LENGTH];
    char rest_buf[MAX_INPUT_LENGTH];
    char next[MAX_INPUT_LENGTH];
    char *rest = rest_buf;
    int best = -1, sn, words = 0;

    if ( IS_NPC(ch) || strlen( word ) < 3 )
        return -1;
    toc_strlcpy( candidate, word, sizeof(candidate) );
    toc_strlcpy( rest_buf, argument, sizeof(rest_buf) );
    for ( ; ; )
    {
        sn = find_spell( ch, candidate );
        if ( sn >= 0 && spell_known( ch, sn ) )
            best = sn;
        else if ( words > 0 )
            break;
        rest = one_argument( rest, next );
        if ( next[0] == '\0' || ++words > 3 )
            break;
        toc_strlcat( candidate, " ", sizeof(candidate) );
        toc_strlcat( candidate, next, sizeof(candidate) );
    }
    return best;
}

static void command_not_found_hint( CHAR_DATA *ch, const char *word, const char *argument )
{
    char out[MAX_STRING_LENGTH];
    const char *found[3];
    bool found_spell[3];
    int nfound = 0, i, cmd, pass, limit;
    int trust = get_trust( ch );

    for ( i = 0; command_hints[i].word != NULL; i++ )
        if ( !str_cmp( word, command_hints[i].word ) )
        {
            snprintf( out, sizeof(out), "Huh? %s\n\r", command_hints[i].hint );
            send_to_char( out, ch );
            return;
        }

    /* A spell of their own typed as if it were a command (ARMOR, CURE
       LIGHT): say how it is cast. */
    {
        int sn = command_line_spell( ch, word, argument );

        if ( sn >= 0 )
        {
            snprintf( out, sizeof(out), "Huh? Spells are cast: CAST '%s'.\n\r",
                      skill_table[sn].name );
            send_to_char( out, ch );
            return;
        }
    }

    /* The whole keyword of a help page they may read (GUILDS, answered a
       bare Huh?: play journal, 2026-12-05): point at the page. Only the
       exact keyword -- a prefix is not enough -- and only the word, which
       the play journal writes alone too. */
    if ( help_word_is_keyword( ch, word ) )
    {
        char upper[MAX_INPUT_LENGTH];
        int k;

        toc_strlcpy( upper, word, sizeof(upper) );
        for ( k = 0; upper[k] != '\0'; k++ )
            upper[k] = UPPER( upper[k] );
        snprintf( out, sizeof(out), "Huh? Try HELP %s.\n\r", upper );
        send_to_char( out, ch );
        return;
    }

    /* Within a typo, nearest first: the commands this character can use
       -- never a skill command they lack -- the whole names of multi-word
       ones (MND LEECH), then their own spells (MAGCI MISILE), each
       weighed word by word against as many words as its name has. */
    if ( strlen( word ) >= 3 )
    {
        char line[MAX_INPUT_LENGTH];
        int score[3];
        int sn;

        toc_strlcpy( line, word, sizeof(line) );
        if ( argument[0] != '\0' )
        {
            toc_strlcat( line, " ", sizeof(line) );
            toc_strlcat( line, argument, sizeof(line) );
        }
        limit = strlen( word ) >= 6 ? 2 : 1;
#define HINT_OFFER( text, spell, s ) \
        do { \
            int j_, worst_ = -1; \
            bool dup_ = false; \
            for ( j_ = 0; j_ < nfound; j_++ ) \
                if ( !str_cmp( found[j_], (text) ) ) dup_ = true; \
            if ( dup_ ) break; \
            if ( nfound < 3 ) worst_ = nfound++; \
            else { \
                worst_ = 0; \
                for ( j_ = 1; j_ < 3; j_++ ) \
                    if ( score[j_] > score[worst_] ) worst_ = j_; \
                if ( (s) >= score[worst_] ) break; \
            } \
            found[worst_] = (text); found_spell[worst_] = (spell); score[worst_] = (s); \
        } while ( 0 )
        for ( pass = 1; pass <= limit; pass++ )
            for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
            {
                /* A command kept off the COMMANDS list (ENTER, the
                   directions, AFFECTS) is still offered: "enetr" was
                   answered a bare Huh? (players' logs, 2026-11-15). The
                   guard words that catch half of a dangerous command
                   (DELET, QUI, MURDE) never are. */
                if ( ( !cmd_table[cmd].show
                       && ( cmd_table[cmd].do_fun == do_delet
                         || cmd_table[cmd].do_fun == do_qui
                         || cmd_table[cmd].do_fun == do_murde ) )
                ||   cmd_table[cmd].level > trust
                ||   strlen( cmd_table[cmd].name ) < 3 || strchr( cmd_table[cmd].name, ' ' )
                ||   !command_usable( ch, cmd )
                ||   text_edit_distance( word, cmd_table[cmd].name, pass ) != pass )
                    continue;
                HINT_OFFER( cmd_table[cmd].name, false, pass );
            }
        for ( i = 0; full_command_names[i].phrase != NULL; i++ )
        {
            int s, c = command_index_exact( full_command_names[i].command, trust );

            if ( c < 0 || !command_usable( ch, c )
            ||   ( s = name_nearness( line, full_command_names[i].phrase ) ) <= 0 )
                continue;
            HINT_OFFER( full_command_names[i].phrase, false, s );
        }
        for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        {
            int s;

            if ( !spell_known( ch, sn )
            ||   ( s = name_nearness( line, skill_table[sn].name ) ) <= 0 )
                continue;
            /* A command at the same distance is offered first. */
            HINT_OFFER( skill_table[sn].name, true, s );
        }
#undef HINT_OFFER
        /* Nearest first; a command before a spell at the same distance. */
        for ( i = 1; i < nfound; i++ )
        {
            int j = i;

            while ( j > 0 && ( score[j - 1] > score[j]
                    || ( score[j - 1] == score[j] && found_spell[j - 1] && !found_spell[j] ) ) )
            {
                const char *f = found[j]; bool b = found_spell[j]; int s = score[j];

                found[j] = found[j - 1]; found_spell[j] = found_spell[j - 1]; score[j] = score[j - 1];
                found[j - 1] = f; found_spell[j - 1] = b; score[j - 1] = s;
                j--;
            }
        }
    }

    if ( nfound == 0 )
    {
        send_to_char( "Huh?\n\r", ch );
        return;
    }
    toc_strlcpy( out, "Huh? Did you mean ", sizeof(out) );
    for ( i = 0; i < nfound; i++ )
    {
        char name[MAX_INPUT_LENGTH];
        int k;

        if ( found_spell[i] )
            snprintf( name, sizeof(name), "CAST '%s'", found[i] );
        else
        {
            toc_strlcpy( name, found[i], sizeof(name) );
            for ( k = 0; name[k] != '\0'; k++ )
                name[k] = UPPER( name[k] );
        }
        if ( i > 0 )
            toc_strlcat( out, i == nfound - 1 ? " or " : ", ", sizeof(out) );
        toc_strlcat( out, name, sizeof(out) );
    }
    toc_strlcat( out, "?\n\r", sizeof(out) );
    send_to_char( out, ch );
}

/*
 * What interpret_body decided about the command, for the play journal
 * (playlog.c): its name, the line as it may be written down, whether its
 * words are withheld, and whether the game refused it.
 */
static int         interp_depth;
static bool        play_begun;
static bool        play_secret;
static bool        play_refused;
static const char *play_cmd_name;
static char        play_shown[MAX_INPUT_LENGTH];

static void play_note( CHAR_DATA *ch, const char *name, const char *shown,
                       bool secret, bool refused )
{
    if ( interp_depth != 1 || ch == NULL || IS_NPC(ch) || play_begun )
        return;
    play_cmd_name = name;
    toc_strlcpy( play_shown, shown, sizeof(play_shown) );
    play_secret = secret;
    play_refused = refused;
    play_begun = true;
    playlog_begin( ch, name, play_shown );
    tutorial_command_begin( ch );       /* what a command changes (tutorial.c) */
}


/* The argument past `words` when it begins with them -- whole words, any
   case -- or NULL. */
static char *skip_words( const char *words, char *argument )
{
    char *p = argument;

    while ( *words != '\0' )
    {
        size_t len = 0;

        while ( *words == ' ' )
            words++;
        while ( isspace( (unsigned char) *p ) )
            p++;
        while ( words[len] != '\0' && words[len] != ' ' )
        {
            if ( LOWER( p[len] ) != LOWER( words[len] ) )
                return NULL;
            len++;
        }
        if ( len == 0 || ( p[len] != '\0' && !isspace( (unsigned char) p[len] ) ) )
            return NULL;
        p += len;
        words += len;
    }
    while ( isspace( (unsigned char) *p ) )
        p++;
    return p;
}

static int command_index_exact( const char *name, int trust )
{
    int cmd;

    for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
        if ( !str_cmp( name, cmd_table[cmd].name ) )
            return cmd_table[cmd].level <= trust ? cmd : -1;
    return -1;
}

/* whole_name_first's command when `command` is one of them typed whole
   and this character's trust reaches it; -1 otherwise. */
static int whole_name_command( const char *command, int trust )
{
    int i;

    for ( i = 0; whole_name_first[i] != NULL; i++ )
        if ( !str_cmp( command, whole_name_first[i] ) )
            return command_index_exact( whole_name_first[i], trust );
    return -1;
}

/* The command a whole skill name typed names, with *rest set past the
   name; -1 when no name matches, -2 when one does that this character
   may not use -- never a prefix guess at something else then. `command`
   is the first word as typed. */
/* The argument past an abbreviation of a whole name -- the first word
   already matched, then each following word of the phrase begun by the
   next typed word, two letters at least unless it is the whole word
   (MI LE, FI OF FU, CR DA) -- or NULL. */
static char *skip_abbreviated_words( const char *words, char *argument )
{
    char *p = argument;

    while ( *words != '\0' )
    {
        size_t lw = 0, lp = 0, i;

        while ( *words == ' ' )
            words++;
        while ( isspace( (unsigned char) *p ) )
            p++;
        while ( words[lw] != '\0' && words[lw] != ' ' )
            lw++;
        while ( p[lp] != '\0' && !isspace( (unsigned char) p[lp] ) )
            lp++;
        if ( lw == 0 || lp == 0 || lp > lw || ( lp < 2 && lp != lw ) )
            return NULL;
        for ( i = 0; i < lp; i++ )
            if ( LOWER( p[i] ) != LOWER( words[i] ) )
                return NULL;
        p += lp;
        words += lw;
    }
    while ( isspace( (unsigned char) *p ) )
        p++;
    return p;
}

static int full_name_command( CHAR_DATA *ch, const char *command, char *argument,
                              int trust, char **rest )
{
    int i;

    /* An abbreviation of a whole name the character can use: MI LE for
       mind leech, CR DA BOB, DO BA NORTH. Every word of the name has to
       be begun, so a target is never taken for part of it. */
    if ( strlen( command ) >= 2 )
        for ( i = 0; full_command_names[i].phrase != NULL; i++ )
        {
            const char *phrase = full_command_names[i].phrase;
            size_t first = strcspn( phrase, " " );
            char *after;
            int cmd;

            if ( strlen( command ) > first
            ||   strncmp( command, phrase, strlen( command ) ) != 0
            ||   ( strlen( command ) == first )      /* whole: the loop below */
            ||   ( after = skip_abbreviated_words( phrase + first, argument ) ) == NULL
            ||   ( cmd = command_index_exact( full_command_names[i].command, trust ) ) < 0
            ||   !command_usable( ch, cmd ) )
                continue;
            *rest = after;
            return cmd;
        }

    for ( i = 0; full_command_names[i].phrase != NULL; i++ )
    {
        const char *phrase = full_command_names[i].phrase;
        size_t first = strcspn( phrase, " " );
        char *after;

        if ( strlen( command ) != first || strncmp( command, phrase, first ) != 0 )
            continue;
        if ( ( after = skip_words( phrase + first, argument ) ) == NULL
        &&   ( after = skip_abbreviated_words( phrase + first, argument ) ) == NULL )
            continue;
        {
            int cmd = command_index_exact( full_command_names[i].command, trust );

            if ( cmd < 0 )
                return -2;
            *rest = after;
            return cmd;
        }
    }
    return -1;
}

/* After a prefix lookup: the argument past the rest of the chosen
   command's whole name, if the player typed it (CRA DANCE), or as it
   was. */
static char *skip_full_name_rest( const char *name, char *argument )
{
    int i;

    for ( i = 0; full_command_names[i].phrase != NULL; i++ )
    {
        const char *phrase = full_command_names[i].phrase;
        const char *space = strchr( phrase, ' ' );
        char *after;

        if ( space == NULL || str_cmp( name, full_command_names[i].command ) )
            continue;
        if ( ( after = skip_words( space + 1, argument ) ) != NULL )
            return after;
    }
    return argument;
}

/* The skill a command answers to, by its own name or the whole name
   in full_command_names; -1 for a command anybody may use. Only skills:
   HEAL is the healer's command and a spell's name too, and is no
   cleric's alone. */
static int command_skill( int cmd )
{
    const char *name = cmd_table[cmd].name;
    int i, sn;

    for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
        if ( !str_cmp( name, skill_table[sn].name ) )
            return skill_is_spell( sn ) ? -1 : sn;
    for ( i = 0; full_command_names[i].phrase != NULL; i++ )
    {
        char joined[MAX_INPUT_LENGTH];
        size_t j, k = 0;

        if ( str_cmp( name, full_command_names[i].command ) )
            continue;
        for ( j = 0; full_command_names[i].phrase[j] != '\0' && k + 1 < sizeof(joined); j++ )
            if ( full_command_names[i].phrase[j] != ' ' )
                joined[k++] = full_command_names[i].phrase[j];
        joined[k] = '\0';
        for ( sn = 0; sn < MAX_SKILL && skill_table[sn].name != NULL; sn++ )
            if ( !str_cmp( full_command_names[i].phrase, skill_table[sn].name )
            ||   !str_cmp( joined, skill_table[sn].name ) )
                return skill_is_spell( sn ) ? -1 : sn;
    }
    return -1;
}

/* Whether this character can use the command: one that needs a skill
   needs it known at their level. Staff and mobiles are never asked. */
static bool command_usable( CHAR_DATA *ch, int cmd )
{
    int sn;

    if ( IS_NPC(ch) || is_staff( ch ) )
        return TRUE;
    if ( ( sn = command_skill( cmd ) ) < 0 )
        return TRUE;
    return get_skill( ch, sn ) > 0;
}

/* Never reached by leaning an abbreviation elsewhere: what cannot be
   taken back is typed in full or by its own first letters. */
static bool command_lean_refused( int cmd )
{
    static const char *const never[] =
    {
        "quit", "delete", "delet", "remort", "password", "resetpwd", "pkill",
        "sacrifice", "junk", "suicide", NULL
    };
    int i;

    for ( i = 0; never[i] != NULL; i++ )
        if ( !str_cmp( cmd_table[cmd].name, never[i] ) )
            return TRUE;
    return FALSE;
}

int cmd_tab_usable_lookup( CHAR_DATA *ch, char *arg1, int trust );

static void interpret_body( CHAR_DATA *ch, char *argument );

/*
 * Every command goes through here once: the body runs it, and for a
 * player at the outermost level (not a command one command runs for
 * another, like AT or FORCE) the play journal records what it did, what
 * the game answered and how long it took. QUIT frees the character and
 * the descriptor, so both are found again before anything is read.
 */
void interpret( CHAR_DATA *ch, char *argument )
{
    DESCRIPTOR_DATA *d, *scan;
    struct timeval t0, t1;
    int out_before = 0, pos, hp_pct;
    bool fighting, still = false;
    long ms;

    if ( interp_depth > 0 || ch == NULL || IS_NPC(ch) )
    {
        interp_depth++;
        interpret_body( ch, argument );
        interp_depth--;
        return;
    }

    d = ch->desc;
    if ( d != NULL )
        out_before = d->outtop;
    pos = ch->position;
    hp_pct = pool_percent( ch->hit, ch->max_hit );
    fighting = ch->fighting != NULL;
    play_begun = false;
    gettimeofday( &t0, NULL );

    interp_depth = 1;
    interpret_body( ch, argument );
    interp_depth = 0;

    if ( !play_begun )
        return;
    play_begun = false;
    gettimeofday( &t1, NULL );
    ms = ( t1.tv_sec - t0.tv_sec ) * 1000L + ( t1.tv_usec - t0.tv_usec ) / 1000L;
    for ( scan = descriptor_list; scan != NULL; scan = scan->next )
        if ( scan == d && scan->character == ch )
            still = true;
    if ( !still || d == NULL || d->outtop < out_before )
    {
        /* Gone (QUIT) or link lost: what it did is in the session line. */
        playlog_end( still ? ch : NULL, play_cmd_name, play_shown, play_secret,
                     play_refused, NULL, 0, ms, pos, hp_pct, fighting );
        return;
    }
    playlog_end( ch, play_cmd_name, play_shown, play_secret, play_refused,
                 d->outbuf + out_before, d->outtop - out_before,
                 ms, pos, hp_pct, fighting );
    /* Only a word the game does not know counts toward the HELP hint, not
       a known command refused for the position (review, 2026-11-13:
       NORTH twice while asleep said "When a word does not work..."). */
    if ( !play_refused )
        tutorial_command( ch, play_cmd_name );  /* what they already use */
    else if ( play_cmd_name != NULL && !strcmp( play_cmd_name, "(unknown)" ) )
        tutorial_refused( ch );                 /* HELP, COMMANDS, the Oracle */
}

/*
 * What a charmed player will not do on their master's ORDER (review,
 * 2026-11-14). A charm lasts a few ticks; these would outlast it, speak
 * for them beyond the room, spend what they saved, or are their account's:
 * an ALIAS planted in their name ran long after (ALIAS N QUIT), STASH LINK
 * left the master a key to their stash once they linked back, NOTE and the
 * channels put words in their mouth to everyone, and the toggles turned
 * off NOSUMMON or NOLOOT without their knowing. What happens in the room
 * -- fighting, moving, GIVE, DROP, SAY, a social -- still obeys, as it
 * always has. Matched by the command's function, so every name and
 * abbreviation of one is the same answer.
 */
static const char * const order_refused_names[] =
{
    /* the account and its settings */
    "alias", "unalias", "password", "delete", "delet", "remort", "quit",
    "description", "title", "prompt", "ignore", "nofollow", "noloot",
    "nosummon", "pkill", "wimpy", "afk", "color", "scroll", "compact",
    "brief", "autolist", "autoassist", "autoexit", "autogold", "autoloot",
    "autosac", "autosplit", "damagenumbers", "swedish", "beep", "sound",
    "channels", "deaf", "quiet", "tutorial", "castle",
    /* words past the room */
    "tell", "reply", "gossip", "cgos", "shout", "yell", "question",
    "music", "gtell", "note", "bug", "idea", "typo",
    /* what was saved, spent, or a choice for good */
    "stash", "withdraw", "redeem", "devote", "gain", "train", "practice",
    "join", "aquest", "gamble", "slots", "bet", "roulette", "poker",
    "combine", "accept",
    /* LEGACY RESET is once a character, and a pick is for good. */
    "legacy",
    NULL
};

/*
 * A command that goes somewhere stands a resting or sitting character up
 * first (players' logs, 2026-11-15: about twenty-five moves and flees a
 * week answered "Nah... You feel too relaxed..."). Sleeping is not
 * covered: waking takes a WAKE, and a sleep spell keeps you down. Nor is
 * a rider, whom STAND refuses, nor a fight, which is its own refusal.
 */
static bool command_stands_up( CHAR_DATA *ch, int cmd )
{
    DO_FUN *fun = cmd_table[cmd].do_fun;

    if ( ch->position != POS_RESTING && ch->position != POS_SITTING )
        return false;
    if ( ch->fighting != NULL )
        return false;
    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->mounted )
        return false;
    return fun == do_north || fun == do_east || fun == do_south
        || fun == do_west || fun == do_up || fun == do_down
        || fun == do_northeast || fun == do_northwest
        || fun == do_southeast || fun == do_southwest
        || fun == do_run || fun == do_speedwalk || fun == do_enter
        || fun == do_climb || fun == do_crawl || fun == do_jump
        || fun == do_flee;
}

bool order_refuses_command( int cmd, const char *argument )
{
    static DO_FUN *refused[sizeof(order_refused_names) / sizeof(order_refused_names[0])];
    static bool built = false;
    DO_FUN *fun;
    size_t i;

    if ( cmd < 0 )
	return false;
    if ( !built )
    {
	for ( i = 0; order_refused_names[i] != NULL; i++ )
	{
	    int c;

	    refused[i] = NULL;
	    for ( c = 0; cmd_table[c].name[0] != '\0'; c++ )
		if ( !str_cmp( cmd_table[c].name, order_refused_names[i] ) )
		{
		    refused[i] = cmd_table[c].do_fun;
		    break;
		}
	}
	built = true;
    }

    fun = cmd_table[cmd].do_fun;
    for ( i = 0; order_refused_names[i] != NULL; i++ )
	if ( refused[i] != NULL && refused[i] == fun )
	    return true;

    /* RECALL itself is a walk home; RECALL SET moves the point for good. */
    if ( fun == do_recall && argument != NULL )
    {
	while ( isspace( (unsigned char) *argument ) )
	    argument++;
	if ( *argument != '\0' )
	    return true;
    }
    return false;
}

static void interpret_body( CHAR_DATA *ch, char *argument )
{
    char command[MAX_INPUT_LENGTH];
    char logline[MAX_INPUT_LENGTH];
    bool watched;
    bool from_alias;
    bool ordered;
    char buf[MAX_INPUT_LENGTH];
    int cmd;
    int trust;
    int counter;
    bool found;
    bool full_name = false;   /* a whole skill name was typed */

    /* Read once and clear, so a command this one runs on somebody else
       (FORCE, ORDER) is not mistaken for alias output too. */
    from_alias = interp_from_alias;
    interp_from_alias = FALSE;
    ordered = interp_ordered;
    interp_ordered = FALSE;

    /*
     * Strip leading spaces.
     */
    while ( isspace(*argument) )
	argument++;
    if ( argument[0] == '\0' )
	return;

    /*
     * No hiding.
     */
    REMOVE_BIT( ch->affected_by, AFF_HIDE );

    /*
     * Implement freeze command.
     */
    if ( !IS_NPC(ch) && IS_SET(ch->act, PLR_FREEZE) )
    {
	send_to_char( "You're totally frozen!\n\r", ch );
	return;
    }

    /*
     * Implement petrify -- stone affect blocks all commands.
     */
    if ( !IS_NPC(ch) && is_affected( ch, gsn_petrify ) )
    {
        send_to_char( "You are turned to stone and cannot move!\n\r", ch );
        return;
    }

    if(ch->in_object)
    {
      send_to_char("You have been trapped, and can't do anything.\n\r",ch);
      return;
    }
    /*
     * Grab the command word.
     * Special parsing so ' can be a command,
     *   also no spaces needed after punctuation.
     */
    toc_strlcpy( logline, argument, sizeof(logline) );
    if ( !isalpha(argument[0]) && !isdigit(argument[0]) )
    {
	command[0] = argument[0];
	command[1] = '\0';
	argument++;
	while ( isspace(*argument) )
	    argument++;
    }
    else
      argument = one_argument( argument, command );

    /*
     * Check for aliases. Not for a line an alias produced: that is the
     * recursion limit (see interp_from_alias).
     */
    if ( !IS_NPC(ch) && ch->pcdata != NULL && !from_alias && !ordered )
        for (counter=0; counter<MAX_ALIASES; counter++)
        {
            char * ptr;
            ptr = ch->pcdata->alias[counter].first;
	    if (  ptr != NULL
            &&    ch->pcdata->alias[counter].second != NULL )
		if ( !str_cmp(command, ptr) )
		{
		    char parts[ALIAS_MAX_COMMANDS][MAX_INPUT_LENGTH];
		    int  count;
		    int  last;

		    count = alias_split( ch->pcdata->alias[counter].second,
					 parts, ALIAS_MAX_COMMANDS );
		    if ( count <= 0 )
		    {
			send_to_char( "That alias has no command in it.\n\r", ch );
			return;
		    }
		    if ( count > ALIAS_MAX_COMMANDS )
			count = ALIAS_MAX_COMMANDS;

		    /* Whatever was typed after the alias goes on its last
		       command, as it always went on its only one. Never a
		       trailing space when nothing was typed: commands that
		       read their whole argument rather than tokenising it
		       fail on one -- do_goto hands "4108 " to find_location,
		       is_number() says no because of the space, and an alias
		       for a room vnum reports "No place like that around." */
		    last = count - 1;
		    {
			size_t end = strlen( argument );

			while ( end > 0 && isspace((unsigned char)argument[end - 1]) )
			    end--;

			if ( end > 0 )
			{
			    /* Room for both halves whole; the cut below is the
			       one that decides (-Wformat-truncation). */
			    char joined[2 * MAX_INPUT_LENGTH + 2];

			    snprintf( joined, sizeof(joined), "%s %.*s",
				      parts[last], (int)UMIN( end, (size_t)MAX_INPUT_LENGTH ),
				      argument );
			    /* Same bound alias_split keeps, so a queued line
			       is never cut by read_from_buffer. */
			    joined[MAX_INPUT_LENGTH - 3] = '\0';
			    toc_strlcpy( parts[last], joined, MAX_INPUT_LENGTH );
			}
		    }

		    /* The rest wait in the input buffer and come back through
		       here one per pulse, each logged by its own name and
		       each paying its own lag. Linkdead (FORCE on somebody
		       with no connection) there is no buffer to wait in, and
		       only the first runs. */
		    if ( count > 1 && ch->desc != NULL
		    &&   !queue_alias_input( ch->desc, parts + 1, count - 1 ) )
			send_to_char( "Too much is already waiting to run; only "
				      "the first command of that alias ran.\n\r", ch );

		    toc_strlcpy( buf, parts[0], sizeof(buf) );
		    argument = one_argument( buf, command );
		    break;
                }
        }

    /* TESTCLOCK, in a test server only (testclock.c); no command anywhere
       else, so it is in no table and falls through to "Huh?". */
    if ( testclock_command( ch, command, argument ) )
        return;

    /*
     * Look for command in command table.
     */
    found = false;
    trust = get_trust( ch );

/* Blackbird: We now have indexed command tables
    for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
    {
	if ( command[0] == cmd_table[cmd].name[0]
	&&   !str_prefix( command, cmd_table[cmd].name )
	&&   cmd_table[cmd].level <= trust )
	{
	    found = true;
	    break;
	}
    }
*/
    {
        char *rest;

        cmd = full_name_command( ch, command, argument, trust, &rest );
        if ( cmd >= 0 )
        {
            found = true;
            full_name = true;
            argument = rest;
        }
        else if ( cmd == -2 )
            cmd = -1;
        else if ( ( cmd = whole_name_command( command, trust ) ) >= 0 )
            found = true;
        else
        {
            cmd = cmd_tab_sn_lookup(command, trust);
            /* An abbreviation leans to what this character can use
               (owner, 2026-10-30): a word that begins a skill command
               they lack goes to the next command it begins that they
               have. Somebody who has the skill gets what they always
               did, and a single letter or a whole name typed is never
               moved. */
            if ( cmd >= 0 && strlen( command ) > 1
            &&   str_cmp( command, cmd_table[cmd].name )
            &&   !command_usable( ch, cmd ) )
            {
                int lean = cmd_tab_usable_lookup( ch, command, trust );

                if ( lean >= 0 )
                    cmd = lean;
            }
        }
    }
    if (cmd != -1) found = true;

    /*
     * A word that is exactly a social's name is that social, even when
     * it is also the start of a longer command. Commands are looked up
     * first and by prefix, so POKE was taken as an abbreviation of
     * POKER and the social could never be used, and COMB would go to
     * COMBINE now that it is back. A word that is exactly a command's name is still
     * that command, so the deliberate abbreviation order -- S for
     * south and the rest -- is untouched.
     */
    if ( found && !full_name && str_cmp( command, cmd_table[cmd].name )
    &&   social_exact_index( command ) >= 0 )
    {
        found = false;
        cmd = -1;
    }

    /*
     * Log and snoop.  Guard against cmd == -1 (unknown command).
     */
    /*
     * LOG on a character is a deliberate act: somebody is watching them
     * because of a suspected bug or a suspected cheat. It should record
     * what they did, and it did close to the opposite.
     *
     * All ten directions are LOG_NEVER, so every step wrote a line with
     * nothing after the colon -- 82 of 296 lines in the first session
     * anyone watched. And an unrecognised command was not logged at all,
     * although a command the game refused is exactly what both a bug
     * hunt and a cheat hunt want to see.
     *
     * LOG_NEVER was doing two unrelated jobs: "too noisy for the global
     * log" (movement) and "must never be written down" (password,
     * resetpwd, delete). Only the second is a rule. For a watched
     * character the command is always named, and for that second kind
     * the arguments are dropped and only the name survives -- so a
     * password is still never written, but the fact that one was
     * changed is.
     */
    watched = player_is_watched( ch );

    if ( found )
    {
        /*
         * LOG_NEVER still means "keep this out of the global log", and
         * that is all it means.  Whether the *arguments* may be written
         * down is a separate question with a separate answer, and
         * reading the two off one flag made a watched character's every
         * step read "south (arguments withheld)" -- which claims
         * something was hidden where there was nothing to hide, and
         * buries the handful of lines where something really was.
         */
        bool quiet  = ( cmd_table[cmd].log == LOG_NEVER );
        int privacy = line_privacy( cmd_table[cmd].name, argument );
        bool secret = privacy == LINE_SECRET
                   || ( !IS_SET(ch->act, PLR_LOG) && privacy == LINE_PRIVATE );

        /* The play journal never holds a private or password command's
           words, watched in full or not: it is published. */
        play_note( ch, cmd_table[cmd].name,
                   privacy != LINE_PUBLIC ? cmd_table[cmd].name : logline,
                   privacy != LINE_PUBLIC, false );

        if ( watched )
        {
            /* Where it happened, too. Half of reading one of these
               afterwards is working out where the character was. */
            char where[16];

            snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Log %s [%s]: %s%s",
                ch->name,
                watch_room_tag( ch, where, sizeof(where) ),
                secret ? cmd_table[cmd].name : logline,
                secret ? " (arguments withheld)" : "" );
            log_string( log_buf );
        }

        if ( quiet )
            logline[0] = '\0';

        if ( !watched && logline[0] != '\0'
             && ( fLogAll || cmd_table[cmd].log == LOG_ALWAYS ) )
        {
            snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Log %s: %s", ch->name,
                      privacy != LINE_PUBLIC ? cmd_table[cmd].name : logline );
            log_string( log_buf );
        }

        if ( ch->desc != NULL && ch->desc->snoop_by != NULL )
        {
            write_to_buffer( ch->desc->snoop_by, "% ",    2 );
            write_to_buffer( ch->desc->snoop_by, logline, 0 );
            write_to_buffer( ch->desc->snoop_by, "\n\r",  2 );
        }
    }
    if ( !found )
    {
        /*
         * Look for command in socials table.
         *
         * The watched log used to be written before this, so every
         * social a watched character used was recorded as "(refused)
         * nod" -- four of them in the first session read back that way.
         * A log that reports working commands as failures is worse than
         * no log: the whole value of it is that somebody can trust what
         * it says. It is written after the lookup now, and says which
         * happened.
         */
        {
            bool social;

            /* A word the game does not know is written alone: a password
               typed at the wrong moment is one, and this file is public. */
            play_note( ch, "(unknown)", command, false, true );
            social = check_social( ch, command, argument );
            if ( social )
            {
                play_cmd_name = "(social)";
                play_refused = false;
            }
            else
                command_not_found_hint( ch, command, argument );

            if ( watched && logline[0] != '\0' )
            {
                char where[16];

                snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                    "Log %s [%s]: (%s) %s",
                    ch->name,
                    watch_room_tag( ch, where, sizeof(where) ),
                    social ? "social" : "refused",
                    logline );
                log_string( log_buf );
            }
        }
	return;
    }

    /*
     * Character not in position for command?
     */
    if ( ch->position < cmd_table[cmd].position && command_stands_up( ch, cmd ) )
	do_stand( ch, "" );
    if ( ch->position < cmd_table[cmd].position )
    {
	play_refused = true;
	/* The journal's outcome column: a known command refused for the
	   position, not an unknown word (2026-11-04: SOUTH in a fight read
	   "refusal:unknown-command"). */
	playlog_result( ch, "refusal", "position" );
	switch( ch->position )
	{
	case POS_DEAD:
	    send_to_char( "Lie still; you are DEAD.\n\r", ch );
	    break;

	case POS_MORTAL:
	case POS_INCAP:
	    send_to_char( "You are hurt far too bad for that.\n\r", ch );
	    break;

	case POS_STUNNED:
	    send_to_char( "You are too stunned to do that.\n\r", ch );
	    break;

	case POS_SLEEPING:
	    send_to_char( "In your dreams, or what?  (Type WAKE to wake up.)\n\r", ch );
	    achievement_record_event( ch, ACHIEVEMENT_EVENT_SLEEPWALK, true );
	    break;

	case POS_RESTING:
	    send_to_char( "Nah... You feel too relaxed...\n\r", ch);
	    break;

	case POS_SITTING:
	    send_to_char( "Better stand up first.\n\r",ch);
	    break;

	case POS_FIGHTING:
	    send_to_char( "No way!  You are still fighting!  FLEE to break away.\n\r", ch);
	    break;

	}
	return;
    }

    /*
     * A charmed player ORDERed: only what a charm can reach.
     */
    if ( ordered && !IS_NPC(ch) && order_refuses_command( cmd, argument ) )
    {
	play_refused = true;
	playlog_result( ch, "refusal", "ordered" );
	send_to_char( "Even charmed, some things are yours alone; you do not obey.\n\r", ch );
	if ( ch->master != NULL && ch->master->in_room == ch->in_room )
	    act( "$n will not do that, however charmed.", ch, NULL, ch->master, TO_VICT );
	return;
    }

    /* Behind a bulwark, no offensive skill (abilities_round.c). */
    if ( bulwark_refuses( ch, cmd_table[cmd].do_fun ) )
    {
	play_refused = true;
	playlog_result( ch, "refusal", "bulwark" );
	return;
    }

    /* Sealed in a Frozen Tomb: nothing that needs a body (abilities_hero.c). */
    if ( tomb_refuses( ch, cmd_table[cmd].position ) )
    {
	play_refused = true;
	playlog_result( ch, "refusal", "frozen tomb" );
	return;
    }

    /*
     * Check spec proc
     */
    if (check_specials(ch, cmd_table[cmd].do_fun, argument))
	return;

    /* Not from the website: what would hand the stand-in's connection to
       another body or end a character (web_command_refuses, comm.c). */
    if ( web_command_refuses( ch, cmd_table[cmd].do_fun ) )
    {
        send_to_char( "That command cannot be used from the website.\n\r", ch );
        return;
    }

    /*
     * Dispatch the command, past the rest of its own name if typed.
     */
    if ( !full_name )
        argument = skip_full_name_rest( cmd_table[cmd].name, argument );
    (*cmd_table[cmd].do_fun) ( ch, argument );

/*    }  */
    tail_chain( );
    return;
}

int cmd_tab_sn_lookup(char *arg1, int trust) {
int len;
int index1, index2;
char index_char1,index_char2;
CMD_LIST *cmd_list_elem;

  len = (int)(strlen(arg1));
  if (len <= 0) return -1;

  if (len == 1)
  {
    index_char1 = LOWER(arg1[0]);
    if (isalpha(index_char1))
    {
      index1 = (int) (index_char1 - 'a');
      if (cmd_table_index[index1] == NULL) return -1;
      if ((cmd_table_index[index1] -> def_command != NULL) &&
          (cmd_table[cmd_table_index[index1] -> def_command -> cmd_tab_sn].level <= trust))
      {
         cmd_table_index[index1] -> def_command -> called += 1;
         return cmd_table_index[index1] -> def_command -> cmd_tab_sn;
      }
      return -1;
    }
    else
    {
      index1 = CMDTABLE_FIRST_HASH-1;
      index_char2 = arg1[0];
      index2 = index_char2 % CMDTABLE_SECOND_HASH;
      if (cmd_table_index[index1] == NULL) return -1;
      if (cmd_table_index[index1] -> command_ind[index2] == NULL) return -1;
      for (cmd_list_elem = cmd_table_index[index1] -> command_ind[index2];
           cmd_list_elem != NULL;
           cmd_list_elem = cmd_list_elem -> next)
      {
       if ((!str_prefix( arg1, cmd_list_elem -> command_name)) &&
           (cmd_table[cmd_list_elem -> cmd_tab_sn].level <= trust))
       {
          cmd_list_elem -> called += 1;
          return cmd_list_elem -> cmd_tab_sn;
       } /* IF */
      } /* FOR */
      return -1;
    } /* ELSE */
    return -1;
  } /* END LEN == 1 */
  else {
    /* LEN > 1 */
    if (!isalpha(arg1[0])) return -1;
    if (!isalpha(arg1[1])) return -1;
    index_char1 = LOWER(arg1[0]);
    index1 = (int) (index_char1 - 'a');
    index_char2 = LOWER(arg1[1]);
    index2 = index_char2 % CMDTABLE_SECOND_HASH;
    if (cmd_table_index[index1] == NULL) return -1;
    if (cmd_table_index[index1] -> command_ind[index2] == NULL) return -1;
    for (cmd_list_elem = cmd_table_index[index1] -> command_ind[index2];
         cmd_list_elem != NULL;
         cmd_list_elem = cmd_list_elem -> next) {
       if ((!str_prefix( arg1, cmd_list_elem -> command_name)) &&
           (cmd_table[cmd_list_elem -> cmd_tab_sn].level <= trust)) {
          cmd_list_elem -> called += 1;
          return cmd_list_elem -> cmd_tab_sn;
       } /* IF */
    } /* FOR */
    return -1;
  } /* ELSE */
  return -1;
}


/* cmd_tab_sn_lookup's walk for a word of two or more letters, taking the
   first command the word begins that this character can use and that
   is not one an abbreviation should never lean to; -1 when there is
   none. Counts nothing. */
int cmd_tab_usable_lookup( CHAR_DATA *ch, char *arg1, int trust )
{
    CMD_LIST *elem;
    int index1, index2;

    if ( strlen( arg1 ) < 2 || !isalpha( (unsigned char) arg1[0] )
    ||   !isalpha( (unsigned char) arg1[1] ) )
        return -1;
    index1 = (int) ( LOWER(arg1[0]) - 'a' );
    index2 = LOWER(arg1[1]) % CMDTABLE_SECOND_HASH;
    if ( cmd_table_index[index1] == NULL
    ||   cmd_table_index[index1]->command_ind[index2] == NULL )
        return -1;
    for ( elem = cmd_table_index[index1]->command_ind[index2]; elem != NULL;
          elem = elem->next )
        if ( !str_prefix( arg1, elem->command_name )
        &&   cmd_table[elem->cmd_tab_sn].level <= trust
        &&   !command_lean_refused( elem->cmd_tab_sn )
        &&   command_usable( ch, elem->cmd_tab_sn ) )
            return elem->cmd_tab_sn;
    return -1;
}


int social_tab_sn_lookup(char *arg1, int trust) {
    UNUSED_PARAM(trust);
    int len;
int index1, index2;
char index_char1,index_char2;
SOCIAL_LIST *social_list_elem;

  len = (int)(strlen(arg1));
  if (len <= 0) return -1;

  if (len == 1)
  {
    index_char1 = LOWER(arg1[0]);
    if (isalpha(index_char1))
    {
      index1 = (int) (index_char1 - 'a');
      if (social_table_index[index1] == NULL) return -1;
      if (social_table_index[index1] -> def_command != NULL)
      {
         social_table_index[index1] -> def_command -> called += 1;
         return social_table_index[index1] -> def_command -> social_tab_sn;
      }
      return -1;
    }
    else
    {
      index1 = SOCIALTABLE_FIRST_HASH-1;
      index_char2 = arg1[0];
      index2 = index_char2 % SOCIALTABLE_SECOND_HASH;
      if (social_table_index[index1] == NULL) return -1;
      if (social_table_index[index1] -> command_ind[index2] == NULL) return -1;
      for (social_list_elem = social_table_index[index1] -> command_ind[index2];
           social_list_elem != NULL;
           social_list_elem = social_list_elem -> next)
      {
       if (!str_prefix( arg1, social_list_elem -> command_name))
       {
          social_list_elem -> called += 1;
          return social_list_elem -> social_tab_sn;
       } /* IF */
      } /* FOR */
      return -1;
    } /* ELSE */
    return -1;
  } /* END LEN == 1 */
  else {
    /* LEN > 1 */
    if (!isalpha(arg1[1])) return -1;
    index_char1 = LOWER(arg1[0]);
    index1 = (int) (index_char1 - 'a');
    index_char2 = LOWER(arg1[1]);
    index2 = index_char2 % SOCIALTABLE_SECOND_HASH;
    if (social_table_index[index1] == NULL) return -1;
    if (social_table_index[index1] -> command_ind[index2] == NULL) return -1;
    for (social_list_elem = social_table_index[index1] -> command_ind[index2];
         social_list_elem != NULL;
         social_list_elem = social_list_elem -> next) {
       if (!str_prefix( arg1, social_list_elem -> command_name)) {
          social_list_elem -> called += 1;
          return social_list_elem -> social_tab_sn;
       } /* IF */
    } /* FOR */
    return -1;
  } /* ELSE */
  return -1;
}

void fill_comm_table_index(void) {
CMD_SECOND_CHAR *cmd_sec_char = NULL;
CMD_LIST        *cmd_list_elem = NULL;
CMD_LIST        *free_spot = NULL;

int i,j,k;
int index_char;
int index_char2;
char buf[1000];

/* New function by Blackbird, initialize first the index table */
  for (i = 0; i < CMDTABLE_FIRST_HASH; i++) {
     cmd_sec_char = alloc_perm( sizeof(*cmd_sec_char));
     for (j=0;j < CMDTABLE_SECOND_HASH; j++) cmd_sec_char -> command_ind[j] = NULL;
     cmd_sec_char -> def_command = NULL;
     if (i < CMDTABLE_FIRST_HASH - 1)
        cmd_sec_char -> ind_char = (char)('a' + i);
     else
        cmd_sec_char -> ind_char = '?';
     cmd_table_index[i] = cmd_sec_char;
  }
 /* log_string(" INIT OK ");*/
/* Loop through the cmd_table and build the index */
  for ( i = 0; cmd_table[i].name[0] != '\0'; i++ ) {

    index_char = LOWER(cmd_table[i].name[0]);
    if (isalpha(index_char)) {
      j = (int) (index_char - 'a');
       if ((j < 0) || (j > CMDTABLE_FIRST_HASH - 1)) {
          snprintf(buf, sizeof(buf), "Building index on command_table\n"
                      "Oops, a logic error occurred for command: %s\n",
                  cmd_table[i].name);
          bug(" INITIALIZE COMMAND TABLE, INDEX OUT OF RANGE %d", j);
          continue;
       }
      cmd_list_elem = alloc_perm( sizeof(*cmd_list_elem) );
      cmd_list_elem -> next = NULL;
      cmd_list_elem -> command_name = str_dup(cmd_table[i].name);
      cmd_list_elem -> called       = 0;
      cmd_list_elem -> cmd_tab_sn   = i;
      /* Deal with 1 letter commands... not yet used, but anyway.. */

      if (cmd_table[i].name[1] == '\0') {
        cmd_table_index[j] -> def_command = cmd_list_elem;
      }
      else {
        index_char2 = cmd_table[i].name[1];
        index_char2 = LOWER(index_char2);
        k = ((int) index_char2) % CMDTABLE_SECOND_HASH;
        if (cmd_table_index[j] -> command_ind[k] == NULL) {
          cmd_table_index[j] -> command_ind[k] = cmd_list_elem;
          /* We could have had a one-letter command */
          if (cmd_table_index[j] -> def_command == NULL)
             cmd_table_index[j] -> def_command = cmd_list_elem;
        }
        else {
          free_spot = cmd_table_index[j] -> command_ind[k];
          if (free_spot -> next != NULL) {
             while (free_spot -> next != NULL) {
                free_spot = free_spot -> next;
             }
          }
          free_spot -> next = cmd_list_elem;
        }
      }
    }
    else {
        /* Deal with characters unlike 'a' .. 'z' */
        index_char2 = cmd_table[i].name[0];
        k = ((int) index_char2) % CMDTABLE_SECOND_HASH;
        cmd_list_elem = alloc_perm( sizeof(*cmd_list_elem) );
        cmd_list_elem -> next = NULL;
        cmd_list_elem -> command_name = str_dup(cmd_table[i].name);
        cmd_list_elem -> called       = 0;
        cmd_list_elem -> cmd_tab_sn   = i;
        if (cmd_table_index[CMDTABLE_FIRST_HASH-1] -> command_ind[k] == NULL) {
          cmd_table_index[CMDTABLE_FIRST_HASH-1] -> command_ind[k] = cmd_list_elem;
        }
        else {
          free_spot = cmd_table_index[CMDTABLE_FIRST_HASH-1] -> command_ind[k];
          if (free_spot -> next != NULL) {
             while (free_spot -> next != NULL) free_spot = free_spot -> next;
          }
          free_spot -> next = cmd_list_elem;
        }
    } /* IF */

  } /* FOR */
} /* FILL_COMM_TABLE_INDEX */


void fill_social_table_index(void) {
SOCIAL_SECOND_CHAR *social_sec_char = NULL;
SOCIAL_LIST        *social_list_elem = NULL;
SOCIAL_LIST        *free_spot = NULL;

int i,j,k;
int index_char;
int index_char2;
char buf[1000];

/* New function by Blackbird, initialize first the index table */
  for (i = 0; i < SOCIALTABLE_FIRST_HASH; i++) {
     social_sec_char = alloc_perm( sizeof(*social_sec_char));
     for (j=0;j < SOCIALTABLE_SECOND_HASH; j++) social_sec_char -> command_ind[j] = NULL;
     social_sec_char -> def_command = NULL;
     if (i < SOCIALTABLE_FIRST_HASH - 1)
        social_sec_char -> ind_char = (char)('a' + i);
     else
        social_sec_char -> ind_char = '?';
     social_table_index[i] = social_sec_char;
  }
  log_string(" INIT OK ");


/* Loop through the social_table and build the index */
  for ( i = 0; social_table[i].name[0] != '\0'; i++ ) {

    index_char = LOWER(social_table[i].name[0]);
    if (isalpha(index_char)) {
      j = (int) (index_char - 'a');
       if ((j < 0) || (j > SOCIALTABLE_FIRST_HASH - 1)) {
          snprintf(buf, sizeof(buf), "Building index on social_table\n"
                      "Oops, a logic error occurred for command: %.200s\n",
                  social_table[i].name);
          bug(" INITIALIZE SOCIAL TABLE, INDEX OUT OF RANGE %d", j);
          continue;
       }
      social_list_elem = alloc_perm( sizeof(*social_list_elem) );
      social_list_elem -> next = NULL;
      social_list_elem -> command_name    = str_dup(social_table[i].name);
      social_list_elem -> called          = 0;
      social_list_elem -> social_tab_sn   = i;
      /* Deal with 1 letter commands... not yet used, but anyway.. */

      if (social_table[i].name[1] == '\0') {
        social_table_index[j] -> def_command = social_list_elem;
      }
      else {
        index_char2 = social_table[i].name[1];
        index_char2 = LOWER(index_char2);
        k = ((int) index_char2) % SOCIALTABLE_SECOND_HASH;
        if (social_table_index[j] -> command_ind[k] == NULL) {
          social_table_index[j] -> command_ind[k] = social_list_elem;
          /* We could have had a one-letter command */
          if (social_table_index[j] -> def_command == NULL)
             social_table_index[j] -> def_command = social_list_elem;
        }
        else {
          free_spot = social_table_index[j] -> command_ind[k];
          if (free_spot -> next != NULL) {
             while (free_spot -> next != NULL) {
                free_spot = free_spot -> next;
             }
          }
          free_spot -> next = social_list_elem;
        }
      }
    }
    else {
        /* Deal with characters unlike 'a' .. 'z' */
        index_char2 = social_table[i].name[0];
        k = ((int) index_char2) % SOCIALTABLE_SECOND_HASH;
        social_list_elem = alloc_perm( sizeof(*social_list_elem) );
        social_list_elem -> next = NULL;
        social_list_elem -> command_name = str_dup(social_table[i].name);
        social_list_elem -> called       = 0;
        social_list_elem -> social_tab_sn   = i;
        if (social_table_index[SOCIALTABLE_FIRST_HASH-1] -> command_ind[k] == NULL) {
          social_table_index[SOCIALTABLE_FIRST_HASH-1] -> command_ind[k] = social_list_elem;
        }
        else {
          free_spot = social_table_index[SOCIALTABLE_FIRST_HASH-1] -> command_ind[k];
          if (free_spot -> next != NULL) {
             while (free_spot -> next != NULL) free_spot = free_spot -> next;
          }
          free_spot -> next = social_list_elem;
        }
    } /* IF */

  } /* FOR */
} /* FILL_SOCIAL_TABLE_INDEX */




bool check_social( CHAR_DATA *ch, char *command, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *victim;
    int cmd;
    bool found;

    found  = false;


    if (command[0] == '\0') return false;
    if (!(((command[0] >= 'a') && (command[0] <= 'z')) ||
         ((command[0] >= 'A') && (command[0] <= 'Z'))))
      return false;

    cmd = social_tab_sn_lookup(command, 0);

    /* The indexed lookup returns the first social the word is a prefix
       of; an exact name has to beat it, or a social that is the start
       of another one could be reached only by luck of list order. */
    {
        int exact = social_exact_index( command );

        if ( exact >= 0 )
            cmd = exact;
    }

    if (cmd >= 0) found = true;


    if ( !found )
	return false;

    if ( !IS_NPC(ch) && COMM_BARRED(ch, COMM_NOEMOTE) )
    {
	send_to_char( "You are anti-social!\n\r", ch );
	return true;
    }

    switch ( ch->position )
    {
    case POS_DEAD:
	send_to_char( "Lie still; you are DEAD.\n\r", ch );
	return true;

    case POS_INCAP:
    case POS_MORTAL:
	send_to_char( "You are hurt far too bad for that.\n\r", ch );
	return true;

    case POS_STUNNED:
	send_to_char( "You are too stunned to do that.\n\r", ch );
	return true;

    case POS_SLEEPING:
	/*
	 * I just know this is the path to a 12" 'if' statement.  :(
	 * But two players asked for it already!  -- Furey
	 */
	if ( !str_cmp( social_table[cmd].name, "snore" ) )
	    break;
	send_to_char( "In your dreams, or what?\n\r", ch );
	return true;

    }

    one_argument( argument, arg );
    victim = NULL;
    if ( arg[0] == '\0' )
    {
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].others_no_arg);
        act( buf, ch, NULL, victim, TO_ROOM    );
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].char_no_arg);
        act( buf,   ch, NULL, victim, TO_CHAR    );
    }
    else if ( ( victim = get_char_room( ch, arg ) ) == NULL )
    {
	send_to_char( "They aren't here.\n\r", ch );
    }
    else if ( victim == ch )
    {
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].others_auto);
        act( buf,   ch, NULL, victim, TO_ROOM    );
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].char_auto);
        act( buf, ch, NULL, victim, TO_CHAR    );
    }
    else
    {
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].others_found);
        act( buf, ch, NULL, victim, TO_NOTVICT );
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].char_found);
        act( buf, ch, NULL, victim, TO_CHAR    );
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].vict_found);
        act( buf, ch, NULL, victim, TO_VICT    );

	if ( !IS_NPC(ch) && IS_NPC(victim)
	&&   !IS_AFFECTED(victim, AFF_CHARM)
	&&   IS_AWAKE(victim)
	&&   victim->desc == NULL)
	{
	    switch ( number_bits( 4 ) )
	    {
	    case 0:

	    case 1: case 2: case 3: case 4:
	    case 5: case 6: case 7: case 8:
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].others_found);
                act( buf,    victim, NULL, ch, TO_NOTVICT );
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].char_found);
                act( buf,    victim, NULL, ch, TO_CHAR    );
        snprintf(buf, sizeof(buf), "\x02\x08%s\x02\x01",social_table[cmd].vict_found);
                act( buf,    victim, NULL, ch, TO_VICT    );
		break;

	    case 9: case 10: case 11: case 12:
		act( "$n slaps $N.",  victim, NULL, ch, TO_NOTVICT );
		act( "You slap $N.",  victim, NULL, ch, TO_CHAR    );
		act( "$n slaps you.", victim, NULL, ch, TO_VICT    );
		break;
	    }
	}
    }

    return true;
}



/*
 * Return true if an argument is completely numeric.
 */
bool is_number ( const char *arg )
{

    if ( *arg == '\0' )
        return false;

    if ( *arg == '+' || *arg == '-' )
        arg++;

    for ( ; *arg != '\0'; arg++ )
    {
        if ( !isdigit( *arg ) )
            return false;
    }

    return true;
}



/*
 * Given a string like 14.foo, return 14 and 'foo'
 */
int number_argument( char *argument, char *arg )
{
    char *pdot;
    int number;

    for ( pdot = argument; *pdot != '\0'; pdot++ )
    {
	if ( *pdot == '.' )
	{
	    *pdot = '\0';
	    /* A count that is not a whole number finds nothing, as atoi's
	       0 did; "5abc.sword" is no longer the fifth sword. */
	    if ( !parse_int( argument, INT_MIN, INT_MAX, &number ) )
	        number = 0;
	    *pdot = '.';
              toc_strlcpy( arg, pdot+1, MAX_INPUT_LENGTH );
              return number;
          }
      }

    toc_strlcpy( arg, argument, MAX_INPUT_LENGTH );
    return 1;
}



/*
 * Pick off one argument from a string and return the rest.
 * Understands quotes.
 *
 * The rest is a pointer into the caller's own string, so one_argument
 * hands back the same pointer it was given, advanced; one_argument_const
 * is the walk itself, for a caller holding a const string (no cast is
 * needed either way -- -Wcast-qual, AGENTS.md "Strict Warnings").
 */
char *one_argument( char *argument, char *arg_first )
{
    return argument + ( one_argument_const( argument, arg_first ) - argument );
}

const char *one_argument_const( const char *argument, char *arg_first )
{
    char cEnd;

    while ( isspace(*argument) )
	argument++;

    cEnd = ' ';
    if ( *argument == '\'' || *argument == '"' )
	cEnd = *argument++;

    while ( *argument != '\0' )
    {
	if ( *argument == cEnd )
	{
	    argument++;
	    break;
	}
	*arg_first = LOWER(*argument);
	arg_first++;
	argument++;
    }
    *arg_first = '\0';

    while ( isspace(*argument) )
	argument++;

    return argument;
}

/*
 * one_argument with the case left alone.
 *
 * one_argument lowercases what it copies, which is right for a keyword and
 * wrong for a password: crypt(3) is case sensitive, so a character created
 * with a capital in their password could never hand it back to a command
 * that split the line this way. do_password, do_pkill and do_remort each
 * needed this; two of them open-coded it and the third did not notice.
 */
char *one_argument_case( char *argument, char *arg_first )
{
    char cEnd;

    while ( isspace(*argument) )
	argument++;

    cEnd = ' ';
    if ( *argument == '\'' || *argument == '"' )
	cEnd = *argument++;

    while ( *argument != '\0' )
    {
	if ( *argument == cEnd )
	{
	    argument++;
	    break;
	}
	*arg_first = *argument;
	arg_first++;
	argument++;
    }
    *arg_first = '\0';

    while ( isspace(*argument) )
	argument++;

    return argument;
}

/*
 * Contributed by Alander.
 */
void do_commands( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    char buf[MAX_STRING_LENGTH];
    int cmd;
    int col;

    col = 0;
    for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
    {
        if ( cmd_table[cmd].level <  LEVEL_HERO
        &&   cmd_table[cmd].level <= get_trust( ch )
	&&   cmd_table[cmd].show)
	{
            snprintf( buf, sizeof(buf), "%-13s", cmd_table[cmd].name );
            send_to_char( buf, ch );
            if ( ++col % 6 == 0 )
                send_to_char( "\n\r", ch );
	}
    }

    if ( col % 6 != 0 )
	send_to_char( "\n\r", ch );
    return;
}

/*
 * Order two cmd_table entries by name, for wizhelp.
 */
static int wizhelp_compare( const void *lhs, const void *rhs )
{
    int left  = *(const int *) lhs;
    int right = *(const int *) rhs;

    return strcmp( cmd_table[left].name, cmd_table[right].name );
}

/*
 * The staff commands this character may use, in alphabetical order.
 *
 * This used to print straight out of the table, and the table hoists a
 * handful of entries to the front so they win prefix matching -- `goto',
 * `iportal', `sockets' and friends.  The listing therefore opened with
 * those and nothing was where you would look for it, which is why `smash'
 * and `iportal' both read as missing when they had been there all along.
 * Sorting is the fix; the LEVEL_HERO floor stays, because the couple of
 * hundred mortal commands are not what anyone opens wizhelp for.
 */
#define WIZHELP_MAX_CMDS 1024

void do_wizhelp( CHAR_DATA *ch, char *argument )
{
    UNUSED_PARAM(argument);
    char buf[MAX_STRING_LENGTH];
    int order[WIZHELP_MAX_CMDS];
    int count = 0;
    int cmd;
    int col;

    for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
    {
	if ( cmd_table[cmd].level >= LEVEL_HERO
	&&   cmd_table[cmd].level <= get_trust( ch )
	&&   cmd_table[cmd].show
	&&   count < WIZHELP_MAX_CMDS )
	    order[count++] = cmd;
    }

    if ( count == 0 )
    {
	send_to_char( "You have no commands available.\n\r", ch );
	return;
    }

    qsort( order, (size_t) count, sizeof(order[0]), wizhelp_compare );

    snprintf( buf, sizeof(buf), "%d staff commands available to you:\n\r", count );
    send_to_char( buf, ch );

    col = 0;
    for ( cmd = 0; cmd < count; cmd++ )
    {
	snprintf( buf, sizeof(buf), "[%2d] %-14s",
		  cmd_table[order[cmd]].level, cmd_table[order[cmd]].name );
	send_to_char( buf, ch );
	if ( ++col % 4 == 0 )
	    send_to_char( "\n\r", ch );
    }

    if ( col % 4 != 0 )
	send_to_char( "\n\r", ch );
    return;
}
