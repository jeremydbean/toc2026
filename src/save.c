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
#include <sys/stat.h>
#include <dirent.h>
#endif
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* for bzero() */
#include <time.h>
#include "merc.h"
#include "numparse.h"
#include "dungeon.h"
#include "dungeon_renown.h"   /* renown: the DRenown line */
#include "dungeon_mastery.h"   /* theme mastery's DMastery rows */
#include "dungeon_sets.h"      /* item sets: their bonuses are not saved */
#if defined(unix) && defined(CHGRP_TO)
#include <grp.h>
#endif

#if !defined(macintosh)
extern  int     _filbuf         args( (FILE *) );
#endif

extern const WERE_FORM were_types[];

/*
 * Array of containers read for proper re-nesting of objects.
 */
#define MAX_NEST	100

/* Set by the #STASH marker while a player file is being read, so the
   objects after it land in the stash rather than in inventory. A
   file-static beside rgObjNest, which works the same way. */
static bool fread_to_stash = false;

/* An Attr or AMod line: up to MAX_STATS numbers, as many as the line has.
   A file from before luck (2026-12-03) has five; reading a sixth with
   fread_number would eat the next line's key. Returns how many were read. */
static int fread_stat_line( FILE *fp, int *out )
{
    int n, c;

    for ( n = 0; n < MAX_STATS; n++ )
    {
        do
            c = getc( fp );
        while ( c == ' ' || c == '\t' );
        if ( c == EOF || c == '\n' || c == '\r' )
        {
            if ( c != EOF )
                ungetc( c, fp );
            break;
        }
        ungetc( c, fp );
        out[n] = fread_number( fp );
    }
    return n;
}
/* Set while a corpse is written, so fwrite_obj leaves nothing out. */
static bool fwrite_obj_everything = false;
static	OBJ_DATA *	rgObjNest	[MAX_NEST];



/*
 * Local functions.
 */
void	fwrite_char	args( ( CHAR_DATA *ch,  FILE *fp ) );
void	fwrite_obj	args( ( CHAR_DATA *ch,  OBJ_DATA  *obj,
			    FILE *fp, int iNest ) );
void	fwrite_pet	args( ( CHAR_DATA *pet, FILE *fp) );
static bool pet_saveable args( ( CHAR_DATA *pet, OBJ_DATA **saddle ) );
void	fread_char	args( ( CHAR_DATA *ch,  FILE *fp ) );
void    fread_pet	args( ( CHAR_DATA *ch,  FILE *fp ) );
void	fread_obj	args( ( CHAR_DATA *ch,  FILE *fp ) );
static bool snapshot_capitalize_name args( ( char *dst, size_t dst_size,
                                             const char *name ) );
static bool snapshot_join_path args( ( char *dst, size_t dst_size,
                                       const char *dir, const char *file ) );

static int snapshot_ensure_dir args( ( const char *path ) );
static char *snap_strdup args( ( const char *s ) );
static int player_snapshot_internal args( ( const char *name, bool force,
                                             const char *tag, SNAPSHOT_RESULT *out ) );

#if defined(unix) && defined(CHGRP_TO)
static bool can_chgrp      args( ( void ) );
static bool apply_chgrp    args( ( const char *path ) );
#endif


/*
 * Close a file that was written, and say whether every byte reached it.
 * fprintf only fills a buffer: on a full disk the write that fails is the
 * one fclose makes, so a writer that ignores fclose's answer goes on to
 * rename an empty file over the good one (audit, 2026-10-22).
 */
bool file_write_finished( FILE *fp )
{
    bool ok = true;

    if ( fp == NULL )
        return false;
    if ( ferror( fp ) )
        ok = false;
    if ( fflush( fp ) != 0 )
        ok = false;
    if ( fclose( fp ) != 0 )
        ok = false;
    return ok;
}

/*
 * Finish a file written aside and move it over the real one -- only if it
 * was written whole. Otherwise the temp goes, the old file stays exactly
 * as it was, a bug line says so, and the answer is false. Every writer
 * that renames a temp into place goes through this or does the same.
 */
bool temp_file_commit( FILE *fp, const char *temp_path, const char *path )
{
    char buf[MAX_STRING_LENGTH];
    int err;

    if ( !file_write_finished( fp ) )
    {
        err = errno;
        remove( temp_path );
        snprintf( buf, sizeof(buf),
                  "Write failed: %s could not be written (%s); %s is unchanged.",
                  temp_path, strerror( err ), path );
        log_string( buf );
        bug( "temp_file_commit: a write failed; the old file is kept.", 0 );
        return false;
    }
    if ( rename( temp_path, path ) != 0 )
    {
        err = errno;
        remove( temp_path );
        snprintf( buf, sizeof(buf),
                  "Write failed: %s could not replace %s (%s).",
                  temp_path, path, strerror( err ) );
        log_string( buf );
        bug( "temp_file_commit: a rename failed; the old file is kept.", 0 );
        return false;
    }
    return true;
}


#if defined(unix) && defined(CHGRP_TO)
static bool can_chgrp( void )
{
    static int checked = 0;
    static bool available = false;

    if (!checked)
    {
        struct group *grp;

        checked = 1;
        grp = getgrnam(CHGRP_TO);
        if (grp != NULL)
            available = true;
        /* else: group absent - silently skip chgrp on this system */
    }

    return available;
}


static bool apply_chgrp( const char *path )
{
    static int checked = 0;
    static gid_t chgrp_gid = 0;
    struct group *grp;

    if (!checked)
    {
        checked = 1;
        grp = getgrnam(CHGRP_TO);
        if (grp != NULL)
            chgrp_gid = grp->gr_gid;
    }

    if (chgrp_gid == 0 && !can_chgrp())
        return true;

    return chown(path, (uid_t)-1, chgrp_gid) == 0;
}
#endif


static bool snapshot_capitalize_name( char *dst, size_t dst_size,
                                      const char *name )
{
    size_t i;

    if ( name == NULL || toc_strlcpy( dst, name, dst_size ) >= dst_size )
        return false;

    for ( i = 0; dst[i] != '\0'; i++ )
        dst[i] = ( i == 0 ) ? UPPER( dst[i] ) : LOWER( dst[i] );

    return true;
}


static bool snapshot_join_path( char *dst, size_t dst_size,
                                const char *dir, const char *file )
{
    if ( toc_strlcpy( dst, dir, dst_size ) >= dst_size )
        return false;
    if ( toc_strlcat( dst, "/", dst_size ) >= dst_size )
        return false;
    if ( toc_strlcat( dst, file, dst_size ) >= dst_size )
        return false;

    return true;
}




/*
 * The snapshot directories this process has seen confirmed in their
 * parents. mkdir said a directory was there and nothing flushed its entry
 * into its parent, so a snapshot inside a directory made a moment before
 * could be called durable while the directory itself might not survive a
 * power cut (review, 2026-11-04). A directory found already there
 * (EEXIST) is not taken as confirmed either -- an earlier run may have
 * made it and failed to confirm it -- so the first time this process
 * uses it, its parent is flushed once.
 */
static char **snap_dirs_confirmed;
static int snap_dirs_count, snap_dirs_cap;

static bool snap_dir_is_confirmed( const char *path )
{
    int i;

    for ( i = 0; i < snap_dirs_count; i++ )
        if ( !strcmp( snap_dirs_confirmed[i], path ) )
            return true;
    return false;
}

static void snap_dir_note_confirmed( const char *path )
{
    char *copy;

    if ( snap_dirs_count >= snap_dirs_cap )
    {
        int cap = snap_dirs_cap ? snap_dirs_cap * 2 : 64;
        char **grown = realloc( snap_dirs_confirmed, (size_t) cap * sizeof(*grown) );

        if ( grown == NULL )
            return;             /* asked again next time: slower, never wrong */
        snap_dirs_confirmed = grown;
        snap_dirs_cap = cap;
    }
    if ( ( copy = snap_strdup( path ) ) == NULL )
        return;
    snap_dirs_confirmed[snap_dirs_count++] = copy;
}

/*
 * DURABLE_OK: the directory is there and its entry in its parent is on
 * the disk. DURABLE_UNCERTAIN: it is there, but that could not be
 * confirmed -- whatever is published inside it is not called durable.
 * DURABLE_FAILED: it is not there. A test fails the confirmation once
 * with the fault point "snapshot-dir".
 */
static int snapshot_ensure_dir( const char *path )
{
    struct stat st;

    if ( mkdir( path, 0755 ) != 0 )
    {
        if ( errno != EEXIST || stat( path, &st ) != 0 || !S_ISDIR( st.st_mode ) )
            return DURABLE_FAILED;
        if ( snap_dir_is_confirmed( path ) )
            return DURABLE_OK;
    }
    if ( recovery_fault( "snapshot-dir" ) || !durable_dir_sync( path ) )
        return DURABLE_UNCERTAIN;
    snap_dir_note_confirmed( path );
    return DURABLE_OK;
}

/*
 * The newest snapshot of each player this process has seen (review,
 * 2026-11-04: every ordinary save read the whole versions directory just
 * to decide it was too soon for another copy -- 33 ms at 50,000 copies).
 * Filled by one scan the first time a player is asked about, kept up by
 * each copy this process publishes, and scanned again whenever the file
 * it names is gone. The throttle still reads the file's own time.
 */
typedef struct
{
    char name[32];
    char newest[MAX_INPUT_LENGTH];
} SNAP_NEWEST;

static SNAP_NEWEST *snap_newest;
static int snap_newest_count, snap_newest_cap;

static SNAP_NEWEST *snap_newest_slot( const char *cap_name, bool create )
{
    int i;

    for ( i = 0; i < snap_newest_count; i++ )
        if ( !strcmp( snap_newest[i].name, cap_name ) )
            return &snap_newest[i];
    if ( !create )
        return NULL;
    if ( snap_newest_count >= snap_newest_cap )
    {
        int cap = snap_newest_cap ? snap_newest_cap * 2 : 128;
        SNAP_NEWEST *grown = realloc( snap_newest, (size_t) cap * sizeof(*grown) );

        if ( grown == NULL )
            return NULL;
        snap_newest = grown;
        snap_newest_cap = cap;
    }
    toc_strlcpy( snap_newest[snap_newest_count].name, cap_name,
                 sizeof(snap_newest[0].name) );
    snap_newest[snap_newest_count].newest[0] = '\0';
    return &snap_newest[snap_newest_count++];
}

/* The newest snapshot's name by reading the directory, as the throttle
   always did; "" for none. */
static void snap_newest_scan( const char *vdir, const char *cap_name, char *out, size_t size )
{
    DIR *dp = opendir( vdir );
    struct dirent *ent;

    out[0] = '\0';
    if ( dp == NULL )
        return;
    while ( ( ent = readdir( dp ) ) != NULL )
        if ( snapshot_name_parse( ent->d_name, cap_name, NULL, NULL )
          && strcmp( ent->d_name, out ) > 0 )
            toc_strlcpy( out, ent->d_name, size );
    closedir( dp );
}

static void snap_newest_published( const char *cap_name, const char *file )
{
    SNAP_NEWEST *slot = snap_newest_slot( cap_name, false );

    /* Only a player already scanned: one never asked about is scanned
       when first asked, which finds this copy too. */
    if ( slot != NULL && strcmp( file, slot->newest ) > 0 )
        toc_strlcpy( slot->newest, file, sizeof(slot->newest) );
}


/*
 * Copy the current player file into the versioned backup directory.
 *
 * Layout: PLAYER_VER_DIR/<Name>/<Name>.YYYYMMDD_HHMMSS
 *
 * Kept as snapshot_prune says: every save for a day, hourly for a week,
 * daily for a year.
 * Safe to call even if the player file does not yet exist (first save).
 */
/*
 * The one snapshot PRESTORE is reading from. Its own pre-restore copies
 * -- player_snapshot_force, a save of the player still in the game, the
 * STASH form's milestone -- each rotate the directory, and the oldest
 * copy, the one most often restored, was the first to go: deleted before
 * it was opened (review, 2026-10-21). The rotation passes it over while
 * it is pinned; the next rotation after takes it as usual.
 */
static char snapshot_pinned[MAX_INPUT_LENGTH];
static char snapshot_last_milestone[MAX_INPUT_LENGTH];

/*
 * What a player's snapshots are kept for (owner, 2026-10-23: "basically
 * no way we can't restore a player and all their gear to any state").
 * Ordinary saves: every one from the last day, the newest of each hour
 * for a week, the newest of each day for a year. A milestone (death,
 * remort, level, quest, a staff change): every one for ninety days, and
 * the newest PLAYER_MILESTONE_MAX of its kind whatever their age. The
 * snapshot PRESTORE is reading (snapshot_pinned) is never taken.
 *
 * However many there are: the scan grows as it needs to. It stopped at
 * 6,000 names, and a year of time-based retention can hold more, so the
 * oldest past that point were never weighed at all (handoff review,
 * 2026-10-23).
 */
#define SNAP_KEEP_ALL_SECS    ( 24L * 3600 )
#define SNAP_KEEP_HOURLY_SECS ( 7L * 24 * 3600 )
#define SNAP_KEEP_DAILY_SECS  ( 365L * 24 * 3600 )
#define SNAP_KEEP_ALL_MAX     2000
#define MILESTONE_KEEP_SECS   ( 90L * 24 * 3600 )

/*
 * A snapshot's name: "<Name>.YYYYMMDD_HHMMSS", then "_NN" when another of
 * the same kind was taken the same second, then ".<kind>" for a
 * milestone. Two deaths in one second used to share a name, and the
 * second was skipped -- its corpse then pointed at the first (handoff
 * review, 2026-10-23). stamp_len is how much after "<Name>." is the stamp
 * with its counter; tag is the kind, or NULL for an ordinary save.
 */
bool snapshot_name_parse( const char *file, const char *cap_name,
                          size_t *stamp_len, const char **tag )
{
    size_t nlen = strlen( cap_name );
    const char *s, *p;
    int i;

    if ( strncmp( file, cap_name, nlen ) != 0 || file[nlen] != '.' )
        return false;
    s = file + nlen + 1;
    for ( i = 0; i < 15; i++ )
        if ( i == 8 ? s[i] != '_' : !isdigit( (unsigned char) s[i] ) )
            return false;
    p = s + 15;
    if ( *p == '_' )
    {
        if ( !isdigit( (unsigned char) p[1] ) )
            return false;
        for ( p++; isdigit( (unsigned char) *p ); p++ )
            ;
    }
    if ( *p != '\0' && ( *p != '.' || p[1] == '\0' ) )
        return false;
    if ( stamp_len != NULL )
        *stamp_len = (size_t) ( p - s );
    if ( tag != NULL )
        *tag = *p == '.' ? p + 1 : NULL;
    return true;
}

static char *snap_strdup( const char *s )
{
    size_t n = strlen( s ) + 1;
    char *d = malloc( n );

    if ( d != NULL )
        memcpy( d, s, n );
    return d;
}

/* Every snapshot of one player, in a list that grows as it must;
   snapshot_list_free gives it back. */
static int snapshot_list( const char *vdir, const char *cap_name, char ***out )
{
    DIR *dp = opendir( vdir );
    struct dirent *ent;
    char **names = NULL;
    int count = 0, cap = 0;

    *out = NULL;
    if ( dp == NULL )
        return 0;
    while ( ( ent = readdir( dp ) ) != NULL )
    {
        if ( !snapshot_name_parse( ent->d_name, cap_name, NULL, NULL ) )
            continue;
        if ( count >= cap )
        {
            char **grown;

            cap = cap ? cap * 2 : 256;
            if ( ( grown = realloc( names, (size_t) cap * sizeof(*names) ) ) == NULL )
            {
                bug( "snapshot_list: out of memory", 0 );
                break;
            }
            names = grown;
        }
        if ( ( names[count] = snap_strdup( ent->d_name ) ) == NULL )
            break;
        count++;
    }
    closedir( dp );
    *out = names;
    return count;
}

void snapshot_list_free( char **names, int count )
{
    int i;

    for ( i = 0; i < count; i++ )
        free( names[i] );
    free( names );
}

static int snap_newest_first( const void *a, const void *b )
{
    return -strcmp( *(const char * const *) a, *(const char * const *) b );
}

/* The time a snapshot's name records. */
static time_t snap_time( const char *file, size_t nlen )
{
    struct tm t;
    int yr, mo, dy, hr, mn, sc;

    if ( sscanf( file + nlen + 1, "%4d%2d%2d_%2d%2d%2d",
                 &yr, &mo, &dy, &hr, &mn, &sc ) != 6 )
        return 0;
    memset( &t, 0, sizeof(t) );
    t.tm_year = yr - 1900;
    t.tm_mon  = mo - 1;
    t.tm_mday = dy;
    t.tm_hour = hr;
    t.tm_min  = mn;
    t.tm_sec  = sc;
    t.tm_isdst = -1;
    return mktime( &t );
}

int snapshot_list_sorted( const char *cap_name, char ***out )
{
    char vdir[MAX_STRING_LENGTH];
    int count;

    snprintf( vdir, sizeof(vdir), "%s%s", PLAYER_VER_DIR, cap_name );
    count = snapshot_list( vdir, cap_name, out );
    if ( count > 1 )
        qsort( *out, (size_t) count, sizeof(char *), snap_newest_first );
    return count;
}

/* One weighing of one kind -- a milestone's tag, or the ordinary saves
   (tag NULL) -- over the list snapshot_prune read and sorted once. */
static void snapshot_prune_pass( const char *vdir, const char *cap_name,
                                 char **names, int count, const char *tag, time_t now )
{
    size_t nlen = strlen( cap_name );
    bool tagged = tag != NULL && tag[0] != '\0';
    char last_bucket[16] = "";
    int kept = 0, i;

    for ( i = 0; i < count; i++ )
    {
        const char *file = names[i];
        const char *ftag;
        time_t when;
        long age;
        bool keep;

        /* Ordinary saves are weighed only against each other; a
           milestone only against others of its kind. */
        snapshot_name_parse( file, cap_name, NULL, &ftag );
        if ( tagged ? ( ftag == NULL || strcmp( ftag, tag ) != 0 ) : ftag != NULL )
            continue;
        when = snap_time( file, nlen );
        age = when > 0 ? (long) difftime( now, when ) : 0;

        if ( tagged )
            keep = kept < PLAYER_MILESTONE_MAX || age <= MILESTONE_KEEP_SECS;
        else if ( age <= SNAP_KEEP_ALL_SECS )
            keep = kept < SNAP_KEEP_ALL_MAX;
        else
        {
            /* One per hour, then one per day: the newest in each, since
               the list runs newest first. */
            char bucket[16];
            size_t width = age <= SNAP_KEEP_HOURLY_SECS ? 11 : 8;

            snprintf( bucket, sizeof(bucket), "%.*s", (int) width, file + nlen + 1 );
            keep = age <= SNAP_KEEP_DAILY_SECS && strcmp( bucket, last_bucket ) != 0;
            if ( keep )
                toc_strlcpy( last_bucket, bucket, sizeof(last_bucket) );
        }
        if ( keep )
        {
            kept++;
            continue;
        }
        if ( snapshot_pinned[0] != '\0' && strcmp( file, snapshot_pinned ) == 0 )
            continue;
        {
            char to_del[MAX_STRING_LENGTH];

            if ( snapshot_join_path( to_del, sizeof(to_del), vdir, file ) )
                remove( to_del );
        }
    }
}

/*
 * After a copy is published: its own kind weighed, and for a milestone
 * the ordinary saves too, as the untagged copy PRESTORE used to take
 * first did, or the ones past their year waited for a save the throttle
 * let through. The directory is read and sorted once for both (review,
 * 2026-11-04: it was read and sorted twice); the two weighings touch
 * disjoint files, so one list serves both.
 */
static void snapshot_prune( const char *vdir, const char *cap_name,
                            const char *tag, time_t now )
{
    char **names;
    int count;

    count = snapshot_list( vdir, cap_name, &names );
    if ( count > 1 )
        qsort( names, (size_t) count, sizeof(char *), snap_newest_first );
    snapshot_prune_pass( vdir, cap_name, names, count, tag, now );
    if ( tag != NULL && tag[0] != '\0' )
        snapshot_prune_pass( vdir, cap_name, names, count, NULL, now );
    snapshot_list_free( names, count );
}

#define SNAP_OK         0
#define SNAP_THROTTLED  1
#define SNAP_NO_SOURCE  2
#define SNAP_FAILED     3

static int player_snapshot_internal( const char *name, bool force,
                                     const char *tag, SNAPSHOT_RESULT *out )
{
    char cap_name[MAX_INPUT_LENGTH];
    char src[MAX_STRING_LENGTH];
    char vdir[MAX_STRING_LENGTH];
    char dest[MAX_STRING_LENGTH];
    char partial[MAX_STRING_LENGTH];
    char file[MAX_INPUT_LENGTH];
    char tail[8] = "";
    FILE *in, *out_fp;
    time_t now = current_time;
    struct tm *tm_now;
    char ts[32];
    int  c, n;
    bool copy_failed = false;
    unsigned long hash = 2166136261UL;
    long bytes = 0;
    struct stat st;
    int dirs = DURABLE_FAILED, vdir_status = DURABLE_FAILED;

    if ( !snapshot_capitalize_name( cap_name, sizeof(cap_name), name ) )
    {
        bug( "player_snapshot: player name too long", 0 );
        return SNAP_FAILED;
    }

    /* Source: live player file */
    if ( toc_strlcpy( src, PLAYER_DIR, sizeof(src) ) >= sizeof(src)
      || toc_strlcat( src, cap_name, sizeof(src) ) >= sizeof(src) )
    {
        bug( "player_snapshot: source path too long", 0 );
        return SNAP_FAILED;
    }

    /* Does the file exist yet? If not, nothing to snapshot */
    if ( ( in = fopen( src, "rb" ) ) == NULL )
        return SNAP_NO_SOURCE;

    /* Ensure per-player version directory exists */
    if ( toc_strlcpy( vdir, PLAYER_VER_DIR, sizeof(vdir) ) >= sizeof(vdir)
      || toc_strlcat( vdir, cap_name, sizeof(vdir) ) >= sizeof(vdir) )
    {
        fclose( in );
        bug( "player_snapshot: version path too long", 0 );
        return SNAP_FAILED;
    }

    /* Throttle: an ordinary save is copied at most once a
       PLAYER_SNAPSHOT_MIN_INTERVAL; a milestone or a forced copy always. */
    if (!force)
    {
        SNAP_NEWEST *known = snap_newest_slot( cap_name, false );
        char newest[MAX_INPUT_LENGTH];
        int pass;

        /* What this process last knew, then -- if that file is gone, or
           it never knew -- the directory itself. */
        for ( pass = known != NULL ? 0 : 1; pass < 2; pass++ )
        {
            char fpath[MAX_STRING_LENGTH];
            struct stat fst;

            if ( pass == 0 )
                toc_strlcpy( newest, known->newest, sizeof(newest) );
            else
            {
                snap_newest_scan( vdir, cap_name, newest, sizeof(newest) );
                if ( ( known = snap_newest_slot( cap_name, true ) ) != NULL )
                    toc_strlcpy( known->newest, newest, sizeof(known->newest) );
            }
            if ( newest[0] == '\0' )
            {
                if ( pass == 0 )
                    continue;
                break;
            }
            if ( !snapshot_join_path( fpath, sizeof(fpath), vdir, newest ) )
            {
                fclose( in );
                bug( "player_snapshot: newest path too long", 0 );
                return SNAP_FAILED;
            }
            if ( stat( fpath, &fst ) != 0 )
                continue;           /* gone: read the directory */
            if ( difftime( now, fst.st_mtime ) < PLAYER_SNAPSHOT_MIN_INTERVAL )
            {
                fclose( in );
                return SNAP_THROTTLED;
            }
            break;
        }
    }

    if ( ( dirs = snapshot_ensure_dir( PLAYER_VER_DIR ) ) == DURABLE_FAILED
      || ( vdir_status = snapshot_ensure_dir( vdir ) ) == DURABLE_FAILED )
    {
        fclose( in );
        bug( "player_snapshot: mkdir failed", 0 );
        return SNAP_FAILED;
    }
    if ( vdir_status != DURABLE_OK )
        dirs = vdir_status;

    tm_now = localtime( &now );
    if ( tm_now == NULL
      || strftime( ts, sizeof(ts), "%Y%m%d_%H%M%S", tm_now ) == 0 )
    {
        fclose( in );
        bug( "player_snapshot: could not format timestamp", 0 );
        return SNAP_FAILED;
    }

    /* A name nobody has: the stamp, a counter if this second already
       has one of this kind, and the kind of a milestone --
       <Name>.YYYYMMDD_HHMMSS[_NN][.remort]. */
    for ( n = 1; n < 100; n++ )
    {
        char stamp[48];

        if ( n == 1 )
            toc_strlcpy( stamp, ts, sizeof(stamp) );
        else
            snprintf( stamp, sizeof(stamp), "%s_%02d", ts, n );
        if ( tag != NULL && tag[0] != '\0' )
        {
            toc_strlcat( stamp, ".", sizeof(stamp) );
            toc_strlcat( stamp, tag, sizeof(stamp) );
        }
        snprintf( file, sizeof(file), "%.60s.%s", cap_name, stamp );
        if ( !snapshot_join_path( dest, sizeof(dest), vdir, file ) )
        {
            fclose( in );
            bug( "player_snapshot: destination path too long", 0 );
            return SNAP_FAILED;
        }
        if ( stat( dest, &st ) != 0 )
            break;
    }
    if ( n >= 100 )
    {
        fclose( in );
        bug( "player_snapshot: a hundred copies in one second", 0 );
        return SNAP_FAILED;
    }

    /*
     * Copy src -> a partial file, then rename it into place. Written
     * straight to its final name, a copy the process died in the middle
     * of stayed behind, named like any snapshot, and PRESTORE would put
     * it over a good live file (audit, 2026-10-21). The partial name
     * starts with a dot, so nothing that lists snapshots matches it. The
     * copy is flushed to the disk, and only a whole player file -- one
     * ending in #END -- is published.
     */
    if ( !snapshot_join_path( partial, sizeof(partial), vdir, ".partial" ) )
    {
        fclose( in );
        bug( "player_snapshot: partial path too long", 0 );
        return SNAP_FAILED;
    }
    if ( ( out_fp = fopen( partial, "wb" ) ) == NULL )
    {
        fclose( in );
        bug( "player_snapshot: fopen dest failed", 0 );
        return SNAP_FAILED;
    }
    while ( ( c = fgetc( in ) ) != EOF )
    {
        if ( fputc( c, out_fp ) == EOF )
        {
            copy_failed = true;
            break;
        }
        hash = ( hash ^ (unsigned char) c ) * 16777619UL;
        hash &= 0xffffffffUL;
        bytes++;
        memmove( tail, tail + 1, sizeof(tail) - 2 );
        tail[sizeof(tail) - 2] = (char) c;
    }
    if ( ferror( in ) )
        copy_failed = true;
    fclose( in );
    if ( !durable_close( out_fp ) )
        copy_failed = true;
    if ( !copy_failed && strstr( tail, "#END" ) == NULL )
    {
        remove( partial );
        bug( "player_snapshot: the player file is not whole; not published", 0 );
        return SNAP_FAILED;
    }
    if ( copy_failed )
    {
        remove( partial );
        bug( "player_snapshot: snapshot copy failed", 0 );
        return SNAP_FAILED;
    }
    if ( rename( partial, dest ) != 0 )
    {
        remove( partial );
        bug( "player_snapshot: could not publish the snapshot", 0 );
        return SNAP_FAILED;
    }
    /* What was published is read back and must be what was copied: the
       undo copy a restore depends on is verified, not assumed. */
    {
        FILE *check = fopen( dest, "rb" );
        unsigned long again = 2166136261UL;
        long n_again = 0;

        if ( check != NULL )
        {
            while ( ( c = fgetc( check ) ) != EOF )
            {
                again = ( ( again ^ (unsigned char) c ) * 16777619UL ) & 0xffffffffUL;
                n_again++;
            }
            if ( ferror( check ) )
                n_again = -1;
            fclose( check );
        }
        if ( check == NULL || again != hash || n_again != bytes )
        {
            bug( "player_snapshot: the published copy does not read back as written", 0 );
            return SNAP_FAILED;
        }
    }

    snap_newest_published( cap_name, file );
    {
        /* On the disk: the copy's own entry, and the directories it sits
           in, each confirmed in its parent. */
        bool durable = durable_dir_sync( dest ) && dirs == DURABLE_OK;

        if ( out != NULL )
        {
            out->ok = true;
            out->durable = durable;
            toc_strlcpy( out->name, file, sizeof(out->name) );
            out->hash = hash;
            out->bytes = bytes;
        }
    }
    snapshot_prune( vdir, cap_name, tag, now );
    return SNAP_OK;
}


/* The file name of the last milestone published ("Alaric.20261023_023244
   .death"), or "" -- read straight after player_snapshot_milestone. Set
   only once the copy is on the disk, never for one that failed. */
const char *player_snapshot_last_milestone( void )
{
    return snapshot_last_milestone;
}


void player_snapshot_pin( const char *file )
{
    if ( file == NULL )
        snapshot_pinned[0] = '\0';
    else
        toc_strlcpy( snapshot_pinned, file, sizeof(snapshot_pinned) );
}


void player_snapshot( const char *name )
{
    player_snapshot_internal(name, false, NULL, NULL);
}


void player_snapshot_force( const char *name )
{
    player_snapshot_internal(name, true, NULL, NULL);
}


/*
 * A copy of the character as they stand, taken just before something big
 * happens to them -- a remort, a death, a staff change -- so PRESTORE can
 * put them back if it goes wrong. Owner, 2026-10-04, after a remort left
 * Alaric at -5515 hit points with nothing but a hand-built restore to fix
 * it. save_first writes the in-memory character out first; pass false
 * only where the file on disk is the thing worth keeping (a login whose
 * repair is about to change it).
 *
 * Says what it came to: out->ok only for a copy published whole, and
 * out->saved false when the save before it failed -- the copy is then of
 * the last good save, and the log says so. It used to log "taken"
 * whatever happened (handoff review, 2026-10-23). Each published
 * milestone is entered in the recovery ledger with its checksum.
 */
bool player_snapshot_milestone_result( CHAR_DATA *ch, const char *tag,
                                       bool save_first, SNAPSHOT_RESULT *out )
{
    SNAPSHOT_RESULT local;
    SNAPSHOT_RESULT *res = out != NULL ? out : &local;
    /* The ledger's detail: the snapshot's name, which the uid index reads
       back (snap_uid_note), its check and size -- room for all of a name
       res->name can hold, so the record is never cut. */
    char detail[sizeof(res->name) + 80];
    int status;

    memset( res, 0, sizeof(*res) );
    res->saved = true;
    snapshot_last_milestone[0] = '\0';
    if ( ch == NULL || IS_NPC(ch) || ch->name == NULL )
        return false;
    if ( save_first )
        res->saved = save_char_obj( ch );
    status = player_snapshot_internal( ch->name, true, tag, res );
    if ( status != SNAP_OK )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
            "Snapshot of %s before %s FAILED%s; see the BUG line above.",
            ch->name, tag, status == SNAP_NO_SOURCE ? " (no player file yet)" : "" );
        log_string( log_buf );
        return false;
    }
    toc_strlcpy( snapshot_last_milestone, res->name, sizeof(snapshot_last_milestone) );
    if ( !res->durable )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Snapshot of %s before %s: %s is in place "
                  "but not confirmed on the disk.", ch->name, tag, res->name );
        log_string( log_buf );
    }
    snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
        "Snapshot of %s taken before %s: %s%s (PRESTORE %s to see it).",
        ch->name, tag, res->name,
        res->saved ? "" : " -- the save before it FAILED, so it holds the last good save",
        ch->name );
    log_string( log_buf );
    snprintf( detail, sizeof(detail), "%s fnv %08lx %ld bytes%s", res->name,
              res->hash, res->bytes, res->saved ? "" : " (save failed first)" );
    if ( !recovery_record( "snapshot", "committed", ch->name, "-", tag, "-", detail ) )
        res->durable = false;
    return res->saved && res->durable;
}

/* A tagged copy of a player's file as it lies, nobody loaded: PRESTORE
   takes one before it puts an older file over it, so the restore can be
   undone and the copy is listed and kept as a milestone. */
bool player_snapshot_tagged( const char *name, const char *tag, SNAPSHOT_RESULT *out )
{
    char detail[MAX_INPUT_LENGTH + 64];

    memset( out, 0, sizeof(*out) );
    out->saved = true;
    if ( player_snapshot_internal( name, true, tag, out ) != SNAP_OK )
        return false;
    snprintf( detail, sizeof(detail), "%s fnv %08lx %ld bytes", out->name,
              out->hash, out->bytes );
    if ( !recovery_record( "snapshot", "committed", name, "-", tag, "-", detail ) )
        out->durable = false;
    return out->ok && out->durable;
}

bool player_snapshot_milestone( CHAR_DATA *ch, const char *tag, bool save_first )
{
    SNAPSHOT_RESULT res;

    return player_snapshot_milestone_result( ch, tag, save_first, &res ) && res.ok;
}

/*
 * The milestone before something a player or staff chose to do that
 * cannot be taken back by itself -- DELETE, REMORT, COMBINE, a demotion,
 * a staff SET. It must be the character as they stand now (the save
 * before it landed), published whole and on the disk, and in the ledger;
 * otherwise nothing is done and whoever asked is told why. DELETE went
 * on after a failed save and left a milestone of the older file, then
 * deleted the newer one (review, 2026-11-04). A death is not refused
 * this way -- it cannot be -- and keeps its own handling.
 */
bool player_milestone_required( CHAR_DATA *asker, CHAR_DATA *ch, const char *tag )
{
    char buf[MAX_STRING_LENGTH];

    if ( player_snapshot_milestone( ch, tag, true ) )
        return true;
    snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
              "%s: %s refused -- the snapshot before it is not on the disk.",
              ch != NULL && ch->name != NULL ? ch->name : "?", tag );
    log_string( log_buf );
    if ( asker == NULL )
        return false;
    if ( asker == ch )
        snprintf( buf, sizeof(buf),
                  "Your character could not be saved safely first, so nothing has "
                  "been changed. Try again in a moment; if it keeps failing, tell "
                  "the staff.\n\r" );
    else
        snprintf( buf, sizeof(buf),
                  "The snapshot of %s before %s did not land on the disk, so "
                  "nothing was changed.\n\r",
                  ch != NULL && ch->name != NULL ? ch->name : "them", tag );
    send_to_char( buf, asker );
    return false;
}


/*
 * Save a character and inventory.
 * Would be cool to save NPC's too for quest purposes,
 *   some of the infrastructure is provided.
 */
/*
 * Says whether the file landed: written whole, flushed to the disk and
 * renamed into place. Callers that record something on the strength of
 * a save (a restore's receipt, a snapshot) ask.
 */
/* What the last save_char_obj came to (DURABLE_*), for callers that must
   tell "not saved" from "saved, not confirmed on the disk". */
static int save_last_status = DURABLE_FAILED;
/* The last save was refused on purpose -- a file that could not be read is
   never written over, a death's file waits for its corpse -- rather than
   failed: still DURABLE_FAILED to every caller that asks whether it was
   written (it was not), but QUIT may go on (act_comm.c quit_save_first). */
static bool save_last_held = false;

int save_char_obj_status( void )
{
    return save_last_status;
}

bool save_char_obj_was_held( void )
{
    return save_last_held;
}

bool save_char_obj( CHAR_DATA *ch )
{
    char strsave[MAX_INPUT_LENGTH];
    FILE *fp;
    bool previous_has_saved;
    bool previous_confirm_unsaved_quit;
    bool save_succeeded = false;

    save_last_status = DURABLE_FAILED;
    save_last_held = false;
    if ( IS_NPC(ch) )
	return false;
    /* A copy from a file that could not be read is never written: the
       file on the disk is the only whole record of the character. */
    if ( ch->pcdata != NULL && ch->pcdata->load_failed )
    {
        bug( "Save_char_obj: refused, the character's file could not be read.", 0 );
        save_last_held = true;
        return false;
    }
    {
        /* "save" fails anybody's next save; "save-<Name>" only that
           character's, which a test with an autosave running can aim. */
        char point[64];

        snprintf( point, sizeof(point), "save-%s",
                  ch->name != NULL ? ch->name : "" );
        if ( recovery_fault( "save" ) || recovery_fault( point ) )
        {
            bug( "save_char_obj: a save failed (injected by a test)", 0 );
            return false;
        }
    }

    if ( ch->desc != NULL && ch->desc->original != NULL )
        ch = ch->desc->original;

    /* A death of theirs whose corpse is not yet on the disk: the file as
       it stands still holds everything, and must until the corpse does
       (corpses.c). */
    if ( !corpse_registry_may_save( ch ) )
    {
        bug( "save_char_obj: held back -- a death's corpse is not yet on the disk", 0 );
        save_last_held = true;
        return false;
    }

    achievement_check_state(ch,
        ch->desc != NULL && ch->desc->connected == CON_PLAYING);
    /* Today's page of the diary goes to its own file (diary.c). */
    diary_save( ch );

    previous_has_saved = ch->pcdata->has_saved;
    previous_confirm_unsaved_quit = ch->pcdata->confirm_unsaved_quit;
    ch->pcdata->has_saved = true;
    ch->pcdata->confirm_unsaved_quit = false;

#if defined(unix)
    /* create god log */
    if ( is_staff( ch ) )   /* by level (owner, 2026-11-12) */
    {
        if (fpReserve != NULL)
            reserve_release();
        snprintf(strsave, sizeof(strsave), "%s%s", GOD_DIR, capitalize(ch->name));
	if ((fp = fopen(strsave,"w")) == NULL)
	{
	    bug("Save_char_obj: fopen",0);
	    perror(strsave);
	}
	else
	{
	    fprintf(fp,"Lev %2d Trust %2d  %s%s\n",
	        ch->level, get_trust(ch), ch->name, ch->pcdata->title);
	    fclose( fp );
#if defined(unix) && defined(CHGRP_TO)
            if (!apply_chgrp(strsave))
                bug("save_char_obj: god log chgrp failed.", 0);
#endif
	}
	fpReserve = fopen( NULL_FILE, "r" );
        if (fpReserve == NULL)
        {
            bug("save_char_obj: could not reopen fpReserve after god log", 0);
            perror(NULL_FILE);
        }
    }
#endif

    /* The Hall of Heroes' record: the plaque and the remort tablet
       (heroes.c). */
    hero_record_write( ch, false );



    if (fpReserve != NULL)
        reserve_release();
    snprintf(strsave, sizeof(strsave), "%s%s", PLAYER_DIR, capitalize(ch->name));
    if ( ( fp = fopen( PLAYER_TEMP, "w" ) ) == NULL )
    {
	bug( "Save_char_obj: fopen", 0 );
	perror( strsave );
    }
    else
    {
	fwrite_char( ch, fp );
	if ( ch->carrying != NULL )
	    fwrite_obj( ch, ch->carrying, fp, 0 );
	/* save the pets */
	/* A pet not yet placed -- the owner was loaded offline, or is still
	   logging in -- is still theirs: dropping it here erased it. A pet
	   carrying anything but its own saddle is still not written. */
	if (ch->pet != NULL
        && (ch->pet->in_room == ch->in_room || ch->pet->in_room == NULL)
        && pet_saveable( ch->pet, NULL ) )
	    fwrite_pet(ch->pet,fp);
	/* Last, and deliberately: the marker puts fread_obj into stash
	   mode for every #O that follows, so nothing of the character's
	   own may come after it. */
	if ( ch->pcdata != NULL && ch->pcdata->stash != NULL )
	{
	    fprintf( fp, "#STASH\n" );
	    fwrite_obj( ch, ch->pcdata->stash, fp, 0 );
	}
        fprintf( fp, "#END\n" );
        /* On the disk, not only in the kernel, before it replaces the
           good copy: a power cut after a rename of unwritten data left
           an empty file where the character was. */
        if (!durable_close( fp ))
        {
            bug("save_char_obj: player file write failed.", 0);
            perror(PLAYER_TEMP);
            remove(PLAYER_TEMP);
        }
	/* Move the file only after buffered data reached the filesystem. */
	else if (rename( PLAYER_TEMP, strsave ) != 0)
        {
	    bug("save_char_obj: rename failed.", 0);
            perror(strsave);
        }
        else
        {
            char dpoint[64];

            save_succeeded = true;
            /* "dirsync-<Name>": that character's file renamed into place
               but not confirmed, for the tests of an uncertain save. */
            snprintf( dpoint, sizeof(dpoint), "dirsync-%s", ch->name );
            save_last_status = !recovery_fault( dpoint ) && durable_dir_sync( strsave )
                             ? DURABLE_OK : DURABLE_UNCERTAIN;
#if defined(unix) && defined(CHGRP_TO)
            if (!apply_chgrp(strsave))
                bug("save_char_obj: player file chgrp failed.", 0);
#endif
	    /* Snapshot only the state that actually landed on disk. */
	    player_snapshot( ch->name );
        }
    }
    if (!save_succeeded)
    {
        ch->pcdata->has_saved = previous_has_saved;
        ch->pcdata->confirm_unsaved_quit = previous_confirm_unsaved_quit;
    }
    fpReserve = fopen( NULL_FILE, "r" );
    if (fpReserve == NULL)
    {
        bug("save_char_obj: could not reopen fpReserve at end", 0);
        perror(NULL_FILE);
    }
    /* Transfers whose mark this save carried to the disk are settled
       (corpses.c): a death, a resurrection. */
    if ( save_succeeded && save_last_status == DURABLE_OK )
    {
        int kept_status = save_last_status;

        corpse_registry_owner_saved( ch );
        save_last_status = kept_status;
    }
    /* True only for a save on the disk; save_char_obj_status() says when
       the file is in place but the directory did not confirm it. */
    return save_succeeded && save_last_status == DURABLE_OK;
}



/*
 * LastOut as the file should hold it. Somebody in the game is written as
 * leaving now: a shutdown saves everyone before close_socket stamps the
 * departure, and a crash leaves only the last autosave, so the file kept
 * the previous logout and the next login counted the whole sitting as
 * time away -- a fresh fifteen-minute quest wait came back as "Ready to
 * quest!" seconds after a restart (audit, 2026-10-21). Memory keeps the
 * previous logout, which HISTORY's "while you were away" line marks.
 * A link-dead body was stamped when the link went; an offline load has
 * no descriptor and keeps what it read.
 */
static long saved_last_logout( CHAR_DATA *ch )
{
    DESCRIPTOR_DATA *d;

    if ( ch->desc != NULL )
	return ch->desc->connected == CON_PLAYING
	    ? (long) current_time : ch->pcdata->last_logout;
    for ( d = descriptor_list; d != NULL; d = d->next )
	if ( d->original == ch && d->connected == CON_PLAYING )
	    return (long) current_time;     /* switched into a mobile */
    return ch->pcdata->last_logout;
}

/*
 * Write the char.
 */
/* JailInfo's last field is read back with fread_word: one word, letters
   only, or "-" (review, 2026-11-13: a switched immortal's mobile name,
   "lieutenant comm", made the file unreadable). */
static const char *jail_by_word( const char *by )
{
    const char *p;

    if ( by == NULL || by[0] == '\0' )
        return "-";
    for ( p = by; *p != '\0'; p++ )
        if ( !isalpha( (unsigned char) *p ) )
            return "-";
    return by;
}

void fwrite_char( CHAR_DATA *ch, FILE *fp )
{
    AFFECT_DATA *paf;
    int sn, gn, i;
    /* The pools as if every round effect had ended (abilities_hero.c):
       round effects are not saved, so neither is what they add. */
    int s_hit, s_max_hit, s_mana, s_max_mana;
    long long s_carry_hit, s_carry_mana;

    hero_saved_pools( ch, &s_hit, &s_max_hit, &s_carry_hit,
                      &s_mana, &s_max_mana, &s_carry_mana );
    /* Nor is what a worn item set adds (dungeon_sets.c). */
    dungeon_set_saved_pools( ch, &s_hit, &s_max_hit, &s_carry_hit,
                             &s_mana, &s_max_mana, &s_carry_mana );

    fprintf( fp, "#%s\n", IS_NPC(ch) ? "MOB" : "PLAYER"	);

    fprintf( fp, "Name %s~\n",	ch->name		);
    fprintf( fp, "Id   %d\n",	ch->pcdata->id		);
    if ( ch->pcdata->serial > 0 )
	fprintf( fp, "Serial %d\n",	ch->pcdata->serial	);
    fprintf( fp, "LogO %ld\n",  current_time            );
    fprintf( fp, "Vers %d\n",   4			);
    if (ch->short_descr[0] != '\0')
	fprintf( fp, "ShD  %s~\n",	ch->short_descr	);
    if( ch->long_descr[0] != '\0')
	fprintf( fp, "LnD  %s~\n",	ch->long_descr	);
    if (ch->description[0] != '\0')
	fprintf( fp, "Desc %s~\n",	ch->description	);
    if(ch->prompt)     fprintf( fp, "Prom %s~\n",      ch->prompt      );
    /* IGNORE's list (act_comm.c), read under 'I'; none, no line. */
    if ( ch->pcdata->ignore != NULL && ch->pcdata->ignore[0] != '\0' )
	fprintf( fp, "Ignore %s~\n", ch->pcdata->ignore );
    fprintf( fp, "Race %s~\n", pc_race_table[ch->race].name );
    fprintf( fp, "Sex  %d\n",	ch->sex			);
    fprintf( fp, "Cla  %d\n",	ch->class		);
    fprintf( fp, "Gui  %d\n",	ch->pcdata->guild	);
    fprintf( fp, "Psionic  %d\n", ch->pcdata->psionic );
    fprintf( fp, "PsiGrant %d\n", ch->pcdata->psionic_grant_pending );
    /* The creator's FATE, until spent (fate.c). */
    if ( ch->pcdata->fate_misrecall || ch->pcdata->fate_contract != 0
    ||   ch->pcdata->fate_map || ch->pcdata->fate_disaster != 0 )
        fprintf( fp, "Fate %d %d %d %d %d\n", ch->pcdata->fate_misrecall ? 1 : 0,
                 ch->pcdata->fate_recall_room, ch->pcdata->fate_contract,
                 ch->pcdata->fate_map ? 1 : 0, ch->pcdata->fate_disaster );
    if ( ch->pcdata->turkey_year != 0 )
        fprintf( fp, "Turkey %d\n", ch->pcdata->turkey_year );
    fprintf( fp, "PsiSpec %s~\n", ch->pcdata->psionic_grant_spec ? ch->pcdata->psionic_grant_spec : "" );
    fprintf( fp, "PsiKnown %s~\n", ch->pcdata->psionic_known ? ch->pcdata->psionic_known : "" );
    if ( ch->pcdata->psi_notice > 0 )
        fprintf( fp, "PsiNotice %d\n", ch->pcdata->psi_notice );
    if ( ch->pcdata->hints_off )
        fprintf( fp, "HintsOff 1\n" );
    if ( ch->pcdata->feats_used != 0 )
        fprintf( fp, "FeatUsed %lu\n", ch->pcdata->feats_used );
    if ( ch->pcdata->feats_hinted != 0 )
        fprintf( fp, "FeatHint %lu\n", ch->pcdata->feats_hinted );
    if ( ch->pcdata->black_market_stock != 0 )
        fprintf( fp, "BlackMarket %ld %s~\n", ch->pcdata->black_market_stock,
                 ch->pcdata->black_market_bought ? ch->pcdata->black_market_bought : "" );
    fprintf( fp, "ChangesSeen %s~\n", ch->pcdata->changes_seen ? ch->pcdata->changes_seen : "" );
    if ( ch->pcdata->changes_brief )
        fprintf( fp, "ChangesBrief 1\n" );
    /* The big update whose login alert was cleared (changes.c). */
    if ( ch->pcdata->update_seen[0] != '\0' )
        fprintf( fp, "UpdateSeen %s\n", ch->pcdata->update_seen );
    /* Logins that showed the website notice (changes.c). */
    if ( ch->pcdata->web_notice > 0 )
        fprintf( fp, "WebNotice %d\n", ch->pcdata->web_notice );
    if ( ch->pcdata->web_welcome )
        fprintf( fp, "WebWelcome 1\n" );
    fprintf( fp, "Fixes %s~\n", ch->pcdata->fixes_done ? ch->pcdata->fixes_done : "" );
    /* The new-abilities launch grant this character has had, and the
       abilities still waiting out a cooldown, by name (abilities.c,
       abilities_round.c). */
    fprintf( fp, "AbilVer %d\n", ch->pcdata->abilities_version );
    /* The immortal kit's snapshot has been taken for this file (abilities.c,
       full_kit_login); its KitSk lines follow the skills. */
    fprintf( fp, "KitVer %d\n", ch->pcdata->kit_version );
    fprintf( fp, "BestVer %d\n", ch->pcdata->bestiary_version );
    /* Which releases' grants it has had, one bit a release, so releases
       shipped out of order are each given (abilities.c, stage 4). */
    if ( ch->pcdata->abilities_released != 0 )
	fprintf( fp, "AbilRel %d\n", ch->pcdata->abilities_released );
    {
	int ci;

	for ( ci = 0; ci < MAX_COOLDOWNS; ci++ )
	{
	    int csn = ch->pcdata->cooldown[ci].sn;

	    if ( ch->pcdata->cooldown[ci].ready > current_time
	    &&   csn > 0 && csn < MAX_SKILL && skill_table[csn].name != NULL )
		fprintf( fp, "Cool %ld '%s'\n", (long) ch->pcdata->cooldown[ci].ready,
			 skill_table[csn].name );
	}
    }
    if ( ch->pcdata->creator )
        fprintf( fp, "Creator 1\n" );
    fprintf( fp, "Cast %s\n",	get_castlename( ch->pcdata->castle) );
    fprintf( fp, "Levl %d\n",	ch->level		);
    if (ch->trust != 0)
	fprintf( fp, "Tru  %d\n",	ch->trust	);
    fprintf( fp, "Plyd %d\n",
	ch->played + (int) (current_time - ch->logon)	);
    fprintf( fp, "ListRemorts %s~\n", ch->pcdata->list_remorts ? ch->pcdata->list_remorts : "" );
    fprintf( fp, "NumRemorts %d\n", ch->pcdata->num_remorts );
    /* LEGACY's picks and each past life's percentages (legacy.c). */
    legacy_write( ch, fp );
    fprintf( fp, "Note %d\n",	(int)	ch->last_note	);
    /* Where in that second (note_unread); a binary older than it skips
       the line. Absent, the cursor reads everything at its stamp. */
    if ( ch->last_note_seq != NOTE_SEQ_ALL )
	fprintf( fp, "NoteSeq %ld\n", ch->last_note_seq );
    if ( ch->pcdata->stash_max != STASH_SLOTS_START )
	fprintf( fp, "StashMax %d\n", ch->pcdata->stash_max );
    if ( ch->pcdata->carry_n_override > 0 )
	fprintf( fp, "CarryN %d\n", ch->pcdata->carry_n_override );
    if ( ch->pcdata->carry_w_override > 0 )
	fprintf( fp, "CarryW %d\n", ch->pcdata->carry_w_override );
    /* What CONSIDER has learned of their fighting (act_info.c). */
    if ( ch->pcdata->fight_skill_fights > 0 )
	fprintf( fp, "SkillDamage %ld %d %d\n", ch->pcdata->fight_skill_tenths,
		 ch->pcdata->fight_skill_fights, ch->pcdata->fight_skill_level );
    if ( ch->pcdata->fight_melee_fights > 0 )
	fprintf( fp, "MeleeRatio %d %d\n", ch->pcdata->fight_melee_permille,
		 ch->pcdata->fight_melee_fights );
    if ( ch->pcdata->no_oracle )
	fprintf( fp, "NoOracle %d\n", ch->pcdata->no_oracle );
    /* Hyrule's once-per-character secrets (hyrule.c); read under 'H'. */
    if ( ch->pcdata->hyrule_secrets != 0 )
	fprintf( fp, "HyruleSecrets %lu\n", ch->pcdata->hyrule_secrets );
    if ( ch->pcdata->stash_links != NULL
    &&   ch->pcdata->stash_links[0] != '\0' )
	fprintf( fp, "StashLinks %s~\n", ch->pcdata->stash_links );
    if ( ch->pcdata->stash_offers != NULL
    &&   ch->pcdata->stash_offers[0] != '\0' )
	fprintf( fp, "StashOffers %s~\n", ch->pcdata->stash_offers );
    if ( ch->pcdata->stash_blocks != NULL
    &&   ch->pcdata->stash_blocks[0] != '\0' )
	fprintf( fp, "StashBlocks %s~\n", ch->pcdata->stash_blocks );
    if ( ch->pcdata->reports_seen[REPORT_BUGS] > 0
    ||   ch->pcdata->reports_seen[REPORT_TYPOS] > 0
    ||   ch->pcdata->reports_seen[REPORT_IDEAS] > 0 )
	fprintf( fp, "ReportsSeen %d %d %d\n",
	    ch->pcdata->reports_seen[REPORT_BUGS],
	    ch->pcdata->reports_seen[REPORT_TYPOS],
	    ch->pcdata->reports_seen[REPORT_IDEAS] );
    fprintf( fp, "Scro %d\n", 	ch->lines		);
    /* Nobody is ever saved inside the Oracle's sanctum: it is not a place to
       wake up.  oracle_saved_room() names the room they prayed from (or the
       Temple), so a quit, a link-death or a crash puts them back where the
       audience began. */
    /* Nor inside a dungeon, whose rooms a reboot does not keep: the
       warden's hall instead (dungeon.c). */
    fprintf( fp, "Room %d\n", dungeon_saved_room( ch,
        oracle_saved_room( ch ) > 0
            ? oracle_saved_room( ch )
            : (  ch->in_room == get_room_index( ROOM_VNUM_LIMBO )
              && ch->was_in_room != NULL )
                ? ch->was_in_room->vnum
                : ch->in_room == NULL ? 3001 : ch->in_room->vnum ) );
    if ( ch->pcdata->dungeon_run != 0 || ch->pcdata->dungeon_cooldown != 0
    ||   ch->pcdata->dungeon_qp_today != 0 || ch->pcdata->dungeon_best != 0 )
	fprintf( fp, "Dungeon %d %ld %ld %d %d\n", ch->pcdata->dungeon_run,
	    (long) ch->pcdata->dungeon_cooldown, ch->pcdata->dungeon_qp_day,
	    ch->pcdata->dungeon_qp_today, ch->pcdata->dungeon_best );
    dungeon_renown_save( ch, fp );      /* renown: Marks and bounties (dungeon_renown.c) */
    if ( ch->pcdata->dungeon_tier_best > 0 )      /* Nightmare tiers (dungeon_tiers.c) */
	fprintf( fp, "DungeonTier %d\n", ch->pcdata->dungeon_tier_best );
    /* Theme mastery: a DMastery row a theme with points. */
    dungeon_mastery_write( ch, fp );

    fprintf( fp, "HMV  %d %d %d %d %d %d\n",
	s_hit, s_max_hit, s_mana, s_max_mana, ch->move, ch->max_move );
    sanitize_carried_money(ch);
    if (ch->pcdata->bank < 0) ch->pcdata->bank = 0;
    if (ch->pcdata->casino_winnings < 0) ch->pcdata->casino_winnings = 0;
    if (ch->pcdata->casino_losses < 0) ch->pcdata->casino_losses = 0;
    fprintf( fp, "NewGold %ld\n",	ch->new_gold		);
    fprintf( fp, "NewPlat %ld\n",	ch->new_platinum	);
    fprintf( fp, "NewCopp %ld\n",	ch->new_copper		);
    fprintf( fp, "NewSilv %ld\n",	ch->new_silver		);
    fprintf( fp, "BankCP %ld\n",	        ch->pcdata->bank	);
    fprintf( fp, "IntTime %ld\n",	        ch->pcdata->bank_interest_time	);
    fprintf( fp, "IntTotal %ld\n",	        ch->pcdata->bank_interest_total	);
    if (ch->pcdata->dcount > 0)
	fprintf( fp, "Dcount %ld\n",	ch->pcdata->dcount	);
    else
	fprintf( fp, "Dcount %d\n", 0			);
    fprintf( fp, "SavedOnce %d\n", ch->pcdata->has_saved ? 1 : 0 );
    fprintf( fp, "PkRec %ld\n",ch->pcdata->pkills_received );
    fprintf( fp, "PkGiv %ld\n",ch->pcdata->pkills_given );
    achievement_write_char( ch, fp );
    fprintf( fp, "LastOut  %ld\n", saved_last_logout( ch ) );
    /* Rested experience and whether they lay down somewhere to rest
       (rested.c); daily quest points, the day and how many that day
       (quest.c). */
    fprintf( fp, "Rested %ld %d\n", ch->pcdata->rest_xp,
             ch->pcdata->rest_eligible ? 1 : 0 );
    fprintf( fp, "Daily %d %ld %d %d %ld\n", ch->pcdata->daily_points,
             ch->pcdata->daily_day, ch->pcdata->daily_done,
             ch->pcdata->daily_streak, ch->pcdata->daily_last_full );
    if ( ch->pcdata->daily_wait_until > (long) current_time )
        fprintf( fp, "DailyWait %ld\n", ch->pcdata->daily_wait_until );
    if ( ch->pcdata->align_deed_at > (long) current_time )
        fprintf( fp, "AlignDeed %ld\n", ch->pcdata->align_deed_at );
    fprintf( fp, "SesLogin %ld\n", ch->pcdata->last_session_login );
    fprintf( fp, "SesDur   %ld\n", ch->pcdata->last_session_dur );
    fprintf( fp, "SesExpG  %ld\n", ch->pcdata->last_session_exp_gain );
    fprintf( fp, "SesLvlG  %d\n",  ch->pcdata->last_session_lvl_gain );
    fprintf( fp, "SesKill  %d\n",  ch->pcdata->last_session_kills );
    fprintf( fp, "SesPK    %d\n",  ch->pcdata->last_session_pk_kills );
    fprintf( fp, "SesDead  %d\n",  ch->pcdata->last_session_deaths );
    fprintf( fp, "SesQuest %d\n",  ch->pcdata->last_session_quests );
    if( ch->pcdata->recall_vnum != 0 )
	fprintf( fp, "RecallRoom %d\n", ch->pcdata->recall_vnum );
    if( ch->pcdata->recall_set_at != 0 )
	fprintf( fp, "RecallSet  %ld\n", ch->pcdata->recall_set_at );
    if( ch->questpoints != 0 )
	fprintf( fp, "QuestPnts %d\n",	ch->questpoints );
    if( ch->queststreak != 0 )
	fprintf( fp, "QuestStrk %d\n",	ch->queststreak );
    if( ch->questgamble_pts != 0 )
	fprintf( fp, "QuestGmbl %d\n",	ch->questgamble_pts );
    if ( ch->pcdata->casino_winnings != 0 )
        fprintf( fp, "CasinoWon  %ld\n", ch->pcdata->casino_winnings );
    if ( ch->pcdata->casino_losses != 0 )
        fprintf( fp, "CasinoLost %ld\n", ch->pcdata->casino_losses );
    if( ch->nextquest != 0 )
	fprintf( fp, "QuestNext %d\n",	ch->nextquest	);
    else if( ch->countdown != 0 )
	fprintf( fp, "QuestNext %d\n", 30	);
    fprintf( fp, "Exp  %ld\n",	ch->exp			);
    if (ch->act != 0)
    {
	long act_save = ch->act;
	if (ch->countdown != 0)  /* mid-quest logout: strip QUESTOR so re-login state is clean */
	    REMOVE_BIT(act_save, PLR_QUESTOR);
	REMOVE_BIT(act_save, PLR_AFK);  /* AFK is session-only, never persist it */
	if (act_save != 0)
	    fprintf( fp, "Act  %ld\n", act_save );
    }
    if (ch->act2 != 0)
	fprintf( fp, "Act2 %ld\n",   ch->act2           );
    {
	/* Less what only an unsaved affect gives -- a round affect, a worn
	   set's bonus (handler.c, affect_bits_for_save). */
	int afby, afby2;

	affect_bits_for_save( ch, &afby, &afby2 );
	if (afby != 0)
	    fprintf( fp, "AfBy %d\n",	afby	);
	if (afby2 != 0)
	    fprintf( fp, "AfBy2 %d\n",    afby2  );
    }
    fprintf( fp, "Comm %ld\n",   ch->comm		);
    if (ch->invis_level != 0)
	fprintf( fp, "Invi %d\n", 	ch->invis_level	);
    if (ch->cloak_level != 0)
	fprintf( fp, "Clkl %d\n",	ch->cloak_level );
    if(!IS_NPC(ch) )
    {
      int t;

      fprintf( fp,"Mounted %d\n",         ch->pcdata->mounted);
      fprintf( fp,"On_Quest %d\n",       ch->pcdata->on_quest);
      if(ch->pcdata->quest_pause > 0 )
         fprintf( fp,"Quest_Pause %ld\n",   ch->pcdata->quest_pause);
      else
	 fprintf(fp,"Quest_Pause %d\n", 0);
      /* DUEL never touches pk_state (act_wiz.c), so this is the
         character's own. */
      if(ch->pcdata->pk_state > 0 )
	fprintf(fp,"Pk_State %d\n",	   	ch->pcdata->pk_state);
      else
	fprintf(fp,"Pk_State %d\n",0);
      /* The sentence (jail.c): the release time -- JAIL_INDEFINITE (-1)
         for none -- and when it began, what it imposed and who set it. */
      if ( IS_SET(ch->act, PLR_JAILED) )
      {
	 fprintf( fp, "Jw_Timer %ld\n", ch->pcdata->jw_timer );
	 fprintf( fp, "JailInfo %ld %d %s\n", ch->pcdata->jail_since,
		  ch->pcdata->jail_added, jail_by_word( ch->pcdata->jail_by ) );
      }
      else
	 fprintf(fp,"Jw_Timer %d\n", 0);
      if ( IS_SET(ch->act, PLR_WARNED) )
	 fprintf( fp, "WarnLog %d\n", ch->pcdata->warn_log ? 1 : 0 );
      if(ch->pcdata->on_quest)
	fprintf( fp,"Quest_Items: %d %d %d %d %d %d %d %d %d %d\n",
		 ch->pcdata->questor[0],
		 ch->pcdata->questor[1],
		 ch->pcdata->questor[2],
		 ch->pcdata->questor[3],
		 ch->pcdata->questor[4],
		 ch->pcdata->questor[5],
		 ch->pcdata->questor[6],
		 ch->pcdata->questor[7],
		 ch->pcdata->questor[8],
		 ch->pcdata->questor[9]  );

      /* used for color by Theo. EC */
      fprintf(fp,"ColFlag %d\n", ch->pcdata->color);
        for ( t = 0; t <= COL_MAX; t++ )
        {
	    fprintf (fp, "Color %d %d\n",t, ch->pcdata->col_table[t]);
        }
    }

    fprintf( fp, "Pos  %d\n",
	ch->position == POS_FIGHTING ? POS_STANDING : ch->position );
    if (ch->practice != 0)
	fprintf( fp, "Prac %d\n",	ch->practice	);
    if (ch->train != 0)
	fprintf( fp, "Trai %d\n",	ch->train	);
    /* The tutorial's switch and the steps seen (tutorial.c). Always
       written, so only a file from before the tutorial lacks it -- and
       reads as off. */
    if ( ch->pcdata != NULL )
	fprintf( fp, "Tutorial %d %d\n", ch->pcdata->tutorial_on ? 1 : 0,
		 ch->pcdata->tutorial_done );
    if ( ch->pcdata != NULL && ch->pcdata->tutorial_school != 0 )
	fprintf( fp, "TutSchool %d\n", ch->pcdata->tutorial_school );
    /* What was waiting to be said: said at the next login, not lost. */
    if ( ch->pcdata != NULL && ch->pcdata->tutorial_pending != 0 )
	fprintf( fp, "TutPending %d\n", ch->pcdata->tutorial_pending );
    if ( ch->pcdata != NULL && ch->pcdata->helper )
	fprintf( fp, "Helper 1\n" );
    if ( ch->pcdata != NULL && ch->pcdata->herald_pamphlet )
	fprintf( fp, "HeraldPamphlet 1\n" );
    if ( ch->pcdata != NULL && ch->pcdata->screenreader )
	fprintf( fp, "ScreenReader 1\n" );
    if ( ch->pcdata != NULL && ch->pcdata->combat_verbosity > 0 )
        fprintf( fp, "CombatVerb %d\n", ch->pcdata->combat_verbosity );
    if ( ch->pcdata != NULL && ch->pcdata->guild_switched )
	fprintf( fp, "GuildSwitched 1\n" );
    /* The starter errands and the expedition (errand.c), when any. */
    if ( ch->pcdata != NULL && ( ch->pcdata->errand_done || ch->pcdata->errand_taken ) )
	fprintf( fp, "Errand %d %d %d %d %d\n", ch->pcdata->errand_done,
		 ch->pcdata->errand_taken, ch->pcdata->errand_kills,
		 ch->pcdata->errand_letter, ch->pcdata->errand_seen );
    if ( ch->pcdata != NULL && ( ch->pcdata->expedition_area != 0
      || ch->pcdata->expedition_day != 0 || ch->pcdata->expedition_wait != 0 ) )
	fprintf( fp, "Expedition %ld %d %d %d %d %ld %ld\n", ch->pcdata->expedition_area,
		 ch->pcdata->expedition_mob[0], ch->pcdata->expedition_mob[1],
		 ch->pcdata->expedition_mob[2], ch->pcdata->expedition_got,
		 ch->pcdata->expedition_day, (long) ch->pcdata->expedition_wait );
    if (ch->saving_throw != 0)
	fprintf( fp, "Save  %d\n",	ch->saving_throw);
    fprintf( fp, "Alig  %d\n",	ch->alignment		);
    if (ch->hitroll != 0)
	fprintf( fp, "Hit   %d\n",	ch->hitroll	);
    if (ch->damroll != 0)
	fprintf( fp, "Dam   %d\n",	ch->damroll	);
    fprintf( fp, "ACs %d %d %d %d\n",
	ch->armor[0],ch->armor[1],ch->armor[2],ch->armor[3]);
    if (ch->wimpy !=0 )
	fprintf( fp, "Wimp  %d\n",	ch->wimpy	);
    if ( ch->pcdata != NULL && ch->pcdata->afk_escape != 0 )
	fprintf( fp, "WimpAfk %d\n", ch->pcdata->afk_escape );
    fprintf( fp, "Attr %d %d %d %d %d %d\n",
	ch->perm_stat[STAT_STR],
	ch->perm_stat[STAT_INT],
	ch->perm_stat[STAT_WIS],
	ch->perm_stat[STAT_DEX],
	ch->perm_stat[STAT_CON],
	ch->perm_stat[STAT_LCK] );

    fprintf (fp, "AMod %d %d %d %d %d %d\n",
	ch->mod_stat[STAT_STR],
	ch->mod_stat[STAT_INT],
	ch->mod_stat[STAT_WIS],
	ch->mod_stat[STAT_DEX],
	ch->mod_stat[STAT_CON],
	ch->mod_stat[STAT_LCK] );

    if ( IS_NPC(ch) )
    {
	fprintf( fp, "Vnum %d\n",	ch->pIndexData->vnum	);
    }
    else
    {
	fprintf( fp, "Pass %s~\n",	ch->pcdata->pwd		);
	if (ch->pcdata->bamfin[0] != '\0')
	    fprintf( fp, "Bin  %s~\n",	ch->pcdata->bamfin);
	if (ch->pcdata->bamfout[0] != '\0')
		fprintf( fp, "Bout %s~\n",	ch->pcdata->bamfout);
	if( ch->pcdata->trans[0] != '\0')
	   fprintf(fp,"Trans %s~\n", ch->pcdata->trans);
	if (ch->pcdata->arrive[0] != '\0')
	    fprintf( fp, "Ariv %s~\n",	ch->pcdata->arrive);
	if (ch->pcdata->depart[0] != '\0')
		fprintf( fp, "Dprt %s~\n", ch->pcdata->depart);
	fprintf( fp, "Titl %s~\n",	ch->pcdata->title	);
	if ( ch->pcdata->title_custom )
	    fprintf( fp, "TitleSet 1\n" );
	fprintf( fp, "Pnts %d\n",   	ch->pcdata->points      );
	fprintf( fp, "TSex %d\n",	ch->pcdata->true_sex	);
	fprintf( fp, "LLev %d\n",	ch->pcdata->last_level	);
	fprintf( fp, "HMVP %d %d %d\n", ch->pcdata->perm_hit,
						   ch->pcdata->perm_mana,
						   ch->pcdata->perm_move);
	/* What a clamped maximum carries past POOL_MAX (pool_max_adjust):
	   reset_char's full rebuild takes the bonuses off the saved
	   maximum, and without it took them off the clamped value. */
	if ( s_carry_hit != 0 || s_carry_mana != 0
	||   ch->pool_carry[POOL_CARRY_MOVE] != 0 )
	    fprintf( fp, "PoolCarry %lld %lld %lld\n", s_carry_hit,
		     s_carry_mana, ch->pool_carry[POOL_CARRY_MOVE] );


/*	if(ch->were_shape.were_type != NULL)*/

/*  Above if statement commented out because it gives a pointer error
    so I replaced it with the if statement shown below - Rico */

        if (ch->were_shape.were_type)
	{
	   fprintf(fp,"Were_type %d\n", ch->were_shape.were_type);

	  fprintf(fp,"Were_obj %d %d %d %d\n",
		ch->were_shape.obj[0],
		ch->were_shape.obj[1],
		ch->were_shape.obj[2],
		ch->were_shape.obj[3]);
	}

	fprintf( fp, "Cond %d %d %d\n",
	    ch->pcdata->condition[0],
	    ch->pcdata->condition[1],
	    ch->pcdata->condition[2] );

	for ( i = 0; i < MAX_ALIASES; i++ )
	{
	    char *ptr1, *ptr2;
	    ptr1 = ch->pcdata->alias[i].first;
	    ptr2 = ch->pcdata->alias[i].second;
	    /* The name is read back with fread_word: an empty one, or one
	       that starts with a quote, which fread_word takes as an
	       opening quote, read the rest of the file out of step and the
	       next login refused the character (fuzzing, 2026-11-12). Such
	       an alias is not written. */
	    if (ptr1 != NULL && ptr2 != NULL
	    &&  ptr1[0] != '\0' && ptr1[0] != '\'' && ptr1[0] != '"' )
		fprintf( fp, "Alias %s %s~\n", ch->pcdata->alias[i].first,
			ch->pcdata->alias[i].second);
	}

	for ( sn = 0; sn < MAX_SKILL; sn++ )
	{
	    if ( skill_table[sn].name != NULL && ch->pcdata->learned[sn] > 0 )
	    {
		fprintf( fp, "Sk %d '%s'\n",
		    ch->pcdata->learned[sn], skill_table[sn].name );
	    }
	}

	/* What the immortal kit raised each skill from (handler.c), so a
	   demotion below 66 puts it back after a relog too. */
	for ( sn = 0; sn < MAX_SKILL; sn++ )
	{
	    if ( skill_table[sn].name != NULL && ch->pcdata->kit_raised[sn] )
		fprintf( fp, "KitSk %d '%s'\n",
		    ch->pcdata->kit_prior[sn], skill_table[sn].name );
	}

	/* What staff granted with SET SKILL (legacy.c, skill_granted). */
	for ( sn = 0; sn < MAX_SKILL; sn++ )
	    if ( skill_table[sn].name != NULL && ch->pcdata->granted[sn]
	    &&   ch->pcdata->learned[sn] > 0 )
		fprintf( fp, "Grant '%s'\n", skill_table[sn].name );

	for ( gn = 0; gn < MAX_GROUP; gn++ )
	{
	    if ( group_table[gn].name != NULL && ch->pcdata->group_known[gn])
	    {
		fprintf( fp, "Gr '%s'\n",group_table[gn].name);
	    }
	}
    }

    for ( paf = ch->affected; paf != NULL; paf = paf->next )
    {
	if (paf->type < 0 || paf->type>= MAX_SKILL)
	    continue;
	/* A round-length affect lasts seconds; nor is a worn set's bonus
	   kept: the next login makes it again from what is worn
	   (dungeon_sets.c), and an older binary never reads one. The same
	   test leaves their bits out of AfBy (affect_bits_for_save). */
	if ( affect_is_unsaved( paf ) )
	    continue;

	fprintf( fp, "AffD '%s' %3d %3d %3d %3d %10d %10d\n",
	    skill_table[paf->type].name,
	    paf->level,
	    paf->duration,
	    paf->modifier,
	    paf->location,
	    paf->bitvector,
	    paf->bitvector2);
    }

    fprintf( fp, "End\n\n" );
    return;
}

/*
 * Whether a pet may be written: it carries nothing, or nothing but its own
 * saddle, worn on its back and holding nothing (the saddle in *saddle when
 * asked). A ridden mount wears the saddle RIDE put on it, and a pet that
 * carried anything was never written, so a mount was lost at every quit,
 * saddle and all (2026-11-12). A pet carrying anything else still is not:
 * its things have no place in the #PET record.
 */
static bool pet_saveable( CHAR_DATA *pet, OBJ_DATA **saddle )
{
    OBJ_DATA *obj = pet->carrying;

    if ( saddle != NULL )
	*saddle = NULL;
    if ( obj == NULL )
	return true;
    if ( obj->next_content != NULL
    ||   obj->item_type != ITEM_SADDLE
    ||   obj->wear_loc != WEAR_BODY
    ||   obj->contains != NULL
    ||   obj->pIndexData == NULL )
	return false;
    if ( saddle != NULL )
	*saddle = obj;
    return true;
}

/*
 * A pet's saddle, from its record's `Saddle <vnum> <level>`, made again and
 * put on its back. A vnum that is no saddle now is left out, as a vanished
 * object is; a saddle the pet's alignment refuses goes into its owner's
 * pack instead of the floor of a room the pet is not in yet. Only ever
 * one: the reader refuses a second Saddle key before anything is made.
 */
static void fread_pet_saddle( CHAR_DATA *ch, CHAR_DATA *pet, int vnum, int level )
{
    OBJ_INDEX_DATA *index = get_obj_index( vnum );
    OBJ_DATA *saddle;

    if ( index == NULL || index->item_type != ITEM_SADDLE )
    {
	bug( "Fread_pet: saddle %d is no saddle now; it is left out.", vnum );
	return;
    }
    level = URANGE( 0, level, MAX_LEVEL );
    /* Negative: nothing about it is rolled. */
    saddle = create_object( index, -UMAX( 1, level ) );
    saddle->level = (sh_int) level;
    if ( get_eq_char( pet, WEAR_BODY ) != NULL || alignment_rejects_obj( pet, saddle ) )
    {
	obj_to_char( saddle, ch );
	return;
    }
    obj_to_char( saddle, pet );
    equip_char( pet, saddle, WEAR_BODY );
}

/* write a pet */
void fwrite_pet( CHAR_DATA *pet, FILE *fp)
{
    AFFECT_DATA *paf;
    OBJ_DATA *saddle;

    fprintf(fp,"#PET\n");

    fprintf(fp,"Vnum %d\n",pet->pIndexData->vnum);

    fprintf(fp,"Name %s~\n", pet->name);
    if (pet->short_descr != pet->pIndexData->short_descr)
	fprintf(fp,"ShD  %s~\n", pet->short_descr);
    if (pet->long_descr != pet->pIndexData->long_descr)
	fprintf(fp,"LnD  %s~\n", pet->long_descr);
    if (pet->description != pet->pIndexData->description)
	fprintf(fp,"Desc %s~\n", pet->description);
    if (pet->race != pet->pIndexData->race)
	fprintf(fp,"Race %s~\n", race_table[pet->race].name);
    fprintf(fp,"Sex  %d\n", pet->sex);
    if (pet->level != pet->pIndexData->level)
	fprintf(fp,"Levl %d\n", pet->level);
    fprintf(fp, "HMV  %d %d %d %d %d %d\n",
	pet->hit, pet->max_hit, pet->mana, pet->max_mana, pet->move, pet->max_move);
    if (pet->new_platinum > 0)
	fprintf(fp,"NewPlat %ld\n",pet->new_platinum);
    if (pet->new_copper > 0)
	fprintf(fp,"NewCopp %ld\n",pet->new_copper);
    if (pet->new_silver > 0)
	fprintf(fp,"NewSilv %ld\n",pet->new_silver);
    if (pet->new_gold > 0)
	fprintf(fp,"NewGold %ld\n",pet->new_gold);
    if (pet->exp > 0)
	fprintf(fp, "Exp  %ld\n", pet->exp);
    if (pet->act != pet->pIndexData->act)
	fprintf(fp, "Act  %ld\n", pet->act);
    {
	/* As a player's: no bit only a round affect gives. */
	int afby, afby2;

	affect_bits_for_save( pet, &afby, &afby2 );
	if (afby != pet->pIndexData->affected_by)
	    fprintf(fp, "AfBy %d\n", afby);
	if (afby2 != pet->pIndexData->affected_by2)
	    fprintf(fp, "AfBy2 %d\n", afby2);
    }
    if (pet->comm != 0)
        fprintf(fp, "Comm %ld\n", pet->comm);
    fprintf(fp,"Pos  %d\n",
            pet->position == POS_FIGHTING ? POS_STANDING : pet->position);
    if (pet->saving_throw != 0)
	fprintf(fp, "Save %d\n", pet->saving_throw);
    if (pet->alignment != pet->pIndexData->alignment)
	fprintf(fp, "Alig %d\n", pet->alignment);
    if (pet->hitroll != pet->pIndexData->hitroll)
	fprintf(fp, "Hit  %d\n", pet->hitroll);
    if (pet->damroll != pet->pIndexData->damage[DICE_BONUS])
	fprintf(fp, "Dam  %d\n", pet->damroll);
    fprintf(fp, "ACs  %d %d %d %d\n",
	pet->armor[0],pet->armor[1],pet->armor[2],pet->armor[3]);
    fprintf(fp, "Attr %d %d %d %d %d %d\n",
	pet->perm_stat[STAT_STR], pet->perm_stat[STAT_INT],
	pet->perm_stat[STAT_WIS], pet->perm_stat[STAT_DEX],
	pet->perm_stat[STAT_CON], pet->perm_stat[STAT_LCK]);
    {
	/* Less what a round affect lends (a hamstring's DEX): the affect is
	   not saved, and a pet's stat bonuses are read back as written, with
	   no reset_char to rebuild them. */
	int amod[MAX_STATS], stat;

	for ( stat = 0; stat < MAX_STATS; stat++ )
	    amod[stat] = pet->mod_stat[stat];
	for ( paf = pet->affected; paf != NULL; paf = paf->next )
	{
	    if ( paf->rounds <= 0 )
		continue;
	    switch ( paf->location )
	    {
	    case APPLY_STR: amod[STAT_STR] -= paf->modifier; break;
	    case APPLY_INT: amod[STAT_INT] -= paf->modifier; break;
	    case APPLY_WIS: amod[STAT_WIS] -= paf->modifier; break;
	    case APPLY_DEX: amod[STAT_DEX] -= paf->modifier; break;
	    case APPLY_CON: amod[STAT_CON] -= paf->modifier; break;
	    case APPLY_LCK: amod[STAT_LCK] -= paf->modifier; break;
	    }
	}
	fprintf(fp, "AMod %d %d %d %d %d %d\n",
	    amod[STAT_STR], amod[STAT_INT], amod[STAT_WIS], amod[STAT_DEX],
	    amod[STAT_CON], amod[STAT_LCK]);
    }

    for ( paf = pet->affected; paf != NULL; paf = paf->next )
    {
	if (paf->type < 0 || paf->type >= MAX_SKILL || paf->rounds > 0)
	    continue;

	fprintf(fp, "AffD '%s' %3d %3d %3d %3d %10d %10d\n",
	    skill_table[paf->type].name,
	    paf->level, paf->duration, paf->modifier,paf->location,
	    paf->bitvector,
	    paf->bitvector2);
    }

    /* A mount's saddle, worn (pet_saveable): fread_pet_saddle makes it
       again. Only the vnum and level go: a saddle is nothing more. */
    if ( pet_saveable( pet, &saddle ) && saddle != NULL )
	fprintf( fp, "Saddle %d %d\n", saddle->pIndexData->vnum, saddle->level );

    fprintf(fp,"End\n");
    return;
}

/*
 * Write one object and its nested contents. Siblings are traversed
 * iteratively by fwrite_obj so huge containers never blow the C stack.
 */
static void fwrite_obj_one( CHAR_DATA *ch, OBJ_DATA *obj, FILE *fp, int iNest )
{
    EXTRA_DESCR_DATA *ed;
    AFFECT_DATA *paf;

    /* Active recovery tokens belong to a timed world quest. Saving one while
       the QUESTOR flag is intentionally stripped would strand it after login.
       A corpse file keeps everything: it is a record of what lay there,
       not a character about to log in (corpse_file_write). */
    if ( !fwrite_obj_everything
    &&   obj->pIndexData != NULL
    &&   obj->pIndexData->vnum >= OBJ_VNUM_QUEST_TOKEN_FIRST
    &&   obj->pIndexData->vnum <= OBJ_VNUM_QUEST_TOKEN_LAST
    &&   obj->value[4] != 0 )
	return;

    /* Trial hint envelopes are temporary to a live chamber session. */
    if ( !fwrite_obj_everything
    &&   obj->pIndexData != NULL
    &&   obj->pIndexData->vnum == OBJ_VNUM_TRIAL_ENVELOPE )
	return;

    /*
     * Keys are transient and an unidentified map carries nothing worth
     * keeping -- both are stock Diku save exclusions.
     *
     * The old "castrate storage characters" clause lived here too: it
     * dropped any item more than two levels above its owner, to stop
     * high-level players stashing gear on low-level mules. It is gone.
     * It destroyed remorters' kit -- a level-3 body is far more than two
     * levels under its own armour -- and it punished the stash, which is
     * deliberate storage, not a twink trick. The owner does not want the
     * limit; losing a character's gear is the worse outcome by far.
     */
    /*
     * Hyrule's small keys are kept, as on the NES: two of them are bought
     * in its shops for 80 and 100 rupees, and a purchase that vanished at
     * the next quit would be money thrown away.
     */
    if ( !fwrite_obj_everything
    &&   ( ( obj->item_type == ITEM_KEY
        && !( obj->pIndexData != NULL
           && ( obj->pIndexData->vnum == 30227
             || obj->pIndexData->vnum == OBJ_VNUM_HYRULE_SHOP_KEY
             || obj->pIndexData->vnum == OBJ_VNUM_HYRULE_SHOP_KEY_CHEAP ) ) )
    ||   (obj->item_type == ITEM_MAP && !obj->value[0])) )
	return;

    fprintf( fp, "#O\n" );
    fprintf( fp, "Vnum %d\n",   obj->pIndexData->vnum        );
    if (obj->enchanted)
	fprintf( fp,"Enchanted\n");
    fprintf( fp, "Nest %d\n",	iNest	  	     );

    /* these data are only used if they do not match the defaults */

    if ( obj->name != obj->pIndexData->name)
	fprintf( fp, "Name %s~\n",	obj->name		     );
    if ( obj->short_descr != obj->pIndexData->short_descr)
	fprintf( fp, "ShD  %s~\n",	obj->short_descr	     );
    if ( obj->description != obj->pIndexData->description)
	fprintf( fp, "Desc %s~\n",	obj->description	     );
    if ( obj->extra_flags != obj->pIndexData->extra_flags)
	fprintf( fp, "ExtF %d\n",	obj->extra_flags	     );
    if ( obj->wear_flags != obj->pIndexData->wear_flags)
	fprintf( fp, "WeaF %d\n",	obj->wear_flags		     );
    if ( obj->item_type != obj->pIndexData->item_type)
	fprintf( fp, "Ityp %d\n",	obj->item_type		     );
    if ( obj->weight != obj->pIndexData->weight)
	fprintf( fp, "Wt   %d\n",	obj->weight		     );
    if( obj->trapped != NULL )
	fprintf( fp, "Trap %d\n",  obj->trapped->pIndexData->vnum    );
    if ( obj->action_to_room != obj->pIndexData->action_to_room)
        fprintf( fp, "Act_room %s~\n",  obj->action_to_room);
    if ( obj->action_to_char != obj->pIndexData->action_to_char)
        fprintf( fp, "Act_char %s~\n",  obj->action_to_char);


    /* variable data */

    fprintf( fp, "Wear %d\n",   obj->wear_loc                );
    if (obj->level != 0)
	fprintf( fp, "Lev  %d\n",	obj->level		     );
    if (obj->timer != 0)
	fprintf( fp, "Time %d\n",	obj->timer	     );
    fprintf( fp, "Cost %ld\n",	obj->cost		     );
    fprintf( fp, "Cond %d\n",	obj->condition		     );
    fprintf( fp, "Repd %d\n",	obj->number_repair	     );
    if ( obj->armor_lost[0] || obj->armor_lost[1]
    ||   obj->armor_lost[2] || obj->armor_lost[3] )
	fprintf( fp, "ArmorLost %d %d %d %d\n", obj->armor_lost[0],
	    obj->armor_lost[1], obj->armor_lost[2], obj->armor_lost[3] );
    if (obj->value[0] != obj->pIndexData->value[0]
    ||  obj->value[1] != obj->pIndexData->value[1]
    ||  obj->value[2] != obj->pIndexData->value[2]
    ||  obj->value[3] != obj->pIndexData->value[3]
    ||  obj->value[4] != obj->pIndexData->value[4])
	fprintf( fp, "Val  %d %d %d %d %d\n",
	    obj->value[0], obj->value[1], obj->value[2], obj->value[3],
	    obj->value[4]	     );


    switch ( obj->item_type )
    {
    case ITEM_POTION:
    case ITEM_SCROLL:
	if ( obj->value[1] > 0 )
	{
	    fprintf( fp, "Spell 1 '%s'\n",
		skill_table[obj->value[1]].name );
	}

	if ( obj->value[2] > 0 )
	{
	    fprintf( fp, "Spell 2 '%s'\n",
		skill_table[obj->value[2]].name );
	}

	if ( obj->value[3] > 0 )
	{
	    fprintf( fp, "Spell 3 '%s'\n",
		skill_table[obj->value[3]].name );
	}

	break;

    case ITEM_PILL:
    case ITEM_STAFF:
    case ITEM_WAND:
	if ( obj->value[3] > 0 )
	{
	    fprintf( fp, "Spell 3 '%s'\n",
		skill_table[obj->value[3]].name );
	}

	break;
    }

    for ( paf = obj->affected; paf != NULL; paf = paf->next )
    {
       if (paf->type < -1 || paf->type >= MAX_SKILL)
            continue;
        if (paf->type == -1)
         fprintf( fp, "Affect %d %d %d %d %d %d %d\n",
           paf->type,
           paf->level,
           paf->duration,
           paf->modifier,
           paf->location,
           paf->bitvector,
           paf->bitvector2);
        else
        fprintf( fp, "AffD '%s' %d %d %d %d %d %d\n",
            skill_table[paf->type].name,
            paf->level,
            paf->duration,
            paf->modifier,
            paf->location,
            paf->bitvector,
            paf->bitvector2);
    }

    for ( ed = obj->extra_descr; ed != NULL; ed = ed->next )
    {
	fprintf( fp, "ExDe %s~ %s~\n",
	    ed->keyword, ed->description );
    }

    fprintf( fp, "End\n\n" );

    if ( obj->contains != NULL )
	fwrite_obj( ch, obj->contains, fp, iNest + 1 );

    return;
}

/*
 * Write an object list in reverse sibling order so loading restores the
 * original order, without recursing down next_content.
 */
void fwrite_obj( CHAR_DATA *ch, OBJ_DATA *obj, FILE *fp, int iNest )
{
    OBJ_DATA *stack_buf[64];
    OBJ_DATA **items = stack_buf;
    OBJ_DATA *cur;
    size_t count = 0;
    size_t i;

    if ( obj == NULL )
	return;

    for ( cur = obj; cur != NULL; cur = cur->next_content )
	count++;

    if ( count > sizeof(stack_buf) / sizeof(stack_buf[0]) )
    {
	items = malloc( count * sizeof(*items) );
	if ( items == NULL )
	{
	    bug( "fwrite_obj: out of memory for %d sibling objects.", (int)count );
	    return;
	}
    }

    i = 0;
    for ( cur = obj; cur != NULL; cur = cur->next_content )
	items[i++] = cur;

    while ( i > 0 )
	fwrite_obj_one( ch, items[--i], fp, iNest );

    if ( items != stack_buf )
	free( items );
}



/*
 * Load a char and inventory into a new ch structure.
 */
/*
 * A player who is in the game in any form: playing, link-dead, or past
 * the name prompt with their file already loaded (*logging_in is set for
 * that last one). Visibility plays no part. get_char_world asks can_see,
 * so a stash TAKE from a linked partner who was merely stealthed, or still
 * at the password prompt, loaded a second copy from disk and duplicated
 * whatever it took (2026-10-04).
 */
CHAR_DATA *player_in_game( const char *name, bool *logging_in )
{
    LIST_ITERATOR iter;
    CHAR_DATA *wch;
    DESCRIPTOR_DATA *d;

    if ( logging_in != NULL )
        *logging_in = FALSE;
    if ( name == NULL || name[0] == '\0' )
        return NULL;

    FOR_EACH_CHARACTER( iter, wch )
        if ( !IS_NPC(wch) && !str_cmp( wch->name, name ) )
            return wch;

    for ( d = descriptor_list; d != NULL; d = d->next )
        if ( d->connected != CON_PLAYING && d->character != NULL
        &&   !IS_NPC(d->character) && d->character->name != NULL
        &&   !str_cmp( d->character->name, name ) )
        {
            if ( logging_in != NULL )
                *logging_in = TRUE;
            return d->character;
        }

    return NULL;
}

/*
 * Load a character who is not in the game, to change and save them: the
 * one door for GRANTPSI, UNDENY and the stash's offline paths. A name a
 * player could not have -- anything but 2 to 12 letters -- is refused
 * before it reaches a file path: STASH LINK ../area/area.lst loaded that
 * file as a character and saved a player file over it (2026-10-04). So is
 * anyone in the game in any form (player_in_game), and a missing file
 * frees the character the loader made rather than leaking it. Returns
 * NULL with a reason in *why.
 */
CHAR_DATA *offline_player_load( DESCRIPTOR_DATA *d, const char *name,
                                const char **why )
{
    char proper[MAX_INPUT_LENGTH];
    CHAR_DATA *ch;
    size_t i, len;
    bool found;

    if ( why != NULL )
        *why = "No such character is saved.\n\r";
    if ( name == NULL )
        return NULL;
    len = strlen( name );
    if ( len < 2 || len > 12 )
        return NULL;
    for ( i = 0; i < len; i++ )
        if ( !isalpha( (unsigned char)name[i] ) )
            return NULL;

    toc_strlcpy( proper, capitalize( name ), sizeof(proper) );
    if ( player_in_game( proper, NULL ) != NULL )
    {
        if ( why != NULL )
            *why = "They are in the game right now; try again when they are not.\n\r";
        return NULL;
    }

    /* The caller's descriptor is a stand-in on its stack: registered while
       the loader holds it as the character's desc, forgotten before any
       return -- the loaded character never keeps it (Memory Safeguards). */
    memset( d, 0, sizeof(*d) );
    mem_standin_begin( d, MEMTRACK_KIND_DESC );
    found = load_char_obj( d, proper );
    if ( found && player_file_unreadable( d->character ) )
    {
        if ( why != NULL )
            *why = "Their file could not be read; it is left as it is.\n\r";
        free_char( d->character );
        SET_CHAR_REF( d, character, NULL );
        mem_standin_end( d );
        return NULL;
    }
    if ( !found )
    {
        if ( d->character != NULL )
        {
            free_char( d->character );
            SET_CHAR_REF( d, character, NULL );
        }
        mem_standin_end( d );
        return NULL;
    }

    ch = d->character;
    /* A file with no Room line leaves the copy roomless, and extract_char
       refuses a roomless character ("Extract_char: NULL"): the copy stayed
       in the character list for the life of the process, "in the game" to
       player_in_game. It goes where a login would put it (fuzzing,
       2026-11-12). */
    if ( ch->in_room == NULL )
        ch->in_room = get_room_index( IS_IMMORTAL(ch) ? ROOM_VNUM_CHAT
                                                       : ROOM_VNUM_TEMPLE );
    SET_DESC_REF( ch, desc, NULL );
    mem_standin_end( d );
    register_character( ch );
    d->connected = CON_PLAYING;
    reset_char( ch );
    return ch;
}

/* Whether an object may sit in this wear slot: WEAR's own rules, where
   SECONDARY puts a second weapon in the shield slot. */
static bool load_slot_takes( OBJ_DATA *obj, int slot )
{
    switch ( slot )
    {
    case WEAR_LIGHT:    return obj->item_type == ITEM_LIGHT;
    case WEAR_FINGER_L:
    case WEAR_FINGER_R: return CAN_WEAR( obj, ITEM_WEAR_FINGER );
    case WEAR_NECK_1:
    case WEAR_NECK_2:   return CAN_WEAR( obj, ITEM_WEAR_NECK );
    case WEAR_BODY:     return CAN_WEAR( obj, ITEM_WEAR_BODY );
    case WEAR_HEAD:     return CAN_WEAR( obj, ITEM_WEAR_HEAD );
    case WEAR_LEGS:     return CAN_WEAR( obj, ITEM_WEAR_LEGS );
    case WEAR_FEET:     return CAN_WEAR( obj, ITEM_WEAR_FEET );
    case WEAR_HANDS:    return CAN_WEAR( obj, ITEM_WEAR_HANDS );
    case WEAR_ARMS:     return CAN_WEAR( obj, ITEM_WEAR_ARMS );
    case WEAR_SHIELD:   return CAN_WEAR( obj, ITEM_WEAR_SHIELD )
                            || CAN_WEAR( obj, ITEM_WIELD );
    case WEAR_ABOUT:    return CAN_WEAR( obj, ITEM_WEAR_ABOUT );
    case WEAR_WAIST:    return CAN_WEAR( obj, ITEM_WEAR_WAIST );
    case WEAR_WRIST_L:
    case WEAR_WRIST_R:  return CAN_WEAR( obj, ITEM_WEAR_WRIST );
    case WEAR_WIELD:    return CAN_WEAR( obj, ITEM_WIELD );
    case WEAR_HOLD:     return CAN_WEAR( obj, ITEM_HOLD );
    default:            return false;
    }
}

/*
 * Take off, at load, whatever the character could not put on now.
 *
 * fread_obj restores a saved Wear slot as it finds it, and two October
 * changes alter worn objects underneath it: a retired object comes back as
 * its replacement (Ganon's Blue Ring as the shop's), and the Blue Ring is
 * raised to the level its ward demands. A level 30 logged in wearing two
 * Blue Rings of Hyrule, one of each a level 45 item WEAR would refuse and
 * the pair a unique ring WEAR allows once (audit, 2026-10-22). So: a slot
 * that does not take the object, a second object in one slot, a second of
 * a unique ring, and -- for mortals -- an object above the character's
 * level come back carried.
 *
 * This runs before anything reads the equipment: reset_char rebuilds
 * armour, hitroll, stats and the maxima from what is worn, so taking the
 * object off here is enough for those. Two things are saved rather than
 * rebuilt and are put right by hand, as unequip_char would: the affect
 * bits worn gear grants (AfBy), and -- when reset_char will do its full
 * reset, which takes worn gear back out of the saved maxima -- the hit,
 * mana and move the object added. Nothing is said to anybody: an offline
 * load has no one to say it to. The object stays in the inventory.
 */
/*
 * Nobody comes out of a file dead. A milestone taken "before death" is
 * written inside raw_kill, with the blow already landed: hit points below
 * zero, position DEAD, and the room of the death. A full PRESTORE to one
 * logged Alaric in as a corpse (2026-10-23): ticks heal nobody below
 * STUNNED, and every command, QUIT included, answered "Lie still; you are
 * DEAD." -- for eleven hours, until a skeleton in the room he had died in
 * finished him again. A character read below STUNNED, or with no hit
 * points, stands up at one hit point in the Temple, as a death leaves
 * them.
 */
static void revive_at_load( CHAR_DATA *ch )
{
    ROOM_INDEX_DATA *temple;
    int was_hit;
    int was_room;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    if ( ch->position > POS_STUNNED && ch->hit > 0 )
        return;

    was_hit = ch->hit;
    was_room = ch->in_room != NULL ? ch->in_room->vnum : 0;
    ch->position = POS_STANDING;
    ch->hit = UMAX( 1, ch->hit );
    if ( ( temple = get_room_index( ROOM_VNUM_TEMPLE ) ) != NULL )
        ch->in_room = temple;

    /* Once a login, as unwear_illegal_at_load: the name-prompt copy is
       read again once the password is in. */
    if ( ch->desc == NULL || ch->desc->connected != CON_GET_NAME )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
            "%s was saved dying (%d hp in room %d); stood up in the Temple.",
            ch->name, was_hit, was_room );
        log_string( log_buf );
    }
}

static void unwear_illegal_at_load( CHAR_DATA *ch )
{
    OBJ_DATA *kept[MAX_WEAR];
    OBJ_DATA *obj;
    AFFECT_DATA *paf;
    int removed_primary = 0;
    int removed_secondary = 0;
    int slot;
    bool full_reset;
    bool any = false;
    bool quiet;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;

    /* The copy read at the name prompt is read again once the password
       is in (login_reload_character in comm.c), so only that second
       reading says what it took off: one line per login, not two. */
    quiet = ch->desc != NULL && ch->desc->connected == CON_GET_NAME;

    full_reset = ch->pcdata->perm_hit == 0 || ch->pcdata->perm_mana == 0
              || ch->pcdata->perm_move == 0 || ch->pcdata->last_level == 0;

    for ( slot = 0; slot < MAX_WEAR; slot++ )
        kept[slot] = NULL;

    /* A stashed object is never worn. */
    for ( obj = ch->pcdata->stash; obj != NULL; obj = obj->next_content )
        obj->wear_loc = WEAR_NONE;

    /* Slot by slot, so of two in one place the first is the one kept. */
    for ( slot = -1; slot < MAX_WEAR; slot++ )
    {
        for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
        {
            const char *why = NULL;
            int other;

            if ( obj->wear_loc == WEAR_NONE )
                continue;
            if ( slot == -1 )
            {
                /* Out of range: no slot will ever claim it. */
                if ( obj->wear_loc < 0 || obj->wear_loc >= MAX_WEAR )
                    why = "no such slot";
                else
                    continue;
            }
            else if ( obj->wear_loc != slot )
                continue;
            else if ( kept[slot] != NULL )
                why = "the slot is taken";
            else if ( obj->pIndexData == NULL || !load_slot_takes( obj, slot ) )
                why = "it is not worn there";
            else if ( !IS_IMMORTAL(ch) && obj->level > ch->level )
                why = "it is above their level";
            else if ( IS_UNIQUE_RING_VNUM( obj->pIndexData->vnum )
                 &&   ( other = slot == WEAR_FINGER_L ? WEAR_FINGER_R
                              : slot == WEAR_FINGER_R ? WEAR_FINGER_L : -1 ) >= 0
                 &&   kept[other] != NULL && kept[other]->pIndexData != NULL
                 &&   kept[other]->pIndexData->vnum == obj->pIndexData->vnum )
                why = "only one may be worn";

            if ( why == NULL )
            {
                kept[slot] = obj;
                continue;
            }

            snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                "Load: %s's %s (%d, wear %d) taken off: %s.",
                ch->name, obj->short_descr != NULL ? obj->short_descr : "object",
                obj->pIndexData != NULL ? obj->pIndexData->vnum : 0,
                obj->wear_loc, why );
            if ( !quiet )
                log_string( log_buf );

            if ( obj->pIndexData != NULL )
                for ( paf = obj->pIndexData->affected; paf != NULL; paf = paf->next )
                {
                    removed_primary   |= paf->bitvector;
                    removed_secondary |= paf->bitvector2;
                    if ( full_reset )
                        switch ( paf->location )
                        {
                        case APPLY_HIT: case APPLY_MANA: case APPLY_MOVE:
                            pool_max_adjust( ch, paf->location, -(long long) paf->modifier );
                            break;
                        }
                }
            for ( paf = obj->affected; paf != NULL; paf = paf->next )
            {
                removed_primary   |= paf->bitvector;
                removed_secondary |= paf->bitvector2;
                if ( full_reset )
                    switch ( paf->location )
                    {
                    case APPLY_HIT: case APPLY_MANA: case APPLY_MOVE:
                        pool_max_adjust( ch, paf->location, -(long long) paf->modifier );
                        break;
                    }
            }
            if ( IS_OBJ_STAT(obj, ITEM_ADD_AFFECT) )
            {
                if ( IS_OBJ_STAT2(obj, ITEM2_ADD_INVIS) )
                    removed_primary |= AFF_INVISIBLE;
                if ( IS_OBJ_STAT2(obj, ITEM2_ADD_DETECT_INVIS) )
                    removed_primary |= AFF_DETECT_INVIS;
                if ( IS_OBJ_STAT2(obj, ITEM2_ADD_FLY) )
                    removed_primary |= AFF_FLYING;
            }
            obj->wear_loc = WEAR_NONE;
            any = true;
        }
    }

    if ( !any )
        return;

    /* The bits it granted go, and whatever the race, the spells or the
       gear still worn grants comes back, as unequip_char leaves them. */
    REMOVE_BIT( ch->affected_by,  removed_primary );
    REMOVE_BIT( ch->affected_by2, removed_secondary );
    reapply_innate_affects( ch );
}

/* A copy whose file could not be read (load_char_obj's trap): every
   caller refuses it, and it is never saved. */
bool player_file_unreadable( const CHAR_DATA *ch )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->load_failed;
}

/*
 * The player archive (owner, 2026-11-11: "archive old players for backup
 * purposes, but if a player tries to log in as one, still move it into
 * the active players automatically"). At boot, a character whose file
 * says it was last saved more than PLAYER_ARCHIVE_DAYS ago is moved from
 * player/ to player/archive/; nothing is deleted, and the state sync keeps
 * both folders. Its name stays taken (player_file_presence looks there
 * too). Logging in as it, or anything that loads or rewrites it, moves it
 * back first (player_unarchive, from load_char_obj and the staff commands
 * that write a file); views that only read it read it where it lies
 * (player_file_read_path). TOC_ARCHIVE_DAYS overrides the age for tests.
 */
static bool player_archive_name_ok( const char *name )
{
    size_t i, len;

    if ( name == NULL || ( len = strlen( name ) ) < 2 || len > 12 )
        return false;
    for ( i = 0; i < len; i++ )
        if ( !isalpha( (unsigned char) name[i] ) )
            return false;
    return true;
}

bool player_unarchive( const char *name )
{
    char active[MAX_INPUT_LENGTH];
    char archived[MAX_INPUT_LENGTH];
    char gz[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    struct stat st;

    if ( !player_archive_name_ok( name ) )
        return false;
    snprintf( active, sizeof(active), "%s%s", PLAYER_DIR, capitalize( name ) );
    snprintf( gz, sizeof(gz), "%s%s.gz", PLAYER_DIR, capitalize( name ) );
    snprintf( archived, sizeof(archived), "%s%s", PLAYER_ARCHIVE_DIR, capitalize( name ) );
    if ( stat( active, &st ) == 0 || errno != ENOENT )
        return false;
    if ( stat( gz, &st ) == 0 || errno != ENOENT )
        return false;
    if ( stat( archived, &st ) != 0 || !S_ISREG( st.st_mode ) )
        return false;
    if ( rename( archived, active ) != 0 )
    {
        snprintf( buf, sizeof(buf), "Archive: could not bring %s back to the active players: %s",
                  capitalize( name ), strerror( errno ) );
        log_string( buf );
        return false;
    }
    durable_dir_sync( active );
    durable_dir_sync( archived );
    snprintf( buf, sizeof(buf), "Archive: %s brought back to the active players.",
              capitalize( name ) );
    log_string( buf );
    return true;
}

/* Where a character's file lies, for reading only: the active copy, or
   the archived one if that is all there is. */
const char *player_file_read_path( const char *name, char *out, size_t size )
{
    char archived[MAX_INPUT_LENGTH];
    struct stat st;

    snprintf( out, size, "%s%s", PLAYER_DIR, capitalize( name ) );
    if ( stat( out, &st ) == 0 || !player_archive_name_ok( name ) )
        return out;
    snprintf( archived, sizeof(archived), "%s%s", PLAYER_ARCHIVE_DIR, capitalize( name ) );
    if ( stat( archived, &st ) == 0 )
        snprintf( out, size, "%s", archived );
    return out;
}

/* The newest of the file's LogO (save time) and LastOut, or 0. */
static long player_file_last_seen( const char *path )
{
    FILE *fp;
    char line[512];
    long seen = 0, value;
    int lines = 0;

    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return 0;
    while ( lines++ < 400 && fgets( line, sizeof(line), fp ) != NULL )
    {
        if ( !strncmp( line, "#O", 2 ) || !strncmp( line, "End", 3 ) )
            break;
        if ( ( !strncmp( line, "LogO ", 5 ) || !strncmp( line, "LastOut ", 8 ) )
        &&   sscanf( strchr( line, ' ' ), " %ld", &value ) == 1 && value > seen )
            seen = value;
    }
    fclose( fp );
    return seen;
}

void player_archive_dormant( void )
{
    DIR *dir;
    struct dirent *ent;
    const char *env = getenv( "TOC_ARCHIVE_DAYS" );    /* tests only */
    long days = env != NULL && atol( env ) > 0 ? atol( env ) : PLAYER_ARCHIVE_DAYS;
    long cutoff = (long) current_time - days * 86400L;
    char path[MAX_INPUT_LENGTH];
    char dest[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    struct stat st;
    int moved = 0, failed = 0;

    if ( ( dir = opendir( PLAYER_DIR ) ) == NULL )
        return;
    while ( ( ent = readdir( dir ) ) != NULL )
    {
        long seen;

        /* player_archive_name_ok holds the name to twelve letters; a path
           that would not fit is never moved. */
        if ( !player_archive_name_ok( ent->d_name )
        ||   !isupper( (unsigned char) ent->d_name[0] )
        ||   !toc_path_join( path, sizeof(path), PLAYER_DIR, "", ent->d_name ) )
            continue;
        if ( stat( path, &st ) != 0 || !S_ISREG( st.st_mode ) )
            continue;
        if ( ( seen = player_file_last_seen( path ) ) <= 0 || seen >= cutoff )
            continue;
        if ( moved + failed == 0 && !recovery_ensure_dir( PLAYER_ARCHIVE_DIR ) )
        {
            log_string( "Archive: player/archive/ could not be made; nobody archived." );
            break;
        }
        if ( !toc_path_join( dest, sizeof(dest), PLAYER_ARCHIVE_DIR, "", ent->d_name )
        ||   stat( dest, &st ) == 0 || rename( path, dest ) != 0 )
        {
            failed++;
            continue;
        }
        moved++;
    }
    closedir( dir );
    if ( moved > 0 )
    {
        /* The archive's new entries reach the disk before player/'s
           removals do: the other order left a window where a crash kept
           neither name. durable_dir_sync flushes the directory a path is
           in, so each is named by a "." inside it: given the directory
           itself, it flushed the one above (review, Dec 4, 2026). */
        durable_dir_sync( PLAYER_ARCHIVE_DIR "." );
        durable_dir_sync( PLAYER_DIR "." );
    }
    if ( moved + failed > 0 )
    {
        snprintf( buf, sizeof(buf),
                  "Archive: %d character%s not seen in %ld days moved to player/archive/%s.",
                  moved, moved == 1 ? "" : "s", days,
                  failed > 0 ? " (some could not be moved and stay active)" : "" );
        log_string( buf );
    }
}


/*
 * Character serials (review of d19b0e92, 2026-11-12). A file's Id is
 * number_range( 0, 65535 ) with nothing making it unique, and a
 * guardian's striker list took it for one: a bystander sharing the
 * fighter's Id, standing idle in the room, was handed the guardian's key.
 * The Id stays as it is -- quest objects are bound to it on disk -- and
 * every character also gets a serial, saved as Serial: PLAYER_SERIAL_FIRST
 * to PLAYER_SERIAL_LAST (number_range's reach), so it can never be read for
 * an old Id, and checked against every
 * file in player/ and player/archive/ (read once, at boot or at the first
 * need) and every serial given since. A new character's Id is chosen the
 * same way, so collisions stop growing. A serial two files hold -- a file
 * copied by hand -- stays with the name the index first read it under, and
 * the other character is given a new one at their next login.
 */
typedef struct
{
    char name[16];
    int  id;
    int  serial;
} SERIAL_ENTRY;

static SERIAL_ENTRY *serial_index = NULL;
static int serial_index_n = 0;
static int serial_index_cap = 0;
static bool serial_index_built = false;

static SERIAL_ENTRY *serial_entry( const char *name, bool make )
{
    int i;

    for ( i = 0; i < serial_index_n; i++ )
        if ( !str_cmp( serial_index[i].name, name ) )
            return &serial_index[i];
    if ( !make )
        return NULL;
    if ( serial_index_n >= serial_index_cap )
    {
        int cap = serial_index_cap > 0 ? serial_index_cap * 2 : 256;
        SERIAL_ENTRY *grown = realloc( serial_index, (size_t) cap * sizeof(*grown) );

        if ( grown == NULL )
            return NULL;
        serial_index = grown;
        serial_index_cap = cap;
    }
    memset( &serial_index[serial_index_n], 0, sizeof(serial_index[0]) );
    toc_strlcpy( serial_index[serial_index_n].name, capitalize( name ),
                 sizeof(serial_index[0].name) );
    serial_index[serial_index_n].id = -1;
    return &serial_index[serial_index_n++];
}

/* Whether anybody but `name` holds this serial (or, with ids, this Id). */
static bool serial_held_by_other( int value, bool ids, const char *name )
{
    int i;

    for ( i = 0; i < serial_index_n; i++ )
        if ( ( ids ? serial_index[i].id : serial_index[i].serial ) == value
        &&   str_cmp( serial_index[i].name, name ) )
            return true;
    return false;
}

/* The player section's Id and Serial, read as text: nothing here may stop
   the game, whatever a file holds. */
static void serial_index_read( const char *path, const char *name )
{
    FILE *fp;
    char line[256];
    int lines = 0, id = -1, serial = 0;
    long value;
    SERIAL_ENTRY *entry;

    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return;
    while ( lines++ < 2000 && fgets( line, sizeof(line), fp ) != NULL )
    {
        if ( !strncmp( line, "End", 3 ) || !strncmp( line, "#O", 2 ) )
            break;
        if ( !strncmp( line, "Id ", 3 ) && sscanf( line + 3, " %ld", &value ) == 1
        &&   value >= 0 && value <= INT_MAX )
            id = (int) value;
        else if ( !strncmp( line, "Serial ", 7 ) && sscanf( line + 7, " %ld", &value ) == 1
             &&   value >= PLAYER_SERIAL_FIRST && value <= PLAYER_SERIAL_LAST )
            serial = (int) value;
    }
    fclose( fp );
    /* The active file is read first; an archived copy of the same name
       adds nothing. A serial another name already holds is not taken. */
    if ( serial_entry( name, false ) != NULL || ( entry = serial_entry( name, true ) ) == NULL )
        return;
    entry->id = id;
    if ( serial > 0 && !serial_held_by_other( serial, false, name ) )
        entry->serial = serial;
}

static void serial_index_scan( const char *dirname )
{
    DIR *dir;
    struct dirent *ent;
    char path[MAX_INPUT_LENGTH];
    struct stat st;

    if ( ( dir = opendir( dirname ) ) == NULL )
        return;
    while ( ( ent = readdir( dir ) ) != NULL )
    {
        if ( !player_archive_name_ok( ent->d_name )
        ||   !isupper( (unsigned char) ent->d_name[0] )
        ||   !toc_path_join( path, sizeof(path), dirname, "", ent->d_name ) )
            continue;
        if ( stat( path, &st ) != 0 || !S_ISREG( st.st_mode ) )
            continue;
        serial_index_read( path, ent->d_name );
    }
    closedir( dir );
}

void player_serial_boot( void )
{
    char buf[MAX_STRING_LENGTH];
    int i, serials = 0;

    if ( serial_index_built )
        return;
    serial_index_built = true;
    serial_index_scan( PLAYER_DIR );
    serial_index_scan( PLAYER_ARCHIVE_DIR );
    for ( i = 0; i < serial_index_n; i++ )
        if ( serial_index[i].serial > 0 )
            serials++;
    snprintf( buf, sizeof(buf), "Serials: %d character file%s read, %d with a serial.",
              serial_index_n, serial_index_n == 1 ? "" : "s", serials );
    log_string( buf );
}

/* A value from [lo, hi] nobody else holds: random first, then a walk. */
static int serial_free_value( int lo, int hi, bool ids, const char *name )
{
    int tries, value;

    for ( tries = 0; tries < 200; tries++ )
    {
        value = number_range( lo, hi );
        if ( !serial_held_by_other( value, ids, name ) )
            return value;
    }
    for ( value = lo; ; value++ )
    {
        if ( !serial_held_by_other( value, ids, name ) )
            return value;
        if ( value >= hi )
            break;
    }
    return number_range( lo, hi );     /* every one taken: cannot happen */
}

static int serial_assign( CHAR_DATA *ch, bool fresh )
{
    SERIAL_ENTRY *entry;
    int serial = 0;

    player_serial_boot( );
    entry = serial_entry( ch->name, true );
    /* The serial this name's file held at boot -- a restore of a copy
       from before serials gives it back -- unless this is a new
       character who took a name somebody had before. */
    if ( !fresh && entry != NULL && entry->serial > 0
    &&   !serial_held_by_other( entry->serial, false, ch->name ) )
        serial = entry->serial;
    if ( serial <= 0 )
        serial = serial_free_value( PLAYER_SERIAL_FIRST, PLAYER_SERIAL_LAST, false, ch->name );
    if ( entry != NULL )
    {
        entry->serial = serial;
        entry->id = ch->pcdata->id;
    }
    ch->pcdata->serial = serial;
    return serial;
}

/* RENAME: the index's row follows the character to its new name. */
void player_serial_rename( const char *old_name, const char *new_name )
{
    SERIAL_ENTRY *entry, *taken;

    if ( old_name == NULL || new_name == NULL || ( entry = serial_entry( old_name, false ) ) == NULL )
        return;
    /* A row the new name had (a deleted character's) is forgotten. */
    if ( ( taken = serial_entry( new_name, false ) ) != NULL && taken != entry )
    {
        taken->serial = 0;
        taken->id = -1;
        taken->name[0] = '\0';
    }
    toc_strlcpy( entry->name, capitalize( new_name ), sizeof(entry->name) );
}

/* What anything comparing characters asks; 0 for a mobile. */
int player_serial( CHAR_DATA *ch )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ch->name == NULL )
        return 0;
    if ( ch->pcdata->serial < PLAYER_SERIAL_FIRST || ch->pcdata->serial > PLAYER_SERIAL_LAST )
        serial_assign( ch, false );
    return ch->pcdata->serial;
}

/*
 * From the nanny, once the character is in the game: a new character's
 * Id is one no other file holds, and anybody without a serial of their
 * own -- none yet, or one another file holds -- is given one. True when
 * something changed, for the caller to save.
 */
bool player_identity_login( CHAR_DATA *ch, bool new_character )
{
    SERIAL_ENTRY *entry;
    char buf[MAX_STRING_LENGTH];
    int before;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ch->name == NULL )
        return false;
    player_serial_boot( );
    before = ch->pcdata->serial;
    if ( new_character )
    {
        ch->pcdata->id = serial_free_value( 0, 65535, true, ch->name );
        serial_assign( ch, true );
        return true;
    }
    if ( before >= PLAYER_SERIAL_FIRST && before <= PLAYER_SERIAL_LAST
    &&   !serial_held_by_other( before, false, ch->name ) )
    {
        if ( ( entry = serial_entry( ch->name, true ) ) != NULL )
        {
            entry->serial = before;
            entry->id = ch->pcdata->id;
        }
        return false;
    }
    serial_assign( ch, false );
    if ( before > 0 )
    {
        snprintf( buf, sizeof(buf), "Serials: %s's serial %d is another file's; given %d.",
                  ch->name, before, ch->pcdata->serial );
        log_string( buf );
    }
    return true;
}


/*
 * Whether a character's file is there (review, 2026-11-09). A failed
 * open is not absence: a file that could not be read -- its permissions,
 * an I/O error, a symlink loop -- was taken for a new name, and creating
 * that character saved over it. Only stat's ENOENT, for the file and
 * for a compressed copy beside it, is absence; anything else stat cannot
 * answer is PLAYER_FILE_UNKNOWN, which every caller treats as taken.
 */
int player_file_presence( const char *name )
{
    static const char *const suffix[2] = { "", ".gz" };
    char path[MAX_INPUT_LENGTH];
    struct stat st;
    int result = PLAYER_FILE_ABSENT;
    int i;

    if ( name == NULL || name[0] == '\0' )
        return PLAYER_FILE_UNKNOWN;
    for ( i = 0; i < 2; i++ )
    {
        snprintf( path, sizeof(path), "%s%s%s", PLAYER_DIR, capitalize( name ), suffix[i] );
        if ( stat( path, &st ) == 0 )
            return PLAYER_FILE_PRESENT;
        if ( errno != ENOENT )
            result = PLAYER_FILE_UNKNOWN;
    }
    /* An archived character's name is taken too. */
    if ( result == PLAYER_FILE_ABSENT && player_archive_name_ok( name ) )
    {
        snprintf( path, sizeof(path), "%s%s", PLAYER_ARCHIVE_DIR, capitalize( name ) );
        if ( stat( path, &st ) == 0 )
            return PLAYER_FILE_PRESENT;
        if ( errno != ENOENT )
            result = PLAYER_FILE_UNKNOWN;
    }
    return result;
}

#if defined(unix)
/* A compressed copy is opened only where there is no plain file: gzip -f
   used to put an older .gz over the file the game saves. One that does
   not decompress leaves the name refused, never new. */
static void player_file_decompress( const char *name )
{
    char plain[MAX_INPUT_LENGTH];
    char gz[MAX_INPUT_LENGTH];
    char cmd[MAX_INPUT_LENGTH * 2];
    struct stat st;

    snprintf( plain, sizeof(plain), "%s%s", PLAYER_DIR, capitalize( name ) );
    snprintf( gz, sizeof(gz), "%s%s.gz", PLAYER_DIR, capitalize( name ) );
    if ( stat( plain, &st ) == 0 || errno != ENOENT || stat( gz, &st ) != 0 )
        return;
    snprintf( cmd, sizeof(cmd), "gzip -dq %s", gz );
    if ( system( cmd ) != 0 )
        bug( "load_char_obj: a compressed player file did not decompress.", 0 );
}
#endif

/*
 * The object fread_obj is part way through. create_object registers it in
 * the world before its record is read, and a malformed value jumps out of
 * the record (fread_malformed) past the end that would have given it to
 * the character -- so it stayed in the object list, owned by nobody, at
 * every refused attempt (review, 2026-11-09). load_char_obj releases it.
 */
static OBJ_DATA *fread_obj_unfinished = NULL;
static bool fread_obj_unfinished_registered = false;
/* The prototype whose count create_object raised for it, kept apart from
   obj->pIndexData: a second Vnum key in the record rewrote that field, so
   the release decremented the wrong prototype, or read a NULL one and
   took the game down (review, 2026-11-09). */
static OBJ_INDEX_DATA *fread_obj_unfinished_index = NULL;

/* Why a player file was refused from inside fread_obj (load_char_obj's
   trap, jumped to with 2). */
static const char *fread_obj_refused_why = NULL;

/*
 * A record of a known object that cannot be the object it says: an End
 * with no Nest, a second Vnum. While load_char_obj reads a player file
 * the whole character is refused, as for a malformed value -- dropping
 * the object let the next save write the character without it (review,
 * 2026-11-09). Other readers (a snapshot read aside, a corpse) have no
 * trap; for them the answer is false and the caller keeps its old
 * behaviour.
 */
static bool fread_obj_refuse( const char *why )
{
    if ( fread_player_trap == NULL )
        return false;
    bug( "Fread_obj: a damaged object record; the player file is refused.", 0 );
    fread_obj_refused_why = why;
    longjmp( *fread_player_trap, 2 );
    return true;   /* not reached */
}

/* Whether putting obj into parent would make obj hold itself: parent is
   obj, or obj is somewhere above parent. The walk is bounded, so a chain
   already looped (which this is here to prevent) is a cycle too. */
static bool fread_obj_nest_cycles( const OBJ_DATA *obj, const OBJ_DATA *parent )
{
    int depth = 0;

    for ( ; parent != NULL; parent = parent->in_obj )
        if ( parent == obj || ++depth > MAX_NEST )
            return true;
    return false;
}

static void fread_obj_release_unfinished( void )
{
    OBJ_DATA *obj = fread_obj_unfinished;
    AFFECT_DATA *paf;
    AFFECT_DATA *paf_next;
    EXTRA_DESCR_DATA *ed;
    EXTRA_DESCR_DATA *ed_next;
    int iSlot;

    fread_obj_unfinished = NULL;
    if ( obj == NULL )
        return;
    for ( iSlot = 0; iSlot < MAX_NEST; iSlot++ )
        if ( rgObjNest[iSlot] == obj )
            rgObjNest[iSlot] = NULL;

    /* A trap's mobile, loaded into it by the Trap key. */
    captive_dispose( obj );

    /* Nothing was put inside it, nor was it given to anybody: only its
       own allocations and, for one create_object made, its place in the
       world and its prototype's count. No max-load count moved, and a
       relic is not respawned -- the file still holds it. */
    if ( fread_obj_unfinished_registered )
    {
        unregister_object( obj );
        if ( fread_obj_unfinished_index != NULL )
            --fread_obj_unfinished_index->count;
    }
    fread_obj_unfinished_registered = false;
    fread_obj_unfinished_index = NULL;
    for ( paf = obj->affected; paf != NULL; paf = paf_next )
    {
        paf_next  = paf->next;
        paf->next = NULL;
        free_affect( paf );
    }
    obj->affected = NULL;
    for ( ed = obj->extra_descr; ed != NULL; ed = ed_next )
    {
        ed_next = ed->next;
        extra_descr_release( ed );
    }
    obj->extra_descr = NULL;
    free_string( obj->name );
    free_string( obj->description );
    free_string( obj->short_descr );
    free_string( obj->owner );
    free_string( obj->action_to_char );
    free_string( obj->action_to_room );
    obj_data_release( obj );
}

bool load_char_obj( DESCRIPTOR_DATA *d, char *name )
{
    static PC_DATA pcdata_zero;
    char strsave[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *ch;
    FILE *fp;
    bool found;
    volatile bool unreadable = false;
    volatile bool completed = false;
    const char *volatile why = NULL;
    int presence;
    int stat;
    int i;

    snprintf(buf, sizeof(buf), "Loading %s's playerfile", name);
    log_string(buf);

    ch				= char_data_new( );
    clear_char( ch );

    ch->pcdata			= alloc_mem( sizeof(*ch->pcdata) );
    *ch->pcdata				= pcdata_zero;
    /* Every colour category starts unset (-1), so one the file has no
       Color line for -- a category added since it was saved, as better
       and worse were on 2026-11-24 -- takes its default from
       color_update_defaults() below rather than slot 0, grey. */
    {
        int col;

        for ( col = 0; col_table[col].name != NULL; col++ )
            ch->pcdata->col_table[col_table[col].num] = -1;
    }

    SET_CHAR_REF( d, character, ch );
    SET_DESC_REF( ch, desc, d );
    ch->name				= str_dup( name );
    ch->pcdata->id			= number_range( 0, 65535 );
    ch->version				= 0;
    ch->race				= (sh_int)(race_lookup("human"));
    ch->affected_by			= 0;
    ch->affected_by2			= 0;
    /* PLR_DAMAGE_NUMBERS is deliberately absent: a new player should not
       have to work out how to switch off a combat log full of figures they
       never asked for. `damagenumbers' turns them on. */
    ch->act				= PLR_NOSUMMON
					| PLR_AUTOASSIST | PLR_AUTOEXIT
					| PLR_AUTOLOOT   | PLR_AUTOSAC
					| PLR_AUTOGOLD   | PLR_AUTOSPLIT;
    ch->comm				= COMM_COMBINE
					| COMM_PROMPT;
    ch->invis_level			= 0;
    ch->cloak_level			= 0;
    ch->practice			= 0;
    ch->train				= 0;
    ch->hitroll				= 0;
    ch->damroll				= 0;
    ch->trust				= 0;
    ch->wimpy			 	= 0;
    ch->saving_throw			= 0;
    ch->pcdata->points			= 0;
    ch->were_shape.name                 = NULL;
    ch->pcdata->confirm_delete		= false;
    ch->pcdata->confirm_pkill		= false;
    ch->pcdata->guild			= GUILD_NONE;
    ch->pcdata->psionic                 = 0;
    ch->pcdata->psionic_grant_pending   = PSI_GRANT_NONE;
    ch->pcdata->castle			= 0;
    ch->pcdata->bank			= 0;
    ch->pcdata->bank_interest_time	= 0;
    ch->pcdata->bank_interest_total	= 0;
    ch->pcdata->dcount			= 0;
    ch->pcdata->pkills_received         = 0;
    ch->pcdata->pkills_given            = 0;
    ch->pcdata->afk_msg                 = NULL;
    ch->pcdata->session_logon           = 0;
    ch->pcdata->session_start_exp       = 0;
    ch->pcdata->session_start_level     = 0;
    ch->pcdata->snap_4h_done            = FALSE;
    ch->pcdata->session_kills           = 0;
    ch->pcdata->session_pk_kills        = 0;
    ch->pcdata->session_deaths          = 0;
    ch->pcdata->session_quests          = 0;
    ch->pcdata->last_logout             = 0;
    ch->pcdata->rest_xp                 = 0;
    ch->pcdata->rest_eligible           = FALSE;
    ch->pcdata->daily_points            = 0;
    ch->pcdata->daily_day               = 0;
    ch->pcdata->daily_done              = 0;
    ch->pcdata->daily_streak            = 0;
    ch->pcdata->daily_last_full         = 0;
    ch->pcdata->daily_wait_until        = 0;
    ch->pcdata->align_deed_at           = 0;
    ch->pcdata->last_session_login      = 0;
    ch->pcdata->last_session_dur        = 0;
    ch->pcdata->last_session_exp_gain   = 0;
    ch->pcdata->last_session_lvl_gain   = 0;
    ch->pcdata->last_session_kills      = 0;
    ch->pcdata->last_session_pk_kills   = 0;
    ch->pcdata->last_session_deaths     = 0;
    ch->pcdata->last_session_quests     = 0;
    ch->pcdata->pwd			= str_dup( "" );
    ch->pcdata->bamfin			= str_dup( "" );
    ch->pcdata->bamfout			= str_dup( "" );
    ch->pcdata->trans                   = str_dup( "" );
    ch->pcdata->arrive			= str_dup( "" );
    ch->pcdata->depart			= str_dup( "" );
    ch->pcdata->title			= str_dup( "" );
    ch->pcdata->psionic_grant_spec      = str_dup( "" );
    ch->pcdata->psionic_known           = str_dup( "" );
    ch->pcdata->changes_seen            = str_dup( "" );
    ch->pcdata->fixes_done              = str_dup( "" );
    ch->pcdata->black_market_stock      = 0;
    ch->pcdata->black_market_bought     = str_dup( "" );
    {
	int iWear;

	for ( iWear = 0; iWear < MAX_WEAR; iWear++ )
	    ch->pcdata->mirror_worn[iWear] = 0;
    }
    ch->pcdata->mirror_of[0]            = '\0';
    ch->pcdata->stash                   = NULL;
    ch->pcdata->stash_max               = STASH_SLOTS_START;
    ch->pcdata->no_oracle               = 0;
    ch->pcdata->stash_links             = str_dup( "" );
    ch->pcdata->ignore                  = str_dup( "" );
    ch->pcdata->stash_offers            = str_dup( "" );
    ch->pcdata->stash_blocks            = str_dup( "" );
    {
	int iKind;

	for ( iKind = 0; iKind < REPORT_KINDS; iKind++ )
	    ch->pcdata->reports_seen[iKind] = 0;
    }
    ch->pcdata->recall_vnum             = 0;
    ch->pcdata->recall_set_at           = 0;
    ch->pcdata->title_custom            = false;
    ch->pcdata->list_remorts            = str_dup( "" );
    ch->pcdata->num_remorts             = 0;
    for (stat =0; stat < MAX_STATS; stat++)
	ch->perm_stat[stat]		= 13;
    /* Luck came later (2026-12-03): a file without it loads neutral. */
    ch->perm_stat[STAT_LCK]		= LUCK_NEUTRAL;
    ch->pcdata->perm_hit		= 0;
    ch->pcdata->perm_mana		= 0;
    ch->pcdata->perm_move		= 0;
    ch->pcdata->true_sex		= 0;
    ch->pcdata->last_level		= 0;
    ch->pcdata->condition[COND_THIRST]	= 48;
    ch->pcdata->condition[COND_FULL]	= 48;
    ch->pcdata->has_saved		= false;
    ch->pcdata->confirm_unsaved_quit	= false;
    ch->pcdata->color		= true;

    for (i=0; i<MAX_ALIASES; i++)
    {
	ch->pcdata->alias[i].first = NULL;
	ch->pcdata->alias[i].second = NULL;
    }

    found = false;
    reserve_release();

    /* Only proven absence is a new character (review, 2026-11-09): a file
       that is there and cannot be opened, or one whose presence cannot be
       checked, is refused like one that cannot be parsed, and left as it
       is -- never taken for a free name and saved over. */
    player_unarchive( name );          /* a returning player is active again */
    presence = player_file_presence( name );
    if ( presence == PLAYER_FILE_UNKNOWN )
    {
        found = true;
        unreadable = true;
        why = "could not be checked";
    }

    #if defined(unix)
    /* A compressed copy is opened only where there is no plain file: gzip
       -f used to put an older .gz over the file the game saves. One that
       does not decompress leaves the name refused below, never new. */
    if ( presence == PLAYER_FILE_PRESENT )
        player_file_decompress( name );
    #endif

    snprintf(strsave, sizeof(strsave), "%s%s", PLAYER_DIR, capitalize( name ) );
    fp = NULL;
    if ( !unreadable )
    {
        char fault[MAX_INPUT_LENGTH];
        int open_errno;

        snprintf( fault, sizeof(fault), "player-open-%s", capitalize( name ) );
        if ( presence == PLAYER_FILE_PRESENT && recovery_fault( fault ) )
        {
            fp = NULL;
            open_errno = EACCES;
        }
        else
        {
            fp = fopen( strsave, "r" );
            open_errno = errno;
        }
        if ( fp == NULL
        &&   !( open_errno == ENOENT && player_file_presence( name ) == PLAYER_FILE_ABSENT ) )
        {
            found = true;
            unreadable = true;
            why = "could not be opened";
        }
    }

    if ( fp != NULL )
    {
	int iNest;
	jmp_buf trap;
	char fault[MAX_INPUT_LENGTH];
	volatile bool seen_player = false;

	for ( iNest = 0; iNest < MAX_NEST; iNest++ )
	    rgObjNest[iNest] = NULL;
	fread_to_stash = false;
	fread_obj_unfinished = NULL;

	found = true;
	/* A malformed number abandons this file, not the game (db.c,
	   fread_malformed): the reader jumps back here. */
	fread_obj_refused_why = NULL;
	if ( setjmp( trap ) != 0 )
	{
	    unreadable = true;
	    why = fread_obj_refused_why != NULL ? fread_obj_refused_why
	                                        : "has a malformed value";
	    goto read_done;
	}
	fread_player_trap = &trap;
	for ( ; ; )
	{
	    char letter;
	    char *word;

	    letter = fread_letter( fp );
	    if ( letter == '*' )
	    {
		fread_to_eol( fp );
		continue;
	    }

	    /* The file is the character only when it is all there: every
	       record begins with a marker the loader knows, and it ends
	       with #END, which every save writes last. A file cut short or
	       damaged was taken whole as far as it went, and the next save
	       wrote the shorter character over it (review, 2026-11-09). */
	    if ( letter != '#' )
	    {
		bug( "Load_char_obj: # not found.", 0 );
		why = feof( fp ) ? "ends before its #END" : "has a record that does not begin with #";
		break;
	    }

	    word = fread_word( fp );
	    /* One player record a file, as one pet: every save writes one.
	       A second read the character again over the first, and its
	       aliases took the first's slots without freeing them (fuzzing,
	       2026-11-12). */
	    if ( !str_cmp( word, "PLAYER" ) && seen_player )
	    {
		bug( "Load_char_obj: a second player record.", 0 );
		why = "has two player records";
		break;
	    }
	    if      ( !str_cmp( word, "PLAYER" ) ) { seen_player = true; fread_char ( ch, fp ); }
	    else if ( !str_cmp( word, "OBJECT" ) ) fread_obj  ( ch, fp );
	    else if ( !str_cmp( word, "O"      ) ) fread_obj  ( ch, fp );
	    else if ( !str_cmp( word, "PET"    ) ) fread_pet  ( ch, fp );
	    else if ( !str_cmp( word, "STASH"  ) ) fread_to_stash = true;
	    else if ( !str_cmp( word, "END"    ) ) { completed = true; break; }
	    else
	    {
		bug( "Load_char_obj: bad section.", 0 );
		why = "has an unknown section";
		break;
	    }
	}
read_done:
	fread_player_trap = NULL;
	/* An object part way through its record when reading stopped. */
	fread_obj_release_unfinished();
	if ( !unreadable )
	{
	    snprintf( fault, sizeof(fault), "player-read-%s", capitalize( name ) );
	    if ( ferror( fp ) || recovery_fault( fault ) )
		why = "could not be read to the end";
	    else if ( why == NULL && !completed )
		why = "ends before its #END";
	    if ( why != NULL )
		unreadable = true;
	}
	if ( fclose( fp ) != 0 && !unreadable )
	{
	    unreadable = true;
	    why = "could not be closed";
	}
    }

    fpReserve = fopen( NULL_FILE, "r" );

    /* The values the class, race and guild tables are indexed by. The
       game never writes one outside them (SET refuses a race no player
       may be), so one here is a damaged file -- and was read past the end
       of class_table and pc_race_table from the first stat asked for --
       freeing the copy, too, which takes off its worn things (fuzzing,
       2026-11-12). The character is refused, and the copy, which nothing
       will ever save, is given values the tables hold so it can be freed
       -- whatever else refused it. */
    if ( found )
    {
        const char *bad = NULL;

        if ( ch->class < 0 || ch->class >= MAX_CLASS )
        {
            bad = "names a class the game does not have";
            ch->class = 0;
        }
        if ( ch->race < 0 || ch->race >= MAX_PC_RACE )
        {
            bad = "names a race no player may be";
            ch->race = (sh_int) race_lookup( "human" );
        }
        if ( ch->pcdata->guild != GUILD_NONE
          && ( ch->pcdata->guild < 0 || ch->pcdata->guild >= MAX_GUILD ) )
        {
            bad = "names a guild the game does not have";
            ch->pcdata->guild = GUILD_NONE;
        }
        /* A remort is a level: no character has more than there are
           levels, and reset_char's 200 a remort overflowed an int on a
           count of a few million. */
        if ( ch->pcdata->num_remorts < 0 || ch->pcdata->num_remorts > MAX_LEVEL )
        {
            bad = "has a remort count no character can have";
            ch->pcdata->num_remorts = 0;
        }
        if ( bad != NULL && !unreadable )
        {
            unreadable = true;
            why = bad;
        }
    }

    /* Unreadable: whatever was read stays with the copy for free_char to
       release, nothing below runs on it, and every caller refuses it
       (player_file_unreadable); save_char_obj never writes it. */
    if ( unreadable )
    {
        ch->pcdata->load_failed = true;
        fread_to_stash = false;
        snprintf( buf, sizeof(buf),
                  "Load_char_obj: %s's file %s; it is left as it"
                  " is and the character refused.", name, why != NULL ? why : "could not be read" );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
        append_file( ch, BUG_FILE, buf );
        return true;
    }


    /* initialize race */
    if (found)
    {
        if (ch->race == 0)
            ch->race = (sh_int)(race_lookup("human"));

	ch->size = pc_race_table[ch->race].size;
	ch->dam_type = 17; /*punch */

	for (i = 0; i < 5; i++)
	{
	    if (pc_race_table[ch->race].skills[i] == NULL)
		break;
	    group_add(ch,pc_race_table[ch->race].skills[i],false);
	}
	ch->affected_by = (int)(ch->affected_by|race_table[ch->race].aff);
	ch->imm_flags	= ch->imm_flags | race_table[ch->race].imm;
	ch->res_flags	= ch->res_flags | race_table[ch->race].res;
	ch->vuln_flags	= ch->vuln_flags | race_table[ch->race].vuln;
	ch->form	= race_table[ch->race].form;
	ch->parts	= race_table[ch->race].parts;
    }


    /* RT initialize skills */

    if (found && ch->version < 2)  /* need to add the new skills */
    {
        group_add(ch,"rom basics",false);
        group_add(ch,class_table[ch->class].base_group,false);
        group_add(ch,class_table[ch->class].default_group,true);
        ch->pcdata->learned[gsn_recall] = 50;
    }

    if (found && !ch->pcdata->has_saved)
        ch->pcdata->has_saved = true;

    if (!found)
        ch->pcdata->color = true;

    /* fread_string() can return NULL on a truncated player file (EOF mid-string).
     * The KEY() macro stores that NULL directly; guard ALL string fields here so
     * no code elsewhere has to handle unexpected NULL character strings. */
    if ( ch->name                          == NULL ) ch->name                          = str_dup( "" );
    if ( ch->short_descr                   == NULL ) ch->short_descr                   = str_dup( "" );
    if ( ch->long_descr                    == NULL ) ch->long_descr                    = str_dup( "" );
    if ( ch->description                   == NULL ) ch->description                   = str_dup( "" );
    if ( ch->rreply                        == NULL ) ch->rreply                        = str_dup( "" );
    if ( ch->prompt                        == NULL ) ch->prompt                        = str_dup( "" );
    if ( ch->pcdata->pwd                   == NULL ) ch->pcdata->pwd                   = str_dup( "" );
    if ( ch->pcdata->bamfin                == NULL ) ch->pcdata->bamfin                = str_dup( "" );
    if ( ch->pcdata->bamfout               == NULL ) ch->pcdata->bamfout               = str_dup( "" );
    if ( ch->pcdata->trans                 == NULL ) ch->pcdata->trans                 = str_dup( "" );
    if ( ch->pcdata->arrive                == NULL ) ch->pcdata->arrive                = str_dup( "" );
    if ( ch->pcdata->depart                == NULL ) ch->pcdata->depart                = str_dup( "" );
    if ( ch->pcdata->title                 == NULL ) ch->pcdata->title                 = str_dup( "" );
    if ( ch->pcdata->psionic_grant_spec    == NULL ) ch->pcdata->psionic_grant_spec    = str_dup( "" );
    if ( ch->pcdata->psionic_known         == NULL ) ch->pcdata->psionic_known         = str_dup( "" );
    if ( ch->pcdata->changes_seen          == NULL ) ch->pcdata->changes_seen          = str_dup( "" );
    if ( ch->pcdata->fixes_done            == NULL ) ch->pcdata->fixes_done            = str_dup( "" );
    if ( ch->pcdata->black_market_bought   == NULL ) ch->pcdata->black_market_bought   = str_dup( "" );
    if ( ch->pcdata->list_remorts          == NULL ) ch->pcdata->list_remorts          = str_dup( "" );

    /* Nothing comes back worn that could not be put on now. */
    if ( found )
        unwear_illegal_at_load( ch );

    /* Nor does anybody come back dead. */
    if ( found )
        revive_at_load( ch );

    /* Nor held with no hamstring to hold them: round affects are never
       saved, and files from before affect_bits_for_save kept the bit
       (abilities_round.c). */
    if ( found )
    {
        hold_repair_at_load( ch );
        if ( ch->pet != NULL )
            hold_repair_at_load( ch->pet );
    }

    /* A sentence from before JailInfo, or none (jail.c). */
    if ( found )
        jail_load_fixup( ch );
    /* Immunities: imm_flags is never saved, and the loader linked the
       saved affects and worn objects without applying them, so every
       source gives its immunity again here (handler.c; review,
       2026-11-22: an iron skin and the Hero Quest came back immune to
       nothing). A pet's affects were linked the same way. */
    if ( found )
    {
        immunity_rebuild( ch );
        if ( ch->pet != NULL )
            immunity_rebuild( ch->pet );
    }
    /* And tutorial bits this build has no step or station for. */
    if ( found )
        tutorial_load_fixup( ch );

    /* Nobody comes back riding. A mount is written with its saddle
       (fwrite_pet) but never as ridden, so the rider enters dismounted
       with the horse saddled beside them, and RIDE -- which lets anybody
       mount their own pet -- puts them back on it. Cleared here, before
       anything at login asks (jail_login's release moves a rider and
       their mount), not only at the end of the login. */
    if ( ch->pcdata->mounted && ( ch->pet == NULL || !ch->pet->ridden ) )
        ch->pcdata->mounted = false;

    /* A warning from before WarnLog: WARN always set LOG then, so a LOG
       standing beside it is taken for the warning's (the old rule). */
    if ( found && IS_SET(ch->act, PLR_WARNED) && !ch->pcdata->warn_log_read )
        ch->pcdata->warn_log = IS_SET(ch->act, PLR_LOG) ? true : false;

    /* Powers learned before the list existed still count towards it.
       Silent, so it may run on any load. Everything that speaks -- the
       powers handed back, the remort top-up, a pending grant -- is
       psionic_login(), at the moment the player enters the game: from
       here it wrote to the blank descriptor an offline load (GRANTPSI,
       UNDENY, STASH LINK) uses, and crashed, and before that it told
       whoever typed the name at the login prompt (2026-10-04). */
    psionic_sync_known( ch );

    /* Each LEGACY pick's past class, from ListRemorts (legacy.c): the
       level and rating it is practised and used at. */
    legacy_refresh( ch );
    /* The launch grant's releases had, squared with AbilVer (abilities.c). */
    abilities_release_load( ch );

    /* Shadowmeld used to be a flat check against the remort count rather
     * than a skill. Anyone who earned it that way is given the skill, so
     * the gift does not quietly disappear the day it became one. */
    if ( ch->pcdata->num_remorts >= REMORTS_FOR_SHADOWMELD
    &&   gsn_shadowmeld > 0
    &&   ch->pcdata->learned[gsn_shadowmeld] == 0 )
        ch->pcdata->learned[gsn_shadowmeld] = SHADOWMELD_GRANTED_AT;

    /* Nobody stays cursed by a mechanic that no longer runs. */
    if ( !LYCANTHROPY_ENABLED && ch->were_shape.name != NULL )
    {
        ch->were_shape.name      = NULL;
        ch->were_shape.were_type = 0;
        ch->were_shape.mob_vnum  = 0;
    }

    /* Characters who were W/W before the skill existed have it now. */
    grant_heros_grip( ch );

    /*
     * Anything the character's class, guild or race owes them that they
     * do not have. Each grant used to happen in exactly one place and
     * was never revisited, so a character who missed one -- everybody
     * who remorted into a guild, for instance -- stayed short of it for
     * good. This fills gaps only.
     *
     * Only for a character that was found. A new one has no class yet --
     * class 0, which is mage -- and was given the mage groups here before
     * choosing, so every warrior, thief and cleric made since 2026-09-19
     * also held mage basics and mage default (Trentlin, a dwarf warrior,
     * found himself casting refresh). Creation applies the real class's
     * groups once it is chosen (CON_GET_ALIGNMENT).
     */
    if ( found )
        apply_class_and_guild_skills( ch );

    /* The psionics a remort or a grant owes them: psionic_login(), at
       game entry, not here. */

    color_update_defaults( ch, !found );

    return found;
}



/*
 * Read in a char.
 */

#if defined(KEY)
#undef KEY
#endif

#define KEY( literal, field, value )if ( !str_cmp( word, literal ) ){field  = value;fMatch = true;break;}
/* A string field: the value it held is released first. KEY's plain
   assignment leaked whatever was there -- the name load_char_obj starts
   every character with, at every login, and the first of any key a file
   repeats (fuzzing, 2026-11-12). free_string leaves alone a prototype's
   string or str_empty, which is what a new object or pet holds. */
#define KEYS( literal, field ) \
    if ( !str_cmp( word, literal ) ) \
    { \
        char *keys_read = fread_string( fp ); \
        free_string( field ); \
        field = keys_read; \
        fMatch = true; \
        break; \
    }

/*
 * One skill name from a player file: everything up to the end of the line,
 * with surrounding whitespace and one layer of quotes removed.
 */
void fread_skill_name( FILE *fp, char *dest, size_t size )
{
    char raw[MAX_INPUT_LENGTH];
    char *start = raw;
    char *end;
    size_t len = 0;
    int c;

    while ( ( c = getc( fp ) ) != EOF && c != '\n' && c != '\r' )
    {
        if ( len + 1 < sizeof(raw) )
            raw[len++] = (char) c;
    }
    raw[len] = '\0';

    while ( *start == ' ' || *start == '\t' )
        start++;

    end = start + strlen( start );
    while ( end > start && ( end[-1] == ' ' || end[-1] == '\t' ) )
        end--;
    *end = '\0';

    /* Drop the quotes the writer puts around every name. */
    if ( ( *start == '\'' || *start == '"' )
      && end > start + 1 && end[-1] == *start )
    {
        start++;
        end[-1] = '\0';
    }

    toc_strlcpy( dest, start, size );
}


/*
 * A dry run of the #STASH section, so the real read cannot exit the game.
 *
 * fread_number exits on anything that is not a number, and fread_obj
 * reads a fixed count of them after each key, so a snapshot cut inside a
 * number -- or holding a stray section -- used to take the whole game
 * down from a staff command, or restore half a stash and call it done
 * (audit, 2026-10-22). This walks the section with readers that report
 * instead of exiting, in exactly the shapes fread_obj will ask for, and
 * counts the objects. It ends at #END and nowhere else; the caller puts
 * the file back where it was before reading for real.
 */
static int scan_char( FILE *fp )
{
    int c;

    do
        c = getc( fp );
    while ( c != EOF && isspace( c ) );
    return c;
}

/* fread_number's shape: a sign, digits, and '|' joining another. */
/*
 * A number as fread_number (or, wide, fread_long) reads it, and whether
 * it fits: the reader refuses one past its type (review of d19b0e92), and
 * this scan exists so that refusal is never met with no trap to catch it.
 */
static bool scan_number_value( FILE *fp, bool wide, long *value )
{
    int c = scan_char( fp );
    unsigned long mag = 0, limit;
    bool sign = false, over = false;
    long rest;

    if ( c == '+' || c == '-' )
    {
        sign = c == '-';
        c = getc( fp );
    }
    if ( c == EOF || !isdigit( c ) )
        return false;
    limit = wide ? (unsigned long) LONG_MAX : (unsigned long) INT_MAX;
    if ( sign )
        limit += 1UL;
    while ( c != EOF && isdigit( c ) )
    {
        if ( !over && !digit_append( &mag, c - '0', limit ) )
            over = true;
        c = getc( fp );
    }
    if ( over )
        return false;
    *value = !sign || mag == 0 ? (long) mag : -(long) ( mag - 1UL ) - 1L;
    if ( !wide && c == '|' )
    {
        if ( !scan_number_value( fp, false, &rest ) )
            return false;
        *value += rest;
        return *value >= INT_MIN && *value <= INT_MAX;
    }
    if ( c != EOF && ( wide || c != ' ' ) )
        ungetc( c, fp );
    return true;
}

static bool scan_number( FILE *fp )
{
    long value;

    return scan_number_value( fp, false, &value );
}

/* fread_word's shape: quoted, or up to the next blank. */
static bool scan_word( FILE *fp, char *word, size_t size )
{
    size_t len = 0;
    int c = scan_char( fp );
    int end = ' ';

    word[0] = '\0';
    if ( c == EOF )
        return false;
    if ( c == '\'' || c == '"' )
        end = c;
    else
        word[len++] = (char) c;
    for ( ; ; )
    {
        c = getc( fp );
        if ( c == EOF )
        {
            /* An unquoted word may end the file; a quoted one may not. */
            word[len] = '\0';
            return end == ' ';
        }
        if ( end == ' ' ? isspace( c ) : c == end )
        {
            if ( end == ' ' )
                ungetc( c, fp );
            break;
        }
        if ( len + 1 >= size )
            return false;
        word[len++] = (char) c;
    }
    word[len] = '\0';
    return true;
}

/* fread_string's shape: everything up to a tilde, which must come. */
static bool scan_string( FILE *fp )
{
    int c = scan_char( fp );

    while ( c != EOF && c != '~' )
        c = getc( fp );
    return c == '~';
}

static bool scan_numbers( FILE *fp, int count )
{
    while ( count-- > 0 )
        if ( !scan_number( fp ) )
            return false;
    return true;
}

static void scan_to_eol( FILE *fp )
{
    int c;

    do
        c = getc( fp );
    while ( c != EOF && c != '\n' && c != '\r' );
}

/* One object, after its #O, as fread_obj will read it. */
static bool scan_stash_object( FILE *fp, int version )
{
    char word[MAX_INPUT_LENGTH];

    for ( ; ; )
    {
        if ( !scan_word( fp, word, sizeof(word) ) )
            return false;               /* the file ends inside an object */

        if ( word[0] == '*' )
            scan_to_eol( fp );
        else if ( !str_cmp( word, "End" ) )
            return true;
        else if ( !str_cmp( word, "Name" ) || !str_cmp( word, "ShD" )
             ||   !str_cmp( word, "ShortDescr" ) || !str_cmp( word, "Desc" )
             ||   !str_cmp( word, "Description" ) || !str_cmp( word, "Act_room" )
             ||   !str_cmp( word, "Act_char" ) )
        {
            if ( !scan_string( fp ) )
                return false;
        }
        else if ( !str_cmp( word, "ExDe" ) || !str_cmp( word, "ExtraDescr" ) )
        {
            if ( !scan_string( fp ) || !scan_string( fp ) )
                return false;
        }
        else if ( !str_cmp( word, "Affect" ) || !str_cmp( word, "Aff" ) )
        {
            if ( !scan_numbers( fp, version == 0 ? 6 : 7 ) )
                return false;
        }
        else if ( !str_cmp( word, "AffD" ) )
        {
            if ( !scan_word( fp, word, sizeof(word) )
            ||   !scan_numbers( fp, version == 0 ? 5 : 6 ) )
                return false;
        }
        else if ( !str_cmp( word, "Spell" ) )
        {
            if ( !scan_number( fp ) || !scan_word( fp, word, sizeof(word) ) )
                return false;
        }
        else if ( !str_cmp( word, "Values" ) || !str_cmp( word, "Vals" ) )
        {
            if ( !scan_numbers( fp, 4 ) )
                return false;
        }
        else if ( !str_cmp( word, "Val" ) )
        {
            if ( !scan_numbers( fp, 5 ) )
                return false;
        }
        else if ( !str_cmp( word, "ArmorLost" ) )
        {
            if ( !scan_numbers( fp, 4 ) )
                return false;
        }
        else if ( !str_cmp( word, "Vnum" ) || !str_cmp( word, "Nest" )
             ||   !str_cmp( word, "Wear" ) || !str_cmp( word, "WearLoc" )
             ||   !str_cmp( word, "Lev" ) || !str_cmp( word, "Level" )
             ||   !str_cmp( word, "Cond" )
             ||   !str_cmp( word, "ExtF" ) || !str_cmp( word, "ExtraFlags" )
             ||   !str_cmp( word, "Ityp" ) || !str_cmp( word, "ItemType" )
             ||   !str_cmp( word, "Repd" ) || !str_cmp( word, "Time" )
             ||   !str_cmp( word, "Timer" ) || !str_cmp( word, "Trap" )
             ||   !str_cmp( word, "WeaF" ) || !str_cmp( word, "WearFlags" )
             ||   !str_cmp( word, "Wt" ) || !str_cmp( word, "Weight" ) )
        {
            if ( !scan_number( fp ) )
                return false;
        }
        else if ( !str_cmp( word, "Cost" ) )
        {
            long cost;

            if ( !scan_number_value( fp, true, &cost ) )     /* fread_long */
                return false;
        }
        else if ( !str_cmp( word, "Enchanted" ) || !str_cmp( word, "Oldstyle" ) )
            ;
        else
            scan_to_eol( fp );          /* fread_obj's "no match" */
    }
}

/* The objects in the section, or -1 for one that is not whole. */
static int scan_stash_section( FILE *fp, int version )
{
    char word[MAX_INPUT_LENGTH];
    int objects = 0;
    int c;

    for ( ; ; )
    {
        c = scan_char( fp );
        if ( c == '*' )
        {
            scan_to_eol( fp );
            continue;
        }
        if ( c != '#' || !scan_word( fp, word, sizeof(word) ) )
            return -1;                  /* cut short, or not a section */
        if ( !str_cmp( word, "END" ) )
            return objects;
        if ( str_cmp( word, "O" ) && str_cmp( word, "OBJECT" ) )
            return -1;                  /* a section a stash never holds */
        if ( !scan_stash_object( fp, version ) )
            return -1;
        objects++;
    }
}

/* Every object in a list, at every depth. */
static int count_obj_tree( OBJ_DATA *list )
{
    int count = 0;

    for ( ; list != NULL; list = list->next_content )
        count += 1 + count_obj_tree( list->contains );
    return count;
}

/* Objects read but not kept: freed as stash_extract frees them. */
static void discard_stash_list( OBJ_DATA *list )
{
    OBJ_DATA *next;

    for ( ; list != NULL; list = next )
    {
        next = list->next_content;
        list->next_content = NULL;
        extract_obj_player( list );
    }
}

/*
 * The #STASH section's objects, read under a trap: a value the dry run
 * passed and the reader cannot take (a string past the string space)
 * refuses this restore, never ends the game from a staff command (review,
 * Dec 4, 2026), as read_objects_aside does. Its own function so the trap's
 * frame holds nothing of the section scan (-Wclobbered). False if the
 * section did not read cleanly.
 */
static bool snapshot_read_stash_objects( CHAR_DATA *ch, FILE *fp )
{
    volatile bool clean = true;
    jmp_buf trap;
    jmp_buf *player_trap = fread_player_trap;
    jmp_buf *aside_trap = fread_aside_trap;

    fread_obj_unfinished = NULL;
    fread_player_trap = NULL;
    if ( setjmp( trap ) != 0 )
    {
        clean = false;
        fread_obj_release_unfinished();
        goto read_done;
    }
    fread_aside_trap = &trap;

    for ( ; ; )
    {
        char letter;
        char *word;

        if ( feof( fp ) )
        {
            clean = false;
            break;
        }
        letter = fread_letter( fp );
        if ( letter == '*' )
        {
            fread_to_eol( fp );
            continue;
        }
        if ( letter != '#' )
        {
            bug( "stash_restore_from_file: # not found.", 0 );
            clean = false;
            break;
        }

        word = fread_word( fp );
        if      ( !str_cmp( word, "O"      ) ) fread_obj( ch, fp );
        else if ( !str_cmp( word, "OBJECT" ) ) fread_obj( ch, fp );
        else if ( !str_cmp( word, "END"    ) ) break;
        else
        {
            bug( "stash_restore_from_file: bad section.", 0 );
            clean = false;
            break;
        }
    }

read_done:
    fread_aside_trap = aside_trap;
    fread_player_trap = player_trap;
    return clean;
}

/*
 * Put the stash a saved file holds into a character's stash, and change
 * nothing else about them. PRESTORE <player> <n> STASH uses it on a
 * snapshot: a death snapshot is taken before the dead character is
 * extracted, so when a death emptied the stash (it did, until
 * 2026-10-10) the snapshot still holds everything, and a whole-file
 * restore would take the character's levels with it.
 *
 * The objects are read by fread_obj exactly as login reads them --
 * enchantments, Hyrule levels and nesting included -- and are added to
 * whatever the stash holds now.
 *
 * All or nothing (audit, 2026-10-22): the section is checked whole
 * before anything is read, the objects are read into a list of their
 * own, and they join the stash only if every one of them came back.
 * Anything less -- a section cut short, a stray section, an object whose
 * vnum is gone -- adds nothing and says why in `why`, so a retry cannot
 * duplicate what a partial restore already put back. What joins is
 * counted into the limited-item totals once, as a deposit is.
 *
 * Returns how many objects the stash gained, or -1 with the reason.
 */
int snapshot_read_stash( CHAR_DATA *ch, const char *path,
                         char *why, size_t why_size, OBJ_DATA **list )
{
    FILE *fp;
    char line[MAX_INPUT_LENGTH];
    int iNest;
    int snapshot_version = -1;
    int expected;
    int read_back;
    int added;
    long section;
    sh_int live_version;
    bool found = false;
    bool clean;
    OBJ_DATA *live_stash;
    OBJ_DATA *restored;
    OBJ_DATA *obj;

    *list = NULL;
    snprintf( why, why_size, "cannot read the snapshot file" );
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || path == NULL )
        return -1;

    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return -1;

    /* Everything up to the marker is the character, which stays as it
       is: skip it a line at a time rather than loading it onto them. */
    while ( fgets( line, (int) sizeof(line), fp ) != NULL )
    {
        /* fread_obj lays out Cost and the affect fields by the version
           of the file it is reading -- which it takes from ch. That is
           the live character's version, not the snapshot's, so note the
           snapshot's own and read with that. */
        if ( snapshot_version < 0 && !strncmp( line, "Vers", 4 )
        &&   ( line[4] == ' ' || !strncmp( line + 4, "ion ", 4 ) )
        &&   !parse_int( strchr( line, ' ' ), 0, INT_MAX, &snapshot_version ) )
        {
            /* atoi read a damaged version as 0 or a prefix of it, and the
               objects after it were then laid out by the wrong one. */
            fclose( fp );
            snprintf( why, why_size, "its version line is malformed" );
            return -1;
        }
        if ( !strncmp( line, "#STASH", 6 )
        &&   ( line[6] == '\n' || line[6] == '\r' || line[6] == '\0' ) )
        {
            found = true;
            break;
        }
    }

    if ( !found )
    {
        fclose( fp );
        return 0;
    }

    /* The whole section, checked before a single object is made. */
    if ( ( section = ftell( fp ) ) < 0 )
    {
        fclose( fp );
        return -1;
    }
    expected = scan_stash_section( fp,
                   snapshot_version >= 0 ? snapshot_version : ch->version );
    if ( expected < 0 )
    {
        fclose( fp );
        bug( "stash_restore_from_file: the #STASH section is not whole.", 0 );
        snprintf( why, why_size,
                  "its stash section is cut short or malformed" );
        return -1;
    }
    if ( fseek( fp, section, SEEK_SET ) != 0 )
    {
        fclose( fp );
        return -1;
    }

    for ( iNest = 0; iNest < MAX_NEST; iNest++ )
        rgObjNest[iNest] = NULL;
    live_version = ch->version;
    if ( snapshot_version >= 0 )
        ch->version = (sh_int) snapshot_version;

    /* Read into a stash of their own: fread_obj puts what it reads at
       the head of pcdata->stash, so the live one is set aside meanwhile. */
    live_stash = ch->pcdata->stash;
    ch->pcdata->stash = NULL;
    fread_to_stash = true;
    clean = snapshot_read_stash_objects( ch, fp );
    fread_to_stash = false;
    ch->version = live_version;
    fclose( fp );
    for ( iNest = 0; iNest < MAX_NEST; iNest++ )
        rgObjNest[iNest] = NULL;

    restored = ch->pcdata->stash;
    ch->pcdata->stash = live_stash;

    /* fread_obj drops an object it cannot make -- a vnum gone from the
       world, a bad nest -- with only a bug line; the count says so. */
    read_back = count_obj_tree( restored );
    if ( !clean || read_back != expected )
    {
        discard_stash_list( restored );
        if ( clean )
            snprintf( why, why_size,
                      "%d of its %d stashed object%s could not be read back",
                      expected - read_back, expected, expected == 1 ? "" : "s" );
        else
            snprintf( why, why_size, "its stash section did not read cleanly" );
        return -1;
    }

    /* Whole: handed back in the order the old reader left them (the
       file's last object first), nothing worn. */
    {
        OBJ_DATA *reversed = NULL;

        while ( ( obj = restored ) != NULL )
        {
            restored = obj->next_content;
            obj->wear_loc = WEAR_NONE;
            obj->next_content = reversed;
            reversed = obj;
        }
        *list = reversed;
    }
    added = 0;
    for ( obj = *list; obj != NULL; obj = obj->next_content )
        added++;
    return added;
}

int stash_restore_from_file( CHAR_DATA *ch, const char *path,
                             char *why, size_t why_size )
{
    OBJ_DATA *list = NULL;
    OBJ_DATA *obj;
    int added = snapshot_read_stash( ch, path, why, why_size, &list );

    if ( added <= 0 )
        return added;
    /* Onto the live stash, each counted as owned once. */
    while ( ( obj = list ) != NULL )
    {
        list = obj->next_content;
        stash_receive( ch, obj );
    }
    return added;
}


/* The objects of a snapshot's own -- worn and carried, up to the pet,
   the stash or the end -- counted as scan_stash_section counts a stash:
   every record checked before a single object is made. */
static int scan_gear_section( FILE *fp, int version )
{
    char word[MAX_INPUT_LENGTH];
    int objects = 0;
    int c;

    for ( ; ; )
    {
        c = scan_char( fp );
        if ( c == '*' )
        {
            scan_to_eol( fp );
            continue;
        }
        if ( c != '#' || !scan_word( fp, word, sizeof(word) ) )
            return -1;
        if ( !str_cmp( word, "END" ) || !str_cmp( word, "PET" )
        ||   !str_cmp( word, "STASH" ) )
            return objects;
        if ( str_cmp( word, "O" ) && str_cmp( word, "OBJECT" ) )
            return -1;
        if ( !scan_stash_object( fp, version ) )
            return -1;
        objects++;
    }
}

/*
 * The objects from fp's position to the next #END, #PET or #STASH, read
 * as a stash is: into a list of their own, set aside through ch, so
 * nothing joins anybody -- or counts -- until all of it has read. The
 * file is closed. Returns how many top-level objects came back, or -1
 * (and nothing) when the count is not `expected`, every object at any
 * depth, or the records did not read cleanly.
 */
static int read_objects_aside( CHAR_DATA *ch, FILE *fp, int version, int expected,
                               OBJ_DATA **list, char *why, size_t why_size )
{
    int iNest;
    int read_back;
    int added;
    sh_int live_version;
    volatile bool clean = true;
    volatile bool malformed = false;
    OBJ_DATA *live_stash;
    OBJ_DATA *restored;
    OBJ_DATA *obj;
    jmp_buf trap;
    jmp_buf *player_trap = fread_player_trap;
    jmp_buf *aside_trap = fread_aside_trap;

    for ( iNest = 0; iNest < MAX_NEST; iNest++ )
        rgObjNest[iNest] = NULL;
    live_version = ch->version;
    ch->version = (sh_int) version;
    live_stash = ch->pcdata->stash;
    ch->pcdata->stash = NULL;
    fread_to_stash = true;
    fread_obj_unfinished = NULL;

    /*
     * A value the dry run passed and the reader still cannot take -- a
     * string longer than the string space, say -- makes this file
     * unreadable and nothing else (review, 2026-11-12: a damaged corpse
     * file stopped the boot). The player's trap is set aside while this
     * reads, so a malformed value here never jumps into a loader further
     * up the stack; the object part way through its record is released
     * and everything read so far discarded below.
     */
    fread_player_trap = NULL;
    if ( setjmp( trap ) != 0 )
    {
        clean = false;
        malformed = true;
        fread_obj_release_unfinished();
        goto read_done;
    }
    fread_aside_trap = &trap;

    for ( ; ; )
    {
        char letter;
        char *word;

        if ( feof( fp ) )
        {
            clean = false;
            break;
        }
        letter = fread_letter( fp );
        if ( letter == '*' )
        {
            fread_to_eol( fp );
            continue;
        }
        if ( letter != '#' )
        {
            bug( "read_objects_aside: # not found.", 0 );
            clean = false;
            break;
        }
        word = fread_word( fp );
        if      ( !str_cmp( word, "O"      ) ) fread_obj( ch, fp );
        else if ( !str_cmp( word, "OBJECT" ) ) fread_obj( ch, fp );
        else if ( !str_cmp( word, "END" ) || !str_cmp( word, "PET" )
             ||   !str_cmp( word, "STASH" ) )
            break;
        else
        {
            bug( "read_objects_aside: bad section.", 0 );
            clean = false;
            break;
        }
    }

read_done:
    fread_aside_trap = aside_trap;
    fread_player_trap = player_trap;
    fread_to_stash = false;
    ch->version = live_version;
    fclose( fp );
    for ( iNest = 0; iNest < MAX_NEST; iNest++ )
        rgObjNest[iNest] = NULL;

    restored = ch->pcdata->stash;
    ch->pcdata->stash = live_stash;

    read_back = count_obj_tree( restored );
    if ( !clean || read_back != expected )
    {
        discard_stash_list( restored );
        if ( clean )
            snprintf( why, why_size,
                      "%d of its %d object%s could not be read back",
                      expected - read_back, expected, expected == 1 ? "" : "s" );
        else
            snprintf( why, why_size, malformed
                      ? "a value in its objects could not be read"
                      : "its objects did not read cleanly" );
        return -1;
    }

    /* Whole: handed back as a list, nothing worn, in the file's order. */
    {
        OBJ_DATA *reversed = NULL;

        while ( ( obj = restored ) != NULL )
        {
            restored = obj->next_content;
            obj->wear_loc = WEAR_NONE;
            obj->next_content = reversed;
            reversed = obj;
        }
        *list = reversed;
    }
    added = 0;
    for ( obj = *list; obj != NULL; obj = obj->next_content )
        added++;
    return added;
}

/*
 * PRESTORE <player> <stamp> GEAR (owner, 2026-10-23: the moment a player
 * dies their gear is backed up and restorable): the objects the snapshot's
 * character wore and carried, put into the live character's inventory --
 * everything else about them, levels, experience, coin and stash, stays
 * as it is. Read as the stash form reads, aside and all or nothing, so a
 * snapshot that does not read back whole adds nothing; each object joins
 * through obj_to_char, which counts its limited items once.
 *
 * Returns how many objects (top level) were added, or -1 with the reason.
 */
int snapshot_read_gear( CHAR_DATA *ch, const char *path,
                        char *why, size_t why_size, OBJ_DATA **list )
{
    FILE *fp;
    char line[MAX_INPUT_LENGTH];
    int snapshot_version = -1;
    int expected;
    long section = -1;

    *list = NULL;
    snprintf( why, why_size, "cannot read the snapshot file" );
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || path == NULL )
        return -1;
    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return -1;

    /* The character's own fields come first; their objects begin at the
       first "#O" line, and a pet, the stash or the end before any means
       they had nothing. */
    for ( ; ; )
    {
        long at = ftell( fp );

        if ( fgets( line, (int) sizeof(line), fp ) == NULL )
            break;
        if ( snapshot_version < 0 && !strncmp( line, "Vers", 4 )
        &&   ( line[4] == ' ' || !strncmp( line + 4, "ion ", 4 ) )
        &&   !parse_int( strchr( line, ' ' ), 0, INT_MAX, &snapshot_version ) )
        {
            /* atoi read a damaged version as 0 or a prefix of it, and the
               objects after it were then laid out by the wrong one. */
            fclose( fp );
            snprintf( why, why_size, "its version line is malformed" );
            return -1;
        }
        if ( !strncmp( line, "#O", 2 )
        &&   ( line[2] == '\n' || line[2] == '\r' || line[2] == '\0'
            || !strncmp( line + 2, "BJECT", 5 ) ) )
        {
            section = at;
            break;
        }
        if ( !strncmp( line, "#PET", 4 ) || !strncmp( line, "#STASH", 6 )
        ||   !strncmp( line, "#END", 4 ) )
            break;
    }
    if ( section < 0 )
    {
        fclose( fp );
        return 0;
    }

    if ( fseek( fp, section, SEEK_SET ) != 0 )
    {
        fclose( fp );
        return -1;
    }
    expected = scan_gear_section( fp,
                   snapshot_version >= 0 ? snapshot_version : ch->version );
    if ( expected < 0 || fseek( fp, section, SEEK_SET ) != 0 )
    {
        fclose( fp );
        bug( "gear_restore_from_file: the objects are not whole.", 0 );
        snprintf( why, why_size, "its objects are cut short or malformed" );
        return -1;
    }

    return read_objects_aside( ch, fp,
               snapshot_version >= 0 ? snapshot_version : ch->version,
               expected, list, why, why_size );
}

/* Objects snapshot_read_gear handed back and nobody kept. */
void snapshot_discard_gear( OBJ_DATA *list )
{
    discard_stash_list( list );
}

int gear_restore_from_file( CHAR_DATA *ch, const char *path,
                            char *why, size_t why_size )
{
    OBJ_DATA *list = NULL;
    OBJ_DATA *obj;
    int added = snapshot_read_gear( ch, path, why, why_size, &list );

    if ( added <= 0 )
        return added;
    /* Into their inventory, nothing worn -- they put it on. */
    while ( ( obj = list ) != NULL )
    {
        list = obj->next_content;
        obj->next_content = NULL;
        obj_to_char( obj, ch );
    }
    return added;
}


/*
 * A player's corpse, written down as it actually is (corpses.c): a header
 * of what it is and where, then every object in it, at any depth, with
 * nothing left out -- keys and blank maps included, which a player file
 * drops -- and #END. Written aside and flushed to the disk before it is
 * renamed into place.
 *
 *   #CORPSE
 *   Id C6539a1b2003f
 *   Owner Alaric
 *   ...
 *   End
 *   #O ...
 *   #END
 */
int corpse_file_write( const char *path, const CORPSE_RECORD *rec,
                       OBJ_DATA *contents )
{
    char temp[MAX_STRING_LENGTH];
    FILE *fp;

    {
        /* Tests only: slow storage, a corpse write taking this long. */
        static long delay_ms = -1;

        if ( delay_ms < 0 )
        {
            const char *env = getenv( "TOC_CORPSE_WRITE_DELAY_MS" );

            if ( env == NULL || !parse_long( env, 0, 5000, &delay_ms ) )
                delay_ms = 0;
        }
        if ( delay_ms > 0 )
        {
            /* A wait on the game's own clock: nanosleep is POSIX, and the
               strict C17 CMake build declares none here (CI, 2026-11-27). */
            long until = monotonic_ms( ) + delay_ms;

            while ( monotonic_ms( ) < until )
                ;
        }
    }

    if ( (size_t) snprintf( temp, sizeof(temp), "%s.tmp", path ) >= sizeof(temp) )
        return DURABLE_FAILED;
    if ( ( fp = fopen( temp, "w" ) ) == NULL )
    {
        bug( "corpse_file_write: cannot open a temp file", 0 );
        return DURABLE_FAILED;
    }
    fprintf( fp, "#CORPSE\n" );
    fprintf( fp, "Id %s\n", rec->id );
    fprintf( fp, "Owner %s\n", rec->owner );
    fprintf( fp, "Uid %s\n", rec->uid[0] != '\0' ? rec->uid : "-" );
    fprintf( fp, "Owned %d\n", rec->owned ? 1 : 0 );
    fprintf( fp, "Room %d\n", rec->room );
    fprintf( fp, "Level %d\n", rec->level );
    fprintf( fp, "Timer %d\n", rec->timer );
    fprintf( fp, "Died %ld\n", rec->died );
    fprintf( fp, "Saved %ld\n", (long) current_time );
    fprintf( fp, "Snapshot %s\n", rec->snapshot[0] != '\0' ? rec->snapshot : "-" );
    fprintf( fp, "State %s\n", rec->state[0] != '\0' ? rec->state : "live" );
    fprintf( fp, "Why %s\n", rec->why[0] != '\0' ? rec->why : "-" );
    fprintf( fp, "Objects %d\n", count_obj_tree( contents ) );
    fprintf( fp, "Vers %d\n", 4 );
    fprintf( fp, "End\n\n" );
    if ( contents != NULL )
    {
        fwrite_obj_everything = true;
        fwrite_obj( NULL, contents, fp, 0 );
        fwrite_obj_everything = false;
    }
    fprintf( fp, "#END\n" );
    return durable_commit( fp, temp, path );
}

/* The header, and the file left just past it; NULL if it is not one. */
static FILE *corpse_file_open( const char *path, CORPSE_RECORD *rec, int *version )
{
    FILE *fp;
    char line[MAX_STRING_LENGTH];
    bool header = false, ended = false, malformed = false;
    int owned = 0;

    memset( rec, 0, sizeof(*rec) );
    *version = 4;
    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return NULL;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        char *value;

        line[strcspn( line, "\r\n" )] = '\0';
        if ( !header )
        {
            if ( strcmp( line, "#CORPSE" ) != 0 )
                break;
            header = true;
            continue;
        }
        if ( !strcmp( line, "End" ) )
        {
            ended = true;
            break;
        }
        if ( ( value = strchr( line, ' ' ) ) == NULL )
            continue;
        *value++ = '\0';
        if      ( !strcmp( line, "Id" ) )       toc_strlcpy( rec->id, value, sizeof(rec->id) );
        else if ( !strcmp( line, "Owner" ) )    toc_strlcpy( rec->owner, value, sizeof(rec->owner) );
        else if ( !strcmp( line, "Uid" ) )      toc_strlcpy( rec->uid, strcmp( value, "-" ) ? value : "", sizeof(rec->uid) );
        /* A number the game wrote is whole; one that is not makes the
           record not whole, which keeps the file (renamed .unreadable)
           rather than laying a corpse by a misread room or count. */
        else if ( !strcmp( line, "Owned" ) )
        {
            malformed |= !parse_int( value, INT_MIN, INT_MAX, &owned );
            rec->owned = !malformed && owned != 0;
        }
        else if ( !strcmp( line, "Room" ) )     malformed |= !parse_int( value, INT_MIN, INT_MAX, &rec->room );
        else if ( !strcmp( line, "Level" ) )    malformed |= !parse_int( value, INT_MIN, INT_MAX, &rec->level );
        else if ( !strcmp( line, "Timer" ) )    malformed |= !parse_int( value, INT_MIN, INT_MAX, &rec->timer );
        else if ( !strcmp( line, "Died" ) )     malformed |= !parse_long( value, LONG_MIN, LONG_MAX, &rec->died );
        else if ( !strcmp( line, "Saved" ) )    malformed |= !parse_long( value, LONG_MIN, LONG_MAX, &rec->saved );
        else if ( !strcmp( line, "Snapshot" ) ) toc_strlcpy( rec->snapshot, strcmp( value, "-" ) ? value : "", sizeof(rec->snapshot) );
        else if ( !strcmp( line, "State" ) )    toc_strlcpy( rec->state, value, sizeof(rec->state) );
        else if ( !strcmp( line, "Why" ) )      toc_strlcpy( rec->why, strcmp( value, "-" ) ? value : "", sizeof(rec->why) );
        else if ( !strcmp( line, "Objects" ) )  malformed |= !parse_int( value, INT_MIN, INT_MAX, &rec->objects );
        else if ( !strcmp( line, "Vers" ) )     malformed |= !parse_int( value, INT_MIN, INT_MAX, version );
    }
    if ( !ended || malformed || rec->id[0] == '\0' || rec->owner[0] == '\0' )
    {
        fclose( fp );
        return NULL;
    }
    return fp;
}

/* Only the header: 1, or -1 when the file is not a whole corpse record. */
int corpse_file_header( const char *path, CORPSE_RECORD *rec )
{
    int version;
    FILE *fp = corpse_file_open( path, rec, &version );

    if ( fp == NULL )
        return -1;
    fclose( fp );
    return 1;
}

/*
 * The header and every object, read aside as a snapshot's are and handed
 * back as a list -- or nothing, and -1 with the reason, unless the file
 * is whole: the header's count, the records and #END all agree.
 */
int corpse_file_read( const char *path, CORPSE_RECORD *rec, OBJ_DATA **contents,
                      char *why, size_t why_size )
{
    static CHAR_DATA vessel;
    static PC_DATA vessel_pc;
    FILE *fp;
    long section;
    int version, expected, result;

    *contents = NULL;
    snprintf( why, why_size, "it is not a whole corpse record" );
    if ( ( fp = corpse_file_open( path, rec, &version ) ) == NULL )
        return -1;
    if ( ( section = ftell( fp ) ) < 0 )
    {
        fclose( fp );
        return -1;
    }
    expected = scan_gear_section( fp, version );
    if ( expected < 0 || expected != rec->objects || fseek( fp, section, SEEK_SET ) != 0 )
    {
        fclose( fp );
        snprintf( why, why_size, "its objects are cut short or do not match its count" );
        return -1;
    }
    /* fread_obj reads through a character: a bare one of our own does,
       since what it reads is set aside and joins nobody. */
    memset( &vessel, 0, sizeof(vessel) );
    memset( &vessel_pc, 0, sizeof(vessel_pc) );
    vessel.pcdata = &vessel_pc;
    vessel.name = "the corpse keeper";
    /* A stand-in: registered for the read, never released. */
    mem_standin_begin( &vessel, MEMTRACK_KIND_CHAR );
    result = read_objects_aside( &vessel, fp, version, expected, contents, why, why_size );
    mem_standin_end( &vessel );
    return result;
}


void fread_char( CHAR_DATA *ch, FILE *fp )
{
    char buf[MAX_STRING_LENGTH];
    char *word;
    bool fMatch;
    int cur_alias = 0, __attribute__((unused)) temp;

    for ( ; ; )
    {
	word   = feof( fp ) ? "End" : fread_word( fp );
	fMatch = false;

	switch ( UPPER(word[0]) )
	{
	case '*':
	    fMatch = true;
	    fread_to_eol( fp );
	    break;

	case 'A':
	    KEY( "AchKills", ch->pcdata->achievement_mob_kills, fread_long( fp ) );
	    KEY( "AbilVer", ch->pcdata->abilities_version, fread_number( fp ) );
	    KEY( "AbilRel", ch->pcdata->abilities_released, fread_number( fp ) );
	    KEY( "AchQuests", ch->pcdata->achievement_quests_completed, fread_long( fp ) );
	    KEY( "AchDeaths", ch->pcdata->achievement_deaths, fread_long( fp ) );
	    /* Bit sets, read back as the bits they were written as. */
	    KEY( "AchExplore", ch->pcdata->achievement_hyrule_dungeons,
		 (unsigned long) fread_long( fp ) );
	    KEY( "AchMaps", ch->pcdata->achievement_hyrule_maps,
		 (unsigned long) fread_long( fp ) );
	    KEY( "AchCompass", ch->pcdata->achievement_hyrule_compasses,
		 (unsigned long) fread_long( fp ) );
	    KEY( "AchTriforce", ch->pcdata->achievement_triforce_shards,
		 (unsigned long) fread_long( fp ) );
	    /* A player is never an NPC, whatever the file says: with bit A
	       the copy read as a mobile with no prototype, and the first
	       thing to ask its prototype -- extract_char, here -- read
	       through NULL (fuzzing, 2026-11-12). */
	    if ( !str_cmp( word, "Act" ) )
	    {
		ch->act = fread_number( fp );
		REMOVE_BIT( ch->act, PLR_IS_NPC );
		fMatch = true;
		break;
	    }
	    KEY( "AffectedBy",	ch->affected_by,	fread_number( fp ) );
	    KEY( "AfBy",	ch->affected_by,	fread_number( fp ) );
	    KEY( "AfBy2",       ch->affected_by2,       fread_number( fp ) );
	    if ( !str_cmp( word, "AlignDeed" ) )
	    {
		long until = fread_long( fp );

		/* Never further off than one wait, whatever the file says. */
		ch->pcdata->align_deed_at = until > 0
		    ? UMIN( until, (long) current_time + ALIGN_DEED_COOLDOWN ) : 0;
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "Alignment" ) || !str_cmp( word, "Alig" ) )
	    {
		int align = fread_number( fp );

		/* Kills before 2026-10-20 could leave 1005 or -1005 behind. */
		ch->alignment = (sh_int) URANGE( -1000, align, 1000 );
		fMatch = true;
		break;
	    }
	    KEYS( "Arrive",	ch->pcdata->arrive );
	    KEYS( "Ariv",	ch->pcdata->arrive );

	    if ( !str_cmp( word, "AchCount" ) )
	    {
		char counter_name[MAX_INPUT_LENGTH];

		toc_strlcpy( counter_name, fread_word( fp ), sizeof(counter_name) );
		achievement_load_count( ch, counter_name, fread_long( fp ) );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "AchSet" ) )
	    {
		achievement_load_set( ch, fp );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "AchSpent" ) )
	    {
		achievement_load_spent( ch, fp );
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Achv" ) )
	    {
		char *achievement_key = fread_word( fp );
		time_t earned = (time_t)fread_long( fp );

		achievement_load_earned( ch, achievement_key, earned );
		fMatch = true;
		break;
	    }

	    if (!str_cmp( word, "AC") || !str_cmp(word,"Armor"))
	    {
		fread_to_eol(fp);
		fMatch = true;
		break;
	    }

	    if (!str_cmp(word,"ACs"))
	    {
		int i;

		for (i = 0; i < 4; i++)
		    ch->armor[i] = fread_number(fp);
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Affect" ) || !str_cmp( word, "Aff" )
	    ||   !str_cmp( word, "AffD"))
	    {
		AFFECT_DATA *paf;
                paf = new_affect();
		/* Linked at once, as an object's is: a malformed value below
		   jumps to load_char_obj's trap, and an affect not yet linked
		   belonged to nothing (fuzzing, 2026-11-12). */
		paf->next	= ch->affected;
		ch->affected	= paf;
		if (!str_cmp(word,"AffD"))
		{
		    int sn;
		    sn = skill_lookup(fread_word(fp));
		    if (sn < 0)
			bug("Fread_char: unknown skill.",0);
		    else
			paf->type = (sh_int)(sn);
		}
		else  /* old form */
		    paf->type	= (sh_int)(fread_number( fp ));
		if (ch->version == 0)
		  paf->level = ch->level;
		else
		  paf->level	= (sh_int)(fread_number( fp ));
		paf->duration	= (sh_int)(fread_number( fp ));
		paf->modifier	= (fread_number( fp ));
		paf->location	= (sh_int)(fread_number( fp ));
		paf->bitvector	= fread_number( fp );
		paf->bitvector2 = fread_number( fp );
		luck_affect_upgrade( paf );
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Alias" ) )
	    {
		if ( cur_alias < MAX_ALIASES )
		{
		    char *first = str_dup( fread_word(fp) );
		    char *second = fread_string( fp );

		    /* An alias with no name answers to nothing, and saved
		       again it wrote a line this reader takes out of step
		       (fuzzing, 2026-11-12): dropped. */
		    if ( first[0] == '\0' )
		    {
			free_string( first );
			free_string( second );
		    }
		    else
		    {
			ch->pcdata->alias[cur_alias].first = first;
			ch->pcdata->alias[cur_alias].second = second;
			cur_alias++;
		    }
		}
		else
		{
		    bug( "Fread_char: too many aliases (>%d), skipping.", MAX_ALIASES );
		    fread_to_eol( fp );
		}
		fMatch = true;
	    }

	    if ( !str_cmp( word, "AttrMod"  ) || !str_cmp(word,"AMod"))
	    {
		int amod[MAX_STATS], stat, n;
		n = fread_stat_line( fp, amod );
		for (stat = 0; stat < n; stat ++)
		   ch->mod_stat[stat] = amod[stat];
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "AttrPerm" ) || !str_cmp(word,"Attr"))
	    {
		int attr[MAX_STATS], stat, n;

		/* A file from before luck has five: LCK keeps LUCK_NEUTRAL,
		   set where the character was made ready to load. */
		n = fread_stat_line( fp, attr );
		for (stat = 0; stat < n; stat++)
		    ch->perm_stat[stat] = (sh_int)(attr[stat]);
		fMatch = true;
		break;
	    }
	    break;

	case 'B':
	    KEY( "BestVer", ch->pcdata->bestiary_version, fread_number( fp ) );
	    KEYS( "Bamfin",	ch->pcdata->bamfin );
	    KEYS( "Bamfout",	ch->pcdata->bamfout );
	    if ( !str_cmp( word, "Bank" ) )
	    {
	        long legacy_bank = fread_long( fp );

	        if (legacy_bank <= 0)
	            ch->pcdata->bank = 0;
	        else if (legacy_bank > LONG_MAX / COPPER_PER_PLATINUM)
	            ch->pcdata->bank = LONG_MAX;
	        else
	            ch->pcdata->bank = legacy_bank * COPPER_PER_PLATINUM;
	        fMatch = true;
	        break;
	    }
	    KEY( "BankCP",	ch->pcdata->bank,	fread_long( fp ) );
	    KEYS( "Bin",		ch->pcdata->bamfin );
	    KEYS( "Bout",	ch->pcdata->bamfout );
	    /* What was bought from the black market's stock <id>: one of
	       each (blackmarket.c). */
	    if ( !str_cmp( word, "BlackMarket" ) )
	    {
		ch->pcdata->black_market_stock = fread_long( fp );
		free_string( ch->pcdata->black_market_bought );
		ch->pcdata->black_market_bought = fread_string( fp );
		fMatch = true;
		break;
	    }
	    break;

	case 'C':
	    if ( !str_cmp( word, "CarryN" ) )
	    {
		int val = fread_number( fp );
		ch->pcdata->carry_n_override = URANGE( 0, val, 10000 );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "CarryW" ) )
	    {
		int val = fread_number( fp );
		ch->pcdata->carry_w_override = URANGE( 0, val, 1000000 );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "CombatVerb" ) )
	    {
		int val = fread_number( fp );
		ch->pcdata->combat_verbosity = URANGE( 0, val, 2 );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "Cool" ) )
	    {
		char cool_name[MAX_INPUT_LENGTH];
		long cool_ready = fread_long( fp );
		int cool_sn;

		fread_skill_name( fp, cool_name, sizeof(cool_name) );
		cool_sn = skill_lookup( cool_name );
		/* Held to the ability's own length, and dropped for one with
		   no cooldown: a hand-edited or skewed file waits no longer
		   than the ability ever does (cooldown_ready_clamped). */
		if ( cool_sn > 0 && !str_cmp( skill_table[cool_sn].name, cool_name )
		&&   cooldown_ready_clamped( cool_sn, (time_t) cool_ready ) > 0 )
		    cooldown_set_ready( ch, cool_sn,
					cooldown_ready_clamped( cool_sn, (time_t) cool_ready ) );
		fMatch = true;
		break;
	    }
	    KEY( "Cast",	ch->pcdata->castle,
					(sh_int)(castle_lookup(fread_word( fp ) )) );
	    KEY( "CasinoWon",	ch->pcdata->casino_winnings,	fread_long( fp ) );
	    KEY( "ChangesBrief",	ch->pcdata->changes_brief,	fread_number( fp ) != 0 );
	    KEYS( "ChangesSeen",	ch->pcdata->changes_seen );
	    KEY( "Creator",	ch->pcdata->creator,	fread_number( fp ) != 0 );
	    KEY( "CasinoLost",	ch->pcdata->casino_losses,	fread_long( fp ) );
	    KEY( "Class",	ch->class,		(sh_int)(fread_number( fp )) );
	    KEY( "Cla",		ch->class,		(sh_int)(fread_number( fp )) );
	  KEY( "ColFlag",	ch->pcdata->color,	fread_number( fp ) );

	    if ( !str_cmp( word, "Condition" ) || !str_cmp(word,"Cond"))
	    {
		ch->pcdata->condition[0] = (sh_int)(fread_number( fp ));
		ch->pcdata->condition[1] = (sh_int)(fread_number( fp ));
		ch->pcdata->condition[2] = (sh_int)(fread_number( fp ));
		fMatch = true;
		break;
	    }

	    /* color code by Theo added be Eclipse */
	    if ( !str_cmp (word, "Color" ) )
	    {
	    int idx,col;

	    idx = fread_number( fp );
	    col = fread_number( fp );
            if ((idx <= COL_MAX) && (idx >= 0) && (col >= 0)
            &&  (col < color_display_count()))
            {
              ch->pcdata->col_table[idx] = (sh_int)(col);
            }
	    fMatch = true;
	    break;
	    }

	    KEY("Comm",		ch->comm,		fread_number( fp ) );
	    KEY("Clkl",		ch->cloak_level,	(sh_int)(fread_number( fp )) );
	    KEY("CloakLevel",	ch->cloak_level,	(sh_int)(fread_number( fp )) );
	    /* Corpses: the old corpse history's count, retired 2026-11-11. */
	    if ( !str_cmp( word, "Corpses" ) )
	    {
		fread_number( fp );
		fMatch = TRUE;
		break;
	    }
	    break;

	case 'D':
	    /* Daily quest points, the day, and how many done that day. */
	    if ( !str_cmp( word, "Daily" ) )
	    {
		/* One read per value: the clamping macros would read twice. */
		int points = fread_number( fp );
		long day = fread_long( fp );
		int done = fread_number( fp );
		int streak = fread_number( fp );
		long last_full = fread_long( fp );

		ch->pcdata->daily_points    = points > 0 ? points : 0;
		ch->pcdata->daily_day       = day;
		ch->pcdata->daily_done      = URANGE( 0, done, 100 );
		ch->pcdata->daily_streak    = streak > 0 ? streak : 0;
		ch->pcdata->daily_last_full = last_full;
		fMatch = true;
		break;
	    }
	    /* Nightmare tiers (dungeon_tiers.c): the deepest cleared. An
	       old pfile has no line, and so tier 0. */
	    if ( !str_cmp( word, "DungeonTier" ) )
	    {
		int tier = fread_number( fp );

		ch->pcdata->dungeon_tier_best = URANGE( 0, tier, 25 );
		fMatch = true;
		break;
	    }
	    /* The dungeons (dungeon.c): run, cooldown, hero quest points
	       counted today and the day, best clear. */
	    if ( !str_cmp( word, "Dungeon" ) )
	    {
		int run = fread_number( fp );
		long cooldown = fread_long( fp );
		long day = fread_long( fp );
		int today = fread_number( fp );
		int best = fread_number( fp );

		ch->pcdata->dungeon_run      = run > 0 ? run : 0;
		/* Never longer than a day from now: a clock stepped back or a
		   hand edit must not lock someone out. */
		ch->pcdata->dungeon_cooldown = cooldown > 0
		    ? (time_t) UMIN( cooldown, (long) current_time + 86400L ) : 0;
		ch->pcdata->dungeon_qp_day   = day;
		ch->pcdata->dungeon_qp_today = today > 0 ? today : 0;
		ch->pcdata->dungeon_best     = best > 0 ? best : 0;
		fMatch = true;
		break;
	    }
	    /* Dungeon Marks and bounties (dungeon_renown.c); a file
	       without the line loads with none. */
	    if ( !str_cmp( word, "DRenown" ) )
	    {
		dungeon_renown_read( ch, fp );
		fMatch = true;
		break;
	    }
	    /* Theme mastery (dungeon_mastery.c): a theme and its points. */
	    if ( !str_cmp( word, "DMastery" ) )
	    {
		dungeon_mastery_read( ch, fp );
		fMatch = true;
		break;
	    }
	    /* When a daily given up lets the next one be asked for. */
	    if ( !str_cmp( word, "DailyWait" ) )
	    {
		long until = fread_long( fp );

		/* Never longer than one wait from now: a clock stepped back or
		   a hand edit would otherwise refuse dailies for days. */
		ch->pcdata->daily_wait_until = until > 0
		    ? UMIN( until, (long) current_time + DAILY_GIVE_UP_WAIT ) : 0;
		fMatch = true;
		break;
	    }
	    KEY( "Damroll",	ch->damroll,		fread_number( fp ) );
	    KEY( "Dam",		ch->damroll,		fread_number( fp ) );
	    KEYS( "Depart",	ch->pcdata->depart );
	    KEYS( "Dprt",	ch->pcdata->depart );
	    KEYS( "Description",	ch->description );
	    KEYS( "Desc",	ch->description );
	    KEY( "Dcount",	ch->pcdata->dcount,	fread_number( fp ) );
 	    break;

	case 'E':
	    if ( !str_cmp( word, "End" ) )
	    {
		sanitize_carried_money(ch);
		if (ch->pcdata->bank < 0)
		    ch->pcdata->bank = 0;
		if (ch->pcdata->casino_winnings < 0)
		    ch->pcdata->casino_winnings = 0;
		if (ch->pcdata->casino_losses < 0)
		    ch->pcdata->casino_losses = 0;
		return;
	    }
            KEY( "Exp",		ch->exp,		fread_long( fp ) );
	    /* errand.c: read into locals, each held to what it can be. */
	    if ( !str_cmp( word, "Errand" ) )
	    {
		int done = fread_number( fp ), taken = fread_number( fp );
		int kills = fread_number( fp ), letter = fread_number( fp );
		int seen = fread_number( fp );

		ch->pcdata->errand_done = done & 7;
		ch->pcdata->errand_taken = taken & 7 & ~( done & 7 );
		ch->pcdata->errand_kills = URANGE( 0, kills, 3 );
		ch->pcdata->errand_letter = letter != 0 ? 1 : 0;
		ch->pcdata->errand_seen = seen & 15;
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "Expedition" ) )
	    {
		long area = fread_long( fp );
		int m0 = fread_number( fp ), m1 = fread_number( fp );
		int m2 = fread_number( fp ), got = fread_number( fp );
		long day = fread_long( fp ), wait = fread_long( fp );

		ch->pcdata->expedition_area = area;
		ch->pcdata->expedition_mob[0] = URANGE( 0, m0, MAX_VNUM );
		ch->pcdata->expedition_mob[1] = URANGE( 0, m1, MAX_VNUM );
		ch->pcdata->expedition_mob[2] = URANGE( 0, m2, MAX_VNUM );
		ch->pcdata->expedition_got = got & 7;
		ch->pcdata->expedition_day = UMAX( 0, day );
		ch->pcdata->expedition_wait = UMAX( 0, wait );
		fMatch = true;
		break;
	    }
	    break;

	case 'F':
	    /* Feature-discovery hints (changes.c). */
	    KEY( "FeatUsed",	ch->pcdata->feats_used,
		 (unsigned long) fread_long( fp ) & 0xffffffffUL );
	    KEY( "FeatHint",	ch->pcdata->feats_hinted,
		 (unsigned long) fread_long( fp ) & 0xffffffffUL );
	    /* Login fixes already applied (fixes.c). */
	    KEYS( "Fixes",	ch->pcdata->fixes_done );
	    /* The creator's FATE (fate.c): read into locals, each held to
	       what it may be. */
	    if ( !str_cmp( word, "Fate" ) )
	    {
		int misrecall = fread_number( fp );
		int room      = fread_number( fp );
		int contract  = fread_number( fp );
		int map       = fread_number( fp );
		int disaster  = fread_number( fp );

		ch->pcdata->fate_misrecall   = misrecall != 0;
		ch->pcdata->fate_recall_room = room > 0 && room <= MAX_VNUM ? room : 0;
		ch->pcdata->fate_contract    = contract == FATE_CONTRACT_EMERGENCY
		                            || contract == FATE_CONTRACT_RUSH
		                             ? contract : FATE_CONTRACT_NONE;
		ch->pcdata->fate_map         = map != 0;
		ch->pcdata->fate_disaster    = disaster > 0 && disaster < DISASTER_COUNT
		                             ? disaster : 0;
		fMatch = true;
		break;
	    }
	    break;

	case 'G':
	    if(!str_cmp(word,"Gold")) {
		ch->new_gold = fread_number(fp);
		break;
	    }
	    KEY( "Gui",		ch->pcdata->guild,	(sh_int)(fread_number( fp )) );
	    KEY( "GuildSwitched", ch->pcdata->guild_switched, fread_number( fp ) != 0 );
	    /* Grant '<skill>': staff gave it with SET SKILL (legacy.c,
	       skill_granted). Read as Sk is: the rest of the line. */
	    if ( !str_cmp( word, "Grant" ) )
	    {
		char skill_name[MAX_INPUT_LENGTH];
		int sn;

		fread_skill_name( fp, skill_name, sizeof(skill_name) );
		if ( ( sn = skill_lookup( skill_name ) ) > 0 )
		    ch->pcdata->granted[sn] = true;
		fMatch = true;
		break;
	    }
            if ( !str_cmp( word, "Group" )  || !str_cmp(word,"Gr"))
            {
                int gn;
                char *group_name;

                group_name = fread_word( fp ) ;
                gn = group_lookup(group_name);
                /* gn    = group_lookup( fread_word( fp ) ); */
                if ( gn < 0 )
                {
                    fprintf(stderr,"%s",group_name);
                    bug( "Fread_char: unknown group. ", 0 );
                }
		else
		    gn_add(ch,gn);
		fMatch = true;
	    }
	    break;

	case 'H':
	    /* Feature-discovery hints toggle (changes.c). */
	    KEY( "HintsOff",	ch->pcdata->hints_off,	fread_number( fp ) != 0 );
	    /* lfg.c: marked as a helper (written only when set). */
	    KEY( "Helper",	ch->pcdata->helper,	fread_number( fp ) != 0 );
	    /* dungeon_herald.c: his pamphlet given (written only when set). */
	    KEY( "HeraldPamphlet", ch->pcdata->herald_pamphlet, fread_number( fp ) != 0 );
	    KEY( "Hitroll",	ch->hitroll,		fread_number( fp ) );
	    KEY( "Hit",		ch->hitroll,		fread_number( fp ) );
	    KEY( "HyruleSecrets", ch->pcdata->hyrule_secrets,
		 (unsigned long) fread_long( fp ) & 0xffffffffUL );

	    if ( !str_cmp( word, "HpManaMove" ) || !str_cmp(word,"HMV"))
	    {
		ch->hit		= (int)(fread_number( fp ));
		ch->max_hit	= (int)(fread_number( fp ));
		ch->mana	= (int)(fread_number( fp ));
		ch->max_mana	= (int)(fread_number( fp ));
		ch->move	= (int)(fread_number( fp ));
		ch->max_move	= (int)(fread_number( fp ));
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "HpManaMovePerm" ) || !str_cmp(word,"HMVP"))
	    {
		ch->pcdata->perm_hit	= (fread_number( fp ));
		ch->pcdata->perm_mana   = (fread_number( fp ));
		ch->pcdata->perm_move   = (fread_number( fp ));
		fMatch = true;
		break;
	    }

	    break;

	case 'I':
	    /* IGNORE's list, and the old game's `Ignoring' line before
	       it, tidied into one list by ignore_load. */
	    if ( !str_cmp( word, "Ignore" ) || !str_cmp( word, "Ignoring" ) )
	    {
		char *names = fread_string( fp );

		ignore_load( ch, names );
		free_string( names );
		fMatch = true;
		break;
	    }
	    KEY( "Id",		ch->pcdata->id,		fread_number( fp ) );
	    KEY( "IntTime",	ch->pcdata->bank_interest_time,	fread_long( fp ) );
	    KEY( "IntTotal",	ch->pcdata->bank_interest_total,	fread_long( fp ) );
	    KEY( "InvisLevel",	ch->invis_level,	(sh_int)(fread_number( fp )) );
	    KEY( "Invi",	ch->invis_level,	(sh_int)(fread_number( fp )) );
	    break;


	case 'J':
	    /* A long: a deadline past 2038 is past int's range, and
	       fread_number refused the whole character for it. */
	    KEY( "Jw_Timer",	ch->pcdata->jw_timer,	fread_long( fp ) );
	    if ( !str_cmp( word, "JailInfo" ) )
	    {
		long since = fread_long( fp );
		int added = fread_number( fp );
		char *by = fread_word( fp );

		/* One line, three fields. A writer before 2026-11-13 could put
		   a switched immortal's mobile keywords here, several words,
		   which were then read as keys -- "comm" as Comm -- and the
		   file refused: the rest of the line is not the record's. */
		fread_to_eol( fp );
		ch->pcdata->jail_since = since;
		ch->pcdata->jail_added = added & JAIL_ADDED_KNOWN;
		toc_strlcpy( ch->pcdata->jail_by, strcmp( by, "-" ) ? by : "",
			     sizeof(ch->pcdata->jail_by) );
		ch->pcdata->jail_info_read = true;
		fMatch = true;
		break;
	    }
	    break;

	case 'K':
	    KEY( "KitVer", ch->pcdata->kit_version, fread_number( fp ) );
	    /* KitSk <prior> '<skill>': the immortal kit raised this skill
	       from <prior> (abilities.c). Read as Sk is: the rest of the line
	       is the name. */
	    if ( !str_cmp( word, "KitSk" ) )
	    {
		char skill_name[MAX_INPUT_LENGTH];
		int prior = fread_number( fp );
		int sn;

		fread_skill_name( fp, skill_name, sizeof(skill_name) );
		if ( ( sn = skill_lookup( skill_name ) ) >= 0 )
		{
		    ch->pcdata->kit_raised[sn] = true;
		    ch->pcdata->kit_prior[sn] = (sh_int) URANGE( 0, prior, 100 );
		}
		fMatch = true;
	    }
	    break;

	case 'L':
	    /* LEGACY's lines (legacy.c). */
	    if ( legacy_read( ch, word, fp ) )
	    {
		fMatch = true;
		break;
	    }
	    KEY( "LastOut",	ch->pcdata->last_logout,	fread_number( fp ) );
	    KEY( "LastLevel",	ch->pcdata->last_level, fread_number( fp ) );
	    KEY( "LLev",	ch->pcdata->last_level, fread_number( fp ) );
	    KEY( "Level",	ch->level,		(sh_int)(fread_number( fp )) );
	    KEY( "Lev",		ch->level,		(sh_int)(fread_number( fp )) );
	    KEY( "Levl",	ch->level,		(sh_int)(fread_number( fp )) );
            KEYS( "ListRemorts", ch->pcdata->list_remorts );
	    KEY( "LogO",	temp,			fread_number( fp ) );
	    KEYS( "LongDescr",	ch->long_descr );
	    KEYS( "LnD",		ch->long_descr );
	    break;

	case 'M':
	    KEY( "Mounted",     ch->pcdata->mounted,    (sh_int)(fread_number( fp )) );
	    if ( !str_cmp( word, "MeleeRatio" ) )
	    {
		/* Read into locals before clamping: the clamps read twice. */
		int permille = fread_number( fp );
		int fights = fread_number( fp );

		ch->pcdata->fight_melee_permille = URANGE( 0, permille, 4 * CONSIDER_MELEE_HIGH );
		ch->pcdata->fight_melee_fights = URANGE( 0, fights, CONSIDER_LEARN_KEEP );
		fMatch = true;
		break;
	    }
	    break;

	case 'N':
            KEY( "NewGold",     ch->new_gold,            fread_long( fp ) );
            KEY( "NewPlat",     ch->new_platinum,        fread_long( fp ) );
            KEY( "NewCopp",     ch->new_copper,          fread_long( fp ) );
            KEY( "NewSilv",     ch->new_silver,          fread_long( fp ) );
	    KEYS( "Name",	ch->name );
	    KEY( "Note",	ch->last_note,		fread_number( fp ) );
	    KEY( "NoteSeq",	ch->last_note_seq,	fread_long( fp ) );
            KEY( "NoOracle",    ch->pcdata->no_oracle,   fread_number( fp ) );
            KEY( "NumRemorts",  ch->pcdata->num_remorts, fread_number( fp ) );
	    break;

	case 'O':
	      KEY( "On_Quest",    ch->pcdata->on_quest,   fread_number( fp ) );
	break;

	case 'P':
	    KEYS( "Password",	ch->pcdata->pwd );
	    KEYS( "Pass",	ch->pcdata->pwd );
            KEY( "PkRec",       ch->pcdata->pkills_received,fread_long( fp ) );
            KEY( "PkGiv",       ch->pcdata->pkills_given,fread_long( fp ) );
	    KEY( "Played",	ch->played,		fread_number( fp ) );
	    KEY( "Plyd",	ch->played,		fread_number( fp ) );
	    KEY( "Points",	ch->pcdata->points,	(sh_int)(fread_number( fp )) );
	    KEY( "Pnts",	ch->pcdata->points,	(sh_int)(fread_number( fp )) );
	    KEY( "Position",	ch->position,		(sh_int)(fread_number( fp )) );
	    KEY( "Pos",		ch->position,		(sh_int)(fread_number( fp )) );
	    KEY( "Pk_State",	ch->pcdata->pk_state,	(sh_int)(fread_number( fp )) );
	    KEY( "Practice",	ch->practice,		(sh_int)(fread_number( fp )) );
	    KEY( "Prac",	ch->practice,		(sh_int)(fread_number( fp )) );
            KEYS( "Prompt",      ch->prompt );
            KEYS( "Prom",        ch->prompt );
	    KEY( "Psionic",     ch->pcdata->psionic,    (sh_int)(fread_number( fp )) );
            KEY( "PsiGrant",    ch->pcdata->psionic_grant_pending, sh_int_clamp( fread_number( fp ) ) );
            KEYS( "PsiSpec",     ch->pcdata->psionic_grant_spec );
            KEYS( "PsiKnown",    ch->pcdata->psionic_known );
	    if ( !str_cmp( word, "PsiNotice" ) )
	    {
		int n = fread_number( fp );
		ch->pcdata->psi_notice = (sh_int)(URANGE( 0, n, 100 ));
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "PoolCarry" ) )
	    {
		/* Read into locals first, then held well inside what the wide
		   sums in pool_max_adjust can add to without overflow. */
		long carry[3];
		int iPool;

		for ( iPool = 0; iPool < 3; iPool++ )
		    carry[iPool] = fread_long( fp );
		for ( iPool = 0; iPool < 3; iPool++ )
		    ch->pool_carry[iPool] = URANGE( -1000LL * POOL_MAX, (long long) carry[iPool],
		                                    1000LL * POOL_MAX );
		fMatch = true;
		break;
	    }
	    break;

	case 'Q':

	    KEY( "Quest_Pause", ch->pcdata->quest_pause, fread_number(fp) );

	      if( !str_cmp( word, "Quest_Items:") )
	      {
		 ch->pcdata->questor[0] = fread_number( fp );
		 ch->pcdata->questor[1] = fread_number( fp );
		 ch->pcdata->questor[2] = fread_number( fp );
		 ch->pcdata->questor[3] = fread_number( fp );
		 ch->pcdata->questor[4] = fread_number( fp );
		 ch->pcdata->questor[5] = fread_number( fp );
		 ch->pcdata->questor[6] = fread_number( fp );
		 ch->pcdata->questor[7] = fread_number( fp );
		 ch->pcdata->questor[8] = fread_number( fp );
		 ch->pcdata->questor[9] = fread_number( fp );
		 fMatch = true;
		 break;
	      }
	    KEY("QuestPnts",	ch->questpoints, 	fread_number(fp));
	    KEY("QuestStrk",	ch->queststreak,	(sh_int)(fread_number(fp)));
	    KEY("QuestGmbl",	ch->questgamble_pts,	(sh_int)(fread_number(fp)));
	    KEY("QuestNext",	ch->nextquest,		(sh_int)(fread_number(fp)));
	      break;
	case 'R':
	    if ( !str_cmp( word, "Race" ) )
	    {
		/* fread_string's copy was never freed (fuzzing, 2026-11-12). */
		char *race = fread_string( fp );

		ch->race = (sh_int) race_lookup( race );
		free_string( race );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "Rested" ) )
	    {
		/* One read per value: UMAX would read the file twice. */
		long pool = fread_long( fp );

		ch->pcdata->rest_xp       = pool > 0 ? pool : 0;
		ch->pcdata->rest_eligible = fread_number( fp ) != 0;
		fMatch = true;
		break;
	    }
	    KEY( "RecallRoom",	ch->pcdata->recall_vnum,   fread_number( fp ) );
	    KEY( "RecallSet",	ch->pcdata->recall_set_at, fread_long( fp ) );

	    /* Three numbers on one line, so it stays a single key. It
	       sits in case 'R' because fread_char dispatches on the
	       first letter of the key: anywhere else it never matches,
	       and the loader then desyncs on the values it did not
	       consume. */
	    if ( !str_cmp( word, "ReportsSeen" ) )
	    {
		ch->pcdata->reports_seen[REPORT_BUGS]  = fread_number( fp );
		ch->pcdata->reports_seen[REPORT_TYPOS] = fread_number( fp );
		ch->pcdata->reports_seen[REPORT_IDEAS] = fread_number( fp );
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Room" ) )
	    {
		ch->in_room = get_room_index( dungeon_loaded_room( fread_number( fp ) ) );
		if ( ch->in_room == NULL )
		    ch->in_room = get_room_index( ROOM_VNUM_LIMBO );
		if(ch->in_room == get_room_index( 9 ) )
		   ch->in_room = get_room_index(ROOM_VNUM_TEMPLE);
		fMatch = true;
		break;
	    }

	    break;

	case 'S':
	    KEY( "ScreenReader", ch->pcdata->screenreader, fread_number( fp ) != 0 );
	    KEY( "SavingThrow",	ch->saving_throw,	fread_number( fp ) );
	    KEY( "Save",	ch->saving_throw,	fread_number( fp ) );
	    KEY( "SavedOnce",	ch->pcdata->has_saved,	fread_number( fp ) );
	    KEY( "Serial",	ch->pcdata->serial,	fread_number( fp ) );
	    KEY( "StashMax",	ch->pcdata->stash_max,	fread_number( fp ) );
	    KEYS( "StashLinks",	ch->pcdata->stash_links );
	    KEYS( "StashOffers",	ch->pcdata->stash_offers );
	    KEYS( "StashBlocks",	ch->pcdata->stash_blocks );
	    KEY( "Scro",	ch->lines,		fread_number( fp ) );
	    KEY( "SesLogin",	ch->pcdata->last_session_login,	 fread_long( fp ) );
	    KEY( "SesDur",	ch->pcdata->last_session_dur,	 fread_long( fp ) );
	    KEY( "SesExpG",	ch->pcdata->last_session_exp_gain, fread_long( fp ) );
	    KEY( "SesLvlG",	ch->pcdata->last_session_lvl_gain, fread_number( fp ) );
	    KEY( "SesKill",	ch->pcdata->last_session_kills,	 fread_number( fp ) );
	    KEY( "SesPK",	ch->pcdata->last_session_pk_kills, fread_number( fp ) );
	    KEY( "SesDead",	ch->pcdata->last_session_deaths,  fread_number( fp ) );
	    KEY( "SesQuest",	ch->pcdata->last_session_quests,  fread_number( fp ) );
	    KEY( "Sex",		ch->sex,		(sh_int)(fread_number( fp )) );
	    KEYS( "ShortDescr",	ch->short_descr );
	    KEYS( "ShD",		ch->short_descr );

	    if ( !str_cmp( word, "SkillDamage" ) )
	    {
		/* Read into locals before clamping: the clamps read twice. */
		long tenths = fread_long( fp );
		int fights = fread_number( fp );
		int level = fread_number( fp );

		ch->pcdata->fight_skill_tenths = URANGE( 0L, tenths, (long) POOL_MAX );
		ch->pcdata->fight_skill_fights = URANGE( 0, fights, CONSIDER_LEARN_KEEP );
		ch->pcdata->fight_skill_level = URANGE( 0, level, MAX_LEVEL );
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Skill" ) || !str_cmp(word,"Sk"))
	    {
		int sn;
                int value;
                char skill_name[MAX_INPUT_LENGTH];

                value = fread_number( fp );

                /*
                 * The rest of the line, not fread_word.
                 *
                 * Skills are written as  Sk 75 'shield block'  and
                 * fread_word treats the opening quote as a delimiter, so a
                 * name containing an apostrophe came back truncated and
                 * left the remainder of it sitting in the stream as the
                 * next key.  Every field after that read against the wrong
                 * offset and the load crashed.  Taking the whole line
                 * cannot desync whatever the name turns out to contain,
                 * and it reads the ordinary quoted names identically.
                 */
                fread_skill_name( fp, skill_name, sizeof(skill_name) );
                sn = skill_lookup(skill_name);
                if ( sn < 0 )
                {
                    fprintf(stderr,"unknown skill '%s'\n",skill_name);
		    bug( "Fread_char: unknown skill. ", 0 );
		}
		else
		    ch->pcdata->learned[sn] = (sh_int)(value);
		fMatch = true;
	    }

	    break;

	case 'T':
	    KEYS( "Trans",	ch->pcdata->trans );
	    KEY( "TrueSex",     ch->pcdata->true_sex,  	(sh_int)(fread_number( fp )) );
	    KEY( "TSex",	ch->pcdata->true_sex,   (sh_int)(fread_number( fp )) );
	    KEY( "Trai",	ch->train,		(sh_int)(fread_number( fp )) );
	    KEY( "Trust",	ch->trust,		(sh_int)(fread_number( fp )) );
	    KEY( "Tru",		ch->trust,		(sh_int)(fread_number( fp )) );
	    KEY( "TitleSet",	ch->pcdata->title_custom, fread_number( fp ) != 0 );
	    KEY( "TutSchool",	ch->pcdata->tutorial_school, fread_number( fp ) );
	    KEY( "TutPending",	ch->pcdata->tutorial_pending, fread_number( fp ) );
	    KEY( "Turkey",	ch->pcdata->turkey_year, fread_number( fp ) );
	    if ( !str_cmp( word, "Tutorial" ) )
	    {
		int on = fread_number( fp );
		int done = fread_number( fp );

		ch->pcdata->tutorial_on = on != 0;
		ch->pcdata->tutorial_done = done;
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Title" )  || !str_cmp( word, "Titl"))
	    {
		free_string( ch->pcdata->title );
		ch->pcdata->title = fread_string( fp );
		if ( ch->pcdata->title == NULL )
		    ch->pcdata->title = str_dup( "" );
		if (ch->pcdata->title[0] != '.' && ch->pcdata->title[0] != ','
		&&  ch->pcdata->title[0] != '!' && ch->pcdata->title[0] != '?')
		{
                    snprintf( buf, sizeof(buf), " %s", ch->pcdata->title );
		    free_string( ch->pcdata->title );
		    ch->pcdata->title = str_dup( buf );
		}
		/* A coloured title from before set_title closed its colour. */
		toc_strlcpy( buf, ch->pcdata->title, sizeof(buf) );
		color_close( buf, sizeof(buf) );
		if ( strcmp( buf, ch->pcdata->title ) )
		{
		    free_string( ch->pcdata->title );
		    ch->pcdata->title = str_dup( buf );
		}
		fMatch = true;
		break;
	    }

	    break;

	case 'U':
	    if ( !str_cmp( word, "UpdateSeen" ) )
	    {
		toc_strlcpy( ch->pcdata->update_seen, fread_word( fp ),
		             sizeof(ch->pcdata->update_seen) );
		fMatch = true;
		break;
	    }
	    break;

	case 'V':
	    KEY( "Version",     ch->version,		(sh_int)(fread_number ( fp )) );
	    KEY( "Vers",	ch->version,		(sh_int)(fread_number ( fp )) );
	    if ( !str_cmp( word, "Vnum" ) )
	    {
		ch->pIndexData = get_mob_index( fread_number( fp ) );
		fMatch = true;
		break;
	    }
	    break;

	case 'W':
	    if ( !str_cmp( word, "WebNotice" ) )
	    {
		int value = fread_number( fp );

		ch->pcdata->web_notice = (sh_int) URANGE( 0, value, 100 );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "WebWelcome" ) )
	    {
		ch->pcdata->web_welcome = fread_number( fp ) != 0;
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "WarnLog" ) )
	    {
		int value = fread_number( fp );

		ch->pcdata->warn_log = value != 0;
		ch->pcdata->warn_log_read = true;
		fMatch = true;
		break;
	    }
	    /* int, like the pool it is a threshold of (review, 2026-11-12):
	       the short wrapped 40000 to -25536, which never fled. One
	       written wrapped reads as 0. Read once into a local: URANGE
	       evaluates its argument more than once. */
	    if ( !str_cmp( word, "Wimpy" ) || !str_cmp( word, "Wimp" ) )
	    {
		int value = fread_number( fp );

		ch->wimpy = URANGE( 0, value, POOL_MAX );
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "WimpAfk" ) )
	    {
		int value = fread_number( fp );

		ch->pcdata->afk_escape = value == AFK_ESCAPE_FLEE || value == AFK_ESCAPE_RECALL
		                       ? value : 0;
		fMatch = true;
		break;
	    }
	    if ( !str_cmp( word, "Were_type" ) )
	    {
		int value;
			     value       = fread_number(fp);
	      if ( value < 0 || value >= 7 )  /* were_types[] has 7 entries (0-6) */
	      {
		  bug( "Fread_char: bad were_type %d, ignoring.", value );
		  fMatch = true;
		  break;
	      }
	      ch->were_shape.were_type    = value;
	      ch->were_shape.name       = were_types[value].name;
	      ch->were_shape.str        = were_types[value].str;
	      ch->were_shape.dex	 = were_types[value].dex;
	      ch->were_shape.con        = were_types[value].con;
	      ch->were_shape.intel      = were_types[value].intel;
	      ch->were_shape.wis	 = were_types[value].wis;
	      ch->were_shape.hp	 = were_types[value].hp;
	      ch->were_shape.can_carry  = were_types[value].can_carry;
	      ch->were_shape.factor     = were_types[value].factor;
	      ch->were_shape.mob_vnum   = were_types[value].mob_vnum;
	      fMatch = true;
	      break;
	    }
	    if ( !str_cmp( word, "Were_obj") )
	    {
	      ch->were_shape.obj[0]     = fread_number(fp);
	      ch->were_shape.obj[1]     = fread_number(fp);
	      ch->were_shape.obj[2]     = fread_number(fp);
	      ch->were_shape.obj[3]     = fread_number(fp);
	      fMatch = true;
	      break;
	    }

	    break;
	}

	if ( !fMatch )
	{
	    /* bug() formats an int: the word's pointer, cut to an int and
	       read back as %s, was a wild read, and any key this build does
	       not know -- one from a newer build, after a rollback --
	       crashed the game at that player's login (fuzzing, 2026-11-12). */
	    /* And bug() takes its text as a format, so the word's own '%'s
	       are taken out: "%n" in a file wrote through a null pointer. */
	    char *pct;

	    snprintf( buf, sizeof(buf), "Fread_char: no match. '%.80s'", word );
	    for ( pct = buf; ( pct = strchr( pct, '%' ) ) != NULL; )
		*pct = '?';
	    bug( buf, 0 );
	    fread_to_eol( fp );
	}
    }
}

/* load a pet from the forgotten reaches */
void fread_pet( CHAR_DATA *ch, FILE *fp )
{
    char *word;
    CHAR_DATA *pet;
    MOB_INDEX_DATA *index;
    bool fMatch;
    bool saddle_seen = false;
    int saddle_vnum = 0;
    int saddle_level = 0;

    /* One pet a file: every save writes at most one #PET. A second made
       another mobile and overwrote ch->pet, so the first was left
       registered with its master pointing at a character that was then
       freed (review, 2026-11-12: a use after free in the memory sweep).
       Refused before anything is made, so the file is kept as it is and
       never saved over; a reader with no trap passes the record over. */
    if ( ch->pet != NULL )
    {
        bug( "Fread_pet: a second pet record.", 0 );
        if ( fread_player_trap != NULL )
        {
            fread_obj_refused_why = "has two pet records";
            longjmp( *fread_player_trap, 2 );
        }
        for ( ; ; )
        {
            word = feof(fp) ? "END" : fread_word(fp);
            if ( !str_cmp( word, "End" ) || !str_cmp( word, "END" ) )
                return;
            fread_to_eol( fp );
        }
    }

    /* first entry had BETTER be the vnum or we barf */
    word = feof(fp) ? "END" : fread_word(fp);
    if (!str_cmp(word,"Vnum"))
    {
    	int vnum;

    	vnum = fread_number(fp);
	if ( ( index = get_mob_index(vnum) ) == NULL )
	{
	    bug("Fread_pet: bad vnum %d.",vnum);
	    index = get_mob_index(MOB_VNUM_FIDO);
	}
    }
    else
    {
        bug("Fread_pet: no vnum in file.",0);
        index = get_mob_index(MOB_VNUM_FIDO);
    }
    /* No such mobile and no stand-in for it either (the world has no
       MOB_VNUM_FIDO): create_mobile(NULL) exited the game. The pet is
       left out and the rest of the file read; the next save drops it. */
    if ( index == NULL )
    {
        bug( "Fread_pet: no mobile to stand for the pet; it is left out.", 0 );
        for ( ; ; )
        {
            word = feof(fp) ? "END" : fread_word(fp);
            if ( !str_cmp( word, "End" ) )
                return;
            fread_to_eol( fp );
        }
    }
    pet = create_mobile( index );
    /* Theirs from the start, so a file abandoned part way through the pet
       (load_char_obj's trap) leaves it to free_char, not loose with no
       room in the character list. */
    SET_CHAR_REF( pet, leader, ch );
    SET_CHAR_REF( pet, master, ch );
    SET_CHAR_REF( ch, pet, pet );

    for ( ; ; )
    {
    	word 	= feof(fp) ? "END" : fread_word(fp);
    	fMatch = false;

    	switch (UPPER(word[0]))
    	{
    	case '*':
    	    fMatch = true;
    	    fread_to_eol(fp);
    	    break;

    	case 'A':
	    /* And a pet is always one: without bit A it read as a player
	       with no pcdata (fuzzing, 2026-11-12). */
	    if ( !str_cmp( word, "Act" ) )
	    {
	        pet->act = fread_number( fp );
	        SET_BIT( pet->act, ACT_IS_NPC );
	        fMatch = true;
	        break;
	    }
	    KEY( "AfBy",	pet->affected_by,	fread_number(fp));
	    KEY( "AfBy2",	pet->affected_by2,	fread_number(fp));
	    KEY( "Alig",	pet->alignment,		(sh_int)(fread_number(fp)));

	    if (!str_cmp(word,"ACs"))
	    {
    	    	int i;

    	    	for (i = 0; i < 4; i++)
                    pet->armor[i] = fread_number(fp);
    	    	fMatch = true;
    	    	break;
    	    }

    	    if (!str_cmp(word,"AffD"))
    	    {
    	    	AFFECT_DATA *paf;
    	    	int sn;

    	        paf = new_affect();
		/* Linked at once, as a character's is (fuzzing, 2026-11-12). */
		paf->next	= pet->affected;
		pet->affected	= paf;

    	    	sn = skill_lookup(fread_word(fp));
    	     	if (sn < 0)
    	     	    bug("Fread_char: unknown skill.",0);
    	     	else
    	     	   paf->type = (sh_int)(sn);

    	     	paf->level	= (sh_int)(fread_number(fp));
    	     	paf->duration	= (sh_int)(fread_number(fp));
    	     	paf->modifier	= (fread_number(fp));
    	     	paf->location	= (sh_int)(fread_number(fp));
		paf->bitvector	= fread_number(fp);
		paf->bitvector2 = fread_number(fp);
    	     	fMatch		= true;
    	     	break;
	    }

    	    if (!str_cmp(word,"AMod"))
    	    {
                int amod[MAX_STATS], stat, n;

                n = fread_stat_line( fp, amod );
                for (stat = 0; stat < n; stat++)
                    pet->mod_stat[stat] = amod[stat];
    	     	fMatch = true;
    	     	break;
    	    }

    	    if (!str_cmp(word,"Attr"))
    	    {
                 int attr[MAX_STATS], stat, n;

                 n = fread_stat_line( fp, attr );
                 for (stat = 0; stat < n; stat++)
                     pet->perm_stat[stat] = (sh_int)(attr[stat]);
    	         fMatch = true;
		 break;
    	    }
	    break;

    	 case 'C':
    	     KEY( "Comm",	pet->comm,		fread_number(fp));
    	     break;

    	 case 'D':
             KEY( "Dam",	pet->damroll,		fread_number(fp));
	     KEYS( "Desc",	pet->description );
    	     break;

    	 case 'E':
    	     if (!str_cmp(word,"End"))
	     {
		SET_CHAR_REF( pet, leader, ch );
		SET_CHAR_REF( pet, master, ch );
		SET_CHAR_REF( ch, pet, pet );
		/* Made only once the record is whole, so a record refused
		   part way leaves no saddle anywhere. */
		if ( saddle_seen )
		    fread_pet_saddle( ch, pet, saddle_vnum, saddle_level );
		return;
	     }
    	     KEY( "Exp",	pet->exp,		fread_number(fp));
	     break;

    	 case 'G':
    	     KEY( "Gold",	pet->new_gold,		fread_number(fp));
             pet->new_gold = 0;
    	     break;

    	 case 'H':
             KEY( "Hit",	pet->hitroll,		fread_number(fp));

    	     if (!str_cmp(word,"HMV"))
    	     {
		pet->hit	= (int)(fread_number(fp));
		pet->max_hit	= (int)(fread_number(fp));
		pet->mana	= (int)(fread_number(fp));
		pet->max_mana	= (int)(fread_number(fp));
		pet->move	= (int)(fread_number(fp));
		pet->max_move	= (int)(fread_number(fp));
    	     	fMatch = true;
    	     	break;
    	     }
	     break;

     	case 'L':
    	     KEY( "Levl",	pet->level,		(sh_int)(fread_number(fp)));
	     KEYS( "LnD",	pet->long_descr );
    	     break;

    	case 'N':
	     KEYS( "Name",	pet->name );
             KEY( "NewGold",    pet->new_gold,          fread_long(fp));
             KEY( "NewSilv",    pet->new_silver,        fread_long(fp));
             KEY( "NewCopp",    pet->new_copper,        fread_long(fp));
             KEY( "NewPlat",    pet->new_platinum,      fread_long(fp));
    	     break;

    	case 'P':
    	     KEY( "Pos",	pet->position,		(sh_int)(fread_number(fp)));
    	     break;

	case 'R':
	    if ( !str_cmp( word, "Race" ) )
	    {
	        /* fread_string's copy was never freed (fuzzing, 2026-11-12). */
	        char *race = fread_string( fp );

	        pet->race = (sh_int) race_lookup( race );
	        free_string( race );
	        fMatch = true;
	        break;
	    }
    	    break;

    	case 'S' :
	    /* A mount's saddle (fwrite_pet). One a record: a second is
	       refused, as a second pet or a second trap is, before anything
	       is made; a reader with no trap keeps the first. */
	    if ( !str_cmp( word, "Saddle" ) )
	    {
		int vnum = fread_number( fp );
		int level = fread_number( fp );

		if ( saddle_seen )
		{
		    bug( "Fread_pet: a second saddle.", 0 );
		    if ( fread_player_trap != NULL )
		    {
			fread_obj_refused_why = "has a pet record with two saddles";
			longjmp( *fread_player_trap, 2 );
		    }
		}
		else
		{
		    saddle_seen = true;
		    saddle_vnum = vnum;
		    saddle_level = level;
		}
		fMatch = true;
		break;
	    }
	    KEY( "Save",	pet->saving_throw,	fread_number(fp));
    	    KEY( "Sex",		pet->sex,		(sh_int)(fread_number(fp)));
	    KEYS( "ShD",		pet->short_descr );
    	    break;
	}

	/* After the switch: inside it, behind case 'S''s break, this never
	   ran, so an unknown key's values were read as the next keys
	   (review, Dec 4, 2026). */
    	if ( !fMatch )
    	{
    	    bug("Fread_pet: no match.",0);
    	    fread_to_eol(fp);
    	}
    }

}

/*
 * Objects a generator has retired, and what a character holding one gets
 * instead. Without this an item whose vnum is gone is dropped at login
 * with a "bad vnum" bug line: the Hyrule NES pass retired the shops'
 * satchel of bombs (30542) and Alaric lost the four he carried. Add a
 * row whenever an object players can hold is taken out of the world.
 */
static const struct
{
    int retired;
    int replacement;
} retired_objects[] =
{
    { 30542, 30695 },   /* satchel of bombs  -> four bombs             */
    { 30578, 30551 }    /* Ganon's Blue Ring -> the Blue Ring of Hyrule */
};

static int retired_object_replacement( int vnum )
{
    size_t i;

    for ( i = 0; i < sizeof(retired_objects) / sizeof(retired_objects[0]); i++ )
	if ( retired_objects[i].retired == vnum )
	    return retired_objects[i].replacement;
    return 0;
}

/* A swapped object takes the replacement's own stats, not the saved ones
   that belonged to the retired item. */
static void reset_swapped_object( OBJ_DATA *obj )
{
    OBJ_INDEX_DATA *idx = obj->pIndexData;
    int i;

    if ( idx == NULL )
	return;
    if ( obj->name != idx->name )
    { free_string( obj->name );        obj->name        = idx->name; }
    if ( obj->short_descr != idx->short_descr )
    { free_string( obj->short_descr ); obj->short_descr = idx->short_descr; }
    if ( obj->description != idx->description )
    { free_string( obj->description ); obj->description = idx->description; }
    if ( idx->level != -1 )
	obj->level   = idx->level;
    obj->item_type   = idx->item_type;
    obj->extra_flags = idx->extra_flags;
    obj->extra_flags2 = idx->extra_flags2;
    obj->wear_flags  = idx->wear_flags;
    obj->weight      = idx->weight;
    obj->cost        = idx->cost;
    for ( i = 0; i < 5; i++ )
	obj->value[i] = idx->value[i];
}

void fread_obj( CHAR_DATA *ch, FILE *fp )
{
    static OBJ_DATA obj_zero;
    OBJ_DATA *obj;
    char *word;
    int iNest;
    bool fMatch;
    bool fNest;
    bool fVnum;
    bool first;
    bool new_format;  /* to prevent errors */
    bool make_new;    /* update object */
    bool swapped;     /* a retired vnum, loaded as its replacement */
    bool vnum_seen;   /* a Vnum key has been read for this record */

    fVnum = false;
    obj = NULL;
    first = true;  /* used to counter fp offset */
    new_format = false;
    make_new = false;
    swapped = false;

    word   = feof( fp ) ? "End" : fread_word( fp );
    if (!str_cmp(word,"Vnum" ))
    {
	int vnum;
	first = false;  /* fp will be in right place */

	vnum = fread_number( fp );
	if ( get_obj_index( vnum ) == NULL
	&&   retired_object_replacement( vnum ) != 0
	&&   get_obj_index( retired_object_replacement( vnum ) ) != NULL )
	{
	    snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
		"Fread_obj: retired object %d swapped for %d on %s.",
		vnum, retired_object_replacement( vnum ),
		ch != NULL && ch->name != NULL ? ch->name : "(nobody)" );
	    log_string( log_buf );
	    vnum = retired_object_replacement( vnum );
	    swapped = true;
	}
	if (  get_obj_index( vnum )  == NULL )
	{
	    bug( "Fread_obj: bad vnum %d.", vnum );
	}
	else
	{
	    obj = create_object(get_obj_index(vnum),-1);
	    new_format = true;
	}

    }

    if (obj == NULL)  /* either not found or old style */
    {
	obj		= obj_data_new( );
	*obj		= obj_zero;
	obj->mem_magic		= MEM_ALIVE_OBJ;	/* recycle.c */
	obj->name		= str_dup( "" );
	obj->short_descr	= str_dup( "" );
	obj->description	= str_dup( "" );
    }
    /* Until its End, the object belongs to nobody: a malformed value
       jumping out of the record leaves it for load_char_obj to release. */
    fread_obj_unfinished            = obj;
    fread_obj_unfinished_registered = new_format;
    fread_obj_unfinished_index      = new_format ? obj->pIndexData : NULL;
    vnum_seen                       = !first;   /* the leading Vnum */

    fNest		= false;
    fVnum		= true;
    iNest		= 0;

    for ( ; ; )
    {
	if (first)
	    first = false;
	else
	    word   = feof( fp ) ? "End" : fread_word( fp );
	fMatch = false;

	switch ( UPPER(word[0]) )
	{
	case '*':
	    fMatch = true;
	    fread_to_eol( fp );
	    break;

	case 'A':
            KEYS( "Act_room", obj->action_to_room );
            KEYS( "Act_char", obj->action_to_char );

	    /* The damage ledger (gear_file_armor). A file from before it has
	       none, and its piece repairs as it always did, to the floor. Each
	       value is read into a local before it is clamped: URANGE reads
	       its argument more than once. */
	    if ( !str_cmp( word, "ArmorLost" ) )
	    {
		int iValue;

		for ( iValue = 0; iValue < 4; iValue++ )
		{
		    int lost = fread_number( fp );

		    obj->armor_lost[iValue] = (sh_int) URANGE( 0, lost, ARMOR_LOST_MAX );
		}
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Affect" ) || !str_cmp(word,"Aff")
	    ||   !str_cmp( word, "AffD"))
	    {
		AFFECT_DATA *paf;
                paf = new_affect();
		/* Linked at once, so a malformed value below cannot leave it
		   belonging to nothing. */
		paf->next	= obj->affected;
		obj->affected	= paf;
		if (!str_cmp(word, "AffD"))
		{
		    int sn;
		    sn = skill_lookup(fread_word(fp));
		    if (sn < 0)
			bug("Fread_obj: unknown skill.",0);
		    else
                      if (sn == 0) {
                          if (ch->version != 0) fread_number( fp );
                          fread_number(fp);
                          fread_number(fp);
                          fread_number(fp);
                          fread_number(fp);
                          fread_number(fp);
                          obj->affected = paf->next;
                          paf->next = NULL;
                          free_affect( paf );
                          break;
                        }
                        else
			  paf->type = (sh_int)(sn);
		}
		else /* old form */
		    paf->type	= (sh_int)(fread_number( fp ));
		if (ch->version == 0)
		  paf->level = 20;
		else
		  paf->level	= (sh_int)(fread_number( fp ));
		paf->duration	= (sh_int)(fread_number( fp ));
		paf->modifier	= (fread_number( fp ));
		paf->location	= (sh_int)(fread_number( fp ));
		paf->bitvector	= fread_number( fp );
		paf->bitvector2 = fread_number( fp );
		fMatch		= true;
		break;
	    }
	    break;

	case 'C':
	    if ( !str_cmp( word, "Cost" ) )
	    {
		obj->cost = fread_long( fp );
		/* Files written before version 4 hold gold. Every price the
		   game handles counts copper now, and without this every item
		   anybody is carrying would come back worth a ten thousandth
		   of what they put it down with. */
		if ( ch->version < 4 )
		{
		    /* A gold figure past what copper can hold overflowed the
		       multiply (fuzzing, 2026-11-12): no price is that, so the
		       file is damaged -- refused where a trap is armed, held
		       to the limit by a reader without one. */
		    if ( obj->cost > LONG_MAX / COPPER_PER_GOLD
		      || obj->cost < LONG_MIN / COPPER_PER_GOLD )
		    {
			fread_obj_refuse( "has an object whose gold price no price can be" );
			obj->cost = obj->cost > 0 ? LONG_MAX : LONG_MIN;
		    }
		    else
			obj->cost *= COPPER_PER_GOLD;
		}
		fMatch = true;
		break;
	    }
	    KEY( "Cond",	obj->condition,		(sh_int)(fread_number( fp )) );
	    break;

	case 'D':
	    KEYS( "Description",	obj->description );
	    KEYS( "Desc",	obj->description );
	    break;

	case 'E':

	    if ( !str_cmp( word, "Enchanted"))
	    {
		obj->enchanted = true;
		fMatch 	= true;
		break;
	    }

	    KEY( "ExtraFlags",	obj->extra_flags,	fread_number( fp ) );
	    KEY( "ExtF",	obj->extra_flags,	fread_number( fp ) );

	    if ( !str_cmp( word, "ExtraDescr" ) || !str_cmp(word,"ExDe"))
	    {
		EXTRA_DESCR_DATA *ed;

		ed			= extra_descr_new( );

		ed->keyword		= fread_string( fp );
		ed->description		= fread_string( fp );
		ed->next		= obj->extra_descr;
		obj->extra_descr	= ed;
		fMatch = true;
	    }

	    if ( !str_cmp( word, "End" ) )
	    {
		if ( !fNest || !fVnum || obj->pIndexData == NULL)
		{
		    /* A known object whose record is not whole -- no Nest
		       -- refuses the character: dropping it let the next
		       save write them without it (review, 2026-11-09). A
		       vanished prototype is the old, kept case: the object
		       goes and what was inside it falls back loose. */
		    if ( obj->pIndexData != NULL )
			fread_obj_refuse( "has an incomplete object record" );
		    bug( "Fread_obj: incomplete object.", 0 );
		    /* The Nest key pointed its slot at this placeholder.
		       Left there, everything saved inside the vanished
		       container was linked into freed memory and lost at
		       login (2026-10-14); cleared, its contents fall back
		       to the character below. The release does that, and
		       takes back what create_object registered -- returning
		       it to the pool alone left it in the object list. */
		    fread_obj_release_unfinished();
		    return;
		}
		else
		{
		    /* Its container must be another object, and one not
		       inside this one: nothing may hold itself, at any depth
		       (review, 2026-11-10). Asked while the object is still
		       unfinished, so a refusal releases it whole; a reader
		       with no trap keeps it loose. */
		    if ( iNest > 0 && fread_obj_nest_cycles( obj, rgObjNest[iNest-1] ) )
		    {
			fread_obj_refuse( "has an object nested inside itself" );
			bug( "Fread_obj: an object nested inside itself; kept loose.", 0 );
			rgObjNest[iNest-1] = NULL;
		    }
		    fread_obj_unfinished = NULL;
		    if (!new_format)
		    {
                        register_object( obj );
			obj->pIndexData->count++;
		    }

		    if (!obj->pIndexData->new_format
		    && obj->item_type == ITEM_ARMOR
		    &&  obj->value[1] == 0)
		    {
			obj->value[1] = obj->value[0];
			obj->value[2] = obj->value[0];
		    }
		    if ( swapped )
			reset_swapped_object( obj );
		    /* Bought before do_buy cleared it: shop stock's
		       ITEM_INVENTORY on a player's own item meant it was
		       destroyed when they died. Never a player's. */
		    if ( ch != NULL && !IS_NPC(ch) )
			REMOVE_BIT( obj->extra_flags, ITEM_INVENTORY );
		    /* A potion or scroll a player carries has no decay timer
		       of its own -- one there came from a corpse, before
		       make_corpse stopped stamping a player's (fight.c). */
		    if ( ch != NULL && !IS_NPC(ch)
		    &&   ( obj->item_type == ITEM_POTION
		        || obj->item_type == ITEM_SCROLL ) )
			obj->timer = 0;
		    /* The Blue Ring of Hyrule was a level 24 ring with no
		       ward until October 2026; a copy bought then keeps its
		       saved level, so it is raised with the ward it gained. */
		    if ( obj->pIndexData != NULL
		    &&   obj->pIndexData->vnum == OBJ_VNUM_HYRULE_BLUE_RING
		    &&   obj->level < obj->pIndexData->level )
			obj->level = obj->pIndexData->level;
		    if (make_new)
		    {
			int wear;
			/* Read before the old copy is freed, and the nest
			   slot moved to the new one: its contents, read next,
			   went into freed memory (review, Dec 4, 2026). */
			OBJ_INDEX_DATA *pIndex = obj->pIndexData;
			OBJ_DATA *old = obj;

			wear = obj->wear_loc;
			extract_obj(obj);

			obj = create_object(pIndex,0);
			obj->wear_loc = (sh_int)(wear);
			if ( fNest && iNest >= 0 && iNest < MAX_NEST
			&&   rgObjNest[iNest] == old )
			    rgObjNest[iNest] = obj;
		    }
                    /* A nested object whose container did not load (a
                       vanished vnum) is kept loose rather than lost. */
                    if ( iNest > 0 && rgObjNest[iNest-1] == NULL )
                    {
                        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                            "Fread_obj: the container holding %d on %s is gone; kept loose.",
                            obj->pIndexData->vnum,
                            ch != NULL && ch->name != NULL ? ch->name : "(nobody)" );
                        log_string( log_buf );
                    }
                    if ( fread_to_stash && ch->pcdata != NULL
                      && ( iNest == 0 || rgObjNest[iNest-1] == NULL ) ) {
                       /* Kept at the altar: carried by nobody, in no
                          room, and weighing nothing on the character. */
                       obj->next_content    = ch->pcdata->stash;
                       ch->pcdata->stash    = obj;
                       obj->carried_by      = NULL;
                       obj->in_room         = NULL;
                       obj->in_obj          = NULL;
                    }
                    else if ( iNest == 0 || rgObjNest[iNest-1] == NULL ) {
                       obj->next_content =  ch->carrying;
                       ch->carrying      =  obj;
                       obj->carried_by   =  ch;
                       obj->in_room      =  NULL;
                       obj->in_obj       =  NULL;
                       ch->carry_number  += get_obj_number(obj);
                       ch->carry_weight  += get_obj_weight(obj);
                    }
                    else
                    {
                         OBJ_DATA *obj_to;
                         obj_to = rgObjNest[iNest-1];
                         obj->next_content  = obj_to->contains;
                         obj_to->contains   = obj;
                         obj->in_obj        = obj_to;
                         obj->in_room       = NULL;
                         obj->carried_by    = NULL;
                         for (; obj_to != NULL; obj_to = obj_to->in_obj ) {
                           if ( obj_is_extension_bag( obj_to ) )
                             break;
                           if (obj_to -> carried_by != NULL) {
                             obj_to->carried_by->carry_number +=
                                get_obj_number(obj);
                             obj_to->carried_by->carry_weight +=
                                get_obj_weight(obj);
                           }
                         }
                    }
		    return;
		}
	    }
	    break;

	case 'I':
	    KEY( "ItemType",	obj->item_type,		(sh_int)(fread_number( fp )) );
	    KEY( "Ityp",	obj->item_type,		(sh_int)(fread_number( fp )) );
	    break;

	case 'L':
	    KEY( "Level",	obj->level,		(sh_int)(fread_number( fp )) );
	    KEY( "Lev",		obj->level,		(sh_int)(fread_number( fp )) );
	    break;

	case 'N':
	    KEYS( "Name",	obj->name );

	    if ( !str_cmp( word, "Nest" ) )
	    {
		int nest = fread_number( fp );

		/* One Nest a record. A second pointed another slot at this
		   same unfinished object, so it became its own container and
		   the carry-weight walk up its in_obj chain never ended: one
		   damaged file hung the game at that player's name (review,
		   2026-11-10). Refused before any slot moves; a reader with
		   no trap keeps the first. */
		if ( fNest )
		{
		    fread_obj_refuse( "has an object record with two nests" );
		    bug( "Fread_obj: a second Nest %d ignored.", nest );
		}
		else if ( nest < 0 || nest >= MAX_NEST )
		{
		    bug( "Fread_obj: bad nest %d.", nest );
		}
		else
		{
		    iNest = nest;
		    rgObjNest[iNest] = obj;
		    fNest = true;
		}
		fMatch = true;
	    }
	    break;

   	case 'O':
	    if ( !str_cmp( word,"Oldstyle" ) )
	    {
		if (obj->pIndexData != NULL && obj->pIndexData->new_format)
		    make_new = true;
		fMatch = true;
	    }
	    break;

	case 'R':
	    KEY( "Repd",	obj->number_repair,	(sh_int)(fread_number(fp)));
	    break;

	case 'S':
	    KEYS( "ShortDescr",	obj->short_descr );
	    KEYS( "ShD",		obj->short_descr );

	    if ( !str_cmp( word, "Spell" ) )
	    {
		int iValue;
		int sn;

		iValue = fread_number( fp );
		sn     = skill_lookup( fread_word( fp ) );
		if ( iValue < 0 || iValue > 3 )
		{
		    bug( "Fread_obj: bad iValue %d.", iValue );
		}
		else if ( sn < 0 )
		{
		    bug( "Fread_obj: unknown skill.", 0 );
		}
		else
		{
		    obj->value[iValue] = sn;
		}
		fMatch = true;
		break;
	    }

	    break;

	case 'T':
	    KEY( "Timer",	obj->timer,		(sh_int)(fread_number( fp )) );
	    KEY( "Time",	obj->timer,		(sh_int)(fread_number( fp )) );
	    if(!str_cmp(word,"Trap") )
	    {
	      int trap_vnum = fread_number(fp);
	      MOB_INDEX_DATA *trap_mob = get_mob_index(trap_vnum);
	      /* One captive a bottle: every save writes at most one Trap.
	         A second made another mobile and overwrote obj->trapped,
	         leaving the first registered and pointing at the bottle
	         after it was freed (review, 2026-11-12). Refused before
	         anything is made, as two Nests are; a reader with no trap
	         keeps the first and makes nothing. */
	      if (obj->trapped != NULL)
	      {
	          fread_obj_refuse( "has an object record with two traps" );
	          bug("fread_obj: a second trap %d ignored", trap_vnum);
	      }
	      else if (trap_mob != NULL)
	          char_to_obj(create_mobile(trap_mob), obj);
	      else
	          bug("fread_obj: bad trap vnum %d", trap_vnum);
	      fMatch = true;
	    }
	    break;

	case 'V':
	    if ( !str_cmp( word, "Values" ) || !str_cmp(word,"Vals"))
	    {
		obj->value[0]	= fread_number( fp );
		obj->value[1]	= fread_number( fp );
		obj->value[2]	= fread_number( fp );
		obj->value[3]	= fread_number( fp );
		/* A Vnum may not have come first, or matched nothing. */
		if (obj->item_type == ITEM_WEAPON && obj->value[0] == 0
		&&  obj->pIndexData != NULL)
		   obj->value[0] = obj->pIndexData->value[0];
		fMatch		= true;
		break;
	    }

	    if ( !str_cmp( word, "Val" ) )
	    {
		obj->value[0] 	= fread_number( fp );
		obj->value[1]	= fread_number( fp );
		obj->value[2] 	= fread_number( fp );
		obj->value[3]	= fread_number( fp );
		obj->value[4]	= fread_number( fp );
		if(obj->item_type == ITEM_WEAPON && (obj->value[1] > 20 || obj->value[2] > 20))
		{
		  char buf[MAX_STRING_LENGTH];

                  snprintf(buf, sizeof(buf), "BOGUS! %s has bad weapon %s", ch->name, obj->name);
		  wizinfo(buf,LEVEL_IMMORTAL);
		  log_string(buf);
		}
		fMatch = true;
		break;
	    }

	    if ( !str_cmp( word, "Vnum" ) )
	    {
		int vnum;

		vnum = fread_number( fp );
		/* One identity a record: a second Vnum is a damaged record,
		   and rewriting the first made the object another one (or
		   none) under the count create_object had raised. */
		if ( vnum_seen )
		{
		    fread_obj_refuse( "has an object record with two vnums" );
		    bug( "Fread_obj: a second vnum %d ignored.", vnum );
		    fMatch = true;
		    break;
		}
		vnum_seen = true;
		if ( get_obj_index( vnum ) == NULL
		&&   retired_object_replacement( vnum ) != 0 )
		{
		    vnum = retired_object_replacement( vnum );
		    swapped = true;
		}
		if ( ( obj->pIndexData = get_obj_index( vnum ) ) == NULL )
		    bug( "Fread_obj: bad vnum %d.", vnum );
		else
		    fVnum = true;
		fMatch = true;
		break;
	    }
	    break;

	case 'W':
	    KEY( "WearFlags",	obj->wear_flags,	(sh_int)(fread_number( fp )) );
	    KEY( "WeaF",	obj->wear_flags,	(sh_int)(fread_number( fp )) );
	    KEY( "WearLoc",	obj->wear_loc,		(sh_int)(fread_number( fp )) );
	    KEY( "Wear",	obj->wear_loc,		(sh_int)(fread_number( fp )) );
	    KEY( "Weight",	obj->weight,		(sh_int)(fread_number( fp )) );
	    KEY( "Wt",		obj->weight,		(sh_int)(fread_number( fp )) );
	    break;

	}

	if ( !fMatch )
	{
	    bug( "Fread_obj: no match.", 0 );
	    fread_to_eol( fp );
	}
    }
}
