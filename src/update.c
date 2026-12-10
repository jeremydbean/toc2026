
/*************************************************************************
 * SEGROMv1 was written and concieved by Eclipse<Eclipse@bud.indirect.com *
 * Soulcrusher <soul@pcix.com> and Gravestone <bones@voicenet.com> all    *
 * rights are reserved.  This is based on the original work of the DIKU   *
 * MERC coding team and Russ Taylor for the ROM2.3 code base.             *
 **************************************************************************/


/* fork, execl, waitpid and sysconf for the backups, which run beside the
   game; both builds see them only with these, defined before any header. */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
/* macOS hides flock() and LOCK_EX/LOCK_NB (sys/file.h) under
   _POSIX_C_SOURCE unless asked for its full set; the backups' lock is an
   flock, held by the shell and everything it starts. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif

#if defined(macintosh)
#include <types.h>
#else
#include <sys/types.h>
#include <sys/stat.h>
#endif
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/file.h>
#include <fcntl.h>
#include "merc.h"
#include "numparse.h"
#include "interp.h"
#include "testclock.h"
#include "dungeon.h"
#include "dungeon_events.h"     /* dungeon events: patrols, the runner, timers */
#include "dungeon.h"
#include "dungeon_autotune.h"
#pragma GCC diagnostic ignored "-Wmissing-braces"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wdangling-else"
#pragma GCC diagnostic ignored "-Waddress"

/* command procedures needed */
DECLARE_DO_FUN(do_quit		);
DECLARE_DO_FUN(do_backstab	);
DECLARE_DO_FUN(do_aggrostab	);
DECLARE_DO_FUN(do_say		);
DECLARE_DO_FUN(do_look		);
DECLARE_DO_FUN(do_run		);
DECLARE_DO_FUN(do_shout		);
DECLARE_DO_FUN(do_remove	);
DECLARE_DO_FUN(do_sleep		);
DECLARE_DO_FUN(do_recall	);
DECLARE_DO_FUN(do_music		);
DECLARE_DO_FUN(do_switch        );
DECLARE_DO_FUN(do_return        );
DECLARE_DO_FUN(do_lycanthropy   );
DECLARE_DO_FUN(do_drop          );

/* Added for the backup command 12/17/97 Ricochet */
long backup;
long dailybackup;

/*
 * Local functions.
 */
int	hit_gain	   args( ( CHAR_DATA *ch ) );
int	mana_gain	   args( ( CHAR_DATA *ch ) );
int	move_gain	   args( ( CHAR_DATA *ch ) );
void	mobile_update	   args( ( void ) );
void	weather_update	   args( ( void ) );
void	char_update	   args( ( void ) );
void	obj_update	   args( ( void ) );
void	aggr_update	   args( ( void ) );
void    room_update 	   args( ( void ) );
void	hate_update	   args( ( void ) );
void    hunting_update     args( ( void ) );
void    component_update   args( ( void ) );
void    room_aff_update    args( ( void ) );
void	dtrap_update	   args( ( void ) );
void	sanity_check	   args( ( void ) );
void	quest_update	   args( ( void ) );
void    do_backup          args( ( void ) );
void    do_dailybackup     args( ( void ) );
void    btick_update    args( ( void ) );
void	save_pkills	args( ( void ) );
static bool backup_ensure_dir args( ( const char *path ) );

extern  AREA_DATA *		area_first;
extern  AREA_DATA *		area_last;



const  WERE_FORM  were_types [] =
{
  /*
     name, str, dex, con, int, wis, hp, tohit, todam, can_carry,
     factor, mob_vnum, obj, were_type
  */

  {
    NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0
  },

  {
     "were_bat", 2, 5, 2, 3, 3, 8, 0 , 0, 2,
      3, 60, 0, 1
  },
  {
     "were_rat", 3, 3, 3, 3, 3, 10, 0, 0, 2,
      4, 61, 0, 2
  },
  {
     "were_boar", 3, 2, 3, 3, 3, 12, 0, 0, 2,
      5, 62, 0, 3
  },
  {
     "were_tiger", 4, 4, 3, 4, 4, 14, 0, 0, 3,
      6, 63, 0, 4
  },
  {
     "were_bear", 5, 3, 4, 3, 3, 18, 0, 0, 3,
      7, 64, 0, 5
  },
  {
     "were_wolf", 4, 4, 4, 4, 4, 16, 0, 0, 4,
      8, 65, 0, 6
  }

};


/*
 * How thick the world's herbs and spell components lie.
 *
 * Finding one should be a small event. With around 7,800 rooms in play a
 * ceiling of forty herbs is one per two hundred rooms, which is roughly
 * "now and again" for somebody moving through an area, and the ceiling is
 * what the rot timer works against rather than a number the world is
 * always at.
 *
 * Nothing is scattered while nobody is playing. The old behaviour piled
 * components up through the quiet hours so that the first person on in
 * the morning walked into a world carpeted with them; now the world
 * drains while it is empty and starts filling again when somebody is
 * there to find any of it.
 */
struct component_type
{
  int herb;
  int component;
};

const struct component_type component_table [] =
{
   {34, 54},
   {35, 55},
   {36, 56},
   {37, 57},
   {38, 58},
   {39, 59},
   {40, 60},
   {41, 61},
   {42, 62},
   {43, 63},
   {44, 64},
   {45, 65},
   {46, 66},
   {47, 67},
   {48, 68},
   {49, 69},
   {50, 70},
   {51, 71},
   {52, 72},
   {53, 73},
   {0, 76},
   {0, 77},
   {0, 78},
   {0, 79},
   {0, 80},
   {0, 81},
   {0, 82},
   {0, 83},
   {0, 84},
   {0, 85},
   {0, 86},
   {0, 87},
   {0, 88}
};


/* used for saving */

int	save_number = 0;


static bool backup_ensure_dir( const char *path )
{
    struct stat st;

    if ( mkdir( path, 0755 ) == 0 )
        return true;

    if ( errno != EEXIST )
        return false;

    if ( stat( path, &st ) != 0 )
        return false;

    return S_ISDIR( st.st_mode );
}


/*
 * The player backups run beside the game, never inside it (2026-11-08).
 * They were system() calls on the game loop: tar and gzip of all of
 * player/ every four hours, and both backups at once at every boot, held
 * every connection still for a quarter second and then 0.6 seconds, and
 * the play journal's stall rows blamed whatever phase had last begun
 * (disaster_update, room_update). The archive is now made by a detached
 * shell, twice forked so it is never the game's to reap, every descriptor
 * past stderr closed so no client socket or listener outlives its close
 * in a tar, and niced. The shell writes "complete" or the failure to
 * toc.log in its format.
 *
 * And a failed archive never costs the last good one (review, 2026-11-09:
 * tar wrote the day's name in place, so a tar that failed part way had
 * already destroyed that morning's archive, and two jobs could write one
 * name at once). Each job:
 *   - holds an flock(2) on BACKUP_DIR/.backup.flock, taken by the forked
 *     worker before it runs the shell and kept by the shell and everything
 *     it starts. Boot starts both jobs at once, so the second waits its
 *     turn. The kernel lets go when the job ends, however it ends, so
 *     there is no stale lock to judge and nothing for one job to delete
 *     of another's (review, 2026-11-09: the directory lock it replaces
 *     was taken over by two jobs that both saw the same dead owner, and
 *     the second deleted the first's live lock);
 *   - removes only temporary archives whose writer is gone, read from the
 *     pid in their name, and a directory lock an older build left whose
 *     owner is gone;
 *   - writes .<name>.tar.gz.tmp.<pid>, accepts it only when tar ended 0
 *     or 1 (GNU tar's "a file changed as we read it": the game saved
 *     somebody, and the archive is still whole), it is not empty, gzip -t
 *     passes and tar can list every member, and then renames it over the
 *     name -- the old archive stands until the new one is proven;
 *   - on any failure, a signal included, removes its own temporary file
 *     and then says the previous archive was kept -- in that order, so a
 *     reader of the line never finds the temporary still there (CI,
 *     2026-11-22: the EXIT trap removed it just after the line).
 * And room is the job's own business, before it writes (review,
 * 2026-11-23: archives older than 30 days were expired only after a new
 * one succeeded, so a backup failing for want of room freed nothing and
 * failed again, and nothing looked at the disk first):
 *   - expiry runs first, on its own: archives past the newest
 *     TOC_BACKUP_KEEP (6) and older than TOC_BACKUP_DAYS (30) go, then the
 *     oldest past those six while all of them hold more than
 *     TOC_BACKUP_BUDGET_MB (4096). The newest six are never touched, and
 *     every name there is an archive already proven (the rename is last);
 *   - then the room: twice the newest archive plus TOC_BACKUP_RESERVE_MB
 *     (1024) free and TOC_BACKUP_RESERVE_INODES (20000) inodes, or older
 *     archives past the six go oldest first until there is; without it no
 *     archive is started, the BUG line says what was free, and staff hear
 *     it on WIZINFO through the queue (never ANNOUNCE). A failed archive
 *     is told to staff the same way. Nothing in player/ is ever touched.
 * The script is fixed text; its date format, message, caller and lock
 * state come in as $1..$4, so nothing in it is built by snprintf, and the
 * limits from the game's environment.
 */
#define BACKUP_LOCK_FILE BACKUP_DIR ".backup.flock"
#define BACKUP_LOCK_WAIT 3600     /* seconds a job waits for its turn */

static const char backup_script[] =
    "dir=" BACKUP_DIR "\n"
    "name=$(date \"+$1\")\n"
    "final=\"$dir$name.tar.gz\"\n"
    "say() { printf '%s :: %s\\n' \"$(date '+%a %b %e %T %Y')\" \"$1\" >> ../log/toc.log; }\n"
    "staff() {\n"
    "  [ -w webadmin.queue ] || return 0\n"
    "  command -v python3 >/dev/null 2>&1 || return 0\n"
    "  python3 -c 'import fcntl, sys\n"
    "with open(sys.argv[1], \"a\", encoding=\"ascii\", errors=\"replace\") as f:\n"
    "    fcntl.lockf(f.fileno(), fcntl.LOCK_EX)\n"
    "    f.write(\"wizinfo|60|\" + sys.argv[2] + \"\\n\")' webadmin.queue \"$1\" 2>/dev/null || true\n"
    "}\n"
    "case \"$4\" in\n"
    "held) ;;\n"
    "busy) say \"[*****] BUG: $3: another backup held the lock for an hour; this one was not made.\"; exit 1 ;;\n"
    "*) say \"[*****] BUG: $3: the backup lock could not be taken; this one was not made.\"; exit 1 ;;\n"
    "esac\n"
    "tmp=\"${dir}.$name.tar.gz.tmp.$$\"\n"
    "trap 'rm -f \"$tmp\"' EXIT\n"
    "trap 'rm -f \"$tmp\"; say \"[*****] BUG: $3: interrupted; the previous archive is kept.\"; exit 1' HUP INT TERM\n"
    "for f in \"$dir\".*.tar.gz.tmp.*; do\n"
    "  [ -f \"$f\" ] || continue\n"
    "  owner=${f##*.}\n"
    "  case \"$owner\" in ''|*[!0-9]*) continue ;; esac\n"
    "  kill -0 \"$owner\" 2>/dev/null || rm -f \"$f\"\n"
    "done\n"
    "legacy=\"${dir}.backup.lock\"\n"
    "if [ -d \"$legacy\" ]; then\n"
    "  owner=$(cat \"$legacy/pid\" 2>/dev/null)\n"
    "  case \"$owner\" in ''|*[!0-9]*) ;; *) kill -0 \"$owner\" 2>/dev/null || { rm -f \"$legacy/pid\"; rmdir \"$legacy\" 2>/dev/null; } ;; esac\n"
    "fi\n"
    "keep=${TOC_BACKUP_KEEP:-6}\n"
    "days=${TOC_BACKUP_DAYS:-30}\n"
    "budget=${TOC_BACKUP_BUDGET_MB:-4096}\n"
    "reserve=${TOC_BACKUP_RESERVE_MB:-1024}\n"
    "inodes=${TOC_BACKUP_RESERVE_INODES:-20000}\n"
    "case \"$keep$days$budget$reserve$inodes\" in *[!0-9]*) keep=6 days=30 budget=4096 reserve=1024 inodes=20000 ;; esac\n"
    "older() { ls -1t \"$dir\" 2>/dev/null | grep '\\.tar\\.gz$' | sed \"1,${keep}d\"; }\n"
    "gone=0\n"
    "for f in $(older); do\n"
    "  if [ -n \"$(find \"$dir$f\" -mtime +\"$days\" 2>/dev/null)\" ]; then rm -f \"$dir$f\" && gone=$((gone + 1)); fi\n"
    "done\n"
    "total() { du -ck \"$dir\"*.tar.gz 2>/dev/null | tail -1 | cut -f1; }\n"
    "while [ \"$(total)\" -gt $((budget * 1024)) ]; do\n"
    "  f=$(older | tail -1)\n"
    "  [ -n \"$f\" ] || break\n"
    "  rm -f \"$dir$f\" && gone=$((gone + 1))\n"
    "done\n"
    "newest=$(ls -1t \"$dir\" 2>/dev/null | grep '\\.tar\\.gz$' | head -1)\n"
    "size=0\n"
    "[ -n \"$newest\" ] && size=$(du -k \"$dir$newest\" | cut -f1)\n"
    "need=$((size * 2 + reserve * 1024))\n"
    "room() {\n"
    "  kb=$(df -Pk \"$dir\" | awk 'NR==2 {print $4}')\n"
    "  ino=$(df -Pi \"$dir\" | awk 'NR==2 {print $4}')\n"
    "  case \"$kb\" in ''|*[!0-9]*) kb=0 ;; esac\n"
    "  case \"$ino\" in ''|*[!0-9]*|-) ino=$inodes ;; esac\n"
    "  [ \"$kb\" -ge \"$need\" ] && [ \"$ino\" -ge \"$inodes\" ]\n"
    "}\n"
    "while ! room; do\n"
    "  f=$(older | tail -1)\n"
    "  [ -n \"$f\" ] || break\n"
    "  rm -f \"$dir$f\" && gone=$((gone + 1))\n"
    "done\n"
    "[ \"$gone\" -gt 0 ] && say \"Backups: $gone old archive(s) expired; the newest $keep are always kept.\"\n"
    "if ! room; then\n"
    "  say \"[*****] BUG: $3: not enough room for an archive (${kb} KB and ${ino} inodes free, ${need} KB and ${inodes} inodes wanted); none was made and the previous archive is kept.\"\n"
    "  staff \"The game's own player backup was skipped: the disk has ${kb} KB free, ${need} KB wanted. Player saves fail when it fills.\"\n"
    "  exit 1\n"
    "fi\n"
    "nice -n 10 tar cfz \"$tmp\" ../player 2>/dev/null; rc=$?\n"
    "if [ \"$rc\" -le 1 ] && [ -s \"$tmp\" ] && gzip -t \"$tmp\" 2>/dev/null && tar tzf \"$tmp\" >/dev/null 2>&1 && mv -f \"$tmp\" \"$final\"; then\n"
    "  say \"$2\"\n"
    "else\n"
    "  rm -f \"$tmp\"\n"
    "  say \"[*****] BUG: $3: archive creation failed (tar $rc); the previous archive is kept.\"\n"
    "  staff \"The game's own player backup failed (tar $rc); the previous archive is kept.\"\n"
    "fi\n";

static void backup_launch( const char *date_format, const char *done, const char *who )
{
    pid_t pid;
    int status = 0;

    if ( !backup_ensure_dir( BACKUP_DIR ) )
    {
        bug( "backup: could not create the backup directory.", 0 );
        return;
    }

    pid = fork();
    if ( pid < 0 )
    {
        bug( "backup: could not start the archive.", 0 );
        return;
    }
    if ( pid == 0 )
    {
        /* Only async-signal-safe calls from here, and the system calls
           beside them: the game has threads. */
        long max = sysconf( _SC_OPEN_MAX );
        int fd;
        int waited;
        const char *lock_state = "nolock";
        pid_t worker = fork();

        if ( worker != 0 )
            _exit( worker < 0 ? 1 : 0 );
        if ( max < 0 || max > 65536 )
            max = 65536;
        for ( fd = 3; fd < (int) max; fd++ )
            close( fd );
        /* The lock: this descriptor stays open in the shell and in every
           command it runs, and the kernel drops the lock with the last of
           them. It is waited for here, in the detached worker, never on
           the game loop. */
        fd = open( BACKUP_LOCK_FILE, O_RDWR | O_CREAT, 0644 );
        if ( fd >= 0 )
        {
            lock_state = "busy";
            for ( waited = 0; waited < BACKUP_LOCK_WAIT; waited++ )
            {
                if ( flock( fd, LOCK_EX | LOCK_NB ) == 0 )
                {
                    lock_state = "held";
                    break;
                }
                if ( errno != EWOULDBLOCK && errno != EINTR )
                {
                    lock_state = "nolock";
                    break;
                }
                sleep( 1 );
            }
        }
        execl( "/bin/sh", "sh", "-c", backup_script, "toc-backup",
               date_format, done, who, lock_state, (char *) NULL );
        _exit( 127 );
    }
    if ( waitpid( pid, &status, 0 ) < 0
      || !WIFEXITED( status ) || WEXITSTATUS( status ) != 0 )
        bug( "backup: could not start the archive.", 0 );
}

void do_backup( void )
{
    extern long backup;

    backup = current_time + (60*60*4);
    backup_launch( "%b.%d.%Y-%H.%M.%S", "Automated backup complete.", "do_backup" );
    log_string( "Automated backup started." );
}

/* Pfile backup command fixed on 12/17/97 - Ricochet */
void do_dailybackup( void )
{
    dailybackup = current_time + (60*60*24);
    backup_launch( "%b.%d", "Daily backup complete.", "do_dailybackup" );
    log_string( "Daily backup started." );
}

void show_backup( CHAR_DATA *ch, char *argument )
{
    extern long backup;
    char arg1[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];

    argument = one_argument( argument, arg1 );

    if(IS_NPC(ch))
        return;

    if ( arg1[0] == '\0' )
    {
      {
        char ts1[32], ts2[32];
        char *nl;
        toc_strlcpy( ts1, ctime(&backup),      sizeof(ts1) );
        nl = strchr(ts1, '\n'); if (nl) *nl = '\0';
        toc_strlcpy( ts2, ctime(&dailybackup), sizeof(ts2) );
        nl = strchr(ts2, '\n'); if (nl) *nl = '\0';
        snprintf( buf, sizeof(buf), "Next pfile backup scheduled for %s\n\r", ts1);
        send_to_char(buf,ch);
        snprintf( buf, sizeof(buf), "Next daily backup scheduled for %s\n\r", ts2);
        send_to_char(buf,ch);
      }
      send_to_char("Type BACKUP NOW to run a backup now.\n\r",ch);
      send_to_char("Type BACKUP DAILY to run a daily backup now.\n\r",ch);
    }
    else if ( !str_cmp( arg1, "now" ) )
      do_backup();
    else if ( !str_cmp( arg1, "daily" ) )
      do_dailybackup();
    else
    {
      send_to_char("Syntax: backup\n\r",ch);
      send_to_char("        backup now\n\r",ch);
      send_to_char("        backup daily\n\r",ch);
    }

    return;
}


/*
 * Advancement stuff.
 */
static void advance_level_body( CHAR_DATA *ch, bool is_advance )
{
    watch_log( ch, "level %d -> %d (%s)", ch->level - 1, ch->level,
        is_advance ? "staff advance" : "earned" );

    char buf[MAX_STRING_LENGTH];
    int add_hp;
    int add_mana;
    int add_move;
    int add_prac, add_train;
    int guild;
    bool guild_given = false;

    if (IS_NPC(ch) )
	return;


    /* Only a title the class handed out moves with the level; one the
       player chose with TITLE stays put. */
    set_class_title( ch, false );

    guild = ch->pcdata->guild;

    if (ch->level == 1)
    {
      send_to_char("\n\r*** Congratulations on reaching level 1! You can now SAVE your character with the 'save' command. ***\n\r", ch);
      send_to_char("Type 'save' anytime to protect your progress (see 'help save' for details).\n\r\n\r", ch);
    }

    /* Only for those who can still choose: monks and necromancers have
       their own guild, and a member has chosen. */
    if(ch->level == 5 && ch->pcdata->guild == GUILD_NONE
    && ch->class >= CLASS_MAGE && ch->class <= CLASS_WARRIOR)
    {
      send_to_char("\n\r",ch);
      send_to_char("   NOTE: Join a guild before your next level (WALKTO MELANCHOLY, then\n\r",ch);
      send_to_char("   JOIN <guild>).  If you don't, you join your own class's guild, free.\n\r",ch);
      send_to_char("\n\r",ch);
    }

    if (ch->level == LEVEL_HERO3 + ch->pcdata->num_remorts)
    {
	    send_to_char("\n\r",ch);
	    if (ch->pcdata->num_remorts >= 5)
	    {
		send_to_char("    NOTE:  You have reached the absolute maximum level!   \n\r",ch);
		send_to_char("           Type 'HELP REMORT' to review your bonuses.    \n\r",ch);
	    }
	    else
	    {
		send_to_char("    NOTE:  This is the max level you can achieve unless you remort.  \n\r",ch);
		send_to_char("              (Type 'HELP REMORT' for more information.)\n\r",ch);
	    }
	    send_to_char("\n\r",ch);
    }

    if (ch->level == 58 && ch->pcdata->num_remorts == 4)
    {
            send_to_char("\n\r",ch);
            send_to_char("      IMPORTANT: This is your FINAL time to remort.  You may once again choose   \n\r",ch);
            send_to_char("    any class or guild.  Choose Wisely! (Type 'HELP REMORT' for more information.)\n\r",ch);
            send_to_char("\n\r",ch);
    }

    if (ch->level == 59 && ch->pcdata->num_remorts >= 5)
    {
        send_to_char(" ============================================================== \n\r",ch);
        send_to_char("                                                                \n\r",ch);
        send_to_char(" ***  Congratulations.  You've done it.  You've beaten ToC. *** \n\r",ch);
        send_to_char("                                                                \n\r",ch);
        snprintf( buf, sizeof(buf),"       Total Time Played: %d hours\n\r",
                  (int) (ch->played + current_time - ch->logon) / 3600);
        send_to_char(buf,ch);
        send_to_char(" ============================================================== \n\r",ch);
    }

    /* The class's own guild for anyone who reached level 6 without
       joining one. The player did not ask for it, so it costs nothing
       (review, 2026-11-12): it took 50 gold -- fifty times the guild
       clerk's fee for a join somebody chose -- and a purse short of 50
       gold was emptied outright, every denomination, by a direct write no
       journal saw. It now gives what the clerk's join gives, at once,
       rather than waiting for the next login's repair. */
    if(ch->level == 6 && ch->pcdata->guild == GUILD_NONE
    && ch->class >= 0 && ch->class < MAX_CLASS)
    {
      const char *guild_group;

      ch->pcdata->guild = (sh_int)(ch->class);
      guild_given = true;
      send_to_char("A group of men falls in beside you on the road and informs\n\r", ch);
      send_to_char("you that you are now a member of their guild -- the guild of\n\r", ch);
      send_to_char("your own class.  They ask nothing for it.\n\r", ch);
      grant_heros_grip( ch );
      if ( ( guild_group = guild_group_name( ch->pcdata->guild ) ) != NULL )
	group_add( ch, guild_group, false );
    }

    /* The tutorial's word on this level (tutorial.c): shown when it is
       safe to, never in the middle of these lines. */
    tutorial_level( ch, guild_given );

    if (guild < 0 || guild >= MAX_CLASS)    /* GUILD_NONE, GUILD_ANY */
	guild = ch->class;

      add_hp	= (sh_int)(con_app[get_level_stat(ch,STAT_CON)].hitp +
		 UMAX(class_table[ch->class].hp_min,
		    ( number_range( class_table[ch->class].hp_min,
				    class_table[ch->class].hp_max ) * 0.5 +
		      number_range( class_table[guild].hp_min,
				    class_table[guild].hp_max ) * 0.5) ));
  if( ch->class < CLASS_MONK)
  {
    if (!class_table[ch->class].fMana && !class_table[guild].fMana)
    {
      add_mana =
	number_range(int_app[get_level_stat(ch,STAT_INT)].mana_gain,
	( (get_level_stat(ch,STAT_INT) + get_level_stat(ch,STAT_WIS) )/5 ) );
      add_mana /= 2;
    }
    else if ((!class_table[ch->class].fMana && class_table[guild].fMana)
	 ||  (class_table[ch->class].fMana && !class_table[guild].fMana))
    {
      add_mana =
	number_range(int_app[get_level_stat(ch,STAT_INT)].mana_gain,
	((get_level_stat(ch,STAT_INT) + get_level_stat(ch,STAT_WIS))/4));
      add_mana = (add_mana * ( 100 * 3/4) ) / 100;
    }
    else
      add_mana =
	number_range(int_app[get_level_stat(ch,STAT_INT)].mana_gain,
	( (get_level_stat(ch,STAT_INT) + get_level_stat(ch,STAT_WIS) )/3 ) );
  }
  else
  {
    if(ch->class == CLASS_MONK)
    {  add_mana =
	number_range(int_app[get_level_stat(ch,STAT_INT)].mana_gain,
	((get_level_stat(ch,STAT_INT) + get_level_stat(ch,STAT_WIS))/2));
      add_mana = (add_mana * ( 100 * 3/4) ) / 100;
    }
    else
      add_mana =
	number_range(int_app[get_level_stat(ch,STAT_INT)].mana_gain,
	( (get_level_stat(ch,STAT_INT) + get_level_stat(ch,STAT_WIS) )/3 ) );
  }
    add_move	= number_range( 1, (get_level_stat(ch,STAT_CON)
				  + get_level_stat(ch,STAT_DEX))/6 );
    add_prac	= wis_app[get_level_stat(ch,STAT_WIS)].practice;

    if(ch->level < 20 && number_percent () > 85 + ch->level/5)
       add_prac += 1;

    add_hp = add_hp * 9/10;
    add_mana = add_mana * 9/10;
    add_move = add_move * 9/10;

    add_hp      = UMAX(  1, add_hp   ) + ch->pcdata->num_remorts;
    add_mana    = UMAX(  1, add_mana ) + ch->pcdata->num_remorts;
    add_move    = UMAX(  6, add_move ) + ch->pcdata->num_remorts;

    add_train   = 1;
    if( ch->level < 20 && number_percent () > 85 + ch->level/5 )
      add_train += 1;

    if( (get_level_stat(ch,STAT_INT) >= 17 ) ) {
	add_mana = add_mana + number_range(4,6);
    }

    /* Through the clamp, as every bonus is (pool_max_adjust). */
    pool_max_adjust( ch, APPLY_HIT,  add_hp );
    pool_max_adjust( ch, APPLY_MANA, add_mana );
    pool_max_adjust( ch, APPLY_MOVE, add_move );
    /* Saturating, as REMORT's are: never wrapped negative. */
    ch->practice	= sh_int_clamp( ch->practice + add_prac );
    ch->train		= sh_int_clamp( ch->train + add_train );

    ch->pcdata->perm_hit  = (int) UMIN( (long long) POOL_MAX, (long long) ch->pcdata->perm_hit  + add_hp );
    ch->pcdata->perm_mana = (int) UMIN( (long long) POOL_MAX, (long long) ch->pcdata->perm_mana + add_mana );
    ch->pcdata->perm_move = (int) UMIN( (long long) POOL_MAX, (long long) ch->pcdata->perm_move + add_move );

    if ( !IS_NPC(ch) )
	REMOVE_BIT( ch->act, PLR_BOUGHT_PET );

    snprintf( buf, sizeof(buf),
	"Your gain is: %d/%d hp, %d/%d m, %d/%d end %d/%d prac.\n\r",
	add_hp,		ch->max_hit,
	add_mana,	ch->max_mana,
	add_move,	ch->max_move,
	add_prac,	ch->practice
	);
    send_to_char( buf, ch );

    if (!is_advance)
    {
	if(IS_IMMORTAL(ch) )
	    snprintf( buf, sizeof(buf), "%s has been granted Immortality!", ch->name);
  else if(ch->level == LEVEL_KING)
    	    snprintf( buf, sizeof(buf),"%s has reached the pinnacle of mortal power!!!",ch->name);
	else if(ch->level == LEVEL_HERO4)
	    snprintf( buf, sizeof(buf),"%s is now a Lord of the Realms!!!!",ch->name);
	else if(ch->level == LEVEL_HERO3)
	    snprintf( buf, sizeof(buf),"%s is now a Knight of the Realms!!!",ch->name);
	else if(ch->level > LEVEL_HERO && ch->level < LEVEL_HERO4)
	    snprintf( buf, sizeof(buf),"%s has reached the next level of Heroism!!",ch->name);
	else if(IS_HERO(ch) )
	    snprintf( buf, sizeof(buf), "%s is now a hero!",
		ch->name);
	else
	    snprintf( buf, sizeof(buf), "%s has achieved level %d!", ch->name, ch->level);
	send_info(buf);
    log_string( buf );
    /* Staff watched levels go by for as long as this only reached the log
       file and the dashboard. */
    wizinfo( buf, LEVEL_IMMORTAL );
    }
    achievement_check_state(ch, true);
    return;
}

/* A level earned is a restore point too (owner, 2026-10-23): a copy of the
   character as the level left them. Staff ADVANCE keeps its own "advance"
   milestone, taken before. */
void advance_level( CHAR_DATA *ch, bool is_advance )
{
    advance_level_body( ch, is_advance );
    /* ADVANCE to 66 or more hands over the immortal full kit. */
    if ( !IS_NPC(ch) )
        grant_full_kit( ch );
    if ( !IS_NPC(ch) )
        playlog_level( ch, ch->level - 1, is_advance );     /* log/play.tsv */
    if ( !IS_NPC(ch) && IS_HERO(ch) )
        hero_record_write( ch, false );     /* on the plaque at once */
    if ( !is_advance && !IS_NPC(ch) )
    {
        player_snapshot_milestone( ch, "level", true );
        if ( ch->level >= 8 )
            feature_hint( ch, FEAT_AREAS, false );
        if ( ch->level >= 5 )
        {
            feature_hint( ch, FEAT_DUNGEON, false );
            feature_hint( ch, FEAT_QUEST, false );
            feature_hint( ch, FEAT_WALKTO, false );
        }
    }
}

long next_xp_level( CHAR_DATA *ch )
{ long xp;
  int i;
  long incr;

  incr = 0;

  if (IS_NPC(ch)) return (ch->exp + 50000);

  if (ch->level >= LEVEL_HERO)
  {
    xp = 10000 * (ch->level+1 - LEVEL_HERO);
    for (i=LEVEL_HERO;i<ch->level;i++)
      incr += HERO_STEP_XP * (i - LEVEL_HERO + 1); /* U3: use loop var i, not ch->level */
    xp += incr;
    xp += (51 * exp_per_level(ch,ch->pcdata->points) );
  }
  else
  {
    xp = (ch->level + 1) * exp_per_level(ch,ch->pcdata->points);
  }
  return xp;
}


void gain_exp( CHAR_DATA *ch, int gain )
{

    long before;

    /* Every way out tells the play journal where the experience came
       from and what it came to (playlog_exp), which also spends the
       source a caller named with playlog_exp_as. */
    if ( IS_NPC(ch) )
    {
        playlog_exp( ch, 0, false );
        return;
    }
    if ( ch->level > LEVEL_KING || ch->level == 50
    /* At or past the cap. Past it happens when staff ADVANCE a character
       beyond their remorts; with == they went on levelling to 60. */
    ||   ch->level >= 54 + ch->pcdata->num_remorts )
    {
        playlog_exp( ch, gain > 0 ? gain : 0, true );
        return;
    }

     if ( gain > 0 && !IS_NPC(ch) && ch->pcdata->exp_bonus > 0 )
     {
         /* Wide: exp_bonus is an int sum of APPLY_EXP modifiers now, and
            gain * bonus overflowed an int long before it was widened. */
         long long boosted = (long long) gain
                           + (long long) gain * ch->pcdata->exp_bonus / 100;

         gain = boosted > INT_MAX ? INT_MAX : (int) boosted;
     }

     before = ch->exp;
     ch->exp = UMAX( exp_per_level(ch,ch->pcdata->points), ch->exp + gain );
     playlog_exp( ch, ch->exp - before, false );

     if(ch->level >= LEVEL_HERO)
     {
       if (ch->exp >= next_xp_level(ch))
       {
	send_to_char( "You raise a level!!  ", ch );
	ch->level = sh_int_clamp( ch->level + 1 );
	advance_level( ch, false );
	gmcp_play_sound( ch, "levelup" );
	save_char_obj(ch);
       }

     }
     else
     {
	while ( ch->level <= 49 && ch->exp >= next_xp_level(ch))
	{
	  send_to_char( "You raise a level!!  ", ch );
	  ch->level = sh_int_clamp( ch->level + 1 );
	  advance_level( ch, false );
	  gmcp_play_sound( ch, "levelup" );

	  if(ch->level == 50)
	  {
	    /* Level 50 is where experience stops, not where levels do: the
	       hero level is bought, and heroes level again to 54 plus their
	       remorts. This said a hero quest that silenced the player was
	       the way on; that quest is long gone (HELP HEROQUEST). */
	    send_to_char("Congratulations on level 50!  Experience takes you no further: buy\n\r",ch);
	    send_to_char("level 51, the hero level, from the questmaster with quest points\n\r",ch);
	    send_to_char("(AQUEST BUY HERO).  As a hero, experience levels you again, up to\n\r",ch);
	    send_to_char("level 54 plus your remorts.  (Type 'HELP HERO' for more.)\n\r",ch);
	  }

    if(ch->level == 59 && ch->pcdata->num_remorts >= 5)
	  {
        /* "beaten ToC" message now handled in advance_level() */
	  }

	  /* Gaining a level is the one thing that rolls for psionics;
	     do_check_psi holds the band and the roll. */
	  do_check_psi(ch,"levelup");
	  save_char_obj(ch);
	}
     }
    return;
}



/*
 * Regeneration stuff.
 */
/* What a room multiplies a player's regeneration by: a regeneration room
   (ROOM_HP_REGEN, ROOM_MANA_REGEN) twice. Asleep in a dungeon (owner,
   Dec 6, 2026), anywhere there is as good as a regeneration room, and a
   floor's Healing Room, which has both flags, three times that. */
static int room_regen_factor( CHAR_DATA *ch, long flag )
{
    ROOM_INDEX_DATA *room = ch->in_room;
    bool regen;

    if ( IS_NPC(ch) || room == NULL )
	return 1;
    regen = IS_SET( room->room_flags, flag );
    if ( ch->position == POS_SLEEPING && dungeon_room( room ) )
	return regen ? 6 : 2;
    return regen ? 2 : 1;
}

int hit_gain( CHAR_DATA *ch )
{
    int gain;
    int number;

    /* Ganon collapsed stays at his one hit point for the Silver Arrow:
       his phase is his own marker, and an ordinary NO_RECOVER affect
       wearing off (NERVE DAMAGE, NIGHTMARE) took the bit he also carries,
       so the tick healed him out of it (review, 2026-11-10). */
    if ( IS_NPC(ch) && ch->pIndexData != NULL
    &&   ch->pIndexData->vnum == HYRULE_GANON_VNUM
    &&   ch->hyrule_state == HYRULE_GANON_STUNNED )
	return 0;

    if ( IS_NPC(ch) )
    {
	gain =  5 + ch->level;
	if (IS_AFFECTED(ch,AFF_REGENERATION))
	    gain *= 2;

	switch(ch->position)
	{
	    default:            gain = (int)(gain * 0.75);              break;
	    case POS_SLEEPING:  gain = 4 * gain / 2;            break;
	    case POS_RESTING:   gain = gain/3;                  break;
	    case POS_FIGHTING:  gain /= 2;                      break;
	}
    }
    else
    {
/*                                              EC
	gain = UMAX(3,get_curr_stat(ch,STAT_CON) - 3 + ch->level/2);
	gain += class_table[ch->class].hp_max - 10;
*/
	gain = UMAX(6,get_curr_stat(ch,STAT_CON) + ch->level/2);
	gain += class_table[ch->class].hp_max;
	number = number_percent();
	if (number < ch->pcdata->learned[gsn_fast_healing])
	{
	    gain += number * gain / 100;
	    if (ch->hit < ch->max_hit)
		check_improve(ch,gsn_fast_healing,true,8);
	}

	switch ( ch->position )
	{
	    default:            gain /= 3;                      break;
	    case POS_SLEEPING:                                  break;
	    case POS_RESTING:   gain = (int)(gain * 0.75);                    break;
	    case POS_FIGHTING:  gain /= 5;                      break;
	}

	if ( ch->pcdata->condition[COND_FULL]   == 0 )
	    gain /= 2;

	if( ch->pcdata->condition[COND_THIRST] == 0 )
	    gain /= 2;

    }

    if ( IS_AFFECTED(ch, AFF_POISON) )
	gain /= 4;

    if (IS_AFFECTED(ch, AFF_PLAGUE))
	gain /= 8;

    if (IS_AFFECTED(ch,AFF_HASTE))
	gain /=2;

    gain *= room_regen_factor( ch, ROOM_HP_REGEN );

    gain = alignment_regen( ch, gain );     /* the light heals faster */

    return UMIN(gain, ch->max_hit - ch->hit);
}



int mana_gain( CHAR_DATA *ch )
{
    int gain;
    int number;

    if ( IS_NPC(ch) )
    {
	gain = 5 + ch->level;
	switch (ch->position)
	{
	    default:            gain = (int)(gain * 0.75);              break;
	    case POS_SLEEPING:  gain = 3 * gain / 2;            break;
	    case POS_RESTING:   gain = gain/3;                  break;
	    case POS_FIGHTING:  gain /= 2;                      break;
	}
    }
    else
    {
	gain = (get_curr_stat(ch,STAT_WIS)
	      + get_curr_stat(ch,STAT_INT) + ch->level) * 3/4;
	number = number_percent();
	if (number < ch->pcdata->learned[gsn_meditation])

	{
	    gain += number * gain / 100;
	    if (ch->mana < ch->max_mana)
		check_improve(ch,gsn_meditation,true,8);
	}

	/* No guild is GUILD_NONE (11), past the end of class_table's six:
	   every tick read beyond the table for every guildless player --
	   UBSan stopped the sanitizer CI job on it in test_black_market
	   (2026-10-21). As advance_level does, no guild counts as one's own
	   class. */
	{
	    int guild = ch->pcdata->guild >= 0 && ch->pcdata->guild < MAX_CLASS
	              ? ch->pcdata->guild : ch->class;

	    if( ch->class == CLASS_MONK ||
	      ((!class_table[ch->class].fMana &&
	       class_table[guild].fMana) ||
	      (class_table[ch->class].fMana &&
	       !class_table[guild].fMana)))
	    gain = (gain * (100 *3/4))/100;

	    if(!class_table[guild].fMana &&
	       !class_table[ch->class].fMana )
	      gain /=2;
	}

	switch ( ch->position )
	{
	    default:            gain /= 3;                      break;
	    case POS_SLEEPING:                                  break;
	    case POS_RESTING:   gain = (int)(gain * 0.75);                    break;
	    case POS_FIGHTING:  gain /= 5;                      break;

	}

	if ( ch->pcdata->condition[COND_FULL]   == 0 )
	    gain /= 2;

	if ( ch->pcdata->condition[COND_THIRST] == 0 )
	    gain /= 2;

    }

    if ( IS_AFFECTED( ch, AFF_POISON ) )
	gain /= 4;

    if (IS_AFFECTED(ch, AFF_PLAGUE))
	gain /= 8;

    if (IS_AFFECTED(ch,AFF_HASTE))
	gain /=2 ;

    gain *= room_regen_factor( ch, ROOM_MANA_REGEN );

    return UMIN(gain, ch->max_mana - ch->mana);
}



int move_gain( CHAR_DATA *ch )
{
    int gain;

    if ( IS_NPC(ch) )
    {
	gain = ch->level;
    }
    else
    {
/*	gain = UMAX( 15, ch->level );   EC   */
	gain = UMAX( 25, ch->level );

	switch ( ch->position )
	{
	case POS_SLEEPING: gain += get_curr_stat(ch,STAT_DEX);		break;
	case POS_RESTING:  gain += get_curr_stat(ch,STAT_DEX) / 2;	break;
	}

	if ( ch->pcdata->condition[COND_FULL]   == 0 )
	    gain /= 2;

	if ( ch->pcdata->condition[COND_THIRST] == 0 )
	    gain /= 2;
    }

    if ( IS_AFFECTED(ch, AFF_POISON) )
	gain /= 4;

    if (IS_AFFECTED(ch, AFF_PLAGUE))
	gain /= 8;

    if (IS_AFFECTED(ch,AFF_HASTE))
	gain /=2 ;

    return UMIN(gain, ch->max_move - ch->move);
}



/* gain_condition, and whether reaching 0 says "You are hungry." -- the
   tick passes speak false and lets hunger_thirst_tick say it, in stronger
   words where it hurts, so a starving player reads one line a tick. */
static void condition_change( CHAR_DATA *ch, int iCond, int value, bool speak );

void gain_condition( CHAR_DATA *ch, int iCond, int value )
{
    condition_change( ch, iCond, value, true );
}

static void condition_change( CHAR_DATA *ch, int iCond, int value, bool speak )
{
    int condition;

    if(value == 0 || IS_NPC(ch) )
      return;

    /* The first remort's gift is no hunger or thirst, for good. Only
       do_remort wrote the -1, so a fountain (48) or a RESTORE (100) gave
       the hunger back. */
    if ( ch->pcdata->num_remorts >= 1
    &&   ( iCond == COND_FULL || iCond == COND_THIRST ) )
    {
	ch->pcdata->condition[iCond] = -1;
	return;
    }

    if ( ch->level >= LEVEL_HERO)
    {

	if(iCond == 0 && ch->pcdata->condition[iCond] > 0)
	  --ch->pcdata->condition[iCond];

	/* A hero neither hungers nor fills, so hunger and thirst stand
	   still -- and used to stand still wherever they were. A hero who
	   levelled while sated, or was RESTOREd (which sets them to 100),
	   was "too full to eat" for good: no food, no pills, no training
	   cakes. Hold them at a middling value instead, which reads as
	   neither hungry nor full; -1 (never hungry) is left alone. */
	if ( ( iCond == COND_FULL || iCond == COND_THIRST )
	&&   ch->pcdata->condition[iCond] != -1 )
	  ch->pcdata->condition[iCond] = HERO_CONDITION;

	return;
    }

    condition				= ch->pcdata->condition[iCond];

    if (condition == -1)
	return;

    ch->pcdata->condition[iCond]	= (sh_int)(URANGE( 0, condition + value, 48 ));

    if ( ch->pcdata->condition[iCond] == 0 )
    {
	switch ( iCond )
	{
	case COND_FULL:
	    if ( speak )
		send_to_char( "You are hungry.\n\r",  ch );
	    tutorial_hunger( ch );
	    break;

	case COND_THIRST:
	    if ( speak )
		send_to_char( "You are thirsty.\n\r", ch );
	    tutorial_hunger( ch );
	    break;

	case COND_DRUNK:
	    if ( condition != 0 )
		send_to_char( "You are sober.\n\r", ch );
	    break;
	}
    }

    return;
}


/*
 * Starving and parched (owner, 2026-11-12: hunger and thirst "should
 * damage you somewhat as they get extreme, and maybe prevent you from
 * sleeping"). Whom hunger and thirst reach at all: a mortal player below
 * hero level who has not had the first remort's gift. Staff by level
 * (is_staff), as every other staff test asks; gain_condition already holds a hero's at a
 * middling value and a remort's at -1, so neither ever reads 0 -- they are
 * named here so SLEEP and the tick agree whatever SET did meanwhile.
 */
bool hunger_thirst_applies( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
	return false;
    if ( is_staff( ch ) )
	return false;
    if ( ch->level >= LEVEL_HERO || ch->pcdata->num_remorts >= 1 )
	return false;
    return true;
}

/* Where hunger and thirst may hurt as well as nag: not link-dead (nobody
   is there to eat), not idled into the void, not in Limbo and not in the
   Oracle's sanctum, where no time passes for the body. A jail cell is no
   shelter -- it never kills, so it lets no death out. */
static bool hunger_thirst_hurts_here( CHAR_DATA *ch )
{
    if ( !hunger_thirst_applies( ch ) )
	return false;
    if ( ch->desc == NULL || ch->was_in_room != NULL || ch->in_room == NULL )
	return false;
    if ( ch->in_room->vnum == ROOM_VNUM_LIMBO
    ||   ch->in_room->vnum == ROOM_VNUM_ORACLE )
	return false;
    return true;
}

/* The share of the maximum one condition takes after ticks in a row. */
static int condition_hurt_percent( int ticks, int first, int cap )
{
    if ( ticks < 1 )
	return 0;
    if ( ticks - 1 >= cap - first )
	return cap;
    return first + ticks - 1;
}

static const char *hunger_words( int ticks )
{
    if ( ticks <= 2 )
	return "Your stomach cramps with hunger -- you need to eat.";
    if ( ticks <= 5 )
	return "You are weak from hunger.";
    return "You are starving, and your body is wasting away.";
}

static const char *thirst_words( int ticks )
{
    if ( ticks <= 2 )
	return "Your mouth is dry with thirst -- you need to drink.";
    if ( ticks <= 5 )
	return "Your throat is parched and cracked.";
    return "You are desperate for water, and your head swims.";
}

/*
 * One tick of starving and parched, after the conditions have fallen.
 * Hit points come off directly, as disaster_harm's do, not through
 * damage(): no kill is recorded, no drain or vampiric weapon feeds on it,
 * no fight starts, and it never takes a character below one hit point --
 * hunger kills nobody. A sleeper is woken, unless the sleep is magic
 * (AFF_SLEEP), which holds: the spell overrides the body.
 */
static void hunger_thirst_tick( CHAR_DATA *ch )
{
    char line[MAX_STRING_LENGTH];
    bool starving, parched;
    int percent = 0;
    int loss;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
	return;

    starving = ch->pcdata->condition[COND_FULL]   == 0;
    parched  = ch->pcdata->condition[COND_THIRST] == 0;

    /* Fed or watered -- or never hungry -- starts the count again. */
    if ( !starving )
	ch->pcdata->starving_ticks = 0;
    if ( !parched )
	ch->pcdata->parched_ticks = 0;

    if ( !starving && !parched )
	return;

    if ( !hunger_thirst_hurts_here( ch ) )
    {
	/* Held where it stands: the void, the sanctum and a lost link
	   neither count a tick nor forgive one. Say what the tick used to. */
	if ( starving )
	    send_to_char( "You are hungry.\n\r", ch );
	if ( parched )
	    send_to_char( "You are thirsty.\n\r", ch );
	return;
    }

    line[0] = '\0';
    if ( starving )
    {
	if ( ch->pcdata->starving_ticks < 1000 )
	    ch->pcdata->starving_ticks++;
	percent += condition_hurt_percent( ch->pcdata->starving_ticks,
	                                   HUNGER_HURT_FIRST, HUNGER_HURT_MAX );
	toc_strlcat( line, hunger_words( ch->pcdata->starving_ticks ), sizeof(line) );
    }
    if ( parched )
    {
	if ( ch->pcdata->parched_ticks < 1000 )
	    ch->pcdata->parched_ticks++;
	percent += condition_hurt_percent( ch->pcdata->parched_ticks,
	                                   THIRST_HURT_FIRST, THIRST_HURT_MAX );
	if ( line[0] != '\0' )
	    toc_strlcat( line, " ", sizeof(line) );
	toc_strlcat( line, thirst_words( ch->pcdata->parched_ticks ), sizeof(line) );
    }
    toc_strlcat( line, "\n\r", sizeof(line) );
    send_to_char( line, ch );

    loss = pool_scale( ch->max_hit, percent, 100, POOL_MAX );
    if ( loss < 1 )
	loss = 1;
    if ( ch->hit > 1 )
    {
	if ( loss > ch->hit - 1 )
	    loss = ch->hit - 1;
	ch->hit -= loss;
    }

    if ( ch->position == POS_SLEEPING && !IS_AFFECTED(ch, AFF_SLEEP) )
    {
	ch->position = POS_RESTING;
	send_to_char( starving ? "Hunger gnaws you awake.\n\r"
	                       : "Thirst drags you awake.\n\r", ch );
	act( "$n stirs awake.", ch, NULL, NULL, TO_ROOM );
    }
}

/* SLEEP refused while starving or parched, before anything changes. */
bool hunger_refuses_sleep( CHAR_DATA *ch )
{
    if ( !hunger_thirst_applies( ch ) )
	return false;
    if ( ch->position == POS_SLEEPING || ch->position == POS_FIGHTING )
	return false;
    if ( ch->pcdata->condition[COND_FULL] == 0 )
    {
	send_to_char( "You are too hungry to sleep. Eat something first.\n\r", ch );
	return true;
    }
    if ( ch->pcdata->condition[COND_THIRST] == 0 )
    {
	send_to_char( "You are too thirsty to sleep. Drink something first.\n\r"
		      DRINK_WHERE "\n\r", ch );
	return true;
    }
    return false;
}



/*
 * Mob autonomous action.
 * This function takes 25% to 35% of ALL Merc cpu time.
 * -- Furey
 */
void mobile_update( void )
{
    CHAR_DATA *ch;
    EXIT_DATA *pexit;
    int door;
    LIST_ITERATOR iter;

    /* Examine all mobs. */
    FOR_EACH_CHARACTER( iter, ch )
    {

	if ( !IS_NPC(ch) || ch->in_room == NULL )
	    continue;

	if (ch->in_room->area->empty && !IS_SET(ch->act,ACT_UPDATE_ALWAYS))
	    continue;

	/* Examine call for special procedure */
	if ( ch->spec_fun != 0 )
	{
	    if ( (*ch->spec_fun) ( ch, NULL, NULL, NULL ) )
		continue;
	}

	if(ch->timer != 0)
	{
	  if(--ch->timer <= 0)
	  {
	    /* Hermie, placed with SPELLUP <minutes>, says goodbye her way. */
	    if ( IS_NPC(ch) && ch->pIndexData != NULL
	    &&   ch->pIndexData->vnum == MOB_VNUM_SPELLUP )
		act("$n closes her notebook, blows a kiss to the room, and is gone.",
		    ch,NULL,NULL,TO_ROOM);
	    else
	    act("$n's time on the mortal plane is at an end.",ch,NULL,NULL,TO_ROOM);
	    extract_char(ch, true);
	    continue;
	  }
	}

	/* That's all for sleeping / busy monster, and empty zones */
	if ( ch->position != POS_STANDING )
	    continue;

	/* Scavenge */
	if ( IS_SET(ch->act, ACT_SCAVENGER)
	&&   ch->in_room->contents != NULL
	&&   number_bits( 6 ) == 0 )
	{
	    OBJ_DATA *obj;
	    OBJ_DATA *obj_best;
	    long max;      /* an object's cost is a long */

	    max         = 1;
	    obj_best    = 0;
	    for ( obj = ch->in_room->contents; obj; obj = obj->next_content )
	    {
		/* Noblegarden's eggs are hidden for players to find: a
		   scavenger in Dresden walked off with them and the hunt
		   came up short (CI, 2026-11-03). */
		if ( obj->pIndexData->vnum == OBJ_VNUM_PAINTED_EGG )
		    continue;
		if ( CAN_WEAR(obj, ITEM_TAKE) && can_loot(ch, obj)
		     && obj->cost > max  && obj->cost > 0 )
		{
		    obj_best    = obj;
		    max         = obj->cost;
		}
	    }

	    if ( obj_best)
	    {
		obj_from_room( obj_best );
		obj_to_char( obj_best, ch );
		act( "$n gets $p.", ch, obj_best, NULL, TO_ROOM );
	    }
	}

	/* Wander -- not while the test clock is frozen (testclock.c): a
	   mobile walking off on the wall clock left 33 of 34 villagers for
	   a test's scream (MindCrowdTests, 2026-12-02). A frozen clock now
	   holds mobile_update whole (run_pulse); this stays as a guard.
	   TESTCLOCK PULSE, and ROUND and TICK while frozen, still wander, as
	   the live game does. */
	if ( !IS_SET(ch->act, ACT_SENTINEL)
	&& !testclock_frozen()
	&& number_bits(4) == 0
	&& ( door = number_bits( 5 ) ) <= 9
	&& ( pexit = ch->in_room->exit[door] ) != NULL
	&&   pexit->u1.to_room != NULL
	&&   !IS_SET(pexit->exit_info, EX_CLOSED)
	&&   !IS_SET(pexit->u1.to_room->room_flags, ROOM_NO_MOB)
	&& ( !IS_SET(ch->act, ACT_STAY_AREA)
	||   pexit->u1.to_room->area == ch->in_room->area ) )
	{
	    move_char( ch, door, false );
	}


    }

    return;
}



/*
 * Update the weather.
 */
void weather_update( void )
{
    extern long backup;
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;
    int diff;

    buf[0] = '\0';

    switch ( ++time_info.hour )
    {
    case  5:
	weather_info.sunlight = SUN_LIGHT;
	toc_strlcat( buf, "The day has begun.\n\r" , sizeof(buf) );
	break;

    case  6:
	weather_info.sunlight = SUN_RISE;
	switch( dice(1,4) )
	{
	  case 1:
	  toc_strlcat( buf, "Daylight paints the sky a bright red, heralding a new day.\n\r", sizeof(buf) );
	  break;
	  case 2:
	  toc_strlcat( buf, "The sun rises on the eastern horizen.\n\r", sizeof(buf) );
	  break;
	  case 3:
	  toc_strlcat( buf, "A rooster crows off in the distance, and daylight streaks across the heavens.\n\r", sizeof(buf) );
	  break;
	  case 4:
	  toc_strlcat( buf, "The sun slowly glides up into the sky as the new day begins.\n\r", sizeof(buf) );
	  break;
	}
	break;

    case 18:
	weather_info.sunlight = SUN_SET;
	switch( dice(1,6) )
	{
	    case 1:
	    toc_strlcat( buf, "The sun slowly disappears in the west.\n\r" , sizeof(buf) );
	    break;

	    case 2:
	    toc_strlcat( buf, "The sky is ablaze with colors as the sun dips below the horizon.\n\r" , sizeof(buf) );
	    break;

	    case 3:
	    toc_strlcat( buf, "Stars begin to shine coldly as the night begins.\n\r", sizeof(buf) );
	    break;

	    case 4:
	    toc_strlcat( buf, "The rainbow colors of an aurora fill the night sky.\n\r", sizeof(buf) );
	    break;

	    case 5:
	    toc_strlcat( buf, "Shooting stars leave glittering trails of white overhead.\n\r", sizeof(buf) );
	    break;

	    case 6:
	    toc_strlcat( buf, "Thousands of stars paint the sky as night begins.\n\r", sizeof(buf) );
	    break;
	}
	break;

    case 20:
	weather_info.sunlight = SUN_DARK;
	toc_strlcat( buf, "The night has begun.\n\r" , sizeof(buf) );
	break;

    case 24:
	time_info.hour = 0;
	time_info.day++;
	break;
    }


    if (current_time > backup)
        do_backup();

    if (current_time > dailybackup)
        do_dailybackup();

    if(time_info.day == 0 || time_info.day < 10)
       weather_info.moon_phase = MOON_NEW;
    else if( time_info.day == 10 || time_info.day < 23)
       weather_info.moon_phase = MOON_WAXING;
    else if( time_info.day == 23 || time_info.day < 25)
       weather_info.moon_phase = MOON_FULL;
    else if( time_info.day == 25 || time_info.day < 34)
       weather_info.moon_phase = MOON_WANING;

    switch(time_info.hour)
    {
      case 7:
	switch(weather_info.moon_phase)
	{
	  case MOON_NEW:
	    toc_strlcat( buf, "A new moon sets.\n\r", sizeof(buf) );
	  break;
	  case MOON_WAXING:
	    toc_strlcat( buf, "A crescent moon sets.\n\r", sizeof(buf) );
	  break;
	  case MOON_FULL:
	    toc_strlcat( buf, "A full moon sets.\n\r", sizeof(buf) );
	  break;
	  case MOON_WANING:
	    toc_strlcat( buf, "A crescent moon sets.\n\r", sizeof(buf) );
	  break;
	}
	weather_info.moon_place = MOON_DOWN;
      break;
      case 19:
	switch(weather_info.moon_phase)
	{
	  case MOON_NEW:
	    toc_strlcat( buf, "A new moon rises.\n\r", sizeof(buf) );
	  break;
	  case MOON_WAXING:
	    toc_strlcat( buf, "A crescent moon rises.\n\r", sizeof(buf) );
	  break;
	  case MOON_FULL:
	    toc_strlcat( buf, "A full moon rises.\n\r", sizeof(buf) );
	  break;
	  case MOON_WANING:
	    toc_strlcat( buf, "A crescent moon rises.\n\r", sizeof(buf) );
	  break;
	}
	weather_info.moon_place = MOON_UP;
      break;
    }

    if ( time_info.day   >= 35 )
    {
	time_info.day = 0;
	time_info.month++;
    }

    if ( time_info.month >= 17 )
    {
	time_info.month = 0;
	time_info.year++;
    }

    /*
     * Weather change.
     */
    if ( time_info.month >= 9 && time_info.month <= 16 )
	diff = weather_info.mmhg >  985 ? -2 : 2;
    else
	diff = weather_info.mmhg > 1015 ? -2 : 2;

    /* Seasonal weather bias: Winter Veil pushes toward overcast/snow;
     * Hallows End pushes toward stormy gloom. */
    {
        const char *season = get_season_name();
        if ( season != NULL && !str_cmp( season, "Winter Veil" ) )
            diff -= 1;   /* bias toward lower pressure (cloudy/precipitation) */
        else if ( season != NULL && !str_cmp( season, "Hallows End" ) )
            diff -= 1;   /* darker, stormier skies for Halloween */
    }

    weather_info.change   += diff * dice(1, 4) + dice(2, 6) - dice(2, 6);
    weather_info.change    = UMAX(weather_info.change, -12);
    weather_info.change    = UMIN(weather_info.change,  12);

    weather_info.mmhg += weather_info.change;
    weather_info.mmhg  = UMAX(weather_info.mmhg,  960);
    weather_info.mmhg  = UMIN(weather_info.mmhg, 1040);

    switch ( weather_info.sky )
    {
    default:
	bug( "Weather_update: bad sky %d.", weather_info.sky );
	weather_info.sky = SKY_CLOUDLESS;
	break;

    case SKY_CLOUDLESS:
	if ( weather_info.mmhg <  990
	|| ( weather_info.mmhg < 1010 && number_bits( 2 ) == 0 ) )
	{
	    if ( get_season_name() != NULL && !str_cmp( get_season_name(), "Winter Veil" ) )
	        toc_strlcat( buf, "Heavy grey clouds roll in, threatening snow.\n\r", sizeof(buf) );
	    else if ( get_season_name() != NULL && !str_cmp( get_season_name(), "Hallows End" ) )
	        toc_strlcat( buf, "Dark, brooding clouds creep across the sky.\n\r", sizeof(buf) );
	    else
	        toc_strlcat( buf, "Clouds begin to fill the sky.\n\r" , sizeof(buf) );
	    weather_info.sky = SKY_CLOUDY;
	}
	break;

    case SKY_CLOUDY:
	if ( weather_info.mmhg <  970
	|| ( weather_info.mmhg <  990 && number_bits( 2 ) == 0 ) )
	{
	    if ( get_season_name() != NULL && !str_cmp( get_season_name(), "Winter Veil" ) )
	        toc_strlcat( buf, "Snow begins to fall from the leaden sky.\n\r", sizeof(buf) );
	    else if ( get_season_name() != NULL && !str_cmp( get_season_name(), "Hallows End" ) )
	        toc_strlcat( buf, "A cold, gloomy rain begins to fall.\n\r", sizeof(buf) );
	    else
	        toc_strlcat( buf, "The sky breaks, and rain falls from the heavens.\n\r" , sizeof(buf) );
	    weather_info.sky = SKY_RAINING;
	}

	if ( weather_info.mmhg > 1030 && number_bits( 2 ) == 0 )
	{
	    toc_strlcat( buf, "The clouds disappear.\n\r" , sizeof(buf) );
	    weather_info.sky = SKY_CLOUDLESS;
	}
	break;

    case SKY_RAINING:
	if ( weather_info.mmhg <  970 && number_bits( 2 ) == 0 )
	{
	    if ( get_season_name() != NULL && !str_cmp( get_season_name(), "Hallows End" ) )
	        toc_strlcat( buf, "Lightning crashes ominously as the storm deepens.\n\r", sizeof(buf) );
	    else
	        toc_strlcat( buf, "Lightning flashes like a war in the sky.\n\r" , sizeof(buf) );
	    weather_info.sky = SKY_LIGHTNING;
	}

	if ( weather_info.mmhg > 1030
	|| ( weather_info.mmhg > 1010 && number_bits( 2 ) == 0 ) )
	{
	    if ( get_season_name() != NULL && !str_cmp( get_season_name(), "Winter Veil" ) )
	        toc_strlcat( buf, "The snowfall eases and the sky grows lighter.\n\r", sizeof(buf) );
	    else
	        toc_strlcat( buf, "The rain gently tapers off.\n\r" , sizeof(buf) );
	    weather_info.sky = SKY_CLOUDY;
	}
	break;

    case SKY_LIGHTNING:
	if ( weather_info.mmhg > 1010
	|| ( weather_info.mmhg >  990 && number_bits( 2 ) == 0 ) )
	{
	    toc_strlcat( buf, "The lightning has stopped.\n\r" , sizeof(buf) );
	    weather_info.sky = SKY_RAINING;
	    break;
	}
	break;
    }

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
	if ( d->connected != CON_PLAYING )
	    continue;

	if ( buf[0] != '\0'
	    &&   IS_OUTSIDE(d->character)
	    &&   IS_AWAKE(d->character) )
	    send_to_char( buf, d->character );

	do_lycanthropy(d->character,"");
    }

    return;
}



/* Bank interest: 0.25% per real day, capped at 7 days of accrual at once.
 * Minimum balance of 1 platinum to earn any interest.
 *
 * It was 1%, which compounds to roughly 3700% a year -- a balance earned
 * more than playing did. A quarter of a percent is about 150% a year: worth
 * banking, not worth doing instead of anything else. */
#define BANK_INTEREST_SECS     86400L   /* one real day */
#define BANK_INTEREST_MAX_DAYS 7        /* cap catch-up to 7 days */
#define BANK_INTEREST_MIN      COPPER_PER_PLATINUM  /* 1 platinum minimum */
#define BANK_INTEREST_DIVISOR  400L     /* 0.25% == balance / 400 */

static void bank_interest( CHAR_DATA *ch )
{
    long elapsed, elapsed_days, days, gain;
    char buf[MAX_STRING_LENGTH];
    char coins_buf[160];

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    /* First login ever: seed the timestamp and wait for tomorrow */
    if ( ch->pcdata->bank_interest_time <= 0
    ||   ch->pcdata->bank_interest_time > current_time )
    {
        ch->pcdata->bank_interest_time = current_time;
        save_char_obj(ch);
        return;
    }

    elapsed = (long)(current_time - ch->pcdata->bank_interest_time);
    if ( elapsed < BANK_INTEREST_SECS )
        return;

    elapsed_days = elapsed / BANK_INTEREST_SECS;
    days = elapsed_days;
    if ( days > BANK_INTEREST_MAX_DAYS )
        days = BANK_INTEREST_MAX_DAYS;

    /* Consume every complete elapsed day, including days beyond the payout
     * cap and days during which the balance was below the minimum. */
    ch->pcdata->bank_interest_time =
        current_time - (elapsed % BANK_INTEREST_SECS);

    if ( ch->pcdata->bank < BANK_INTEREST_MIN )
    {
        save_char_obj(ch);
        return;
    }

    /* 0.25% per day, rounded down to the copper.  Dividing before
       multiplying keeps a large balance from overflowing on the seven-day
       catch-up, at the cost of sub-copper precision nobody can spend. */
    gain = (ch->pcdata->bank / BANK_INTEREST_DIVISOR) * days;
    if ( gain < 1 )
        gain = 1;

    if ( gain > LONG_MAX - ch->pcdata->bank )
        gain = LONG_MAX - ch->pcdata->bank;
    if ( gain < 1 )
    {
        save_char_obj(ch);
        return;
    }

    ch->pcdata->bank += gain;
    playlog_bank( ch, gain, "interest" );           /* log/play.tsv */
    if ( gain <= LONG_MAX - ch->pcdata->bank_interest_total )
        ch->pcdata->bank_interest_total += gain;
    format_coins( gain, coins_buf, sizeof(coins_buf) );

    snprintf( buf, sizeof(buf),
        "\n\rYour bank account earned %s in interest (%ld day%s at 0.25%% daily).\n\r",
        coins_buf, days, days == 1 ? "" : "s" );
    send_to_char( buf, ch );
    achievement_record_event(ch, ACHIEVEMENT_EVENT_BANK_INTEREST, true);
    if (days == BANK_INTEREST_MAX_DAYS)
        achievement_record_event(ch, ACHIEVEMENT_EVENT_BANK_WEEK_INTEREST,
                                 true);
    achievement_check_economy(ch, true);
    save_char_obj(ch);
}


/*
 * Update all chars, including mobs.
*/
/* A body whose player is switched into a mobile has no descriptor of its
   own, but it is not idle: purging it freed the body under the switched
   descriptor's `original` (stale-pointer audit, 2026-11-11). */
static bool body_is_switched_from( CHAR_DATA *ch )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
        if ( d->original == ch )
            return true;
    return false;
}

void char_update( void )
{
    CHAR_DATA *ch;
    CHAR_DATA *ch_quit;
    OBJ_DATA  *obj = NULL;
    ROOM_INDEX_DATA *in_room = NULL;
    bool found = false;
    bool autosave_held;
    LIST_ITERATOR iter;

    ch_quit	= NULL;

    /* update save counter */
    save_number++;

    if (save_number >= AUTOSAVE_CYCLE_TICKS)
	save_number = 0;

    /* TOC_FAULT=autowrite holds off every save the tick makes on its own --
       the autosave and bank interest's, which saves a new character on its
       first tick -- for a test that has to know which save wrote a file
       (recovery_fault; tests only). Not "autosave": TOC_FAULT is matched
       by substring, and that holds "save", which fails every save. */
    autosave_held = recovery_fault( "autowrite" );

    FOR_EACH_CHARACTER( iter, ch )
    {
        AFFECT_DATA *paf;
        AFFECT_DATA *paf_next;
        bool expired = false;
        char ended[MAX_INPUT_LENGTH];
        int was_max_hit, was_max_mana, was_max_move, was_hit;

        if(ch->in_object == NULL)
            in_room = ch->in_room;
        else
	  continue;

        if ( in_room == NULL )
            continue;

        /* Bank interest check (once per real day per player) */
        if ( !IS_NPC(ch) )
        {
            if ( !autosave_held )
                bank_interest( ch );
            /* The play journal's sanity checks (playlog.c). */
            playlog_tick( ch );
            /* Today's page of the diary: time played, area (diary.c). */
            diary_tick( ch );
        }

//	if ( ch->timer > 20 )
//	    ch_quit = ch;

	if(!IS_NPC(ch) && !IS_IMMORTAL (ch)
	    && in_room->sector_type == SECT_UNDER_WATER )
	{
	  found = false;
	  for ( obj = ch->carrying; obj!=NULL && !found; obj = obj->next_content )
	  {
	     if ( obj->item_type == ITEM_SCUBA_GEAR )
	     {
	       if(obj->wear_loc > 0 )
		 found = true;
	       break;
	     }
	  }

	  if(!found)
	  {
	  send_to_char("Glub, glub, gurgle, glug......Your Drowning!!!\n\r",ch);
	  {
	      ROOM_INDEX_DATA *drowning_in = ch->in_room;

	      damage(ch,ch,dice( 10, 10) + 150,skill_lookup("waterfal"),DAM_DROWNING);
	      if ( gone_after_blow( ch, drowning_in ) )
	          continue;  /* drowned */
	  }
	  }

	}

	if(LYCANTHROPY_ENABLED
	   && IS_NPC(ch) && !IS_SET(ch->act2, ACT2_LYCANTH)
	   && number_range(1,2000) == 2000
	   && dice(1,50) == 50
	   && ch->in_room !=NULL)
	{
	  /* A mob catching this from a dice roll in the tick is not news,
	     and it fired often enough to bury what was. */
	  SET_BIT(ch->act2, ACT2_LYCANTH);
	  ch->timer = 500;
	}

	if(IS_AFFECTED2(ch, AFF2_NO_RECOVER) )
	{
	  if( is_affected( ch, skill_lookup("nightmare") ) )
	  {
	   if( ch->position == POS_SLEEPING)
	   {
	    send_to_char("A terrifying creature pounces on you!\n\r",ch);
	    send_to_char("You wake up screaming, realizing it was just a dream.\n\r",ch);
	    ch->position = POS_STANDING;
	    act("$n wakes up screaming!", ch, NULL, NULL, TO_ROOM);
	   }
	   else
	   {
	     send_to_char("You see a ghastly monster charging at you!\n\r",ch);
	     send_to_char("You try to fend it off, then realize,",ch);
	     send_to_char(" it's just your shadow.\n\r",ch);
	     act("$n is jumping at shadows.",ch,NULL,NULL,TO_ROOM);
	   }
	  }
	}

	if(!IS_NPC(ch) && ch->in_room != NULL && IS_SET(ch->in_room->room_flags, ROOM_AFFECTED_BY) )
	{
	   ROOM_INDEX_DATA *trap_room = ch->in_room;

	   room_affect(ch,ch->in_room, 10);
	   /* room_affect() may kill ch via a trap (STINKING_CLOUD/VOLCANIC/SHOCKER):
	    * a player is then in the death room, not nowhere, so ask the room. */
	   if ( gone_after_blow( ch, trap_room ) )
	       continue;
	}


	if( IS_AFFECTED2( ch, AFF2_MADNESS ) )
	{
	 if( is_affected(ch, skill_lookup("cause madness") ) )
	 {
	  int pick_madness;
	  char buf[MAX_STRING_LENGTH];

	  pick_madness = number_range(1,28);

	  switch( pick_madness )
	  {
		case 1:
		     act("$n feels like running!",ch,NULL,NULL,TO_ROOM);
		     act("You feel like running!",ch,NULL,NULL,TO_CHAR);
		     do_run(ch,"north");
		     break;
		case 2:
		     snprintf( buf, sizeof(buf),"BUGS! There are BUGS EVERYWHERE!!!");
		     do_shout(ch,buf);
		     act("$n madly begins stomping around the room.",ch,NULL,NULL,TO_ROOM);
		     act("In a vain attempt, you try to exterminate all bugs in the world.",ch,NULL,NULL,TO_CHAR);
		     break;
		case 3:
		     snprintf( buf, sizeof(buf),"I'm trapped in this room! AHHHHHHHHHH!!!");
		     do_say(ch,buf);
		     act("$n sits down and bursts into tears.",ch,NULL,NULL,TO_ROOM);
		     act("You sit down and burst into tears!.",ch,NULL,NULL,TO_CHAR);
		     ch->position = POS_SITTING;
		     break;
		case 4:
		     snprintf( buf, sizeof(buf),"You know, it's much too warm in this room!");
		     do_say(ch,buf);
		     snprintf( buf, sizeof(buf),"Being naked is way cooler!");
		     do_say(ch,buf);
		     do_remove(ch,"all");
		     act("$n dances around the room naked!",ch,NULL,NULL,TO_ROOM);
		     act("You dance around the room naked!",ch,NULL,NULL,TO_CHAR);
		     break;
		case 5:
		     act("$n yawns.",ch,NULL,NULL,TO_ROOM);
		     act("You yawn.....must be tired",ch,NULL,NULL,TO_CHAR);
		     do_sleep(ch,"");
		     act("$n snores loudly.",ch,NULL,NULL,TO_ROOM);
		     break;
		case 6:
		     snprintf( buf, sizeof(buf),"You know, God smells like cheese.");
		     do_say(ch,buf);
		     break;
		case 7:
		     snprintf( buf, sizeof(buf),"This place needs more ferns, I CAN'T STAND IT!");
		     do_say(ch,buf);
		     snprintf( buf, sizeof(buf),"I'm outta here!");
		     do_say(ch,buf);
		     recall_char_to_temple(ch);
		     break;
		case 8:
		     snprintf( buf, sizeof(buf),"THE COLORS!!! THE COLORS!!!");
		     do_say(ch,buf);
		     break;
		case 9:
		     act("$n stares off into space as a tiny drop of spit travels down $s chin.",ch,NULL,NULL,TO_ROOM);
		     act("Your mind begins to wander as you begin contemplating the complexities of fungi.",ch,NULL,NULL,TO_CHAR);
		     break;
		case 10:
		     snprintf( buf, sizeof(buf),"I'm a little teapot");
		     do_music(ch,buf);
		     act("$n assumes the standard teapot position.",ch,NULL,NULL,TO_ROOM);
		     act("You do your very best teapot impersonation.",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"Short and Stout");
		     do_music(ch,buf);
		     act("$n squats down and then stands up.",ch,NULL,NULL,TO_ROOM);
		     act("You quickly squat and stand",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"Here is my handle, and here is my spout");
		     do_music(ch,buf);
		     act("$n wiggles $s left elbow and then $s right arm.",ch,NULL,NULL,TO_ROOM);
		     act("You show everyone your handle and then your spout.",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"When I get all steamed up, hear me shout");
		     do_music(ch,buf);
		     snprintf( buf, sizeof(buf),"Just TIP me over and pour me out!");
		     do_music(ch,buf);
		     act("$n leans towards $s right.",ch,NULL,NULL,TO_ROOM);
		     act("You lean towards your right.",ch,NULL,NULL,TO_CHAR);
		     break;
		case 11:
		     act("$n presses $s nose, and $s tongue sticks out.",ch,NULL,NULL,TO_ROOM);
		     act("You press your nose and are amazed when your tongue sticks out in response",ch,NULL,NULL,TO_CHAR);
		     act("$n pulls $s left ear, and $s tongue slides to the left.",ch,NULL,NULL,TO_ROOM);
		     act("You pull your left ear and your tongue slides to the left",ch,NULL,NULL,TO_CHAR);
		     act("$n pulls $s right ear, and $s tongue slides to the right.",ch,NULL,NULL,TO_ROOM);
		     act("You pull your right ear and your tongue slides to the right",ch,NULL,NULL,TO_CHAR);
		     act("$n pulls both ears and $s tongue slips back into $s mouth.",ch,NULL,NULL,TO_ROOM);
		     act("You pull on both ears and your tongue magically returns to your mouth",ch,NULL,NULL,TO_CHAR);
		     break;
		case 12:
		     snprintf( buf, sizeof(buf),"I used to have several problems, but I'm feeling much better now.");
		     do_shout(ch,buf);
		     break;
		case 13:
		     act("$n begins grooming the insects from your hair and eats them.",ch,NULL,NULL,TO_ROOM);
		     act("Suddenly hungry, you begin removing the bugs from everyone's hair and eat them",ch,NULL,NULL,TO_CHAR);
		     break;
		case 14:
		     act("$n suddenly freezes up and refuses to move until you oil $m.",ch,NULL,NULL,TO_ROOM);
		     act("You suddenly feel rusty and request to be oiled.",ch,NULL,NULL,TO_CHAR);
		     break;
		case 15:
		     act("$n sits down crosslegged and begins weaving a basket from stray bits of straw.",ch,NULL,NULL,TO_ROOM);
		     act("You sit down and begin weaving a basket like the ones you made in the asylum.",ch,NULL,NULL,TO_CHAR);
		     ch->position = POS_SITTING;
		     break;
		case 16:
		     act("$n stares dreamily at you, completely lost in your eyes.",ch,NULL,NULL,TO_ROOM);
		     act("Suddenly very selfconscious, you realize everyone is staring at you!",ch,NULL,NULL,TO_CHAR);
		     break;
		case 17:
		     snprintf( buf, sizeof(buf),"AHHHHHH!!! THEY'RE AFTER MEEEEE!!!!");
		     do_shout(ch,buf);
		     act("You must escape NOW!",ch,NULL,NULL,TO_CHAR);
		     do_run(ch,"north");
		     break;
		case 18:
		     act("$n sits in a pot of water, farts, and begins biting at the bubbles!",ch,NULL,NULL,TO_ROOM);
		     act("You decide to soak your saddle sore behind in a nice pot of water... Ahhh!",ch,NULL,NULL,TO_CHAR);
		     break;
		case 19:
		     act("$n beings rolling around on the ground screaming wildly!",ch,NULL,NULL,TO_ROOM);
		     act("Feeling a sudden pain in your head, you realize in horror that they've returned!",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"OH, MY GAWD, THEY'RE EATING MY BRAIN!!!  NOOOOO!!!");
		     do_shout(ch,buf);
		     break;
		case 20:
		     act("$n smiles proudly and points to $s head.",ch,NULL,NULL,TO_ROOM);
		     act("You proudly call attention to your new hairdoo.",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"I have big pink foam curlers all over my head!");
		     do_say(ch,buf);
		     break;
		case 21:
		     act("With a sudden look of panic, $n nervously searches the ground around $m.",ch,NULL,NULL,TO_ROOM);
		     snprintf( buf, sizeof(buf),"I seem to have misplaced my marbles, has anyone seen them?");
		     do_say(ch,buf);
		     break;
		case 22:
		     act("$n removes $s sword, and begins a slow, romantic waltz with the sword leading.",ch,NULL,NULL,TO_ROOM);
		     act("Now deeply in love, the two of you dance a beautiful waltz.",ch,NULL,NULL,TO_CHAR);
		     break;
		case 23:
		     act("$n sits down and begins counting $s fingers and toes.",ch,NULL,NULL,TO_ROOM);
		     act("Suddenly concerned that you may have lost one, you begin counting your fingers and toes.",ch,NULL,NULL,TO_CHAR);
		     ch->position = POS_SITTING;
		     break;
		case 24:
		     act("$n suddenly looks up and begins babbling to no one in particular.",ch,NULL,NULL,TO_ROOM);
		     act("Your long dead mentor appears before you and begins a lesson.",ch,NULL,NULL,TO_CHAR);
		     break;
		case 25:
		     act("$n quickly removes two ripe oranges from $s bag.",ch,NULL,NULL,TO_ROOM);
		     act("$n places an orange up to each of $s eyes.",ch,NULL,NULL,TO_ROOM);
		     snprintf( buf, sizeof(buf),"I'm a bug! I'm a Bug!!");
		     do_say(ch,buf);
		     act("Appalled, you realize that witch has turned you into an insect!",ch,NULL,NULL,TO_CHAR);
		     break;
		case 26:
		     act("$n looks at you through $s thumb and forefinger, while slowly pressing them together.",ch,NULL,NULL,TO_ROOM);
		     act("You are now a Giant!  You attempt to squash all the tiny ant-people in the room with your fingers.",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"I'm squishing you! Squish.. Squish.. Squish..");
		     do_say(ch,buf);
		     break;
		case 27:
		     act("$n begins to act out Swan Lake singlehandedly.. my, what grace!",ch,NULL,NULL,TO_ROOM);
		     act("Suddenly you find yourself on stage performing the ToC production of Swan Lake!",ch,NULL,NULL,TO_CHAR);
		     break;
		case 28:
		     act("$n frantically claws at $s face and screams horribly!",ch,NULL,NULL,TO_ROOM);
		     act("You're most favored pet hampster begins to violently claw at your eyes!!!",ch,NULL,NULL,TO_CHAR);
		     snprintf( buf, sizeof(buf),"My Eyes! My Eyes! My Hamster's Gone Mad!!! Aaaaaahhhhh");
		     do_shout(ch,buf);
		     break;
	  }
	 }
	}


	if ( ch->position >= POS_STUNNED )
	{
	   if( !IS_AFFECTED2( ch, AFF2_NO_RECOVER ) )
	   {
	    if ( ch->hit  < ch->max_hit )
		ch->hit  += hit_gain(ch);
	    else
		ch->hit = ch->max_hit;

	    if ( ch->mana < ch->max_mana )
		ch->mana += mana_gain(ch);
	    else
		ch->mana = ch->max_mana;

	    if ( ch->move < ch->max_move )
		ch->move += move_gain(ch);
	    else
		ch->move = ch->max_move;
	   }
	}


	if ( ch->position == POS_STUNNED )
	    update_pos( ch );

        if ( !IS_NPC(ch) && ch->level < LEVEL_IMMORTAL )
        {
            OBJ_DATA *light_obj;

            if ( ( light_obj = get_eq_char( ch, WEAR_LIGHT ) ) != NULL
            &&   light_obj->item_type == ITEM_LIGHT
            &&   light_obj->value[2] > 0 )
            {
                if ( --light_obj->value[2] == 0 && ch->in_room != NULL )
                {
                    --ch->in_room->light;
                    act( "$p goes out.", ch, light_obj, NULL, TO_ROOM );
                    act( "$p flickers and goes out.", ch, light_obj, NULL, TO_CHAR );
                    extract_obj( light_obj );
                }
                else if ( light_obj->value[2] <= 5 && ch->in_room != NULL)
                    act("$p flickers.",ch,light_obj,NULL,TO_CHAR);
            }

	    if (IS_IMMORTAL(ch))
		ch->timer = 0;

//	    if ( ++ch->timer > 8 && ch->in_room != get_room_index(9) )
//	    {
//		if ( ch->was_in_room == NULL && ch->in_room != NULL
//		&& !IS_SET(ch->in_room->room_flags,ROOM_JAIL) )
//		{
//		    ch->was_in_room = ch->in_room;
//		    if ( ch->fighting != NULL )
//			stop_fighting( ch, true );
//
//		    act( "$n disappears into the void.",
//			ch, NULL, NULL, TO_ROOM );
//		    send_to_char( "You disappear into the void.\n\r", ch );
//		    if (ch->level > 3)
//			save_char_obj( ch );
//		    char_from_room( ch );
//		    char_to_room( ch, get_room_index( ROOM_VNUM_LIMBO ) );
//		    ch->pcdata->lmb_timer = 30;
//		}
//	    }

	    gain_condition( ch, COND_DRUNK,  -1 );
	    /* hunger_thirst_tick says what hunger and thirst at 0 mean, and
	       does what they do. */
	    condition_change( ch, COND_FULL,   -1, false );
	    condition_change( ch, COND_THIRST, -1, false );
	    hunger_thirst_tick( ch );

               if (ch->pcdata->condition[COND_DRUNK] == 25)
               send_to_char("You start to feel a little less drunk.\n\r",ch);

	}


        if ( !IS_NPC(ch) )
        {
            if ( ch->desc == NULL )
            {
                ch->timer++;

                if ( ch->level < LEVEL_IMMORTAL
                &&   ch->timer >= idle_purge_ticks( ch )
                &&   ch_quit == NULL
                &&   !body_is_switched_from( ch ) )
                {
                    ch_quit = ch;
                }
            }
            else if ( ch->level < LEVEL_IMMORTAL )
            {
                ch->timer++;
                afk_auto_check( ch );

                if ( ch->timer >= idle_purge_ticks( ch )
                &&   ch->was_in_room == NULL
                &&   ch->in_room != NULL
                &&   ch->in_room->vnum != ROOM_VNUM_LIMBO
                &&   !is_jailed( ch )
                &&   !IS_SET(ch->in_room->room_flags, ROOM_JAIL) )
                {
                    if ( ch->fighting != NULL )
                        stop_fighting( ch, true );

                    act( "$n disappears into the void.", ch, NULL, NULL, TO_ROOM );
                    send_to_char( "You disappear into the void.\n\r", ch );
                    save_char_obj( ch );

                    ch->was_in_room = ch->in_room;
                    char_from_room( ch );
                    char_to_room( ch, get_room_index( ROOM_VNUM_LIMBO ) );
                    act( "$n falls in from above.", ch, NULL, NULL, TO_ROOM );
                }
            }
        }

	ended[0] = '\0';
	was_max_hit = ch->max_hit;
	was_max_mana = ch->max_mana;
	was_max_move = ch->max_move;
	was_hit = ch->hit;
	/* Renewal mends at a tick out of a fight (abilities_round.c). */
	round_effects_tick( ch );
	for ( paf = ch->affected; paf != NULL; paf = paf_next )
	{
	    paf_next	= paf->next;
	    /* A round-length affect on someone fighting is counted by its
	       rounds, not the tick (abilities_round.c). */
	    if ( round_affect_holds( ch, paf ) )
		continue;
	    if ( paf->duration > 0 )
	    {
		paf->duration--;
		if (number_range(0,4) == 0 && paf->level > 0)
		  paf->level--;  /* spell strength fades with time */
	    }
	    else if ( paf->duration < 0 )
		;
	    else
	    {
		if ( paf_next == NULL
		||   paf_next->type != paf->type
		||   paf_next->duration > 0 )
		{
		    if ( paf->type > 0 && skill_table[paf->type].msg_off )
		    {
			send_to_char( skill_table[paf->type].msg_off, ch );
			send_to_char( "\n\r", ch );
		    }
		    if ( paf->type > 0 && skill_table[paf->type].name != NULL )
		    {
			if ( ended[0] != '\0' )
			    toc_strlcat( ended, ", ", sizeof(ended) );
			toc_strlcat( ended, skill_table[paf->type].name, sizeof(ended) );
		    }

		    if ( IS_NPC(ch) && IS_SET(paf->bitvector, AFF_CHARM) )
		    {
			ch->timer = 150;
		    }
		}
		/* The dominion shield and the bloody aura used to be swept
		   up here, and wrongly: the test was "still affected", not
		   "no longer affected", so it stripped the immunity while
		   the ward was standing. It never ran, because nothing
		   granted either affect. Both carry their immunity on the
		   affect itself now, through APPLY_IMMUNITY, so it lifts
		   with the ward and needs no sweeping. */
		affect_remove( ch, paf );
		expired = true;
		/* An iron skin sweep stood here, stripping a bash, pierce or
		   slash immunity from anyone not under iron skin whenever any
		   affect expired -- a golem's own, a blind wearing off. Iron
		   skin puts its immunity on the affect (APPLY_IMMUNITY), so
		   affect_remove lifts it and nothing needs sweeping. */

	    }
	}

	/* A buff that raised a maximum takes what it gave with it. The
	   regeneration above already ran this tick, so a TITANIC that ran out
	   here left its holder thousands of hit points over the new maximum
	   until the next tick -- or for good under AFF2_NO_RECOVER -- and the
	   play journal's check read it as an anomaly. Only expiry clamps:
	   affect_join and a recast remove and re-add, and must not cost the
	   pool in between. */
	if ( expired )
	{
	    if ( ch->hit  > ch->max_hit )  ch->hit  = ch->max_hit;
	    if ( ch->mana > ch->max_mana ) ch->mana = ch->max_mana;
	    if ( ch->move > ch->max_move ) ch->move = ch->max_move;
	}

	/* What wore off, and what it did to the maxima: the 5474-of-924
	   anomaly on 2026-10-22 was a TITANIC running out, and nothing in
	   any log said so. One line a tick, watched characters only. */
	if ( expired && !IS_NPC(ch) && ended[0] != '\0' )
	{
	    char change[MAX_INPUT_LENGTH];
	    char part[80];

	    change[0] = '\0';
	    if ( was_max_hit != ch->max_hit )
	    {
		snprintf( part, sizeof(part), "; max hp %d -> %d", was_max_hit, ch->max_hit );
		toc_strlcat( change, part, sizeof(change) );
	    }
	    if ( was_max_mana != ch->max_mana )
	    {
		snprintf( part, sizeof(part), "; max mana %d -> %d", was_max_mana, ch->max_mana );
		toc_strlcat( change, part, sizeof(change) );
	    }
	    if ( was_max_move != ch->max_move )
	    {
		snprintf( part, sizeof(part), "; max moves %d -> %d", was_max_move, ch->max_move );
		toc_strlcat( change, part, sizeof(change) );
	    }
	    if ( was_hit != ch->hit )
	    {
		snprintf( part, sizeof(part), "; hp %d -> %d", was_hit, ch->hit );
		toc_strlcat( change, part, sizeof(change) );
	    }
	    watch_log( ch, "affects off: %s%s", ended, change );
	}

	/*
	 * Careful with the damages here,
	 *   MUST NOT refer to ch after damage taken,
	 *   as it may be lethal damage (on NPC).
	 */

	if (ch != NULL && is_affected(ch, gsn_plague))
	{
	    AFFECT_DATA *af, plague;
	    CHAR_DATA *vch;
	    int save, dam;

	    if (ch->in_room == NULL)
		continue;  /* skip char but keep processing others */

	    act("$n writhes in agony as plague sores erupt from $s skin.",
		ch,NULL,NULL,TO_ROOM);
	    send_to_char("You writhe in agony from the plague.\n\r",ch);
	    for ( af = ch->affected; af != NULL; af = af->next )
	    {
		if (af->type == gsn_plague)
		    break;
	    }

	    if (af == NULL)
	    {
		REMOVE_BIT(ch->affected_by,AFF_PLAGUE);
                continue;  /* affect strip done; skip char but keep processing others */
            }

            if (af->level == 1)
                continue;  /* no spread at level 1; skip char but keep processing others */
	    plague.type		= (sh_int)gsn_plague;
	    plague.level		= (sh_int)(af->level - 1);  /* U2: init before use */
	    plague.duration 	= (sh_int)(number_range(1,2 * plague.level));
	    plague.location		= APPLY_STR;
	    plague.modifier 	= -5;
	    plague.bitvector 	= AFF_PLAGUE;
	    plague.bitvector2   = 0;

	    for ( vch = ch->in_room->people; vch != NULL; vch = vch->next_in_room)
	    {
		switch(check_immune(vch,DAM_DISEASE))
		{
		    case(IS_NORMAL) 	: save = af->level - 4;	break;
		    case(IS_IMMUNE) 	: save = 0;		break;
		    case(IS_RESISTANT) 	: save = af->level - 8;	break;
		    case(IS_VULNERABLE)	: save = af->level; 	break;
		    default			: save = af->level - 4;	break;
		}

		if (save != 0 && !saves_spell(save,vch) && !IS_IMMORTAL(vch)
		&&  !IS_AFFECTED(vch,AFF_PLAGUE) && number_bits(4) == 0)
		{
		    send_to_char("You feel hot and feverish.\n\r",vch);
		    act("$n shivers and looks very ill.",vch,NULL,NULL,TO_ROOM);
		    affect_join(vch,&plague);
		}
	    }

	    dam = UMIN(ch->level,5);
	    /* Fever wears the pools down, never below empty. */
	    ch->mana = UMAX( 0, ch->mana - dam );
	    ch->move = UMAX( 0, ch->move - dam );
	    /* Nothing harms a Hyrule creature that cannot be hurt yet. */
	    if ( !hyrule_shrugs_off( ch ) )
		damage( ch, ch, dam, gsn_plague,DAM_DISEASE);
	}
	else if ( ch != NULL && IS_AFFECTED(ch, AFF_POISON) )
	{
	    act( "$n shivers and suffers.", ch, NULL, NULL, TO_ROOM );
	    send_to_char( "You shiver and suffer.\n\r", ch );
	    {
	        ROOM_INDEX_DATA *poisoned_in = ch->in_room;

	        if ( !hyrule_shrugs_off( ch ) )
	            damage( ch, ch, dice(2,4), gsn_poison, DAM_POISON );
	        if ( gone_after_blow( ch, poisoned_in ) )
	            continue;  /* killed: an extracted mobile must not be touched */
	    }
	    if(IS_SET(ch->imm_flags,IMM_POISON) )
	    {
	      REMOVE_BIT(ch->affected_by, AFF_POISON);
	      affect_strip(ch, gsn_poison);
	      send_to_char("Your body neutralizes the poison.\n\r",ch);
	    }
	}
	else if ( ch->position == POS_INCAP && number_range(0,1) == 0)
	{
	    damage( ch, ch, 1, TYPE_UNDEFINED, DAM_NONE );
	}
	else if ( ch->position == POS_MORTAL )
	{
	    damage( ch, ch, 1, TYPE_UNDEFINED, DAM_NONE);
	}
    }

    /*
     * Autosave and autoquit.
     * Check that these chars still exist.
     */
    FOR_EACH_CHARACTER( iter, ch )
    {

        /* Spread over the cycle by descriptor, so a full mud does not
           write every player file in the same tick. */
        if ( autosave_held )
            ;
        else if ( ch->desc != NULL
        &&   !IS_NPC(ch)
        &&   ch->level >= 1
        &&   ch->desc->descriptor % AUTOSAVE_CYCLE_TICKS == save_number )
            save_char_obj( ch );
        /* Switched or in a were-form: the descriptor is on the mobile and
           the player's own is NULL, so neither test above saw them and a
           long switch rolled back on a crash. save_char_obj follows
           desc->original to the player. */
        else if ( IS_NPC(ch) && ch->desc != NULL
        &&   ch->desc->original != NULL && !IS_NPC(ch->desc->original)
        &&   ch->desc->descriptor % AUTOSAVE_CYCLE_TICKS == save_number )
            save_char_obj( ch->desc->original );

        /* 4-hour session milestone: snapshot heroes/immortals once per
           session after they accumulate 4 hours of game play time. */
        if ( !IS_NPC(ch)
        &&   ch->level >= LEVEL_HERO
        &&   ch->pcdata->session_logon > 0
        &&   !ch->pcdata->snap_4h_done
        &&   (current_time - ch->pcdata->session_logon) >= 4 * 3600 )
        {
            ch->pcdata->snap_4h_done = TRUE;
            player_snapshot( ch->name );
        }

        if ( ch_quit != NULL && ch == ch_quit )
        {
            if ( ch->fighting != NULL )
                stop_fighting( ch, true );
            if ( ch->position < POS_STUNNED )
                ch->position = POS_STUNNED;
            /* do_quit computes session stats then calls save_char_obj itself;
               pre-saving here would create a stale snapshot with no stats. */
            do_quit( ch, "" );
            ch_quit = NULL;
        }
    }

    if ( ch_quit != NULL )
    {
        if ( ch_quit->fighting != NULL )
            stop_fighting( ch_quit, true );
        if ( ch_quit->position < POS_STUNNED )
            ch_quit->position = POS_STUNNED;
        /* do_quit computes session stats then calls save_char_obj itself;
           pre-saving here would create a stale snapshot with no stats. */
        do_quit( ch_quit, "" );
        ch_quit = NULL;
    }

    return;
}


/*
 * Update all objs.
 * This function is performance sensitive.
 */
/*
 * How long a character may idle before the void takes them, in ticks
 * of a minute each. Both branches of char_update use this -- link
 * dead, and connected but idle -- so it is the one place the answer
 * is worked out.
 *
 * Nobody gets less than half an hour. The old three minutes was not
 * long enough to answer a door, and players were losing sessions to
 * it; the owner doubled the whole table on 2026-11-30. Two minutes are
 * added per IDLE_LEVELS_PER_TICK levels on top of that, so the rope
 * grows with the character:
 *
 *   level     1   20   40   50   59
 *   minutes  30   38   46   50   52
 *
 * The third remort doubles the result, which is its named gift, and
 * is why a level 56 sits at 104 rather than 52. Remorting lengthens
 * the rope through level as well, because levels 54 to 59 exist only
 * by remorting.
 *
 * Level is clamped before it is divided. It is read from a player
 * file, and a bad one should cost a long idle timer rather than
 * something stranger.
 */
int idle_purge_ticks( CHAR_DATA *ch )
{
    int ticks;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return LINKDEAD_PURGE_TICKS;

    ticks = LINKDEAD_PURGE_TICKS
          + IDLE_TICKS_PER_STEP * ( URANGE( 0, ch->level, MAX_LEVEL ) / IDLE_LEVELS_PER_TICK );

    if ( ch->pcdata->num_remorts >= REMORTS_FOR_LONG_IDLE )
        ticks *= 2;

    return ticks;
}

/* Whether any player stands in the room, as the Hyrule chest reset asks. */
static bool room_has_player( ROOM_INDEX_DATA *room )
{
    CHAR_DATA *rch;

    for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        if ( !IS_NPC(rch) )
            return true;
    return false;
}

/* Whether a player's corpse is in its owner's keeping: carried by them,
   or inside something that is, however deep. */
static bool corpse_rots_with_owner( OBJ_DATA *corpse )
{
    OBJ_DATA *top = corpse;
    int depth = 0;

    if ( corpse->owner == NULL || corpse->owner[0] == '\0' )
        return false;
    while ( top->in_obj != NULL && ++depth <= 100 )     /* save.c's MAX_NEST */
        top = top->in_obj;
    return top->carried_by != NULL && !IS_NPC(top->carried_by)
        && !str_cmp( top->carried_by->name, corpse->owner );
}

/* Where a random portal (value[0] 1) may shift to at the turn of the hour. */
static bool portal_shift_room_ok( ROOM_INDEX_DATA *room )
{
    return !IS_SET(room->room_flags, ROOM_GODS_ONLY)
        && !IS_SET(room->room_flags, ROOM_IMP_ONLY)
        && !IS_SET(room->room_flags, ROOM_NEWBIES_ONLY);
}

/* An object in no room and on nobody, at any depth of containers: one
   kept in a stash (pcdata->stash), which is in the object list but
   nowhere in the world. */
static bool obj_held_nowhere( OBJ_DATA *obj )
{
    int depth;

    for ( depth = 0; obj != NULL && depth < 64; depth++ )
    {
        if ( obj->in_room != NULL || obj->carried_by != NULL )
            return false;
        obj = obj->in_obj;
    }
    return true;
}

void obj_update( void )
{
    OBJ_DATA *obj;
    AFFECT_DATA *paf, *paf_next;
    ROOM_INDEX_DATA *to_room;
    int toggle;
    char buf2[MAX_STRING_LENGTH];
    LIST_ITERATOR iter;
    
    /* Deferred extraction list - collect objects to extract, then extract after iteration.
     * This avoids modifying the object_list while iterating over it, which can cause segfaults.
     * Max 1000 objects to extract per tick should be more than enough.
     */
    OBJ_DATA *extract_list[OBJ_UPDATE_EXTRACT_MAX];
    int extract_count = 0;

    FOR_EACH_OBJECT( iter, obj )
    {
        CHAR_DATA *rch;
        char *message = NULL;

        /* go through affects and decrement */
	for ( paf = obj->affected; paf != NULL; paf = paf_next )
	{
	    paf_next    = paf->next;
	    if ( paf->duration > 0 )
	    {
		paf->duration--;
		if (number_range(0,4) == 0 && paf->level > 0)
		  paf->level--;  /* spell strength fades with time */
	    }
	    else if ( paf->duration < 0 )
		;
	    else
	    {
		if ( paf_next == NULL
		||   paf_next->type != paf->type
		||   paf_next->duration > 0 )
		{
		    if ( paf->type > 0 && skill_table[paf->type].msg_off )
		    {
			act_new_cstr( skill_table[paf->type].msg_off, obj->carried_by, obj,
				 NULL, POS_SLEEPING,TO_CHAR );
		    }
		}

			 affect_remove_obj( obj, paf );
		  }
	   }


	   /* -- added by Drakk for Eclipse -- */
	   if ( obj->timer <= 1
			 && (IS_SET(obj->extra_flags, ITEM_BOUNCE)
		|| IS_SET(obj->extra_flags, ITEM_TPORT) ) )
	  {
	   if(IS_SET(obj->extra_flags, ITEM_TPORT) )
	   {
	     if( (obj->carried_by != NULL) &&
		 !(IS_NPC(obj->carried_by) ) )
	     {
	       if( (IS_IMMORTAL( obj->carried_by) ) )
		  continue;
	       else
		  do_bounce( obj );
	     }
	     else
	       do_bounce( obj );
	   }
	   else
	   {
	     if( (obj->carried_by != NULL) &&
		 !(IS_NPC(obj->carried_by) ) )
	     {
		if( !IS_IMMORTAL( obj->carried_by) )
		{
		  REMOVE_BIT( obj->extra_flags, ITEM_BOUNCE);
		      obj->timer = 0;
		}
	     }
	     else
	       do_bounce( obj );
	   }
	   continue;
	  }

	/*
	 * A keyed chest left lying about locks itself again, and now and then
	 * grows a trap. Only one nobody is with: this ran on every container
	 * every tick, so a chest a player had just unlocked and opened could
	 * slam shut and lock before their GET -- and a keyed box in somebody's
	 * pack locked itself in their hands. Hyrule's Triforce chests showed
	 * it, failing in CI whenever a tick fell between OPEN and GET.
	 */
	if(obj->item_type == ITEM_CONTAINER
	&& obj->in_room != NULL && !room_has_player( obj->in_room ))
	{
	 if(obj->value[2] != 0 && obj->value[2] != -1
	 && obj->value[1] != 15 && obj->value[1] != 29)
	    obj->value[1] = 13;

	 if( obj->value[1] == 13
	  && number_percent () < 3
	  && dice (1,100) == 1)
	  {
	    char buf[MAX_STRING_LENGTH];

	    SET_BIT(obj->value[1], CONT_TRAPPED);
	    obj->value[4] = dice(1,10);
	    /* Where it lies and what it does (owner, 2026-11-12: it gave only
	       the object's vnum, never the room). */
	    snprintf( buf, sizeof(buf), "New %s trap on %s [object %d] in %s [room %d], %s.",
		      trap_kind_name( obj->value[4] ), obj->short_descr,
		      obj->pIndexData->vnum,
		      obj->in_room->name != NULL ? obj->in_room->name : "a room",
		      obj->in_room->vnum,
		      obj->in_room->area != NULL
		          ? area_shown_name( obj->in_room->area->name ) : "no area" );
	    wizinfo(buf,LEVEL_IMMORTAL);
	  }

	}

	if(obj->item_type == ITEM_PORTAL)
	{
	  switch(obj->value[0])
	  {
	   case 1:
	     if(time_info.hour == 6 || time_info.hour == 3)
	     {
	      /* Drawn from the rooms there are (review, 2026-11-12): vnum
	         guesses missed in a sparse world, and the last rejected one
	         was used anyway. */
	      if ( ( to_room = random_room_where( portal_shift_room_ok ) ) == NULL )
		  break;
	      obj->value[1] = to_room->vnum;
	     }
	      break;
	   case 2:
	       break;
	  }
	}

        /* Corpse rotting code - 9/22/98 Rico */
        toggle = 0;

        if(obj->item_type == ITEM_CORPSE_PC)
        {
            switch(obj->timer)
            {
              case 20:
                message = "$p begins to emit noxious odors.";
    free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"a stinking corpse");
                obj->short_descr = str_dup(buf2);
free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"A stinking corpse is lying here.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              case 15:
                message = "Flies begin buzzing around $p.";
free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"a rotting corpse");
                obj->short_descr = str_dup(buf2);
 free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"Flies are buzzing around a rotting corpse.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              case 10:
                message = "Maggots begin to eat away at $p.";
   free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"a very rotted corpse");
                obj->short_descr = str_dup(buf2);
 free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"Maggots are munching on a rotting corpse.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              case 5:
                message = "A rotted corpse decays into a skeleton.";
   free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"an old skeleton");
                obj->short_descr = str_dup(buf2);
free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"An old skeleton is lying here.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              default:
                break;
            }

           if (toggle == 1)
           {
             if ( obj->carried_by != NULL )
             {
                if (IS_NPC(obj->carried_by)
                &&  obj->carried_by->pIndexData->pShop != NULL)
                /* cost is copper; add_money takes gold. */
                adjust_coin_balance(obj->carried_by,
                                    obj->cost / 5, TYPE_COPPER);
                   else
                act( message, obj->carried_by, obj, NULL, TO_CHAR );
             }
                else if ( obj->in_room != NULL
                     &&      ( rch = obj->in_room->people ) != NULL )
             {
                if (! (obj->in_obj && obj->in_obj->pIndexData->vnum == OBJ_VNUM_PIT
                   && !CAN_WEAR(obj->in_obj,ITEM_TAKE)))
                {
                act( message, rch, obj, NULL, TO_ROOM );
                act( message, rch, obj, NULL, TO_CHAR );
                }
             }
           }
        }

        toggle = 0;

        if(obj->item_type == ITEM_CORPSE_NPC)
        {
            switch(obj->timer)
            {
              case 5:
                message = "$p begins to emit noxious odors.";
  free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"a stinking corpse");
                obj->short_descr = str_dup(buf2);
free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"A stinking corpse is lying here.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              case 4:
                message = "Flies begin buzzing around $p.";
  free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"a rotting corpse");
                obj->short_descr = str_dup(buf2);
free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"Flies are buzzing around a rotting corpse.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              case 3:
                message = "Maggots begin to eat away at $p.";
  free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"a very rotted corpse");
                obj->short_descr = str_dup(buf2);
    free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"Maggots are munching on a rotting corpse.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              case 2:
                message = "A rotted corpse decays into a skeleton.";
  free_string(obj->short_descr);
                snprintf( buf2, sizeof(buf2),"an old skeleton");
                obj->short_descr = str_dup(buf2);
free_string(obj->description);
                snprintf( buf2, sizeof(buf2),"An old skeleton is lying here.");
                obj->description = str_dup(buf2);
                toggle = 1;
                break;
              default:
                break;
            }

          if (toggle == 1)
          {
             if ( obj->carried_by != NULL )
             {
                if (IS_NPC(obj->carried_by)
                &&  obj->carried_by->pIndexData->pShop != NULL)
                /* cost is copper; add_money takes gold. */
                adjust_coin_balance(obj->carried_by,
                                    obj->cost / 5, TYPE_COPPER);
                   else
                act( message, obj->carried_by, obj, NULL, TO_CHAR );
             }
                else if ( obj->in_room != NULL
                     &&      ( rch = obj->in_room->people ) != NULL )
             {
                if (! (obj->in_obj && obj->in_obj->pIndexData->vnum == OBJ_VNUM_PIT
                   && !CAN_WEAR(obj->in_obj,ITEM_TAKE)))
                {
                act( message, rch, obj, NULL, TO_ROOM );
                act( message, rch, obj, NULL, TO_CHAR );
                }
             }
          }
       }


	/* Herbs and spell components no longer rot (owner, 2026-11-13); one
	   laid or carried before then loses its old twelve-hour clock. */
	if ( obj->timer > 0 && is_forage_obj( obj ) )
	    obj->timer = 0;

	/* Nothing in a stash runs out (review, 2026-11-12). STASH refuses
	   anything on a timer, but a file can still bring one in, and one
	   that expired here was extracted while the stash list still held
	   it -- and a bottle there was "opened" with nobody to open it. It
	   keeps its timer until it is taken out. */
	if ( obj->timer > 0 && obj_held_nowhere( obj ) )
	    continue;

	if ( obj->timer <= 0 || --obj->timer > 0 )
	    continue;

	/* Heated items cool down and become wearable again -- don't extract. */
	if ( IS_OBJ_STAT(obj, ITEM_HEATED) )
	{
	    REMOVE_BIT( obj->extra_flags, ITEM_HEATED );
	    obj->timer = 0;
	    if ( obj->carried_by != NULL )
	        act( "$p has cooled down and can be worn again.", obj->carried_by, obj, NULL, TO_CHAR );
	    continue;
	}

	switch ( obj->item_type )
	{
	default:              message = "$p crumbles into dust.";  break;
	case ITEM_FOUNTAIN:   message = "$p dries up.";         break;
	case ITEM_SOUL_CONTAINER:
	     if(obj->trapped != NULL)
	       message = "$p shatters in a cloud of smoke, it's prisoner free.";
	     else
	       message = "A puff of smoke appears as $p shatters.";
	break;
	case ITEM_CORPSE_NPC:
	     /* A dungeon creature's corpse leaves what nobody looted on the
	        floor, to lie there until the floor is gone (owner, Dec 3,
	        2026); elsewhere it goes with the corpse, as ever. */
	     if ( obj->contains != NULL && obj->in_room != NULL
	     &&   dungeon_room( obj->in_room ) )
	         message = "$p decays into dust, leaving what it held on the ground.";
	     else
	         message = "$p decays into dust.";
	     break;
	case ITEM_CORPSE_PC:  message = "$p decays into dust."; break;
	case ITEM_FOOD:       message = "$p decomposes.";	break;
	case ITEM_POTION:     message = "$p has evaporated from disuse.";
								break;
	case ITEM_SCUBA_GEAR: message = "$p gives out its last breath of oxygen.";
								break;
	case ITEM_PORTAL: message = "$p implodes into nonexistence.";
								break;
	case ITEM_HERB:   message = "$p withers and dies.";
							break;
	case ITEM_SPELL_COMPONENT: message = "$p disintegrates into nothingness.";
							break;
	}

	if ( obj->carried_by != NULL )
	{
	    if (IS_NPC(obj->carried_by)
	    &&  obj->carried_by->pIndexData->pShop != NULL)
		/* cost is copper; add_money takes gold. */
		adjust_coin_balance(obj->carried_by,
		                    obj->cost / 5, TYPE_COPPER);
	    else
		act( message, obj->carried_by, obj, NULL, TO_CHAR );
	}
	else if ( obj->in_room != NULL
	&&      ( rch = obj->in_room->people ) != NULL )
	{
	    if (! (obj->in_obj && obj->in_obj->pIndexData->vnum == OBJ_VNUM_PIT
		   && !CAN_WEAR(obj->in_obj,ITEM_TAKE)))
	    {
		act( message, rch, obj, NULL, TO_ROOM );
		act( message, rch, obj, NULL, TO_CHAR );
	    }
	}

	if(IS_SET(obj->extra_flags, ITEM_ADD_AFFECT) &&
	    obj->wear_loc > 0 )
	{

	  CHAR_DATA *ch;

	  ch = obj->carried_by;

	  if ( ch != NULL )
	  {
	  if(IS_SET(obj->extra_flags2, ITEM2_ADD_INVIS) &&
	    !is_affected(ch,skill_lookup("invis") ) )
	  {
	      send_to_char("You slowly fade into existence.\n\r",ch);
	      REMOVE_BIT(ch->affected_by, AFF_INVISIBLE);
	      act("$n fades into existence.", ch, NULL,NULL,TO_ROOM);
	  }

	  if(IS_SET(obj->extra_flags2, ITEM2_ADD_DETECT_INVIS) &&
	    !is_affected(ch,skill_lookup("detect invis") ) )
	  {
	    send_to_char("You lose the ability to see the invisible.\n\r",ch);
	    REMOVE_BIT(ch->affected_by, AFF_DETECT_INVIS);
	  }

	  if(IS_SET(obj->extra_flags2, ITEM2_ADD_FLY) &&
	    !is_affected(ch,skill_lookup("fly") ) )
	  {
	    send_to_char("You float back down to the ground.\n\r",ch);
	    REMOVE_BIT(ch->affected_by, AFF_FLYING);
	  }
	  } /* end if (ch != NULL) */
	}

	if ( obj->item_type == ITEM_CORPSE_NPC && obj->contains != NULL
	&&   obj->in_room != NULL && dungeon_room( obj->in_room ) )
	{
	    OBJ_DATA *t_obj, *next_obj;

	    for ( t_obj = obj->contains; t_obj != NULL; t_obj = next_obj )
	    {
		/* Untouched as it lay in the corpse (dungeon_corpse_untouched)
		   or a player's, put in since: obj_from_obj clears the mark,
		   so it is kept across the spill. A player's goes out with
		   the floor's end, untouched loot with the floor. */
		bool untouched = t_obj->dungeon_spill;

		next_obj = t_obj->next_content;
		obj_from_obj( t_obj );
		obj_to_room( t_obj, obj->in_room );
		t_obj->dungeon_spill = untouched;
	    }
	}

	/* A player's corpse at the end of its week: what it held is kept in
	   its history before it spills (corpses.c). */
	if (obj->item_type == ITEM_CORPSE_PC)
	    corpse_registry_touched( obj, "it rotted away" );

	if (obj->item_type == ITEM_CORPSE_PC && obj->contains)
	{   /* save the contents */
	    OBJ_DATA *t_obj, *next_obj;

	    for (t_obj = obj->contains; t_obj != NULL; t_obj = next_obj)
	    {
		next_obj = t_obj->next_content;
		obj_from_obj(t_obj);

		/* Nothing bound in Hyrule spills for somebody else to take:
		   it goes with the corpse, in its history, unless the corpse
		   rots in its owner's own keeping (audit, 2026-11-10) --
		   carried, or in a bag they carry, at any depth: the
		   corpse's own carried_by is NULL inside a bag (review,
		   2026-11-10). */
		if ( !corpse_rots_with_owner( obj ) )
		{
		    if ( hyrule_bound_object( t_obj ) )
		    {
			extract_obj( t_obj );
			continue;
		    }
		    hyrule_destroy_bound_within( t_obj );
		}

		/* One of these, as stock ROM chains them. Without the elses a
		   corpse rotting in someone's hands or inside a container gave
		   its contents to the carrier and then, finding no room,
		   destroyed them: a player who carried their own corpse lost
		   everything in it when it rotted. */
		if (obj->in_obj) /* in another object */
		    obj_to_obj(t_obj,obj->in_obj);
		else if (obj->carried_by)  /* carried */
		    obj_to_char(t_obj,obj->carried_by);
		else if (obj->in_room == NULL)  /* nowhere at all */
		    extract_obj(t_obj);
		else /* to a room */
		    obj_to_room(t_obj,obj->in_room);
	    }
	}

	/* Defer extraction until after iteration to avoid segfault. One
	   past the limit decays on the next tick instead of never: its timer
	   had already reached 0, and a 0 timer is never counted again. */
	if (extract_count < OBJ_UPDATE_EXTRACT_MAX)
	    extract_list[extract_count++] = obj;
	else
	    obj->timer = 1;
    }

    /* Now safely extract all collected objects outside the iteration loop.
       Each comes out of whatever holds it first. A mobile's corpse takes
       its contents with it, and a rot-death item inside one can expire on
       the same tick: extracted again after the corpse had freed it, it
       went onto the free list twice and the next two objects created
       shared one block of memory. */
    {
        int i;
        for (i = 0; i < extract_count; i++)
        {
            /* A bottle that shatters with age sets its prisoner free
               where it stood -- an act of play, unlike extract_obj,
               which destroys what a bottle holds (captive_dispose).
               Before obj_from_obj, which would leave it nowhere. */
            if ( extract_list[i]->trapped != NULL )
                char_from_obj( extract_list[i] );
            if ( extract_list[i]->in_obj != NULL )
                obj_from_obj( extract_list[i] );
        }
        for (i = 0; i < extract_count; i++)
        {
            extract_obj( extract_list[i] );
        }
    }

    return;
}

/*
 * room_update - updates both rivers and teleporting rooms.
 *     rooms should not be both teleporting and river!
 */
void room_update( void )
{
    TELEPORT_ROOM_DATA *pRoom, *pRoomNext;

    for (pRoom = teleport_room_list; pRoom != NULL; pRoom = pRoomNext)
    {
	pRoomNext = pRoom->next;

	if (pRoom->room->people == NULL)
	{
	    pRoom->timer = pRoom->speed;
	    continue;
	}

	pRoom->timer--;

	if (pRoom->timer <= 0)
	{
	    pRoom->timer = pRoom->speed;

	    if(IS_SET(pRoom->room->room_flags, ROOM_TELEPORT))
	    {
		/* Move everything to the new room */
		CHAR_DATA *pChar, *pCharNext;
		OBJ_DATA  *pObj,  *pObjNext;
		ROOM_INDEX_DATA * to_room;

		to_room = get_room_index(pRoom->to_room);

		if ( to_room == NULL )
		    continue;   /* one misconfigured room, not every one after it; was: misconfigured teleport room -- skip this tick */

		for (pChar = pRoom->room->people; pChar != NULL;
			pChar = pCharNext)
		{
		    pCharNext = pChar->next_in_room;

		    if(IS_SET(pChar->act2, ACT2_NO_TPORT) )
		       continue;

		    char_from_room( pChar );
		    char_to_room( pChar, to_room );

		    if (pRoom->visible)
			do_look(pChar, "");
		}

		for (pObj = pRoom->room->contents; pObj != NULL;
			pObj = pObjNext)
		{
		    pObjNext = pObj->next_content;

		    if(IS_SET(pObj->extra_flags2, ITEM2_NO_TPORT) )
			continue;

		    obj_from_room(pObj);
		    obj_to_room(pObj, to_room);
		}
	    }
	    else if(IS_SET(pRoom->room->room_flags, ROOM_RIVER))
	    {
		CHAR_DATA *pChar, *pCharNext;
                EXIT_DATA *pexit;
                ROOM_INDEX_DATA * to_room;

                pexit = pRoom->room->exit[pRoom->to_room];
                if (pexit == NULL || pexit->u1.to_room == NULL)
                    continue;  /* misconfigured river room -- skip this room */
                to_room = pexit->u1.to_room;

                for (pChar = pRoom->room->people; pChar != NULL;
                        pChar = pCharNext)
		{
		    pCharNext = pChar->next_in_room;

		    if (!IS_AFFECTED(pChar, AFF_FLYING))
		    {
			send_to_char("You drift with the current.\n\r",pChar);
			char_from_room( pChar );
			char_to_room( pChar, to_room );
			do_look(pChar, "");
		    }
		}
	    }
	}
    }
}


/*
 * Hey lets be balls nasty now and have real deathtraps.
 */

void dtrap_update( void )
{
    CHAR_DATA *ch;
    char buf[MAX_STRING_LENGTH];
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, ch )
    {

        if(!IS_NPC(ch)
        && !IS_IMMORTAL(ch)
	&& ch->in_room != NULL
	&& IS_SET(ch->in_room->room_flags, ROOM_DT) )
	{
	    do_look( ch,"" );


	    if( ch->position == POS_STANDING && ch->hit > 20 )
	     	{
		    ch->position = POS_RESTING;
		    ch->hit /= 2;
		    send_to_char("Your fate has been sealed!\n\r",ch);
		}
		else
		{
		    ch->hit = 1;
		    send_to_char("As you step into the room the floor suddenly falls away...\n\r",ch);
		    send_to_char("beneath your feet, you plummet for several yards...\n\r",ch);
		    send_to_char("and are impaled upon several spikes!\n\r",ch);
		    send_to_char("You have been KILLED!!!\n\r",ch);
                    snprintf( buf, sizeof(buf),"%s has walked into a DT [Room %d].",ch->name,ch->in_room->vnum);
                    wizinfo(buf, LEVEL_IMMORTAL);
                    log_string(buf);

		    achievement_record_event(ch,
		        ACHIEVEMENT_EVENT_DEATH_TRAP, true);
		    raw_kill(ch, ch);
		}
	}
    }
}

/* ok lets have writable bans now :) */

void ban_update( void )
{
    FILE *fp;
    BAN_DATA *pban;

    reserve_release();

    /* Written aside and renamed over: a crash mid-write truncated the
       ban list in place and lifted every ban. */
    if( !(fp = fopen( BAN_FILE ".tmp", "w" ) ) ) {
	bug( "Ban_update: fopen of BAN_FILE failed",0);
	fpReserve = fopen( NULL_FILE, "r" );
	return;
    }

    for( pban = ban_list; pban; pban = pban->next )
	fprintf( fp,"%s~\n", pban->name );

    temp_file_commit( fp, BAN_FILE ".tmp", BAN_FILE );
    fpReserve = fopen( NULL_FILE, "r" );

    return;

}

void do_lycanthropy(CHAR_DATA *ch, char *argument)
{
     UNUSED_PARAM(argument);
     CHAR_DATA * mob = NULL;
     int counter = 0, ac = 0;
/*     char buf[MAX_STRING_LENGTH];*/
    if( IS_IMMORTAL(ch) || ch->desc == NULL || ch->in_room == NULL)
      return;

    if( !LYCANTHROPY_ENABLED )
    {
      /* Anyone caught out in were form when this was switched off still
         needs putting back into their own body. */
      if( IS_SWITCHED(ch) && IS_SET(ch->act2, ACT2_LYCANTH) )
        do_return(ch,"");
      return;
    }

    if(weather_info.moon_place == MOON_UP &&
       (time_info.hour > 18 || time_info.hour < 7) )
    {
      if(weather_info.moon_phase != MOON_FULL)
	return;

      if(IS_SWITCHED(ch) )
	  return;


      if(ch->were_shape.name == NULL)
	return;

      {
        MOB_INDEX_DATA *were_mob_idx = get_mob_index(ch->were_shape.mob_vnum);
        if (were_mob_idx == NULL)
            return;
        mob = create_mobile(were_mob_idx);
      }
      if (mob == NULL)
          return;
      char_to_room(mob,ch->in_room);
      mob->perm_stat[0] = (sh_int)(UMIN(MAX_STAT,dice(ch->level/10, ch->were_shape.str) + ch->were_shape.factor));
      mob->perm_stat[3] = (sh_int)(UMIN(MAX_STAT,dice(ch->level/10, ch->were_shape.dex) + ch->were_shape.factor));
      mob->perm_stat[4] = (sh_int)(UMIN(MAX_STAT,dice(ch->level/10, ch->were_shape.con) + ch->were_shape.factor));
      mob->perm_stat[1] = (sh_int)(UMIN(MAX_STAT,dice(ch->level/10, ch->were_shape.intel) + ch->were_shape.factor));
      mob->perm_stat[2] = (sh_int)(UMIN(MAX_STAT,dice(ch->level/10, ch->were_shape.wis) + ch->were_shape.factor));
      mob->hitroll      = (sh_int)(dice(10,  ch->were_shape.factor));
      mob->damroll      = (sh_int)(dice(10,  ch->were_shape.factor));
      mob->level        = (sh_int)(UMIN(ch->level,dice(10,  ch->level/5) ));
      if(mob->level > 55)
	mob->level = 55;
      mob->hit          = (int)(dice(ch->level, ch->were_shape.hp));
      mob->max_hit      = (int)(dice(ch->level, ch->were_shape.hp));
      for(ac = 0; ac < 4; ac++)
	 mob->armor[ac] = ch->armor[ac] * 3/4;

      SET_BIT(mob->act2, ACT2_LYCANTH);

      /*
       * The beast no longer starts the night holding copies of what it
       * held last time. do_return hands its belongings back to the player
       * now, so re-creating them here would mint a second set every full
       * moon. Anything the player wants to take into the night, the beast
       * can pick up.
       */

	/* need to alter handler.c can_carry_n for were_shape can_carry */

      do_switch(ch,mob->name);
    }
    else  /* MOON_DOWN */
    {
      if(!IS_IMMORTAL(ch) && IS_SWITCHED(ch) )
      {
         /* do_return carries the beast's belongings back to the body, so
            there is nothing to remember by number any more. Clear what
            older saves left behind so it cannot be re-created. */
         for ( counter = 0; counter < 4; counter++ )
            ch->desc->original->were_shape.obj[counter] = 0;

	 do_return(ch,"");
      }
    }

    return;
}


/* Kick out the losers that like to wait in limbo */
void sanity_check( void )
{
    CHAR_DATA *ch;
    char buf[MAX_STRING_LENGTH];
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, ch ) {

        if( !IS_NPC(ch)
        &&  !IS_IMMORTAL(ch)
	&&  ch->in_room == get_room_index( ROOM_VNUM_LIMBO )
	&&  ch->timer > 5 ) {
	    act("A giant boot comes and kicks out all the losers in limbo!",
		ch,NULL,NULL,TO_ROOM );
	    snprintf( buf, sizeof(buf),"Limbo emptied of trash!");
	    wizinfo(buf,LEVEL_IMMORTAL);
	    do_quit(ch,"");
	}
    }
}

/*
 * Aggress.
 *
 * for each mortal PC
 *     for each mob in room
 *         aggress on some random PC
 *
 * This function takes 25% to 35% of ALL Merc cpu time.
 * Unfortunately, checking on each PC move is too tricky,
 *   because we don't the mob to just attack the first PC
 *   who leads the party into the room.
 *
 * -- Furey
 */
void aggr_update( void )
{
    CHAR_DATA *wch;
    CHAR_DATA *ch;
    CHAR_DATA *ch_next;
    CHAR_DATA *vch;
    CHAR_DATA *vch_next;
    CHAR_DATA *victim;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, wch )
    {
        if ( IS_NPC(wch)
        ||   wch->level >= LEVEL_IMMORTAL
        ||   wch->in_room == NULL
	||   wch->in_room->area->empty)
	    continue;

	/* One pass less of a dungeon arrival's grace (dungeon.c). */
	dungeon_arrival_tick( wch );

	for ( ch = wch->in_room->people; ch != NULL; ch = ch_next )
	{
	    int count;

	    ch_next	= ch->next_in_room;
if ( !IS_NPC(ch)
            ||   !IS_SET(ch->act, ACT_AGGRESSIVE)
            ||   IS_SET(ch->in_room->room_flags,ROOM_SAFE)
            ||   IS_AFFECTED(ch,AFF_CALM)
            ||   ch->fighting != NULL
            ||   IS_AFFECTED(ch, AFF_CHARM)
            ||   !IS_AWAKE(ch)
            ||   is_cowering(ch)        /* Intimidating Roar (abilities_hero.c) */
            ||   ( IS_SET(ch->act, ACT_WIMPY) && IS_AWAKE(wch) )
            ||   !can_see( ch, wch )
            ||   number_bits(1) == 0)
                continue;


	    /*
	     * Ok we have a 'wch' player character and a 'ch' npc aggressor.
	     * Now make the aggressor fight a RANDOM pc victim in the room,
	     *   giving each 'vch' an equal chance of selection.
	     */
	    count	= 0;
	    victim	= NULL;
	    for ( vch = wch->in_room->people; vch != NULL; vch = vch_next )
	    {
		vch_next = vch->next_in_room;

		if ( !IS_NPC(vch)
		&&   vch->level < LEVEL_IMMORTAL
		&&   ch->level >= vch->level - 7
		&&   ( !IS_SET(ch->act, ACT_WIMPY) || !IS_AWAKE(vch) )
		&&   !IS_AFFECTED2(vch,AFF2_GHOST)
		/* An escape's grace: no aggressive mobile attacks of
		   its own accord for a few rounds (abilities_hero.c). */
		&&   !escape_grace_holds( vch )
		/* Just walked into a dungeon room: a few seconds to act. */
		&&   !dungeon_arrival_grace( ch, vch )
		&&   can_see( ch, vch ) )
		{
		    if ( number_range( 0, count ) == 0 )
			victim = vch;
		    count++;
		}
	    }

	    if ( victim == NULL )
		continue;

	    /* Aggrostab skill check by Eclipse */
	    if(check_aggrostab( victim, ch ) )
		  aggrostab( victim, ch);
	    else  /* guess the mob wins after all :) */
	    {
		 if(IS_SET(ch->off_flags, OFF_BACKSTAB) )
		   do_backstab(ch,victim->name);
		 else
		   multi_hit( ch, victim, TYPE_UNDEFINED );
	    }
	}
    }

    return;
}


/*
 * Check the hates
 */
void hate_update( void )
{
    CHAR_DATA *wch;
    CHAR_DATA *ch;
    CHAR_DATA *ch_next;
    LIST_ITERATOR iter;

    bool check_hate(CHAR_DATA *ch, CHAR_DATA *vict);
    DECLARE_DO_FUN( do_emote );

    FOR_EACH_CHARACTER( iter, wch )
    {
        if ( IS_NPC(wch)
        ||   wch->in_room == NULL
        ||   wch->in_room->area->empty)
	    continue;

	for ( ch = wch->in_room->people; ch != NULL; ch = ch_next )
	{
	    ch_next	= ch->next_in_room;

	    if ( !IS_NPC(ch)
	    ||   ch->hates == NULL
	    ||   IS_AFFECTED(ch,AFF_CALM)
	    ||   ch->fighting != NULL
	    ||   IS_AFFECTED(ch, AFF_CHARM)
	    ||   !IS_AWAKE(ch)
	    ||   is_cowering(ch)
	    ||   escape_grace_holds(wch)
	    ||   ( IS_SET(ch->act, ACT_WIMPY) && IS_AWAKE(wch) )
	    ||   !can_see( ch, wch )
	    ||   number_bits(1) == 0
	    ||   !check_hate(ch, wch))
		continue;

	    /*
	     * Ok we have a 'ch' NPC who hates a 'wch' player.
	     * Now make the NPC attack the pc
	     */

	    if ( IS_SET(ch->in_room->room_flags,ROOM_SAFE) )
	    {
		char buf[255];
		snprintf( buf, sizeof(buf), "Lets take this outside %s?!", wch->name);
		do_say(ch, buf);
		continue;
	    }

	    if ( IS_AFFECTED2( wch, AFF2_GHOST ) )
	    {
		char buf[255];
	 	snprintf( buf, sizeof(buf), "Wooo! your pretty scary as a ghost %s.", wch->name);
		do_say(ch,buf);
		continue;
	    }

	    /* Aggrostab skill check by Eclipse */
	    if(check_aggrostab( wch, ch ) )
		aggrostab( wch, ch);
	    else  /* guess the mob wins after all :) */
	    {
		act("$n runs toward $N and screams 'I'll teach you to FLEE from me!", ch
		   , NULL, wch, TO_NOTVICT);
		act("$n runs toward you and screams 'I'll teach you to FLEE from me!", ch
		   , NULL, wch, TO_VICT);
		multi_hit( ch, wch, TYPE_UNDEFINED );
	    }

	}
    }

    return;
}

void hunting_update( void )
{
    int i;

    /* A slot naming a hunter already freed is emptied, never followed
       (memguard.c). */
    for ( i=0; i<MAX_HUNTERS; i++ )
        if (hunter_list[i].ch && memguard_hunter_slot_ok( i ))
            hunt_victim(hunter_list[i].ch,hunter_list[i].status);

    return;
}



/*
 * Handle all kinds of updates.
 * Called once per pulse from game loop.
 * Random times to defeat tick-timing clients and players.
 */

/* Tests only: a tick of TOC_TICK_PULSES pulses, so what counts in ticks --
   a pocket room's life, an idle player's -- can be played through in
   seconds (tests/test_pocket_rooms.py). The normal length otherwise. */
static int test_tick_pulses( int normal )
{
    static int tick_pulses = -1;

    if ( tick_pulses < 0 )
    {
        const char *env = getenv( "TOC_TICK_PULSES" );

        if ( env == NULL || !parse_int( env, 1, PULSE_TICK, &tick_pulses ) )
            tick_pulses = 0;
    }
    return tick_pulses > 0 ? tick_pulses : normal;
}

/* One combat round, as update_handler runs it every PULSE_VIOLENCE, and
   one tick, as it runs it every pulse_point. TESTCLOCK (testclock.c)
   runs these same two, so a test's round or tick is the game's. */
void update_round( void )
{
    playlog_phase_enter( "violence_update" );
    violence_update	( );
    /* Random dungeons: patrols walk, the runner flees, the merchant and the
       timed waves count down (dungeon_events.c). */
    dungeon_events_round( );
    dungeon_hermie_round( );    /* Hermie's rescue in a standard run (dungeon.c) */
}

void update_tick( void )
{
    playlog_phase_enter( "weather_update" );
    weather_update	( );
    playlog_phase_enter( "char_update" );
    char_update	( );
    btick_update	();
    playlog_phase_enter( "obj_update" );
    obj_update	( );
    room_aff_update ( );
    dungeon_update ( );     /* collapses, freed floors, limits (dungeon.c) */
    dungeon_autotune_update ( );    /* the auto-balancer's pickup (dungeon_autotune.c) */
    playlog_phase_enter( "component_update" );
    component_update ( );
//  update_relics   ();  REMOVERELIC
}

/* update_handler is running: TESTCLOCK typed from inside it (a forced or
   ordered command) must not run it again. */
static bool in_update_handler = FALSE;

bool update_handler_active( void )
{
    return in_update_handler;
}

/*
 * One pulse. `whole` is the main loop's pulse (update_handler); without it,
 * only the world's pulse (update_world_pulse below): room, mobile, disaster,
 * hunting, aggression, death trap and event counters, in the same order.
 *
 * A frozen test clock (testclock.c) holds every game-driven update here
 * but the bookkeeping (the once-a-second sweep, walkers, lag, crumbling,
 * the Oracle's daze, the corpse registry): the wall clock's pulses run
 * none of them and do not even count towards them, so nothing happens to
 * a test's characters until the test moves time on, and TESTCLOCK PULSE n
 * holds the same rounds however the test splits it or however long it
 * waits between. Counting the wall clock's pulses moved the next round,
 * and 228 test pulses held 18 to 21 rounds, not 19 (SilencedCasterTests,
 * 2026-12-02); aggr_update on the wall clock jumped a test's mortal about
 * once a second (test_dungeon_mudlet_map, 2026-12-03). testclock_frozen()
 * is false while TESTCLOCK itself drives, and in a server without the
 * clock, where this is the main loop's pulse unchanged.
 */
static void run_pulse( bool whole )
{
    static  int     pulse_area=0;
    static  int     pulse_room=0;
    static  int     pulse_mobile=0;
    static  int     pulse_violence=0;
    static  int     pulse_point=0;
    static  int     pulse_aggr=0;
    static  int     pulse_disaster=0;
    static  int     pulse_hunting=0;
    static  int	    pulse_dtrap=0;
    static  int     pulse_event=0;
    static  int     pulse_memory=0;
    bool held = testclock_frozen();

    /* Once a second, before anything else follows a stored pointer: the
       stale-pointer sweep (memguard.c). */
    if ( whole && --pulse_memory <= 0 )
    {
	pulse_memory	= PULSE_PER_SECOND;
	playlog_phase_enter( "memguard_sweep" );
	memguard_sweep	( );
	/* A jail term that has run out ends with nobody typing (jail.c). */
	playlog_phase_enter( "jail_update" );
	jail_update	( );
	playlog_phase_enter( "encounter_census" );
	encounter_census( );
	playlog_phase_enter( "tutorial_update" );
	tutorial_update( );
	/* The seasonal areas held to the calendar: a restart at 3am New
	   York when they differ (season.c). */
	playlog_phase_enter( "season_restart" );
	season_restart_update( );
    }
    /* A door the test unlocked stays unlocked. */
    if ( whole && !held && --pulse_area <= 0 )
    {
	pulse_area	= number_range( PULSE_AREA / 2, 3 * PULSE_AREA / 2 );
	playlog_phase_enter( "area_update" );
	area_update	( );
	sanity_check	( );
	quest_update	( );
	save_pkills	( );
    }

    if ( !held && --pulse_room	  <= 0 )
    {
	pulse_room	= PULSE_ROOM;
	playlog_phase_enter( "room_update" );
	room_update	( );
    }

    if ( !held && --pulse_mobile   <= 0 )
    {
	pulse_mobile	= PULSE_MOBILE;
	playlog_phase_enter( "mobile_update" );
	mobile_update	( );
	black_market_update( );
	treasure_goblin_update( );
	cartographer_update( );     /* the wandering cartographer (maps.c) */
	spellup_boot_update( );     /* Hermie after a restart (act_wiz.c) */
    }

    /* Rounds. */
    if ( whole && !held && --pulse_violence <= 0 )
    {
	pulse_violence	= PULSE_VIOLENCE;
	update_round( );
    }

    if ( !held && --pulse_disaster <= 0)
    {
/*      pulse_disaster = number_range( PULSE_DISASTER/4, PULSE_DISASTER/3);
*/    pulse_disaster = number_range( PULSE_DISASTER/5, PULSE_DISASTER/4);
      playlog_phase_enter( "disaster_update" );
      disaster_update();
    }

    /* And ticks. */
    if ( whole && !held && --pulse_point <= 0 )
    {
	pulse_point     = number_range( 2*PULSE_TICK/3, 4*PULSE_TICK/3 );
	pulse_point     = test_tick_pulses( pulse_point );
	update_tick( );
    }

    if ( !held && --pulse_hunting   <= 0 )
    {
	pulse_hunting    = PULSE_HUNTING;
	playlog_phase_enter( "hunting_update" );
	hunting_update   ( );
    }

    if ( whole )
    {
	/* Every pulse: walkto.c paces each walker by their own lag. */
	playlog_phase_enter( "walkto_update" );
	walkto_update( );
	playlog_phase_enter( "fight_lag_update" );
	fight_lag_update( );
	/* A Hyrule dungeon's own map, compass and keys crumble once it is
	   left (hyrule.c). */
	playlog_phase_enter( "hyrule_crumble_update" );
	hyrule_crumble_update( );
	playlog_phase_enter( "oracle_daze_update" );
	oracle_daze_update( );
	/* Player corpses written down within a second of a change. */
	playlog_phase_enter( "corpse_registry_update" );
	corpse_registry_update( );
    }

    if ( !held && --pulse_aggr <= 0 )
    {
	pulse_aggr	= PULSE_AGGR;
	playlog_phase_enter( "aggr_update" );
	aggr_update( );
	hate_update( );
    }

    if( !held && --pulse_dtrap <= 0 )
    {
	pulse_dtrap 	= PULSE_DEATHTRAP;
	playlog_phase_enter( "dtrap_update" );
	dtrap_update();
    }

    /* Seasonal event boss: spawn roll + yell + despawn timer, once per tick. */
    if ( !held && --pulse_event <= 0 )
    {
        pulse_event = PULSE_TICK;
        playlog_phase_enter( "event_boss" );
        tick_event_boss();
    }
}

void update_handler( void )
{
    in_update_handler = TRUE;
    playlog_phase_enter( "update" );
    run_pulse( TRUE );
    playlog_phase_enter( "game loop" );
    in_update_handler = FALSE;
    tail_chain( );
    return;
}

/* TESTCLOCK ROUND and TICK on a frozen clock (testclock.c): the time a
   round or a tick takes passes for the world's own counters too, one
   pulse at a time, so aggression, mobile updates, hunting and the rest
   come as they would have in that much game time. Never rounds, ticks or
   area resets: the caller runs the round or tick itself. */
void update_world_pulse( void )
{
    bool was = in_update_handler;

    in_update_handler = TRUE;
    run_pulse( FALSE );
    in_update_handler = was;
}

/* TESTCLOCK AGGR: one aggression pass, and nothing else. */
void update_aggr_pass( void )
{
    bool was = in_update_handler;

    in_update_handler = TRUE;
    playlog_phase_enter( "aggr_update" );
    aggr_update( );
    hate_update( );
    in_update_handler = was;
}

/* How many pulses a tick lasts for update_world_pulse: PULSE_TICK, or a
   test's TOC_TICK_PULSES. */
int update_tick_pulses( void )
{
    return test_tick_pulses( PULSE_TICK );
}


/*
 * How many herbs and spell components the world is holding.
 *
 * Object index counts rather than a walk of the object list: cheaper, and
 * it counts the ones sitting in a player's pack too. Herbs are vnums
 * 34-53 and spell components 54-88.
 */
/* A herb or spell component the spawner lays: herbs are 34-53, spell
   components 54-88 (74 and 75 in that range are what BREW and CONCOCT
   make, and are neither). */
bool is_forage_obj( const OBJ_DATA *obj )
{
  int vnum;

  if ( obj == NULL || obj->pIndexData == NULL )
    return false;
  vnum = obj->pIndexData->vnum;
  return ( vnum >= 34 && vnum <= 53 && obj->item_type == ITEM_HERB )
      || ( vnum >= 54 && vnum <= 88 && obj->item_type == ITEM_SPELL_COMPONENT );
}

/*
 * How many lie on the ground, waiting to be found (owner, 2026-11-13).
 * The ceiling is on these alone: what players carry or stash no longer
 * stops the world laying more, and since nothing rots now, what lies
 * unfound holds the world at its ceiling until someone picks it up.
 */
void count_components( int *herbs, int *comps )
{
  LIST_ITERATOR iter;
  OBJ_DATA *obj;

  *herbs = 0;
  *comps = 0;
  FOR_EACH_OBJECT( iter, obj )
  {
    if ( obj->in_room == NULL || !is_forage_obj( obj ) )
      continue;
    if ( obj->item_type == ITEM_HERB )
      ( *herbs )++;
    else
      ( *comps )++;
  }
}

/* Somewhere a plant or a component can lie and be found: not in the
   sky, at the bottom of deep water, in an arena, or in Hyrule, whose
   dungeons are no place to forage. */
static bool component_room_ok( ROOM_INDEX_DATA *room )
{
  return room != NULL
      && room->sector_type != SECT_AIR
      && room->sector_type != SECT_WATER_NOSWIM
      && room->sector_type != SECT_UNDER_WATER
      && !IS_SET(room->room_flags, ROOM_ARENA)
      && !IS_HYRULE_ROOM_VNUM(room->vnum);
}

static ROOM_INDEX_DATA *component_scatter_room( AREA_DATA *area )
{
  ROOM_INDEX_DATA *room;
  int tries;

  for ( tries = 0; tries < 8; tries++ )
    if ( component_room_ok( room = random_scatter_room( area ) ) )
      return room;
  return NULL;
}

/*
 * A herb or component nobody has picked up moves on (owner, 2026-11-14:
 * "if a component isn't picked up in 24 hours they should shift
 * locations"). Nothing rots now, so one laid in a room nobody visits held
 * a place under the ceiling for the whole uptime -- in the first 37 hours
 * of play logged, two components and one herb of nearly four hundred laid
 * were ever picked up. One the world laid ("scatter", or "moved" before)
 * that has lain FORAGE_MOVE_SECS where it is goes to a room of another
 * area chosen as the scatterer chooses one; one a player dropped stays
 * theirs to come back for, and none moves from under a player standing
 * with it. At most FORAGE_MOVE_MAX a round. TOC_FORAGE_MOVE_SECS
 * shortens the wait for tests. Returns how many moved.
 */
#define FORAGE_MOVE_SECS   ( 24L * 60L * 60L )
#define FORAGE_MOVE_MAX    20

static long forage_move_secs( void )
{
  const char *env = getenv( "TOC_FORAGE_MOVE_SECS" );
  long secs;

  if ( env != NULL && parse_long( env, 1, FORAGE_MOVE_SECS, &secs ) )
    return secs;
  return FORAGE_MOVE_SECS;
}

int forage_relocate_stale( int *herbs, int *comps )
{
  LIST_ITERATOR iter;
  OBJ_DATA *obj;
  ROOM_INDEX_DATA *from, *somewhere, *to;
  long secs = forage_move_secs();
  int moved = 0;

  if ( herbs != NULL )
    *herbs = 0;
  if ( comps != NULL )
    *comps = 0;

  FOR_EACH_OBJECT( iter, obj )
  {
    if ( moved >= FORAGE_MOVE_MAX )
      break;
    if ( ( from = obj->in_room ) == NULL || !is_forage_obj( obj )
    ||   !obj->enc_floor || obj->enc_since <= 0 || obj->enc_source == NULL
    ||   ( strcmp( obj->enc_source, "scatter" ) && strcmp( obj->enc_source, "moved" ) )
    ||   (long) ( current_time - obj->enc_since ) < secs
    ||   room_has_player( from ) )
      continue;
    if ( ( somewhere = random_scatter_room( NULL ) ) == NULL
    ||   ( to = component_scatter_room( somewhere->area ) ) == NULL
    ||   to == from )
      continue;                 /* tried again next round */
    obj_from_room( obj );
    obj_to_room( obj, to );
    encounter_obj_moved( obj, from->vnum );
    moved++;
    if ( obj->item_type == ITEM_HERB )
    {
      if ( herbs != NULL )
        ( *herbs )++;
    }
    else if ( comps != NULL )
      ( *comps )++;
    send_to_room( obj->item_type == ITEM_HERB
                  ? "You notice a strange plant on the ground.\n\r"
                  : "You notice something strange on the ground.\n\r", to->vnum );
  }
  return moved;
}

static const char *forage_plural( int n, const char *one, const char *many )
{
  return n == 1 ? one : many;
}

/*
 * A round that moved anything on says so (owner, 2026-11-15: "make a
 * wizinfo and info and log entry when this happens with how many got
 * scattered also"): to the log and to staff on WIZINFO, with what lies on
 * the ground now, and to players on INFO, with no room or area -- they
 * are told to look, not where. LAID_* are what the same round scattered.
 */
void forage_announce( int moved_herbs, int moved_comps, int laid_herbs, int laid_comps )
{
  char buf[MAX_STRING_LENGTH];
  int herbs, comps;

  if ( moved_herbs + moved_comps <= 0 )
    return;
  count_components( &herbs, &comps );
  snprintf( buf, sizeof(buf),
            "Forage: moved %d %s and %d %s unfound for a day; scattered %d %s and %d %s; "
            "%d/%d herbs and %d/%d components now on the ground.",
            moved_herbs, forage_plural( moved_herbs, "herb", "herbs" ),
            moved_comps, forage_plural( moved_comps, "component", "components" ),
            laid_herbs, forage_plural( laid_herbs, "herb", "herbs" ),
            laid_comps, forage_plural( laid_comps, "component", "components" ),
            herbs, HERB_CEILING, comps, COMPONENT_CEILING );
  log_string( buf );
  wizinfo( buf, LEVEL_IMMORTAL );
  snprintf( buf, sizeof(buf),
            "The wind shifts: %d %s and %d spell %s nobody found %s moved somewhere new",
            moved_herbs, forage_plural( moved_herbs, "herb", "herbs" ),
            moved_comps, forage_plural( moved_comps, "component", "components" ),
            forage_plural( moved_herbs + moved_comps, "has", "have" ) );
  if ( laid_herbs + laid_comps > 0 )
  {
    char more[128];

    snprintf( more, sizeof(more), ", and %d more %s been scattered across the world",
              laid_herbs + laid_comps,
              forage_plural( laid_herbs + laid_comps, "has", "have" ) );
    toc_strlcat( buf, more, sizeof(buf) );
  }
  toc_strlcat( buf, ".", sizeof(buf) );
  send_info( buf );
}

void component_update( void )
{
  int moved_herbs, moved_comps, before_herbs, before_comps, after_herbs, after_comps;

  forage_relocate_stale( &moved_herbs, &moved_comps );
  count_components( &before_herbs, &before_comps );
  component_scatter( false );
  count_components( &after_herbs, &after_comps );
  forage_announce( moved_herbs, moved_comps,
                   UMAX( 0, after_herbs - before_herbs ), UMAX( 0, after_comps - before_comps ) );
}

/* One round of laying: every tick a chance of each, or ALWAYS for staff
   COMPONENT, which lays as much as a round can. */
void component_scatter( bool always )
{
  ROOM_INDEX_DATA *component_area, *component_room;
  OBJ_DATA *component;
  int count, count2, areas, herb, spell_comp, pick;
  int herb_count = 0, spell_comp_count = 0;

  /* Nobody to find them, nothing to find. */
  if ( telnet_count_players() < 1 )
    return;

  count_components( &herb_count, &spell_comp_count );

  /* Every tick now (owner, 2026-11-13: more common; they were laid at a
     few hours of the game day only, about nine herbs and three
     components an hour, and rotted in twelve). */
  if (herb_count >= HERB_CEILING || ( !always && number_percent() > 60 ))
  {
    /* Enough lying about, or not this tick */
  }
  else
  {
    areas = 1;
    herb = number_range(1,2);

    for( count = 0; count < areas; count++)
    {
      component_area = random_scatter_room( NULL );

      if (component_area == NULL)  /* Skip this area if we found no room */
        continue;

      for(count2 = 0; count2 < herb; count2++)
      {
        /* Check limit again in case we hit it during spawning */
        if (herb_count >= HERB_CEILING)
          break;

        component_room = component_scatter_room( component_area->area );

        if (component_room == NULL)  /* Skip if we couldn't find a room */
          continue;

        pick = component_table[dice(1,20) - 1].herb;
        component = create_object( get_obj_index(pick), 1 );
        component->timer = 0;    /* it waits to be found (owner, 2026-11-13) */
        obj_to_room(component, component_room);
        encounter_laid( component, "scatter" );
        herb_count++;

        send_to_room("You notice a strange plant on the ground.\n\r",
            component_room->vnum);
      }
    }
  }

  if ( !always && number_percent() < 50 )
    return;

  if (spell_comp_count >= COMPONENT_CEILING)
    return;

  areas = 1;
  spell_comp = 1;

  for( count = 0; count < areas; count++)
  {
    component_area = random_scatter_room( NULL );

    if (component_area == NULL)  /* Skip this area if no room found */
      continue;

    for(count2 = 0; count2 < spell_comp; count2++)
    {
      /* Check limit again */
      if (spell_comp_count >= COMPONENT_CEILING)
        break;

      component_room = component_scatter_room( component_area->area );

      if (component_room == NULL)
        continue;

      pick = component_table[dice(1,33) - 1].component;
      component = create_object( get_obj_index(pick), 1 );
      component->timer = 0;      /* it waits to be found (owner, 2026-11-13) */
      obj_to_room(component, component_room);
      encounter_laid( component, "scatter" );
      spell_comp_count++;

      send_to_room("You notice something strange on the ground.\n\r",
	  component_room->vnum);
    }

  }
  return;

}

void room_aff_update( void )
{
  ROOM_AFF_DATA *raf, *raf_next;
  CHAR_DATA *gch, *gch_next;
  OBJ_DATA *obj = NULL, *obj_next = NULL;

    for (raf = room_aff_list; raf != NULL; raf = raf_next)
    {
        raf_next = raf->next;

      if(raf->timer == -1)
	continue;

      if(--raf->timer == 0)
      {
	if(raf->type == EXTRA_DIMENSIONAL)
	{
          /* Save room pointer before calling remove_room_affect(), which
             frees the raf struct (pRoom->affected = raf is freed inside).
             Accessing raf->room after that call is a use-after-free. */
          ROOM_INDEX_DATA *expiring_room = raf->room;
	  /* Out the way they came in: the pocket's down exit. */
	  ROOM_INDEX_DATA *way_out = expiring_room->exit[5] != NULL
	                           ? expiring_room->exit[5]->u1.to_room : NULL;
	  LIST_ITERATOR iter;
	  CHAR_DATA *wch;

	  if ( way_out == NULL )
	      way_out = get_room_index( ROOM_VNUM_TEMPLE );

	  /* Anyone who went idle into the void from in here would come back
	     to a room about to be freed -- an empty pocket included: an idle
	     member a haven pulled in went to the void, the rest walked out,
	     and their next keystroke put them in freed memory. */
	  FOR_EACH_CHARACTER( iter, wch )
	      if ( wch->was_in_room == expiring_room )
	          wch->was_in_room = way_out;

	  if(expiring_room->people == NULL && expiring_room->contents == NULL)
	  {
	     remove_room_affect(expiring_room,raf);
	     extract_room(expiring_room);
	  }
	  else
	  {

	    for ( gch = expiring_room->people; gch != NULL; gch = gch_next )
	    {
	      gch_next = gch->next_in_room;

	      send_to_char("You are expelled from the room as the spell wears off.\n\r",gch);
	      char_from_room(gch);
	      char_to_room(gch, way_out);
	    }

	    /* What lies on the floor goes out with them, to the same room
	       (review, 2026-11-27): it was destroyed -- a player's dropped
	       gear, and a tracked player corpse with everything it held.
	       obj_to_room tells the corpse registry where a corpse is now,
	       so one is not made again at boot in a room that is gone. */
	    for( obj = expiring_room->contents; obj != NULL; obj = obj_next)
	    {
		obj_next = obj->next_content;
		obj_from_room( obj );
		obj_to_room( obj, way_out );
	    }

	    remove_room_affect(expiring_room,raf);
	    extract_room(expiring_room);
	  }
	}
	else
	  remove_room_affect(raf->room,raf);
      }
    }

  return;
}
