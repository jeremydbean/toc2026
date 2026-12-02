/***************************************************************************
 * bugreply.c -- answering a player's BUG, TYPO or IDEA with a note.
 *
 * Owner, 2026-11-22: "when players report bug reports, reply to them with
 * the fixes also". The fixes are made in a session that can only push to
 * GitHub, so the reply travels with the fix: an entry in
 * area/bug_replies.dat (code, deployed with the change it describes),
 *
 *     @ <id> <yyyy-mm-dd> <Player>
 *     the reply, one or more lines; a blank line is a paragraph break
 *
 * ended by the next "@" line or the end of the file ("#" lines are
 * comments). At every serving boot -- so the moment the fix is live --
 * each entry dated within BUG_REPLY_DAYS whose id is on no note yet is
 * posted to the board as a note from the Immortals to that player,
 * subject "Re: your report [<id>]". The board is the record: notes never
 * expire and reach git with the state sync, so a reply is posted once,
 * and the player is told of it at login like any unread note. A name
 * that is not a character's is skipped and logged. Ids are never reused.
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "merc.h"
#include "holiday_rules.h"

#define BUG_REPLY_FILE   "bug_replies.dat"
#define BUG_REPLY_DAYS   30
#define BUG_REPLY_TEXT   4096
#define BUG_REPLY_SENDER "Immortals"

static bool bug_reply_name_ok( const char *name )
{
    size_t n = strlen( name );
    size_t i;

    if ( n < 2 || n > 12 )
        return false;
    for ( i = 0; i < n; i++ )
        if ( !isalpha( (unsigned char) name[i] ) )
            return false;
    return true;
}

static bool bug_reply_id_ok( const char *id )
{
    size_t n = strlen( id );
    size_t i;

    if ( n == 0 || n > 40 )
        return false;
    for ( i = 0; i < n; i++ )
        if ( !isalnum( (unsigned char) id[i] ) && id[i] != '-' && id[i] != '_' )
            return false;
    return true;
}

/* The entry's date, at noon UTC, or 0 for one that is not a real date:
   read exactly (holiday_parse_date), because sscanf's "%4d-%2d-%2d" took
   2026-02-31 and mktime made it March 3, and took trailing text
   (review, 2026-11-22). */
static time_t bug_reply_date( const char *date )
{
    int y, m, d;

    if ( !holiday_parse_date( date, &y, &m, &d ) || y < 2000 )
        return 0;
    return (time_t) holiday_days_from_civil( y, m, d ) * 24 * 60 * 60
         + 12 * 60 * 60;
}

/* Posted already: a note from the Immortals to exactly that player with
   exactly this reply's subject. It was any note whose subject held the
   tag, so a player's own note titled "[<id>]" -- or anybody's, to
   anybody -- kept the real reply from ever being posted (review,
   2026-11-22). */
static bool bug_reply_posted( const char *id, const char *player )
{
    char subject[96];
    NOTE_DATA *pnote;

    snprintf( subject, sizeof(subject), "Re: your report [%s]", id );
    for ( pnote = note_list; pnote != NULL; pnote = pnote->next )
        if ( pnote->subject != NULL && pnote->sender != NULL
        &&   pnote->to_list != NULL
        &&   !strcmp( pnote->subject, subject )
        &&   !str_cmp( pnote->sender, BUG_REPLY_SENDER )
        &&   !str_cmp( pnote->to_list, player ) )
            return true;
    return false;
}

static NOTE_DATA *bug_reply_post( const char *id, const char *player, const char *text )
{
    char subject[96];
    char date[64];
    NOTE_DATA *pnote;
    NOTE_DATA *last;
    size_t length;

    snprintf( subject, sizeof(subject), "Re: your report [%s]", id );
    toc_strlcpy( date, ctime( &current_time ), sizeof(date) );
    length = strlen( date );
    while ( length > 0 && ( date[length - 1] == '\n' || date[length - 1] == '\r' ) )
        date[--length] = '\0';

    pnote = alloc_mem( sizeof(*pnote) );
    pnote->next       = NULL;
    pnote->sender     = str_dup( BUG_REPLY_SENDER );
    pnote->date       = str_dup( date );
    pnote->to_list    = str_dup( player );
    pnote->subject    = str_dup( subject );
    pnote->text       = str_dup( text );
    /* A tilde ends a notes.txt field (save_notes): REPORTS REPLY, a queued
       reply and bug_replies.dat all come through here. */
    smash_tilde( pnote->to_list );
    smash_tilde( pnote->subject );
    smash_tilde( pnote->text );
    pnote->old_text   = NULL;
    pnote->date_stamp = note_next_stamp( );     /* never below the board's newest */
    pnote->seq        = note_next_seq( );   /* replies queued together share a second */

    if ( note_list == NULL )
        note_list = pnote;
    else
    {
        for ( last = note_list; last->next != NULL; last = last->next )
            ;
        last->next = pnote;
    }
    return pnote;
}

/* One entry read: post it if it is due. True when a note was added. */
static bool bug_reply_entry( const char *id, const char *date, const char *player,
                             char *text )
{
    char buf[MAX_STRING_LENGTH];
    char name[16];
    time_t when = bug_reply_date( date );
    size_t length = strlen( text );

    /* No trailing blank lines on the note. */
    while ( length > 0 && ( text[length - 1] == '\n' || text[length - 1] == '\r' ) )
        text[--length] = '\0';

    if ( !bug_reply_id_ok( id ) || when == 0 || !bug_reply_name_ok( player )
    ||   text[0] == '\0' )
    {
        snprintf( buf, sizeof(buf), "Bug replies: entry '%s' is malformed; skipped.", id );
        log_string( buf );
        return false;
    }
    /* Too old, or not yet: an entry dated ahead waits for its day (a
       day's grace for the zone it was written in), or it went out before
       the fix it describes was live. */
    if ( current_time - when > (time_t) BUG_REPLY_DAYS * 24 * 60 * 60
    ||   when - current_time > (time_t) 24 * 60 * 60 )
        return false;

    toc_strlcpy( name, player, sizeof(name) );
    name[0] = (char) UPPER( name[0] );
    /* A player renamed since the reply was written is answered under the
       name they have now (renames.c): the old one is nobody else's, and
       the reply posted before the rename was moved to the new name with
       the rest of the board, so this finds it and posts nothing twice
       (review of 2b6b5826d, 2026-11-23). */
    {
        char now[sizeof(name)];

        if ( rename_current_name( name, now, sizeof(now) ) )
            toc_strlcpy( name, now, sizeof(name) );
    }
    if ( bug_reply_posted( id, name ) )
        return false;
    if ( player_file_presence( name ) == PLAYER_FILE_ABSENT )
    {
        snprintf( buf, sizeof(buf), "Bug replies: no character %s for '%s'; skipped.",
                  name, id );
        log_string( buf );
        return false;
    }

    bug_reply_post( id, name, text );
    snprintf( buf, sizeof(buf), "Bug replies: posting '%s' to %s.", id, name );
    log_string( buf );
    return true;
}

void bug_replies_post( void )
{
    FILE *fp;
    char line[MAX_STRING_LENGTH];
    char id[64] = "";
    char date[32] = "";
    char player[32] = "";
    char *text;
    size_t used = 0;
    bool in_entry = false;
    int posted = 0;
    NOTE_DATA *tail;

    if ( ( fp = fopen( BUG_REPLY_FILE, "r" ) ) == NULL )
        return;
    /* The board's last note before this pass: whatever follows it is
       this pass's, and is taken back if the board cannot be written. */
    for ( tail = note_list; tail != NULL && tail->next != NULL; tail = tail->next )
        ;
    text = malloc( BUG_REPLY_TEXT );
    if ( text == NULL )
    {
        fclose( fp );
        return;
    }
    text[0] = '\0';

    for ( ;; )
    {
        bool at_end = fgets( line, sizeof(line), fp ) == NULL;
        size_t n;

        if ( at_end || line[0] == '@' )
        {
            if ( in_entry && bug_reply_entry( id, date, player, text ) )
                posted++;
            if ( at_end )
                break;
            id[0] = date[0] = player[0] = '\0';
            if ( sscanf( line, "@ %63s %31s %31s", id, date, player ) != 3 )
            {
                log_string( "Bug replies: a header is not '@ <id> <date> <player>'; skipped." );
                in_entry = false;
                continue;
            }
            in_entry = true;
            used = 0;
            text[0] = '\0';
            continue;
        }
        if ( line[0] == '#' || !in_entry )
            continue;

        /* Lines end \n\r on the board, as NOTE + writes them. */
        n = strcspn( line, "\r\n" );
        line[n] = '\0';
        if ( used == 0 && n == 0 )
            continue;   /* no leading blank lines */
        if ( used + n + 3 >= BUG_REPLY_TEXT )
            continue;   /* too long: the rest is left off, whole lines only */
        memcpy( text + used, line, n );
        used += n;
        text[used++] = '\n';
        text[used++] = '\r';
        text[used] = '\0';
    }

    fclose( fp );
    free( text );
    if ( posted <= 0 )
        return;
    if ( save_notes( ) )
    {
        snprintf( line, sizeof(line), "Bug replies: posted %d repl%s; the board is saved.",
                  posted, posted == 1 ? "y" : "ies" );
        log_string( line );
        return;
    }
    /* Not on the disk: taken back off the board, so what players read is
       what the next boot will have, and the next boot -- which finds them
       unposted -- posts them then, once each (review, 2026-11-30). */
    while ( ( tail != NULL ? tail->next : note_list ) != NULL )
        note_unpost( tail != NULL ? tail->next : note_list );
    snprintf( line, sizeof(line), "Bug replies: the board could not be saved, so %d repl%s "
              "%s not posted; the next boot tries again.",
              posted, posted == 1 ? "y" : "ies", posted == 1 ? "was" : "were" );
    log_string( line );
}

/* REPORTS REPLY <player> <text>: staff answer a report from inside the
   game, at once (owner, 2026-11-29: "the game needs a built-in reply
   system for bug reports"). The same note as a bug_replies.dat entry --
   from the Immortals, "Re: your report [<id>]" -- with an id made of the
   time and the staff member's name, so it never meets a file entry's.
   A player online is told now; one offline sees it at login, like any
   unread note. False, and a reason in why, when nothing was posted. */
bool bug_reply_now( CHAR_DATA *staff, const char *given_id, const char *player,
                    const char *text, char *why, size_t why_size )
{
    char name[16];
    char now[16];
    char id[64];
    char stamp[32];
    char body[BUG_REPLY_TEXT];
    char buf[MAX_STRING_LENGTH];
    struct tm *tm_now = gmtime( &current_time );
    DESCRIPTOR_DATA *d;
    NOTE_DATA *pnote;
    size_t i, n;

    why[0] = '\0';
    if ( !bug_reply_name_ok( player ) )
    {
        snprintf( why, why_size, "That is not a character's name." );
        return false;
    }
    while ( *text == ' ' )
        text++;
    if ( text[0] == '\0' )
    {
        snprintf( why, why_size, "Say what to tell them." );
        return false;
    }
    toc_strlcpy( name, player, sizeof(name) );
    for ( i = 0; name[i] != '\0'; i++ )
        name[i] = (char) ( i == 0 ? UPPER( name[i] ) : LOWER( name[i] ) );
    if ( rename_current_name( name, now, sizeof(now) ) )
        toc_strlcpy( name, now, sizeof(name) );
    if ( player_file_presence( name ) == PLAYER_FILE_ABSENT )
    {
        snprintf( why, why_size, "There is no character named %s.", name );
        return false;
    }
    if ( given_id != NULL && given_id[0] != '\0' )
    {
        /* tools/reports.py --now: the id of the bug_replies.dat entry it
           wrote, so the boot after the fix finds it posted and skips it. */
        if ( !bug_reply_id_ok( given_id ) )
        {
            snprintf( why, why_size, "That reply id is not letters, digits, - or _." );
            return false;
        }
        toc_strlcpy( id, given_id, sizeof(id) );
        if ( bug_reply_posted( id, name ) )
        {
            snprintf( why, why_size, "%s already has that reply.", name );
            return false;
        }
    }
    else
    {
        if ( tm_now == NULL
        ||   strftime( stamp, sizeof(stamp), "%Y%m%d-%H%M%S", tm_now ) == 0 )
            toc_strlcpy( stamp, "now", sizeof(stamp) );
        snprintf( id, sizeof(id), "%s-%s", stamp,
                  staff != NULL && !IS_NPC(staff) ? staff->name : "staff" );
        for ( i = 0; id[i] != '\0'; i++ )
            if ( !isalnum( (unsigned char) id[i] ) && id[i] != '-' )
                id[i] = '_';
    }
    /* Lines end \n\r on the board, as NOTE + writes them. */
    n = (size_t) snprintf( body, sizeof(body) - 3, "%s", text );
    if ( n > sizeof(body) - 3 )
        n = strlen( body );
    toc_strlcpy( body + n, "\n\r", sizeof(body) - n );

    pnote = bug_reply_post( id, name, body );
    if ( !save_notes( ) )
    {
        /* Nobody is told of a reply the next boot would not have; off the
           board, so trying again posts it once (review, 2026-11-30). */
        note_unpost( pnote );
        snprintf( buf, sizeof(buf), "Bug replies: %s's reply to %s ('%s') was not sent: the "
                  "board could not be saved.", staff != NULL ? staff->name : "staff", name, id );
        log_string( buf );
        snprintf( why, why_size, "The note board could not be saved, so nothing was sent to "
                  "%s. Try again in a moment.", name );
        return false;
    }
    snprintf( buf, sizeof(buf), "Bug replies: %s answered %s ('%s').",
              staff != NULL ? staff->name : "staff", name, id );
    log_string( buf );
    for ( d = descriptor_list; d != NULL; d = d->next )
        if ( d->connected == CON_PLAYING && d->character != NULL
        &&   !IS_NPC(d->character) && !str_cmp( d->character->name, name ) )
            send_to_char( "{0BThe Immortals have answered your report. NOTE READ to see "
                          "it.{00\n\r", d->character );
    snprintf( why, why_size, "Sent to %s as a note.", name );
    return true;
}
