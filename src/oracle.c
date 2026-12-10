/***************************************************************************
 * The Oracle -- a seer who answers questions about the game by asking Claude.
 *
 * She is prayed for, not placed.  PRAY brings her into the room with the
 * supplicant, the way Herbie appears; she attends that one person until they
 * say they are DONE, walk out of the room, or fall silent for a few minutes,
 * at which point she fades away.  Only one person may have her at a time -- a
 * second supplicant is told she is busy -- so the questions, and the API
 * spend behind them, stay bounded.
 *
 * The MUD is single-process and must never block on a network call, so the
 * work crosses a file bridge, the same shape as the web-admin command queue:
 *   - ASK, or a spoken question, spools to "oracle.ask".
 *   - The web service (webadmin/oracle.py) polls it, calls Claude, and appends
 *     "<player>\t<answer>" to "oracle.answer".
 *   - spec_oracle drains "oracle.answer" on the mob's pulse and speaks each
 *     answer to the one who asked, and retires her when she is owed no more.
 *
 * Every summoning is announced to staff (wizinfo) and every question and
 * answer is written to a durable transcript (../log/oracle.tsv) so an
 * immortal can replay any conversation at any time with ORACLE.
 *
 * None of it does anything until the web service has an API key and is
 * enabled, so the whole feature is free and silent turned off.
 ***************************************************************************/

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 600
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "merc.h"
#include "interp.h"
#include "dungeon_portal.h"   /* phase 3b: dungeon_oracle_state */

/* Both spools live in the game working directory (area/), beside
   webadmin.queue, so the two processes agree on where they are.  The
   transcript lives in ../log with the other journals. */
#define ORACLE_ASK_FILE      "oracle.ask"
#define ORACLE_ANSWER_FILE   "oracle.answer"
#define ORACLE_JOURNAL_FILE  "../log/oracle.tsv"

/* An audience in her sanctum lasts at most this long, and ends sooner after
   this much silence.  She warns a minute before the end. */
#define ORACLE_SESSION_SECONDS 300
#define ORACLE_IDLE_SECONDS    180

/* The model answers an off-topic question with exactly this token; she turns
   it into a refusal rather than speaking it.  After this many in one sitting
   she leaves and the offender is held out for a while. */
#define ORACLE_OFFTOPIC          "__OFFTOPIC__"
#define ORACLE_OFFTOPIC_MAX      3
#define ORACLE_COOLDOWN_SECONDS  300

/* One summoning at a time.  oracle_mob is cleared on every path that removes
   her (oracle_on_char_from_room catches the extraction), so it is valid
   whenever it is non-NULL.  The summoner is held by name, not pointer, so a
   quit or death cannot leave a dangling reference. */
static CHAR_DATA *oracle_mob      = NULL;
static char       oracle_summoner[MAX_INPUT_LENGTH] = "";
static int        oracle_room_vnum = 0;
static time_t     oracle_last      = 0;

/* The audience: where the supplicant prayed from (a vnum, so a room that is
   later freed cannot dangle), when it began, and whether she has warned. */
static int        oracle_origin_vnum = 0;
static time_t     oracle_started     = 0;
static bool       oracle_warned      = FALSE;

/* Off-topic strikes this sitting, and a short hold on an offender after she
   walks out on them.  In memory only -- a reboot forgives, which is fine for
   an abuse cooldown; the lasting bar is the immortal flag, handled elsewhere. */
static int        oracle_strikes = 0;
static char       oracle_cooldown_name[MAX_INPUT_LENGTH] = "";
static time_t     oracle_cooldown_until = 0;

/* The last question asked this sitting and the last real answer given, so a
   supplicant who says WRONG files a report naming exactly what was wrong. */
static char       oracle_last_question[MAX_INPUT_LENGTH] = "";
static char       oracle_last_answer[MAX_INPUT_LENGTH * 2] = "";  /* answers are under 500 */

/* A record whose question field starts with this byte is a message from the
   game to the poller, not a question.  oracle_sanitize turns every control
   byte a player types into a space, so no player can forge one. */
#define ORACLE_CONTROL       '\001'


static CHAR_DATA *oracle_mob_in_room( ROOM_INDEX_DATA *room )
{
    CHAR_DATA *mob;

    if ( room == NULL )
        return NULL;

    for ( mob = room->people; mob != NULL; mob = mob->next_in_room )
    {
        if ( IS_NPC(mob) && mob->pIndexData != NULL
          && mob->pIndexData->vnum == MOB_VNUM_ORACLE )
            return mob;
    }

    return NULL;
}


bool oracle_here( CHAR_DATA *ch )
{
    return ch != NULL && ch->in_room != NULL
        && oracle_mob_in_room( ch->in_room ) != NULL;
}


/* Is this character the Oracle?  She is never a valid target: attack, spell
   and slay paths check this so she cannot be fought, slain or farslain.  An
   immortal who wants her gone uses ORACLE DISMISS. */
bool is_oracle_mob( CHAR_DATA *ch )
{
    return ch != NULL && IS_NPC(ch) && ch->pIndexData != NULL
        && ch->pIndexData->vnum == MOB_VNUM_ORACLE;
}


/* Who the creator is: Killuminati, by name. is_creator() and
   is_creator_in_person() in handler.c are what everything else asks --
   the rank and its protections follow the creator, not this name. */
bool is_killuminati( const CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && ch->name != NULL
        && !str_cmp( ch->name, "Killuminati" );
}


/* The Oracle, Herbie and the creator: warded against the ordinary rites
   (farslay scroll, fatality). The god-level FARSLAY command and SLAY
   answer only to the narrower is_creator_in_person(). */
bool is_divinely_warded( CHAR_DATA *ch )
{
    return is_oracle_mob( ch )
        || ( ch != NULL && IS_NPC(ch) && ch->pIndexData != NULL
          && ch->pIndexData->vnum == MOB_VNUM_HERBIE )
        || is_creator_in_person( ch );
}


/* The blade -- farslay or slay -- turned back on the one who threw it, 100%,
   mortal or god. */
void divine_ward_backfire( CHAR_DATA *ch, CHAR_DATA *victim )
{
    char buf[MAX_STRING_LENGTH];

    if ( ch == NULL || victim == NULL )
        return;

    act( "A bright and holy light erupts in front of $N, redirecting the strike back at you!",
        ch, NULL, victim, TO_CHAR );
    act( "A bright and holy light erupts in front of $N, redirecting the strike back at $n!",
        ch, NULL, victim, TO_ROOM );
    act( "$n is DEAD!!", ch, NULL, NULL, TO_ROOM );
    send_to_char( "You have been KILLED!!\n\r\n\r", ch );
    ch->hit = 1;
    ch->mana = 1;
    ch->move = 1;
    snprintf( buf, sizeof(buf),
              "%s struck at %s and was struck down by the ward.",
              ch->name, victim->name );
    /* It names both: no lower than either one's WIZINVIS. */
    wizinfo( buf, UMAX( staff_notice_level( ch, LEVEL_IMMORTAL ),
                        staff_notice_level( victim, LEVEL_IMMORTAL ) ) );
    log_string( buf );
    raw_kill( ch, ch );
}


/*
 * Collapse anything that would break the tab-separated records or carry
 * control data into the request file: tabs, newlines and other control bytes
 * become spaces, runs of space are squeezed, and the result is trimmed and
 * bounded.
 */
static void oracle_sanitize( char *dest, size_t size, const char *src )
{
    size_t len = 0;
    bool last_space = TRUE;   /* TRUE so a leading space is dropped */

    if ( src == NULL )
        src = "";

    while ( *src != '\0' && len + 1 < size )
    {
        unsigned char c = (unsigned char) *src++;

        if ( c == '\t' || c == '\n' || c == '\r' || c < 32 || c == 127 )
            c = ' ';

        if ( c == ' ' )
        {
            if ( last_space )
                continue;
            last_space = TRUE;
        }
        else
        {
            last_space = FALSE;
        }

        dest[len++] = (char) c;
    }

    while ( len > 0 && dest[len - 1] == ' ' )
        len--;
    dest[len] = '\0';
}


/* Append one record to the durable transcript for immortal playback. */
static void oracle_journal( const char *role, const char *who, int room_vnum,
                            const char *text )
{
    FILE *fp;
    char clean[MAX_STRING_LENGTH];

    fp = fopen( ORACLE_JOURNAL_FILE, "a" );
    if ( fp == NULL )
        return;

    oracle_sanitize( clean, sizeof(clean), text );
    fprintf( fp, "%ld\t%d\t%s\t%s\t%s\n",
             (long) ( current_time > 0 ? current_time : time(NULL) ),
             room_vnum, role, who != NULL ? who : "?", clean );
    fclose( fp );
}


/* Coming back to the world leaves a supplicant dazed for a minute, so the
   sanctum is never a way to step out of trouble and straight back in.
   It was a tick of lag, and lag counts down only while a command waits:
   the first thing typed sat unanswered for a minute and the game looked
   frozen (owner, 2026-10-27). Now every command in that minute is answered
   with why and for how long, and the minute runs on the clock.
   TOC_ORACLE_DAZE (seconds) shortens it for the live tests.
   A prayer said in a safe room (ROOM_SAFE) comes back with no daze at all
   (owner, 2026-10-27): there is no trouble there to step out of, so
   prayed_from -- the room they prayed in, NULL when unknown -- decides. */
#define ORACLE_RETURN_DAZE   60

static void oracle_come_back( CHAR_DATA *ch, ROOM_INDEX_DATA *prayed_from )
{
    const char *env;
    long seconds = ORACLE_RETURN_DAZE;

    if ( ch == NULL )
        return;
    /* Only a player killer comes back dazed (owner, 2026-11-13: "the
       oracle should have no stun for players that are not pkill"): PRAY
       now waits out a flee and a fight with a player (pray_after), and a
       hunt, so the sanctum is no way out of trouble without it. */
    if ( ( prayed_from != NULL && IS_SET(prayed_from->room_flags, ROOM_SAFE) )
    ||   IS_NPC(ch) || ch->pcdata == NULL || ch->pcdata->pk_state != 1 )
    {
        send_to_char( "The world settles gently back around you.\n\r", ch );
        return;
    }
    send_to_char( "You stagger, dazed, as the world rushes back in around you.  Your mind "
                  "needs a moment to recover.\n\r", ch );
    if ( IS_NPC(ch) || ch->pcdata == NULL || IS_IMMORTAL(ch) )
        return;
    if ( ( env = getenv( "TOC_ORACLE_DAZE" ) ) != NULL && atol( env ) > 0 )
        seconds = UMIN( atol( env ), ORACLE_RETURN_DAZE );
    ch->pcdata->oracle_daze_until = (long) current_time + seconds;
}

/*
 * Asked by the input loop for every line a dazed character sends: true
 * when it was refused (and the character told why). QUIT still works --
 * leaving the game is no escape from anything -- and so does an empty
 * line, which only asks for the prompt.
 */
bool oracle_dazed( CHAR_DATA *ch, const char *line )
{
    char copy[MAX_INPUT_LENGTH];
    char word[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    long left;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ch->pcdata->oracle_daze_until == 0 )
        return false;
    left = ch->pcdata->oracle_daze_until - (long) current_time;
    if ( left <= 0 || IS_IMMORTAL(ch) )
    {
        ch->pcdata->oracle_daze_until = 0;
        return false;
    }
    toc_strlcpy( copy, line != NULL ? line : "", sizeof(copy) );
    one_argument( copy, word );
    if ( word[0] == '\0' || !str_cmp( word, "quit" ) )
        return false;
    snprintf( buf, sizeof(buf), "Your mind is still reeling from the Oracle's presence and "
              "needs a moment to recover (%ld second%s more).\n\r", left, left == 1 ? "" : "s" );
    send_to_char( buf, ch );
    return true;
}

/* Every pulse: tell a dazed character the moment it passes. */
void oracle_daze_update( void )
{
    DESCRIPTOR_DATA *d;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *ch = d->original != NULL ? d->original : d->character;

        if ( d->connected != CON_PLAYING || ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
        ||   ch->pcdata->oracle_daze_until == 0
        ||   (long) current_time < ch->pcdata->oracle_daze_until )
            continue;
        ch->pcdata->oracle_daze_until = 0;
        send_to_char( "Your head clears, and the world steadies around you.\n\r", ch );
    }
}


/*
 * The room to write in a player file instead of the sanctum, or 0 if the
 * character is not in it.  Nobody wakes up in her sanctum: her supplicant is
 * saved at the room they prayed from, anyone else at the Temple.
 */
int oracle_saved_room( CHAR_DATA *ch )
{
    if ( ch == NULL || ch->in_room == NULL
      || ch->in_room->vnum != ROOM_VNUM_ORACLE )
        return 0;

    if ( !IS_NPC(ch) && ch->name != NULL && oracle_origin_vnum > 0
      && !str_cmp( ch->name, oracle_summoner )
      && get_room_index( oracle_origin_vnum ) != NULL )
        return oracle_origin_vnum;

    return ROOM_VNUM_TEMPLE;
}


/* Point the sanctum's way out -- the bead curtain, down -- at a room. */
static void oracle_set_way_out( ROOM_INDEX_DATA *to )
{
    ROOM_INDEX_DATA *sanctum = get_room_index( ROOM_VNUM_ORACLE );

    if ( sanctum != NULL && to != NULL && sanctum->exit[DIR_DOWN] != NULL )
        sanctum->exit[DIR_DOWN]->u1.to_room = to;
}


/* Where the supplicant goes home to: the room they prayed in, or the Temple
   if that room is gone. */
static ROOM_INDEX_DATA *oracle_home( int vnum )
{
    ROOM_INDEX_DATA *home = vnum > 0 ? get_room_index( vnum ) : NULL;

    return home != NULL ? home : get_room_index( ROOM_VNUM_TEMPLE );
}


/*
 * End the audience.  Clears the globals first, so the char_from_room passes
 * below find nothing to do, then the Oracle fades and -- when send_home is
 * set -- the supplicant is returned to the room they prayed in.  send_home is
 * FALSE when they are already leaving on their own (walking down the bead
 * curtain, quitting, being summoned away): moving them again would fight the
 * move already in progress.  The way out is left pointing at their home
 * either way, so the curtain still leads back.
 */
static void oracle_dismiss( bool send_home )
{
    CHAR_DATA *mob = oracle_mob;
    ROOM_INDEX_DATA *sanctum = get_room_index( ROOM_VNUM_ORACLE );
    ROOM_INDEX_DATA *home = oracle_home( oracle_origin_vnum );
    char who[MAX_INPUT_LENGTH];

    toc_strlcpy( who, oracle_summoner, sizeof(who) );
    oracle_mob = NULL;
    oracle_summoner[0] = '\0';
    oracle_room_vnum = 0;
    oracle_last = 0;
    oracle_origin_vnum = 0;
    oracle_started = 0;
    oracle_warned = FALSE;
    oracle_last_question[0] = '\0';
    oracle_last_answer[0] = '\0';

    if ( mob != NULL )
    {
        if ( mob->in_room != NULL )
            act( "$n closes her eyes and fades from view.",
                mob, NULL, NULL, TO_ROOM );
        extract_char( mob, TRUE );
    }

    if ( send_home && sanctum != NULL && home != NULL && who[0] != '\0' )
    {
        CHAR_DATA *vch;
        CHAR_DATA *vch_next;

        for ( vch = sanctum->people; vch != NULL; vch = vch_next )
        {
            vch_next = vch->next_in_room;
            if ( IS_NPC(vch) || vch->name == NULL || str_cmp( vch->name, who ) )
                continue;

            send_to_char( "The incense thickens into mist, and the sanctum fades away.\n\r", vch );
            char_from_room( vch );
            char_to_room( vch, home );
            act( "$n steps out of a thinning curl of incense smoke.",
                vch, NULL, NULL, TO_ROOM );
            do_look( vch, "auto" );
            oracle_come_back( vch, home );
            break;
        }
    }
}


/*
 * Called from char_from_room for every character that leaves a room.  If her
 * supplicant leaves the sanctum -- down the bead curtain, quitting, summoned
 * away -- the audience ends.  If she herself is being removed (by any path)
 * the globals are simply cleared.
 */
void oracle_on_char_from_room( CHAR_DATA *ch )
{
    if ( oracle_mob == NULL || ch == NULL )
        return;

    if ( ch == oracle_mob )
    {
        oracle_mob = NULL;
        oracle_summoner[0] = '\0';
        oracle_room_vnum = 0;
        oracle_last = 0;
        oracle_origin_vnum = 0;
        oracle_started = 0;
        oracle_warned = FALSE;
        oracle_last_question[0] = '\0';
        oracle_last_answer[0] = '\0';
        return;
    }

    if ( !IS_NPC(ch) && ch->name != NULL
      && !str_cmp( ch->name, oracle_summoner ) )
    {
        /* Leaving on their own -- down the bead curtain, or summoned away --
           still costs the daze of coming back. */
        oracle_come_back( ch, oracle_origin_vnum > 0
                              ? get_room_index( oracle_origin_vnum ) : NULL );
        oracle_dismiss( FALSE );
    }
}


/*
 * SLEEP in her sanctum is shown the door at once (owner, 2026-10-20): it is
 * a place to ask, not a bed. Her supplicant's audience ends and they are
 * sent home dazed, as SAY DONE would; anyone else in there goes where they
 * would be saved -- the Temple. Staff may do as they like.
 */
bool oracle_refuses_sleep( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *home;
    char line[MAX_STRING_LENGTH];

    if ( ch == NULL || IS_NPC(ch) || ch->in_room == NULL
      || ch->in_room->vnum != ROOM_VNUM_ORACLE
      || is_staff( ch ) )
        return FALSE;

    send_to_char( "The Oracle's eyes snap open.  'My sanctum is no inn, child.  Out.'\n\r", ch );
    act( "The Oracle's eyes snap open as $n settles down to sleep.",
        ch, NULL, NULL, TO_ROOM );
    snprintf( line, sizeof(line), "Oracle: %s tried to sleep in the sanctum and was sent out.",
              ch->name );
    log_string( line );

    if ( oracle_mob != NULL && ch->name != NULL
      && !str_cmp( ch->name, oracle_summoner ) )
    {
        oracle_dismiss( TRUE );
        return TRUE;
    }

    home = get_room_index( oracle_saved_room( ch ) );
    if ( home == NULL )
        home = get_room_index( ROOM_VNUM_TEMPLE );
    if ( home == NULL )
        return TRUE;
    send_to_char( "The incense thickens into mist, and the sanctum fades away.\n\r", ch );
    char_from_room( ch );
    char_to_room( ch, home );
    act( "$n steps out of a thinning curl of incense smoke.", ch, NULL, NULL, TO_ROOM );
    do_look( ch, "auto" );
    oracle_come_back( ch, NULL );   /* not her supplicant: prayed nowhere */
    return TRUE;
}


/* Does what was said match one of these phrases?  Trailing punctuation is
   ignored, so "done.", "Done!" and "thanks?" all count. */
static bool oracle_said_one_of( const char *said, const char * const *words )
{
    char word[MAX_INPUT_LENGTH];
    size_t len;
    int i;

    toc_strlcpy( word, said, sizeof(word) );
    len = strlen( word );
    while ( len > 0 && ( word[len - 1] == '.' || word[len - 1] == '!'
                      || word[len - 1] == '?' || word[len - 1] == ' ' ) )
        word[--len] = '\0';

    for ( i = 0; words[i] != NULL; i++ )
        if ( !str_cmp( word, words[i] ) )
            return TRUE;

    return FALSE;
}


/* A word that ends the audience. */
static bool oracle_is_farewell( const char *said )
{
    static const char * const words[] =
    {
        "exit", "done", "bye", "goodbye", "farewell", "thanks",
        "thank you", "that is all", "nevermind", "leave", NULL
    };

    return oracle_said_one_of( said, words );
}


/* The supplicant disputing her last answer. */
static bool oracle_is_dispute( const char *said )
{
    static const char * const words[] =
    {
        "wrong", "that's wrong", "thats wrong", "that is wrong",
        "you're wrong", "youre wrong", "you are wrong", "incorrect",
        "that's incorrect", "that is incorrect", "not true", "that's not true",
        "that is not true", NULL
    };

    return oracle_said_one_of( said, words );
}


/* One Hyrule item's name for the state field, with the field's own
   separators taken out. */
static void oracle_state_item( char *out, size_t size, OBJ_DATA *obj, int *count )
{
    char name[MAX_INPUT_LENGTH];
    char *p;

    if ( obj->pIndexData == NULL || !IS_HYRULE_ROOM_VNUM( obj->pIndexData->vnum )
    ||   *count >= 40 )
        return;
    toc_strlcpy( name, obj->short_descr != NULL ? obj->short_descr : "?", sizeof(name) );
    for ( p = name; *p != '\0'; p++ )
        if ( *p == '|' || *p == ';' || *p == '=' )
            *p = ' ';
    if ( *count > 0 )
        toc_strlcat( out, "|", size );
    toc_strlcat( out, name, size );
    (*count)++;
}

/*
 * Where the asker stands, for the poller's routes, and how far along
 * Hyrule they are: "room=30237;hyrule_next=4;hyrule_items=the raft|...".
 * Items are what they carry from Hyrule's own catalog, in hand, worn or one
 * bag down -- what the dungeon gates themselves ask (hyrule_carries).
 */
static void oracle_state( CHAR_DATA *ch, char *out, size_t size )
{
    OBJ_DATA *obj;
    OBJ_DATA *in;
    char dungeon[768];      /* room for the Nightmare tier fields too */
    int count = 0;

    /* Phase 3b: the asker's dungeon run and standing, or nothing. */
    dungeon_oracle_state( ch, dungeon, sizeof(dungeon) );
    snprintf( out, size, "room=%d;hyrule_next=%d;", ch->in_room != NULL ? ch->in_room->vnum : 0,
              hyrule_next_level( ch ) );
    toc_strlcat( out, dungeon, size );
    toc_strlcat( out, "hyrule_items=", size );
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        oracle_state_item( out, size, obj, &count );
        for ( in = obj->contains; in != NULL; in = in->next_content )
            oracle_state_item( out, size, in, &count );
    }
}

/* ------------------------------------------------------------ spool locks
 * The web process (webadmin/oracle.py, server.py) takes the same fcntl
 * lock on each spool while it reads, truncates or appends.  The game never
 * waits for it (review, 2026-11-12: F_SETLKW here held the whole game for
 * as long as the web process kept the lock).  Every lock the game takes is
 * F_SETLK: a busy spool is tried again on a later pulse, and whatever the
 * game had to write -- a question, a lookup's findings -- is kept until
 * then, in memory or in the file it came from.
 */

/* Take the whole-file write lock without waiting.  TRUE when held (or on a
   system with no fcntl locks, where there was never one to take). */
static bool oracle_try_lock( int fd )
{
#if defined(unix) || defined(__unix__) || defined(__APPLE__)
    struct flock lock;

    memset( &lock, 0, sizeof(lock) );
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    return fcntl( fd, F_SETLK, &lock ) != -1;
#else
    UNUSED_PARAM(fd);
    return TRUE;
#endif
}

/* All of len bytes, or FALSE.  O_APPEND puts each at the end. */
static bool oracle_write_all( int fd, const char *buf, size_t len )
{
    while ( len > 0 )
    {
        ssize_t n = write( fd, buf, len );

        if ( n < 0 )
        {
            if ( errno == EINTR )
                continue;
            return FALSE;
        }
        if ( n == 0 )
            return FALSE;
        buf += n;
        len -= (size_t) n;
    }
    return TRUE;
}

/* One line in toc.log a minute at most about a spool the game cannot use
   -- what and how many, never what anybody asked. */
static void oracle_spool_trouble( time_t *last, const char *what, int held )
{
    time_t now = current_time > 0 ? current_time : time(NULL);
    char buf[MAX_STRING_LENGTH];

    if ( *last != 0 && now - *last < 60 )
        return;
    *last = now;
    if ( held >= 0 )
        snprintf( buf, sizeof(buf), "Oracle: %s; %d record%s held, tried "
                  "again each pulse.", what, held, held == 1 ? "" : "s" );
    else
        snprintf( buf, sizeof(buf), "Oracle: %s; the requests are kept and "
                  "tried again each pulse.", what );
    log_string( buf );
}


/* Questions and control records not yet in the ask spool, oldest first.
   Written whole and in order by oracle_spool_flush; held in memory only, so
   a reboot forgets them, as it forgets the audience they belong to. */
#define ORACLE_HELD_MAX      32

static char  *oracle_held[ORACLE_HELD_MAX];
static int    oracle_held_count = 0;
static time_t oracle_held_logged = 0;
static time_t oracle_held_busy_since = 0;

#define ORACLE_BUSY_QUIET    5       /* seconds of a held lock before a line */

/*
 * Write every held record to the ask spool, all of them or none: the lock is
 * taken without waiting, the spool's size noted, and a write that fails part
 * way is cut back to that size, so the poller never reads half a batch and a
 * retry never writes a record twice.  TRUE when nothing is left held.
 */
static bool oracle_spool_flush( void )
{
    struct stat fst;
    int fd;
    int i;
    int held = oracle_held_count;
    bool ok = TRUE;

    if ( held == 0 )
        return TRUE;

    fd = open( ORACLE_ASK_FILE, O_WRONLY | O_APPEND | O_CREAT, 0666 );
    if ( fd < 0 )
    {
        oracle_spool_trouble( &oracle_held_logged,
                              "the ask spool cannot be opened", held );
        return FALSE;
    }
    if ( !oracle_try_lock( fd ) )
    {
        /* The poller has it; quietly, next pulse.  It holds the lock for a
           moment every few seconds, so only a lock held past
           ORACLE_BUSY_QUIET is worth a line. */
        time_t now = current_time > 0 ? current_time : time(NULL);

        close( fd );
        if ( oracle_held_busy_since == 0 )
            oracle_held_busy_since = now;
        else if ( now - oracle_held_busy_since >= ORACLE_BUSY_QUIET )
            oracle_spool_trouble( &oracle_held_logged,
                                  "the ask spool is locked by the poller", held );
        return FALSE;
    }
    oracle_held_busy_since = 0;
    if ( fstat( fd, &fst ) != 0 )
    {
        close( fd );
        oracle_spool_trouble( &oracle_held_logged,
                              "the ask spool cannot be read", held );
        return FALSE;
    }

    for ( i = 0; i < held && ok; i++ )
        ok = oracle_write_all( fd, oracle_held[i], strlen( oracle_held[i] ) );

    if ( !ok )
    {
        /* Take back what did land, so the next try is the only copy. */
        if ( ftruncate( fd, fst.st_size ) != 0 )
            bug( "Oracle: an ask spool write failed and could not be undone.", 0 );
        close( fd );
        oracle_spool_trouble( &oracle_held_logged,
                              "the ask spool could not be written", held );
        return FALSE;
    }

    close( fd );   /* releases the lock; the bytes are already the file's */

    for ( i = 0; i < held; i++ )
    {
        free( oracle_held[i] );
        oracle_held[i] = NULL;
    }
    oracle_held_count = 0;

    if ( oracle_held_logged != 0 )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf),
                  "Oracle: the ask spool took %d held record%s.",
                  held, held == 1 ? "" : "s" );
        log_string( buf );
        oracle_held_logged = 0;
    }
    return TRUE;
}

/* Spool one record for the out-of-process poller: a question, or -- when it
   begins with ORACLE_CONTROL -- a message from the game itself.  The record
   is made now, from the asker as they stand, and written now if the spool is
   free, or on a later pulse if not.  FALSE only when it cannot be kept at
   all (ORACLE_HELD_MAX records already waiting). */
static bool oracle_spool_question( CHAR_DATA *ch, const char *question )
{
    static char record[6 * MAX_STRING_LENGTH];
    char *kept;
    size_t len;

    if ( oracle_held_count >= ORACLE_HELD_MAX )
    {
        /* Try once to make room before saying no. */
        oracle_spool_flush();
        if ( oracle_held_count >= ORACLE_HELD_MAX )
            return FALSE;
    }

    /* A real question carries the asker's abilities and where they stand
       as two last fields, so "what am I missing" and "how do I get there
       from here" are answered from the game (abilities.c, oracle_state). */
    if ( question[0] != ORACLE_CONTROL && !IS_NPC(ch) )
    {
        static char summary[4 * MAX_STRING_LENGTH];
        static char clean[4 * MAX_STRING_LENGTH];
        char state[MAX_STRING_LENGTH];
        char state_clean[MAX_STRING_LENGTH];

        abilities_oracle_summary( ch, summary, sizeof(summary) );
        oracle_sanitize( clean, sizeof(clean), summary );
        oracle_state( ch, state, sizeof(state) );
        oracle_sanitize( state_clean, sizeof(state_clean), state );
        /* Joined piece by piece: one %s of the summary may run past the
           4,095 bytes C promises a single conversion (-Wformat-truncation=2). */
        snprintf( record, sizeof(record), "%ld\t%s\t%s\tABILITIES:",
                  (long) ( current_time > 0 ? current_time : time(NULL) ),
                  ch->name, question );
        toc_strlcat( record, clean, sizeof(record) );
        toc_strlcat( record, "\tSTATE:", sizeof(record) );
        toc_strlcat( record, state_clean, sizeof(record) );
        toc_strlcat( record, "\n", sizeof(record) );
    }
    else
        snprintf( record, sizeof(record), "%ld\t%s\t%s\n",
                  (long) ( current_time > 0 ? current_time : time(NULL) ),
                  ch->name, question );

    /* The fields are bounded well inside the buffer; should that ever
       change, a record cut short still ends its line. */
    len = strlen( record );
    if ( len == 0 || record[len - 1] != '\n' )
    {
        if ( len + 1 >= sizeof(record) )
            len = sizeof(record) - 2;
        record[len++] = '\n';
        record[len] = '\0';
    }

    if ( ( kept = malloc( len + 1 ) ) == NULL )
        return FALSE;
    memcpy( kept, record, len + 1 );
    oracle_held[oracle_held_count++] = kept;

    oracle_spool_flush();
    return TRUE;
}


/* Tell the poller something about this supplicant: SITTING when a new
   audience begins (so it forgets the last one's conversation), WRONG when
   they dispute an answer (so it stops serving that answer from its cache). */
static void oracle_spool_control( CHAR_DATA *ch, const char *verb )
{
    char record[MAX_INPUT_LENGTH];

    snprintf( record, sizeof(record), "%c%s", ORACLE_CONTROL, verb );
    oracle_spool_question( ch, record );
}


/* WRONG: file the disputed exchange where staff will see it, and tell the
   poller to drop it. */
static void oracle_dispute( CHAR_DATA *ch, CHAR_DATA *mob )
{
    char report[MAX_STRING_LENGTH];

    if ( oracle_last_answer[0] == '\0' )
    {
        act( "$n says 'I have told you nothing yet.'", mob, NULL, ch, TO_VICT );
        return;
    }

    snprintf( report, sizeof(report), "[Oracle] disputed answer.  Q: %s  A: %s",
              oracle_last_question[0] != '\0' ? oracle_last_question : "?",
              oracle_last_answer );
    /* Said only if it is on the file (append_file, review 2026-11-27). */
    if ( !append_file( ch, BUG_FILE, report ) )
    {
        send_to_char( "(Your dispute could not be saved just now; please try WRONG again in a\n\r"
                      "moment, or tell staff on the QUESTION channel.)\n\r", ch );
        log_string( "Oracle: a WRONG could not be written to the bug file." );
        return;
    }
    oracle_journal( "WRONG", ch->name,
                    ch->in_room != NULL ? ch->in_room->vnum : 0,
                    oracle_last_answer );
    oracle_spool_control( ch, "WRONG" );
    oracle_last_answer[0] = '\0';

    act( "$n frowns, and the mist around her stirs.  'Then my sight was "
        "clouded.  The gods will hear of it.'", mob, NULL, ch, TO_VICT );
    watch_log( ch, "disputed an Oracle answer" );
}


/*
 * A question for the Oracle, from ASK or from a spoken question.  Only the
 * supplicant she was prayed for may drive her; a farewell retires her.
 */
void oracle_listen( CHAR_DATA *ch, const char *argument )
{
    char question[MAX_INPUT_LENGTH];
    char said[MAX_INPUT_LENGTH];
    CHAR_DATA *mob;
    size_t i;

    if ( ch == NULL || IS_NPC(ch) || argument == NULL )
        return;

    if ( ( mob = oracle_mob_in_room( ch->in_room ) ) == NULL )
        return;

    oracle_sanitize( question, sizeof(question), argument );

    if ( question[0] == '\0' )
    {
        act( "$n says 'Ask, and be plain about it.'", mob, NULL, ch, TO_VICT );
        return;
    }

    /* Only the one she came for may speak with her. */
    if ( str_cmp( ch->name, oracle_summoner ) != 0 )
    {
        char buf[MAX_STRING_LENGTH];
        snprintf( buf, sizeof(buf),
                  "$n is attending to %s just now.  Wait, or pray when she is free.",
                  oracle_summoner[0] != '\0' ? oracle_summoner : "another" );
        act( buf, mob, NULL, ch, TO_VICT );
        return;
    }

    for ( i = 0; question[i] != '\0' && i + 1 < sizeof(said); i++ )
        said[i] = (char) LOWER( question[i] );
    said[i] = '\0';

    if ( oracle_is_farewell( said ) )
    {
        act( "$n inclines her head.  'Go well.'", mob, NULL, ch, TO_VICT );
        oracle_journal( "DONE", ch->name,
                        ch->in_room != NULL ? ch->in_room->vnum : 0, said );
        oracle_dismiss( TRUE );
        return;
    }

    if ( oracle_is_dispute( said ) )
    {
        oracle_last = current_time > 0 ? current_time : time(NULL);
        oracle_dispute( ch, mob );
        return;
    }

    /* The poller reads the asker's level, class, guild and worn gear from
       their saved file, so the file is brought up to this moment first --
       and only a save that landed lets the question go: one that failed
       left the old file, and she would answer for gear they no longer wear
       (review, 2026-11-12: the result was ignored).  A save in place but not
       confirmed on the disk is the new file all the same.  Measured at two
       to three milliseconds with 1,700 objects carried, so it stays.
       "oracle-save" fails it for the tests. */
    {
        int status;

        if ( recovery_fault( "oracle-save" ) )
            status = DURABLE_FAILED;
        else
        {
            save_char_obj( ch );
            status = save_char_obj_status();
        }
        if ( status == DURABLE_FAILED )
        {
            act( "$n murmurs, 'The mists are closed to me just now.  Ask "
                "again in a moment.'", mob, NULL, ch, TO_VICT );
            return;
        }
    }

    if ( !oracle_spool_question( ch, question ) )
    {
        act( "$n murmurs, 'The mists are closed to me just now.'",
            mob, NULL, ch, TO_VICT );
        return;
    }

    oracle_last = current_time > 0 ? current_time : time(NULL);
    toc_strlcpy( oracle_last_question, question, sizeof(oracle_last_question) );
    oracle_journal( "Q", ch->name,
                    ch->in_room != NULL ? ch->in_room->vnum : 0, question );
    achievement_record_event( ch, ACHIEVEMENT_EVENT_ORACLE_ASKED, true );
    tutorial_oracle( ch );              /* the tutorial asked them to */

    act( "$n gazes at you, then closes $s eyes, considering your question.",
        mob, NULL, ch, TO_VICT );
    act( "$n gazes at $N, then closes $s eyes.",
        mob, NULL, ch, TO_NOTVICT );

    watch_log( ch, "asked the Oracle: %s", question );
}


/* ---------------------------------------------------------------- live
 * Read-only live-world lookups, so the Oracle can answer "who has X", "where
 * is X" and "what is Y wearing" from the running game.  The web poller writes
 * a request to oracle.query; this drains it on the game pulse, runs a FIXED
 * set of read-only scans -- never interpret(), never a command -- and writes
 * the finding to oracle.queryresult.  Nothing the model emits can reach this:
 * the poller decides in code what to look up; the game only ever reports.
 */
#define ORACLE_QUERY_FILE    "oracle.query"
#define ORACLE_QRESULT_FILE  "oracle.queryresult"
#define ORACLE_LIVE_MAX      8


/*
 * What the Oracle may reveal is what the one asking could see for themself,
 * and never more.  Every lookup below is answered from the asker's point of
 * view, by these rules:
 *
 *   - Staff are never there.  An immortal -- by level, wizinvis or not,
 *     switched into a mobile or not -- is not reported online, not described,
 *     and nothing they hold is found.
 *   - Stealth and shadowmeld always hide.  can_see() rolls dice for both,
 *     which is right for a glance across a room and wrong here: a question
 *     can be asked again until the roll comes up, so the Oracle would be a
 *     way to find anyone eventually.  She follows online_can_list(), which
 *     never lists them, and is stricter than it.
 *   - Invisibility and hiding hide unless the asker carries the detection
 *     that would show them.
 *   - Rooms barred to mortals are not hers to describe.
 *   - A player's pack and bags are their own: of a player she sees only what
 *     they have on, as LOOK would.
 *
 * The asker is the poller's to name and the game's to find.  When they cannot
 * be found -- a check run from the host, or a player who left mid-question --
 * the rules are applied as for an asker with no detections at all.
 */
static CHAR_DATA *oracle_find_asker( const char *name )
{
    DESCRIPTOR_DATA *d;

    if ( name == NULL || name[0] == '\0' )
        return NULL;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *vch = d->original != NULL ? d->original : d->character;

        if ( d->connected == CON_PLAYING && vch != NULL && vch->name != NULL
          && !str_cmp( vch->name, name ) )
            return vch;
    }
    return NULL;
}


static bool oracle_is_staff( CHAR_DATA *vch )
{
    if ( vch == NULL )
        return FALSE;
    /* By level, the original behind a switched mobile (is_staff). */
    return is_staff( vch );
}


static bool oracle_room_public( CHAR_DATA *asker, ROOM_INDEX_DATA *room )
{
    if ( room == NULL )
        return FALSE;
    if ( IS_SET(room->room_flags, ROOM_IMP_ONLY)
      || IS_SET(room->room_flags, ROOM_GODS_ONLY) )
        return FALSE;
    return asker == NULL || can_see_room( asker, room );
}


static bool oracle_can_see_char( CHAR_DATA *asker, CHAR_DATA *vch )
{
    bool detect_invis  = asker != NULL && IS_AFFECTED(asker, AFF_DETECT_INVIS);
    bool detect_hidden = asker != NULL && IS_AFFECTED(asker, AFF_DETECT_HIDDEN);

    if ( vch == NULL )
        return FALSE;
    if ( vch == asker )
        return TRUE;
    if ( oracle_is_staff( vch ) )
        return FALSE;
    /* Nor where the black market dealer or the treasure goblin is, or
       what the dealer carries (oracle_can_locate_obj asks this of his
       goods' holder). */
    if ( is_unfindable_mob( vch ) )
        return FALSE;
    if ( !IS_NPC(vch)
      && ( IS_SET(vch->act, PLR_WIZINVIS) || IS_SET(vch->act, PLR_CLOAKED) ) )
        return FALSE;
    if ( IS_AFFECTED2(vch, AFF2_STEALTH) || IS_AFFECTED2(vch, AFF2_SHADOWMELD) )
        return FALSE;
    if ( ( IS_AFFECTED(vch, AFF_INVISIBLE) || IS_AFFECTED2(vch, AFF2_GHOST) )
      && !detect_invis )
        return FALSE;
    if ( IS_AFFECTED(vch, AFF_HIDE) && !detect_hidden )
        return FALSE;
    return oracle_room_public( asker, vch->in_room );
}


static bool oracle_can_see_item( CHAR_DATA *asker, OBJ_DATA *obj )
{
    if ( IS_SET(obj->extra_flags, ITEM_VIS_DEATH) )
        return FALSE;
    if ( IS_SET(obj->extra_flags, ITEM_INVIS)
      && ( asker == NULL || !IS_AFFECTED(asker, AFF_DETECT_INVIS) ) )
        return FALSE;
    return TRUE;
}


/*
 * May the asker learn where this object is?  Its outermost holder decides,
 * through any nesting of containers, so a bag hides nothing.
 */
static bool oracle_can_locate_obj( CHAR_DATA *asker, OBJ_DATA *obj )
{
    OBJ_DATA *outer = obj;
    int depth = 0;

    if ( !oracle_can_see_item( asker, obj ) )
        return FALSE;

    while ( outer->in_obj != NULL && depth++ < 32 )
        outer = outer->in_obj;

    if ( outer->carried_by != NULL )
    {
        CHAR_DATA *holder = outer->carried_by;

        if ( !oracle_can_see_char( asker, holder ) )
            return FALSE;
        /* Of a player, only what they have on -- never their pack. */
        if ( !IS_NPC(holder) && holder != asker
          && ( obj != outer || obj->wear_loc == WEAR_NONE ) )
            return FALSE;
        return TRUE;
    }

    return oracle_room_public( asker, outer->in_room );
}


/* How to name a holder: a mobile's name field is its keyword list. */
static const char *oracle_holder_name( CHAR_DATA *vch )
{
    if ( IS_NPC(vch) && vch->short_descr != NULL )
        return vch->short_descr;
    return vch->name != NULL ? vch->name : "someone";
}


/* What someone has on, as the asker would see it in LOOK. */
static int oracle_worn_list( CHAR_DATA *asker, CHAR_DATA *target,
                             char *items, size_t size )
{
    OBJ_DATA *obj;
    int found = 0;

    items[0] = '\0';
    for ( obj = target->carrying; obj != NULL; obj = obj->next_content )
    {
        char line[MAX_INPUT_LENGTH];

        if ( obj->wear_loc == WEAR_NONE || !oracle_can_see_item( asker, obj ) )
            continue;
        snprintf( line, sizeof(line), "%s%s", found ? "; " : "",
                  obj->short_descr != NULL ? obj->short_descr : "something" );
        if ( strlen(items) + strlen(line) + 1 < size )
            toc_strlcat( items, line, size );
        found++;
    }
    return found;
}


static void oracle_lookup_obj( CHAR_DATA *asker, const char *keyword,
                               char *out, size_t size )
{
    LIST_ITERATOR iter;
    OBJ_DATA *obj;
    int found = 0;

    out[0] = '\0';
    if ( keyword == NULL || keyword[0] == '\0' )
        return;

    FOR_EACH_OBJECT( iter, obj )
    {
        char where[MAX_INPUT_LENGTH];
        char line[MAX_STRING_LENGTH];

        if ( obj->pIndexData == NULL || obj->name == NULL )
            continue;
        if ( !is_name( keyword, obj->name ) )
            continue;
        if ( !oracle_can_locate_obj( asker, obj ) )
            continue;

        if ( obj->carried_by != NULL )
        {
            CHAR_DATA *holder = obj->carried_by;

            /* A mobile's room is part of the answer -- it is where to go.
               A player's is not hers to give away. */
            if ( IS_NPC(holder) && holder->in_room != NULL )
                snprintf( where, sizeof(where), "%s %s in %s (%d)",
                          obj->wear_loc != WEAR_NONE ? "worn by" : "carried by",
                          oracle_holder_name( holder ),
                          holder->in_room->name != NULL ? holder->in_room->name : "?",
                          holder->in_room->vnum );
            else
                snprintf( where, sizeof(where), "%s %s",
                          obj->wear_loc != WEAR_NONE ? "worn by" : "carried by",
                          oracle_holder_name( holder ) );
        }
        else if ( obj->in_room != NULL )
            snprintf( where, sizeof(where), "in %s (%d)",
                      obj->in_room->name != NULL ? obj->in_room->name : "?",
                      obj->in_room->vnum );
        else if ( obj->in_obj != NULL )
            snprintf( where, sizeof(where), "inside %s",
                      obj->in_obj->short_descr != NULL ? obj->in_obj->short_descr
                                                       : "a container" );
        else
            continue;

        snprintf( line, sizeof(line), "%s%s %s", found ? "; " : "",
                  obj->short_descr != NULL ? obj->short_descr : "it", where );
        if ( strlen(out) + strlen(line) + 1 < size )
            toc_strlcat( out, line, size );
        if ( ++found >= ORACLE_LIVE_MAX )
            break;
    }

    if ( found == 0 )
        snprintf( out, size, "No '%s' is anywhere in the world right now.", keyword );
}


static void oracle_lookup_mob( CHAR_DATA *asker, const char *keyword,
                               char *out, size_t size )
{
    LIST_ITERATOR iter;
    CHAR_DATA *mob;
    int found = 0;

    out[0] = '\0';
    if ( keyword == NULL || keyword[0] == '\0' )
        return;

    FOR_EACH_CHARACTER( iter, mob )
    {
        char line[MAX_INPUT_LENGTH];

        if ( !IS_NPC(mob) || mob->in_room == NULL
          || mob->pIndexData == NULL || mob->name == NULL )
            continue;
        if ( !is_name( keyword, mob->name ) || !oracle_can_see_char( asker, mob ) )
            continue;

        snprintf( line, sizeof(line), "%s%s in %s (%d)", found ? "; " : "",
                  mob->short_descr != NULL ? mob->short_descr : mob->name,
                  mob->in_room->name != NULL ? mob->in_room->name : "?",
                  mob->in_room->vnum );
        if ( strlen(out) + strlen(line) + 1 < size )
            toc_strlcat( out, line, size );
        if ( ++found >= ORACLE_LIVE_MAX )
            break;
    }

    if ( found == 0 )
        snprintf( out, size, "No '%s' is roaming the world right now.", keyword );
}


static void oracle_lookup_eq( CHAR_DATA *asker, const char *name,
                              char *out, size_t size )
{
    LIST_ITERATOR iter;
    CHAR_DATA *vch;
    CHAR_DATA *target = NULL;
    char items[MAX_STRING_LENGTH / 2];
    int found;

    out[0] = '\0';
    if ( name == NULL || name[0] == '\0' )
        return;

    FOR_EACH_CHARACTER( iter, vch )
    {
        if ( !IS_NPC(vch) && vch->name != NULL && !str_cmp( vch->name, name ) )
        {
            target = vch;
            break;
        }
    }

    /* Hidden and absent read the same, so the reply gives nothing away. */
    if ( target == NULL || !oracle_can_see_char( asker, target ) )
    {
        snprintf( out, size, "%s is not online right now.", name );
        return;
    }

    found = oracle_worn_list( asker, target, items, sizeof(items) );
    snprintf( out, size, "%s is wearing right now: %s.", target->name,
              found ? items : "nothing of note" );
}


/* What a mobile is wearing: the first one in the world answering to the
   keywords that the asker could see, and where it stands. */
static void oracle_lookup_mobeq( CHAR_DATA *asker, const char *keyword,
                                 char *out, size_t size )
{
    LIST_ITERATOR iter;
    CHAR_DATA *mob;
    CHAR_DATA *target = NULL;
    char items[MAX_STRING_LENGTH / 2];
    int found;

    out[0] = '\0';
    if ( keyword == NULL || keyword[0] == '\0' )
        return;

    FOR_EACH_CHARACTER( iter, mob )
    {
        if ( IS_NPC(mob) && mob->in_room != NULL && mob->pIndexData != NULL
          && mob->name != NULL && is_name( keyword, mob->name )
          && oracle_can_see_char( asker, mob ) )
        {
            target = mob;
            break;
        }
    }

    if ( target == NULL )
        return;     /* the plain mob lookup already says it is not about */

    found = oracle_worn_list( asker, target, items, sizeof(items) );
    snprintf( out, size, "%s, in %s (%d), is wearing right now: %s.",
              oracle_holder_name( target ),
              target->in_room->name != NULL ? target->in_room->name : "?",
              target->in_room->vnum, found ? items : "nothing at all" );
}


/* Who is playing, as far as the asker could tell: no staff, nobody stealthed,
   melded, invisible or hidden from them. */
static void oracle_lookup_who( CHAR_DATA *asker, char *out, size_t size )
{
    DESCRIPTOR_DATA *d;
    char names[MAX_STRING_LENGTH];
    int count = 0;

    names[0] = '\0';
    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *vch;

        if ( d->connected != CON_PLAYING )
            continue;
        vch = d->original != NULL ? d->original : d->character;
        if ( vch == NULL || vch->name == NULL )
            continue;
        if ( vch != asker
          && ( oracle_is_staff( vch ) || !oracle_can_see_char( asker, d->character ) ) )
            continue;
        if ( strlen(names) + strlen(vch->name) + 3 < sizeof(names) )
        {
            if ( count > 0 )
                toc_strlcat( names, ", ", sizeof(names) );
            toc_strlcat( names, vch->name, sizeof(names) );
        }
        count++;
    }

    snprintf( out, size, "Online now (%d): %s.", count,
              count > 0 ? names : "nobody" );
}


/*
 * The Oracle's work on every pulse: write any questions a busy spool held
 * back, then drain the poller's live-lookup requests and answer them,
 * read-only.
 *
 * A request leaves oracle.query only once its finding is in
 * oracle.queryresult (review, 2026-11-12: the request file was emptied
 * before the result file was even opened, so a result file that would not
 * open or lock lost the batch).  Both locks are taken without waiting, the
 * result file first; the findings are written with write(), and a write that
 * fails part way is cut back to the size the file had, the requests kept,
 * and the whole batch answered again on a later pulse -- so each is answered
 * once.  The requests are emptied only after the findings are written, and
 * if that fails the findings are taken back too.
 */
void oracle_process_queries( void )
{
    static time_t logged = 0;
    FILE *fp;
    int out;
    char buf[MAX_STRING_LENGTH];
    struct stat fst;
    off_t start;
    bool ok = TRUE;

    oracle_spool_flush();

    if ( stat( ORACLE_QUERY_FILE, &fst ) == -1 || fst.st_size == 0 )
        return;

    fp = fopen( ORACLE_QUERY_FILE, "r+" );
    if ( fp == NULL )
        return;
    if ( !oracle_try_lock( fileno(fp) ) )
    {
        fclose( fp );   /* the poller is writing; next pulse */
        return;
    }

    out = open( ORACLE_QRESULT_FILE, O_WRONLY | O_APPEND | O_CREAT, 0666 );
    if ( out < 0 )
    {
        fclose( fp );
        oracle_spool_trouble( &logged, "the lookup results cannot be opened",
                              -1 );
        return;
    }
    if ( !oracle_try_lock( out ) || fstat( out, &fst ) != 0 )
    {
        close( out );
        fclose( fp );
        return;         /* the poller is clearing them; next pulse */
    }
    start = fst.st_size;

    while ( ok && fgets( buf, sizeof(buf), fp ) != NULL )
    {
        char ans[MAX_STRING_LENGTH];
        char line[MAX_STRING_LENGTH + 128];
        char *reqid;
        char *kind;
        char *asker_name;
        char *keyword;
        CHAR_DATA *asker;
        size_t len = strlen( buf );

        while ( len > 0 && ( buf[len - 1] == '\n' || buf[len - 1] == '\r' ) )
            buf[--len] = '\0';
        if ( buf[0] == '\0' )
            continue;

        /* "<id>\t<kind>\t<asker>\t<keyword>": every lookup is answered from
           the asker's point of view. */
        reqid      = strtok( buf, "\t" );
        kind       = strtok( NULL, "\t" );
        asker_name = strtok( NULL, "\t" );
        keyword    = strtok( NULL, "" );
        if ( reqid == NULL || kind == NULL || asker_name == NULL || keyword == NULL )
            continue;
        asker = oracle_find_asker( asker_name );

        ans[0] = '\0';
        if ( !str_cmp( kind, "obj" ) )
            oracle_lookup_obj( asker, keyword, ans, sizeof(ans) );
        else if ( !str_cmp( kind, "mob" ) )
            oracle_lookup_mob( asker, keyword, ans, sizeof(ans) );
        else if ( !str_cmp( kind, "eq" ) )
            oracle_lookup_eq( asker, keyword, ans, sizeof(ans) );
        else if ( !str_cmp( kind, "mobeq" ) )
            oracle_lookup_mobeq( asker, keyword, ans, sizeof(ans) );
        else if ( !str_cmp( kind, "who" ) )
            oracle_lookup_who( asker, ans, sizeof(ans) );
        else
            continue;

        if ( ans[0] == '\0' )
            continue;
        snprintf( line, sizeof(line), "%s\t%s\n", reqid, ans );
        ok = oracle_write_all( out, line, strlen( line ) );
    }
    if ( ferror(fp) )
        ok = FALSE;

    if ( ok && ftruncate( fileno(fp), 0 ) != 0 )
        ok = FALSE;

    if ( !ok )
    {
        /* Nothing of this batch stays answered: the requests are still in
           oracle.query, and a later pulse answers all of them again. */
        if ( ftruncate( out, start ) != 0 )
            bug( "Oracle: lookup results could not be taken back.", 0 );
        oracle_spool_trouble( &logged, "the lookup results could not be "
                              "written", -1 );
    }
    close( out );
    fclose( fp );
}


void do_ask( CHAR_DATA *ch, char *argument )
{
    CHAR_DATA *mob;

    if ( IS_NPC(ch) )
        return;

    feature_used( ch, FEAT_ORACLE );

    if ( ( mob = oracle_mob_in_room( ch->in_room ) ) == NULL )
    {
        send_to_char(
            "There is no seer here.  PRAY, and the Oracle may come to you.\n\r",
            ch );
        return;
    }

    if ( argument[0] == '\0' )
    {
        act( "$n says 'Speak your question:  ask <your question>.'",
            mob, NULL, ch, TO_VICT );
        return;
    }

    oracle_listen( ch, argument );
}


/* Deliver one answer to the player who asked, if they are still here.
   Returns TRUE if the delivery ended the audience -- the mob is then gone and
   must not be touched again. */
static bool oracle_deliver( CHAR_DATA *mob, const char *player,
                            const char *answer )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *vch;

    for ( vch = mob->in_room->people; vch != NULL; vch = vch->next_in_room )
    {
        if ( !IS_NPC(vch) && vch->name != NULL && !str_cmp( vch->name, player ) )
            break;
    }

    /* An off-topic question: she refuses rather than answering, and keeps
       count.  Too many in one sitting and she leaves, holding the offender
       out for a while. */
    if ( !str_cmp( answer, ORACLE_OFFTOPIC ) )
    {
        oracle_strikes++;
        oracle_journal( "OFFTOPIC", player,
                        mob->in_room != NULL ? mob->in_room->vnum : 0, "" );
        if ( vch != NULL )
            act( "$n fixes $N with a flat stare.  'I do not answer such things.'",
                mob, NULL, vch, TO_ROOM );

        if ( oracle_strikes >= ORACLE_OFFTOPIC_MAX )
        {
            if ( vch != NULL )
                act( "$n says 'You waste my sight.  Trouble me again another day.'",
                    mob, NULL, vch, TO_ROOM );
            toc_strlcpy( oracle_cooldown_name, oracle_summoner,
                         sizeof(oracle_cooldown_name) );
            oracle_cooldown_until =
                ( current_time > 0 ? current_time : time(NULL) )
                + ORACLE_COOLDOWN_SECONDS;
            oracle_dismiss( TRUE );
            return TRUE;
        }
        return FALSE;
    }

    /* A real answer: she is being used properly, so forgive earlier strikes. */
    oracle_strikes = 0;

    oracle_journal( "A", player,
                    mob->in_room != NULL ? mob->in_room->vnum : 0, answer );

    if ( vch == NULL )
        return FALSE;   /* they walked off; the answer is dropped */

    toc_strlcpy( oracle_last_answer, answer, sizeof(oracle_last_answer) );

    snprintf( buf, sizeof(buf),
              "{%02X$n opens her eyes, turns to $N, and says, '$t'{00",
              COL_SAYS );
    act_new_cstr( buf, mob, answer, vch, TO_ROOM, POS_RESTING );

    snprintf( buf, sizeof(buf), "Oracle answered %s in room %d: %s",
              vch->name, mob->in_room != NULL ? mob->in_room->vnum : 0, answer );
    log_string( buf );

    {
        CHAR_DATA *rch;

        for ( rch = mob->in_room->people; rch != NULL; rch = rch->next_in_room )
        {
            if ( IS_NPC(rch) || rch->desc == NULL )
                continue;
            if ( rch->position < POS_RESTING )
                continue;
            gmcp_send_channel( rch->desc, "say", mob->short_descr, answer );
        }
    }
    return FALSE;
}


/*
 * The Oracle's pulse: deliver any ready answers, then retire her if her
 * supplicant has gone quiet.  Only ever called as (mob, NULL, NULL, NULL).
 */
bool spec_oracle( CHAR_DATA *mob, CHAR_DATA *ch, DO_FUN *cmd, char *arg )
{
    FILE *fp;
    FILE *pending;
    char buf[MAX_STRING_LENGTH];
    struct stat fst;
#if defined(unix) || defined(__unix__) || defined(__APPLE__)
    struct flock lock;
#endif

    UNUSED_PARAM(ch);
    UNUSED_PARAM(cmd);
    UNUSED_PARAM(arg);

    if ( mob == NULL || mob->in_room == NULL )
        return FALSE;

    if ( stat( ORACLE_ANSWER_FILE, &fst ) != -1 && fst.st_size > 0
      && ( fp = fopen( ORACLE_ANSWER_FILE, "r+" ) ) != NULL )
    {
#if defined(unix) || defined(__unix__) || defined(__APPLE__)
        memset( &lock, 0, sizeof(lock) );
        lock.l_type = F_WRLCK;
        lock.l_whence = SEEK_SET;
        if ( fcntl( fileno(fp), F_SETLK, &lock ) == -1 )
        {
            fclose( fp );   /* poller mid-write; next pulse */
        }
        else
#endif
        {
            pending = tmpfile();
            if ( pending == NULL )
            {
                fclose( fp );
            }
            else
            {
                int staged_ok = 1;

                while ( fgets( buf, sizeof(buf), fp ) != NULL )
                {
                    if ( fputs( buf, pending ) == EOF )
                        break;
                }
                if ( ferror(fp) || ferror(pending) || fflush(pending) != 0 )
                    staged_ok = 0;

                if ( staged_ok )
                {
#if defined(unix) || defined(__unix__) || defined(__APPLE__)
                    if ( ftruncate( fileno(fp), 0 ) != 0 )
                        staged_ok = 0;
                    fclose( fp );
#else
                    {
                        FILE *clear = freopen( ORACLE_ANSWER_FILE, "w", fp );
                        if ( clear == NULL )
                            staged_ok = 0;
                        else
                            fclose( clear );
                    }
#endif
                }
                else
                {
                    fclose( fp );
                }

                if ( staged_ok )
                {
                    rewind( pending );
                    while ( fgets( buf, sizeof(buf), pending ) != NULL )
                    {
                        char *answer;
                        size_t len = strlen( buf );

                        while ( len > 0
                          && ( buf[len - 1] == '\n' || buf[len - 1] == '\r' ) )
                            buf[--len] = '\0';
                        if ( buf[0] == '\0' )
                            continue;
                        answer = strchr( buf, '\t' );
                        if ( answer == NULL )
                            continue;
                        *answer++ = '\0';
                        if ( buf[0] == '\0' || answer[0] == '\0' )
                            continue;
                        if ( oracle_deliver( mob, buf, answer ) )
                        {
                            /* She left; the rest of the batch has nobody
                               to answer and the mob is gone. */
                            fclose( pending );
                            return TRUE;
                        }
                    }
                }
                fclose( pending );
            }
        }
    }

    if ( oracle_mob != NULL )
    {
        long now = (long) ( current_time > 0 ? current_time : time(NULL) );

        /* The audience has a hard limit; warn a minute before it ends. */
        if ( oracle_started > 0 && now - (long) oracle_started >= ORACLE_SESSION_SECONDS )
        {
            act( "$n says 'The vision fades.  Our time is done.'",
                mob, NULL, NULL, TO_ROOM );
            oracle_dismiss( TRUE );
            return TRUE;
        }
        if ( oracle_started > 0 && !oracle_warned
          && now - (long) oracle_started >= ORACLE_SESSION_SECONDS - 60 )
        {
            oracle_warned = TRUE;
            act( "$n says 'My sight grows dim.  Ask your last.'",
                mob, NULL, NULL, TO_ROOM );
        }

        /* Or sooner, if her supplicant has fallen silent. */
        if ( oracle_last > 0 && now - (long) oracle_last > ORACLE_IDLE_SECONDS )
        {
            act( "$n says 'You have fallen quiet.  I will return to my rest.'",
                mob, NULL, NULL, TO_ROOM );
            oracle_dismiss( TRUE );
            return TRUE;
        }
    }

    return FALSE;
}


/* Is anybody hunting this character right now -- a mobile, or a player
   on their trail with TRACK? */
static bool oracle_is_hunted( CHAR_DATA *ch )
{
    LIST_ITERATOR iter;
    CHAR_DATA *vch;

    FOR_EACH_CHARACTER( iter, vch )
    {
        if ( vch != ch && vch->hunting == ch )
            return TRUE;
    }
    return FALSE;
}

/*
 * No PRAY straight out of trouble (owner, 2026-11-13: "prevent players
 * from fleeing and then immediately praying just to get away from a mob or
 * a pkiller"). A flee holds PRAY off ORACLE_FLEE_WAIT seconds, or
 * ORACLE_PK_WAIT from a player; every round of a fight between players
 * holds it off ORACLE_PK_WAIT for both. Memory only: quitting is its own
 * way out and needs none. TOC_ORACLE_FLEE_WAIT (seconds, both) for tests.
 */
#define ORACLE_FLEE_WAIT    180
#define ORACLE_PK_WAIT      600

static long oracle_wait_secs( long normal )
{
    const char *env = getenv( "TOC_ORACLE_FLEE_WAIT" );

    if ( env != NULL && atol( env ) > 0 )
        return UMIN( atol( env ), normal );
    return normal;
}

static void oracle_hold_prayer( CHAR_DATA *ch, long seconds )
{
    long until;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    until = (long) current_time + oracle_wait_secs( seconds );
    if ( until > ch->pcdata->pray_after )
        ch->pcdata->pray_after = until;
}

void oracle_note_flight( CHAR_DATA *ch, CHAR_DATA *from )
{
    oracle_hold_prayer( ch, from != NULL && !IS_NPC(from) ? ORACLE_PK_WAIT : ORACLE_FLEE_WAIT );
}

void oracle_note_pk_fight( CHAR_DATA *ch )
{
    oracle_hold_prayer( ch, ORACLE_PK_WAIT );
}


/*
 * PRAY -- the supplicant is drawn out of the world into the Oracle's
 * sanctum, the way rope trick or haven takes a caster aside.  The bead
 * curtain (down) leads back to the room they prayed in; so does saying DONE,
 * and so does the end of the audience.  One supplicant at a time: the
 * sanctum is solitary, no-recall and safe.  Never an escape: not in combat,
 * not while the blood is still up after a fight or a flight, and not while
 * something is hunting you.
 */
void do_pray( CHAR_DATA *ch, char *argument )
{
    char buf[MAX_STRING_LENGTH];
    MOB_INDEX_DATA *idx;
    CHAR_DATA *mob;
    ROOM_INDEX_DATA *sanctum;
    ROOM_INDEX_DATA *origin;

    UNUSED_PARAM(argument);

    if ( IS_NPC(ch) )
        return;

    feature_used( ch, FEAT_ORACLE );

    if ( ch->in_room == NULL )
    {
        send_to_char( "You are nowhere the Oracle could reach you.\n\r", ch );
        return;
    }

    if ( ch->in_room->vnum == ROOM_VNUM_ORACLE )
    {
        send_to_char( "You are already in her sanctum.  Use SAY <question> (or ASK <question>) to speak with her, or LEAVE to return.\n\r", ch );
        return;
    }

    if ( ch->fighting != NULL || ch->position == POS_FIGHTING )
    {
        send_to_char( "You cannot pray in the heat of battle.\n\r", ch );
        return;
    }

    /* Battleticks outlast the fight -- and cover the moments after a flee. */
    if ( ch->battleticks > 0 )
    {
        send_to_char( "Your blood is still up.  Let the fighting settle before you pray.\n\r", ch );
        return;
    }

    if ( oracle_is_hunted( ch ) )
    {
        send_to_char( "Something is hunting you.  The Oracle will not hide you from it.\n\r", ch );
        return;
    }

    /* Fled, or fought a player, a moment ago (oracle_note_flight). */
    if ( ch->pcdata != NULL && ch->pcdata->pray_after > (long) current_time
    &&   !IS_IMMORTAL(ch) )
    {
        long left = ch->pcdata->pray_after - (long) current_time;

        snprintf( buf, sizeof(buf), "You are fresh from a fight.  The Oracle will not hide you "
                  "from it (%ld second%s more).\n\r", left, left == 1 ? "" : "s" );
        send_to_char( buf, ch );
        return;
    }

    /* An audience is a room outside the cell (jail.c): refused before
       she is asked, so nothing is left to undo. */
    if ( jail_refuses( ch ) )
        return;

    /* Never a way out of a death trap, a cell or a duel. */
    if ( IS_SET( ch->in_room->room_flags, ROOM_DT )
      || IS_SET( ch->in_room->room_flags, ROOM_JAIL )
      || IS_SET( ch->in_room->room_flags, ROOM_ARENA )
      || ( ch->in_room->affected != NULL
        && ch->in_room->affected->type == EXTRA_DIMENSIONAL ) )
    {
        send_to_char( "Your prayer cannot reach her from here.\n\r", ch );
        return;
    }

    /* Barred by a god (ORACLE BAN). */
    if ( ch->pcdata != NULL && ch->pcdata->no_oracle )
    {
        send_to_char( "The gods have barred you from the Oracle's sight.\n\r", ch );
        return;
    }

    /* Held out after wasting her sight too often. */
    {
        time_t now = current_time > 0 ? current_time : time(NULL);

        if ( oracle_cooldown_until > now
          && !str_cmp( oracle_cooldown_name, ch->name ) )
        {
            send_to_char(
                "The Oracle will not hear you just now.  Reflect, and return later.\n\r",
                ch );
            return;
        }
    }

    if ( oracle_mob != NULL )
    {
        send_to_char( "The Oracle is attending to someone else right now.  "
                      "Pray again in a little while.\n\r", ch );
        return;
    }

    if ( ( idx = get_mob_index( MOB_VNUM_ORACLE ) ) == NULL
      || ( sanctum = get_room_index( ROOM_VNUM_ORACLE ) ) == NULL )
    {
        send_to_char( "You pray, but no answer comes.\n\r", ch );
        return;
    }

    /* Anyone left in the sanctum with no audience (a reboot, a quit) is shown
       out before the next supplicant arrives. */
    {
        CHAR_DATA *vch;
        CHAR_DATA *vch_next;
        ROOM_INDEX_DATA *temple = get_room_index( ROOM_VNUM_TEMPLE );

        for ( vch = sanctum->people; vch != NULL; vch = vch_next )
        {
            vch_next = vch->next_in_room;
            if ( IS_NPC(vch) || IS_IMMORTAL(vch) || temple == NULL )
                continue;
            send_to_char( "The sanctum dims, and you find yourself elsewhere.\n\r", vch );
            release_mount( vch );
            char_from_room( vch );
            char_to_room( vch, temple );
            do_look( vch, "auto" );
        }
    }

    origin = ch->in_room;

    act( "You bow your head in prayer.  The world falls away in a curl of "
        "incense, and you open your eyes somewhere else.", ch, NULL, NULL, TO_CHAR );
    act( "$n bows $s head in prayer and is gone in a curl of incense smoke.",
        ch, NULL, NULL, TO_ROOM );

    /* Move the supplicant before the globals are set, so the departure hook
       in char_from_room has nothing to act on. A mount is left behind:
       the rider comes down, or it stood "ridden" where it was left
       (review, Dec 4, 2026). */
    release_mount( ch );
    char_from_room( ch );
    char_to_room( ch, sanctum );
    oracle_set_way_out( origin );

    mob = create_mobile( idx );
    mob->spec_fun = spec_lookup( "spec_oracle" );
    char_to_room( mob, sanctum );

    oracle_mob = mob;
    toc_strlcpy( oracle_summoner, ch->name, sizeof(oracle_summoner) );
    oracle_room_vnum = sanctum->vnum;
    oracle_origin_vnum = origin->vnum;
    oracle_last = current_time > 0 ? current_time : time(NULL);
    oracle_started = oracle_last;
    oracle_warned = FALSE;
    oracle_strikes = 0;
    oracle_last_question[0] = '\0';
    oracle_last_answer[0] = '\0';

    /* A new audience: the poller forgets the last one's conversation. */
    oracle_spool_control( ch, "SITTING" );

    do_look( ch, "auto" );
    act( "$n murmurs, 'Say what you would know, and I will answer.  Say WRONG "
        "if I err, and DONE, or part the beads, when you are finished.'",
        mob, NULL, NULL, TO_ROOM );

    /* An easter egg: she sees the mind for what it is.  Said only to the
       supplicant, so it gives nothing away to the room. */
    if ( ch->pcdata != NULL )
    {
        if ( ch->pcdata->psionic > 0 )
            act( "$n's clouded eyes linger on you a moment too long.  'Your mind is louder than most.'",
                mob, NULL, ch, TO_VICT );
        else if ( ch->pcdata->psionic_grant_pending
               || ( ch->pcdata->num_remorts >= 2 && ch->pcdata->psionic <= 0 ) )
            act( "$n pauses, as though something about you puzzles her.  'There is something unusual about your mind, seeker.'",
                mob, NULL, ch, TO_VICT );
    }

    snprintf( buf, sizeof(buf), "Oracle: %s prayed from room %d (%s) and entered her sanctum.",
              ch->name, origin->vnum,
              origin->name != NULL ? origin->name : "?" );
    log_string( buf );
    wizinfo( buf, LEVEL_IMMORTAL );
    oracle_journal( "SUMMON", ch->name, origin->vnum, "" );
}


/* Read the last of the transcript back for an immortal. */
static void oracle_show_transcript( CHAR_DATA *ch )
{
#define ORACLE_TAIL 24
    FILE *fp;
    char ring[ORACLE_TAIL][MAX_STRING_LENGTH];
    char line[MAX_STRING_LENGTH];
    char out[MAX_STRING_LENGTH];
    int count = 0;
    int i;

    fp = fopen( ORACLE_JOURNAL_FILE, "r" );
    if ( fp == NULL )
    {
        send_to_char( "No Oracle conversations have been recorded yet.\n\r", ch );
        return;
    }

    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        size_t len = strlen( line );
        while ( len > 0 && ( line[len - 1] == '\n' || line[len - 1] == '\r' ) )
            line[--len] = '\0';
        toc_strlcpy( ring[count % ORACLE_TAIL], line, sizeof(ring[0]) );
        count++;
    }
    fclose( fp );

    if ( count == 0 )
    {
        send_to_char( "No Oracle conversations have been recorded yet.\n\r", ch );
        return;
    }

    send_to_char( "Recent Oracle conversations:\n\r", ch );

    i = count > ORACLE_TAIL ? count - ORACLE_TAIL : 0;
    for ( ; i < count; i++ )
    {
        char copy[MAX_STRING_LENGTH];
        char *role;
        char *who;
        char *text;

        toc_strlcpy( copy, ring[i % ORACLE_TAIL], sizeof(copy) );
        strtok( copy, "\t" );            /* epoch, discarded */
        strtok( NULL, "\t" );            /* room, discarded */
        role = strtok( NULL, "\t" );
        who  = strtok( NULL, "\t" );
        text = strtok( NULL, "" );

        snprintf( out, sizeof(out), "  %-6s %-12s %s\n\r",
                  role != NULL ? role : "?",
                  who  != NULL ? who  : "?",
                  text != NULL ? text : "" );
        send_to_char( out, ch );
    }
#undef ORACLE_TAIL
}


/*
 * ORACLE -- staff status, playback and control.
 *   oracle            status, and the recent transcript
 *   oracle dismiss    send her home now
 */
void do_oracle( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];

    argument = one_argument( argument, arg );

    if ( arg[0] != '\0'
         && ( !str_prefix( arg, "ban" ) || !str_prefix( arg, "allow" ) ) )
    {
        char name[MAX_INPUT_LENGTH];
        CHAR_DATA *victim;
        bool banning = ( LOWER(arg[0]) == 'b' );

        one_argument( argument, name );
        if ( name[0] == '\0' )
        {
            send_to_char( "Syntax: oracle ban <player>, or oracle allow <player>.\n\r", ch );
            return;
        }
        if ( ( victim = get_char_world( ch, name ) ) == NULL )
        {
            send_to_char( "They are not in this world.\n\r", ch );
            return;
        }
        if ( IS_NPC(victim) || victim->pcdata == NULL )
        {
            send_to_char( "Only players can be barred.\n\r", ch );
            return;
        }
        /* The rule DISCONNECT and TRANSFER keep: no barring one's equal
           or better (review, Dec 4, 2026). */
        if ( victim_outranks( ch, victim ) )
        {
            send_to_char( "You cannot bar or restore someone of your rank or above.\n\r", ch );
            return;
        }

        victim->pcdata->no_oracle = banning ? 1 : 0;
        save_char_obj( victim );

        snprintf( buf, sizeof(buf), "Oracle: %s %s %s.",
                  ch->name, banning ? "barred" : "restored", victim->name );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );

        snprintf( buf, sizeof(buf), "%s %s the Oracle.\n\r", victim->name,
                  banning ? "can no longer pray to" : "may pray to" );
        send_to_char( buf, ch );

        /* If the one being barred has her right now, send her home. */
        if ( banning && oracle_mob != NULL
          && !str_cmp( oracle_summoner, victim->name ) )
            oracle_dismiss( TRUE );
        return;
    }

    if ( arg[0] != '\0'
         && ( !str_prefix( arg, "dismiss" ) || !str_prefix( arg, "purge" ) ) )
    {
        if ( oracle_mob == NULL )
        {
            send_to_char( "The Oracle is not abroad.\n\r", ch );
            return;
        }
        snprintf( buf, sizeof(buf), "Oracle: %s sent her home (was attending %s).",
                  ch->name, oracle_summoner );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
        oracle_dismiss( TRUE );
        send_to_char( "You send the Oracle home.\n\r", ch );
        return;
    }

    if ( oracle_mob != NULL )
        snprintf( buf, sizeof(buf),
                  "The Oracle attends %s in her sanctum (prayed from room %d).\n\r",
                  oracle_summoner, oracle_origin_vnum );
    else
        snprintf( buf, sizeof(buf), "The Oracle is not currently summoned.\n\r" );
    send_to_char( buf, ch );

    oracle_show_transcript( ch );
}
