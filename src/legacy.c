/***************************************************************************
 * legacy.c -- LEGACY: abilities kept from past lives (owner, 2026-12-01).
 *
 * Every past life (ListRemorts: each life's class and guild) gives one
 * pick: a skill or spell that life's class could learn as its own -- given
 * to it, or GAINed by GAIN's own rules in its own guild, never a group sold
 * across classes such as arcane studies (ability_class_own, abilities.c) --
 * that the character's present class cannot learn (ability_learnable_map),
 * and that is not a psionic power or a remort gift. Two lives of one class
 * give two picks.
 *
 *  - The kept ability is treated as the present class's own at the level
 *    and rating its past class had it at (class_skill_level,
 *    class_skill_rating -- every gate that asked skill_level[ch->class]
 *    asks these): it opens at that level, any guildmaster teaches it
 *    (do_practice), and it improves by use (check_improve).
 *  - It starts at what the character had of it in that life: written down
 *    at every remort from this release on, read from the life's pre-remort
 *    snapshot (save.c's <Name>.YYYYMMDD_HHMMSS.remort) for a life before,
 *    and never below 20%: no record, an ability that life never learned
 *    or one newer than the record starts at 20%.
 *  - Picks are kept through every remort; one the new class can learn
 *    reopens. Each remort adds the pick of the life just left.
 *  - LEGACY walks through the open picks (an input mode, below, that
 *    answers only its own words: everything else runs as a command, so it
 *    never traps anyone). LEGACY LIST, OPTIONS, CHOOSE, RESET.
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include "merc.h"
#include "interp.h"
#include "magic.h"
#include <sys/types.h>
#include <dirent.h>

#define LEGACY_DEFAULT_PCT   20     /* no record, or less: the floor */

#define LEGACY_SRC_NONE       0     /* not looked for yet */
#define LEGACY_SRC_REMORT     1     /* written down at the remort */
#define LEGACY_SRC_SNAPSHOT   2     /* read from the pre-remort snapshot */
#define LEGACY_SRC_MISSING    3     /* no snapshot: everything 20% */

/* What looking for a life's snapshot found (review finding 10,
   2026-12-02): only true absence is recorded as LEGACY_SRC_MISSING. An
   I/O failure -- a directory or file that would not open for any reason
   but not being there, a read error, a copy cut short -- leaves the life
   unknown (LEGACY_SRC_NONE, never saved) and is read again before a pick
   is kept, so a moment's trouble never costs the percents for good. */
#define LEGACY_READ_FOUND     0
#define LEGACY_READ_ABSENT    1
#define LEGACY_READ_FAILED    2
/* No snapshot directory for the character at all (review, 2026-12-02,
   live-reproduced: a versions directory away for a moment -- a mount not
   up, a restore half done -- lowered a pick to 20% for good). Not
   recorded as missing: the life stays unknown (never saved), a pick is
   kept at the floor meanwhile, and the record is looked for again at
   every login (legacy_picks_recheck), raising the pick if it turns up.
   Only a directory that is there and holds no snapshot of that life is
   missing for good. */
#define LEGACY_READ_NODIR     3

#define LEGACY_WIZ_OFF        0
#define LEGACY_WIZ_WALK       1     /* LEGACY: every open pick in turn */
#define LEGACY_WIZ_CHOOSE     2     /* LEGACY CHOOSE: one answer, then closed */

static const char *const legacy_ordinal[LEGACY_LIVES] =
{
    "first", "second", "third", "fourth", "fifth"
};


/* ------------------------------------------------------------------ */
/* The lives                                                           */
/* ------------------------------------------------------------------ */

/* The next space-separated word of *p into out; false at the end. */
static bool legacy_word( const char **p, char *out, size_t size )
{
    const char *s = *p;
    size_t n = 0;

    while ( *s == ' ' || *s == '\t' )
        s++;
    if ( *s == '\0' )
    {
        *p = s;
        return false;
    }
    while ( *s != '\0' && *s != ' ' && *s != '\t' )
    {
        if ( n + 1 < size )
            out[n++] = *s;
        s++;
    }
    out[n] = '\0';
    *p = s;
    return true;
}

/*
 * The past lives from ListRemorts, as do_remort writes and reads it: one
 * life at a time, "<class>" alone for a monk or a necromancer and
 * "<class> <guild>" for everybody else. At most num_remorts and
 * LEGACY_LIVES of them; returns how many.
 */
static int legacy_lives( CHAR_DATA *ch, int cls[LEGACY_LIVES], int guild[LEGACY_LIVES] )
{
    const char *p;
    char word[MAX_INPUT_LENGTH];
    int n = 0, limit;

    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->pcdata->list_remorts == NULL )
        return 0;
    limit = UMIN( LEGACY_LIVES, ch->pcdata->num_remorts );
    p = ch->pcdata->list_remorts;
    while ( n < limit && legacy_word( &p, word, sizeof(word) ) )
    {
        int c, g = GUILD_NONE;

        if ( !parse_int( word, 0, MAX_CLASS - 1, &c ) )
            break;
        if ( c != CLASS_MONK && c != CLASS_NECRO )
        {
            if ( !legacy_word( &p, word, sizeof(word) ) )
                g = GUILD_NONE;
            else if ( !parse_int( word, 0, 99, &g ) )
                g = GUILD_NONE;
        }
        cls[n] = c;
        guild[n] = g;
        n++;
    }
    return n;
}

/* Each pick's past class, from ListRemorts: after a load and a remort. */
void legacy_refresh( CHAR_DATA *ch )
{
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    int n, i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    n = legacy_lives( ch, cls, guild );
    for ( i = 0; i < LEGACY_LIVES; i++ )
    {
        ch->pcdata->legacy_class[i] = (sh_int)( i < n ? cls[i] : -1 );
        if ( ch->pcdata->legacy_pick[i] < 0 || ch->pcdata->legacy_pick[i] >= MAX_SKILL
        ||   skill_table[ch->pcdata->legacy_pick[i]].name == NULL )
            ch->pcdata->legacy_pick[i] = 0;
    }
}

/* "a mage of the mages' guild", "a monk", "a thief with no guild". */
static void legacy_life_text( int cls, int guild, char *out, size_t size )
{
    static const char *const guilds[] =
        { "mages'", "clerics'", "thieves'", "warriors'" };

    if ( cls == CLASS_MONK || cls == CLASS_NECRO )
        snprintf( out, size, "a %s", class_table[cls].name );
    else if ( guild >= 0 && guild <= GUILD_WARRIOR )
        snprintf( out, size, "a %s of the %s guild", class_table[cls].name, guilds[guild] );
    else
        snprintf( out, size, "a %s with no guild", class_table[cls].name );
}

/* "Frozen Tomb": a skill's name with each word capitalised. */
static void legacy_title( int sn, char *out, size_t size )
{
    size_t i;
    bool start = true;

    toc_strlcpy( out, skill_table[sn].name, size );
    for ( i = 0; out[i] != '\0'; i++ )
    {
        if ( start && isalpha( (unsigned char) out[i] ) )
            out[i] = (char) toupper( (unsigned char) out[i] );
        start = out[i] == ' ' || out[i] == '-';
    }
}


/* ------------------------------------------------------------------ */
/* The gates: a pick as the class's own                                */
/* ------------------------------------------------------------------ */

/* A pick that counts: a real skill, a real past class, and a level that
   class had it at below immortal. A pick from a file is checked against
   what the class can learn only at login (legacy_validate); a load that
   is no login (copyover, an offline load) or an edited table could hold
   one at level -1, which do_spells and do_skills index their columns by
   (review, 2026-12-01). */
static bool legacy_pick_live( const CHAR_DATA *ch, int i )
{
    int sn = ch->pcdata->legacy_pick[i], cls = ch->pcdata->legacy_class[i];
    int lv;

    if ( sn <= 0 || sn >= MAX_SKILL || cls < 0 || cls >= MAX_CLASS
    ||   skill_table[sn].name == NULL )
        return false;
    lv = skill_table[sn].skill_level[cls];
    return lv >= 0 && lv < LEVEL_IMMORTAL;
}

/* The level a kept ability opens at (its past class's), or -1. */
int legacy_skill_level( const CHAR_DATA *ch, int sn )
{
    int i, level = -1;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || sn <= 0 || sn >= MAX_SKILL )
        return -1;
    for ( i = 0; i < LEGACY_LIVES; i++ )
        if ( legacy_pick_live( ch, i ) && ch->pcdata->legacy_pick[i] == sn )
        {
            int lv = skill_table[sn].skill_level[ch->pcdata->legacy_class[i]];

            if ( level < 0 || lv < level )
                level = lv;
        }
    return level;
}

bool legacy_kept( const CHAR_DATA *ch, int sn )
{
    return legacy_skill_level( ch, sn ) >= 0;
}

/*
 * A skill staff gave with SET SKILL (owner, Dec 11, 2026: "make sure skills
 * given by immortals work regardless of your class/guild"). Alaric, a
 * level-57 monk, was set identify 100 and still could not cast it: monks
 * have it at 62, so every gate (CAST, SPELLS, get_skill, the (Upgrade)
 * tag) read it as not yet reached. A granted skill opens at the lowest
 * level any class has it, or at once if that is above the holder.
 */
bool skill_granted( const CHAR_DATA *ch, int sn )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
        && sn > 0 && sn < MAX_SKILL && skill_table[sn].name != NULL
        && ch->pcdata->granted[sn] && ch->pcdata->learned[sn] > 0;
}

static int granted_skill_level( const CHAR_DATA *ch, int sn )
{
    int cl, best = -1;

    for ( cl = 0; cl < MAX_CLASS; cl++ )
    {
        int l = skill_table[sn].skill_level[cl];

        if ( l >= 0 && ( best < 0 || l < best ) )
            best = l;
    }
    return best < 0 || best > ch->level ? UMAX( 0, ch->level ) : best;
}

/* Every grant goes with the skills (remort, a guild switch). */
void skill_grants_forget( CHAR_DATA *ch )
{
    int sn;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    for ( sn = 0; sn < MAX_SKILL; sn++ )
        ch->pcdata->granted[sn] = false;
}

/* The class's level for sn, or a kept ability's past class's if lower,
   or a granted one's (skill_granted). */
int class_skill_level( const CHAR_DATA *ch, int sn )
{
    int level, kept;

    if ( sn < 0 || sn >= MAX_SKILL )
        return MAX_LEVEL + 1;
    level = skill_table[sn].skill_level[ch->class];
    kept = legacy_skill_level( ch, sn );
    if ( kept >= 0 && kept < level )
        level = kept;
    if ( skill_granted( ch, sn ) )
    {
        int granted = granted_skill_level( ch, sn );

        if ( level < 0 || granted < level )
            level = granted;
    }
    return level;
}

/* The class's rating for sn (practice gain, check_improve); a kept
   ability the class has none for takes its past class's. */
int class_skill_rating( const CHAR_DATA *ch, int sn )
{
    int rating, i;

    if ( sn < 0 || sn >= MAX_SKILL )
        return 0;
    rating = skill_table[sn].rating[ch->class];
    if ( rating > 0 || IS_NPC(ch) || ch->pcdata == NULL )
        return rating;
    for ( i = 0; i < LEGACY_LIVES; i++ )
        if ( legacy_pick_live( ch, i ) && ch->pcdata->legacy_pick[i] == sn )
            return UMAX( 1, skill_table[sn].rating[ch->pcdata->legacy_class[i]] );
    return rating;
}

/* PRACTICE <kept ability> [n|max]: the pick named, for any guildmaster
   to teach; -1 if the words name none. */
int legacy_practice_sn( CHAR_DATA *ch, const char *argument )
{
    char what[MAX_INPUT_LENGTH];
    char *last;
    size_t len;
    int i;

    if ( IS_NPC(ch) || ch->pcdata == NULL || argument == NULL )
        return -1;
    toc_strlcpy( what, argument, sizeof(what) );
    len = strlen( what );
    while ( len > 0 && what[len - 1] == ' ' )
        what[--len] = '\0';
    if ( ( last = strrchr( what, ' ' ) ) != NULL
    &&   ( !str_cmp( last + 1, "max" ) || !str_cmp( last + 1, "all" ) || is_number( last + 1 ) ) )
        *last = '\0';
    len = strlen( what );
    while ( len > 0 && what[len - 1] == ' ' )
        what[--len] = '\0';
    if ( what[0] == '\0' )
        return -1;
    for ( i = 0; i < LEGACY_LIVES; i++ )
        if ( legacy_pick_live( ch, i )
        &&   !str_prefix( what, skill_table[ch->pcdata->legacy_pick[i]].name ) )
            return ch->pcdata->legacy_pick[i];
    return -1;
}


/* ------------------------------------------------------------------ */
/* What each life offers                                               */
/* ------------------------------------------------------------------ */

/* Never kept: what a remort gives, and what everyone has. */
static bool legacy_gift( int sn )
{
    return sn == gsn_shadowmeld || sn == gsn_heros_grip || sn == gsn_ascendance
        || sn == gsn_recall;
}

/* Whether sn may be kept from life i: its class's own, not learnable in
   this life (learnable: ability_learnable_map), not psionic or a gift,
   not kept from another life. */
static bool legacy_option( CHAR_DATA *ch, int i, int sn, const bool *learnable )
{
    int j, cls = ch->pcdata->legacy_class[i];

    if ( cls < 0 || cls >= MAX_CLASS || sn <= 0 || sn >= MAX_SKILL
    ||   skill_table[sn].name == NULL || is_psionic_sn( sn ) || legacy_gift( sn )
    ||   learnable[sn] || !ability_class_own( cls, sn ) )
        return false;
    for ( j = 0; j < LEGACY_LIVES; j++ )
        if ( j != i && ch->pcdata->legacy_pick[j] == sn )
            return false;
    return true;
}

/* Life i's options, by the level they open at, then by name. */
static int legacy_options( CHAR_DATA *ch, int i, const bool *learnable, int *out )
{
    int sn, n = 0, a, b, cls = ch->pcdata->legacy_class[i];

    for ( sn = 1; sn < MAX_SKILL; sn++ )
        if ( legacy_option( ch, i, sn, learnable ) )
            out[n++] = sn;
    for ( a = 1; a < n; a++ )
        for ( b = a; b > 0; b-- )
        {
            int x = out[b - 1], y = out[b];
            int lx = skill_table[x].skill_level[cls], ly = skill_table[y].skill_level[cls];

            if ( lx < ly || ( lx == ly && strcmp( skill_table[x].name, skill_table[y].name ) <= 0 ) )
                break;
            out[b - 1] = y;
            out[b] = x;
        }
    return n;
}

/* An open pick with something to keep. */
static bool legacy_open( CHAR_DATA *ch, int i, const bool *learnable )
{
    int out[MAX_SKILL];

    return ch->pcdata->legacy_class[i] >= 0 && ch->pcdata->legacy_pick[i] <= 0
        && legacy_options( ch, i, learnable, out ) > 0;
}


/* ------------------------------------------------------------------ */
/* What the character had of it                                        */
/* ------------------------------------------------------------------ */

/* A number at *p, past it. */
static bool legacy_number( const char **p, int *out )
{
    char *end;
    long v;

    while ( **p == ' ' || **p == '\t' )
        (*p)++;
    v = strtol( *p, &end, 10 );
    if ( end == *p || v < -100000 || v > 100000 )
        return false;
    *out = (int) v;
    *p = end;
    return true;
}

/*
 * One pre-remort snapshot: its NumRemorts, Cla and AbilVer, and -- when
 * pct is given -- every Sk line of the player section (to its first End).
 * LEGACY_READ_ABSENT if it is not there (gone since the directory was
 * read); LEGACY_READ_FAILED if it would not open, a read failed, or it
 * ends before its player section does (a copy cut short).
 */
static int legacy_snapshot_parse( const char *path, unsigned char *pct,
                                  int *remorts, int *cla, int *released )
{
    FILE *fp;
    char line[MAX_STRING_LENGTH];
    bool at_start = true, ended = false, failed;
    int abilver = 0, abilrel = 0;

    *remorts = 0;
    *cla = -1;
    *released = 0;
    errno = 0;
    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return errno == ENOENT ? LEGACY_READ_ABSENT : LEGACY_READ_FAILED;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        size_t len = strlen( line );
        bool whole = at_start;
        const char *p;
        int v;

        at_start = len > 0 && line[len - 1] == '\n';
        if ( !whole )
            continue;       /* the rest of a line too long for the buffer */
        while ( len > 0 && ( line[len - 1] == '\n' || line[len - 1] == '\r' ) )
            line[--len] = '\0';
        if ( !strcmp( line, "End" ) )
        {
            ended = true;
            break;
        }
        if ( !strncmp( line, "NumRemorts ", 11 ) )
        {
            p = line + 11;
            if ( legacy_number( &p, &v ) )
                *remorts = v;
        }
        else if ( !strncmp( line, "Cla ", 4 ) )
        {
            p = line + 4;
            if ( legacy_number( &p, &v ) )
                *cla = v;
        }
        else if ( !strncmp( line, "AbilVer ", 8 ) )
        {
            p = line + 8;
            if ( legacy_number( &p, &v ) )
                abilver = v;
        }
        else if ( !strncmp( line, "AbilRel ", 8 ) )
        {
            p = line + 8;
            if ( legacy_number( &p, &v ) )
                abilrel = v;
        }
        else if ( pct != NULL && !strncmp( line, "Sk ", 3 ) )
        {
            char name[MAX_INPUT_LENGTH];
            const char *q;
            size_t n = 0;
            int sn;

            p = line + 3;
            if ( !legacy_number( &p, &v ) )
                continue;
            while ( *p == ' ' )
                p++;
            if ( *p != '\'' )
                continue;
            for ( q = p + 1; *q != '\0' && *q != '\'' && n + 1 < sizeof(name); q++ )
                name[n++] = *q;
            name[n] = '\0';
            sn = skill_lookup( name );
            if ( sn > 0 && !str_cmp( skill_table[sn].name, name ) )
                pct[sn] = (unsigned char) URANGE( 0, v, 100 );
        }
    }
    failed = ferror( fp ) != 0 || !ended;
    fclose( fp );
    if ( failed )
        return LEGACY_READ_FAILED;
    /* As abilities_release_load squares a loaded file. */
    if ( abilver > 0 )
        *released = abilrel != 0 ? abilrel & abilities_release_upto( abilver )
                                 : abilities_release_upto( abilver );
    return LEGACY_READ_FOUND;
}

/* A snapshot read that failed: logged, and LEGACY_READ_FAILED. */
static int legacy_read_failed( const CHAR_DATA *ch, int i, const char *what, const char *why )
{
    char buf[MAX_STRING_LENGTH];

    snprintf( buf, sizeof(buf), "Legacy: %s's %s life's snapshot could not be read (%.512s: %.200s); "
              "not recorded as missing, read again when asked.", ch->name, legacy_ordinal[i],
              what, why );
    log_string( buf );
    return LEGACY_READ_FAILED;
}

/*
 * A life before this release: what its pre-remort snapshot holds, if one
 * is still kept -- the newest .remort snapshot taken at that remort (its
 * NumRemorts the life's number less one) of that life's class. Read only
 * when this character asks, and then written into their file.
 * LEGACY_READ_FOUND, LEGACY_READ_ABSENT (no snapshot of that life in the
 * directory), LEGACY_READ_NODIR (no directory: unknown, looked for
 * again), or LEGACY_READ_FAILED (the directory or a snapshot that could
 * have been the one could not be read).
 */
static int legacy_snapshot_read( CHAR_DATA *ch, int i )
{
    char cap[MAX_INPUT_LENGTH];
    char dir[MAX_STRING_LENGTH];
    /* Room for the directory, a slash and the longest entry name any
       platform's dirent holds (gcc's -Wformat-truncation=2 counts them). */
    char path[MAX_STRING_LENGTH + 1 + 1024];
    char best[MAX_INPUT_LENGTH];
    char doubt[MAX_INPUT_LENGTH];
    unsigned char pct[MAX_SKILL];
    DIR *dp;
    struct dirent *ent;
    int remorts, cla, released, got;

    toc_strlcpy( cap, capitalize( ch->name ), sizeof(cap) );
    snprintf( dir, sizeof(dir), "%s%s", PLAYER_VER_DIR, cap );
    if ( recovery_fault( "legacy-read" ) )      /* the tests' I/O error */
        return legacy_read_failed( ch, i, dir, "injected fault" );
    errno = 0;
    if ( ( dp = opendir( dir ) ) == NULL )
    {
        if ( errno == ENOENT )
            return LEGACY_READ_NODIR;
        return legacy_read_failed( ch, i, dir, strerror( errno ) );
    }
    best[0] = '\0';
    doubt[0] = '\0';           /* the newest snapshot that would not read */
    for ( ;; )
    {
        const char *tag = NULL;

        errno = 0;
        if ( ( ent = readdir( dp ) ) == NULL )
            break;
        if ( !snapshot_name_parse( ent->d_name, cap, NULL, &tag )
        ||   tag == NULL || strcmp( tag, "remort" ) != 0
        ||   strlen( ent->d_name ) >= sizeof(best) )
            continue;
        if ( !toc_path_join( path, sizeof(path), dir, "/", ent->d_name ) )
            continue;
        got = legacy_snapshot_parse( path, NULL, &remorts, &cla, &released );
        if ( got == LEGACY_READ_FAILED )
        {
            if ( strcmp( ent->d_name, doubt ) > 0 )
                toc_strlcpy( doubt, ent->d_name, sizeof(doubt) );
            continue;
        }
        if ( got != LEGACY_READ_FOUND
        ||   remorts != i || cla != ch->pcdata->legacy_class[i] )
            continue;
        if ( strcmp( ent->d_name, best ) > 0 )
            toc_strlcpy( best, ent->d_name, sizeof(best) );
    }
    if ( errno != 0 )
    {
        int err = errno;

        closedir( dp );
        return legacy_read_failed( ch, i, dir, strerror( err ) );
    }
    closedir( dp );
    /* One that would not read could have been this life's newest: only a
       readable match newer than all of those settles it. */
    if ( doubt[0] != '\0' && strcmp( best, doubt ) < 0 )
        return legacy_read_failed( ch, i, doubt, "unreadable or cut short" );
    if ( best[0] == '\0' )
        return LEGACY_READ_ABSENT;
    memset( pct, 0, sizeof(pct) );
    if ( !toc_path_join( path, sizeof(path), dir, "/", best ) )
        return legacy_read_failed( ch, i, best, "path too long" );
    got = legacy_snapshot_parse( path, pct, &remorts, &cla, &released );
    if ( got != LEGACY_READ_FOUND )
        return legacy_read_failed( ch, i, best, got == LEGACY_READ_ABSENT
                                   ? "gone while being read" : "unreadable or cut short" );
    memcpy( ch->pcdata->legacy_pct[i], pct, sizeof(pct) );
    ch->pcdata->legacy_released[i] = released;
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Legacy: %s's %s life read from snapshot %s.",
                  ch->name, legacy_ordinal[i], best );
        log_string( buf );
    }
    return LEGACY_READ_FOUND;
}

/* The record of life i, looked for until it is found or known absent:
   LEGACY_READ_FAILED and LEGACY_READ_NODIR leave it unknown, to be read
   again. */
static int legacy_record_load( CHAR_DATA *ch, int i )
{
    int got;

    if ( ch->pcdata->legacy_source[i] != LEGACY_SRC_NONE )
        return LEGACY_READ_FOUND;
    got = legacy_snapshot_read( ch, i );
    if ( got == LEGACY_READ_FOUND )
        ch->pcdata->legacy_source[i] = LEGACY_SRC_SNAPSHOT;
    else
    {
        memset( ch->pcdata->legacy_pct[i], 0, sizeof(ch->pcdata->legacy_pct[i]) );
        if ( got == LEGACY_READ_ABSENT )
            ch->pcdata->legacy_source[i] = LEGACY_SRC_MISSING;
    }
    return got;
}

/* What keeping sn from life i starts it at, its record already looked
   for: the floor while it is unknown or missing. */
static int legacy_percent_known( const CHAR_DATA *ch, int i, int sn )
{
    int pct;

    if ( ch->pcdata->legacy_source[i] == LEGACY_SRC_MISSING
    ||   ch->pcdata->legacy_source[i] == LEGACY_SRC_NONE )
        return LEGACY_DEFAULT_PCT;
    /* Never below the free grants' 20% (owner, 2026-12-01): a 0 is no
       record of practice -- never learned, or newer than the record. */
    pct = ch->pcdata->legacy_pct[i][sn];
    return URANGE( LEGACY_DEFAULT_PCT, pct, 100 );
}

/* What keeping sn from life i starts it at. */
static int legacy_percent( CHAR_DATA *ch, int i, int sn )
{
    legacy_record_load( ch, i );
    return legacy_percent_known( ch, i, sn );
}

/*
 * legacy_record_load, looking again first at a life recorded missing: an
 * older binary recorded a snapshot directory that was away for a moment
 * as missing for good. It only ever turns up -- anything but a snapshot
 * found leaves the life missing (LEGACY_READ_ABSENT). If it turns up and
 * life i's pick was kept meanwhile at the floor, the pick rises to what
 * that life had, never lowered; returns whether it rose in *raised.
 */
static int legacy_record_recheck( CHAR_DATA *ch, int i, bool *raised )
{
    int was = ch->pcdata->legacy_source[i];
    int got, sn, pct;

    if ( raised != NULL )
        *raised = false;
    if ( was == LEGACY_SRC_REMORT || was == LEGACY_SRC_SNAPSHOT )
        return LEGACY_READ_FOUND;
    if ( was == LEGACY_SRC_MISSING )
    {
        if ( legacy_snapshot_read( ch, i ) != LEGACY_READ_FOUND )
            return LEGACY_READ_ABSENT;
        got = LEGACY_READ_FOUND;
        ch->pcdata->legacy_source[i] = LEGACY_SRC_SNAPSHOT;
    }
    else if ( ( got = legacy_record_load( ch, i ) ) != LEGACY_READ_FOUND )
        return got;
    sn = ch->pcdata->legacy_pick[i];
    if ( sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
        return got;
    pct = legacy_percent_known( ch, i, sn );
    if ( ch->pcdata->learned[sn] < pct )
    {
        char buf[MAX_STRING_LENGTH];
        char title[MAX_INPUT_LENGTH];
        int before = ch->pcdata->learned[sn];

        ch->pcdata->learned[sn] = (sh_int) pct;
        legacy_title( sn, title, sizeof(title) );
        snprintf( buf, sizeof(buf), "{0FYour %s life's record has been found:{00 %s, kept "
                  "from it, rises to %d%%.\n\r", legacy_ordinal[i], title, pct );
        send_to_char( buf, ch );
        snprintf( buf, sizeof(buf), "Legacy: %s's %s life's record found; %s raised from "
                  "%d%% to %d%%.", ch->name, legacy_ordinal[i], skill_table[sn].name,
                  before, pct );
        log_string( buf );
        if ( raised != NULL )
            *raised = true;
    }
    return got;
}

/* Every kept pick whose life's record was not found when it was kept --
   no snapshot directory then, or recorded missing -- looked for again
   (login, LEGACY LIST); saved if one rose. */
static void legacy_picks_recheck( CHAR_DATA *ch )
{
    int i;
    bool any = false;

    for ( i = 0; i < LEGACY_LIVES; i++ )
    {
        bool raised;

        if ( ch->pcdata->legacy_pick[i] <= 0 || !legacy_pick_live( ch, i ) )
            continue;
        legacy_record_recheck( ch, i, &raised );
        any = any || raised;
    }
    if ( any )
        save_char_obj( ch );
}


/* ------------------------------------------------------------------ */
/* Saving                                                              */
/* ------------------------------------------------------------------ */

void legacy_write( CHAR_DATA *ch, FILE *fp )
{
    int i, sn;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    for ( i = 0; i < LEGACY_LIVES; i++ )
    {
        if ( ch->pcdata->legacy_source[i] != LEGACY_SRC_NONE )
        {
            fprintf( fp, "LegacyLife %d %d %d\n", i + 1, ch->pcdata->legacy_source[i],
                     ch->pcdata->legacy_released[i] );
            for ( sn = 1; sn < MAX_SKILL; sn++ )
                if ( ch->pcdata->legacy_pct[i][sn] > 0 && skill_table[sn].name != NULL )
                    fprintf( fp, "LegacyPct %d %d '%s'\n", i + 1,
                             ch->pcdata->legacy_pct[i][sn], skill_table[sn].name );
        }
        sn = ch->pcdata->legacy_pick[i];
        if ( sn > 0 && sn < MAX_SKILL && skill_table[sn].name != NULL )
            fprintf( fp, "Legacy %d '%s'\n", i + 1, skill_table[sn].name );
    }
    if ( ch->pcdata->legacy_reset_used || ch->pcdata->legacy_noticed )
        fprintf( fp, "LegacyFlags %d %d\n", ch->pcdata->legacy_reset_used ? 1 : 0,
                 ch->pcdata->legacy_noticed ? 1 : 0 );
}

/* A skill by its whole name from the rest of the line, or -1. */
static int legacy_read_skill( FILE *fp )
{
    char name[MAX_INPUT_LENGTH];
    int sn;

    fread_skill_name( fp, name, sizeof(name) );
    sn = skill_lookup( name );
    return sn > 0 && !str_cmp( skill_table[sn].name, name ) ? sn : -1;
}

bool legacy_read( CHAR_DATA *ch, const char *word, FILE *fp )
{
    int life, sn;

    if ( !str_cmp( word, "Legacy" ) )
    {
        life = fread_number( fp ) - 1;
        sn = legacy_read_skill( fp );
        if ( life >= 0 && life < LEGACY_LIVES && sn > 0 )
            ch->pcdata->legacy_pick[life] = (sh_int) sn;
        return true;
    }
    if ( !str_cmp( word, "LegacyLife" ) )
    {
        int source, released;

        life = fread_number( fp ) - 1;
        source = fread_number( fp );
        released = fread_number( fp );
        if ( life >= 0 && life < LEGACY_LIVES
        &&   source >= LEGACY_SRC_REMORT && source <= LEGACY_SRC_MISSING )
        {
            ch->pcdata->legacy_source[life] = (sh_int) source;
            ch->pcdata->legacy_released[life] = released;
        }
        return true;
    }
    if ( !str_cmp( word, "LegacyPct" ) )
    {
        int pct;

        life = fread_number( fp ) - 1;
        pct = fread_number( fp );
        sn = legacy_read_skill( fp );
        if ( life >= 0 && life < LEGACY_LIVES && sn > 0 )
            ch->pcdata->legacy_pct[life][sn] = (unsigned char) URANGE( 0, pct, 100 );
        return true;
    }
    if ( !str_cmp( word, "LegacyFlags" ) )
    {
        ch->pcdata->legacy_reset_used = fread_number( fp ) != 0;
        ch->pcdata->legacy_noticed = fread_number( fp ) != 0;
        return true;
    }
    return false;
}


/* ------------------------------------------------------------------ */
/* Remorts and logins                                                  */
/* ------------------------------------------------------------------ */

/*
 * Before a remort's wipe, with the class and the remort count still the
 * life being left: what it had of each of its class's own abilities
 * (its pick, later, starts there), and what the kept picks are at.
 */
void legacy_remort_before( CHAR_DATA *ch, int kept[LEGACY_LIVES] )
{
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    int i, sn, life;

    for ( i = 0; i < LEGACY_LIVES; i++ )
        kept[i] = 0;
    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    for ( i = 0; i < LEGACY_LIVES; i++ )
    {
        sn = ch->pcdata->legacy_pick[i];
        if ( sn > 0 && sn < MAX_SKILL )
            kept[i] = ch->pcdata->learned[sn];
    }
    /* The life being left is the next in ListRemorts, where do_remort
       writes it: its place there, which is its remort count unless an
       old file's list is short, is the place its record goes. */
    life = legacy_lives( ch, cls, guild );
    if ( life < 0 || life >= LEGACY_LIVES )
        return;
    memset( ch->pcdata->legacy_pct[life], 0, sizeof(ch->pcdata->legacy_pct[life]) );
    for ( sn = 1; sn < MAX_SKILL; sn++ )
        if ( skill_table[sn].name != NULL && ch->pcdata->learned[sn] > 0
        &&   !is_psionic_sn( sn ) && ability_class_own( ch->class, sn ) )
            ch->pcdata->legacy_pct[life][sn] =
                (unsigned char) URANGE( 0, ch->pcdata->learned[sn], 100 );
    ch->pcdata->legacy_source[life] = LEGACY_SRC_REMORT;
    ch->pcdata->legacy_released[life] = ch->pcdata->abilities_released != 0
        ? ch->pcdata->abilities_released
        : abilities_release_upto( ch->pcdata->abilities_version );
    ch->pcdata->legacy_pick[life] = 0;
}

/* A pick the present class can learn is open again; say so. What was
   learned of it stays only if this life holds it by right as well (given,
   or in a group GAINed): otherwise the reopened pick and the ability
   would both be the one life's (ability_held_by_right). */
static void legacy_reopen( CHAR_DATA *ch, int i )
{
    char buf[MAX_STRING_LENGTH];
    char title[MAX_INPUT_LENGTH];
    int sn = ch->pcdata->legacy_pick[i], j;
    bool dropped = false, other = false;

    ch->pcdata->legacy_pick[i] = 0;
    if ( sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
        return;
    for ( j = 0; j < LEGACY_LIVES; j++ )
        if ( ch->pcdata->legacy_pick[j] == sn )
            other = true;       /* kept from another life too */
    if ( !other && ch->pcdata->learned[sn] > 0 && !ability_held_by_right( ch, sn ) )
    {
        ch->pcdata->learned[sn] = 0;
        dropped = true;
    }
    legacy_title( sn, title, sizeof(title) );
    snprintf( buf, sizeof(buf),
              "{0FYou can learn %s in this life, so your %s life's Legacy pick is open "
              "again.{00%s  Type LEGACY.\n\r", title, legacy_ordinal[i],
              dropped ? "  GAIN it as your class does." : "" );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "Legacy: %s's %s life's pick, %s, reopened%s.",
              ch->name, legacy_ordinal[i], skill_table[sn].name,
              dropped ? " (its percent with it)" : "" );
    log_string( buf );
}

/* Every kept pick checked against what this life can learn. */
static void legacy_validate( CHAR_DATA *ch, const bool *learnable )
{
    int i;

    for ( i = 0; i < LEGACY_LIVES; i++ )
        if ( ch->pcdata->legacy_pick[i] > 0
        &&   !legacy_option( ch, i, ch->pcdata->legacy_pick[i], learnable ) )
            legacy_reopen( ch, i );
}

static void legacy_wiz_off( CHAR_DATA *ch )
{
    ch->pcdata->legacy_wiz = LEGACY_WIZ_OFF;
    ch->pcdata->legacy_wiz_life = 0;
    ch->pcdata->legacy_wiz_sn = 0;
    ch->pcdata->legacy_wiz_skipped = 0;
}

/* After the remort: the kept picks back at what they were, those the new
   class can learn reopened, and the new life's pick announced. */
void legacy_remort_after( CHAR_DATA *ch, const int kept[LEGACY_LIVES] )
{
    bool learnable[MAX_SKILL];
    char life_text[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    int i, n, left;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    legacy_wiz_off( ch );
    legacy_refresh( ch );
    ability_learnable_map( ch, learnable );
    legacy_validate( ch, learnable );
    for ( i = 0; i < LEGACY_LIVES; i++ )
    {
        int sn = ch->pcdata->legacy_pick[i];
        int pct;

        if ( sn <= 0 )
            continue;
        pct = kept[i] > 0 ? kept[i] : legacy_percent( ch, i, sn );
        if ( ch->pcdata->learned[sn] < pct )
            ch->pcdata->learned[sn] = (sh_int) pct;
    }
    n = legacy_lives( ch, cls, guild );
    left = n - 1;       /* the life just written to ListRemorts */
    ch->pcdata->legacy_noticed = false;
    if ( left < 0 || left >= n || !legacy_open( ch, left, learnable ) )
        return;
    legacy_life_text( cls[left], guild[left], life_text, sizeof(life_text) );
    snprintf( buf, sizeof(buf),
              "{0FYour past lives remember.{00  The life you have left, %s, gives you a "
              "Legacy pick: one of its abilities to keep in every life to come.  "
              "Type LEGACY.\n\r", life_text );
    send_to_char( buf, ch );
}

/* The lives with an open pick, as "one from your life as a mage, ...". */
static int legacy_open_text( CHAR_DATA *ch, const bool *learnable, char *out, size_t size )
{
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    int n, i, open = 0;

    out[0] = '\0';
    n = legacy_lives( ch, cls, guild );
    for ( i = 0; i < n; i++ )
    {
        char part[MAX_INPUT_LENGTH];

        if ( !legacy_open( ch, i, learnable ) )
            continue;
        snprintf( part, sizeof(part), "%sone from your life as a %s",
                  open > 0 ? ", " : "", class_table[cls[i]].name );
        toc_strlcat( out, part, size );
        open++;
    }
    return open;
}

/* At login: picks this life can learn reopen; open ones are announced,
   boxed the first time and in a line after. */
void legacy_login( CHAR_DATA *ch )
{
    bool learnable[MAX_SKILL];
    char lives[MAX_STRING_LENGTH];
    char buf[2 * MAX_STRING_LENGTH];
    int open;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ch->level >= LEVEL_IMMORTAL
    ||   ch->pcdata->num_remorts <= 0 )
        return;
    legacy_refresh( ch );
    ability_learnable_map( ch, learnable );
    legacy_validate( ch, learnable );
    legacy_picks_recheck( ch );
    if ( ( open = legacy_open_text( ch, learnable, lives, sizeof(lives) ) ) == 0 )
        return;
    if ( ch->pcdata->legacy_noticed )
    {
        snprintf( buf, sizeof(buf), "{0FLegacy:{00 %d pick%s from your past lives still wait%s"
                  " -- type LEGACY.\n\r", open, open == 1 ? "" : "s", open == 1 ? "s" : "" );
        send_to_char( buf, ch );
        return;
    }
    snprintf( buf, sizeof(buf),
              "\n\r{0D*=============================================================*{00\n\r"
              "{0D|{00  {0F               YOUR PAST LIVES REMEMBER{00                   {0D|{00\n\r"
              "{0D*=============================================================*{00\n\r"
              "Your past lives remember.  You have %d Legacy pick%s waiting: %s.\n\r"
              "Each keeps one ability of that class in every life to come.\n\r"
              "Type {0FLEGACY{00.  HELP LEGACY tells you more.\n\r\n\r",
              open, open == 1 ? "" : "s", lives );
    send_to_char( buf, ch );
    ch->pcdata->legacy_noticed = true;
    save_char_obj( ch );
}


/* ------------------------------------------------------------------ */
/* Showing                                                             */
/* ------------------------------------------------------------------ */

/* Whether keywords (a help page's) name exactly this phrase. */
static bool legacy_keyword_has( const char *keywords, const char *name )
{
    char word[MAX_INPUT_LENGTH];
    const char *p = keywords;

    while ( *p != '\0' )
    {
        p = one_argument_const( p, word );
        if ( word[0] != '\0' && !str_cmp( word, name ) )
            return true;
    }
    return false;
}

/* The first sentence of an ability's help, in one short line: "Strikes
   the mind of everybody in the room you could attack...". */
static void legacy_describe( int sn, char *out, size_t size )
{
    HELP_DATA *pHelp;
    const char *t;
    size_t n = 0;
    bool in_text = false;

    out[0] = '\0';
    for ( pHelp = help_first; pHelp != NULL; pHelp = pHelp->next )
        if ( pHelp->level >= 0 && pHelp->level <= LEVEL_HERO
        &&   legacy_keyword_has( pHelp->keyword, skill_table[sn].name ) )
            break;
    if ( pHelp == NULL || pHelp->text == NULL )
    {
        toc_strlcpy( out, skill_table[sn].spell_fun != spell_null ? "a spell" : "a skill", size );
        return;
    }
    t = pHelp->text[0] == '.' ? pHelp->text + 1 : pHelp->text;
    /* Past the Syntax lines, indented lines and blank ones to the text.
       Lines end "\n\r". */
    while ( *t != '\0' && !in_text )
    {
        const char *eol;

        if ( *t == '\n' || *t == '\r' )
        {
            t++;
            continue;
        }
        for ( eol = t; *eol != '\0' && *eol != '\n' && *eol != '\r'; eol++ )
            ;
        if ( *t == ' ' || !str_prefix( "syntax", t ) || !isalpha( (unsigned char) *t ) )
        {
            t = eol;
            continue;
        }
        in_text = true;
    }
    /* Its first sentence, the line ends as spaces, up to a blank line. */
    while ( *t != '\0' && n + 4 < size && n < 58 )
    {
        if ( *t == '{' && t[1] != '\0' && t[2] != '\0' )
        {
            t += 3;         /* a colour code */
            continue;
        }
        if ( *t == '\n' || *t == '\r' )
        {
            int lines = 0;

            while ( *t == '\n' || *t == '\r' )
            {
                if ( *t == '\n' )
                    lines++;
                t++;
            }
            if ( lines > 1 )
                break;      /* the paragraph's end */
            if ( n > 0 && out[n - 1] != ' ' )
                out[n++] = ' ';
            continue;
        }
        out[n++] = *t;
        if ( *t == '.' && ( t[1] == ' ' || t[1] == '\n' || t[1] == '\r' || t[1] == '\0' ) )
            break;
        t++;
    }
    while ( n > 0 && out[n - 1] == ' ' )
        n--;
    out[n] = '\0';
    if ( *t != '.' && *t != '\0' && n >= 58 )
        toc_strlcat( out, "...", size );
}

/* Life i's options, numbered: name, the level it opens at, the percent
   it would start at, and a line of what it does. */
static void legacy_show_options( CHAR_DATA *ch, int i, const bool *learnable )
{
    int opts[MAX_SKILL];
    int n, k, cls = ch->pcdata->legacy_class[i];
    bool unread;
    char line[MAX_STRING_LENGTH];
    char title[MAX_INPUT_LENGTH];
    char what[MAX_INPUT_LENGTH];

    n = legacy_options( ch, i, learnable, opts );
    if ( n == 0 )
    {
        send_to_char( "  Nothing: your present class can learn everything that life knew.\n\r", ch );
        return;
    }
    unread = legacy_record_recheck( ch, i, NULL ) == LEGACY_READ_FAILED;
    for ( k = 0; k < n; k++ )
    {
        legacy_title( opts[k], title, sizeof(title) );
        legacy_describe( opts[k], what, sizeof(what) );
        snprintf( line, sizeof(line), "  %2d) %-20s level %2d  %3d%%  %s\n\r", k + 1, title,
                  skill_table[opts[k]].skill_level[cls], legacy_percent_known( ch, i, opts[k] ),
                  what );
        send_to_char( line, ch );
    }
    if ( unread )
        send_to_char( "  {0FThat life's record could not be read just now{00: these show the "
                      "20% floor until\n\r  it can be.  It is read again before you keep "
                      "anything.\n\r", ch );
}

static void legacy_life_heading( CHAR_DATA *ch, int i )
{
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    char text[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];

    if ( legacy_lives( ch, cls, guild ) <= i )
        return;
    legacy_life_text( cls[i], guild[i], text, sizeof(text) );
    snprintf( buf, sizeof(buf), "\n\r{0FYour %s life: %s.{00\n\r", legacy_ordinal[i], text );
    send_to_char( buf, ch );
}

/* The wizard's page for the life it is on. */
static void legacy_wiz_show( CHAR_DATA *ch )
{
    bool learnable[MAX_SKILL];
    int i = ch->pcdata->legacy_wiz_life;

    ability_learnable_map( ch, learnable );
    legacy_life_heading( ch, i );
    send_to_char( "Keep one of these in every life to come:\n\r", ch );
    legacy_show_options( ch, i, learnable );
    send_to_char( "Type a number or a name.  INFO <number> shows its help, LIST shows this "
                  "again\n\r(beside a shop LIST is the shop's: type LEGACY), SKIP leaves this "
                  "pick for\n\rlater, DONE closes Legacy.\n\r", ch );
}

/* The ability being asked about, said back for CONFIRM. */
static void legacy_wiz_ask( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char title[MAX_INPUT_LENGTH];
    int i = ch->pcdata->legacy_wiz_life;
    int sn = ch->pcdata->legacy_wiz_sn;

    legacy_title( sn, title, sizeof(title) );
    snprintf( buf, sizeof(buf), "Keep %s from your %s life? CONFIRM (or YES) / CHANGE (or NO)\n\r",
              title, class_table[ch->pcdata->legacy_class[i]].name );
    send_to_char( buf, ch );
}

/* The next life with an open pick not skipped this time; false if none. */
static bool legacy_wiz_next( CHAR_DATA *ch, const bool *learnable )
{
    int i;

    for ( i = 0; i < LEGACY_LIVES; i++ )
        if ( !( ch->pcdata->legacy_wiz_skipped & ( 1 << i ) ) && legacy_open( ch, i, learnable ) )
        {
            ch->pcdata->legacy_wiz_life = i;
            ch->pcdata->legacy_wiz_sn = 0;
            return true;
        }
    return false;
}

/* Keep sn from life i; false, keeping nothing, while that life's record
   cannot be read (it is read again here, so CONFIRM again retries). */
static bool legacy_keep( CHAR_DATA *ch, int i, int sn )
{
    char buf[MAX_STRING_LENGTH];
    char title[MAX_INPUT_LENGTH];
    int pct;
    int level = skill_table[sn].skill_level[ch->pcdata->legacy_class[i]];

    if ( legacy_record_recheck( ch, i, NULL ) == LEGACY_READ_FAILED )
    {
        snprintf( buf, sizeof(buf), "Your %s life's record could not be read just now, so "
                  "nothing is kept yet: CONFIRM again in a moment.\n\r", legacy_ordinal[i] );
        send_to_char( buf, ch );
        return false;
    }
    pct = legacy_percent_known( ch, i, sn );
    ch->pcdata->legacy_pick[i] = (sh_int) sn;
    if ( ch->pcdata->learned[sn] < pct )
        ch->pcdata->learned[sn] = (sh_int) pct;
    legacy_title( sn, title, sizeof(title) );
    if ( level <= ch->level )
        snprintf( buf, sizeof(buf), "{0FYou keep %s from your %s life, at %d%%.{00  It is yours "
                  "to use now; PRACTICE it at any guildmaster, and it improves as you use it.\n\r",
                  title, class_table[ch->pcdata->legacy_class[i]].name, ch->pcdata->learned[sn] );
    else
        snprintf( buf, sizeof(buf), "{0FYou keep %s from your %s life, at %d%%.{00  It opens at "
                  "level %d; then PRACTICE it at any guildmaster, and it improves as you use it.\n\r",
                  title, class_table[ch->pcdata->legacy_class[i]].name, ch->pcdata->learned[sn],
                  level );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "Legacy: %s kept %s from the %s life (%s), at %d%%.",
              ch->name, skill_table[sn].name, legacy_ordinal[i],
              class_table[ch->pcdata->legacy_class[i]].name, ch->pcdata->learned[sn] );
    log_string( buf );
    save_char_obj( ch );
    return true;
}

/* The option in life i that word names: its number in the list, or its
   name (whole, or three letters or more of its start); 0 if none. */
static int legacy_option_named( CHAR_DATA *ch, int i, const char *word, const bool *learnable )
{
    int opts[MAX_SKILL];
    int n, k, num;

    n = legacy_options( ch, i, learnable, opts );
    if ( is_number( word ) )
        return parse_int( word, 1, n, &num ) ? opts[num - 1] : -1;
    for ( k = 0; k < n; k++ )
        if ( !str_cmp( word, skill_table[opts[k]].name ) )
            return opts[k];
    if ( strlen( word ) >= 3 )
        for ( k = 0; k < n; k++ )
            if ( !str_prefix( word, skill_table[opts[k]].name ) )
                return opts[k];
    return 0;
}


/* ------------------------------------------------------------------ */
/* The wizard                                                          */
/* ------------------------------------------------------------------ */

static void legacy_wiz_start( CHAR_DATA *ch )
{
    bool learnable[MAX_SKILL];

    ability_learnable_map( ch, learnable );
    legacy_validate( ch, learnable );
    legacy_wiz_off( ch );
    if ( !legacy_wiz_next( ch, learnable ) )
    {
        send_to_char( "You have no Legacy picks waiting.  LEGACY LIST shows your past lives.\n\r", ch );
        return;
    }
    ch->pcdata->legacy_wiz = LEGACY_WIZ_WALK;
    legacy_wiz_show( ch );
}

/* After a pick is kept or skipped: the next life, or the end. */
static void legacy_wiz_advance( CHAR_DATA *ch )
{
    bool learnable[MAX_SKILL];

    if ( ch->pcdata->legacy_wiz == LEGACY_WIZ_CHOOSE )
    {
        legacy_wiz_off( ch );
        return;
    }
    ability_learnable_map( ch, learnable );
    if ( legacy_wiz_next( ch, learnable ) )
    {
        legacy_wiz_show( ch );
        return;
    }
    legacy_wiz_off( ch );
    send_to_char( "That is every Legacy pick for now.  LEGACY LIST shows what you keep.\n\r", ch );
}

/* INFO <n|name>: that ability's help page. */
static void legacy_wiz_info( CHAR_DATA *ch, const char *rest )
{
    bool learnable[MAX_SKILL];
    char name[MAX_INPUT_LENGTH];
    int sn;

    while ( *rest == ' ' )
        rest++;
    if ( *rest == '\0' )
    {
        send_to_char( "INFO which?  INFO <number> or INFO <name>.\n\r", ch );
        return;
    }
    ability_learnable_map( ch, learnable );
    sn = legacy_option_named( ch, ch->pcdata->legacy_wiz_life, rest, learnable );
    if ( sn <= 0 )
    {
        send_to_char( "There is no such ability in this list; LIST shows it.\n\r", ch );
        return;
    }
    toc_strlcpy( name, skill_table[sn].name, sizeof(name) );
    do_help( ch, name );
}

/* Whether a shopkeeper is here, whose LIST a plain LIST is. */
static bool legacy_shop_here( CHAR_DATA *ch )
{
    CHAR_DATA *keeper;

    if ( ch->in_room == NULL )
        return false;
    for ( keeper = ch->in_room->people; keeper != NULL; keeper = keeper->next_in_room )
        if ( IS_NPC(keeper) && keeper->pIndexData != NULL && keeper->pIndexData->pShop != NULL )
            return true;
    return false;
}

/* Whether the whole line is exactly a command's name. */
static bool legacy_is_command( const char *line )
{
    char whole[MAX_INPUT_LENGTH];
    const char *p = line;
    size_t len;
    int cmd;

    while ( *p == ' ' )
        p++;
    toc_strlcpy( whole, p, sizeof(whole) );
    len = strlen( whole );
    while ( len > 0 && isspace( (unsigned char) whole[len - 1] ) )
        whole[--len] = '\0';
    if ( whole[0] == '\0' )
        return false;
    for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
        if ( !str_cmp( whole, cmd_table[cmd].name ) )
            return true;
    return false;
}

/*
 * A line typed while the wizard is open. Its own words are answered and
 * true returned; anything else (QUIT included, after the wizard closes
 * itself) returns false and runs as the command it is.
 */
bool legacy_wizard_takes( CHAR_DATA *ch, const char *line )
{
    bool learnable[MAX_SKILL];
    char word[MAX_INPUT_LENGTH];
    const char *rest;
    int sn;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL
    ||   ch->pcdata->legacy_wiz == LEGACY_WIZ_OFF )
        return false;
    /* Frozen or petrified: interpret refuses everything, so the wizard
       does too -- a pick is no way round a FREEZE. */
    if ( IS_SET(ch->act, PLR_FREEZE) || is_affected( ch, gsn_petrify ) )
        return false;
    if ( ch->fighting != NULL )
    {
        legacy_wiz_off( ch );
        send_to_char( "Legacy closes for the fight; type LEGACY again after it.\n\r", ch );
        return false;
    }
    rest = one_argument_const( line, word );
    if ( word[0] == '\0' )
    {
        if ( ch->pcdata->legacy_wiz_sn > 0 )
            legacy_wiz_ask( ch );
        else
            send_to_char( "Legacy: a number or a name, INFO <number>, LIST, SKIP or DONE.\n\r", ch );
        return true;
    }
    if ( !str_cmp( word, "quit" ) )
    {
        if ( ch->pcdata->legacy_wiz_sn > 0 )
            send_to_char( "Your unconfirmed Legacy choice is not kept.\n\r", ch );
        legacy_wiz_off( ch );
        return false;
    }
    if ( !str_cmp( word, "done" ) )
    {
        legacy_wiz_off( ch );
        send_to_char( "Legacy closed.  What you confirmed is kept; type LEGACY for the rest.\n\r", ch );
        return true;
    }
    /* Beside a shopkeeper LIST is the shop's; LEGACY shows this again. */
    if ( !str_cmp( word, "list" ) && legacy_shop_here( ch ) )
        return false;
    if ( !str_cmp( word, "list" ) || ( !str_cmp( word, "legacy" ) && *rest == '\0' ) )
    {
        ch->pcdata->legacy_wiz_sn = 0;
        legacy_wiz_show( ch );
        return true;
    }
    if ( !str_cmp( word, "info" ) )
    {
        legacy_wiz_info( ch, rest );
        return true;
    }
    if ( !str_cmp( word, "skip" ) )
    {
        ch->pcdata->legacy_wiz_skipped |= 1 << ch->pcdata->legacy_wiz_life;
        ch->pcdata->legacy_wiz_sn = 0;
        send_to_char( "That pick waits for later.\n\r", ch );
        legacy_wiz_advance( ch );
        return true;
    }
    if ( !str_cmp( word, "confirm" ) || !str_cmp( word, "yes" ) )
    {
        if ( ( sn = ch->pcdata->legacy_wiz_sn ) <= 0 )
        {
            send_to_char( "Choose an ability first: a number or a name.\n\r", ch );
            return true;
        }
        ability_learnable_map( ch, learnable );
        if ( !legacy_option( ch, ch->pcdata->legacy_wiz_life, sn, learnable )
        ||   ch->pcdata->legacy_pick[ch->pcdata->legacy_wiz_life] > 0 )
        {
            send_to_char( "That can no longer be kept from that life.\n\r", ch );
            legacy_wiz_off( ch );
            return true;
        }
        if ( !legacy_keep( ch, ch->pcdata->legacy_wiz_life, sn ) )
            return true;        /* the choice stands; CONFIRM retries */
        ch->pcdata->legacy_wiz_sn = 0;
        legacy_wiz_advance( ch );
        return true;
    }
    if ( !str_cmp( word, "change" ) || !str_cmp( word, "no" ) )
    {
        if ( ch->pcdata->legacy_wiz_sn <= 0 )
        {
            send_to_char( "Choose an ability first: a number or a name.\n\r", ch );
            return true;
        }
        ch->pcdata->legacy_wiz_sn = 0;
        if ( ch->pcdata->legacy_wiz == LEGACY_WIZ_CHOOSE )
        {
            legacy_wiz_off( ch );
            send_to_char( "Not kept.  LEGACY shows your picks again.\n\r", ch );
            return true;
        }
        send_to_char( "Choose again.\n\r", ch );
        legacy_wiz_show( ch );
        return true;
    }
    /* A word that is a command's whole name is that command: SLEEP is
       going to sleep, not the mage's Sleep, which its number still picks
       (review, 2026-12-01: two words, SLEEP and YES, spent a pick). */
    if ( !is_number( word ) && legacy_is_command( line ) )
        return false;
    /* A number or a name from the list: asked to confirm. */
    ability_learnable_map( ch, learnable );
    {
        char whole[MAX_INPUT_LENGTH];
        size_t len;

        toc_strlcpy( whole, line, sizeof(whole) );
        len = strlen( whole );
        while ( len > 0 && isspace( (unsigned char) whole[len - 1] ) )
            whole[--len] = '\0';
        rest = whole;
        while ( *rest == ' ' )
            rest++;
        sn = legacy_option_named( ch, ch->pcdata->legacy_wiz_life, rest, learnable );
    }
    if ( sn < 0 )
    {
        send_to_char( "There is no such number in this list; LIST shows it.\n\r", ch );
        return true;
    }
    if ( sn == 0 )
        return false;       /* not ours: a command */
    ch->pcdata->legacy_wiz_sn = sn;
    legacy_wiz_ask( ch );
    return true;
}


/* ------------------------------------------------------------------ */
/* LEGACY                                                              */
/* ------------------------------------------------------------------ */

/* LEGACY LIST: each past life, what it gave, what is open. */
static void legacy_list( CHAR_DATA *ch )
{
    bool learnable[MAX_SKILL];
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    char text[MAX_INPUT_LENGTH];
    char title[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    int n, i;

    n = legacy_lives( ch, cls, guild );
    if ( n == 0 )
    {
        send_to_char( "You have no past lives yet: each remort gives a Legacy pick.\n\r", ch );
        return;
    }
    ability_learnable_map( ch, learnable );
    legacy_validate( ch, learnable );
    legacy_picks_recheck( ch );
    send_to_char( "{0FYour past lives:{00\n\r", ch );
    for ( i = 0; i < n; i++ )
    {
        int sn = ch->pcdata->legacy_pick[i];

        legacy_life_text( cls[i], guild[i], text, sizeof(text) );
        if ( sn > 0 )
        {
            legacy_title( sn, title, sizeof(title) );
            snprintf( buf, sizeof(buf), "  %d. Your %s life, %s: kept %s (level %d, %d%%).\n\r",
                      i + 1, legacy_ordinal[i], text, title,
                      skill_table[sn].skill_level[cls[i]], ch->pcdata->learned[sn] );
        }
        else if ( legacy_open( ch, i, learnable ) )
            snprintf( buf, sizeof(buf), "  %d. Your %s life, %s: {0Fpick open{00 "
                      "(LEGACY OPTIONS %d).\n\r", i + 1, legacy_ordinal[i], text, i + 1 );
        else
            snprintf( buf, sizeof(buf), "  %d. Your %s life, %s: nothing your present class "
                      "cannot learn.\n\r", i + 1, legacy_ordinal[i], text );
        send_to_char( buf, ch );
    }
    send_to_char( ch->pcdata->legacy_reset_used
                  ? "You have used your one LEGACY RESET.\n\r"
                  : "LEGACY RESET clears every pick, once.\n\r", ch );
}

/* A life by its number or its class ("2", "thief"); -1 if none. */
static int legacy_life_named( CHAR_DATA *ch, const char *arg )
{
    int cls[LEGACY_LIVES], guild[LEGACY_LIVES];
    int n, i, num;

    n = legacy_lives( ch, cls, guild );
    if ( is_number( arg ) )
        return parse_int( arg, 1, n, &num ) ? num - 1 : -1;
    for ( i = 0; i < n; i++ )
        if ( arg[0] != '\0' && !str_prefix( arg, class_table[cls[i]].name )
        &&   ch->pcdata->legacy_pick[i] <= 0 )
            return i;
    for ( i = 0; i < n; i++ )
        if ( arg[0] != '\0' && !str_prefix( arg, class_table[cls[i]].name ) )
            return i;
    return -1;
}

/* Clear victim's picks: what they kept is gone from this life. */
static int legacy_clear( CHAR_DATA *victim )
{
    bool learnable[MAX_SKILL];
    int i, cleared = 0;

    ability_learnable_map( victim, learnable );
    for ( i = 0; i < LEGACY_LIVES; i++ )
    {
        int sn = victim->pcdata->legacy_pick[i];

        if ( sn <= 0 )
            continue;
        if ( !learnable[sn] )
            victim->pcdata->learned[sn] = 0;
        victim->pcdata->legacy_pick[i] = 0;
        cleared++;
    }
    legacy_wiz_off( victim );
    return cleared;
}

static void legacy_reset( CHAR_DATA *ch, const char *arg )
{
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim = ch;
    bool staff = arg[0] != '\0';

    if ( staff )
    {
        char name[MAX_INPUT_LENGTH];

        if ( !IS_IMMORTAL(ch) )
        {
            send_to_char( "LEGACY RESET takes no name; staff reset another's picks.\n\r", ch );
            return;
        }
        toc_strlcpy( name, arg, sizeof(name) );
        if ( ( victim = get_char_world( ch, name ) ) == NULL || IS_NPC(victim)
        ||   victim->pcdata == NULL )
        {
            send_to_char( "No player of that name is playing.\n\r", ch );
            return;
        }
        if ( victim != ch && get_trust( victim ) >= get_trust( ch ) )
        {
            send_to_char( "You cannot reset the picks of someone of your rank or above.\n\r", ch );
            return;
        }
    }
    else if ( ch->pcdata->legacy_reset_used && !IS_IMMORTAL(ch) )
    {
        send_to_char( "You have had your one change of mind.  Staff can reset your picks.\n\r", ch );
        return;
    }
    if ( legacy_clear( victim ) == 0 )
    {
        send_to_char( victim == ch ? "You have kept nothing to reset.\n\r"
                                   : "They have kept nothing to reset.\n\r", ch );
        return;
    }
    if ( !staff && !IS_IMMORTAL(ch) )
        victim->pcdata->legacy_reset_used = true;
    send_to_char( "{0FYour Legacy picks are open again.{00  Type LEGACY to choose anew.\n\r", victim );
    if ( victim != ch )
    {
        snprintf( buf, sizeof(buf), "%s's Legacy picks are open again.\n\r", victim->name );
        send_to_char( buf, ch );
    }
    snprintf( buf, sizeof(buf), "Legacy: %s's picks reset%s%s.", victim->name,
              staff ? " by " : " (their one change of mind)", staff ? ch->name : "" );
    log_string( buf );
    save_char_obj( victim );
}

void do_legacy( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char arg2[MAX_INPUT_LENGTH];
    bool learnable[MAX_SKILL];
    int i, sn;

    if ( IS_NPC(ch) || ch->pcdata == NULL )
        return;
    legacy_refresh( ch );
    argument = one_argument( argument, arg );
    if ( arg[0] == '\0' )
    {
        if ( ch->fighting != NULL )
        {
            send_to_char( "Not in the middle of a fight.\n\r", ch );
            return;
        }
        legacy_wiz_start( ch );
        return;
    }
    if ( !str_cmp( arg, "list" ) )
    {
        legacy_list( ch );
        return;
    }
    if ( !str_cmp( arg, "reset" ) )
    {
        legacy_reset( ch, argument );
        return;
    }
    if ( !str_cmp( arg, "options" ) || !str_cmp( arg, "choose" ) )
    {
        bool choose = !str_cmp( arg, "choose" );

        argument = one_argument( argument, arg2 );
        if ( ( i = legacy_life_named( ch, arg2 ) ) < 0 )
        {
            send_to_char( choose ? "Syntax: LEGACY CHOOSE <life> <ability>  (LEGACY LIST numbers"
                                   " your lives)\n\r"
                                 : "Syntax: LEGACY OPTIONS <life>  (LEGACY LIST numbers your"
                                   " lives)\n\r", ch );
            return;
        }
        ability_learnable_map( ch, learnable );
        legacy_validate( ch, learnable );
        if ( !choose )
        {
            legacy_life_heading( ch, i );
            if ( ch->pcdata->legacy_pick[i] > 0 )
            {
                char title[MAX_INPUT_LENGTH];
                char buf[MAX_STRING_LENGTH];

                legacy_title( ch->pcdata->legacy_pick[i], title, sizeof(title) );
                snprintf( buf, sizeof(buf), "You keep %s from it.  What it could have given:\n\r",
                          title );
                send_to_char( buf, ch );
            }
            legacy_show_options( ch, i, learnable );
            return;
        }
        if ( ch->fighting != NULL )
        {
            send_to_char( "Not in the middle of a fight.\n\r", ch );
            return;
        }
        if ( ch->pcdata->legacy_pick[i] > 0 )
        {
            send_to_char( "You have kept something from that life already.  LEGACY RESET "
                          "opens your picks again, once.\n\r", ch );
            return;
        }
        while ( *argument == ' ' )
            argument++;
        if ( argument[0] == '\0'
        ||   ( sn = legacy_option_named( ch, i, argument, learnable ) ) <= 0 )
        {
            send_to_char( "That life offers no such ability.  LEGACY OPTIONS shows what it "
                          "does.\n\r", ch );
            return;
        }
        legacy_wiz_off( ch );
        ch->pcdata->legacy_wiz = LEGACY_WIZ_CHOOSE;
        ch->pcdata->legacy_wiz_life = i;
        ch->pcdata->legacy_wiz_sn = sn;
        legacy_wiz_ask( ch );
        return;
    }
    send_to_char( "Syntax: LEGACY                  choose what your past lives keep\n\r"
                  "        LEGACY LIST             your past lives and what each gave\n\r"
                  "        LEGACY OPTIONS <life>   what a life offers\n\r"
                  "        LEGACY CHOOSE <life> <ability>\n\r"
                  "        LEGACY RESET            open every pick again, once\n\r", ch );
}
