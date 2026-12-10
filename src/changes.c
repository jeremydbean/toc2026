/***************************************************************************
 * changes.c -- CHANGES: what is new, without telling a player twice.
 *
 * Owner, 2026-10-04: the list had grown long enough that nobody read to the
 * end of it. CHANGES now shows what is recent and what this character has
 * not already been shown three times; CHANGES ALL shows the whole history.
 * Owner, 2026-12-01: still too long. CHANGES shows at most the ten newest,
 * each in full once and as a one-line headline after; CHANGES ALL is one
 * numbered line an entry; CHANGES <number> reads one (do_changes).
 * Owner, 2026-12-02: now a little too brief. CHANGES (FULL, the default)
 * shows the ten newest in full every time; CHANGES BRIEF is the
 * 2026-12-01 way, saved per character (ChangesBrief); CHANGES FULL back.
 *
 * The entries live in area/changes.dat (code, not runtime state), each
 * headed "@ <id> <yyyy-mm-dd>" and ended by a blank line. Ids never change
 * and are never reused: a character's counts are kept by id, saved as
 * ChangesSeen under case 'C' in fread_char.
 *
 * A change only staff can use is headed "@ <id> <yyyy-mm-dd> staff" and
 * is shown to staff alone (owner, 2026-10-23): a player is never shown
 * it, by CHANGES or CHANGES ALL, and it is not in their count.
 ***************************************************************************/

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "interp.h"

#define CHANGES_FILE        "changes.dat"
#define CHANGES_MAX         2000   /* entry 401 went unread (Dec 5, 2026) */
#define CHANGES_TEXT        2048
#define CHANGES_ID          48     /* an id is read with %47s */
#define CHANGES_FRESH_DAYS  14     /* older than this, only CHANGES ALL */
#define CHANGES_SHOW_TIMES  3      /* shown this often, only CHANGES ALL */
#define CHANGES_NEWEST      10     /* CHANGES shows at most this many */

typedef struct change_entry
{
    char   id[CHANGES_ID];
    char   date[16];               /* yyyy-mm-dd */
    time_t when;
    char   text[CHANGES_TEXT];
    bool   staff;                  /* "staff" after the date */
} CHANGE_ENTRY;

static CHANGE_ENTRY *changes = NULL;
static int changes_count = 0;

static time_t change_date( const char *date )
{
    struct tm tm;
    int y, m, d;

    if ( sscanf( date, "%d-%d-%d", &y, &m, &d ) != 3 )
        return 0;
    memset( &tm, 0, sizeof(tm) );
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = 12;
    return mktime( &tm );
}

void changes_load( void )
{
    FILE *fp;
    char line[MAX_STRING_LENGTH];
    CHANGE_ENTRY *cur = NULL;
    bool gap = false;

    if ( changes == NULL )
        changes = calloc( CHANGES_MAX, sizeof(*changes) );
    if ( changes == NULL )
        return;
    changes_count = 0;
    if ( ( fp = fopen( CHANGES_FILE, "r" ) ) == NULL )
    {
        log_string( "changes_load: no " CHANGES_FILE );
        return;
    }
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        size_t len = strlen( line );

        while ( len > 0 && ( line[len - 1] == '\n' || line[len - 1] == '\r' ) )
            line[--len] = '\0';
        /* A comment, anywhere: the website's reader (changes_index.py)
           skips one the same way. */
        if ( line[0] == '#' )
            continue;
        if ( line[0] == '@' )
        {
            if ( changes_count >= CHANGES_MAX )
            {
                bug( "load_changes: more than CHANGES_MAX entries; the oldest go unread", 0 );
                break;
            }
            cur = &changes[changes_count++];
            memset( cur, 0, sizeof(*cur) );
            gap = false;
            {
                char tag[16];
                int fields = sscanf( line + 1, "%47s %15s %15s",
                                     cur->id, cur->date, tag );

                if ( fields < 2 )
                {
                    changes_count--;
                    cur = NULL;
                    continue;
                }
                cur->staff = fields == 3 && !str_cmp( tag, "staff" );
            }
            cur->when = change_date( cur->date );
            continue;
        }
        if ( cur == NULL )
            continue;
        /* A blank line inside an entry is a paragraph break, as the
           website shows it (review, 2026-11-13: an entry's second paragraph
           was dropped in game and shown on the website). */
        if ( line[0] == '\0' )
        {
            gap = cur->text[0] != '\0';
            continue;
        }
        if ( cur->text[0] != '\0' )
            toc_strlcat( cur->text, gap ? "\n\r\n\r" : "\n\r", sizeof(cur->text) );
        gap = false;
        toc_strlcat( cur->text, "  ", sizeof(cur->text) );
        toc_strlcat( cur->text, line, sizeof(cur->text) );
    }
    fclose( fp );
    snprintf( line, sizeof(line), "changes_load: %d entries.", changes_count );
    log_string( line );
}

/* How many times this character has been shown entry id. */
static int seen_count( CHAR_DATA *ch, const char *id )
{
    const char *p;
    size_t len = strlen( id );

    if ( IS_NPC(ch) || ch->pcdata->changes_seen == NULL )
        return 0;
    for ( p = ch->pcdata->changes_seen; *p != '\0'; )
    {
        while ( *p == ' ' )
            p++;
        if ( !strncmp( p, id, len ) && p[len] == ':' )
        {
            /* "<id>:<count>", then a space or the end; a count that is
               not a whole number is no count, as atoi made it. */
            char count[16];
            size_t n = strcspn( p + len + 1, " " );
            int seen;

            if ( n >= sizeof(count) )
                return 0;
            memcpy( count, p + len + 1, n );
            count[n] = '\0';
            return parse_int( count, INT_MIN, INT_MAX, &seen ) ? seen : 0;
        }
        while ( *p != '\0' && *p != ' ' )
            p++;
    }
    return 0;
}

/* Rewrite the counts: every entry still in the file that has been seen,
   with the ones just shown counted once more. Ids no longer in the file
   fall away, so the field stays bounded. */
static void count_shown( CHAR_DATA *ch, const bool *shown )
{
    char out[4 * MAX_STRING_LENGTH];
    char item[64];
    int i;

    if ( IS_NPC(ch) )
        return;
    out[0] = '\0';
    for ( i = 0; i < changes_count; i++ )
    {
        int n = seen_count( ch, changes[i].id ) + ( shown[i] ? 1 : 0 );

        if ( n <= 0 )
            continue;
        snprintf( item, sizeof(item), "%s%s:%d", out[0] != '\0' ? " " : "",
                  changes[i].id, UMIN( n, 99 ) );
        toc_strlcat( out, item, sizeof(out) );
    }
    free_string( ch->pcdata->changes_seen );
    ch->pcdata->changes_seen = str_dup( out );
}

/*
 * An entry's headline: its first sentence, as one line of at most width
 * characters ("..." where it is cut). The text is read past the two
 * spaces and line breaks changes_load put in.
 */
static void change_headline( int i, char *out, size_t width )
{
    const char *p = changes[i].text;
    size_t n = 0;
    bool space = false;

    if ( width < 4 )
    {
        out[0] = '\0';
        return;
    }
    while ( *p != '\0' && n + 1 < width )
    {
        char c = *p++;

        if ( c == ' ' || c == '\n' || c == '\r' )
        {
            space = n > 0;
            continue;
        }
        if ( space )
        {
            out[n++] = ' ';
            space = false;
            if ( n + 1 >= width )
                break;
        }
        out[n++] = c;
        /* The end of a sentence: . ! or ? before a space or the end. */
        if ( ( c == '.' || c == '!' || c == '?' )
        &&   ( *p == '\0' || *p == ' ' || *p == '\n' || *p == '\r' ) )
        {
            out[n] = '\0';
            return;
        }
    }
    out[n] = '\0';
    if ( *p != '\0' )
    {
        /* Cut: back to a word's end, and say so. */
        while ( n > 0 && n + 4 > width )
            n--;
        while ( n > 0 && out[n - 1] != ' ' )
            n--;
        while ( n > 0 && out[n - 1] == ' ' )
            n--;
        out[n] = '\0';
        toc_strlcat( out, "...", width );
    }
}

/* One numbered line: "  12  2026-11-30  <headline>". */
static void changes_line( DString *buf, int i, int number )
{
    char head[80];
    char line[160];

    change_headline( i, head, changes[i].staff ? 52 : 60 );
    snprintf( line, sizeof(line), "{0B%4d{00  %s  %s%s\n\r", number,
              changes[i].date, changes[i].staff ? "(staff) " : "", head );
    dstring_append_cstr( buf, line );
}

/* One entry in full, under its number and date; "(new)" if marked so. */
static void changes_full( DString *buf, int i, int number, bool fresh )
{
    char head[96];

    snprintf( head, sizeof(head), "{0B%d.  %s{00%s%s\n\r", number, changes[i].date,
              changes[i].staff ? "  (staff only)" : "", fresh ? "  (new)" : "" );
    dstring_append_cstr( buf, head );
    dstring_append_cstr( buf, changes[i].text );
    dstring_append_cstr( buf, "\n\r\n\r" );
}

/*
 * CHANGES, CHANGES ALL and CHANGES <number> (owner, 2026-12-01: the
 * list was too long to read). Entries are numbered newest first among
 * those this character may see, so a player's numbers skip the staff
 * entries.
 *
 *   CHANGES          FULL (the default): the CHANGES_NEWEST newest
 *                    entries in full every time, "(new)" on one not
 *                    shown before; then how many older ones there are.
 *                    BRIEF: the CHANGES_NEWEST newest still to see --
 *                    from the last two weeks, shown fewer than three
 *                    times -- in full the first time and as a headline
 *                    after.
 *   CHANGES ALL      one line each: number, date, headline. Paged.
 *   CHANGES <n>      entry n in full.
 *   CHANGES BRIEF    and CHANGES FULL: choose, saved (ChangesBrief).
 */
static void changes_mode( CHAR_DATA *ch, bool brief )
{
    if ( IS_NPC(ch) || ch->pcdata == NULL )
    {
        send_to_char( "Only players choose how CHANGES reads.\n\r", ch );
        return;
    }
    ch->pcdata->changes_brief = brief;
    if ( brief )
        send_to_char( "CHANGES is BRIEF now: each change in full once, then a one-line "
                      "headline.\n\rCHANGES FULL shows them in full again.\n\r", ch );
    else
        send_to_char( "CHANGES is FULL now: the ten newest changes in full, every time.\n\r"
                      "CHANGES BRIEF gives headlines for the ones you have read.\n\r", ch );
}

void do_changes( CHAR_DATA *ch, char *argument )
{
    /* Grown as it is written (growable output buffers, 2026-11-12). */
    DString buf;
    static bool shown[CHANGES_MAX];
    char arg[MAX_INPUT_LENGTH];
    bool all, staff, brief;
    int i, number = 0, count = 0, last_shown = 0, wanted = 0;

    one_argument( argument, arg );
    if ( arg[0] != '\0' && ( !str_prefix( arg, "brief" ) || !str_prefix( arg, "full" ) ) )
    {
        changes_mode( ch, !str_prefix( arg, "brief" ) );
        return;
    }
    all = arg[0] != '\0' && !str_prefix( arg, "all" );
    staff = is_staff( ch );
    brief = !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->changes_brief;
    if ( changes_count == 0 )
    {
        send_to_char( "There is no list of changes right now.\n\r", ch );
        return;
    }
    if ( arg[0] != '\0' && !all
    &&   ( !is_number( arg ) || !parse_int( arg, 1, INT_MAX, &wanted ) ) )
    {
        send_to_char( "Syntax: CHANGES, CHANGES ALL, CHANGES <number>, CHANGES BRIEF or "
                      "CHANGES FULL.\n\r", ch );
        return;
    }

    dstring_init_limit( &buf, DSTRING_OUTPUT_MAX );
    if ( all )
        dstring_append_cstr( &buf, "{0BEvery change, newest first.{00  "
                                   "CHANGES <number> reads one.\n\r\n\r" );
    else if ( wanted == 0 )
        dstring_append_cstr( &buf, "{0BWhat is new, newest first:{00\n\r\n\r" );

    for ( i = 0; i < changes_count; i++ )
    {
        shown[i] = false;
        if ( changes[i].staff && !staff )
            continue;
        number++;
        if ( all )
        {
            changes_line( &buf, i, number );
            continue;
        }
        if ( wanted > 0 )
        {
            if ( number == wanted )
            {
                changes_full( &buf, i, number, false );
                shown[i] = true;
                count++;
            }
            continue;
        }
        if ( !brief )
        {
            /* FULL: the newest, in full, whatever has been seen. */
            if ( count >= CHANGES_NEWEST )
                continue;
            changes_full( &buf, i, number, seen_count( ch, changes[i].id ) == 0 );
            shown[i] = true;
            count++;
            last_shown = number;
            continue;
        }
        if ( count >= CHANGES_NEWEST
        ||   current_time - changes[i].when > CHANGES_FRESH_DAYS * 24L * 60L * 60L
        ||   seen_count( ch, changes[i].id ) >= CHANGES_SHOW_TIMES )
            continue;
        if ( seen_count( ch, changes[i].id ) == 0 )
            changes_full( &buf, i, number, false );
        else
            changes_line( &buf, i, number );
        shown[i] = true;
        count++;
        last_shown = number;
    }

    if ( wanted > 0 && count == 0 )
    {
        char line[MAX_INPUT_LENGTH];

        snprintf( line, sizeof(line), "There is no change %d; CHANGES ALL lists all %d.\n\r",
                  wanted, number );
        send_to_char( line, ch );
        dstring_free( &buf );
        return;
    }
    if ( !all && wanted == 0 )
    {
        char tail[MAX_INPUT_LENGTH];

        if ( count == 0 )
        {
            dstring_free( &buf );
            if ( !brief )
                snprintf( tail, sizeof(tail), "There is no list of changes right now.\n\r" );
            else
                snprintf( tail, sizeof(tail), "Nothing new since you last looked.  %d changes: "
                          "CHANGES ALL lists them, CHANGES <number> reads one.\n\r"
                          "CHANGES FULL shows the newest in full every time.\n\r", number );
            send_to_char( tail, ch );
            return;
        }
        /* Every entry below the last one shown is older. */
        snprintf( tail, sizeof(tail), "\n\r%d older change%s: CHANGES ALL lists them, "
                  "CHANGES <number> reads one.\n\r%s\n\r",
                  number - last_shown, number - last_shown == 1 ? "" : "s",
                  brief ? "CHANGES FULL shows the newest in full every time."
                        : "CHANGES BRIEF makes the ones you have read one line each." );
        dstring_append_cstr( &buf, tail );
    }
    if ( !all )
        count_shown( ch, shown );
    page_to_char( dstring_cstr( &buf ), ch );
    dstring_free( &buf );
}


/*
 * The big update login alert, and UPDATE (owner, 2026-12-02).
 *
 * After a big release every character who played before it is shown a
 * short box at each login -- what the update is, HELP UPDATE for the
 * page, UPDATE CLEAR to stop it -- until they clear it. The cleared id
 * is saved (UpdateSeen, case 'U' in fread_char). A character made after
 * the release is marked at creation and never shown it; staff are shown
 * it like anyone.
 *
 * The next big update: change BIG_UPDATE_ID (any new word: every
 * character sees the alert again), BIG_UPDATE_NAME, and the HELP UPDATE
 * page in area/commands.are. TOC_UPDATE_ID in the environment stands in
 * for the id (the live tests' way to "bump" it).
 */
/* "2026-12-abilities" until Dec 3, 2026: the dungeons joined the notice
   (owner), so everyone who had cleared it is shown it once more. */
#define BIG_UPDATE_ID       "2026-12-dungeons"
/* One line in the box: at most 60 characters. */
#define BIG_UPDATE_NAME     "December 2026 -- dungeons, new abilities, Legacy and more."
/* How big it was: insertions since 6804be653 in src/ (game code), and in
   everything but player/, gods/, heroes/, wiki/, docs/, notes/ and log/
   (in all). Recounted Dec 3, 2026, with the dungeons. */
#define BIG_UPDATE_SIZE     "Over 40,000 new lines of game code (83,000 in all)."
/* The dungeons, in the box of their own line. */
#define BIG_UPDATE_DUNGEON  "{0FNEW:{00 random dungeons, levels 5 to 59 -- {0FHELP DUNGEON{00."

const char *big_update_id( void )
{
    const char *forced = getenv( "TOC_UPDATE_ID" );
    size_t i;

    if ( forced == NULL || forced[0] == '\0'
    ||   strlen( forced ) >= BIG_UPDATE_ID_SIZE )
        return BIG_UPDATE_ID;
    for ( i = 0; forced[i] != '\0'; i++ )
        if ( !isalnum( (unsigned char) forced[i] )
        &&   forced[i] != '-' && forced[i] != '_' && forced[i] != '.' )
            return BIG_UPDATE_ID;
    return forced;
}

static bool update_cleared( const CHAR_DATA *ch )
{
    return !strcmp( ch->pcdata->update_seen, big_update_id( ) );
}

static void update_clear( CHAR_DATA *ch )
{
    toc_strlcpy( ch->pcdata->update_seen, big_update_id( ),
                 sizeof(ch->pcdata->update_seen) );
}

/* At login, with the other notices (comm.c, after LEGACY's). */
void update_alert_login( CHAR_DATA *ch, bool new_character )
{
    TEXT_BOX *box;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || update_cleared( ch ) )
        return;
    /* Born after it: they read it fresh. Saved at once, so a crash
       before the next save does not show a new character the alert. */
    if ( new_character )
    {
        update_clear( ch );
        save_char_obj( ch );
        return;
    }
    if ( ( box = tbox_new( ) ) == NULL )
        return;
    tbox_rule( box );
    tbox_text( box, "{0FBIG UPDATE:{00 %s", BIG_UPDATE_NAME );
    tbox_text( box, "%s", BIG_UPDATE_SIZE );
    tbox_text( box, "%s", BIG_UPDATE_DUNGEON );
    tbox_text( box, "{0FHELP UPDATE{00 for what's new." );
    tbox_text( box, "{0FUPDATE CLEAR{00 (or {0FUPDATE OK{00) to stop this notice." );
    tbox_rule( box );
    send_to_char( "\n\r", ch );
    tbox_send( box, ch );
}

/*
 * The website notice (owner, Dec 6, 2026): a small box at login pointing
 * players at timesofchaos.com's accounts, Armory, Play button, board and
 * Help & Bugs. Every character is shown it -- new ones too, since the
 * website is for them as much -- at its first WEB_NOTICE_TIMES logins
 * from now, and never after; nothing to clear. HELP WEBSITE has the rest.
 */
#define WEB_NOTICE_TIMES    3

void web_notice_login( CHAR_DATA *ch )
{
    TEXT_BOX *box;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ch->pcdata->web_notice >= WEB_NOTICE_TIMES )
        return;
    if ( ( box = tbox_new( ) ) == NULL )
        return;
    ch->pcdata->web_notice++;
    tbox_rule( box );
    tbox_text( box, "{0FNEW:{00 make an account at {0Ftimesofchaos.com{00" );
    tbox_text( box, "Link your characters to see each one's Armory: gear," );
    tbox_text( box, "stats, achievements and upgrades for your level." );
    tbox_text( box, "Press Play to go straight in from your browser." );
    tbox_text( box, "Plus a message board, and Help & Bugs with replies." );
    tbox_text( box, "{0FHELP WEBSITE{00 for more." );
    tbox_rule( box );
    send_to_char( "\n\r", ch );
    tbox_send( box, ch );
}

/*
 * Untrained psionics reminder (owner, Dec 9, 2026): if a mortal awakens
 * psionic powers and leaves them sitting at 1% without practising any of
 * them, remind them at up to PSI_NOTICE_TIMES logins (once at least one
 * power is trainable at their level) how rare psionics are and how to
 * reach Salir to train them. Stops immediately once any power is trained
 * past 1%, or after PSI_NOTICE_TIMES logins. Saved as PsiNotice.
 */
#define PSI_NOTICE_TIMES    3

void psionic_notice_login( CHAR_DATA *ch )
{
    TEXT_BOX *box;
    char line[MAX_STRING_LENGTH];
    int sn;
    int trained = 0;
    int ready_now = 0;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   is_staff( ch )
    ||   ch->pcdata->psionic <= 0
    ||   ch->pcdata->psi_notice >= PSI_NOTICE_TIMES )
        return;

    for ( sn = 0; sn < MAX_SKILL; sn++ )
    {
        if ( skill_table[sn].name == NULL || !is_psionic_sn( sn ) )
            continue;
        if ( ch->pcdata->learned[sn] > 1 )
        {
            trained++;
            break;
        }
        if ( ch->pcdata->learned[sn] == 1
        &&   ch->class >= 0 && ch->class < MAX_CLASS
        &&   ch->level >= skill_table[sn].skill_level[ch->class] )
            ready_now++;
    }

    if ( trained > 0 || ready_now == 0 )
        return;

    if ( ( box = tbox_new( ) ) == NULL )
        return;

    ch->pcdata->psi_notice++;
    tbox_rule( box );
    tbox_text( box, "{0FPSIONICS:{00 a rare gift waits untrained" );
    snprintf( line, sizeof(line),
              "Few mortals ever awaken psionic powers, and %d of yours %s",
              ready_now, ready_now == 1 ? "is" : "are" );
    tbox_text( box, "%s", line );
    tbox_text( box, "still sitting untrained at 1%% at your level." );
    tbox_text( box, "Seek out Salir, The Monk of the Way in the Astral Plane:" );
    tbox_text( box, "{0FWALKTO SALIR{00 takes you straight to him, then {0FPRACTICE{00." );
    tbox_text( box, "{0FSKILLS{00 lists your powers; {0FHELP PSIONICS{00 explains them." );
    tbox_rule( box );
    send_to_char( "\n\r", ch );
    tbox_send( box, ch );
}

/*
 * UPDATE         the page (HELP UPDATE).
 * UPDATE CLEAR   no more login alert for this update; UPDATE OK the same.
 */
void do_update( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];

    one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        do_help( ch, "update" );
        return;
    }
    if ( str_cmp( arg, "clear" ) && str_cmp( arg, "ok" ) )
    {
        send_to_char( "Syntax: UPDATE, or UPDATE CLEAR (UPDATE OK) to stop the login "
                      "notice.\n\r", ch );
        return;
    }
    if ( IS_NPC(ch) || ch->pcdata == NULL )
    {
        send_to_char( "Only players have the update notice.\n\r", ch );
        return;
    }
    if ( update_cleared( ch ) )
    {
        send_to_char( "The update notice is already off.  HELP UPDATE reads it any "
                      "time.\n\r", ch );
        return;
    }
    update_clear( ch );
    save_char_obj( ch );
    send_to_char( "The update notice will not show at login again.  HELP UPDATE reads "
                  "it any time.\n\r", ch );
}

/*
 * Feature-discovery hints (owner, Dec 9, 2026): nudge mortals gently toward
 * useful commands and systems they have never used, once per feature at a
 * natural contextual moment and at most once per HINT_COOLDOWN_SECONDS.
 * Players can inspect unused features or toggle hints off via HINTS.
 */
#define HINT_COOLDOWN_SECONDS 600

struct feature_hint_entry
{
    unsigned long bit;
    int           min_level;
    const char   *command;
    const char   *summary;
    const char   *tip;
};

static const struct feature_hint_entry feature_hint_table[] =
{
    { FEAT_WIMPY,    3, "WIMPY",
      "Flee automatically when your hit points drop low",
      "Set WIMPY <hp> to flee automatically when your health gets low (HELP WIMPY)." },
    { FEAT_COMPARE,  4, "COMPARE",
      "Compare gear in your pack against what you are wearing",
      "Use COMPARE <item> to see whether a piece of gear is an upgrade before wearing or dropping it." },
    { FEAT_WALKTO,   4, "WALKTO",
      "Walk automatically to areas, trainers, shops, Hermie, or your corpse",
      "WALKTO <place> walks you there automatically (try WALKTO alone to list destinations, or WALKTO CORPSE)." },
    { FEAT_QUEST,    5, "AQUEST",
      "Take tasks from the Quest Master for quest points and rewards",
      "Try AQUEST REQUEST at the Quest Master for quest points and rewards (WALKTO QUESTMASTER; HELP QUEST)." },
    { FEAT_BANK,     5, "DEPOSIT",
      "Store extra coin safely in the Dresden bank",
      "Keep extra coin safe in the bank with DEPOSIT and BALANCE (WALKTO BANK; HELP BANK)." },
    { FEAT_GAINLIST, 6, "GAINLIST",
      "See every skill your class and guild can learn and who teaches it",
      "GAINLIST shows all skills your class and guild can learn; GAINLIST TRAINERS shows who teaches them." },
    { FEAT_STASH,    6, "STASH",
      "Store spare equipment safely between sessions",
      "Running low on pack space? STASH stores extra gear safely between sessions (HELP STASH)." },
    { FEAT_ORACLE,   6, "PRAY",
      "Visit the Oracle to ask any gameplay question in plain English",
      "Stuck on a question? Type PRAY to visit the Oracle and ask her in plain English (HELP ORACLE)." },
    { FEAT_AREAS,    8, "AREAS",
      "Browse hunting zones filtered by your level (e.g. AREAS 10 TO 20)",
      "Type AREAS <level> (e.g. AREAS 10 or AREAS 10 TO 20) to find hunting zones for your level." },
    { FEAT_DUNGEON,  5, "DUNGEON",
      "Run scaling Random Dungeon Floors for loot, XP, and marks",
      "Random Dungeon Floors open at level 5 for scaling loot and XP (WALKTO DUNGEON; HELP DUNGEON)." },
    { FEAT_SALVAGE, 10, "SALVAGE",
      "Break down unwanted dungeon gear into useful crafting materials",
      "You can SALVAGE unwanted dungeon gear for materials instead of dropping or sacrificing it (HELP SALVAGE)." },
    { FEAT_IDENTIFY,10, "IDENTIFY",
      "Awaken hidden powers on Rare, Epic, and Legendary dungeon gear",
      "That piece hides an extra power -- cast IDENTIFY, read an identify scroll, or visit Mirabel (WALKTO JEWELER)." },
    { 0UL, 0, NULL, NULL, NULL }
};

static int feature_hint_cooldown( void )
{
    const char *env = getenv( "TOC_HINT_COOLDOWN" );
    int secs = 0;

    if ( env != NULL && parse_int( env, 0, 86400, &secs ) )
        return secs;
    return HINT_COOLDOWN_SECONDS;
}

void feature_used( CHAR_DATA *ch, unsigned long bit )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    ch->pcdata->feats_used |= bit;
}

void feature_hint( CHAR_DATA *ch, unsigned long bit, bool immediate )
{
    const struct feature_hint_entry *e;
    char buf[MAX_STRING_LENGTH];
    int cooldown;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ch->desc == NULL || ch->desc->connected != CON_PLAYING )
        return;
    if ( is_staff( ch ) || ch->pcdata->hints_off )
        return;
    if ( ( ch->pcdata->feats_used & bit ) != 0
    ||   ( ch->pcdata->feats_hinted & bit ) != 0 )
        return;
    if ( !immediate && ch->fighting != NULL )
        return;

    for ( e = feature_hint_table; e->bit != 0UL; e++ )
        if ( e->bit == bit )
            break;
    if ( e->bit == 0UL || ch->level < e->min_level )
        return;

    cooldown = feature_hint_cooldown();
    if ( !immediate && ch->pcdata->last_hint_at != 0
    &&   ( current_time - ch->pcdata->last_hint_at ) < cooldown )
        return;

    ch->pcdata->feats_hinted |= bit;
    ch->pcdata->last_hint_at = current_time;
    snprintf( buf, sizeof(buf), "(Tip: %s  [HINTS OFF to silence tips])\n\r", e->tip );
    send_to_char( buf, ch );
}

void do_hints( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    const struct feature_hint_entry *e;
    int shown = 0;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;

    one_argument( argument, arg );
    if ( !str_cmp( arg, "off" ) )
    {
        ch->pcdata->hints_off = true;
        save_char_obj( ch );
        send_to_char( "Automatic feature hints are now OFF.  Type HINTS ON to turn them back on.\n\r", ch );
        return;
    }
    if ( !str_cmp( arg, "on" ) )
    {
        ch->pcdata->hints_off = false;
        save_char_obj( ch );
        send_to_char( "Automatic feature hints are now ON.\n\r", ch );
        return;
    }

    snprintf( buf, sizeof(buf), "Automatic feature hints are %s.  (HINTS ON / HINTS OFF)\n\r",
              ch->pcdata->hints_off ? "OFF" : "ON" );
    send_to_char( buf, ch );

    for ( e = feature_hint_table; e->bit != 0UL; e++ )
    {
        if ( ch->level < e->min_level )
            continue;
        if ( ( ch->pcdata->feats_used & e->bit ) != 0 )
            continue;
        if ( shown == 0 )
            send_to_char( "\n\rUseful commands and features you haven't tried yet:\n\r", ch );
        snprintf( buf, sizeof(buf), "  %-10s - %s\n\r", e->command, e->summary );
        send_to_char( buf, ch );
        shown++;
    }
    if ( shown == 0 )
        send_to_char( "You have already tried every recommended feature for your level!\n\r", ch );
}
