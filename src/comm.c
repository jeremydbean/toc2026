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
 * Thanks to abaddon for proof-reading our comm.c and pointing out bugs.  *
 * Save methods, walker                                                   *
 * *
 * ROM 2.4 is copyright 1993-1998 Russ Taylor                             *
 * ROM has been brought to you by the ROM consortium                      *
 * Russ Taylor (rtaylor@hypercube.org)                                *
 * Gabrielle Taylor (gtaylor@hypercube.org)                           *
 * Brian Moore (zump@rom.org)                                         *
 * By using this code, you have agreed to follow the terms of the         *
 * ROM license, in the file Rom24/doc/rom.license                         *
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
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <arpa/telnet.h>
#include <stddef.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <poll.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
/*
 * Unconditional, like the other POSIX sys/ headers above. It must not be
 * guarded on `unix`: that macro is predefined by GCC only outside strict ISO
 * mode, and merc.h's fallback definition of it is 8 lines below this point.
 * Under the CMake build (-std=c17, no -Dunix) the guard was therefore false
 * here and true by the time notify_systemd() was compiled, leaving
 * struct sockaddr_un an incomplete type and breaking that build only.
 */
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <stdarg.h>
#include <time.h>

#include "merc.h"
#include "tcpkeep.h"
#include "interp.h"
#include "telnet_proto.h"
#include "db.h"
#include "dnsasync.h"
#include "dungeon.h"
#include "dungeon_autotune.h"
#include "web_char.h"

#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif

#ifndef O_NDELAY
#define O_NDELAY O_NONBLOCK
#endif

/*
 * Signal handling.
 * Apollo has a problem with __attribute(atomic) in signal.h,
 * I dance around it.
 */
#if defined(apollo)
#define __attribute(x)
#endif

#if defined(unix)
#include <signal.h>
#endif

#if defined(apollo)
#undef __attribute
#endif

/*
 * Socket and TCP/IP stuff.
 */
#if     defined(macintosh) || defined(MSDOS)
const   char    echo_off_str    [] = { '\0' };
const   char    echo_on_str     [] = { '\0' };
const   char    go_ahead_str    [] = { '\0' };
#else
const   char    echo_off_str    [] = { (char)IAC, (char)WILL, (char)TELOPT_ECHO, '\0' };
const   char    echo_on_str     [] = { (char)IAC, (char)WONT, (char)TELOPT_ECHO, '\0' };
const   char    go_ahead_str    [] = { (char)IAC, (char)GA, '\0' };
#endif

static int clamp_size_to_int( size_t value );
static int strlen_to_int( const char *text );
static void safe_strcpy( char *dest, size_t dest_size, const char *src );
static void safe_strcat( char *dest, size_t dest_size, const char *src );
static const char *wizinfo_possessive( const CHAR_DATA *ch );

/*
 * OS-dependent declarations.
 */
#if     defined(_AIX)
#include <sys/select.h>
int     accept          ( int s, struct sockaddr *addr, int *addrlen );
int     bind            ( int s, struct sockaddr *name, int namelen );
void    bzero           ( char *b, int length );
int     getpeername     ( int s, struct sockaddr *name, int *namelen );
int     getsockname     ( int s, struct sockaddr *name, int *namelen );
int     gettimeofday    ( struct timeval *tp, struct timezone *tzp );
int     listen          ( int s, int backlog );
int     setsockopt      ( int s, int level, int optname, void *optval,
			    int optlen );
int     socket          ( int domain, int type, int protocol );
#endif

#if     defined(apollo)
#include <unistd.h>
void    bzero           ( char *b, int length );
#endif

#if     defined(__hpux)
int     accept          ( int s, void *addr, int *addrlen );
int     bind            ( int s, const void *addr, int addrlen );
void    bzero           ( char *b, int length );
int     getpeername     ( int s, void *addr, int *addrlen );
int     getsockname     ( int s, void *name, int *namelen );
int     gettimeofday    ( struct timeval *tp, struct timezone *tzp );
int     listen          ( int s, int backlog );
int     setsockopt      ( int s, int level, int optname,
				const void *optval, int optlen );
int     socket          ( int domain, int type, int protocol );
#endif

#if     defined(interactive)
#include <net/errno.h>
#include <sys/fnctl.h>
#endif

#if     defined(macintosh)
#include <console.h>
#include <fcntl.h>
#include <unix.h>
struct  timeval
{
	time_t  tv_sec;
	time_t  tv_usec;
};
#if     !defined(isascii)
#define isascii(c)              ( (c) < 0200 )
#endif
static  long                    theKeys [4];

int     gettimeofday            ( struct timeval *tp, void *tzp );
#endif

#if     defined(MIPS_OS)
extern  int             errno;
#endif

#if     defined(MSDOS)
int     gettimeofday            ( struct timeval *tp, void *tzp );
int     kbhit                   ( void );
#endif

#if     defined(NeXT)
int     close           ( int fd );
int     fcntl           ( int fd, int cmd, int arg );
#if     !defined(htons)
u_short htons           ( u_short hostshort );
#endif
#if     !defined(ntohl)
u_long  ntohl           ( u_long hostlong );
#endif
int     read            ( int fd, char *buf, int nbyte );
int     select          ( int width, fd_set *readfds, fd_set *writefds,
			    fd_set *exceptfds, struct timeval *timeout );
int     write           ( int fd, char *buf, int nbyte );
#endif

#if     defined(sequent)
int     accept          ( int s, struct sockaddr *addr, int *addrlen );
int     bind            ( int s, struct sockaddr *name, int namelen );
int     close           ( int fd );
int     fcntl           ( int fd, int cmd, int arg );
int     getpeername     ( int s, struct sockaddr *name, int *namelen );
int     getsockname     ( int s, struct sockaddr *name, int *namelen );
int     gettimeofday    ( struct timeval *tp, struct timezone *tzp );
#if     !defined(htons)
u_short htons           ( u_short hostshort );
#endif
int     listen          ( int s, int backlog );
#if     !defined(ntohl)
u_long  ntohl           ( u_long hostlong );
#endif
int     read            ( int fd, char *buf, int nbyte );
int     select          ( int width, fd_set *readfds, fd_set *writefds,
			    fd_set *exceptfds, struct timeval *timeout );
int     setsockopt      ( int s, int level, int optname, caddr_t optval,
			    int optlen );
int     socket          ( int domain, int type, int protocol );
int     write           ( int fd, char *buf, int nbyte );
#endif

/*
 * This includes Solaris Sys V as well.
 */
#if defined(sun)
int     accept          ( int s, struct sockaddr *addr, int *addrlen );
int     bind            ( int s, struct sockaddr *name, int namelen );
void    bzero           ( char *b, int length );
int     close           ( int fd );
int     getpeername     ( int s, struct sockaddr *name, int *namelen );
int     getsockname     ( int s, struct sockaddr *name, int *namelen );
int     gettimeofday    ( struct timeval *tp, struct timezone *tzp );
int     listen          ( int s, int backlog );
int     read            ( int fd, char *buf, int nbyte );
int     select          ( int width, fd_set *readfds, fd_set *writefds,
			    fd_set *exceptfds, struct timeval *timeout );
#if !defined(__svr4__)
int     setsockopt      ( int s, int level, int optname, void *optval,
			    int optlen );
#endif
int     socket          ( int domain, int type, int protocol );
int     write           ( int fd, char *buf, int nbyte );
#endif

#if defined(ultrix)
int     accept          ( int s, struct sockaddr *addr, int *addrlen );
int     bind            ( int s, struct sockaddr *name, int namelen );
void    bzero           ( char *b, int length );
int     close           ( int fd );
int     getpeername     ( int s, struct sockaddr *name, int *namelen );
int     getsockname     ( int s, struct sockaddr *name, int *namelen );
int     gettimeofday    ( struct timeval *tp, struct timezone *tzp );
int     listen          ( int s, int backlog );
int     read            ( int fd, char *buf, int nbyte );
int     select          ( int width, fd_set *readfds, fd_set *writefds,
			    fd_set *exceptfds, struct timeval *timeout );
int     setsockopt      ( int s, int level, int optname, void *optval,
			    int optlen );
int     socket          ( int domain, int type, int protocol );
int     write           ( int fd, char *buf, int nbyte );
#endif


/*
 * Global variables.
 */
DESCRIPTOR_DATA * descriptor_list;
DESCRIPTOR_DATA * d_next;
FILE * fpReserve;

/*
 * fpReserve is a spare descriptor held open so that writing a file can
 * always get one: it is closed just before the write and reopened
 * after.  Close it through here.  When a reopen failed the handle was
 * NULL, and fclose(NULL) crashes; when a path returned between the close
 * and the reopen, the next fclose closed the same FILE twice.  Clearing
 * the pointer makes both of those a no-op.
 */
void reserve_release( void )
{
    if ( fpReserve != NULL )
    {
        fclose( fpReserve );
        fpReserve = NULL;
    }
}
bool                god;

struct weapon_type
{
    const char *name;
    sh_int *gsn;
};

static const struct weapon_type weapon_table[] =
{
    { "sword",   &gsn_sword },
    { "dagger",  &gsn_dagger },
    { "mace",    &gsn_mace },
    { "axe",     &gsn_axe },
    { "flail",   &gsn_flail },
    { "whip",    &gsn_whip },
    { "polearm", &gsn_polearm },
    { "spear",   &gsn_spear },
    { NULL,       NULL }
};
bool                merc_down;
bool                wizlock;
bool                newlock;
char                str_boot_time[MAX_INPUT_LENGTH];
/* Numeric boot time; MSSP reports uptime as a Unix timestamp. */
time_t              boot_time_stamp;
time_t              current_time;

#if defined(unix)
static volatile sig_atomic_t shutdown_signal_received = 0;
/*
 * A clean shutdown closes every descriptor, and close_socket cannot
 * otherwise tell that from a player's link dropping. Recording a restart
 * as 'linkdead' would make every release look like a connection fault in
 * the login history.
 */
static bool shutting_down = FALSE;
static int tls_control = -1;
static TLS_PEER_LIST tls_peers;
#endif


/*
 * Local functions.
 */
static int init_socket_bound    ( int port, const char *bind_address, const char *label );
int     init_socket             ( int port );
static void tls_log_reject      ( const NET_ADDR *peer, const char *reason );
static void tls_header_sweep    ( void );
DESCRIPTOR_DATA *new_descriptor ( int control );
void    init_descriptors        ( int control );
static bool init_descriptor     ( int control );
bool    read_from_descriptor    ( DESCRIPTOR_DATA *d );
bool    read_from_buffer        ( DESCRIPTOR_DATA *d );
static bool split_typed_commands( DESCRIPTOR_DATA *d );
void    stop_idling             ( CHAR_DATA *ch );
void    nanny                   ( DESCRIPTOR_DATA *d, char *argument );
bool    process_output          ( DESCRIPTOR_DATA *d, bool fPrompt );
void    handle_input            ( DESCRIPTOR_DATA *d );
void    access_lookup           ( DESCRIPTOR_DATA *d );
bool    check_parse_name        ( char *name );
bool    check_reconnect         ( DESCRIPTOR_DATA *d, char *name, bool fConn );
static void wizinfo_same_host   ( DESCRIPTOR_DATA *d, CHAR_DATA *ch );
static void creator_arrives_unseen ( CHAR_DATA *ch );
bool    check_playing           ( DESCRIPTOR_DATA *d, char *name );
bool    write_to_descriptor     ( DESCRIPTOR_DATA *d, const char *txt, int length );
static bool check_ban           ( DESCRIPTOR_DATA *d, int type );
static int  weapon_lookup       ( const char *name );
void    log_auth                ( DESCRIPTOR_DATA *d );
void    process_web_admin_queue ( void );
static void run_web_command    ( char *argument, const char *label, int rank, const char *result_id );
static bool web_capture_take   ( DESCRIPTOR_DATA *d, const char *txt, int length );
static void process_web_admin_action ( char *line );
void    write_prompt            ( DESCRIPTOR_DATA *d );
static const char default_prompt[] = "%C<%hhp %mm %vmv>%c ";

/* do_prompt shows this, and builds on it when extending an unset prompt. */
const char *default_prompt_text( void )
{
    return default_prompt;
}
static void prompt_append_text( char *buf, size_t buflen, const char *text );
static void prompt_append_number( char *buf, size_t buflen, long value );
static long prompt_exp_to_level( CHAR_DATA *owner );

/*
 * Other local functions (OS-dependent).
 */
#if defined(macintosh) || defined(MSDOS)
void    game_loop_mac_msdos     ( void );
#endif

#if defined(unix)
void    game_loop_unix          ( int control );
static void handle_shutdown_signal( int signal_number );
static void process_shutdown_signal( void );
static int notify_systemd       ( const char *state );
#endif


#if defined(unix)
static int notify_systemd( const char *state )
{
    const char *socket_path;
    struct sockaddr_un address;
    socklen_t address_length;
    size_t path_length;
    int fd;
    int result;

    socket_path = getenv( "NOTIFY_SOCKET" );
    if ( socket_path == NULL || socket_path[0] == '\0' )
        return 0;

    path_length = strlen( socket_path );
    if ( path_length >= sizeof(address.sun_path) )
    {
        errno = ENAMETOOLONG;
        return -1;
    }

    memset( &address, 0, sizeof(address) );
    address.sun_family = AF_UNIX;
    if ( socket_path[0] == '@' )
    {
        address.sun_path[0] = '\0';
        memcpy( address.sun_path + 1, socket_path + 1, path_length - 1 );
        address_length = (socklen_t)( offsetof( struct sockaddr_un, sun_path )
                                   + path_length );
    }
    else
    {
        memcpy( address.sun_path, socket_path, path_length + 1 );
        address_length = (socklen_t)( offsetof( struct sockaddr_un, sun_path )
                                   + path_length + 1 );
    }

    fd = socket( AF_UNIX, SOCK_DGRAM, 0 );
    if ( fd < 0 )
        return -1;

    result = (int)sendto( fd, state, strlen(state), 0,
                          (struct sockaddr *)&address, address_length );
    close( fd );
    return result < 0 ? -1 : 1;
}


static void handle_shutdown_signal( int signal_number )
{
    shutdown_signal_received = signal_number;
}


static void process_shutdown_signal( void )
{
    DESCRIPTOR_DATA *d;
    DESCRIPTOR_DATA *d_next_local;
    CHAR_DATA *player;
    LIST_ITERATOR iter;
    char buf[MAX_STRING_LENGTH];
    int signal_number;

    signal_number = (int)shutdown_signal_received;
    if ( signal_number == 0 )
        return;

    shutdown_signal_received = 0;
    shutting_down = TRUE;
    snprintf( buf, sizeof(buf),
              "Received signal %d; saving players and shutting down.",
              signal_number );
    log_string( buf );

    /* Link-dead players and switched immortals also need a final save. */
    FOR_EACH_CHARACTER(iter, player)
    {
        if ( !IS_NPC(player) && player->level >= 1 )
            save_char_obj( player );
    }

    for ( d = descriptor_list; d != NULL; d = d_next_local )
    {
        d_next_local = d->next;
        close_socket( d );
    }

    merc_down = TRUE;
}
#endif


/*
 * Password-free play from the website (webadmin/portal_api.py). A signed-in
 * account that proved a character's password asks for a single-use ticket;
 * the web bridge then sends, right after its PROXY header,
 *
 *     WEBLOGIN <secret> <Name>
 *
 * where <secret> is 64 hex digits made fresh at every boot and written to
 * area/.weblogin.secret (mode 0600, readable by the dashboard, which runs as
 * the same user). It is honoured only on a connection that sent a PROXY
 * header -- which the game takes only over loopback -- and only with this
 * boot's secret; a wrong one is logged and the connection closed.
 */
#define WEBLOGIN_SECRET_FILE  ".weblogin.secret"
#define WEBLOGIN_SECRET_BYTES 32
#define WEBLOGIN_SECRET_HEX   ( WEBLOGIN_SECRET_BYTES * 2 )

static char weblogin_secret[WEBLOGIN_SECRET_HEX + 1];

static void weblogin_init_secret( void )
{
    static const char hex[] = "0123456789abcdef";
    unsigned char raw[WEBLOGIN_SECRET_BYTES];
    size_t got = 0;
    size_t idx;
    int fd;

    weblogin_secret[0] = '\0';
    fd = open( "/dev/urandom", O_RDONLY );
    if ( fd < 0 )
    {
        bug( "weblogin_init_secret: cannot open /dev/urandom", 0 );
        return;
    }
    while ( got < sizeof(raw) )
    {
        ssize_t n = read( fd, raw + got, sizeof(raw) - got );

        if ( n <= 0 )
            break;
        got += (size_t) n;
    }
    close( fd );
    if ( got != sizeof(raw) )
    {
        bug( "weblogin_init_secret: short read from /dev/urandom", 0 );
        return;
    }
    for ( idx = 0; idx < WEBLOGIN_SECRET_BYTES; idx++ )
    {
        weblogin_secret[idx * 2]     = hex[( raw[idx] >> 4 ) & 0x0f];
        weblogin_secret[idx * 2 + 1] = hex[raw[idx] & 0x0f];
    }
    weblogin_secret[WEBLOGIN_SECRET_HEX] = '\0';
    memset( raw, 0, sizeof(raw) );

    fd = open( WEBLOGIN_SECRET_FILE ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0600 );
    if ( fd < 0 )
    {
        bug( "weblogin_init_secret: cannot write the secret file", 0 );
        weblogin_secret[0] = '\0';
        return;
    }
    if ( write( fd, weblogin_secret, WEBLOGIN_SECRET_HEX ) != (ssize_t) WEBLOGIN_SECRET_HEX
      || write( fd, "\n", 1 ) != 1
      || close( fd ) != 0
      || rename( WEBLOGIN_SECRET_FILE ".tmp", WEBLOGIN_SECRET_FILE ) != 0 )
    {
        unlink( WEBLOGIN_SECRET_FILE ".tmp" );
        weblogin_secret[0] = '\0';
        bug( "weblogin_init_secret: cannot write the secret file", 0 );
    }
}

/* Constant time, so the comparison says nothing about how much matched. */
static bool weblogin_secret_matches( const char *supplied )
{
    unsigned char diff = 0;
    size_t idx;

    if ( supplied == NULL || weblogin_secret[0] == '\0'
      || strlen( supplied ) != WEBLOGIN_SECRET_HEX )
        return FALSE;
    for ( idx = 0; idx < WEBLOGIN_SECRET_HEX; idx++ )
        diff |= (unsigned char) ( supplied[idx] ^ weblogin_secret[idx] );
    return diff == 0;
}

/*
 * The name a WEBLOGIN line carries, into name_out, when its secret is this
 * boot's; FALSE for a wrong secret or a line with no name.
 */
static bool weblogin_parse( const char *line, char *name_out, size_t name_size )
{
    char secret[WEBLOGIN_SECRET_HEX + 2];
    size_t len = 0;

    line += 9;  /* "WEBLOGIN " */
    while ( *line == ' ' )
        line++;
    while ( line[len] != '\0' && line[len] != ' ' && len + 1 < sizeof(secret) )
    {
        secret[len] = line[len];
        len++;
    }
    secret[len] = '\0';
    line += len;
    while ( *line == ' ' )
        line++;
    if ( !weblogin_secret_matches( secret ) || *line == '\0' )
        return FALSE;
    toc_strlcpy( name_out, line, name_size );
    name_out[strcspn( name_out, " \r\n" )] = '\0';
    return name_out[0] != '\0';
}


int main( int argc, char **argv )
{
    time_t now_time;
    int port;
    int control;
    bool validate_only;

    /*
     * Init time.
     */
    time( &now_time );
    current_time = now_time;
    toc_strlcpy( str_boot_time, ctime( &current_time ), sizeof(str_boot_time) );
    boot_time_stamp = current_time;

    /*
     * Macintosh console initialization.
     */
#if defined(macintosh)
    console_options.nrows = 31;
    cshow( stdout );
    ccommand( &console_options );
#endif

    /*
     * Reserve one channel for our use.
     */
    if ( ( fpReserve = fopen( NULL_FILE, "r" ) ) == NULL )
    {
	perror( NULL_FILE );
	exit( 1 );
    }

    /* Phase 4: tools/dungeon_report.py --autotune checks a proposed
       tuning.live.dat with the game's own rules before writing it
       (dungeon_autotune.c). Nothing is booted. */
    if ( argc == 4 && !strcmp( argv[1], "--dungeon-tune-check" ) )
        exit( dungeon_tune_check_files( argv[2], argv[3] ) ? 0 : 1 );

    if ( argc == 2 && !strcmp( argv[1], "--dump-creation-data" ) )
        exit( web_dump_creation_data( stdout ) ? 0 : 1 );

    /*
     * Get the port number.
     */
    port = 9000;
    validate_only = false;
    if ( argc > 1 )
    {
        if ( !strcmp( argv[1], "--check-area" )
          || !strcmp( argv[1], "--validate" ) )
        {
            validate_only = true;
            if ( argc > 2 )
            {
                fprintf( stderr, "Usage: %s [port #|--check-area|--validate]\n", argv[0] );
                exit( 1 );
            }
        }
	else if ( !is_number( argv[1] ) )
	{
	    fprintf( stderr, "Usage: %s [port #|--check-area|--validate]\n", argv[0] );
	    exit( 1 );
	}
	else if ( !parse_int( argv[1], 1025, 65535, &port ) )
	{
	    fprintf( stderr, "Port number must be from 1025 to 65535.\n" );
	    exit( 1 );
	}
    }

    if ( validate_only )
    {
        boot_db( );
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                  "Validation OK: areas=%d mobs=%d objects=%d rooms=%d active_mobs=%d.",
                  top_area, top_mob_index, top_obj_index, top_room,
                  mobile_count );
        log_string( log_buf );
        exit( 0 );
    }

    /*
     * Run the game.
     */
#if defined(macintosh) || defined(MSDOS)
    boot_db( );
    log_string( "Merc is ready to rock." );
    game_loop_mac_msdos( );
#endif

#if defined(unix)
    control = init_socket( port );
    {
        const char *tls_env = getenv( "TOC_TLS_BACKEND_PORT" );
        if ( tls_env != NULL && tls_env[0] != '\0' )
        {
            uint16_t tls_port = 0;

            if ( !proxy_parse_tcp_port( tls_env, strlen( tls_env ), &tls_port )
              || (int)tls_port == port )
            {
                fprintf( stderr, "Init_socket: TOC_TLS_BACKEND_PORT '%s' is invalid\n",
                         tls_env );
                close( control );
                exit( 1 );
            }
            tls_peer_list_parse( getenv( "TOC_TLS_PEERS" ), &tls_peers );
            tls_control = init_socket_bound( (int)tls_port, "127.0.0.1", "TLS bind address" );
        }
    }
    boot_db( );
    playlog_boot( );        /* the crash recorder, once the world is up */
    spellup_boot_check( );  /* Hermie, if the restart put mortals off */
    player_archive_dormant( );   /* characters not seen in two years */
    notes_follow_renames( );     /* a rename a crash cut short (renames.c) */
    bug_replies_post( );         /* notes answering BUG, TYPO and IDEA */
    player_serial_boot( );       /* every file's serial, before anyone logs in */
    hero_records_backfill( );    /* the plaque's and tablet's fields */
    conn_guard_boot( );     /* players' addresses, read before the loop */
    login_lock_boot( );     /* lockouts a reboot must not forget */
    /* Passwords: our SHA-512 crypt against its specification's vectors.
       If it fails, nothing is written in SHA-512 and DES goes on. */
    if ( password_sha512_ok( ) )
        log_string( "Passwords: SHA-512 crypt self-test passed." );
    else
        bug( "Passwords: SHA-512 crypt self-test FAILED; passwords stay DES.", 0 );
    /* The recovery ledger: restore receipts and player identities. */
    recovery_boot( );
    /* Player corpses a restart would have lost, made again (corpses.c). */
    corpse_registry_boot( );
    /* Dungeon runs the last stop left open, closed as a crash (dungeon.c). */
    dungeon_boot_recover( );
    /* Restores asked for through git (restores.c). */
    restores_boot( );
    /* This boot's secret for password-free logins from the website. */
    weblogin_init_secret( );
    snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "ROM is ready to rock on port %d.", port );
    log_string( log_buf );
    if ( tls_control >= 0 )
    {
        const char *tls_env = getenv( "TOC_TLS_BACKEND_PORT" );
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                  "TLS backend listener on 127.0.0.1:%s (%d allowed peer%s).",
                  tls_env != NULL ? tls_env : "?",
                  tls_peers.count, tls_peers.count == 1 ? "" : "s" );
        log_string( log_buf );
    }
    if ( notify_systemd( "READY=1\nSTATUS=Accepting MUD connections" ) < 0 )
        perror( "systemd ready notification" );
    game_loop_unix( control );
    notify_systemd( "STOPPING=1\nSTATUS=Saving players and shutting down" );
    /* Every player's corpse as it lies, for the next boot. */
    corpse_registry_flush_all( );
    close ( control );
    if ( tls_control >= 0 )
    {
        close( tls_control );
        tls_control = -1;
    }
#endif

    /*
     * That's all, folks.
     */
    log_string( "Normal termination of game." );
    exit( 0 );
    return 0;
}


#if defined(unix)
const char *conn_kind_name( CONN_KIND kind )
{
    switch ( kind )
    {
    case CONN_TLS:    return "tls";
    case CONN_BRIDGE: return "web";
    default:          return "direct";
    }
}

/* Rate-limited refusal log for the TLS backend listener (one line per peer
   per 60-second window) so a misconfigured or noisy local peer cannot flood
   the log. Never prints untrusted input bytes. */
#define TLS_REJECT_LOG_SECS  60
#define TLS_REJECT_LOG_SLOTS 16

static void tls_log_reject( const NET_ADDR *peer, const char *reason )
{
    static struct
    {
        NET_ADDR addr;
        time_t   last;
        long     suppressed;
    } slots[TLS_REJECT_LOG_SLOTS];
    int i;
    int slot = -1;
    int oldest = 0;
    char addr_buf[NET_ADDR_TEXT];

    if ( peer == NULL || peer->family == 0 )
        toc_strlcpy( addr_buf, "(unknown)", sizeof(addr_buf) );
    else
        net_addr_text( peer, addr_buf, sizeof(addr_buf) );

    for ( i = 0; i < TLS_REJECT_LOG_SLOTS; i++ )
    {
        if ( peer != NULL && peer->family != 0 && net_addr_equal( &slots[i].addr, peer ) )
        {
            slot = i;
            break;
        }
        if ( slots[i].addr.family == 0 && slot < 0 )
            slot = i;
        if ( slots[i].last < slots[oldest].last )
            oldest = i;
    }
    if ( slot < 0 )
        slot = oldest;

    if ( peer != NULL && peer->family != 0
      && net_addr_equal( &slots[slot].addr, peer )
      && slots[slot].last > 0
      && current_time - slots[slot].last < TLS_REJECT_LOG_SECS )
    {
        slots[slot].suppressed++;
        return;
    }

    if ( slots[slot].suppressed > 0 && peer != NULL && net_addr_equal( &slots[slot].addr, peer ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                  "TLS backend: refused %s: %s (%ld suppressed).",
                  addr_buf, reason, slots[slot].suppressed );
    }
    else
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                  "TLS backend: refused %s: %s.",
                  addr_buf, reason );
    }
    log_string( log_buf );

    if ( peer != NULL && peer->family != 0 )
    {
        slots[slot].addr = *peer;
        slots[slot].last = current_time;
        slots[slot].suppressed = 0;
    }
}

static int init_socket_bound( int port, const char *bind_address, const char *label )
{
    static struct sockaddr_in sa_zero;
    struct sockaddr_in sa;
    int x = 1;
    int fd;

    if ( ( fd = socket( AF_INET, SOCK_STREAM, 0 ) ) < 0 )
    {
	perror( "Init_socket: socket" );
	exit( 1 );
    }

    /* Modern check for setting SO_REUSEADDR */
    if ( setsockopt( fd, SOL_SOCKET, SO_REUSEADDR,
	(char *) &x, sizeof(x) ) < 0 )
    {
	perror( "Init_socket: SO_REUSEADDR" );
	close(fd);
	exit( 1 );
    }

    /*
     * SO_LINGER ensures that the socket is closed cleanly and quickly.
     */
    {
	struct linger ld;

	ld.l_onoff  = 1;
	/* Darwin rejects excessively large linger values. */
	ld.l_linger = 30;

	if ( setsockopt( fd, SOL_SOCKET, SO_LINGER,
	(char *) &ld, sizeof(ld) ) < 0 )
	{
	    perror( "Init_socket: SO_LINGER" );
	    close(fd);
	    exit( 1 );
	}
    }

    if ( port <= 0 || port > USHRT_MAX )
    {
        fprintf( stderr, "Init_socket: invalid port %d\n", port );
        close( fd );
        exit( 1 );
    }

    sa              = sa_zero;
    sa.sin_family   = AF_INET;
    sa.sin_port     = htons( (unsigned short)port );

    /*
     * TOC_BIND_ADDRESS keeps the game on one interface -- 127.0.0.1 for
     * a native install meant for this computer only, as Docker's port
     * binding does for the container. Unset, it listens everywhere, as
     * it always has. A value that is not an IPv4 address is refused
     * rather than quietly widened to every interface.
     */
    if ( bind_address != NULL && bind_address[0] != '\0'
      && inet_pton( AF_INET, bind_address, &sa.sin_addr ) != 1 )
    {
        fprintf( stderr, "Init_socket: %s '%s' is not an IPv4 address\n",
                 label != NULL ? label : "bind address", bind_address );
        close( fd );
        exit( 1 );
    }

    /* Use generic casting to struct sockaddr * to avoid strict-aliasing warnings */
    if ( bind( fd, (struct sockaddr *) &sa, sizeof(sa) ) < 0 )
    {
	perror("Init_socket: bind" );
	close(fd);
	exit( 1 );
    }

    /*
     * The queue the kernel keeps for us, and a socket that never blocks
     * (review, 2026-11-12). A backlog of three let a burst of four clients
     * -- the live tests open every client before logging any in, and a
     * reconnect storm after a restart does the same -- fill it: macOS reset
     * the next connection and Linux left it without a greeting, while the
     * game loop took one a pass. SOMAXCONN, and init_descriptors() taking
     * every waiting connection in one pass, which needs accept() to say
     * "none left" rather than wait for the next.
     */
    if ( listen( fd, SOMAXCONN ) < 0 )
    {
	perror("Init_socket: listen" );
	close(fd);
	exit( 1 );
    }

    if ( fcntl( fd, F_SETFL, fcntl( fd, F_GETFL, 0 ) | O_NONBLOCK ) == -1 )
    {
	perror("Init_socket: O_NONBLOCK" );
	close(fd);
	exit( 1 );
    }

    return fd;
}

int init_socket( int port )
{
    return init_socket_bound( port, getenv( "TOC_BIND_ADDRESS" ), "TOC_BIND_ADDRESS" );
}
#endif


#if defined(macintosh) || defined(MSDOS)
void game_loop_mac_msdos( void )
{
    struct timeval last_time;
    struct timeval now_time;
    static DESCRIPTOR_DATA dcon;

    gettimeofday( &last_time, NULL );
    time( &current_time );

    /*
     * New_descriptor analogue.
     */
    dcon.descriptor     = 0;
    dcon.connected      = CON_GET_NAME;
    dcon.host           = str_dup( "localhost" );
    dcon.outsize        = 2000;
    dcon.outbuf         = alloc_mem( dcon.outsize );
    dcon.next           = descriptor_list;
    dcon.showstr_head   = NULL;
    dcon.showstr_point  = NULL;
    descriptor_list     = &dcon;

    /*
     * Send the greeting.
     */
    {
	extern char * help_greeting;
	if ( help_greeting[0] == '.' )
	    write_to_buffer( &dcon, help_greeting+1, 0 );
	else
	    write_to_buffer( &dcon, help_greeting  , 0 );
    }

    /* Main loop */
    while ( !merc_down )
    {
	/*
	 * Process input.
	 */
	for ( ; ; )
	{
	    char c;
	    int ch;

	    if ( kbhit( ) )
	    {
		ch = getchar( );
		if ( ch == EOF )
		    break;
		c = ch;
		if ( c == '\n' || c == '\r' )
		{
		    dcon.inbuf[dcon.incomm] = '\0';
		    dcon.incomm = 0;
		    if ( dcon.inbuf[0] != '\0' )
			break;
		}
		else if ( dcon.incomm < MAX_INPUT_LENGTH - 2 )
		{
		    dcon.inbuf[dcon.incomm] = c;
		    dcon.incomm++;
		}
	    }
	}

	/*
	 * Autonomous game motion.
	 */
	update_handler( );

	/*
	 * Output.
	 */
	if ( process_output( &dcon, TRUE ) == FALSE )
	    dcon.outtop = 0;

	/*
	 * Synchronize to a clock.
	 * Busy wait (blargh).
	 */
	for ( ; ; )
	{
	    int time_to_sleep;
	    gettimeofday( &now_time, NULL );
	    time_to_sleep = ((1000000 / PULSE_PER_SECOND) -
		(now_time.tv_usec - last_time.tv_usec) -
		(now_time.tv_sec  - last_time.tv_sec ) * 1000000);
	    if ( time_to_sleep <= 0 )
		break;
	}

        gettimeofday( &last_time, NULL );
        time( &current_time );
    }

    return;
}
#endif


#if defined(unix)
/*
 * Save whoever a connection being dropped was playing. Only a connection
 * in the game holds the character: one at the login prompts holds the copy
 * read from disk at the name prompt, and writing that back put the file as
 * it stood then over everything saved since -- type a name, wait for the
 * character to give something away and quit, hang up, and the file had it
 * back (audit, 2026-10-22). A switched player is saved as themselves.
 */
static void save_dropped_player( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *who;

    if ( d == NULL || d->connected != CON_PLAYING )
        return;

    who = d->original != NULL ? d->original : d->character;
    if ( who != NULL && who->level >= 1 )
        save_char_obj( who );
}

/*
 * A connection's first line (nanny, CON_GET_NAME, after a PROXY header has
 * named the real address): only now is it worth a log line and a hostname
 * lookup, so a scanner that connects and hangs up costs neither. The
 * lookup runs on dnsasync.c's thread; dns_collect gives the answer back.
 */
static long dns_next_serial;
long        dns_stale_results;   /* names whose connection had gone: DNS */

/* A NET_ADDR as the resolver takes it: its length, or 0 for none. */
static socklen_t net_addr_sockaddr( const NET_ADDR *a, struct sockaddr_storage *addr )
{
    struct sockaddr_in *four = (struct sockaddr_in *) addr;
    struct sockaddr_in6 *six = (struct sockaddr_in6 *) addr;

    memset( addr, 0, sizeof(*addr) );
    if ( a->family == 4 )
    {
        four->sin_family = AF_INET;
        memcpy( &four->sin_addr, a->b, 4 );
        return sizeof(*four);
    }
    if ( a->family == 6 )
    {
        six->sin6_family = AF_INET6;
        memcpy( &six->sin6_addr, a->b, 16 );
        return sizeof(*six);
    }
    return 0;
}

/* The connection guard's question (connguard.c): this address's name, and
   whether it leads back. Asked whatever DNS ON/OFF says -- that switch is
   for the names staff see -- and only of an address that keeps connecting,
   a few times a day at most. False when nothing was queued. */
bool dns_check_name( const NET_ADDR *a )
{
    struct sockaddr_storage addr;
    socklen_t len;

    if ( a == NULL || ( len = net_addr_sockaddr( a, &addr ) ) == 0 )
        return FALSE;
    return dns_async_check( (struct sockaddr *) &addr, len ) != 0;
}

static void connection_spoke( DESCRIPTOR_DATA *d )
{
    struct sockaddr_storage addr;
    socklen_t len = 0;
    const char *opt;

    if ( d == NULL || d->host == NULL )
        return;
    if ( !is_loopback_ip( d->ip ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Sock.sinaddr:  %s (%s)",
                  d->addr_text, conn_kind_name( d->conn_kind ) );
        log_string( log_buf );
    }
    if ( !dns_lookup_enabled )
        return;
    opt = getenv( "TOC_DNS_LOOPBACK" );   /* the tests' way to look one up */
    if ( is_loopback_ip( d->ip ) && ( opt == NULL || opt[0] != '1' ) )
        return;

    if ( ( len = net_addr_sockaddr( &d->addr, &addr ) ) == 0 )
        return;
    d->dns_serial = ++dns_next_serial;
    if ( !dns_async_submit( d->dns_serial, (struct sockaddr *) &addr, len ) )
        d->dns_serial = 0;
}

/* A name the resolver found, as a host: letters, digits, dots, hyphens
   and underscores, or nothing -- a PTR record is the far end's to write. */
static bool host_name_clean( const char *name )
{
    const char *p;

    if ( name == NULL || name[0] == '\0' || strlen( name ) > 200 )
        return FALSE;
    for ( p = name; *p != '\0'; p++ )
        if ( !isalnum( (unsigned char) *p ) && *p != '.' && *p != '-' && *p != '_' )
            return FALSE;
    return TRUE;
}

/*
 * Each pulse, before input: the names the resolver found, each given to the
 * descriptor still waiting on it. A ban written against a host name is
 * asked again now -- the name prompt and the password asked it of the
 * address while the name was still on its way.
 */
static void dns_collect( void )
{
    char host[NI_MAXHOST];
    DESCRIPTOR_DATA *d;
    long serial;
    struct sockaddr_storage checked;
    int outcome;

    /* The guard's answers first: an address, its name, whether it leads back. */
    while ( dns_async_take_checked( &checked, host, sizeof(host), &outcome ) )
    {
        NET_ADDR a;

        memset( &a, 0, sizeof(a) );
        if ( checked.ss_family == AF_INET )
        {
            a.family = 4;
            memcpy( a.b, &( (struct sockaddr_in *) &checked )->sin_addr, 4 );
        }
        else if ( checked.ss_family == AF_INET6 )
        {
            a.family = 6;
            memcpy( a.b, &( (struct sockaddr_in6 *) &checked )->sin6_addr, 16 );
        }
        if ( a.family != 0 )
            conn_guard_name_checked( &a, host[0] != '\0' && host_name_clean( host ) ? host : NULL,
                                     outcome );
    }

    while ( dns_async_take( &serial, host, sizeof(host) ) )
    {
        for ( d = descriptor_list; d != NULL; d = d->next )
            if ( d->dns_serial == serial )
                break;
        if ( d == NULL )
            dns_stale_results++;
        if ( d == NULL || !host_name_clean( host ) )
            continue;
        d->dns_serial = 0;
        free_string( d->host );
        d->host = str_dup( host );
        d->host_resolved = TRUE;
        if ( check_ban( d, BAN_ALL ) )
        {
            snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                      "Banning access to %s (its name, %s, came after it connected).",
                      d->addr_text, d->host );
            log_string( log_buf );
            write_to_buffer( d, "Access denied.\n\r", 0 );
            if ( d->connected == CON_PLAYING )
                save_dropped_player( d );
            close_socket( d );
        }
    }
}

/*
 * Once a second: a connection that is not in the game and has sent nothing
 * for LOGIN_IDLE_SECS is closed. Nothing ever timed one out, so a scanner
 * could hold sockets open at the name prompt until the game ran out of
 * descriptors. Ten minutes covers anybody reading the creation screens.
 */
#define LOGIN_IDLE_SECS 600

static void login_idle_sweep( void )
{
    static time_t last;
    static long limit = -1;
    DESCRIPTOR_DATA *d, *d_after;   /* its own cursor: never the loop's global d_next */

    if ( current_time == last )
        return;
    last = current_time;
    if ( limit < 0 )
    {
        const char *opt = getenv( "TOC_LOGIN_IDLE_SECS" );

        limit = opt != NULL ? strtol( opt, NULL, 10 ) : 0;
        if ( limit <= 0 || limit > 86400 )
            limit = LOGIN_IDLE_SECS;
    }
    for ( d = descriptor_list; d != NULL; d = d_after )
    {
        d_after = d->next;
        if ( d->tls_awaiting_header )
            continue;
        if ( d->connected == CON_PLAYING || d->connected == CON_COPYOVER_RECOVER
        ||   d->input_at <= 0 || current_time - d->input_at < limit )
            continue;
        write_to_buffer( d, "\n\rNothing typed for a while -- connect again when you are ready.\n\r", 0 );
        d->guard_idle_closed = TRUE;    /* a client left open: never a strike */
        close_socket( d );
    }
}

/*
 * Close any TLS backend connection that did not deliver a complete strict
 * PROXY v1 header within TOC_TLS_HEADER_SECS (default 5 s) of accept.
 */
#define TLS_HEADER_SECS_DEFAULT 5

static void tls_header_sweep( void )
{
    static long limit_ms = -1;
    long now_ms;
    DESCRIPTOR_DATA *d, *d_after;

    if ( tls_control < 0 )
        return;
    if ( limit_ms < 0 )
    {
        const char *opt = getenv( "TOC_TLS_HEADER_SECS" );
        long secs = opt != NULL ? strtol( opt, NULL, 10 ) : 0;

        if ( secs <= 0 || secs > 60 )
            secs = TLS_HEADER_SECS_DEFAULT;
        limit_ms = secs * 1000L;
    }

    now_ms = monotonic_ms();
    for ( d = descriptor_list; d != NULL; d = d_after )
    {
        d_after = d->next;
        if ( !d->tls_awaiting_header )
            continue;
        if ( now_ms - d->tls_accept_ms < limit_ms )
            continue;
        tls_log_reject( &d->transport_addr, "PROXY header timed out" );
        d->guard_refused = TRUE;
        close_socket( d );
    }
}

/*
 * The loop's own clock: monotonic, never the wall clock (roadmap P7.3,
 * 2026-11-09). The pulse's sleep and the systemd watchdog's ping were both
 * measured on the wall clock, so a clock stepped back an hour -- NTP after
 * a long suspend, a mistaken date -- slept the game for that hour and
 * starved the watchdog until systemd killed it. Persisted times, the play
 * journal's epoch column and the holiday calendar keep current_time.
 */
static void loop_clock( struct timeval *tv )
{
#if defined(CLOCK_MONOTONIC)
    struct timespec ts;

    if ( clock_gettime( CLOCK_MONOTONIC, &ts ) == 0 )
    {
        tv->tv_sec  = ts.tv_sec;
        tv->tv_usec = (suseconds_t) ( ts.tv_nsec / 1000 );
        return;
    }
#endif
    gettimeofday( tv, NULL );
}

/* Milliseconds on that clock, for durations only (playlog_now_ms). */
long monotonic_ms( void )
{
    struct timeval tv;

    loop_clock( &tv );
    return (long) tv.tv_sec * 1000L + (long) ( tv.tv_usec / 1000 );
}

/*
 * The game loop's passes over the connections. A pulse runs them in
 * order -- poll and read, commands, update_handler, output -- and on a
 * frozen test clock loop_stall runs the same passes, without the update,
 * for a command that arrives between pulses.
 */

/* Poll every connection: new ones accepted, broken ones closed, what
   arrived read into their buffers; out_set says which may be written to.
   FALSE when a signal interrupted the poll: the caller tries again. */
static bool loop_poll_input( int control, fd_set *out_set )
{
    static struct timeval null_time;
    fd_set in_set;
    fd_set exc_set;
    DESCRIPTOR_DATA *d;
    int maxdesc;

        /*
         * Poll all active descriptors.
         */
        FD_ZERO( &in_set  );
        FD_ZERO( out_set );
	FD_ZERO( &exc_set );
	FD_SET( control, &in_set );
	maxdesc = control;
	if ( tls_control >= 0 )
	{
	    FD_SET( tls_control, &in_set );
	    maxdesc = UMAX( maxdesc, tls_control );
	}
	for ( d = descriptor_list; d; d = d->next )
	{
	    maxdesc = UMAX( maxdesc, d->descriptor );
	    FD_SET( d->descriptor, &in_set  );
	    FD_SET( d->descriptor, out_set );
	    FD_SET( d->descriptor, &exc_set );
	}

	if ( select( maxdesc+1, &in_set, out_set, &exc_set, &null_time ) < 0 )
	{
	    /* A signal (a debugger, a child's SIGCHLD) is no reason to end
	       the game: the sets are rebuilt next pulse (review, Dec 4,
	       2026). */
	    if ( errno == EINTR )
		return FALSE;
	    perror( "Game_loop: select: poll" );
	    exit( 1 );
	}

	/*
	 * New connection?
	 */
	if ( FD_ISSET( control, &in_set ) )
	    init_descriptors( control );
	if ( tls_control >= 0 && FD_ISSET( tls_control, &in_set ) )
	    init_descriptors( tls_control );

	/*
	 * Kick out the freaky folks.
	 */
	for ( d = descriptor_list; d != NULL; d = d_next )
	{
	    d_next = d->next;   
	    if ( FD_ISSET( d->descriptor, &exc_set ) )
	    {
		FD_CLR( d->descriptor, &in_set  );
		FD_CLR( d->descriptor, out_set );
		save_dropped_player( d );
		d->outtop       = 0;
		close_socket( d );
	    }
	}

	/*
	 * Process input.
	 */
	for ( d = descriptor_list; d != NULL; d = d_next )
	{
	    d_next = d->next;
	    d->fcommand = FALSE;

            if ( FD_ISSET( d->descriptor, &in_set ) )
            {
                if ( d->character != NULL )
                    d->character->timer = 0;
                if ( !read_from_descriptor( d ) )
		{
		    FD_CLR( d->descriptor, out_set );
		    save_dropped_player( d );
		    d->outtop   = 0;
                    close_socket( d );
                    continue;
                }
                if ( !desc_is_live( d ) )
                    continue;
            }

            if (d->character != NULL && d->character->pcdata != NULL
            &&  d->character->pcdata->dcount > 10)
            {
                save_dropped_player(d);
                close_socket(d);
            }
        }
    return TRUE;
}

/* A line a pass between pulses may run now: a whole line is waiting, and
   no lag holds it (lag counts down a pulse at a time, so a lagged line
   waits for the pulses as it always has). */
static bool loop_line_ready( const DESCRIPTOR_DATA *d )
{
    const char *p;

    if ( d->connected == CON_PLAYING && d->character != NULL
    &&   d->character->wait > 0 && !IS_IMMORTAL( d->character ) )
        return FALSE;
    if ( d->incomm[0] != '\0' )
        return TRUE;
    for ( p = d->inbuf; *p != '\0'; p++ )
        if ( *p == '\n' || *p == '\r' )
            return TRUE;
    return FALSE;
}

/* Each connection's next waiting line, run: one a connection a pass.
   fast, between pulses: only lines loop_line_ready allows. Returns how
   many lines ran. */
static int loop_run_commands( bool fast )
{
    DESCRIPTOR_DATA *d;
    int served = 0;

        /*
         * Process pending input lines.
         */
        for ( d = descriptor_list; d != NULL; d = d_next )
        {
            CHAR_DATA *ch;

            d_next = d->next;

            /* Between pulses, only a line that runs now (loop_stall). */
            if ( fast && !loop_line_ready( d ) )
                continue;

            if ( d->gmcp_login_state == 3 )
                gmcp_login_start( d );      /* a Mudlet login's name */
            if ( !read_from_buffer( d ) )
                continue;

            if ( d->incomm[0] == '\0' )
                continue;

            d->fcommand = TRUE;
            served++;
            /* Typed before the prompt now on screen: the client's echo is
               above that prompt, so the answer needs a line of its own. */
            d->answer_newline = d->prompts_at_input != d->prompts_sent;
            if ( d->connected == CON_PLAYING && d->character != NULL )
                afk_note_command( d->character, d->incomm );

            if ( d->connected != CON_PLAYING )
            {
                nanny( d, d->incomm );
                /* nanny may have closed the connection (a wrong password's
                   last try, QUIT at a prompt): close_socket released d, so
                   nothing of it is read or written after (review, Dec 4,
                   2026). A Mudlet login under way types its next line, or
                   says how it ended. */
                if ( !desc_is_live( d ) )
                    continue;
                if ( d->gmcp_login_state != 0 )
                    gmcp_login_after_nanny( d );
                d->incomm[0] = '\0';
                d->incomm_from_alias = FALSE;
                continue;
            }

            ch = d->character;
            if ( ch == NULL )
            {
                close_socket( d );
                continue;
            }

            stop_idling( ch );

            if ( ch->wait > 0 && !IS_IMMORTAL(ch) )
            {
                --ch->wait;
                if ( ch->wait > 0 )
                {
                    d->fcommand = FALSE;  /* No command executed; don't trigger prompt */
                    continue;
                }
            }

            /* Handle pager continuation. A line an alias queued is a
               command, not an answer to "[Hit Return to continue]": it
               ends the pager exactly as typing a command there would,
               and then runs, rather than being swallowed by it. */
            if ( d->showstr_point && !d->incomm_from_alias )
            {
                show_string( d, d->incomm );
            }
            else
            {
                if ( d->showstr_point )
                {
                    if ( d->showstr_head )
                    {
                        free_mem( d->showstr_head,
                            clamp_size_to_int( strlen(d->showstr_head) + 1u ) );
                        d->showstr_head = NULL;
                    }
                    d->showstr_point = NULL;
                }
                /* A typed line with semicolons is several commands; an
                   alias's own lines were split when it was expanded. */
                /* A build under way takes the typed line whole -- before
                   the split, since a description may hold a semicolon. */
                if ( oracle_dazed( ch, d->incomm ) )
                {
                    /* Back from the Oracle: refused and told why, not
                       held unanswered (oracle.c). */
                }
                else if ( !d->incomm_from_alias && build_wizard_active( ch ) )
                {
                    walkto_interrupt( ch, d->incomm );
                    build_wizard_input( ch, d->incomm );
                }
                /* The LEGACY wizard answers its own words (a number, an
                   ability, INFO, LIST, CONFIRM, SKIP, DONE...); anything
                   else -- QUIT among it -- goes on as a command below
                   (legacy.c). */
                else if ( !d->incomm_from_alias && legacy_wizard_takes( ch, d->incomm ) )
                {
                    walkto_interrupt( ch, d->incomm );
                }
                else if ( d->incomm_from_alias || split_typed_commands( d ) )
                {
                    /* Any command but WALKTO ends a walk under way. */
                    walkto_interrupt( ch, d->incomm );
                    interp_from_alias = d->incomm_from_alias;
                    afk_typed_mover = ch;       /* their own line: a step is play */
                    interpret( ch, d->incomm );
                    afk_typed_mover = NULL;
                    interp_from_alias = FALSE;
                }
            }
            /* QUIT, a deny or a reconnect elsewhere closes the connection
               it was typed on: d is released then, and left alone. */
            if ( !desc_is_live( d ) )
                continue;
            d->incomm[0] = '\0';
            d->incomm_from_alias = FALSE;
        }
    return served;
}

/* Whatever each connection has waiting, written out (with its prompt
   after a command). */
static void loop_write_output( fd_set *out_set )
{
    DESCRIPTOR_DATA *d;

	for ( d = descriptor_list; d != NULL; d = d_next )
	{
	    d_next = d->next;

	    /* A character, body or snooper already freed is caught, logged
	       and let go before anything follows it; a connection left with
	       no character is marked write_failed and closed just below
	       (memguard.c). */
	    memguard_descriptor_ok( d );

	    /* A write failed somewhere this pulse (write_to_buffer's
	       overflow flush, a telnet reply): close it here, where
	       nothing is holding it. */
	    if ( d->write_failed )
	    {
		save_dropped_player( d );
		d->outtop   = 0;
		close_socket( d );
		continue;
	    }

	    if ( ( d->fcommand || d->outtop > 0 )
	    &&   FD_ISSET( d->descriptor, out_set ) )
	    {
		if ( !process_output( d, TRUE ) )
		{
		    save_dropped_player( d );
		    d->outtop   = 0;
		    close_socket( d );
		}
	    }
	}
}

/* Whether the wait between pulses serves commands (loop_stall): only in
   a server started with TOC_TEST_FAST_INPUT=1, which tests/live_mud.py
   sets for a test world that asks for it (LiveMud(fast_input=True)) and
   nothing else does (tests/test_test_clock.py holds every start script,
   unit and deploy file to that). Off by default, even for tests: a real
   game never runs two of one connection's commands without a pulse
   between, and most tests were written against that (CI phase 2, Dec 4,
   2026: on for every test world, 9 of 167 modules failed). */
static bool loop_fast_input( void )
{
    static int mode = -1;       /* -1 unread, 0 off, 1 on */

    if ( mode < 0 )
    {
        const char *env = getenv( "TOC_TEST_FAST_INPUT" );

        mode = env != NULL && !strcmp( env, "1" );
        if ( mode == 1 )
            log_string( "TEST: commands are served between pulses (TOC_TEST_FAST_INPUT=1)" );
    }
    return mode == 1;
}

/*
 * The wait until the next pulse in a test world that asked for it
 * (loop_fast_input: TOC_TEST_FAST_INPUT=1). Waiting the whole quarter
 * second, a line a test sent sat until the next pulse: every command and every SYNC barrier
 * cost a pulse's wait, and the live suite spent most of its hours there
 * (CI audit, Dec 4, 2026). Here the wait watches the connections instead,
 * and a whole line that no lag holds runs at once: input, commands and
 * output as a pulse runs them, but no update_handler, so the pulses
 * themselves -- lag counting down, walking, the per-second bookkeeping,
 * Hyrule's crumbling floors -- and every update the world makes come at
 * the wall clock's pace exactly as before; a command only stops waiting
 * for the next one to begin. Never in a live game: neither switch is set
 * there.
 */
static void loop_stall( int control, const struct timeval *until )
{
    bool look_for_lines = TRUE;

    for ( ;; )
    {
        struct timeval now;
        struct timeval left;
        DESCRIPTOR_DATA *d;
        bool ready = FALSE;

        loop_clock( &now );
        left.tv_sec  = until->tv_sec  - now.tv_sec;
        left.tv_usec = until->tv_usec - now.tv_usec;
        while ( left.tv_usec < 0 )
        {
            left.tv_usec += 1000000;
            left.tv_sec  -= 1;
        }
        if ( left.tv_sec < 0 || ( left.tv_sec == 0 && left.tv_usec == 0 ) )
            return;

        if ( look_for_lines )
            for ( d = descriptor_list; d != NULL && !ready; d = d->next )
                ready = loop_line_ready( d );

        if ( !ready )
        {
            fd_set in_set;
            fd_set wait_out;
            int maxdesc = control;
            int found;

            FD_ZERO( &in_set );
            FD_ZERO( &wait_out );
            FD_SET( control, &in_set );
            if ( tls_control >= 0 )
            {
                FD_SET( tls_control, &in_set );
                maxdesc = UMAX( maxdesc, tls_control );
            }
            for ( d = descriptor_list; d != NULL; d = d->next )
            {
                maxdesc = UMAX( maxdesc, d->descriptor );
                /* A line already taken in (incomm) and held by lag:
                   read_from_descriptor reads nothing more until it runs,
                   so more input on the socket would wake this select at
                   once, every time, until the pulse -- a spin (review,
                   Dec 4, 2026). The pulse runs it. */
                if ( d->incomm[0] == '\0' )
                    FD_SET( d->descriptor, &in_set );
                /* Output waiting with no command to bring it -- a new
                   connection's greeting, written after this pass's poll
                   had already picked the writable sockets: written as
                   soon as the socket takes it, not at the next pulse. */
                if ( d->outtop > 0 )
                    FD_SET( d->descriptor, &wait_out );
            }
            found = select( maxdesc + 1, &in_set, &wait_out, NULL, &left );
            if ( found < 0 )
            {
                if ( errno == EINTR )
                    return;         /* a signal: the loop's top reads it */
                perror( "Game_loop: select: stall" );
                exit( 1 );
            }
            if ( found == 0 )
                return;             /* the pulse is due */
        }

        {
            fd_set out_set;

            time( &current_time );
            if ( !loop_poll_input( control, &out_set ) )
                return;
            /* Lines that would not run (lag, half a line) wait for the
               pulse or for more input; the select above, not a spin. */
            look_for_lines = loop_run_commands( TRUE ) > 0;
            loop_write_output( &out_set );
            /* A SHUTDOWN or REBOOT just typed: the loop's top ends the
               game now, not after more commands between pulses. */
            if ( merc_down )
                return;
        }
    }
}

void game_loop_unix( int control )
{
    struct timeval last_time;
    struct sigaction shutdown_action;
    long last_watchdog_ms;
    int webadmin_pulse = PULSE_PER_SECOND - 1;  /* the first pass reads it */

    signal( SIGPIPE, SIG_IGN );
    memset( &shutdown_action, 0, sizeof(shutdown_action) );
    shutdown_action.sa_handler = handle_shutdown_signal;
    sigemptyset( &shutdown_action.sa_mask );
    sigaction( SIGTERM, &shutdown_action, NULL );
    sigaction( SIGINT, &shutdown_action, NULL );
    loop_clock( &last_time );
    time( &current_time );
    last_watchdog_ms = monotonic_ms();

    /* Main loop */
    while ( !merc_down )
    {
        fd_set out_set;

        process_shutdown_signal();
        if ( merc_down )
            break;
        /* A pulse that runs past its quarter second is written down with
           where it went (playlog.c: input, update_handler's phases,
           output, the slowest command). */
        playlog_pulse_begin( );
        dns_collect( );
        login_idle_sweep( );
        tls_header_sweep( );
        conn_guard_tick( );

        if ( monotonic_ms() - last_watchdog_ms >= 10000L )
        {
            notify_systemd( "WATCHDOG=1" );
            last_watchdog_ms = monotonic_ms();
        }

#if defined(MALLOC_DEBUG)
        if ( malloc_verify( ) != 1 )
            abort( );
#endif

        /*
         * Reclaim list nodes that were removed while an iteration was walking
         * them. Safe here and only here: no FOR_EACH_CHARACTER/FOR_EACH_OBJECT
         * walk spans a pass of this loop.
         */
        flush_container_lists();
        recycle_flush();

        /*
         * Process any queued web-admin actions before polling descriptors:
         * once a second, not every pulse (performance pass, Dec 4, 2026:
         * the stat() of an empty queue was four a second). Every writer
         * waits seconds for an action to be picked up.
         */
        if ( ++webadmin_pulse >= PULSE_PER_SECOND )
        {
            webadmin_pulse = 0;
            process_web_admin_queue();
        }
        oracle_process_queries();


        if ( !loop_poll_input( control, &out_set ) )
            continue;
        loop_run_commands( FALSE );

        /*
         * Autonomous game motion.
         */
        update_handler( );

	/*
	 * Output.
	 */
	playlog_phase_enter( "output" );
	loop_write_output( &out_set );

	playlog_pulse_end( );

	/*
	 * Synchronize to a clock.
	 * Sleep( wait_time ) using select for the sleep.
         * This logic prevents busy-waiting and high CPU usage.
	 */
        {
            struct timeval now_time;
            struct timeval next_time;
            struct timeval stall_time;

            next_time = last_time;
            next_time.tv_usec += 1000000 / PULSE_PER_SECOND;
            while ( next_time.tv_usec >= 1000000 )
            {
                next_time.tv_usec -= 1000000;
                next_time.tv_sec  += 1;
            }

            loop_clock( &now_time );
            stall_time.tv_sec  = next_time.tv_sec  - now_time.tv_sec;
            stall_time.tv_usec = next_time.tv_usec - now_time.tv_usec;

            while ( stall_time.tv_usec < 0 )
            {
                stall_time.tv_usec += 1000000;
                stall_time.tv_sec  -= 1;
            }

            if ( ( stall_time.tv_sec > 0 || ( stall_time.tv_sec == 0 && stall_time.tv_usec > 0 ) )
            &&   loop_fast_input() )
            {
                loop_stall( control, &next_time );
            }
            else if ( stall_time.tv_sec > 0 || ( stall_time.tv_sec == 0 && stall_time.tv_usec > 0 ) )
            {
                if ( select( 0, NULL, NULL, NULL, &stall_time ) < 0 && errno != EINTR )
                {
                    perror( "Game_loop: select: stall" );
                    exit( 1 );
                }
            }
        }

        loop_clock( &last_time );
        time( &current_time );
    }

    return;
}
#endif


/*
 * Login throttling lives in loginlock.c (2026-11-06): a warning with every
 * wrong password, and lockouts that grow with each one in a week, kept
 * across reboots.
 */

/*
 * GMCP login (Mudlet's Char.Login, 2026-11-07). Mudlet answers our
 * Char.Login.Default with the profile's saved name and password; they are
 * typed for the player, a line at a time, through the ordinary prompts --
 * so every check a typed login meets (bans, the guard, lockouts, the
 * password's own rules, reconnects) is met, and nothing here decides who
 * gets in. The password waits on the descriptor only until the password
 * prompt takes it, and is wiped then, at the end and at close.
 */
void gmcp_login_forget( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;
    memset( d->gmcp_login_pw, 0, sizeof(d->gmcp_login_pw) );
    d->gmcp_login_account[0] = '\0';
    d->gmcp_login_state = 0;
}

/* line, then a newline, ahead of anything else waiting. */
static bool gmcp_login_type( DESCRIPTOR_DATA *d, const char *line )
{
    size_t len = strlen( line ), have = strlen( d->inbuf );

    if ( len + 1 + have >= sizeof(d->inbuf) - 2 )
        return false;
    memmove( d->inbuf + len + 1, d->inbuf, have + 1 );
    memcpy( d->inbuf, line, len );
    d->inbuf[len] = '\n';
    return true;
}

void gmcp_login_begin( DESCRIPTOR_DATA *d, const char *account, const char *password )
{
    const char *p;

    if ( d == NULL || account == NULL || password == NULL )
        return;
    /* Only at the name prompt, and only before the player starts typing. */
    if ( d->connected != CON_GET_NAME || d->gmcp_login_state != 0
      || d->incomm[0] != '\0' || d->inbuf[0] != '\0' )
    {
        gmcp_login_result( d, false, "Type your name to log in." );
        return;
    }
    for ( p = account; *p != '\0'; p++ )
        if ( !isalpha( (unsigned char)*p ) )
            break;
    if ( *p != '\0' || strlen( account ) > 12
      || strlen( password ) >= sizeof(d->gmcp_login_pw) - 2 )
    {
        gmcp_login_result( d, false, "That name cannot log in here: type it to see why." );
        return;
    }
    for ( p = password; *p != '\0'; p++ )
        if ( *p == '\n' || *p == '\r' )
        {
            gmcp_login_result( d, false, "That password cannot be typed for you." );
            return;
        }
    toc_strlcpy( d->gmcp_login_pw, password, sizeof(d->gmcp_login_pw) );
    toc_strlcpy( d->gmcp_login_account, account, sizeof(d->gmcp_login_account) );
    /* Typed at the top of the next input pass (gmcp_login_start): the
       read that carried this message writes its own bytes over the input
       buffer when it returns. */
    d->gmcp_login_state = 3;
}

/* The name, typed for the player, once the read is done with the buffer. */
void gmcp_login_start( DESCRIPTOR_DATA *d )
{
    if ( d == NULL || d->gmcp_login_state != 3 )
        return;
    if ( d->connected != CON_GET_NAME || d->incomm[0] != '\0' || d->inbuf[0] != '\0'
      || !gmcp_login_type( d, d->gmcp_login_account ) )
    {
        gmcp_login_forget( d );
        gmcp_login_result( d, false, "Type your name to log in." );
        return;
    }
    d->gmcp_login_account[0] = '\0';
    d->gmcp_login_state = 1;
}

/* After the line typed for the player has been read. */
void gmcp_login_after_nanny( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;
    if ( d->gmcp_login_state == 1 )
    {
        if ( d->connected == CON_GET_OLD_PASSWORD && d->gmcp_login_pw[0] != '\0'
          && gmcp_login_type( d, d->gmcp_login_pw ) )
        {
            memset( d->gmcp_login_pw, 0, sizeof(d->gmcp_login_pw) );
            d->gmcp_login_state = 2;
            return;
        }
        gmcp_login_forget( d );
        gmcp_login_result( d, false,
            d->connected == CON_CONFIRM_NEW_NAME
                ? "There is no character by that name yet: answer the game to make one."
                : "That name did not log in: see what the game said." );
        return;
    }
    if ( d->gmcp_login_state == 2 )
    {
        gmcp_login_forget( d );
        if ( d->connected == CON_READ_MOTD || d->connected == CON_READ_IMOTD
          || d->connected == CON_PLAYING || d->connected == CON_BREAK_CONNECT )
            gmcp_login_result( d, true, NULL );
        else
            gmcp_login_result( d, false, "The login did not finish: see what the game said." );
    }
}

/*
 * What a player is told the first time they log in after their password
 * moved to SHA-512 (owner, 2026-11-07, in colour: the unread-notes box's
 * frame). Nothing they type changes. Each row is padded to the box by
 * what shows, colour tokens taking no room.
 */
static void password_notice_row( char *out, size_t size, const char *text )
{
    int shown = 0;
    const char *p;
    char row[MAX_STRING_LENGTH];

    for ( p = text; *p != '\0'; p++ )
    {
        if ( *p == '{' && p[1] != '\0' && p[2] != '\0' )
        {
            p += 2;
            continue;
        }
        shown++;
    }
    /* The pad is 0 to 59 spaces, a precision on 59 of them, so the
       compiler sees the bound the box has. */
    snprintf( row, sizeof(row), "{0E|{00 %s%.*s{0E|{00\n\r", text,
              URANGE( 0, 59 - shown, 59 ),
              "                                                           " );
    toc_strlcat( out, row, size );
}

static void password_upgrade_notice( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    const char *rule = "{0E+------------------------------------------------------------+{00\n\r";

    if ( ch == NULL )
        return;
    snprintf( buf, sizeof(buf), "\n\r%s", rule );
    password_notice_row( buf, sizeof(buf), "{0DYour password is now kept with stronger encryption.{00" );
    password_notice_row( buf, sizeof(buf), "It moved to SHA-512 at this login. Nothing changes for you:" );
    password_notice_row( buf, sizeof(buf), "log in exactly as you always have." );
    password_notice_row( buf, sizeof(buf), "" );
    password_notice_row( buf, sizeof(buf), "For the full benefit, choose a new one with" );
    password_notice_row( buf, sizeof(buf), "{09PASSWORD <old> <new>{00 -- a new password counts every" );
    password_notice_row( buf, sizeof(buf), "character, not only the first eight." );
    toc_strlcat( buf, rule, sizeof(buf) );
    send_to_char( buf, ch );
}

/*
 * The SHA-512 hash CON_GET_OLD_PASSWORD made for an old DES password goes
 * on the character that has just come in -- only if it still holds the
 * hash the password was accepted against, so a password changed since is
 * never undone. A reconnect is in the game already: it is told and saved
 * now. A fresh login is told and saved once it stands in its room
 * (CON_READ_MOTD), since a character not yet placed is not saved.
 */
static void login_password_upgrade( DESCRIPTOR_DATA *d, CHAR_DATA *who )
{
    if ( d->pwd_upgrade_to[0] != '\0' && d->pwd_upgrade_from[0] != '\0'
      && who != NULL && !IS_NPC(who) && who->pcdata != NULL
      && who->pcdata->pwd != NULL
      && strcmp( who->pcdata->pwd, d->pwd_upgrade_from ) == 0
      && password_is_legacy( who->pcdata->pwd ) )
    {
        free_string( who->pcdata->pwd );
        who->pcdata->pwd = str_dup( d->pwd_upgrade_to );
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                  "Passwords: %s's password moved to SHA-512.", who->name );
        log_string( log_buf );
        if ( d->connected == CON_PLAYING && who->in_room != NULL )
        {
            password_upgrade_notice( d->character );
            save_char_obj( who );
        }
        else
            who->pcdata->pwd_upgraded = true;
    }
    memset( d->pwd_upgrade_from, 0, sizeof(d->pwd_upgrade_from) );
    memset( d->pwd_upgrade_to, 0, sizeof(d->pwd_upgrade_to) );
}

/*
 * A login that has finished: every check passed and the character is in
 * (or reconnected). Called only then (review of f1388da0, 2026-11-06): it
 * ran straight after the password matched the copy loaded at the name
 * prompt, so a login the file then refused -- the password had changed
 * meanwhile -- had already made its address a player's and cleared its
 * failures. And after creator_arrives_unseen, so the guard's notice that
 * names the character goes no lower than they can be seen.
 */
static void login_note_success( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *who;

    if ( d == NULL )
        return;
    who = d->original != NULL ? d->original : d->character;
    login_password_upgrade( d, who );
    if ( d->ip == 0 )
        return;

    /* A player's address: never limited by the connection guard while
       they keep logging in from it. */
    {
        char why[MAX_INPUT_LENGTH];

        snprintf( why, sizeof(why), "%s logged in from it",
                  who != NULL && who->name != NULL ? who->name : "a player" );
        conn_guard_trust( &d->addr, why, staff_notice_level( who, LEVEL_IMMORTAL ) );
    }

    login_lock_success( d, who );
}

/*
 * Whether the client on d has closed its end: a peek that reads nothing at
 * the end of the stream, or an error other than "nothing yet". Takes no
 * byte and never waits; the game loop closes such a descriptor itself on
 * its next read. The connection guard asks it so a connection already gone
 * is not counted as waiting at a prompt.
 */
bool descriptor_hung_up( DESCRIPTOR_DATA *d )
{
    char c;
    ssize_t got;

    if ( d == NULL || d->descriptor < 0 )
        return true;
#if defined(MSG_DONTWAIT)
    got = recv( d->descriptor, &c, 1, MSG_PEEK | MSG_DONTWAIT );
#else
    /* macOS hides MSG_DONTWAIT under _POSIX_C_SOURCE. Every accepted
       descriptor is already O_NONBLOCK (new_descriptor), so a plain peek
       never waits; one that is not is never peeked, and reads as still
       connected rather than holding the loop. */
    {
        int fl = fcntl( d->descriptor, F_GETFL, 0 );

        if ( fl == -1 || ( fl & O_NONBLOCK ) == 0 )
            return false;
    }
    got = recv( d->descriptor, &c, 1, MSG_PEEK );
#endif
    if ( got == 0 )
        return true;
    if ( got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR )
        return true;
    return false;
}

/*
 * Every connection waiting on the listening socket, in one pass (review,
 * 2026-11-12: one a pass, four passes a second, left a burst queued past
 * the backlog). At most ACCEPT_BURST_MAX, so a flood cannot hold the loop:
 * the rest wait for the next pass, and the connection guard still judges
 * each one in init_descriptor as it always did.
 */
#define ACCEPT_BURST_MAX 64

void init_descriptors( int control )
{
    int n;

    for ( n = 0; n < ACCEPT_BURST_MAX; n++ )
        if ( !init_descriptor( control ) )
            break;
}

/* True when accept() took a connection (whatever became of it), false
   when none was waiting or accept failed: the burst ends there. */
static bool new_descriptor_accepted;

static bool init_descriptor( int control )
{
    DESCRIPTOR_DATA *dnew;
    struct sockaddr_in sock;
    socklen_t size;

    size = sizeof(sock);
    getsockname( control, (struct sockaddr *) &sock, &size );
    new_descriptor_accepted = false;
    if ( ( dnew = new_descriptor( control ) ) == NULL )
        return new_descriptor_accepted;

    dnew->next      = descriptor_list;
    descriptor_list = dnew;

    /*
     * Connections on the TLS backend listener must arrive from a peer in
     * TOC_TLS_PEERS and deliver a strict PROXY v1 header before anything
     * else (guard/throttle checks, Telnet offers, and greeting all wait
     * until the real player address is known).
     */
    if ( dnew->listener == LISTENER_TLS )
    {
        if ( !tls_peer_list_has( &tls_peers, &dnew->transport_addr ) )
        {
            tls_log_reject( &dnew->transport_addr, "peer not in TOC_TLS_PEERS" );
            dnew->guard_refused = TRUE;
            close_socket( dnew );
            return true;
        }
        return true;
    }

    /*
     * The connection guard (connguard.c): an address no player uses that
     * is paused or flooding the port is refused here, before the greeting
     * and without a lookup (owner, 2026-11-13: a paused address used to be
     * let through, and only a new character refused).
     */
    {
        char guard_buf[MAX_INPUT_LENGTH];
        const char *refusal = conn_guard_admit( dnew, guard_buf, sizeof(guard_buf) );

        if ( refusal != NULL )
        {
            dnew->guard_refused = TRUE;
            if ( !dnew->guard_reset )
                write_to_buffer( dnew, refusal, 0 );
            close_socket( dnew );
            return true;
        }
    }

    /*
     * Refuse a throttled address before the greeting, so a guessing script
     * gets no oracle and no free work out of us.
     */
    if ( login_lock_remaining( dnew ) > 0 )
    {
        char throttle_buf[MAX_STRING_LENGTH];

        login_lock_refusal( dnew, throttle_buf, sizeof(throttle_buf) );
        write_to_buffer( dnew, throttle_buf, 0 );
        close_socket( dnew );
        return true;
    }

    /* Offer the telnet options we support before any text goes out. */
    telnet_offer_options( dnew );

    /*
     * Send the greeting.
     */
    {
	extern char * help_greeting;
	if ( help_greeting[0] == '.' )
	    write_to_buffer( dnew, help_greeting+1, 0 );
	else
	    write_to_buffer( dnew, help_greeting  , 0 );
    }

    return true;
}

/*
 * Modernized new_descriptor using getnameinfo instead of obsolete gethostbyaddr
 */
DESCRIPTOR_DATA *new_descriptor(int control) {
    static DESCRIPTOR_DATA d_zero;
    DESCRIPTOR_DATA *dnew;
    struct sockaddr_in sock;
    socklen_t size;
    int desc;

    size = sizeof(sock);
    if ((desc = accept(control, (struct sockaddr *)&sock, &size)) < 0) {
        /* The listening socket does not block: none left this pass is
           EAGAIN, and is no error. A connection its client gave up on
           before we took it is gone, and the next may still be waiting. */
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            return NULL;
        if (errno == ECONNABORTED) {
            new_descriptor_accepted = true;
            return NULL;
        }
        perror("New_descriptor: accept");
        return NULL;
    }
    new_descriptor_accepted = true;

    /*
     * The game loop waits with select(), whose sets hold descriptors below
     * FD_SETSIZE and nothing above: FD_SET on a larger one writes past the
     * set. Refuse it here, before it is ever a descriptor (review,
     * 2026-11-06). A player already in the game keeps their connection;
     * only a new one is turned away while the table is that full.
     */
    if ( desc >= FD_SETSIZE ) {
        static time_t said;

        if ( current_time - said >= 60 ) {
            said = current_time;
            log_string( "New_descriptor: refused a connection: descriptor past FD_SETSIZE." );
        }
        close( desc );
        return NULL;
    }

#if !defined(FNDELAY)
#define FNDELAY O_NDELAY
#endif

    if (fcntl(desc, F_SETFL, FNDELAY) == -1) {
        perror("New_descriptor: fcntl: FNDELAY");
        close(desc);
        return NULL;
    }

    /*
     * A connection must never linger at close. The listening socket sets
     * SO_LINGER for 30 seconds and accept() hands that to every
     * connection, so close() on one with output still unsent -- a client
     * dropped for not reading -- blocked the whole game for up to half a
     * minute, non-blocking socket or not (found in CI, 2026-10-26: the
     * game sat in close() after "stopped reading"). Off, close() returns
     * at once and the kernel finishes a clean close on its own.
     */
    {
        struct linger ld;

        ld.l_onoff  = 0;
        ld.l_linger = 0;
        if ( setsockopt( desc, SOL_SOCKET, SO_LINGER,
                         (char *) &ld, sizeof(ld) ) < 0 )
            perror( "New_descriptor: SO_LINGER" );
    }

    /*
     * Keep idle sessions alive through NAT.
     *
     * The game never times a player out for inactivity above LEVEL_IMMORTAL,
     * but a session that sends nothing for long enough is silently reaped by
     * a home router's NAT table, and the player comes back to find they went
     * link-dead while doing nothing wrong. Probing every couple of minutes
     * keeps the mapping alive, and still notices a genuinely dead peer within
     * a few minutes rather than never.
     */
    {
        int missing = 0;
        int failed = tcp_keepalive_set( desc, 120, 30, 4, &missing );

        /* Said once a boot: the same failure would otherwise come with
           every connection. */
        static bool keep_said;

        if ( ( failed || missing ) && !keep_said )
        {
            char kbuf[MAX_STRING_LENGTH];

            keep_said = true;
            snprintf( kbuf, sizeof(kbuf),
                      "New_descriptor: keepalive: failed 0x%x, not on this platform "
                      "0x%x (idle option %s): idle sessions may be dropped by NAT.",
                      (unsigned) failed, (unsigned) missing,
                      tcp_keepalive_idle_option() != NULL
                          ? tcp_keepalive_idle_option() : "none" );
            log_string( kbuf );
        }
    }

    /*
     * Cons a new descriptor.
     */
    dnew = descriptor_data_new();
    *dnew = d_zero;
    dnew->mem_magic = MEM_ALIVE_DESC;   /* recycle.c */
    dnew->descriptor = desc;
    dnew->connected = CON_GET_NAME;
    dnew->showstr_head = NULL;
    dnew->showstr_point = NULL;
    dnew->outsize = 2000;
    dnew->outbuf = alloc_mem(dnew->outsize);
    dnew->color = true;
    dnew->write_failed = FALSE;
    dnew->write_stalled_ms = 0;
    dnew->first_line_read = FALSE;
    dnew->input_at = current_time;
    dnew->listener = ( tls_control >= 0 && control == tls_control )
                     ? LISTENER_TLS : LISTENER_PUBLIC;
    dnew->conn_kind = ( dnew->listener == LISTENER_TLS )
                      ? CONN_TLS : CONN_DIRECT;
    dnew->tls_awaiting_header = ( dnew->listener == LISTENER_TLS );
    dnew->tls_hdr_len = 0;
    dnew->tls_accept_ms = monotonic_ms();

    size = sizeof(sock);
    if (getpeername(desc, (struct sockaddr *)&sock, &size) < 0) {
        perror("New_descriptor: getpeername");
        dnew->host = str_dup("(unknown)");
    } else {
        /*
         * The address is the host until a name comes back. The lookup used
         * to be made here, and getnameinfo blocks: every outside connection
         * froze every player for as long as the resolver took -- up to half
         * a second each, the play journal's stall rows showed, and nearly
         * all of them scanners that hang up at once (2026-11-06). It is made
         * now on another thread, and only for a connection that sends a
         * line (connection_spoke), so a silent probe costs no lookup.
         */
        net_addr_from_v4( sock.sin_addr.s_addr, &dnew->addr );
        dnew->transport_addr = dnew->addr;
        net_addr_text( &dnew->addr, dnew->addr_text, sizeof(dnew->addr_text) );
        dnew->host = str_dup( dnew->addr_text );
        dnew->ip = net_addr_guard_key( &dnew->addr );
    }

    return dnew;
}


void close_socket( DESCRIPTOR_DATA *dclose )
{
    CHAR_DATA *ch;
    char buf[MAX_STRING_LENGTH];

    /* A connection that never said a word is counted, not logged. An
       answer the resolver has yet to give goes to nobody. */
    conn_guard_closed( dclose );
    gmcp_login_forget( dclose );              /* no password left behind */
    dns_async_cancel( dclose->dns_serial );   /* still queued: never made */
    dclose->dns_serial = 0;

    if ( dclose->outtop > 0 )
	process_output( dclose, FALSE );

    /* Release the MCCP stream after the last buffer has gone out. */
    telnet_end_compression( dclose );

    if ( dclose->snoop_by != NULL )
    {
	write_to_buffer( dclose->snoop_by,
	    "Your victim has left the game.\n\r", 0 );
	SET_DESC_REF( dclose, snoop_by, NULL );
    }

    {
	DESCRIPTOR_DATA *d;

	for ( d = descriptor_list; d != NULL; d = d->next )
	{
	    if ( d->snoop_by == dclose )
		SET_DESC_REF( d, snoop_by, NULL );
	}
    }

    /*
     * A switched character -- a lycanthrope in were form -- has the mob in
     * dclose->character and the real player in dclose->original. Everything
     * below acts on `character', so a disconnect while transformed marked
     * the *mob* linkdead, left the body standing in the room with no
     * descriptor, and saved nothing: the player's whole session was rolled
     * back at their next login. Put them back in their own body first.
     */
    if ( dclose->original != NULL && dclose->character != NULL )
        do_return( dclose->character, "" );

    if ( ( ch = dclose->character ) != NULL )
    {
    snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Closing link to %s.", ch->name );
    log_string( log_buf );
	/*
	 * If ch is writing note or playing, just lose link otherwise
	 * weird stuff happens.
	 */
        if ( dclose->connected == CON_PLAYING )
        {
            act( "$n has lost $s link.", ch, NULL, NULL, TO_ROOM );
            snprintf(buf, sizeof(buf), "%s has lost %s link.",
                ch->name, wizinfo_possessive(ch));
            wizinfo( buf, staff_notice_level( ch, ch->level ) );
            if ( !IS_NPC(ch) && ch->pcdata != NULL
              && ch->pcdata->session_logon > 0 )
            {
                record_logout( ch->name, dclose->host,
                    shutting_down ? "shutdown" : "linkdead",
                    (long)(current_time - ch->pcdata->session_logon) );
                playlog_session( ch, shutting_down ? "shutdown" : "linkdead" );
            }
            /* Losing the link is leaving, as far as HISTORY cares:
               without this a dropped player would be shown everything
               said since their last clean quit. */
            if ( !IS_NPC(ch) && ch->pcdata != NULL )
                ch->pcdata->last_logout = (long)current_time;
            /* Nobody walks on without a link, or resumes on reconnecting. */
            walkto_clear( ch );
            /* Nor fights a DUEL (act_wiz.c). */
            duel_end( ch );
            build_wizard_clear( ch );
	    SET_DESC_REF( ch, desc, NULL );
	}
	else
	{
	    /*
	     * Logged in but dropped before playing -- at the MOTD, or partway
	     * through making a character (Dec 8, 2026): the "connect" or
	     * "new" row in logins.tsv was left open, and the website showed
	     * the player still connected. Close it as a dropped link.
	     */
	    if ( dclose->login_logged && !IS_NPC(ch) )
	        record_logout( ch->name, dclose->host,
	            shutting_down ? "shutdown" : "linkdead", 0 );
	    /*
	     * Not CON_PLAYING: this character never entered the game.
	     * It was loaded from disk at the name prompt and nothing
	     * has happened to it since, so there is nothing to write
	     * -- and writing anyway meant anybody who knew a name
	     * could rewrite that character's file by fumbling the
	     * password at the prompt.  Let it go instead.
	     */
	    CHAR_DATA *save_ch = dclose->original ? dclose->original : dclose->character;
	    free_char( save_ch );
	}
    }

    if ( d_next == dclose )
	d_next = d_next->next;   

    if ( dclose == descriptor_list )
    {
	descriptor_list = descriptor_list->next;
    }
    else
    {
	DESCRIPTOR_DATA *d;

	for ( d = descriptor_list; d && d->next != dclose; d = d->next )
	    ;
	if ( d != NULL )
	    d->next = dclose->next;
	else
	    bug( "Close_socket: dclose not found.", 0 );
    }

    /* One dropped for not reading is reset, not closed: its unsent
       output would otherwise sit in the kernel for a client that is not
       going to take it. */
    if ( dclose->write_failed || dclose->guard_reset )
    {
        struct linger ld;

        ld.l_onoff  = 1;
        ld.l_linger = 0;
        setsockopt( dclose->descriptor, SOL_SOCKET, SO_LINGER,
                    (char *) &ld, sizeof(ld) );
    }
    close( dclose->descriptor );
    free_string( dclose->host );
    /* The descriptor's buffers go now; new_descriptor allocates fresh
       ones, and these once leaked on every connection -- the healthcheck
       alone opens one every two minutes. */
    if ( dclose->outbuf != NULL )
        free_mem( dclose->outbuf, dclose->outsize );
    dclose->outbuf      = NULL;
    dclose->outtop      = 0;
    if ( dclose->showstr_head != NULL )
        free_mem( dclose->showstr_head,
            clamp_size_to_int( strlen(dclose->showstr_head) + 1u ) );
    dclose->showstr_head  = NULL;
    dclose->showstr_point = NULL;
    /* The descriptor itself is freed at the top of the next pass
       (recycle.c): the loop that closed it may still be holding it. */
    descriptor_data_release( dclose );
    return;
}


/*
 * Finish consuming a strict PROXY v1 header on a TLS backend connection:
 * update the canonical player address, run throttle and connection-guard
 * admission checks (never setting guard_proxied), log and resolve the
 * claimed address, then send Telnet offers and the greeting.
 *
 * Returns:
 *   1  header accepted, descriptor still live
 *  -1  header malformed/invalid (caller closes silently)
 *  -2  header valid, refused by throttle/guard and already closed
 */
static int tls_header_finish( DESCRIPTOR_DATA *d )
{
    PROXY_V1_HEADER hdr;
    char buf[MAX_STRING_LENGTH];

    d->tls_hdr[d->tls_hdr_len] = '\0';
    if ( !proxy_v1_parse_strict( d->tls_hdr, d->tls_hdr_len, &hdr ) )
    {
        tls_log_reject( &d->transport_addr, "missing or malformed PROXY v1 header" );
        d->guard_refused = TRUE;
        return -1;
    }

    d->tls_awaiting_header = FALSE;
    d->first_line_read = TRUE;
    d->conn_kind = CONN_TLS;
    /* Never set guard_proxied for TLS connections: strikes still apply. */
    d->addr = hdr.src;
    net_addr_text( &d->addr, d->addr_text, sizeof(d->addr_text) );
    free_string( d->host );
    d->host = str_dup( d->addr_text );
    d->host_resolved = FALSE;
    d->ip = net_addr_guard_key( &d->addr );

    if ( login_lock_remaining( d ) > 0 )
    {
        login_lock_refusal( d, buf, sizeof(buf) );
        write_to_buffer( d, buf, 0 );
        close_socket( d );
        return -2;
    }

    {
        const char *refusal = conn_guard_admit( d, buf, sizeof(buf) );
        if ( refusal != NULL )
        {
            d->guard_refused = TRUE;
            if ( !d->guard_reset )
                write_to_buffer( d, refusal, 0 );
            close_socket( d );
            return -2;
        }
    }

    connection_spoke( d );

    /* Offer Telnet options and send the greeting now that the header is done. */
    telnet_offer_options( d );
    {
        extern char * help_greeting;
        if ( help_greeting[0] == '.' )
            write_to_buffer( d, help_greeting + 1, 0 );
        else
            write_to_buffer( d, help_greeting, 0 );
    }

    /* Defensive: if Core.Supports was somehow noted already, offer now. */
    gmcp_maybe_offer_login( d );
    return 1;
}

/*
 * Accumulate bytes from raw[0..nRead-1] into d->tls_hdr until '\n' or the
 * 107-byte PROXY v1 cap is hit. Returns 0 (incomplete), 1 (accepted,
 * *consumed_out bytes eaten), -1 (malformed/oversized), or -2 (refused & closed).
 */
static int tls_header_read_bytes( DESCRIPTOR_DATA *d, const char *raw,
                                  size_t nRead, size_t *consumed_out )
{
    size_t i;

    *consumed_out = 0;
    for ( i = 0; i < nRead; i++ )
    {
        unsigned char c = (unsigned char)raw[i];

        if ( c == 0u || c >= 0x80u )
        {
            tls_log_reject( &d->transport_addr, "non-ASCII or NUL in PROXY header" );
            d->guard_refused = TRUE;
            return -1;
        }
        if ( d->tls_hdr_len >= PROXY_V1_MAX_LEN )
        {
            tls_log_reject( &d->transport_addr, "PROXY header exceeded 107 bytes" );
            d->guard_refused = TRUE;
            return -1;
        }
        d->tls_hdr[d->tls_hdr_len++] = (char)c;
        if ( c == '\n' )
        {
            *consumed_out = i + 1u;
            return tls_header_finish( d );
        }
    }

    *consumed_out = nRead;
    if ( d->tls_hdr_len >= PROXY_V1_MAX_LEN )
    {
        tls_log_reject( &d->transport_addr, "PROXY header exceeded 107 bytes" );
        d->guard_refused = TRUE;
        return -1;
    }
    return 0;
}

bool read_from_descriptor( DESCRIPTOR_DATA *d )
{
    int iStart;

    /* Hold horses if pending command already. */
    if ( d->incomm[0] != '\0' )
        return TRUE;

    /* Append to any partial input already accumulated in inbuf. */
    iStart = strlen_to_int( d->inbuf );

    if ( iStart >= (int)sizeof(d->inbuf) - 2 )
    {
        /* A full buffer with no line ending anywhere in it. Drop the
           partial line, not the connection: losing your link because you
           pasted something long is a worse outcome than losing the paste. */
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
            "%s input overflow, discarding partial line.", d->host );
        log_string( log_buf );
        write_to_buffer( d,
            "\n\rThat line was too long to read at all.  Try a shorter one.\n\r", 0 );
        d->inbuf[0] = '\0';
        d->alias_queued = 0;    /* whatever an alias queued went with it */
        iStart = 0;
    }

    for ( ; ; )
    {
        ssize_t nRead;
        char raw[MAX_INPUT_LENGTH];
        /* inbuf is 4 * MAX_INPUT_LENGTH and the loop used to fill a quarter
           of it, so a long paste overflowed space that was already there. */
        int space_left = (int)sizeof(d->inbuf) - 1 - iStart;

        if ( space_left <= 0 )
            break;

        /*
         * Read into a staging buffer and run it through the telnet filter
         * before it reaches the command buffer. Negotiation used to land in
         * the interpreter as garbage; see src/telnet_proto.c.
         */
        nRead = read( d->descriptor, raw,
            (size_t)UMIN( space_left, (int)sizeof(raw) ) );
        if ( nRead > 0 )
        {
            const char *app = raw;
            size_t app_len = (size_t)nRead;
            size_t kept;

            if ( d->tls_awaiting_header )
            {
                size_t consumed = 0;
                int st = tls_header_read_bytes( d, raw, (size_t)nRead, &consumed );

                if ( st == -1 )
                    return FALSE;
                if ( st == -2 )
                    return TRUE;
                if ( st == 0 )
                    continue;
                app = raw + consumed;
                app_len = (size_t)nRead - consumed;
                if ( app_len == 0u )
                    continue;
            }

            d->input_at = current_time;
            d->prompts_at_input = d->prompts_sent;
            kept = telnet_filter_input( d, app, app_len,
                                               d->inbuf + iStart,
                                               (size_t)space_left );
            iStart += (int)kept;

            /*
             * A read that was pure negotiation yields no application bytes.
             * Keep looping rather than treating it as a completed line.
             */
            if ( kept > 0
            &&   (d->inbuf[iStart-1] == '\n' || d->inbuf[iStart-1] == '\r') )
                break;

            if ( kept == 0 )
                break;
        }
        else if ( nRead == 0 )
        {
            /* Same reasoning as the connect line: a loopback probe
               closing is not news, and nor is a connection that never
               said a word -- the connection guard counts those into one
               hourly line (connguard.c). Anything else still is. */
            if ( d->tls_awaiting_header )
                d->guard_refused = TRUE;
            else if ( !is_loopback_ip( d->ip ) && d->first_line_read )
                log_string( "EOF encountered on read." );
            return FALSE;
        }
        else if ( errno == EWOULDBLOCK || errno == EAGAIN )
            break;
        else
        {
            perror( "Read_from_descriptor" );
            return FALSE;
        }
    }

    d->inbuf[iStart] = '\0';
    return TRUE;
}


/*
 * A line typed with semicolons is several commands: "n;kill orc". The
 * browser client always split them itself; a telnet client such as
 * Mudlet sent the line whole and was told "Huh?" (Alaric, 2026-10-04).
 * The rules are the browser's, in webadmin/static/command-sequence.js: a
 * semicolon inside quotes, or written \;, belongs to the command.
 *
 * The first command is left in d->incomm to run now; the rest go through
 * queue_alias_input, so lag falls between them as it does between lines
 * typed one at a time, and each is logged under its own name. A line
 * that defines an alias is never split -- its semicolons are the alias's
 * -- and neither is a command that takes a password.
 *
 * Returns FALSE when the line has been refused and must not run.
 */
#define TYPED_MAX_COMMANDS ALIAS_MAX_QUEUED

static bool typed_quote_can_open( const char *cur, size_t len )
{
    return len == 0 || isspace( (unsigned char)cur[len - 1] )
        || strchr( "([{=:,", cur[len - 1] ) != NULL;
}

static bool typed_line_whole( const char *line )
{
    static const char * const whole[] =
    {
        "alias", "unalias", "password", "resetpwd", "delete", "remort", "pkill", NULL
    };
    char word[MAX_INPUT_LENGTH];
    int i;

    /* ';' is GTELL's shortcut: ";on my way; wait" is one group tell. */
    while ( isspace( (unsigned char)*line ) )
        line++;
    if ( *line == ';' )
        return TRUE;

    one_argument_const( line, word );
    if ( strlen( word ) < 2 )
        return FALSE;
    for ( i = 0; whole[i] != NULL; i++ )
        if ( !str_prefix( word, whole[i] ) )
            return TRUE;
    return FALSE;
}

static bool split_typed_commands( DESCRIPTOR_DATA *d )
{
    static char cmds[TYPED_MAX_COMMANDS + 1][MAX_INPUT_LENGTH];
    char cur[MAX_INPUT_LENGTH];
    const char *s = d->incomm;
    size_t len = 0;
    char quote = '\0';
    int count = 0;
    size_t i;

    if ( strchr( s, ';' ) == NULL || typed_line_whole( s ) )
        return TRUE;

    for ( i = 0; ; i++ )
    {
        char c = s[i];

        if ( c == '\0' || ( c == ';' && quote == '\0' ) )
        {
            size_t start = 0;

            while ( len > 0 && isspace( (unsigned char)cur[len - 1] ) )
                len--;
            cur[len] = '\0';
            while ( isspace( (unsigned char)cur[start] ) )
                start++;
            if ( cur[start] != '\0' )
            {
                if ( count <= TYPED_MAX_COMMANDS )
                    toc_strlcpy( cmds[count], cur + start, MAX_INPUT_LENGTH );
                count++;
            }
            len = 0;
            if ( c == '\0' )
                break;
            continue;
        }

        if ( c == '\\' && s[i + 1] == ';' )
        {
            c = ';';
            i++;
        }
        else if ( quote != '\0' )
        {
            size_t back = 0;

            while ( back < i && s[i - 1 - back] == '\\' )
                back++;
            if ( c == quote && back % 2 == 0 )
                quote = '\0';
        }
        else if ( ( c == '\'' || c == '"' ) && typed_quote_can_open( cur, len ) )
            quote = c;

        if ( len < MAX_INPUT_LENGTH - 3 )
            cur[len++] = c;
    }

    if ( count == 0 )
    {
        d->incomm[0] = '\0';
        return FALSE;
    }

    if ( count > 1 )
    {
        if ( count - 1 + d->alias_queued > TYPED_MAX_COMMANDS
        ||   !queue_alias_input( d, cmds + 1, count - 1 ) )
        {
            char buf[MAX_STRING_LENGTH];

            snprintf( buf, sizeof(buf), "That is more commands than one line "
                      "may hold (%d at most); none of them ran.\n\r",
                      TYPED_MAX_COMMANDS );
            write_to_buffer( d, buf, 0 );
            d->incomm[0] = '\0';
            return FALSE;
        }
    }

    toc_strlcpy( d->incomm, cmds[0], sizeof(d->incomm) );
    return TRUE;
}

/*
 * Transfer one line from input buffer to input line.
 */
/*
 * A line typed at one of these prompts is a password, whole and exactly as
 * typed: '!' at its start is a letter of it, not "repeat the last command",
 * and it is never kept as the last command or counted against repeats
 * (review, 2026-11-09: PASSWORD accepted !Znewpass1, which login then
 * replaced with the line typed before it, and the password itself waited
 * in d->inlast for the first '!' typed in the game). GMCP-assisted logins
 * type at the same prompts, so they are covered alike.
 */
static bool descriptor_reads_password( const DESCRIPTOR_DATA *d )
{
    return d->connected == CON_GET_OLD_PASSWORD
        || d->connected == CON_GET_NEW_PASSWORD
        || d->connected == CON_CONFIRM_NEW_PASSWORD;
}

bool read_from_buffer( DESCRIPTOR_DATA *d )
{
    int i, j, k;
    bool from_alias;
    bool secret;

    /*
     * Hold horses if pending command already.
     */
    if ( d->incomm[0] != '\0' )
        return TRUE;

    /*
     * Look for at least one new line.
     */
    for ( i = 0; d->inbuf[i] != '\0' && d->inbuf[i] != '\n' && d->inbuf[i] != '\r'; i++ )
	;

    if ( d->inbuf[i] == '\0' )
	return FALSE;

    /* Alias lines are always the first in the buffer: queue_alias_input
       puts them there. */
    from_alias = ( d->alias_queued > 0 );
    if ( from_alias )
        d->alias_queued--;
    d->incomm_from_alias = from_alias;
    secret = descriptor_reads_password( d );

    /*
     * Canonical input processing.
     */
    for ( i = 0, k = 0; d->inbuf[i] != '\n' && d->inbuf[i] != '\r'; i++ )
    {
        if ( k >= MAX_INPUT_LENGTH - 2 )
        {
            char notice[MAX_INPUT_LENGTH];

            /* The first k characters are kept and go on to be executed, so
               say so: a bare "Line too long." reads like the whole thing
               was thrown away. */
            snprintf( notice, sizeof(notice),
                "\n\rThat was longer than %d characters; the rest was not sent.\n\r",
                MAX_INPUT_LENGTH - 2 );
            write_to_buffer( d, notice, 0 );

	    /* Skip the rest of the line, and only this line: the newline
	       is known to be there (checked above), and terminating the
	       buffer after it threw away every line queued behind -- an
	       alias's remaining commands, or the next thing typed. */
	    for ( ; d->inbuf[i] != '\0'; i++ )
	    {
		if ( d->inbuf[i] == '\n' || d->inbuf[i] == '\r' )
		    break;
	    }
            break;
        }

        if ( ( d->inbuf[i] == '\b' || d->inbuf[i] == 127 ) && k > 0 )
            --k;
        else if ( isprint((unsigned char)d->inbuf[i]) )
            d->incomm[k++] = d->inbuf[i];
    }

    /*
     * Finish off the line.
     */
    if ( k == 0 )
        d->incomm[k++] = ' ';
    d->incomm[k] = '\0';

    /*
     * Deal with bozos with #repeat 1000 ...
     *
     * Not for a line an alias queued: "n;n;n;n" is one thing the player
     * typed, and is bounded by ALIAS_MAX_COMMANDS. The alias itself,
     * typed over and over, is still counted like anything else typed.
     *
     * Nor for a step: a long corridor is "east" twenty-five times over,
     * and a client's walker sends it a step at a time. It forced a QUIT
     * mid-quest on two players walking to a quest target on 2026-10-25,
     * costing them the quest and the streak. A step is one command a
     * pulse like any other, and costs movement, so it floods nothing.
     */
    if ( !from_alias && !secret && ( k > 1 || d->incomm[0] == '!' )
      && door_direction_word( d->incomm ) < 0 )
    {
    	if ( d->incomm[0] != '!' && strcmp( d->incomm, d->inlast ) )
	{
	    d->repeat = 0;
	}
	else
	{
	    if ( ++d->repeat >= 25 )
	    {
                CHAR_DATA *actor;

                /*
                 * Staff repeat commands legitimately and constantly:
                 * walking a vnum range, loading a hundred objects,
                 * hammering `repop` while testing an area. Disconnecting
                 * an immortal for it is never the right answer, and it
                 * happens in the middle of the work.
                 */
                actor = ( d->original != NULL ) ? d->original : d->character;
                if ( actor != NULL && !IS_NPC(actor) && is_staff( actor ) )
                {
                    d->repeat = 0;
                }
                else
                {
                    snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                        "%s input spamming!", d->host );
                    log_string( log_buf );
                    write_to_buffer( d,
                        "\n\r*** PUT A LID ON IT!!! ***\n\r", 0 );
                    safe_strcpy( d->incomm, sizeof(d->incomm), "quit" );
                }
            }
        }
    }

    /*
     * Do '!' substitution. An alias's own commands are left out of it,
     * so '!' repeats the alias the player typed, not its last command;
     * so is a password (descriptor_reads_password).
     */
    if ( !from_alias && !secret )
    {
        if ( d->incomm[0] == '!' )
            safe_strcpy( d->incomm, sizeof(d->incomm), d->inlast );
        else
            safe_strcpy( d->inlast, sizeof(d->inlast), d->incomm );
    }

    /*
     * Shift the input buffer.
     */
    while ( d->inbuf[i] == '\n' || d->inbuf[i] == '\r' )
	i++;
    for ( j = 0; ( d->inbuf[j] = d->inbuf[i+j] ) != '\0'; j++ )
	;
    return TRUE;
}


/*
 * Put the rest of a multi-command alias at the front of the input buffer,
 * ahead of anything else already typed, so it runs next and one line per
 * pulse -- which is how lag (WAIT_STATE) comes to apply between them, just
 * as it does between lines the player types. All or nothing: a partly
 * queued alias is worse than a refused one. Returns FALSE when there is no
 * room, either in the buffer or under ALIAS_MAX_QUEUED.
 *
 * The lines come from alias_split, which leaves no line break or other
 * unprintable byte in them and keeps each short enough for
 * read_from_buffer.
 */
bool queue_alias_input( DESCRIPTOR_DATA *d,
                        char (*lines)[MAX_INPUT_LENGTH], int count )
{
    char queued[sizeof(d->inbuf)];
    size_t used = 0;
    size_t have;
    int n;

    if ( d == NULL || lines == NULL || count <= 0 )
        return TRUE;

    if ( d->alias_queued + count > ALIAS_MAX_QUEUED )
        return FALSE;

    for ( n = 0; n < count; n++ )
    {
        size_t len = strlen( lines[n] );

        if ( len == 0 || len > MAX_INPUT_LENGTH - 3 )
            return FALSE;
        if ( used + len + 1 >= sizeof(queued) )
            return FALSE;
        memcpy( queued + used, lines[n], len );
        used += len;
        queued[used++] = '\n';
    }

    have = strlen( d->inbuf );
    /* Leave read_from_descriptor its two bytes of headroom, or it would
       take a full buffer for an overlong line and throw it all away. */
    if ( have + used >= sizeof(d->inbuf) - 2 )
        return FALSE;

    memmove( d->inbuf + used, d->inbuf, have + 1 );
    memcpy( d->inbuf, queued, used );
    d->alias_queued = (sh_int)( d->alias_queued + count );
    return TRUE;
}


/*
 * Low level output function.
 */
/* The watched player's output is already in their colours. A snooper
   with colour off gets it without the escapes; one with colour on gets a
   reset after it, so the watched player's last colour does not run into
   the snooper's own lines. */
static void snoop_forward( DESCRIPTOR_DATA *snooper, const char *txt, int len )
{
    CHAR_DATA *who = snooper->original != NULL ? snooper->original
                                               : snooper->character;
    char plain[MAX_STRING_LENGTH];
    int i = 0, n = 0;

    if ( who != NULL && color_is_enabled( who ) )
    {
        write_to_buffer( snooper, txt, len );
        write_to_buffer( snooper, color_reset_code(), 0 );
        return;
    }
    while ( i < len )
    {
        if ( txt[i] == '\x1b' && i + 1 < len && txt[i + 1] == '[' )
        {
            i += 2;
            while ( i < len && !isalpha( (unsigned char)txt[i] ) )
                i++;
            i++;
            continue;
        }
        plain[n++] = txt[i++];
        if ( n == (int)sizeof(plain) )
        {
            write_to_buffer( snooper, plain, n );
            n = 0;
        }
    }
    if ( n > 0 )
        write_to_buffer( snooper, plain, n );
}

/* Whether d->snoop_by may still watch d: the snooper's trust reaches
   SNOOP's level in the command table, and the one watched does not
   outrank them. */
static bool snoop_still_allowed( DESCRIPTOR_DATA *d )
{
    static int snoop_level = -1;
    CHAR_DATA *snooper;
    CHAR_DATA *watched;
    int cmd;

    if ( snoop_level < 0 )
    {
        snoop_level = MAX_LEVEL;
        for ( cmd = 0; cmd_table[cmd].name[0] != '\0'; cmd++ )
            if ( !str_cmp( cmd_table[cmd].name, "snoop" ) )
            {
                snoop_level = cmd_table[cmd].level;
                break;
            }
    }
    snooper = d->snoop_by->original != NULL ? d->snoop_by->original
                                            : d->snoop_by->character;
    watched = d->original != NULL ? d->original : d->character;
    if ( snooper == NULL )
        return false;
    if ( get_trust( snooper ) < snoop_level )
        return false;
    return watched == NULL || !rank_protects( snooper, watched );
}

bool process_output( DESCRIPTOR_DATA *d, bool fPrompt )
{
    extern bool merc_down;

    /*
     * Bust a prompt.
     */
    if ( !merc_down && d->showstr_point )
	{ /* pager: show_string already wrote [Hit Return to continue] */ }
    else if ( fPrompt && !merc_down && d->connected == CON_PLAYING )
    {
   	CHAR_DATA *ch;
	CHAR_DATA *victim;

	ch = d->character;
	if ( ch == NULL )
	    return FALSE;

        /* battle prompt -- inserted BEFORE existing combat output so it
         * appears above the damage messages from this round. */
        if ((victim = ch->fighting) != NULL && can_see(ch,victim) && d->outtop > 0)
        {
            int percent;
            char wound[100];
            char wound2[100];
	    char buf[MAX_STRING_LENGTH];
            int blen;

            if (victim->max_hit > 0)
                percent = pool_percent( victim->hit, victim->max_hit );
            else
                percent = -1;

            if (percent >= 100)      snprintf(wound,sizeof(wound),"excellent");
            else if (percent >= 90)  snprintf(wound,sizeof(wound),"bruised");
            else if (percent >= 80)  snprintf(wound,sizeof(wound),"battered");
            else if (percent >= 70)  snprintf(wound,sizeof(wound),"injured");
            else if (percent >= 60)  snprintf(wound,sizeof(wound),"wounded");
            else if (percent >= 50)  snprintf(wound,sizeof(wound),"nasty wounds");
            else if (percent >= 40)  snprintf(wound,sizeof(wound),"bleeding");
            else if (percent >= 30)  snprintf(wound,sizeof(wound),"pretty hurt");
            else if (percent >= 20)  snprintf(wound,sizeof(wound),"bloody mess");
            else if (percent >= 10)  snprintf(wound,sizeof(wound),"critical condition");
            else                     snprintf(wound,sizeof(wound),"DYING");

            /* attacker (ch) condition */
            if (ch->max_hit > 0)
                percent = pool_percent( ch->hit, ch->max_hit );
            else
                percent = -1;

            if (percent >= 100)      snprintf(wound2,sizeof(wound2),"excellent");
            else if (percent >= 90)  snprintf(wound2,sizeof(wound2),"bruised");
            else if (percent >= 80)  snprintf(wound2,sizeof(wound2),"battered");
            else if (percent >= 70)  snprintf(wound2,sizeof(wound2),"injured");
            else if (percent >= 60)  snprintf(wound2,sizeof(wound2),"wounded");
            else if (percent >= 50)  snprintf(wound2,sizeof(wound2),"nasty wounds");
            else if (percent >= 40)  snprintf(wound2,sizeof(wound2),"bleeding");
            else if (percent >= 30)  snprintf(wound2,sizeof(wound2),"pretty hurt");
            else if (percent >= 20)  snprintf(wound2,sizeof(wound2),"bloody mess");
            else if (percent >= 10)  snprintf(wound2,sizeof(wound2),"critical condition");
            else                     snprintf(wound2,sizeof(wound2),"DYING");

            if (IS_SET(ch->act, PLR_DAMAGE_NUMBERS))
                snprintf(buf, sizeof(buf), "[ %s: [%d/%d hp] <*> You: %s ]\n\r",
                    PERS(victim, ch), victim->hit, victim->max_hit, wound2);
            else
                snprintf(buf, sizeof(buf), "[ %s: %s <*> You: %s ]\n\r",
                    PERS(victim, ch), wound, wound2);
            /* "[ a goblin: ..." -- the name starts after "[ ". */
            buf[2] = UPPER(buf[2]);
            blen = (int)strlen(buf);

            /* Expand buffer if needed before shifting -- but never past
               32000, as write_to_buffer: alloc_mem's largest block is
               32704, and a full buffer doubled to 64000 and aborted the
               game (review, Dec 4, 2026). A buffer that full sends the
               battle prompt straight out, ahead of what is queued. */
            while ( d->outtop + blen >= d->outsize && d->outsize < 32000 )
            {
                char *outbuf = alloc_mem( 2 * d->outsize );
                strncpy( outbuf, d->outbuf, (size_t)d->outtop );
                free_mem( d->outbuf, d->outsize );
                d->outbuf  = outbuf;
                d->outsize *= 2;
            }
            if ( d->outtop + blen >= d->outsize )
            {
                if ( !write_to_descriptor( d, buf, blen ) )
                {
                    d->outtop = 0;
                    return FALSE;
                }
            }
            else
            {
                /* Shift existing content right, insert battle prompt at front */
                memmove( d->outbuf + blen, d->outbuf, (size_t)d->outtop );
                memcpy( d->outbuf, buf, (size_t)blen );
                d->outtop += blen;
                d->outbuf[d->outtop] = '\0';
            }
        }


	ch = d->original ? d->original : d->character;
	if ( !IS_SET(ch->comm, COMM_COMPACT) )
	    write_to_buffer( d, "\n\r", 2 );


        if ( IS_SET(ch->comm, COMM_PROMPT) )
        {
            write_prompt( d );
            d->prompts_sent++;
        }

	gmcp_send_room( d );
	gmcp_send_map_known( d );   /* the fog on the map (maps.c) */
	gmcp_send_character( d );
	gmcp_send_affects( d );
	gmcp_send_quest( d );
	gmcp_send_target( d );
	gmcp_send_online( d );
	gmcp_send_chars( d );
	gmcp_send_items( d );
	gmcp_send_lag( d );
	gmcp_send_group( d );
	dungeon_gmcp_status( d );   /* Dungeon.Status: floor progress */
    }

    /* Mudlet's isPrompt() uses IAC GA. Frame login and pager prompts too. */
    if ( fPrompt && !merc_down && d->outtop > 0 && go_ahead_str[0] != '\0' )
	write_to_buffer( d, go_ahead_str, 2 );

    /*
     * Short-circuit if nothing to write.
     */
    if ( d->outtop == 0 )
	return TRUE;

    /*
     * Snoop-o-rama. A snoop is checked again at every forwarding: the
     * snooper must still hold SNOOP's rank and must not be outranked by
     * the one watched. A creator whose rank was taken mid-snoop kept
     * watching until somebody quit (review, 2026-10-23).
     */
    if ( d->snoop_by != NULL && !snoop_still_allowed( d ) )
    {
	write_to_buffer( d->snoop_by, "Your snoop has ended.\n\r", 0 );
	SET_DESC_REF( d, snoop_by, NULL );
    }
    if ( d->snoop_by != NULL )
    {
	if ( d->character != NULL )
	    write_to_buffer( d->snoop_by, d->character->name, 0 );
	write_to_buffer( d->snoop_by, "> ", 2 );
	snoop_forward( d->snoop_by, d->outbuf, d->outtop );
	write_to_buffer( d->snoop_by, "\n\r", 2 );
    }

    /*
     * OS-dependent output.
     */
    if ( !write_to_descriptor( d, d->outbuf, d->outtop ) )
    {
        d->outtop = 0;
        return FALSE;
    }

    d->outtop = 0;
    return TRUE;
}


static void prompt_append_text( char *buf, size_t buflen, const char *text )
{
    if ( buf == NULL || buflen == 0 || text == NULL || *text == '\0' )
        return;

    toc_strlcat( buf, text, buflen );
}

static void prompt_append_number( char *buf, size_t buflen, long value )
{
    char tmp[32];

    snprintf( tmp, sizeof(tmp), "%ld", value );
    prompt_append_text( buf, buflen, tmp );
}

static long prompt_exp_to_level( CHAR_DATA *owner )
{
    long needed;

    if ( owner == NULL || IS_NPC(owner) || owner->pcdata == NULL )
        return 0;

    if ( owner->level >= LEVEL_HERO )
        return 0;

    needed = exp_per_level( owner, owner->pcdata->points ) - owner->exp;
    return needed > 0 ? needed : 0;
}

static int clamp_size_to_int( size_t value )
{
    if ( value >= (size_t)INT_MAX )
        return INT_MAX;

    return (int)value;
}

static int strlen_to_int( const char *text )
{
    size_t length;

    if ( text == NULL )
        return 0;

    length = strlen( text );
    return clamp_size_to_int( length );
}


static void safe_strcpy( char *dest, size_t dest_size, const char *src )
{
    size_t copy_len;

    if ( dest == NULL || dest_size == 0 )
        return;

    if ( src == NULL )
    {
        dest[0] = '\0';
        return;
    }

    if ( dest_size == 1 )
    {
        dest[0] = '\0';
        return;
    }

    copy_len = toc_strnlen( src, dest_size - 1 );
    strncpy( dest, src, copy_len + 1 );
    dest[copy_len] = '\0';
}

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

/*
 * Is this address on 127/8?
 *
 * Used to keep the healthcheck's two-minute connect/disconnect cycle out of
 * the log, and to decide whether a PROXY header may be trusted.
 */
/* Resolve connecting addresses to host names? Off stores the numeric
   address instead, which also disables bans written against host names. */
bool dns_lookup_enabled = TRUE;


bool is_loopback_ip( uint32_t ip )
{
    return ip != 0 && ( ntohl( ip ) >> 24 ) == 127;
}


void write_prompt( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *display;
    CHAR_DATA *owner;
    const char *pattern;
    char prompt_buf[MAX_STRING_LENGTH];
    const char *src;
    DString colorized;

    if ( d == NULL )
        return;

    display = d->character;

    if ( display == NULL )
    {
        write_to_buffer( d, "> ", 0 );
        return;
    }

    owner = d->original != NULL ? d->original : display;
    pattern = ( owner != NULL && owner->prompt != NULL && owner->prompt[0] != '\0' )
        ? owner->prompt
        : default_prompt;

    prompt_buf[0] = '\0';

    if ( !IS_NPC(display) && IS_SET(display->act, PLR_AFK) )
        prompt_append_text( prompt_buf, sizeof(prompt_buf), "[*AFK*] " );

    for ( src = pattern; src != NULL && *src != '\0'; ++src )
    {
        if ( *src != '%' )
        {
            char tmp[2];
            tmp[0] = *src;
            tmp[1] = '\0';
            prompt_append_text( prompt_buf, sizeof(prompt_buf), tmp );
            continue;
        }

        ++src;
        if ( *src == '\0' )
            break;

        switch ( *src )
        {
        case '%':
            prompt_append_text( prompt_buf, sizeof(prompt_buf), "%" );
            break;
        case 'h':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), display->hit );
            break;
        case 'H':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), display->max_hit );
            break;
        case 'm':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), display->mana );
            break;
        case 'M':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), display->max_mana );
            break;
        case 'v':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), display->move );
            break;
        case 'V':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), display->max_move );
            break;
        case 'e':
            prompt_append_number( prompt_buf, sizeof(prompt_buf), prompt_exp_to_level( owner ) );
            break;
        case 'X':
            if ( owner != NULL )
                prompt_append_number( prompt_buf, sizeof(prompt_buf), owner->exp );
            break;
        case 'g':
            if ( owner != NULL )
                prompt_append_number( prompt_buf, sizeof(prompt_buf), owner->new_gold );
            break;
        case 's':
            if ( owner != NULL )
                prompt_append_number( prompt_buf, sizeof(prompt_buf), owner->new_silver );
            break;
        case 'r':
            if ( display->in_room != NULL )
                prompt_append_text( prompt_buf, sizeof(prompt_buf), display->in_room->name );
            break;
        case 'R':
            /* Builder information.  do_exits hides vnums from mortals for
               the same reason; a mortal's %R renders as nothing rather
               than an error, so an old prompt keeps working. */
            if ( display->in_room != NULL && owner != NULL && IS_IMMORTAL(owner) )
                prompt_append_number( prompt_buf, sizeof(prompt_buf), display->in_room->vnum );
            break;
        case 'c':
            prompt_append_text( prompt_buf, sizeof(prompt_buf), color_code( owner, COL_REGULAR ) );
            break;
        case 'C':
            prompt_append_text( prompt_buf, sizeof(prompt_buf), color_code( owner, COL_HIGHLIGHT ) );
            break;
        default:
            break;
        }
    }

    if ( color_is_enabled( owner ) )
    {
        prompt_append_text( prompt_buf, sizeof(prompt_buf), color_reset_code() );
    }

    /* Prompt patterns and room names carry the same tokens as other output. */
    dstring_init( &colorized );
    color_convert( prompt_buf, owner, color_is_enabled( owner ), &colorized );
    write_to_buffer( d, dstring_cstr( &colorized ), 0 );
    dstring_free( &colorized );
}


/*
 * Write to the descriptor's buffer.
 */
void write_to_buffer( DESCRIPTOR_DATA *d, const char *txt, int length )
{
    int prefix_len = 0;
    const char *prefix = "";

    /* The website's stand-in (run_web_command): kept for the page. */
    if ( web_capture_take( d, txt, length ) )
        return;

    /* A connection being dropped for a failed write takes nothing more,
       nor does one already closed (its buffer went with it). */
    if ( d->write_failed || d->outbuf == NULL )
        return;

    /*
     * Find length in case caller didn't.
     */
    if ( length <= 0 )
        length = (int)(strlen(txt));

    /*
     * Initial \n\r if needed.
     */
    if ( d->outtop == 0 && ( !d->fcommand || d->answer_newline ) )
    {
	d->outbuf[0]    = '\n';
	d->outbuf[1]    = '\r';
        d->outtop       = 2;
    }

    if ( d->outtop == 0 && d->character != NULL )
    {
        CHAR_DATA *owner = d->original != NULL ? d->original : d->character;

        prefix = color_code( owner, COL_REGULAR );
        if ( prefix != NULL )
            prefix_len = (int)strlen( prefix );
        else
            prefix_len = 0;
    }

    /*
     * Expand the buffer as needed.
     */
    while ( d->outtop + prefix_len + length >= d->outsize )
    {
        char *outbuf;

        if (d->outsize >= 32000)
        {
	    /*
	     * As big as a buffer gets (alloc_mem's largest block is 32704):
	     * send what is queued and carry on, rather than closing the
	     * connection on somebody who asked for a long list. CHANGES ALL
	     * passed this size on 2026-10-21 and dropped every reader with
	     * paging off. A single piece bigger than the whole buffer goes
	     * straight out.
	     */
	    /*
	     * A write that fails here does not close the socket: every
	     * caller of write_to_buffer goes on using d and its character
	     * afterwards, and a loop over descriptor_list would follow a
	     * closed one's next into the free list. write_failed marks it,
	     * output to it is dropped from now on, and the game loop closes
	     * it (audit, 2026-10-22).
	     */
	    if ( d->outtop > 0 )
	    {
		if ( !write_to_descriptor( d, d->outbuf, d->outtop ) )
		{
		    d->outtop = 0;
		    return;
		}
		d->outtop = 0;
		continue;
	    }
	    if ( prefix_len > 0 && !write_to_descriptor( d, prefix, prefix_len ) )
		return;
	    write_to_descriptor( d, txt, length );
	    return;
 	}
	outbuf      = alloc_mem( 2 * d->outsize );
	strncpy( outbuf, d->outbuf, (size_t) d->outtop );   /* outtop is never negative */
	free_mem( d->outbuf, d->outsize );
        d->outbuf   = outbuf;
        d->outsize *= 2;
    }

    if ( prefix_len > 0 )
    {
        memcpy( d->outbuf + d->outtop, prefix, (size_t)prefix_len );
        d->outtop += prefix_len;
        d->outbuf[d->outtop] = '\0';
    }

    /*
     * Copy.
     */
    memcpy( d->outbuf + d->outtop, txt, (size_t)length );
    d->outtop += length;
    d->outbuf[d->outtop] = '\0';
    return;
}

/*
 * Front door for all descriptor output. When MCCP is running the payload is
 * deflated first; everything else goes straight out. Keeping the split here
 * means every existing caller gets compression for free and none of them need
 * to know about it.
 *
 * A failure marks the descriptor (write_failed) so nothing more is written
 * to it and the game loop closes it; see write_raw_to_descriptor.
 */
bool write_to_descriptor( DESCRIPTOR_DATA *d, const char *txt, int length )
{
    bool ok;

    if ( d == NULL || txt == NULL )
        return TRUE;

    if ( d->write_failed )
        return FALSE;

    if ( d->out_compress != NULL )
        ok = telnet_write_compressed( d, txt, length );
    else
        ok = write_raw_to_descriptor( d, txt, length );

    if ( !ok )
        d->write_failed = TRUE;
    return ok;
}

/*
 * How long one write may wait on a socket whose buffer is full.
 *
 * The sockets are non-blocking, so EAGAIN means the kernel's send buffer
 * is full: the client has not read what it was already sent. This loop
 * used to retry at once on EAGAIN, for ever, and the game is one thread --
 * a single client that stopped reading (a sleeping phone, a stalled link,
 * a web bridge behind a stalled browser) froze every player until it read
 * again (audit, 2026-10-22).
 *
 * Giving up at the first EAGAIN would be too harsh. The game loop only
 * flushes a descriptor that select() says is writable, so EAGAIN here
 * means one burst was bigger than the free buffer -- CHANGES ALL, a long
 * WHO, an MCCP stream's flush -- and a client that is reading, but over a
 * slow or distant link, frees room again within a round trip. So the
 * write waits for room with poll(): it gives up once WRITE_STALL_MS pass
 * with not one byte taken, or WRITE_STALL_MAX_MS in all, whichever is
 * first. A quarter of a second is one game pulse; a client that cannot
 * take a byte for that long, with its buffers already full, is not
 * reading, and the most the rest of the game ever waits on it is once,
 * for that long, before it is dropped.
 *
 * The budget is the connection's, not the write's (2026-10-26): a client
 * that never reads but whose kernel takes a trickle -- the send buffer
 * grows by autotuning -- made progress inside every quarter second, so
 * each write could wait its full second and the next write a second
 * more, for as long as it kept typing. d->write_stalled_ms counts the waiting across
 * writes and is cleared only by a write that never had to wait; past
 * WRITE_STALL_BUDGET_MS of it the client is let go, so the most anybody
 * else ever waits on one connection is two seconds between its clean
 * writes. A reader on a real link takes a burst without waiting at all.
 */
#define WRITE_STALL_MS          250
#define WRITE_STALL_MAX_MS      1000
#define WRITE_STALL_BUDGET_MS   2000

static long write_ms_since( const struct timespec *since )
{
    struct timespec now;

    clock_gettime( CLOCK_MONOTONIC, &now );
    return (long)( now.tv_sec - since->tv_sec ) * 1000L
         + (long)( now.tv_nsec - since->tv_nsec ) / 1000000L;
}

/* Wait for room in the socket's send buffer. FALSE: give the client up. */
static bool write_wait_for_room( int fd, const struct timespec *started,
                                 const struct timespec *progress,
                                 long already )
{
    struct pollfd pfd;
    long stalled = write_ms_since( progress );
    long total   = write_ms_since( started );
    long wait;

    if ( stalled >= WRITE_STALL_MS || total >= WRITE_STALL_MAX_MS
    ||   total + already >= WRITE_STALL_BUDGET_MS )
        return FALSE;

    wait = WRITE_STALL_MS - stalled;
    if ( WRITE_STALL_MAX_MS - total < wait )
        wait = WRITE_STALL_MAX_MS - total;
    if ( WRITE_STALL_BUDGET_MS - total - already < wait )
        wait = WRITE_STALL_BUDGET_MS - total - already;

    pfd.fd      = fd;
    pfd.events  = POLLOUT;
    pfd.revents = 0;
    if ( poll( &pfd, 1, (int)wait ) < 0 && errno != EINTR )
        return FALSE;
    /* Room or not, the write is tried again; a write that still finds
       the buffer full comes back here and is judged by the clock. */
    return TRUE;
}

bool write_raw_to_descriptor( DESCRIPTOR_DATA *d, const char *txt, int length )
{
    ssize_t nWrite;
    const char *p;
    size_t remaining;
    struct timespec started;
    struct timespec progress;
    bool waited = FALSE;

    if ( txt == NULL )
        return TRUE;

    if ( d->write_failed )
        return FALSE;

    if ( length <= 0 )
        remaining = strlen( txt );
    else
        remaining = (size_t)length;

    p = txt;
    while ( remaining > 0 )
    {
        size_t nBlock = remaining > 4096 ? 4096 : remaining;
        nWrite = write( d->descriptor, p, nBlock );
        if ( nWrite < 0 )
        {
            if ( errno == EINTR )
                continue;

            if ( errno == EAGAIN || errno == EWOULDBLOCK )
            {
                if ( !waited )
                {
                    clock_gettime( CLOCK_MONOTONIC, &started );
                    progress = started;
                    waited   = TRUE;
                }
                if ( write_wait_for_room( d->descriptor, &started, &progress,
                                          d->write_stalled_ms ) )
                    continue;

                d->write_failed = TRUE;
                {
                    /* A local buffer: callers write log_buf and then send
                       it (wizinfo), and this can run in the middle. */
                    char stall_buf[MAX_STRING_LENGTH];

                    snprintf( stall_buf, sizeof(stall_buf),
                        "Dropping %s@%s: it stopped reading (%lu bytes unsent).",
                        d->character != NULL && d->character->name != NULL
                            ? d->character->name : "(connecting)",
                        d->host != NULL ? d->host : "?",
                        (unsigned long) remaining );
                    log_string( stall_buf );
                }
                return FALSE;
            }

            perror( "Write_to_descriptor" );
            d->write_failed = TRUE;
            return FALSE;
        }

        if ( nWrite == 0 )
        {
            d->write_failed = TRUE;
            return FALSE;
        }

        remaining -= (size_t)nWrite;
        p         += nWrite;
        if ( waited )
            clock_gettime( CLOCK_MONOTONIC, &progress );
    }

    if ( waited )
        d->write_stalled_ms += write_ms_since( &started );
    else
        d->write_stalled_ms = 0;
    return TRUE;
}


/*
 * Is a character of this name held by any connection but d -- in the game,
 * being created, or at the login prompts? A new name is refused while
 * somebody else holds it: two connections could both create the same name,
 * both enter, and the second save took the file, locking the first creator
 * out of the character they made (audit, 2026-10-22).
 */
static bool name_held_elsewhere( DESCRIPTOR_DATA *d, const char *name )
{
    DESCRIPTOR_DATA *other;

    if ( name == NULL || name[0] == '\0' )
        return FALSE;

    for ( other = descriptor_list; other != NULL; other = other->next )
    {
        CHAR_DATA *held;

        if ( other == d )
            continue;
        held = other->original != NULL ? other->original : other->character;
        if ( held != NULL && held->name != NULL && !str_cmp( held->name, name ) )
            return TRUE;
    }

    /* A link-dead player has no connection, and still owns the name. */
    {
        LIST_ITERATOR iter;
        CHAR_DATA *wch;

        FOR_EACH_CHARACTER( iter, wch )
            if ( !IS_NPC(wch) && wch != d->character && wch->name != NULL
            &&   !str_cmp( wch->name, name ) )
                return TRUE;
    }

    return FALSE;
}

/*
 * A new character is about to enter the game: is the name still theirs to
 * take? Somebody else may have created it, or be creating it, since the
 * name prompt let it through. FALSE sends them back to choose another.
 */
static bool new_name_still_free( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch = d->character;
    bool taken;
    int presence = PLAYER_FILE_ABSENT;

    /* A file that is there but cannot be opened is taken, not free: only
       proven absence lets a new character save under the name (review,
       2026-11-09: a mode-000 file was replaced by a level 1). */
    taken = name_held_elsewhere( d, ch->name ) || rename_retired( ch->name );
    if ( !taken )
    {
        presence = player_file_presence( ch->name );
        taken = presence != PLAYER_FILE_ABSENT;
    }
    if ( !taken )
        return TRUE;

    snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
              presence == PLAYER_FILE_UNKNOWN
                ? "New character %s@%s refused: the name's file could not be checked."
                : "New character %s@%s refused: the name was taken meanwhile.",
              ch->name, d->host );
    log_string( log_buf );
    write_to_buffer( d,
        "\n\rThat name was taken by someone else while you were creating your\n\r"
        "character; choose another.\n\rName: ", 0 );
    free_char( ch );
    SET_CHAR_REF( d, character, NULL );
    d->connected = CON_GET_NAME;
    return FALSE;
}

/* The password check of a login: passed by a website ticket (web_ticket),
   otherwise the typed password against the hash. */
static bool login_password_ok( DESCRIPTOR_DATA *d, const char *typed, const char *stored )
{
    if ( d != NULL && d->web_ticket )
        return TRUE;
    return password_matches( typed, stored );
}

/*
 * The password is right and nobody has this character in the game: read
 * the file again before going in. The copy in hand was read at the name
 * prompt, and the file can change while somebody sits at the password
 * prompt -- the character quits after giving something away, is purged
 * link-dead, or is PRESTOREd -- and entering with that copy brought the
 * old file back: the item twice, the restore undone (audit, 2026-10-22).
 *
 * The fresh copy is checked as the name prompt checked the old one, and
 * against its own password, which may have changed meanwhile. FALSE: the
 * connection was closed or sent back to the name prompt.
 */
static bool login_reload_character( DESCRIPTOR_DATA *d, const char *password )
{
    char name[MAX_INPUT_LENGTH];
    CHAR_DATA *ch;
    bool found;

    toc_strlcpy( name, d->character->name, sizeof(name) );
    free_char( d->character );
    SET_CHAR_REF( d, character, NULL );

    found = load_char_obj( d, name );
    ch    = d->character;

    if ( found && player_file_unreadable( ch ) )
    {
        write_to_buffer( d,
            "That character's file could not be read. It has been left as it is,\n\r"
            "and an automatic bug report has been filed for the staff.\n\r"
            "Please also email admin@timesofchaos.com or visit https://timesofchaos.com\n\r"
            "(Help & Bugs) to let us know.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }

    if ( !found )
    {
        write_to_buffer( d,
            "That character no longer exists.\n\rName: ", 0 );
        free_char( ch );
        SET_CHAR_REF( d, character, NULL );
        d->connected = CON_GET_NAME;
        return FALSE;
    }

    if ( !login_password_ok( d, password, ch->pcdata->pwd ) )
    {
        login_wrong_password( d, ch );   /* the file's own copy: the authority */
        close_socket( d );
        return FALSE;
    }

    if ( IS_SET(ch->act, PLR_DENY) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Denying access to %s@%s.",
                  ch->name, d->host );
        log_string( log_buf );
        write_to_buffer( d, "You are denied access.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }

    if ( check_ban( d, BAN_ALL ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Banning access to %s@%s.",
                  ch->name, d->host );
        log_string( log_buf );
        write_to_buffer( d, "Access denied.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }

    if ( wizlock && !IS_HERO(ch) )
    {
        write_to_buffer( d, "The game is wizlocked.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }

    return TRUE;
}

/*
 * Whether `password` is the password of the character named `name` as
 * it stands in the game now, if they are in it (playing or link-dead);
 * TRUE when they are not, since login_reload_character then asks the
 * file itself.
 */
static bool login_password_current( DESCRIPTOR_DATA *d, const char *name, const char *password )
{
    CHAR_DATA *live;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, live )
    {
        if ( IS_NPC(live) || live->pcdata == NULL || str_cmp( live->name, name ) )
            continue;
        if ( live->desc != NULL && live->desc->connected != CON_PLAYING )
            continue;           /* another login's copy, not the character */
        return login_password_ok( d, password, live->pcdata->pwd );
    }
    return TRUE;
}

/*
 * A fingerprint of a stored password hash (FNV-1a): what a login was let
 * in against, kept on the descriptor in place of anything a password
 * could be recovered from. It changes whenever the stored hash does -- a
 * new password, RESETPWD, a DES hash moved to SHA-512.
 */
static unsigned long credential_fingerprint( const char *hash )
{
    unsigned long h = 2166136261UL;
    const unsigned char *p;

    if ( hash == NULL )
        return 0;
    for ( p = (const unsigned char *) hash; *p != '\0'; p++ )
    {
        h ^= *p;
        h *= 16777619UL;
    }
    return h != 0 ? h : 1;
}

/*
 * The character "connect anyway" would take, as the game holds it now:
 * in the game -- playing, link-dead, or the body a switched immortal left
 * -- or another login of it already past its password (at the MOTD).
 * NULL when nobody holds it.
 */
static CHAR_DATA *connect_anyway_holder( DESCRIPTOR_DATA *d, const char *name )
{
    CHAR_DATA *live;
    DESCRIPTOR_DATA *other;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, live )
    {
        if ( IS_NPC(live) || live->pcdata == NULL || str_cmp( live->name, name ) )
            continue;
        if ( live->desc == NULL || live->desc->connected == CON_PLAYING )
            return live;
    }
    for ( other = descriptor_list; other != NULL; other = other->next )
    {
        CHAR_DATA *who = other->original != NULL ? other->original : other->character;

        if ( other == d || who == NULL || IS_NPC(who) || who->pcdata == NULL )
            continue;
        if ( other->connected == CON_GET_NAME || other->connected == CON_GET_OLD_PASSWORD
          || other->connected == CON_BREAK_CONNECT )
            continue;
        if ( !str_cmp( who->name, name ) )
            return who;
    }
    return NULL;
}

/*
 * "Connect anyway?" answered yes: whether the password given before the
 * question still lets this connection in, asked before any session is
 * disturbed (review, 2026-11-09: the holder changed their password while
 * the question waited, and the yes took the character anyway). The
 * credential is the one the game holds now; when it has changed, the
 * connection is asked for the password again and nobody is disconnected.
 * Then what the login would ask now: deny, ban, wizlock and a lockout of
 * this address. FALSE: the connection was asked again or closed.
 */
static bool connect_anyway_still_allowed( DESCRIPTOR_DATA *d, CHAR_DATA *ch )
{
    CHAR_DATA *holder = connect_anyway_holder( d, ch->name );
    CHAR_DATA *who = holder != NULL ? holder : ch;
    char buf[MAX_STRING_LENGTH];

    if ( holder != NULL
      && credential_fingerprint( holder->pcdata->pwd ) != d->auth_fp )
    {
        free_string( ch->pcdata->pwd );
        ch->pcdata->pwd = str_dup( holder->pcdata->pwd );
        d->auth_fp = 0;
        write_to_buffer( d,
            "That character's password has changed since you gave it.\n\r"
            "Password: ", 0 );
        write_to_buffer( d, echo_off_str, 0 );
        d->connected = CON_GET_OLD_PASSWORD;
        return FALSE;
    }
    if ( IS_SET( who->act, PLR_DENY ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Denying access to %s@%s.",
                  who->name, d->host );
        log_string( log_buf );
        write_to_buffer( d, "You are denied access.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }
    if ( check_ban( d, BAN_ALL ) )
    {
        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Banning access to %s@%s.",
                  who->name, d->host );
        log_string( log_buf );
        write_to_buffer( d, "Access denied.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }
    if ( wizlock && !IS_HERO(who) )
    {
        write_to_buffer( d, "The game is wizlocked.\n\r", 0 );
        close_socket( d );
        return FALSE;
    }
    if ( login_lock_remaining( d ) > 0 )
    {
        login_lock_refusal( d, buf, sizeof(buf) );
        write_to_buffer( d, buf, 0 );
        close_socket( d );
        return FALSE;
    }
    return TRUE;
}

/*
 * Deal with sockets that haven't logged in yet.
 */
/* ---------------------------------------------------- creation help
 *
 * The race question always took HELP; class and alignment did not, so a
 * new player chose both blind (onboarding review, 2026-11-13). Each now
 * shows a line a choice and reads HELP <topic> without choosing. The
 * pager is held off as at first entry: the player is not playing yet. */
static const struct
{
    const char *name;
    const char *summary;
} creation_class_summaries[] =
{
    { "mage",        "intelligence: offensive and utility magic" },
    { "cleric",      "wisdom: healing and protective magic" },
    { "thief",       "dexterity: daggers, stealth and backstab" },
    { "warrior",     "strength: heavy weapons and armour, the front line" },
    { "monk",        "hand to hand, nerve strikes and discipline" },
    { "necromancer", "the dead raised to fight for you" },
    { NULL, NULL }
};

static void creation_help( CHAR_DATA *ch, const char *what )
{
    char topic[MAX_INPUT_LENGTH];
    int save_lines = ch->lines;

    toc_strlcpy( topic, what, sizeof(topic) );
    ch->lines = 0;
    do_help( ch, topic );
    ch->lines = save_lines;
}

static void creation_class_prompt( DESCRIPTOR_DATA *d )
{
    char buf[MAX_STRING_LENGTH];
    int iClass;

    safe_strcpy( buf, sizeof(buf), "Select a class [" );
    for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
    {
        if ( iClass > 0 )
            safe_strcat( buf, sizeof(buf), " " );
        safe_strcat( buf, sizeof(buf), class_table[iClass].name );
    }
    safe_strcat( buf, sizeof(buf), "] or HELP <class>: " );
    write_to_buffer( d, buf, 0 );
}

static void creation_class_menu( DESCRIPTOR_DATA *d, CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int iClass, i;

    write_to_buffer( d, "\n\rChoose a class:\n\r", 0 );
    for ( iClass = 0; iClass < MAX_CLASS; iClass++ )
    {
        const char *summary = "";

        for ( i = 0; creation_class_summaries[i].name != NULL; i++ )
            if ( !str_cmp( creation_class_summaries[i].name, class_table[iClass].name ) )
                summary = creation_class_summaries[i].summary;
        snprintf( buf, sizeof(buf), "  %-12s %s%s\n\r", class_table[iClass].name, summary,
                  class_race_refusal( iClass, ch->race ) != NULL ? " (not for your race)" : "" );
        write_to_buffer( d, buf, 0 );
    }
    write_to_buffer( d,
        "Mages, clerics, thieves and warriors also choose a guild from level 3\n\r"
        "(HELP GUILDS).  HELP CLASS compares them; HELP <class> reads about one.\n\r", 0 );
    creation_class_prompt( d );
}

static void creation_alignment_menu( DESCRIPTOR_DATA *d )
{
    write_to_buffer( d,
        "Choose an alignment.  What you slay moves it, and DEVOTE at the Temple\n\r"
        "moves it later (HELP ALIGNMENT):\n\r"
        "  G  good     faster healing, stronger holy damage\n\r"
        "  N  neutral  balanced: holy and negative damage hurt you less\n\r"
        "  E  evil     your weapon blows drain life, stronger negative damage\n\r"
        "Some gear suits only one side.\n\r"
        "Which alignment (G/N/E, or HELP)? ", 0 );
}

void nanny( DESCRIPTOR_DATA *d, char *argument )
{
    DESCRIPTOR_DATA *d_old, *d_next_local;
    char buf[MAX_STRING_LENGTH];
    char arg[MAX_INPUT_LENGTH];
    CHAR_DATA *ch;
    char pwdnew[PASSWORD_HASH_MAX];
    int iClass,race,i,weapon;
    bool fOld;

    while ( isspace(argument[0]) )
	argument++;

    ch = d->character;

    switch ( d->connected )
    {

    default:
	bug( "Nanny: bad d->connected %d.", d->connected );
	close_socket( d );
	return;

    case CON_GET_NAME:
        /*
         * The browser client names the real player behind it before
         * anything else. Consume that and re-prompt: it is not a name,
         * and it must not count against the blank-line limit.
         *
         * Only the very first line may be one. Every name prompt used
         * to accept it, so a player on a connection that still looked
         * like loopback -- a bridged one that sent no header -- could
         * type a PROXY line and choose the address their logins, bans
         * and throttle were judged by (audit, 2026-10-22).
         */
        if ( !d->first_line_read )
        {
            d->first_line_read = TRUE;
            if ( proxy_header_accept( d, argument ) )
            {
                d->conn_kind = CONN_BRIDGE;
                d->guard_proxied = TRUE;    /* a page reload is a connection */

                /* The throttle was asked at connect, when this still
                   looked like loopback, which it never blocks: ask again
                   for the address the header named, or no web player
                   was ever held back however often they guessed. */
                if ( login_lock_remaining( d ) > 0 )
                {
                    login_lock_refusal( d, buf, sizeof(buf) );
                    write_to_buffer( d, buf, 0 );
                    close_socket( d );
                    return;
                }
                /* And the connection guard, for the same reason. */
                {
                    const char *refusal = conn_guard_admit( d, buf, sizeof(buf) );

                    if ( refusal != NULL )
                    {
                        d->guard_refused = TRUE;
                        if ( !d->guard_reset )
                            write_to_buffer( d, refusal, 0 );
                        close_socket( d );
                        return;
                    }
                }
                connection_spoke( d );
                write_to_buffer( d, "Name: ", 0 );
                return;
            }
            connection_spoke( d );
        }

        /* A website login that came back to the name prompt (a failed
           reconnect, "connect anyway?" answered no) ends here: the ticket
           was for one character, and never passes another's password. */
        if ( d->web_ticket )
        {
            write_to_buffer( d, "Please play from the website again.\n\r", 0 );
            close_socket( d );
            return;
        }

        /* The website's one-time login (weblogin_parse, above main). */
        if ( d->guard_proxied && d->character == NULL
          && strncmp( argument, "WEBLOGIN ", 9 ) == 0 )
        {
            static char web_name[MAX_INPUT_LENGTH];

            if ( !weblogin_parse( argument, web_name, sizeof(web_name) ) )
            {
                snprintf( log_buf, 2 * MAX_INPUT_LENGTH,
                          "Refused a website login with a wrong secret from %s.", d->host );
                log_string( log_buf );
                write_to_buffer( d, "That website login has expired. Please try again.\n\r", 0 );
                close_socket( d );
                return;
            }
            d->web_ticket = TRUE;
            argument = web_name;
        }

	if ( argument[0] == '\0' )
	{
	    /*
	     * Stock ROM hangs up here without a word. That is fine against a
	     * port scanner but hostile to everything else: a player who simply
	     * presses Enter at the prompt is dropped with no explanation, and
	     * a modern client that probes the login prompt with a blank line
	     * loses its first connection. Mudlet's bundled generic mapper does
	     * exactly that, which is why a clean Mudlet profile could install
	     * the interface and then fail to connect.
	     *
	     * Re-prompt instead, but keep it bounded so a connection that only
	     * ever sends blank lines is still dropped.
	     */
	    if ( ++d->login_attempts >= MAX_BLANK_LOGIN_LINES )
	    {
		close_socket( d );
		return;
	    }

	    write_to_buffer( d, "Name: ", 0 );
	    return;
	}

	d->login_attempts = 0;

	/* A lockout that began while this connection sat at the name prompt
	   holds here too, before a name is looked up (review, Dec 4, 2026);
	   the password prompt asks again. */
	if ( login_lock_remaining( d ) > 0 )
	{
	    char lock_buf[MAX_STRING_LENGTH];

	    login_lock_refusal( d, lock_buf, sizeof(lock_buf) );
	    write_to_buffer( d, lock_buf, 0 );
	    close_socket( d );
	    return;
	}

	argument[0] = UPPER(argument[0]);
	if ( !check_parse_name( argument ) )
	{
	    write_to_buffer( d, "Illegal name, try another.\n\rName: ", 0 );
	    return;
	}

	/* A name a rename gave up is that character's still (renames.c):
	   it leads to them, and the password asked is theirs, so the
	   renamed player -- link-dead or not -- comes back in, and nobody
	   else may make a character under it and read their mail (review
	   of 2b6b5826d, 2026-11-23). Asked before the file is looked at, so
	   a stale copy left under the old name is never loaded. */
	{
	    static char renamed_to[MAX_INPUT_LENGTH];

	    /* Whose a name is cannot be told while the ledger cannot be read:
	       nobody is let in under any name until it can (2026-11-24) --
	       not a stale file under an old name, not a new character. */
	    if ( !rename_ledger_known( ) )
	    {
		write_to_buffer( d, "Names are not available right now: the name records "
		    "cannot be read. Please try again in a minute.\n\rName: ", 0 );
		return;
	    }
	    if ( rename_current_name( argument, renamed_to, sizeof(renamed_to) ) )
	    {
		if ( player_file_presence( renamed_to ) == PLAYER_FILE_ABSENT
		&&   !name_held_elsewhere( d, renamed_to ) )
		{
		    write_to_buffer( d, "That name is not available, try another.\n\rName: ", 0 );
		    return;
		}
		argument = renamed_to;
	    }
	}

	fOld = load_char_obj( d, argument );
	ch   = d->character;

	/* The file is there and could not be read: refused, and never
	   taken for a new name -- making one would save over the file. */
	if ( fOld && player_file_unreadable( ch ) )
	{
	    write_to_buffer( d,
	        "That character's file could not be read. It has been left as it is,\n\r"
	        "and an automatic bug report has been filed for the staff.\n\r"
	        "Please also email admin@timesofchaos.com or visit https://timesofchaos.com\n\r"
	        "(Help & Bugs) to let us know.\n\r", 0 );
	    close_socket( d );
	    return;
	}

        if ( IS_SET(ch->act, PLR_DENY) )
        {
            snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Denying access to %s@%s.", argument, d->host );
            log_string( log_buf );
            write_to_buffer( d, "You are denied access.\n\r", 0 );
            close_socket( d );
            return;
        }

        if ( check_ban( d, BAN_ALL ) )
        {
            snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "Banning access to %s@%s.", argument, d->host );
            log_string( log_buf );
            write_to_buffer( d, "Access denied.\n\r", 0 );
            close_socket( d );
            return;
        }

	if ( check_reconnect( d, argument, FALSE ) )
	{
	    fOld = TRUE;
	}
	else
	{
	    if ( wizlock && !IS_HERO(ch) )
	    {
		write_to_buffer( d, "The game is wizlocked.\n\r", 0 );
		close_socket( d );
		return;
	    }
	}

	if ( fOld )
	{
	    /* Old player */
	    d->guard_named = TRUE;     /* a character's password prompt */
	    if ( d->web_ticket )
	    {
		/* No prompt: straight to the password step, which the
		   ticket passes, with every check after it unchanged. */
		static char no_password[1];

		d->connected = CON_GET_OLD_PASSWORD;
		nanny( d, no_password );
		return;
	    }
	    write_to_buffer( d, "Password: ", 0 );
	    write_to_buffer( d, echo_off_str, 0 );
	    d->connected = CON_GET_OLD_PASSWORD;
	    return;
	}
	else if ( d->web_ticket )
	{
	    /* A ticket names a character that exists; never make one. */
	    write_to_buffer( d, "That character no longer exists.\n\r", 0 );
	    close_socket( d );
	    return;
	}
	else
	{
	    /* New player */
	    /* Prevent new characters from taking an NPC's name. */
	    if ( char_create_name_is_npc( argument ) )
	    {
		write_to_buffer( d, "That name belongs to an NPC, try another.\n\rName: ", 0 );
		free_char( d->character );
		SET_CHAR_REF( d, character, NULL );
		return;
	    }
	    if ( name_held_elsewhere( d, ch->name ) )
	    {
		write_to_buffer( d,
		    "That name is being taken by someone else right now; "
		    "choose another.\n\rName: ", 0 );
		free_char( d->character );
		SET_CHAR_REF( d, character, NULL );
		return;
	    }
	    if (newlock)
	    {
                write_to_buffer( d, "The game is newlocked.\n\r", 0 );
                close_socket( d );
                return;
            }

	    if (check_ban(d,BAN_NEWBIES))
	    {
		write_to_buffer(d,
		    "New players are not allowed from your site.\n\r",0);
		close_socket(d);
		return;
	    }
	    /* The connection guard's pause stops new characters only: a
	       player on the address logs in, and that lifts it. */
	    {
		const char *refusal = conn_guard_new_char( d, ch->name, buf, sizeof(buf) );

		if ( refusal != NULL )
		{
		    write_to_buffer( d, refusal, 0 );
		    free_char( d->character );
		    SET_CHAR_REF( d, character, NULL );
		    return;
		}
	    }
	
            snprintf( buf, sizeof(buf), "Did I get that right, %s (Y/N)? ", argument );
            write_to_buffer( d, buf, 0 );
            d->connected = CON_CONFIRM_NEW_NAME;
            return;
	}
	break;

    case CON_GET_OLD_PASSWORD:
#if defined(unix)
	write_to_buffer( d, "\n\r", 2 );
#endif

	/* A lockout that began while this connection sat at the prompt
	   holds here too: connections opened before it each had a guess
	   left (review, Dec 4, 2026). */
	if ( login_lock_remaining( d ) > 0 )
	{
	    char lock_buf[MAX_STRING_LENGTH];

	    login_lock_refusal( d, lock_buf, sizeof(lock_buf) );
	    write_to_buffer( d, lock_buf, 0 );
	    close_socket( d );
	    return;
	}

	if ( !login_password_ok( d, argument, ch->pcdata->pwd ) )
	{
	    login_wrong_password( d, ch );
	    close_socket( d );
	    return;
	}

	/* The copy loaded at the name prompt carries the password as it was
	   then. While the character is in the game, theirs is the password
	   that counts: a reconnect or "connect anyway" otherwise took over a
	   character with a password changed since (review of f1388da0). */
	if ( !login_password_current( d, ch->name, argument ) )
	{
	    login_wrong_password( d, ch );
	    close_socket( d );
	    return;
	}

	/* What the password was accepted against: the character in the
	   game's hash while they are in it, else the copy's. "Connect
	   anyway?" asks again if it has changed by the time it is answered. */
	{
	    CHAR_DATA *holder = connect_anyway_holder( d, ch->name );

	    d->auth_fp = credential_fingerprint(
	        holder != NULL && holder->desc != d && holder->pcdata != NULL
	        && ( holder->desc == NULL || holder->desc->connected == CON_PLAYING )
	            ? holder->pcdata->pwd : ch->pcdata->pwd );
	}

	/* An old DES password moves to SHA-512 now, while it is in hand:
	   the new hash accepts exactly what the old one did. Applied only
	   once the login is one, and only to a character still holding the
	   hash it was accepted against (login_password_upgrade). */
	d->pwd_upgrade_from[0] = '\0';
	d->pwd_upgrade_to[0] = '\0';
	if ( !d->web_ticket
	  && password_is_legacy( ch->pcdata->pwd )
	  && password_upgrade( argument, ch->pcdata->pwd,
	                       d->pwd_upgrade_to, sizeof(d->pwd_upgrade_to) ) )
	    toc_strlcpy( d->pwd_upgrade_from, ch->pcdata->pwd, sizeof(d->pwd_upgrade_from) );

	write_to_buffer( d, echo_on_str, 0 );

	if (check_playing(d,ch->name))
	    return;

	if ( check_reconnect( d, ch->name, TRUE ) )
	{
	    login_note_success( d );
	    return;
	}

	/* Nobody has them in the game: go in with the file as it is now,
	   not as it was at the name prompt. */
	if ( !login_reload_character( d, argument ) )
	    return;
	ch = d->character;

	creator_arrives_unseen( ch );
	login_note_success( d );       /* only now is it a login */

        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "%s@%s has connected%s.", ch->name, d->host,
                  d->web_ticket ? " from the website" : "" );
        log_string( log_buf );
        record_login( ch->name, d->host, "connect" );
        d->login_logged = TRUE;
        wizinfo( log_buf, staff_notice_level( ch, LEVEL_IMMORTAL ) );
        wizinfo_same_host( d, ch );

	/* Staff only, by level (is_staff). This was IS_HERO -- level 51 -- while every
	   IMOTD topic is level 60 or more, so each hero logging in was told
	   "No help on that word." before the MOTD. */
	if ( is_staff( ch ) )
	{
	    do_help( ch, "imotd" );
	    d->connected = CON_READ_IMOTD;
	}
	else
	{
	    do_help( ch, "motd" );
	    d->connected = CON_READ_MOTD;
	}
	break;

/* RT code for breaking link */
 
    case CON_BREAK_CONNECT:
	switch( *argument )
	{
        case 'y' : case 'Y':
            if ( !connect_anyway_still_allowed( d, ch ) )
                return;
            for ( d_old = descriptor_list; d_old != NULL; d_old = d_next_local )
            {
                d_next_local = d_old->next;
		if (d_old == d || d_old->character == NULL)
		    continue;

		if (str_cmp(ch->name,d_old->original ?
		    d_old->original->name : d_old->character->name))
		    continue;

		close_socket(d_old);
	    }
	    if (check_reconnect(d,ch->name,TRUE))
	    {
		login_note_success( d );
		return;
	    }
	    write_to_buffer(d,"Reconnect attempt failed.\n\rName: ",0);
            if ( d->character != NULL )
            {
                free_char( d->character );
                SET_CHAR_REF( d, character, NULL );
            }
	    d->connected = CON_GET_NAME;
	    break;

	case 'n' : case 'N':
	    write_to_buffer(d,"Name: ",0);
            if ( d->character != NULL )
            {
                free_char( d->character );
                SET_CHAR_REF( d, character, NULL );
            }
	    d->connected = CON_GET_NAME;
	    break;

	default:
	    write_to_buffer(d,"Please type Y or N? ",0);
	    break;
	}
	break;

    case CON_CONFIRM_NEW_NAME:
	switch ( *argument )
	{
        case 'y': case 'Y':
            d->guard_named = TRUE;     /* a new character's password prompt */
            snprintf( buf, sizeof(buf), "New character.\n\rGive me a password for %s: %s",
                ch->name, echo_off_str );
            write_to_buffer( d, buf, 0 );
            d->connected = CON_GET_NEW_PASSWORD;
            break;

	case 'n': case 'N':
	    write_to_buffer( d, "Ok, what IS it, then? ", 0 );
	    free_char( d->character );
	    SET_CHAR_REF( d, character, NULL );
	    d->connected = CON_GET_NAME;
	    break;

	default:
	    write_to_buffer( d, "Please type Yes or No? ", 0 );
	    break;
	}
	break;

    case CON_GET_NEW_PASSWORD:
#if defined(unix)
	write_to_buffer( d, "\n\r", 2 );
#endif

	if ( strlen(argument) < 5 )
	{
	    write_to_buffer( d,
		"Password must be at least five characters long.\n\rPassword: ",
		0 );
	    return;
	}

	/* SHA-512, every character counting (password.c). */
	if ( !password_hash( argument, ch->name, pwdnew, sizeof(pwdnew) ) )
	{
	    write_to_buffer( d,
		"New password not acceptable, try again.\n\rPassword: ",
		0 );
	    return;
	}

	free_string( ch->pcdata->pwd );
	ch->pcdata->pwd = str_dup( pwdnew );
	write_to_buffer( d, "Please retype password: ", 0 );
	d->connected = CON_CONFIRM_NEW_PASSWORD;
	break;

    case CON_CONFIRM_NEW_PASSWORD:
#if defined(unix)
	write_to_buffer( d, "\n\r", 2 );
#endif

	if ( !password_matches( argument, ch->pcdata->pwd ) )
	{
	    write_to_buffer( d, "Passwords don't match.\n\rRetype password: ",
		0 );
	    d->connected = CON_GET_NEW_PASSWORD;
	    return;
	}

	write_to_buffer( d, echo_on_str, 0 );
	write_to_buffer( d, "The following races are available:\n\r  ", 0 );
	for ( race = 1; race_table[race].name != NULL; race++ )
	{
	    if ( !race_table[race].pc_race )
		break;
	    write_to_buffer( d, race_table[race].name, 0 );
	    write_to_buffer( d, " ", 1 );
	}
	write_to_buffer( d, "\n\r", 0 );
	write_to_buffer( d, "What is your race (help for more information)? ", 0 );
	d->connected = CON_GET_NEW_RACE;
	break;

    case CON_GET_NEW_RACE:
	one_argument(argument,arg);

	if (!strcmp(arg,"help"))
	{
	    argument = one_argument(argument,arg);
	    if (argument[0] == '\0')
		do_help(ch,"race help");
	    else
		do_help(ch,argument);
            write_to_buffer(d,
		"What is your race (help for more information)? ",0);
	    break;
  	}

	race = race_lookup(argument);

	if (race == 0 || !race_table[race].pc_race)
	{
	    write_to_buffer(d,"That is not a valid race.\n\r",0);
            write_to_buffer(d,"The following races are available:\n\r  ",0);
            for ( race = 1; race_table[race].name != NULL; race++ )
            {
            	if (!race_table[race].pc_race)
                    break;
            	write_to_buffer(d,race_table[race].name,0);
            	write_to_buffer(d," ",1);
            }
            write_to_buffer(d,"\n\r",0);
            write_to_buffer(d,
		"What is your race (help for more information)? ",0);
	    break;
	}

	char_create_apply_race( ch, race );

        write_to_buffer( d, "What is your sex (M/F/N)? ", 0 );
        d->connected = CON_GET_NEW_SEX;
        break;
        

    case CON_GET_NEW_SEX:
	switch ( argument[0] )
	{
	case 'm': case 'M': char_create_apply_sex( ch, SEX_MALE );    break;
	case 'f': case 'F': char_create_apply_sex( ch, SEX_FEMALE );  break;
        case 'n': case 'N': char_create_apply_sex( ch, SEX_NEUTRAL ); break;
        default:
            write_to_buffer( d, "That is not a sex.\n\rWhat IS your sex? ", 0 );
            return;
        }

        creation_class_menu( d, ch );
        d->connected = CON_GET_NEW_CLASS;
        break;

    case CON_GET_NEW_CLASS:
	/* HELP, or HELP <class>, reads without choosing (as the race
	   question always allowed). */
	one_argument( argument, arg );
	if ( !str_cmp( arg, "help" ) || !str_cmp( arg, "?" ) )
	{
	    argument = one_argument( argument, arg );
	    creation_help( ch, argument[0] == '\0' ? "class" : argument );
	    creation_class_prompt( d );
	    break;
	}

	iClass = class_lookup(argument);

	if ( iClass == -1 )
	{
	    write_to_buffer( d, "That's not a class.\n\r", 0 );
	    creation_class_menu( d, ch );
	    return;
	}

        {
            const char *refusal = class_race_refusal( iClass, ch->race );

            if ( refusal != NULL )
            {
                write_to_buffer( d, refusal, 0 );
                write_to_buffer( d, "\n\rWhat IS your class? ", 0 );
                return;
            }
        }

        ch->class = (sh_int)iClass;

        snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "%s@%s new player.", ch->name, d->host );
        log_string( log_buf );
        record_login( ch->name, d->host, "new" );
        d->login_logged = TRUE;
        {
            char who[MAX_INPUT_LENGTH];         /* a player's address now */

            snprintf( who, sizeof(who), "%s was made there", ch->name );
            conn_guard_trust( &d->addr, who, staff_notice_level( ch, LEVEL_IMMORTAL ) );
        }
        /* An existing character logging in announces itself with its
           host; a brand new one did not, so the arrival staff would
           most want to see was the one that never reached them. */
        wizinfo( log_buf, LEVEL_IMMORTAL );
	write_to_buffer( d, "\n\r", 2 );
	creation_alignment_menu( d );
	d->connected = CON_GET_ALIGNMENT;
	break;

case CON_GET_ALIGNMENT:
	one_argument( argument, arg );
	if ( !str_cmp( arg, "help" ) || !str_cmp( arg, "?" ) )
	{
	    argument = one_argument( argument, arg );
	    creation_help( ch, argument[0] == '\0' ? "alignment" : argument );
	    write_to_buffer( d, "Which alignment (G/N/E, or HELP)? ", 0 );
	    break;
	}
	switch( argument[0])
	{
	    case 'g' : case 'G' : ch->alignment = 750;  break;
	    case 'n' : case 'N' : ch->alignment = 0;    break;
	    case 'e' : case 'E' : ch->alignment = -750; break;
	    default:
		write_to_buffer(d,"That's not a valid alignment.\n\r",0);
		creation_alignment_menu( d );
		return;
	}

	write_to_buffer(d,"\n\r",0);

	char_create_apply_class_skills( ch, ch->class, ch->alignment );
	do_help(ch,"motd");
	d->connected = CON_READ_MOTD;
	break;

case CON_DEFAULT_CHOICE:
	write_to_buffer(d,"\n\r",2);
	if (!strcmp(argument,"auto"))
	{
	    group_add(ch,class_table[ch->class].default_group,TRUE);
	    write_to_buffer(d,"Customization complete.\n\r",0);
	    write_to_buffer(d,"Please pick a weapon from the following choices:\n\r",0);
            buf[0] = '\0';
            for ( i = 0; weapon_table[i].name != NULL; i++)
                if (ch->pcdata->learned[*weapon_table[i].gsn] > 0)
                {
                    safe_strcat(buf,sizeof(buf),weapon_table[i].name);
                    safe_strcat(buf,sizeof(buf)," ");
                }
            safe_strcat(buf,sizeof(buf),"\n\rYour choice? ");
            write_to_buffer(d,buf,0);
            d->connected = CON_PICK_WEAPON;
            break;
	}

	/*
	 * parse_gen_groups takes a whole lot of work
	 */
	if (!parse_gen_groups(ch,argument))
	    write_to_buffer(d,"You need to select a weapon.\n\r",0);
	else
	{
	    write_to_buffer(d,"Please pick a weapon from the following choices:\n\r",0);
            buf[0] = '\0';
            for ( i = 0; weapon_table[i].name != NULL; i++)
                if (ch->pcdata->learned[*weapon_table[i].gsn] > 0)
                {
                    safe_strcat(buf,sizeof(buf),weapon_table[i].name);
                    safe_strcat(buf,sizeof(buf)," ");
                }
            safe_strcat(buf,sizeof(buf),"\n\rYour choice? ");
            write_to_buffer(d,buf,0);
            d->connected = CON_PICK_WEAPON;
        }
	break;

    case CON_PICK_WEAPON:
	write_to_buffer(d,"\n\r",2);
	weapon = weapon_lookup(argument);
	if (weapon == -1 || ch->pcdata->learned[*weapon_table[weapon].gsn] <= 0)
	{
	    write_to_buffer(d,"That's not a valid selection. Choices are:\n\r",0);
            buf[0] = '\0';
            for ( i = 0; weapon_table[i].name != NULL; i++)
                if (ch->pcdata->learned[*weapon_table[i].gsn] > 0)
                {
                    safe_strcat(buf,sizeof(buf),weapon_table[i].name);
                    safe_strcat(buf,sizeof(buf)," ");
                }
            safe_strcat(buf,sizeof(buf),"\n\rYour choice? ");
            write_to_buffer(d,buf,0);
            return;
        }

	/* A floor: the class proficiency may already be higher than the
	   newbie starting value, and picking it should not cost you. */
	if ( ch->pcdata->learned[*weapon_table[weapon].gsn] < STARTING_WEAPON_SKILL )
	    ch->pcdata->learned[*weapon_table[weapon].gsn] = STARTING_WEAPON_SKILL;
	write_to_buffer(d,"\n\r",2);
	do_help(ch,"motd");
	d->connected = CON_READ_MOTD;
	break;

    case CON_GEN_GROUPS:
	if (!parse_gen_groups(ch,argument))
	    write_to_buffer(d,"Errors encountered, customization continues.\n\r",0);
	else
	{
	    write_to_buffer(d,"Customization complete.\n\r",0);
            write_to_buffer(d,"Please pick a weapon from the following choices:\n\r",0);
            buf[0] = '\0';
            for ( i = 0; weapon_table[i].name != NULL; i++)
                if (ch->pcdata->learned[*weapon_table[i].gsn] > 0)
                {
                    safe_strcat(buf,sizeof(buf),weapon_table[i].name);
                    safe_strcat(buf,sizeof(buf)," ");
                }
            safe_strcat(buf,sizeof(buf),"\n\rYour choice? ");
            write_to_buffer(d,buf,0);
            d->connected = CON_PICK_WEAPON;
        }
	break;

    case CON_READ_IMOTD:
	write_to_buffer(d,"\n\r",2);
        do_help( ch, "motd" );
        d->connected = CON_READ_MOTD;
	break;

    case CON_READ_MOTD:
        if ( ch->pcdata == NULL || ch->pcdata->pwd[0] == '\0')
        {
            write_to_buffer( d, "Warning! Null password!\n\r",0 );
            write_to_buffer( d, "Please report old password with bug.\n\r",0);
            write_to_buffer( d,
                "Type 'password null <new password>' to fix.\n\r",0);
        }

        /* Clear any pager state left from do_help(motd) -- nanny bypasses the
           pager loop so showstr_point can never be consumed from here. */
        if (d->showstr_head)
        {
            free_mem(d->showstr_head, clamp_size_to_int( strlen(d->showstr_head) + 1u ) );
            d->showstr_head = NULL;
        }
        d->showstr_point = NULL;

        /* The connection can take colour; whether this character wants
           it is their saved choice (COLOR OFF), which a login used to
           overwrite. A new character starts with it on (save.c). */
        d->color = true;
        if ( !IS_NPC(ch) && ch->pcdata != NULL )
            color_update_defaults( ch, false );

        /* Free gen_data now that character creation customization is done */
        if (!IS_NPC(ch) && ch->gen_data != NULL)
        {
            free_mem(ch->gen_data, sizeof(*ch->gen_data));
            ch->gen_data = NULL;
        }

        /* A new character's name may have been taken while they chose
           their race and class: by a creation that finished first, or
           one still running. Never let two enter as one name. */
        if ( ch->level == 0 && !new_name_still_free( d ) )
            return;

        write_to_buffer( d, "\n\rWelcome to the Times of Chaos.  May your stay be ... interesting.\n\r", 0 );
	register_character( ch );
	d->connected	= CON_PLAYING;
	d->login_logged	= FALSE;        /* close_socket's CON_PLAYING path ends it now */
	reset_char(ch);

	/* Initialize session tracking for this login */
	if (!IS_NPC(ch))
	{
	    ch->pcdata->session_logon       = current_time;
	    ch->pcdata->played_at           = current_time;
	    ch->pcdata->session_start_exp   = ch->exp;
	    ch->pcdata->session_start_level = (int)ch->level;
	    ch->pcdata->session_kills       = 0;
	    ch->pcdata->session_pk_kills    = 0;
	    ch->pcdata->session_deaths      = 0;
	    ch->pcdata->session_quests      = 0;
	}

	{
	    bool is_new_character = ( ch->level == 0 );

	    /* The diary's page for today, before anything moves them: a new
	       character's name may hold an old diary, set aside here
	       (diary.c). */
	    diary_login( ch, is_new_character );
	    /* Where a login puts them is the login's, in the journals (it
	       read "(game loop)"). Put back once the pet is placed. */
	    const char *login_was = playlog_reason( "login" );

	    if ( is_new_character )
	    {
	        char_create_finalize_level1( ch );
	        char_to_room( ch, get_room_index( ROOM_VNUM_SCHOOL ) );
	        char_create_send_welcome( ch );
	        save_char_obj( ch );
	    }
	    else if ( ch->in_room != NULL )
	    {
	        /* A free character saved in the cell starts at the Temple;
	           a prisoner is held in it by char_to_room (jail.c). */
	        jail_login_place( ch );
	        char_to_room( ch, ch->in_room );
	        if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->web_welcome )
	        {
	            ch->pcdata->web_welcome = false;
	            char_create_send_welcome( ch );
	            save_char_obj( ch );
	        }
	    }
	    else if ( IS_IMMORTAL(ch) )
	    {
	        char_to_room( ch, get_room_index( ROOM_VNUM_CHAT ) );
	    }
	    else
	    {
	        char_to_room( ch, get_room_index( ROOM_VNUM_TEMPLE ) );
	    }

	    /* A death of theirs never recorded: this file still holds
	       everything, and the corpse goes (corpses.c) -- before anything
	       here saves them. */
	    if ( !is_new_character )
	        corpse_registry_login( ch );
	    /* A jail term that ran out while they were away ends now, saved,
	       before they look at anything (jail.c). */
	    if ( !is_new_character )
	        jail_login( ch );
	    act( "$n has entered the game.", ch, NULL, NULL, TO_ROOM );
	    do_look( ch, "auto" );

	    /* The pet comes in with its owner. This was lost in November
	       2025, so a saved pet loaded with no room: invisible, refused a
	       replacement at the shop, and erased by the next save. */
	    if ( ch->pet != NULL && ch->pet->in_room == NULL && ch->in_room != NULL )
	    {
	        char_to_room( ch->pet, ch->in_room );
	        act( "$n has entered the game.", ch->pet, NULL, NULL, TO_ROOM );
	    }
	    playlog_reason( login_was );
	    /* A mount is saved with its saddle but never as ridden (save.c,
	       fwrite_pet): it comes in beside its owner, saddled, and RIDE
	       mounts it again. The flag that you are riding was saved too,
	       and came back with no mount under it -- a rider cannot be
	       bashed, tripped or shoved -- so it is cleared at the load
	       (load_char_obj) and once more here. */
	    if ( !IS_NPC(ch) && ch->pcdata->mounted
	    &&   ( ch->pet == NULL || !ch->pet->ridden ) )
	        ch->pcdata->mounted = false;

	    /* Psionics owed or handed back: here, past the password and with
	       a real descriptor, never inside load_char_obj. */
	    psionic_login( ch );
	    /* Areas walked end to end before that was counted (maps.c). */
	    map_login( ch );
	    /* Rested experience banked while they were away (rested.c). */
	    rest_xp_on_login( ch );
	    /* The quest cooldown ran while they were away (quest.c). */
	    quest_login_cooldown( ch );
	    /* A dungeon run that is still open, or one a crash closed
	       (its cooldown refunded) (dungeon.c). */
	    dungeon_login( ch );
	    /* Corrections for bugs since fixed, each once per character
	       (fixes.c); a character just made is born correct. */
	    /* Their identity in the recovery ledger, which outlives any
	       restore of their file (recovery.c). */
	    recovery_player_login( ch, is_new_character );
	    /* A serial of their own, and a new character an Id nobody else
	       holds (save.c): written down at once, so a crash before the
	       next save does not hand them another. */
	    if ( player_identity_login( ch, is_new_character ) )
	        save_char_obj( ch );
	    player_fixes_login( ch, is_new_character );
	    /* A monk or necromancer from level 6 in another guild is put back
	       in their own, before the grant reads the guild (abilities.c). */
	    own_guild_login( ch );
	    /* The new abilities: an older character's free grant and the
	       notice, once per release; a new one is only marked
	       (abilities.c). */
	    abilities_launch_login( ch, is_new_character );
	    /* The bestiary's back-credit, once, and any bestiary
	       achievement already made (bestiary.c). */
	    bestiary_login( ch, is_new_character );
	    /* LEGACY: picks a later class can learn reopen, and open ones
	       are announced -- boxed once, a line after (legacy.c). */
	    legacy_login( ch );
	    /* The big update's alert, each login until UPDATE CLEAR; a
	       new character is only marked (changes.c). */
	    update_alert_login( ch, is_new_character );
	    /* timesofchaos.com: a small box at a character's first three
	       logins from Dec 6, 2026, then never (changes.c). */
	    web_notice_login( ch );
	    /* Untrained psionics: remind mortals up to three logins once a
	       granted power is trainable at their level (changes.c), skipping
	       a login that just granted or restored powers. */
	    if ( !IS_NPC(ch) && ch->pcdata != NULL && !ch->pcdata->psi_login_acted )
	        psionic_notice_login( ch );
	    /* The immortal full kit: every skill and spell at 100% from
	       level 66, by level (handler.c), and put back below it; a file
	       from before its snapshots gets one (abilities.c). */
	    full_kit_login( ch, is_new_character );
	    /* Their password moved to SHA-512 at this login: say so, once,
	       and write it down (login_password_upgrade). */
	    if ( !IS_NPC(ch) && ch->pcdata->pwd_upgraded )
	    {
	        ch->pcdata->pwd_upgraded = false;
	        password_upgrade_notice( ch );
	        save_char_obj( ch );
	    }
	    /* Staff restores a crash or a failed save left pending, settled
	       by the mark in their file; then restores asked for through git,
	       once each (recovery.c, restores.c). */
	    if ( !is_new_character )
	    {
	        recovery_reconcile_login( ch );
	        restores_login( ch );
	    }

            snprintf( buf, sizeof(buf), "%s has entered the game.", ch->name );
            wizinfo( buf, staff_notice_level( ch, ch->level ) );

	    {
		int earned_before = achievement_earned_count(ch);
		int points_before = achievement_points(ch);
		int earned_after;
		int points_after;

		achievement_check_state(ch, false);
		earned_after = achievement_earned_count(ch);
		points_after = achievement_points(ch);
		if (earned_after > earned_before)
		{
		    snprintf(buf, sizeof(buf),
			"\n\rYour existing progress unlocked {0F%d{00 achievement%s "
			"worth {0D%d{00 points. Type {0FACHIEVEMENTS{00 to review them.\n\r",
			earned_after - earned_before,
			earned_after - earned_before == 1 ? "" : "s",
			points_after - points_before);
		    send_to_char(buf, ch);
		}
	    }

	    /* Last, so it is the thing left on screen: unread notes for
	       anyone, and player reports for staff. Both used to be
	       silent -- a report went into a flat file that nothing in
	       the game ever mentioned again. */
	    /* The tutorial says it is on, and how to turn it off. */
	    tutorial_login( ch, is_new_character );
	    holiday_login_notice( ch );
	    report_login_notice( ch );
	}
	break;
    }

    return;
}


/*
 * Parse a name for acceptability.
 */
bool check_parse_name( char *name )
{
    /*
     * Reserved words.
     */
    if ( is_name( name, "all auto immortal self someone something the you loner none" ) )
	return FALSE;
    /* The sender of the board's replies to players' reports (bugreply.c):
       a character by that name could sign notes as the staff do. */
    if ( !str_cmp( name, "immortals" ) )
	return FALSE;

    if (str_cmp(capitalize(name),"Alander") && (!str_prefix("Aland",name)
    || !str_suffix("alander",name)))
	return FALSE;

    /*
     * Length restrictions.
     */
    if ( strlen(name) < 2 )
	return FALSE;

#if defined(MSDOS)
    if ( strlen(name) > 8 )
	return FALSE;
#endif

#if defined(macintosh) || defined(unix)
    if ( strlen(name) > 12 )
	return FALSE;
#endif

    /*
     * Alphanumerics only.
     * Lock out IllIll twits.
     */
    {
	char *pc;
	bool fIll,adjcaps = FALSE,cleancaps = FALSE;
 	int total_caps = 0;

	fIll = TRUE;
	for ( pc = name; *pc != '\0'; pc++ )
	{
	    if ( !isalpha(*pc) )
		return FALSE;

	    if ( isupper(*pc)) /* check for clustered caps */
	    {
		if (adjcaps)
		    cleancaps = TRUE;
		total_caps++;
		adjcaps = TRUE;
	    }
	    else
		adjcaps = FALSE;

	    if ( LOWER(*pc) != 'i' && LOWER(*pc) != 'l' )
		fIll = FALSE;
	}

	if ( fIll )
	    return FALSE;

        {
            size_t name_len = strlen(name);

            if (cleancaps || ((size_t) total_caps > name_len / 2 && name_len < 3))
                return FALSE;
        }
    }

    return TRUE;
}


/*
 * Whether a connection is banned (review, 2026-11-06).
 *
 * A ban that is an address -- IPv4 or IPv6, in any spelling -- is compared
 * with the connection's address by family and bytes, whatever the resolver
 * has done to the host name: it is asked of d->addr, which never changes.
 * The host string used to be all a ban was compared with, and the resolver
 * replaces it, so a numeric ban stopped matching the moment a PTR name came
 * back. Any other ban is a host name, compared with the name the resolver
 * gave -- only once it has given one; dns_collect asks again when it does.
 */
static bool check_ban( DESCRIPTOR_DATA *d, int type )
{
    BAN_DATA *pban;

    UNUSED_PARAM(type);

    if ( d == NULL )
        return FALSE;
    for ( pban = ban_list; pban != NULL; pban = pban->next )
    {
        NET_ADDR banned;

        if ( pban->name == NULL || pban->name[0] == '\0' )
            continue;
        if ( net_addr_parse( pban->name, &banned ) )
        {
            if ( net_addr_equal( &banned, &d->addr ) )
                return TRUE;
            continue;
        }
        if ( d->host_resolved && d->host != NULL && !str_cmp( pban->name, d->host ) )
            return TRUE;
    }

    return FALSE;
}


/*
 * Resolve a weapon choice to a table index.
 */
static int weapon_lookup( const char *name )
{
    int i;

    for ( i = 0; weapon_table[i].name != NULL; i++ )
    {
        if ( !str_prefix( name, weapon_table[i].name ) )
            return i;
    }

    return -1;
}


/*
 * Look for link-dead player to reconnect.
 */
/*
 * A creator always arrives unseen (owner, 2026-10-22): wizinvis at their
 * own trust, unless they left wizinvis at a level they chose. Called once
 * the password is accepted -- a fresh login and a reconnect alike --
 * before the first notice, so none goes below it.
 */
static void creator_arrives_unseen( CHAR_DATA *ch )
{
    if ( ch != NULL && is_creator( ch ) && !IS_SET( ch->act, PLR_WIZINVIS ) )
    {
        SET_BIT( ch->act, PLR_WIZINVIS );
        ch->invis_level = LEVEL_CREATOR;
    }
}

bool check_reconnect( DESCRIPTOR_DATA *d, char *name, bool fConn )
{
    CHAR_DATA *ch;
    LIST_ITERATOR iter;
    char buf[MAX_STRING_LENGTH];

    UNUSED_PARAM(name);

    FOR_EACH_CHARACTER( iter, ch )
    {
        if ( !IS_NPC(ch)
        &&   (!fConn || ch->desc == NULL)
	&&   !str_cmp( d->character->name, ch->name ) )
	{
	    if ( fConn == FALSE )
	    {
		free_string( d->character->pcdata->pwd );
		d->character->pcdata->pwd = str_dup( ch->pcdata->pwd );
	    }
	    else
	    {
		free_char( d->character );
		SET_CHAR_REF( d, character, ch );
		SET_DESC_REF( ch, desc, d );
		ch->timer	 = 0;
		/* A reconnect is an arrival too (review, 2026-10-23). */
		creator_arrives_unseen( ch );
		send_to_char(
		    "Reconnecting. Type replay to see missed tells.\n\r", ch );
                act( "$n has reconnected.", ch, NULL, NULL, TO_ROOM );
                snprintf( log_buf, 2 * MAX_INPUT_LENGTH, "%s@%s reconnected.", ch->name, d->host );
                log_string( log_buf );
                record_login( ch->name, d->host, "reconnect" );
                snprintf( buf, sizeof(buf), "%s@%s has reconnected.",
                          ch->name, d->host );
                wizinfo( buf, staff_notice_level( ch, ch->level ) );
                wizinfo_same_host( d, ch );
                d->connected = CON_PLAYING;
	    }
	    return TRUE;
	}
    }

    return FALSE;
}


/*
 * Check if already playing.
 */
bool check_playing( DESCRIPTOR_DATA *d, char *name )
{
    DESCRIPTOR_DATA *dold;

    for ( dold = descriptor_list; dold; dold = dold->next )
    {
	if ( dold != d
	&&   dold->character != NULL
	&&   dold->connected != CON_GET_NAME
	&&   dold->connected != CON_GET_OLD_PASSWORD
	&&   !str_cmp( name, dold->original
	         ? dold->original->name : dold->character->name ) )
	{
	    write_to_buffer( d, "That character is already playing.\n\r",0);
	    write_to_buffer( d, "Do you wish to connect anyway (Y/N)?",0);
	    d->connected = CON_BREAK_CONNECT;
	    return TRUE;
	}
    }

    return FALSE;
}


void stop_idling( CHAR_DATA *ch )
{
    if ( ch == NULL
    ||   ch->desc == NULL
    ||   ch->desc->connected != CON_PLAYING
    ||   ch->was_in_room == NULL
    ||   ch->in_room == NULL
    ||   ch->in_room->vnum != ROOM_VNUM_LIMBO)
	return;

    ch->timer = 0;
    char_from_room( ch );
    char_to_room( ch, ch->was_in_room );
    ch->was_in_room	= NULL;
    act( "$n has returned from the void.", ch, NULL, NULL, TO_ROOM );
    return;
}


/*
 * Write to one char using a dynamic string buffer.
 */
void send_to_char_dstring( const DString *txt, CHAR_DATA *ch )
{
    DString colorized;
    bool allow_color;

    if ( txt == NULL || ch == NULL || ch->desc == NULL )
        return;

    allow_color = color_is_enabled( ch );

    dstring_init( &colorized );
    color_convert( dstring_cstr( txt ), ch, allow_color, &colorized );
    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->screenreader )
        reader_simplify( &colorized );
    write_to_buffer_raw( dstring_cstr( &colorized ), ch );
    dstring_free( &colorized );
}

/*
 * Backward compatible helper that wraps const strings into DString.
 */
void send_to_char( const char *txt, CHAR_DATA *ch )
{
    DString buffer;

    if ( txt == NULL )
        return;

    dstring_init_copy( &buffer, txt );
    send_to_char_dstring( &buffer, ch );
    dstring_free( &buffer );
}

void write_to_buffer_raw( const char *txt, CHAR_DATA *ch )
{
    if ( txt == NULL || ch == NULL || ch->desc == NULL )
    {
        return;
    }

    write_to_buffer( ch->desc, txt, (int)strlen( txt ) );
}

/*
 * Write to a specific room
 */
void send_to_room( const char *txt, int vnum )
{ 
    CHAR_DATA *ch;
    LIST_ITERATOR iter;

    FOR_EACH_CHARACTER( iter, ch )
        if ( ch->in_room != NULL && ch->in_room->vnum == vnum )
            send_to_char( txt, ch );
}

/*
 * Send a page to one char.
 */
void page_to_char( const char *txt, CHAR_DATA *ch )
{
    DString colorized;
    const char *page_text;

    if ( txt == NULL || ch->desc == NULL)
        return;

    if (ch->lines == 0 )
    {
        send_to_char(txt,ch);
        return;
    }

    dstring_init( &colorized );
    color_convert( txt, ch, color_is_enabled( ch ), &colorized );
    if ( !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->screenreader )
        reader_simplify( &colorized );
    page_text = dstring_cstr( &colorized );

    /*
     * The pager holds its text in one alloc_mem block, and a request past
     * the largest (32704) aborts the game. CHANGES ALL grew past that on
     * 2026-10-21: anyone with paging on who typed it would have taken the
     * game down. Text that big goes out unpaged; write_to_buffer sends it
     * in pieces.
     */
    if ( strlen( page_text ) + 1u >= 32000u )
    {
        write_to_buffer( ch->desc, page_text, 0 );
        dstring_free( &colorized );
        return;
    }

    if (ch->desc->showstr_head)
    {
        const size_t txt_len = strlen( page_text );
        const size_t head_len = strlen( ch->desc->showstr_head );
        const size_t total_len = txt_len + head_len + 1u;

        if ( total_len < 32000u )
        {
            ptrdiff_t point_offset = ch->desc->showstr_point - ch->desc->showstr_head;
            char *ptr = alloc_mem( clamp_size_to_int( total_len ) );

            safe_strcpy(ptr, total_len, ch->desc->showstr_head);
            safe_strcat(ptr, total_len, page_text);
            ch->desc->showstr_point = ptr + point_offset;
            free_mem(ch->desc->showstr_head, clamp_size_to_int( head_len + 1u ) );
            ch->desc->showstr_head = ptr;
        }
        else
        {
            free_mem(ch->desc->showstr_head, clamp_size_to_int( head_len + 1u ) );
            ch->desc->showstr_head = NULL;
        }
    }

    if (ch->desc->showstr_head == NULL)
    {
        const size_t txt_len = strlen( page_text );

        ch->desc->showstr_head = alloc_mem( clamp_size_to_int( txt_len + 1u ) );
        safe_strcpy(ch->desc->showstr_head, txt_len + 1u, page_text);
        ch->desc->showstr_point = ch->desc->showstr_head;
    }

    if (ch->desc->showstr_point)
        show_string(ch->desc,"");

    dstring_free( &colorized );
}


/* string pager */
void show_string(struct descriptor_data *d, char *input)
{
    char buffer[4*MAX_STRING_LENGTH];
    char buf[MAX_INPUT_LENGTH];
    register char *scan, *chk;
    int lines = 0, toggle = 1;
    int show_lines;

    one_argument(input,buf);
    if (buf[0] != '\0')
    {
	if (d->showstr_head)
	{
            free_mem(d->showstr_head, clamp_size_to_int( strlen(d->showstr_head) + 1u ) );
            d->showstr_head = 0;
        }
        d->showstr_point  = 0;
        return;
    }

    if (d->character)
	show_lines = d->character->lines;
    else
	show_lines = 0;

    for (scan = buffer; ; scan++, d->showstr_point++)
    {
	/* A page longer than the buffer goes out in pieces: showstr_head
	   holds up to twice what buffer does, and a page with no line
	   breaks (or LINES 0) ran off its end (review, Dec 4, 2026). */
	if ( scan >= buffer + sizeof(buffer) - 1 )
	{
	    *scan = '\0';
	    write_to_buffer( d, buffer, strlen_to_int( buffer ) );
	    scan = buffer;
	}
	if (((*scan = *d->showstr_point) == '\n' || *scan == '\r')
	    && (toggle = -toggle) < 0)
	    lines++;

	else if (!*scan || (show_lines > 0 && lines >= show_lines))
	{
	    *scan = '\0';
            write_to_buffer(d,buffer,strlen_to_int(buffer));
            chk = d->showstr_point;
            while (isspace(*chk))
                chk++;

            if (!*chk)
            {
                if (d->showstr_head)
                {
                    free_mem(d->showstr_head, clamp_size_to_int( strlen(d->showstr_head) + 1u ) );
                    d->showstr_head = 0;
                }
                d->showstr_point  = 0;
            }
            else
            {
                write_to_buffer(d,"[Hit Return to continue]\n\r",0);
            }
            return;
        }
    }
    return;
}
	

/*
 * The primary output interface for individual characters.
 */
static void act_log_missing_arg( const char *code_desc, char code_char,
                                 const DString *format, CHAR_DATA *ch,
                                 int type )
{
    char logbuf[MAX_STRING_LENGTH];

    if ( ch == NULL || format == NULL )
        return;

    snprintf( logbuf, sizeof(logbuf),
              "Act warning: %s (code %c) for '%s' type %d message '%s'",
              code_desc,
              code_char,
              ch->name ? ch->name : "(null)",
              type,
              dstring_cstr( format ) );
    log_string( logbuf );
}

/*
 * Set while act_speech() is delivering something a character said or
 * emoted, so act_new() can leave out whoever IGNOREs the speaker. Only
 * speech: a blow, an arrival or a spell still reaches everybody.
 */
static bool act_is_speech = false;
/* fight.c's dam_message, around the acts of one routine blow: the damage
   it did, else -1 (SCREENREADER COMBAT, combat_blow_wanted). */
int act_blow_dam = -1;

/*
 * What to call an exit in "The $d is closed.": the noun among its
 * keywords, not the first word (players' logs, 2026-11-13: "The locked is
 * closed." 32 times, from Hyrule's "locked dungeon door", and "The wooden
 * is closed."). A door, gate or the like named anywhere in the list wins;
 * otherwise the first word, as it always was.
 */
void door_noun( const char *keywords, char *out, size_t size )
{
    static const char *const nouns[] = {
        "door", "gate", "trapdoor", "hatch", "portcullis", "grate", "grating",
        "doors", "gates", "panel", "curtain", "shutter", "bars", NULL
    };
    char word[MAX_INPUT_LENGTH];
    const char *p;
    int n;

    for ( n = 0; nouns[n] != NULL; n++ )
        for ( p = one_argument_const( keywords, word ); word[0] != '\0';
              p = one_argument_const( p, word ) )
            if ( !str_cmp( word, nouns[n] ) )
            {
                toc_strlcpy( out, nouns[n], size );
                return;
            }
    one_argument_const( keywords, word );
    toc_strlcpy( out, word[0] != '\0' ? word : "door", size );
}

void act_new( const DString *format, CHAR_DATA *ch, const void *arg1,
              const void *arg2, int type, int min_pos )
{
    static char * const he_she  [] = { "it",  "he",  "she" };
    static char * const him_her [] = { "it",  "him", "her" };
    static char * const his_her [] = { "its", "his", "her" };

    char fname[MAX_INPUT_LENGTH];
    CHAR_DATA *to;
    CHAR_DATA *vch = (CHAR_DATA *)(uintptr_t) arg2;
    OBJ_DATA *obj1 = (OBJ_DATA  *)(uintptr_t) arg1;
    OBJ_DATA *obj2 = (OBJ_DATA  *)(uintptr_t) arg2;
    const char *str;
    const char *i;
    DString buf;
    unsigned char color_slot;
    bool allow_color;
 
    /*
     * Discard null and zero-length messages.
     */
    if ( format == NULL || dstring_length( format ) == 0 )
        return;

    /* discard null rooms and chars */
    if (ch == NULL || ch->in_room == NULL)
	return;

    dstring_init( &buf );

    to = ch->in_room->people;
    if ( type == TO_VICT )
    {
        if ( vch == NULL )
        {
            bug( "Act: null vch with TO_VICT.", 0 );
            dstring_free( &buf );
            return;
        }
        if ( vch->in_room == NULL )
        {
            dstring_free( &buf );
            return;
        }
        to = vch->in_room->people;
    }
 
    for ( ; to != NULL; to = to->next_in_room )
    {
        if ( to->desc == NULL || to->position < min_pos )
            continue;
 
        if ( type == TO_CHAR && to != ch )
            continue;
        if ( type == TO_VICT && ( to != vch || to == ch ) )
            continue;
        if ( type == TO_ROOM && to == ch )
            continue;
        if ( type == TO_NOTVICT && (to == ch || to == vch) )
            continue;

        /*
         * A wizinvis actor leaves no trace with those below the level:
         * not "someone has arrived", not "someone appears in the room".
         * Messages aimed at a victim still land, naming the actor "an
         * immortal" (pers_acting_on) -- being slain or poked with no
         * message at all would be worse than knowing who did it.
         */
        if ( ( type == TO_ROOM || type == TO_NOTVICT )
          && wizinvis_hides( ch, to ) )
            continue;
        /* ...nor as the one acted on: "the goblin's slash hits someone"
           tells the room somebody is standing there. */
        if ( type == TO_NOTVICT && vch != NULL && wizinvis_hides( vch, to ) )
            continue;
        /* SAY, EMOTE and POSE: not to anyone who IGNOREs the speaker. */
        if ( act_is_speech && to != ch && is_ignoring( to, ch ) )
            continue;
        /* A routine blow's line, past whoever asked for fewer of them
           (SCREENREADER COMBAT; dam_message sets act_blow_dam). */
        if ( act_blow_dam >= 0
          && !combat_blow_wanted( to, type == TO_VICT, type == TO_CHAR, act_blow_dam ) )
            continue;
 
        dstring_clear( &buf );
        allow_color = color_is_enabled( to );
        str     = dstring_cstr( format );
        while ( *str != '\0' )
        {
            if ( *str == '\x02' )
            {
                ++str;
                if ( *str == '\0' )
                {
                    break;
                }

                color_append_marker( &buf, to, allow_color, (unsigned char)*str );
                ++str;
                continue;
            }

            if ( color_token_prefix( *str )
              && color_parse_slot( str + 1, &color_slot ) )
            {
                color_append_marker( &buf, to, allow_color, color_slot );
                str += 3;
                continue;
            }

            if ( *str != '$' )
            {
                dstring_append_char( &buf, *str );
                ++str;
                continue;
            }
            ++str;
            /* A '$' that ends the text (a PMOTE or an AFK message ending
               in one) is a plain '$': the ++str after the switch stepped
               past the end into the heap (review, Dec 4, 2026). */
            if ( *str == '\0' )
            {
                dstring_append_char( &buf, '$' );
                break;
            }

            switch ( *str )
            {
            default:
                bug( "Act: bad code %d.", *str );
                i = " <@@@> ";
                break;

            /* Thx alex for 't' idea */
            case 't':
                if ( arg1 == NULL )
                {
                    bug( "Act: missing arg1 for code %c.", *str );
                    i = " <@@@> ";
                }
                else
                {
                    i = (char *)(uintptr_t) arg1;
                }
                break;

            case 'T':
                if ( arg2 == NULL )
                {
                    bug( "Act: missing arg2 for code %c.", *str );
                    act_log_missing_arg( "missing arg2", *str, format, ch, type );
                    i = " <@@@> ";
                }
                else
                {
                    i = (char *)(uintptr_t) arg2;
                }
                break;

            case 'n':
                /* Aimed at this reader: an unseen immortal is "an
                   immortal". To a room, "someone" as ever. */
                i = type == TO_VICT ? pers_acting_on( ch, to )
                                    : PERS( ch, to );
                break;

            case 'N':
                if ( vch == NULL )
                {
                    bug( "Act: missing victim for code %c.", *str );
                    i = " <@@@> ";
                }
                else
                {
                    i = PERS( vch, to );
                }
                break;

            case 'e':
                i = he_she[URANGE(0, ch->sex, 2)];
                break;

            case 'E':
                if ( vch == NULL )
                {
                    bug( "Act: missing victim for code %c.", *str );
                    i = " <@@@> ";
                }
                else
                {
                    i = he_she[URANGE(0, vch->sex, 2)];
                }
                break;

            case 'm':
                i = him_her[URANGE(0, ch->sex, 2)];
                break;

            case 'M':
                if ( vch == NULL )
                {
                    bug( "Act: missing victim for code %c.", *str );
                    i = " <@@@> ";
                }
                else
                {
                    i = him_her[URANGE(0, vch->sex, 2)];
                }
                break;

            case 's':
                i = his_her[URANGE(0, ch->sex, 2)];
                break;

            case 'S':
                if ( vch == NULL )
                {
                    bug( "Act: missing victim for code %c.", *str );
                    i = " <@@@> ";
                }
                else
                {
                    i = his_her[URANGE(0, vch->sex, 2)];
                }
                break;

            case 'p':
                if ( obj1 == NULL )
                {
                    bug( "Act: missing object for code %c.", *str );
                    i = " <@@@> ";
                }
                else
                {
                    i = can_see_obj( to, obj1 )
                        ? obj1->short_descr
                        : "something";
                }
                break;

            case 'P':
                if ( obj2 == NULL )
                {
                    bug( "Act: missing object for code %c.", *str );
                    act_log_missing_arg( "missing object", *str, format, ch, type );
                    i = " <@@@> ";
                }
                else
                {
                    i = can_see_obj( to, obj2 )
                        ? obj2->short_descr
                        : "something";
                }
                break;

            case 'd':
                if ( arg2 == NULL || ((char *)(uintptr_t) arg2)[0] == '\0' )
                {
                    i = "door";
                }
                else
                {
                    door_noun( (const char *)(uintptr_t) arg2, fname, sizeof(fname) );
                    i = fname;
                }
                break;
            }

            ++str;
            /* Substituted text carries colour the way the format does:
               a coloured gossip, a builder's coloured short description.
               It used to go out raw, so the speaker saw colour and every
               listener a literal "{0B". */
            while ( *i != '\0' )
            {
                if ( color_token_prefix( *i )
                  && color_parse_slot( i + 1, &color_slot ) )
                {
                    color_append_marker( &buf, to, allow_color, color_slot );
                    i += 3;
                    continue;
                }
                dstring_append_char( &buf, *i );
                ++i;
            }
        }

        dstring_append_char( &buf, '\n' );
        dstring_append_char( &buf, '\r' );
        {
            /* Capitalise the first letter, past any colour codes a
               social or channel opens with: "an immortal pokes you"
               began with an escape sequence, and UPPER of that is
               itself. */
            size_t at = 0, len = dstring_length( &buf );

            while ( at + 1 < len && buf.data[at] == '\x1b'
                 && buf.data[at + 1] == '[' )
            {
                at += 2;
                while ( at < len && !isalpha( (unsigned char)buf.data[at] ) )
                    ++at;
                if ( at < len )
                    ++at;
            }
            if ( at < len )
                buf.data[at] = UPPER(buf.data[at]);
        }
        write_to_buffer( to->desc, dstring_cstr( &buf ), (int)dstring_length( &buf ) );
    }

    dstring_free( &buf );
    return;
}

void act_new_cstr( const char *format, CHAR_DATA *ch, const void *arg1,
              const void *arg2, int type, int min_pos )
{
    DString dformat;

    if ( format == NULL )
        return;

    dstring_init_copy( &dformat, format );
    act_new( &dformat, ch, arg1, arg2, type, min_pos );
    dstring_free( &dformat );
}

/* act_new_cstr for speech: whoever IGNOREs the speaker is left out. */
void act_speech( const char *format, CHAR_DATA *ch, const void *arg1,
                 const void *arg2, int type, int min_pos )
{
    bool was = act_is_speech;

    act_is_speech = true;
    act_new_cstr( format, ch, arg1, arg2, type, min_pos );
    act_is_speech = was;
}

void act( const char *format, CHAR_DATA *ch, const void *arg1, const void *arg2, int type )
{
    /* to be compatible with older code */
    act_new_cstr( format, ch, arg1, arg2, type, POS_RESTING );
}

/*
 * Process the web admin queue file.
 * Optimizes disk I/O by checking for file existence/size with stat first.
 */
#define QUEUE_FILE "webadmin.queue"


/*
 * The website's commands (owner, Dec 6, 2026: "if you are logging in as an
 * immortal you should be able to see and do commands from the web that you'd
 * be able to do in game"). Each runs as a stand-in for the staff member's
 * linked character, at that character's own rank: the dashboard sends the
 * rank (webadmin/server.py, from the save file), the creator's included,
 * which no trust value reaches -- web_actor_creator stands in for it in
 * is_creator. What the command prints is caught on a private descriptor
 * and written to webcmd/<id>.txt for the page to show.
 */
CHAR_DATA *web_actor = NULL;
bool       web_actor_creator = FALSE;

#define WEB_RESULT_DIR   "webcmd"
#define WEB_CAPTURE_MAX  60000

static DESCRIPTOR_DATA *web_capture_desc = NULL;
/* Static: alloc_mem's largest block is under 32K (db.c rgSizeList). */
static char    web_capture_store[WEB_CAPTURE_MAX];
static char   *web_capture_buf = NULL;
static size_t  web_capture_len = 0;
static bool    web_capture_full = FALSE;

/* Called first thing by write_to_buffer: output for the stand-in. */
static bool web_capture_take( DESCRIPTOR_DATA *d, const char *txt, int length )
{
    size_t n;

    if ( d == NULL || d != web_capture_desc )
        return FALSE;
    if ( txt == NULL || web_capture_buf == NULL || web_capture_full )
        return TRUE;
    n = length > 0 ? (size_t)length : strlen( txt );
    /* Room is kept for the "[output cut short]" note. */
    if ( web_capture_len + n >= WEB_CAPTURE_MAX - 64 )
    {
        n = WEB_CAPTURE_MAX - 64 - web_capture_len;
        web_capture_full = TRUE;
    }
    memcpy( web_capture_buf + web_capture_len, txt, n );
    web_capture_len += n;
    web_capture_buf[web_capture_len] = '\0';
    return TRUE;
}

/* What a stand-in may not do from the website: hand its connection to
   another body, listen to someone else's, or end, delete, re-password or
   remort a character. Checked by interpret before it dispatches. */
bool web_command_refuses( const CHAR_DATA *ch, DO_FUN *fun )
{
    if ( ch == NULL || ch != web_actor )
        return FALSE;
    return fun == do_switch || fun == do_snoop || fun == do_return
        || fun == do_quit   || fun == do_delete || fun == do_password
        || fun == do_remort;
}

bool web_result_id_ok( const char *id )
{
    size_t i, n;

    if ( id == NULL )
        return FALSE;
    n = strlen( id );
    if ( n < 16 || n > 64 )
        return FALSE;
    for ( i = 0; i < n; i++ )
        if ( !( ( id[i] >= '0' && id[i] <= '9' ) || ( id[i] >= 'a' && id[i] <= 'f' ) ) )
            return FALSE;
    return TRUE;
}

void web_result_write( const char *id, const char *text )
{
    char path[256], tmp[272];
    FILE *fp;

    if ( !web_result_id_ok( id ) )
        return;
    mkdir( WEB_RESULT_DIR, 0700 );
    snprintf( path, sizeof(path), "%s/%s.txt", WEB_RESULT_DIR, id );
    snprintf( tmp, sizeof(tmp), "%s.tmp", path );
    fp = fopen( tmp, "w" );
    if ( fp == NULL )
        return;
    fputs( text != NULL ? text : "", fp );
    if ( fclose( fp ) != 0 || rename( tmp, path ) != 0 )
        unlink( tmp );
}

bool web_name_held_elsewhere( const char *name )
{
    return name_held_elsewhere( NULL, name );
}

bool web_host_banned_newbies( const char *host )
{
    DESCRIPTOR_DATA fake;

    if ( host == NULL || host[0] == '\0' )
        return FALSE;
    memset( &fake, 0, sizeof(fake) );
    net_addr_parse( host, &fake.addr );
    fake.host = str_dup( host );
    fake.host_resolved = TRUE;
    {
        bool banned = check_ban( &fake, BAN_ALL ) || check_ban( &fake, BAN_NEWBIES );
        free_string( fake.host );
        return banned;
    }
}

/* Is this pointer still a character in the world? */
static bool character_is_listed(CHAR_DATA *target) {
    LIST_ITERATOR iter;
    CHAR_DATA *wch;

    FOR_EACH_CHARACTER(iter, wch)
        if (wch == target)
            return TRUE;
    return FALSE;
}

static void run_web_command( char *argument, const char *label, int rank, const char *result_id )
{
    static DESCRIPTOR_DATA capture;
    static char capture_out[16];
    CHAR_DATA *ch;
    ROOM_INDEX_DATA *room;
    MOB_INDEX_DATA *pMobIndex = get_mob_index(MOB_VNUM_FIDO);
    char shown[MAX_INPUT_LENGTH];
    char line[MAX_STRING_LENGTH];

    if ( rank < LEVEL_IMMORTAL || rank > LEVEL_CREATOR )
    {
        bug( "run_web_command: rank out of range.", 0 );
        return;
    }
    if ( !pMobIndex )
    {
        int vnum;
        for (vnum = 0; vnum <= top_vnum_mob; vnum++)
            if ((pMobIndex = get_mob_index(vnum)) != NULL)
                break;
        if (!pMobIndex)
            return;
    }
    room = get_room_index(ROOM_VNUM_LIMBO);
    if ( room == NULL )
        room = get_room_index(ROOM_VNUM_SCHOOL);
    if ( room == NULL )
        room = get_room_index( 1 );
    if ( room == NULL )
        return;

    toc_strlcpy( shown, label != NULL && label[0] != '\0' ? label : "WebAdmin", sizeof(shown) );
    snprintf( line, sizeof(line), "Web command by %s (rank %d): %s", shown, rank, argument );
    log_string( line );

    ch = create_mobile(pMobIndex);
    free_string(ch->name);
    ch->name = str_dup("WebAdmin");
    free_string(ch->short_descr);
    snprintf( line, sizeof(line), "%s (web)", shown );
    ch->short_descr = str_dup( line );
    free_string(ch->long_descr);
    ch->long_descr = str_dup("The Web Interface Administrator is here.\n\r");
    ch->level = (sh_int)UMIN( rank, MAX_LEVEL );
    ch->trust = (sh_int)UMIN( rank, LEVEL_TRUST_MAX );
    ch->lines = 0;

    memset( &capture, 0, sizeof(capture) );
    capture.descriptor = -1;
    capture.connected  = CON_PLAYING;
    SET_CHAR_REF( (&capture), character, ch );
    capture.outbuf     = capture_out;
    capture.outsize    = (int)sizeof(capture_out);
    web_capture_buf    = web_capture_store;
    web_capture_buf[0] = '\0';
    web_capture_len    = 0;
    web_capture_full   = FALSE;
    web_capture_desc   = &capture;

    SET_DESC_REF( ch, desc, &capture );
    web_actor         = ch;
    web_actor_creator = rank >= LEVEL_CREATOR;

    char_to_room(ch, room);
    interpret(ch, argument);

    web_actor         = NULL;
    web_actor_creator = FALSE;
    web_capture_desc  = NULL;
    if ( capture.showstr_head != NULL )
    {
        free_mem( capture.showstr_head, clamp_size_to_int( strlen( capture.showstr_head ) + 1u ) );
        capture.showstr_head = NULL;
    }
    capture.showstr_point = NULL;

    if ( web_capture_full )
        toc_strlcat( web_capture_buf, "\n[output cut short]\n", WEB_CAPTURE_MAX );
    if ( result_id != NULL )
        web_result_write( result_id, web_capture_buf );
    web_capture_buf = NULL;

    /* extract_char calls char_from_room itself. Only if the command left
       the stand-in alive: one that extracted it (PURGE SELF did) has
       already released it, and extracting it twice logged two
       "Extract_char: NULL" bugs. */
    if (character_is_listed(ch))
    {
        if ( ch->desc == &capture )
            SET_DESC_REF( ch, desc, NULL );
        extract_char(ch, TRUE);
    }
}

static void process_web_admin_action(char *line)
{
    char *cmd;

    if (line == NULL || line[0] == '\0')
        return;

    /* Queue format: action|arg1|arg2. Payload delimiters are rejected by
       the writer so each physical line always represents one action. */
    cmd = strtok(line, "|");
    if (cmd == NULL)
        return;

    if (!strcmp(cmd, "wizinfo"))
    {
        char *level_str = strtok(NULL, "|");
        char *msg = strtok(NULL, "|");
        char *end = NULL;
        long level;

        if (level_str == NULL || msg == NULL)
            return;

        errno = 0;
        level = strtol(level_str, &end, 10);
        if (errno != 0 || end == level_str || *end != '\0'
          || level < 1 || level > MAX_LEVEL)
        {
            bug("process_web_admin_action: invalid wizinfo level.", 0);
            return;
        }
        wizinfo(msg, (int)level);
    }
    else if (!strcmp(cmd, "announce"))
    {
        char *msg = strtok(NULL, "");

        if (msg != NULL && msg[0] != '\0')
            announce_to_world("the administration", msg);
        else
            bug("process_web_admin_action: empty announcement.", 0);
    }
    else if (!strcmp(cmd, "command"))
    {
        /* The shared token's commands: the owner's, at the creator's rank. */
        char *game_cmd = strtok(NULL, "|");
        if (game_cmd != NULL)
            run_web_command(game_cmd, "WebAdmin", LEVEL_CREATOR, NULL);
    }
    else if (!strcmp(cmd, "command_as"))
    {
        /* command_as|<result id>|<account/character>|<rank>|<command> */
        char *id = strtok(NULL, "|");
        char *label = strtok(NULL, "|");
        char *rank_str = strtok(NULL, "|");
        char *game_cmd = strtok(NULL, "|");
        char *end = NULL;
        long rank;

        if (id == NULL || label == NULL || rank_str == NULL || game_cmd == NULL)
        {
            bug("process_web_admin_action: command_as needs id, label, rank and command.", 0);
            return;
        }
        errno = 0;
        rank = strtol(rank_str, &end, 10);
        if (errno != 0 || end == rank_str || *end != '\0'
          || rank < LEVEL_IMMORTAL || rank > LEVEL_CREATOR || !web_result_id_ok(id))
        {
            bug("process_web_admin_action: invalid command_as rank or id.", 0);
            return;
        }
        run_web_command(game_cmd, label, (int)rank, id);
    }
    else if (!strcmp(cmd, "reply"))
    {
        /* reply|<id>|<player>|<text>: answer a report with a note now
           (tools/reports.py reply --now; bugreply.c). */
        char *id = strtok(NULL, "|");
        char *who = strtok(NULL, "|");
        char *text = strtok(NULL, "");
        char why[256];
        char said[MAX_STRING_LENGTH];

        if (id == NULL || who == NULL || text == NULL)
        {
            bug("process_web_admin_action: reply needs id, player and text.", 0);
            return;
        }
        if (!bug_reply_now(NULL, id, who, text, why, sizeof(why)))
        {
            snprintf(said, sizeof(said), "Bug replies: queued reply '%.64s' to %.16s not sent: %s",
                     id, who, why);
            log_string(said);
        }
    }
    else if (!strcmp(cmd, "web_create"))
    {
        /* web_create|<result id>|<hex payload> */
        char *id = strtok(NULL, "|");
        char *hex_payload = strtok(NULL, "|");

        if (id == NULL || hex_payload == NULL || !web_result_id_ok(id))
        {
            bug("process_web_admin_action: invalid web_create id or payload.", 0);
            return;
        }
        web_action_create(id, hex_payload);
    }
    else if (!strcmp(cmd, "web_options"))
    {
        /* web_options|<result id>|<hex payload> */
        char *id = strtok(NULL, "|");
        char *hex_payload = strtok(NULL, "|");

        if (id == NULL || hex_payload == NULL || !web_result_id_ok(id))
        {
            bug("process_web_admin_action: invalid web_options id or payload.", 0);
            return;
        }
        web_action_options(id, hex_payload);
    }
    else if (!strcmp(cmd, "web_prompt"))
    {
        /* web_prompt|<result id>|<hex payload> */
        char *id = strtok(NULL, "|");
        char *hex_payload = strtok(NULL, "|");

        if (id == NULL || hex_payload == NULL || !web_result_id_ok(id))
        {
            bug("process_web_admin_action: invalid web_prompt id or payload.", 0);
            return;
        }
        web_action_prompt(id, hex_payload);
    }
    else if (!strcmp(cmd, "web_password"))
    {
        /* web_password|<result id>|<hex payload> */
        char *id = strtok(NULL, "|");
        char *hex_payload = strtok(NULL, "|");

        if (id == NULL || hex_payload == NULL || !web_result_id_ok(id))
        {
            bug("process_web_admin_action: invalid web_password id or payload.", 0);
            return;
        }
        web_action_password(id, hex_payload);
    }
    else if (!strcmp(cmd, "backup"))
    {
        do_backup();
    }
    else if (!strcmp(cmd, "shutdown"))
    {
        merc_down = TRUE;
    }
    else
    {
        bug("process_web_admin_action: unknown queue action.", 0);
    }
}


void process_web_admin_queue(void)
{
    FILE *fp;
    FILE *pending;
    char buf[MAX_STRING_LENGTH];
    struct stat fst;
#if defined(unix) || defined(__unix__) || defined(__APPLE__)
    struct flock lock;
#endif

    /* Leave an empty queue alone; this check runs once a second. */
    if (stat(QUEUE_FILE, &fst) == -1 || fst.st_size == 0)
        return;

    fp = fopen(QUEUE_FILE, "r+");
    if (fp == NULL)
        return;

#if defined(unix) || defined(__unix__) || defined(__APPLE__)
    memset(&lock, 0, sizeof(lock));
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    if (fcntl(fileno(fp), F_SETLK, &lock) == -1)
    {
        fclose(fp);
        return;
    }
#endif

    pending = tmpfile();
    if (pending == NULL)
    {
        bug("process_web_admin_queue: tmpfile failed.", 0);
        fclose(fp);
        return;
    }

    while (fgets(buf, sizeof(buf), fp) != NULL)
    {
        if (fputs(buf, pending) == EOF)
            break;
    }

    if (ferror(fp) || ferror(pending) || fflush(pending) != 0)
    {
        bug("process_web_admin_queue: could not stage queue.", 0);
        fclose(pending);
        fclose(fp);
        return;
    }

#if defined(unix) || defined(__unix__) || defined(__APPLE__)
    if (ftruncate(fileno(fp), 0) != 0)
    {
        bug("process_web_admin_queue: could not clear queue.", 0);
        fclose(pending);
        fclose(fp);
        return;
    }
#else
    {
        FILE *clear = freopen(QUEUE_FILE, "w", fp);
        if (clear == NULL)
        {
            bug("process_web_admin_queue: could not clear queue.", 0);
            fclose(pending);
            return;
        }
        fp = clear;
    }
#endif

    /* Closing releases the advisory lock before actions such as backup run. */
    fclose(fp);
    rewind(pending);

    while (fgets(buf, sizeof(buf), pending) != NULL)
    {
        size_t len = strlen(buf);

        if (len > 0 && buf[len - 1] != '\n' && !feof(pending))
        {
            int c;
            while ((c = fgetc(pending)) != '\n' && c != EOF)
                ;
            bug("process_web_admin_queue: overlong queue line ignored.", 0);
            continue;
        }

        while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
            buf[--len] = '\0';

        process_web_admin_action(buf);
    }

    fclose(pending);
}

static const char *wizinfo_possessive(const CHAR_DATA *ch)
{
    switch ( ch->sex )
    {
    case SEX_MALE:
        return "his";
    case SEX_FEMALE:
        return "her";
    default:
        return "its";
    }
}


void write_web_admin_event(const char *channel, const char *message, int level)
{
    FILE *fp;
    char clean[MAX_STRING_LENGTH];
    const char *source;
    size_t length;
    time_t event_time;

    if ( channel == NULL || message == NULL || message[0] == '\0' )
        return;
    if ( strcmp(channel, "info") && strcmp(channel, "wizinfo") )
        return;

    length = 0;
    for ( source = message; *source != '\0' && length + 1 < sizeof(clean); source++ )
    {
        unsigned char value = (unsigned char)*source;

        if ( value == '\x02' && source[1] != '\0' )
        {
            source++;
            continue;
        }
        if ( value == '{' && isxdigit((unsigned char)source[1])
          && isxdigit((unsigned char)source[2]) )
        {
            source += 2;
            continue;
        }
        clean[length++] = value == '\r' || value == '\n' || value == '\t'
            || value < 32 || value == 127 ? ' ' : (char)value;
    }
    while ( length > 0 && clean[length - 1] == ' ' )
        length--;
    clean[length] = '\0';
    if ( length == 0 )
        return;

    fp = fopen( "../log/webadmin-events.tsv", "a" );
    if ( fp == NULL )
        return;

    event_time = current_time > 0 ? current_time : time(NULL);
    fprintf( fp, "%ld\t%s\t%d\t%s\n",
             (long)event_time, channel, level, clean );
    {
        /* Never trimmed before, like toc.log (logtrim.c): cut to its newest
           half past the limit, what is cut summed in log/toc-summary.tsv. */
        static int since_check = 0;
        long size = ++since_check >= ( log_trim_limit( ) < GAME_LOG_MAX ? 1 : 64 )
                    ? ftell( fp ) : 0;

        fclose( fp );
        if ( size > 0 )
        {
            since_check = 0;
            if ( size > log_trim_limit( ) )
                log_file_keep_tail( "../log/webadmin-events.tsv",
                                    log_trim_limit( ) / 2, LOG_DIGEST_EVENTS );
        }
    }
}


/*
 * Collapse anything that would break the tab-separated record, so a crafted
 * character name or a hostile PROXY/hostname string cannot forge extra
 * columns or rows in the journal.
 */
static void login_journal_sanitize( char *dest, size_t size,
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
 * Keep the journal bounded.  Logins are rare, so rewriting only once the file
 * has grown past LOGIN_JOURNAL_MAX keeps this off the common path entirely.
 */
static void login_journal_trim( void )
{
    static char kept[LOGIN_JOURNAL_KEEP][LOGIN_JOURNAL_LINE];
    char line[LOGIN_JOURNAL_LINE];
    FILE *fp;
    long total;
    int index;
    int count;

    fp = fopen( LOGIN_JOURNAL_FILE, "r" );
    if ( fp == NULL )
        return;

    total = 0;
    while ( fgets( line, sizeof(line), fp ) != NULL )
    {
        toc_strlcpy( kept[total % LOGIN_JOURNAL_KEEP], line,
                     LOGIN_JOURNAL_LINE );
        total++;
    }
    fclose( fp );

    if ( total <= LOGIN_JOURNAL_MAX )
        return;

    /* Written aside and renamed over, as the channel journal is. */
    fp = fopen( LOGIN_JOURNAL_FILE ".tmp", "w" );
    if ( fp == NULL )
        return;

    count = total < LOGIN_JOURNAL_KEEP ? (int)total : LOGIN_JOURNAL_KEEP;
    for ( index = 0; index < count; index++ )
    {
        long slot = ( total - count + index ) % LOGIN_JOURNAL_KEEP;

        fputs( kept[slot], fp );
    }
    temp_file_commit( fp, LOGIN_JOURNAL_FILE ".tmp", LOGIN_JOURNAL_FILE );
}


/*
 * Accept a PROXY protocol v1 header so the browser client's players are
 * recorded as themselves.
 *
 * The web client reaches the game through the dashboard on the same host, so
 * every web player arrived as 127.0.0.1: indistinguishable from each other in
 * the login history, and exempt from the login throttle, which skips loopback
 * precisely because it could not tell them apart.
 *
 * Only loopback may send this, and only as the first line on the connection
 * (nanny, CON_GET_NAME). A header from anywhere else, or later, would let a
 * player choose the address recorded against them, and choose their way out
 * of a throttle block.
 *
 * Formats:
 *   PROXY TCP4 <src ip> <dst ip> <src port> <dst port>
 *   PROXY TCP6 <src ip6> <dst ip6> <src port> <dst port>
 *   PROXY UNKNOWN ...      (the bridge knew no peer: consumed, changes nothing)
 *
 * The descriptor keeps the address itself (d->addr, its canonical text in
 * d->addr_text and, until a name comes back, d->host) and a 32-bit key
 * (d->ip) for the throttle and the connection guard. An IPv6 peer that is a
 * mapped IPv4 address is that address; any other IPv6 peer's key is folded
 * from its /64 -- what one subscriber is normally given, so stepping
 * through addresses inside it does not escape a block -- into
 * 240.0.0.0/4, which no real IPv4 peer can come from (net_addr_guard_key).
 * The key is internal: nothing shows it as an address. Until 2026-10-22
 * the bridge sent no header for an IPv6 peer at all, so those players
 * stayed "loopback": unthrottled and all recorded as one.
 */
bool proxy_header_accept( DESCRIPTOR_DATA *d, const char *line )
{
    char src[64];
    NET_ADDR parsed;
    const char *p;
    size_t length;
    bool six;

    if ( d == NULL || line == NULL )
        return FALSE;

    if ( !str_prefix( "PROXY TCP4 ", line ) )
        six = FALSE;
    else if ( !str_prefix( "PROXY TCP6 ", line ) )
        six = TRUE;
    else if ( !str_prefix( "PROXY UNKNOWN", line ) )
    {
        /* A header with no address in it: swallow it from loopback so
           it is not taken for a name, and keep what we had. */
        return d->ip != 0 && is_loopback_ip( d->ip );
    }
    else
        return FALSE;

    /* Trust the header only from the loopback interface. */
    if ( d->ip == 0 || !is_loopback_ip( d->ip ) )
        return FALSE;

    p = line + strlen( "PROXY TCP4 " );
    length = 0;
    while ( *p != '\0' && *p != ' ' && length + 1 < sizeof(src) )
        src[length++] = *p++;
    src[length] = '\0';
    if ( length == 0 )
        return FALSE;

    /* The whole field, IPv4 or IPv6 as the header said; a mapped IPv6
       address is its IPv4 address (net_addr_parse). */
    if ( !net_addr_parse( src, &parsed ) || ( six ? 0 : parsed.family != 4 ) )
        return FALSE;

    /* A header naming loopback tells us nothing; keep what we had. */
    if ( net_addr_is_loopback( &parsed ) )
        return TRUE;

    d->addr = parsed;
    net_addr_text( &d->addr, d->addr_text, sizeof(d->addr_text) );
    free_string( d->host );
    d->host = str_dup( d->addr_text );
    d->host_resolved = FALSE;
    d->ip   = net_addr_guard_key( &d->addr );
    return TRUE;
}


/*
 * A message every player sees, framed so it cannot be mistaken for chatter.
 *
 * wizinfo only reaches immortals who happen to be online, which is why an
 * operator sending one from the dashboard sees nothing happen and concludes
 * the feature is broken. This is the everyone-gets-it channel, shared with
 * do_announce so the dashboard and the command cannot drift apart.
 *
 * Colour goes through \x02 plus a slot byte, the way act_move.c colours room
 * names. The brace form this used to carry ({Y, {W, {x) never rendered:
 * color_convert wants two characters after the brace, so players were shown
 * the literal markup.
 */
void announce_to_world( const char *who, const char *message )
{
    DESCRIPTOR_DATA *d;
    char buf[MAX_STRING_LENGTH];
    /* Half the output buffer: the frame around it costs a few hundred
       characters, so an announcement at full MAX_STRING_LENGTH could not
       fit alongside it. Far longer than anything anyone types. */
    char shouted[MAX_STRING_LENGTH / 2];

    UNUSED_PARAM( who );

    if ( message == NULL || message[0] == '\0' )
        return;

    /* Shout it the same way whoever sent it typed it or not: an
       announcement that arrives in lower case beside a banner in capitals
       reads like a mistake. */
    {
        size_t index;

        for ( index = 0; message[index] != '\0'
                      && index + 1 < sizeof(shouted); index++ )
            shouted[index] = (char) UPPER( message[index] );
        shouted[index] = '\0';
    }

    /* A blank line under the title and an indent on the text: flush against
       the rule it read as part of the frame rather than as the message. */
    snprintf( buf, sizeof(buf),
        "\n\r"
        "\x02%c============================================================\x02%c\n\r"
        "\x02%c                       ANNOUNCEMENT\x02%c\n\r"
        "\n\r"
        "\x02%c   %s\x02%c\n\r"
        "\n\r"
        "\x02%c============================================================\x02%c\n\r"
        "\n\r",
        COL_HERO,      COL_REGULAR,
        COL_HIGHLIGHT, COL_REGULAR,
        COL_QUESTION,  shouted, COL_REGULAR,
        COL_HERO,      COL_REGULAR );

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        CHAR_DATA *victim;

        victim = ( d->original != NULL ) ? d->original : d->character;
        if ( d->connected == CON_PLAYING && victim != NULL )
            send_to_char( buf, victim );
    }

    {
        char logbuf[MAX_STRING_LENGTH];

        snprintf( logbuf, sizeof(logbuf), "ANNOUNCE: %s", message );
        log_string( logbuf );
    }
}


/*
 * Shared writer. A duration below zero writes the four-column login form;
 * anything else appends the session length, so one journal carries both
 * ends of a session and a reader can pair them.
 */
static void record_session_event( const char *name, const char *host,
                                  const char *event, long duration )
{
    /*
     * Deliberately smaller than LOGIN_JOURNAL_LINE: a record must always fit
     * in one fgets() during the trim, or a long host would be split into two
     * bogus rows.
     */
    char safe_name[40];
    char safe_host[80];
    FILE *fp;
    time_t when;

    if ( name == NULL || name[0] == '\0' )
        return;

    login_journal_sanitize( safe_name, sizeof(safe_name), name );
    login_journal_sanitize( safe_host, sizeof(safe_host), host );

    /* The game runs from area/; log/ is a sibling and may not exist yet. */
    mkdir( "../log", 0750 );

    fp = fopen( LOGIN_JOURNAL_FILE, "a" );
    if ( fp == NULL )
        return;

    when = current_time > 0 ? current_time : time(NULL);
    if ( duration < 0 )
        fprintf( fp, "%ld\t%s\t%s\t%s\n",
                 (long)when, safe_name, safe_host, event );
    else
        fprintf( fp, "%ld\t%s\t%s\t%s\t%ld\n",
                 (long)when, safe_name, safe_host, event, duration );
    fclose( fp );

    login_journal_trim( );
}


void record_login( const char *name, const char *host, const char *event )
{
    record_session_event( name, host, event, -1 );
}


/*
 * A session has no length until it ends, so logins alone cannot answer how
 * long anyone played. Both endings are recorded: a deliberate quit, and a
 * dropped link.
 */
void record_logout( const char *name, const char *host, const char *event,
                    long duration )
{
    record_session_event( name, host, event, duration < 0 ? 0 : duration );
}


/*
 * Tell staff when a character arrives from an address somebody else is
 * already playing from, and who. This was Ricochet's, from 1998, and it
 * went missing in the November 2025 rewrite of this file. Compared
 * exactly -- the original's strstr() matched 1.2.3.4 against 1.2.3.45 --
 * and by the address itself, family and bytes (review, 2026-11-06): the
 * host strings it compared before are changed by the resolver, so one
 * address was missed when only one connection's name had come back, and
 * two addresses with the same PTR name were taken for one. This is the
 * exact address, not the IPv6 /64 the throttle counts by. Loopback is
 * skipped: web players arrive with their own address, so anything still
 * on loopback is the dashboard itself. A shared address is an
 * observation -- a household, a campus, a carrier's NAT -- not proof that
 * the characters are one person, and the line says so.
 */
static void wizinfo_same_host( DESCRIPTOR_DATA *d, CHAR_DATA *ch )
{
    DESCRIPTOR_DATA *od;
    /* Room in buf for the sentence around the names (-Wformat-truncation,
       2026-11-12): a list this long is dozens of players on one address. */
    char names[MAX_STRING_LENGTH - 512];
    char buf[MAX_STRING_LENGTH];
    int others = 0;
    int level;

    if ( d == NULL || ch == NULL || d->addr.family == 0 || net_addr_is_loopback( &d->addr ) )
        return;

    names[0] = '\0';
    level = staff_notice_level( ch, LEVEL_IMMORTAL );
    for ( od = descriptor_list; od != NULL; od = od->next )
    {
        CHAR_DATA *och;

        if ( od == d || od->connected != CON_PLAYING
        ||   !net_addr_equal( &od->addr, &d->addr ) )
            continue;
        och = od->original != NULL ? od->original : od->character;
        if ( och == NULL || och == ch )
            continue;
        level = UMAX( level, staff_notice_level( och, LEVEL_IMMORTAL ) );
        if ( others++ > 0 )
            toc_strlcat( names, ", ", sizeof(names) );
        toc_strlcat( names, och->name, sizeof(names) );
    }

    if ( others == 0 )
        return;

    snprintf( buf, sizeof(buf),
              "%s shares an address with %s: %d players on from %s. "
              "(One address can be one household or network; it is not proof of one person.)",
              ch->name, names, others + 1, d->addr_text );
    log_string( buf );
    wizinfo( buf, level );
}


static void wizinfo_send( const char *info, int level, bool publish );

void wizinfo(const char *info, int level)
{
    wizinfo_send( info, level, TRUE );
}

/* WIZINFO for staff online only: not copied to log/webadmin-events.tsv,
   which the state sync publishes. For what must not be public -- where
   the black market dealer is (review, 2026-11-29: his arrival room had
   been reaching the public repository that way). */
void wizinfo_unpublished( const char *info, int level )
{
    wizinfo_send( info, level, FALSE );
}

static void wizinfo_send( const char *info, int level, bool publish )
{
    char buf[MAX_STRING_LENGTH];
    DESCRIPTOR_DATA *d;

    if ( publish )
        write_web_admin_event( "wizinfo", info, level );
    /* {00 closes the colour.  Without it the cyan ran on into whatever
       printed next, which on a busy staff channel is everything. */
    snprintf(buf,sizeof(buf),"{%02X[WIZINFO] %s{00\n\r",COL_WIZINFO,info);

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        if ( d->connected == CON_PLAYING
        &&   d->character != NULL
        &&   staff_trust( d->character ) >= UMAX( level, LEVEL_IMMORTAL )
        &&   !IS_SET(d->character->comm, COMM_NOWIZINFO) )
        {
            send_to_char( buf, d->character );
        }
    }

    return;
}
