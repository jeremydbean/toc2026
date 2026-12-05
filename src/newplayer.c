/*
 * New-player notices: the file half (owner, 2026-12-04: "i want to know
 * when new players finish playing and a summary of their play").
 *
 * playlog.c (newplayer_notice) decides whose sitting is told and writes
 * what it came to as "key: value" lines under NEWPLAYER_HEADER. This puts
 * each into its own file in notify/, in the game's working directory
 * (area/), written aside and renamed into place so a reader never sees
 * half of one. The game never touches the network: the dashboard
 * (webadmin/newplayer_notify.py) sends each file by email or webhook, as
 * /etc/toc/web.env says, and removes it. With nothing configured there,
 * the files wait, at most NOTICE_MAX of them.
 *
 * notify/ is the owner's alone: it is in no state sync, and the deploy's
 * rsync leaves it be (deploy/windows-vm/toc-deploy, toc_sync_area.sh).
 */

#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "merc.h"

#define NOTICE_DIR      "notify"
#define NOTICE_MAX      200

static int notice_waiting( void )
{
    DIR *dir = opendir( NOTICE_DIR );
    struct dirent *de;
    int n = 0;

    if ( dir == NULL )
        return 0;
    while ( ( de = readdir( dir ) ) != NULL )
        if ( de->d_name[0] != '.' )
            n++;
    closedir( dir );
    return n;
}

/* `name` is already cleaned (letters, the game's own name rules). */
void newplayer_spool( const char *name, const char *how, const char *text )
{
    static unsigned int seq;
    static time_t full_said;
    char path[256], temp[280], buf[MAX_STRING_LENGTH];
    FILE *fp;

    if ( name == NULL || name[0] == '\0' || text == NULL )
        return;
    if ( mkdir( NOTICE_DIR, 0700 ) != 0 && errno != EEXIST )
    {
        bug( "newplayer_spool: notify/ could not be made.", 0 );
        return;
    }
    if ( notice_waiting() >= NOTICE_MAX )
    {
        if ( current_time - full_said > 3600 )
        {
            log_string( "newplayer_spool: notify/ is full; nothing is sending "
                        "the notices (see webadmin/newplayer_notify.py)." );
            full_said = current_time;
        }
        return;
    }

    snprintf( path, sizeof(path), NOTICE_DIR "/%ld-%s-%u.txt",
              (long) current_time, name, seq );
    snprintf( temp, sizeof(temp), NOTICE_DIR "/.%ld-%s-%u.tmp",
              (long) current_time, name, seq );
    seq++;
    if ( ( fp = fopen( temp, "w" ) ) == NULL )
    {
        bug( "newplayer_spool: a notice could not be written.", 0 );
        return;
    }
    fputs( text, fp );
    if ( temp_file_commit( fp, temp, path ) )
    {
        snprintf( buf, sizeof(buf), "New player notice: %s (%s).", name,
                  how != NULL ? how : "?" );
        log_string( buf );
    }
}
