/*
 * Telnet option handling. See telnet_proto.h for why this exists.
 */
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <arpa/telnet.h>
#include <stdlib.h>
#include <zlib.h>
#include <sys/socket.h>

#include "merc.h"
#include "telnet_proto.h"

/* Parser states for the input filter. */
#define TS_DATA         0       /* ordinary application bytes           */
#define TS_IAC          1       /* saw IAC                              */
#define TS_NEGOTIATE    2       /* saw IAC WILL/WONT/DO/DONT            */
#define TS_SB_OPTION    3       /* saw IAC SB, reading the option byte   */
#define TS_SB_DATA      4       /* inside subnegotiation payload         */
#define TS_SB_IAC       5       /* saw IAC inside a subnegotiation       */

extern time_t   boot_time_stamp;

/*
 * Raw descriptor writes. Negotiation must not go through write_to_buffer():
 * that path is for player-facing text and performs colour conversion, which
 * would corrupt protocol bytes.
 */
static void telnet_send_raw( DESCRIPTOR_DATA *d, const char *data, size_t length )
{
    if ( d == NULL || d->descriptor < 0 || data == NULL || length == 0 )
        return;

    /*
     * Goes through write_to_descriptor() rather than write() so protocol
     * output is compressed once MCCP is running. It must not go through
     * write_to_buffer(), which is the player-text path and performs colour
     * conversion that would corrupt these bytes.
     */
    write_to_descriptor( d, data, (int)length );
}

/* Bypass compression: used only for the MCCP handshake itself. */
static void telnet_send_uncompressed( DESCRIPTOR_DATA *d, const char *data,
                                      size_t length )
{
    if ( d == NULL || d->descriptor < 0 || data == NULL || length == 0 )
        return;

    write_raw_to_descriptor( d, data, (int)length );
}

#define MCCP_BUFFER_SIZE        8192

/*
 * Begin MCCP2. The acknowledgement sequence has to reach the client
 * uncompressed, because everything after it is deflate output; the stream is
 * therefore only armed once that sequence is on the wire.
 */
static void telnet_start_compression( DESCRIPTOR_DATA *d )
{
    z_stream *stream;
    char ack[5];

    if ( d == NULL || d->out_compress != NULL )
        return;

    stream = calloc( 1, sizeof(*stream) );
    if ( stream == NULL )
        return;

    d->out_compress_buf = malloc( MCCP_BUFFER_SIZE );
    if ( d->out_compress_buf == NULL )
    {
        free( stream );
        return;
    }

    /* Default level: compression here is about bandwidth, not CPU time. */
    if ( deflateInit( stream, Z_DEFAULT_COMPRESSION ) != Z_OK )
    {
        free( d->out_compress_buf );
        d->out_compress_buf = NULL;
        free( stream );
        return;
    }

    ack[0] = (char)(unsigned char)IAC;
    ack[1] = (char)(unsigned char)SB;
    ack[2] = (char)TELOPT_COMPRESS2;
    ack[3] = (char)(unsigned char)IAC;
    ack[4] = (char)(unsigned char)SE;
    telnet_send_uncompressed( d, ack, sizeof(ack) );

    d->out_compress = stream;
}

/*
 * Abandon the stream: for a socket that is closing, where nobody will
 * read what a finished stream would have said.
 */
void telnet_end_compression( DESCRIPTOR_DATA *d )
{
    z_stream *stream;

    if ( d == NULL || d->out_compress == NULL )
        return;

    stream = (z_stream *) d->out_compress;

    /* Clear the pointer first: deflateEnd() must not re-enter the
       compressed write path. */
    d->out_compress = NULL;
    deflateEnd( stream );
    free( stream );

    free( d->out_compress_buf );
    d->out_compress_buf = NULL;
}

/*
 * Finish the stream for a connection that stays open: a client's DONT
 * COMPRESS2. The client is decoding a deflate stream and only knows it
 * has ended when it reads the end; abandoning it and writing plaintext
 * after it was garbage to every decoder -- zlib's "invalid stored block
 * lengths" (audit, 2026-10-21). Z_FINISH writes the end, and only then
 * does output go out plain. A stream that cannot finish leaves nothing a
 * client could read, so the connection is closed instead (false).
 */
static bool telnet_finish_compression( DESCRIPTOR_DATA *d )
{
    z_stream *stream;
    bool ok = true;
    int status;

    if ( d == NULL || d->out_compress == NULL )
        return true;

    stream = (z_stream *) d->out_compress;
    stream->next_in  = NULL;
    stream->avail_in = 0;
    do
    {
        size_t produced;

        stream->next_out  = (Bytef *) d->out_compress_buf;
        stream->avail_out = MCCP_BUFFER_SIZE;
        status = deflate( stream, Z_FINISH );
        if ( status != Z_OK && status != Z_STREAM_END )
        {
            ok = false;
            break;
        }
        produced = MCCP_BUFFER_SIZE - stream->avail_out;
        if ( produced > 0
        &&   !write_raw_to_descriptor( d, (const char *) d->out_compress_buf,
                                       (int) produced ) )
        {
            ok = false;
            break;
        }
    }
    while ( status != Z_STREAM_END );

    telnet_end_compression( d );
    /* Nothing after an unfinished stream is readable: write no more to
       it, and let the game loop close it (write_to_descriptor). */
    if ( !ok )
        d->write_failed = TRUE;
    return ok;
}

bool telnet_write_compressed( DESCRIPTOR_DATA *d, const char *txt, int length )
{
    z_stream *stream;
    size_t remaining;

    if ( d == NULL || txt == NULL )
        return true;

    stream = (z_stream *) d->out_compress;
    if ( stream == NULL )
        return write_raw_to_descriptor( d, txt, length );

    remaining = ( length <= 0 ) ? strlen( txt ) : (size_t)length;
    if ( remaining == 0 )
        return true;

    /*
     * zlib types next_in as a plain Bytef * even though deflate() only reads
     * it, so a const input cannot be assigned without discarding the
     * qualifier. Route through uintptr_t so the strict-warning build stays
     * clean rather than carrying a -Wcast-qual warning for an API wart.
     */
    stream->next_in  = (Bytef *)(uintptr_t) txt;
    stream->avail_in = (uInt) remaining;

    /*
     * Until the flush is complete, not merely until the input is taken:
     * deflate can swallow the last of the input with the flushed output
     * still inside it, and a full buffer is how it says so. Stopping at
     * avail_in == 0 left the tail of a big write -- seven bytes of 8,192
     * in the audit's case (2026-10-21) -- waiting for the next one.
     */
    do
    {
        int status;

        stream->next_out  = (Bytef *) d->out_compress_buf;
        stream->avail_out = MCCP_BUFFER_SIZE;

        status = deflate( stream, Z_SYNC_FLUSH );
        if ( status == Z_BUF_ERROR )
            break;      /* nothing was left to flush: done */
        if ( status != Z_OK )
        {
            /* The stream is unusable, and the client is still decoding
               it: plaintext now would be garbage to it, and the input
               was partly consumed. Drop the connection instead. */
            telnet_end_compression( d );
            return false;
        }

        {
            size_t produced = MCCP_BUFFER_SIZE - stream->avail_out;

            if ( produced > 0
            &&   !write_raw_to_descriptor( d, (const char *) d->out_compress_buf,
                                           (int) produced ) )
                return false;
        }
    }
    while ( stream->avail_in > 0 || stream->avail_out == 0 );

    return true;
}

static void telnet_command( DESCRIPTOR_DATA *d, unsigned char verb,
                            unsigned char option )
{
    char buf[3];

    buf[0] = (char)(unsigned char)IAC;
    buf[1] = (char)verb;
    buf[2] = (char)option;
    telnet_send_raw( d, buf, sizeof(buf) );
}

void telnet_offer_options( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;

    d->telnet_state  = TS_DATA;
    d->telnet_sb_len = 0;
    d->term_width    = 0;
    d->term_height   = 0;
    gmcp_on_disabled( d );

    /* We are willing to report status, speak GMCP, and compress output. */
    telnet_command( d, WILL, TELOPT_MSSP );
    telnet_command( d, WILL, TELOPT_GMCP );
    telnet_command( d, WILL, TELOPT_COMPRESS2 );

    /* And we would like to know the client's window size, and who it is
       (TTYPE, with MTTS's capability bits on the third answer). */
    telnet_command( d, DO,   TELOPT_NAWS );
    telnet_command( d, DO,   TELOPT_TTYPE );
}

/* Ask for the next terminal type: MTTS answers the client's name, then its
   terminal, then "MTTS <bits>", and repeats the last when it has no more. */
static void telnet_ask_ttype( DESCRIPTOR_DATA *d )
{
    char buf[6];

    buf[0] = (char)(unsigned char)IAC;
    buf[1] = (char)(unsigned char)SB;
    buf[2] = (char)TELOPT_TTYPE;
    buf[3] = (char)TTYPE_SEND;
    buf[4] = (char)(unsigned char)IAC;
    buf[5] = (char)(unsigned char)SE;
    telnet_send_raw( d, buf, sizeof(buf) );
}

/* Case-blind equality, here rather than the game's str_cmp so this file
   stays buildable on its own (tests/test_mccp.c links it alone). */
static bool ttype_same( const char *a, const char *b )
{
    for ( ; *a != '\0' && *b != '\0'; a++, b++ )
        if ( LOWER( *a ) != LOWER( *b ) )
            return false;
    return *a == *b;
}

static void telnet_note_ttype( DESCRIPTOR_DATA *d )
{
    char value[32];
    size_t i, n = 0;

    if ( d->telnet_sb_len < 1 || (unsigned char)d->telnet_sb[0] != TTYPE_IS )
        return;
    for ( i = 1; i < (size_t)d->telnet_sb_len && n + 1 < sizeof(value); i++ )
        if ( (unsigned char)d->telnet_sb[i] >= 0x20 && (unsigned char)d->telnet_sb[i] < 0x7f )
            value[n++] = d->telnet_sb[i];
    value[n] = '\0';
    if ( value[0] == '\0' )
        return;

    if ( strncmp( value, "MTTS ", 5 ) == 0 || strncmp( value, "mtts ", 5 ) == 0 )
    {
        /* The client's own bitfield; anything else claims nothing. */
        if ( !parse_int( value + 5, 0, INT_MAX, &d->client_mtts ) )
            d->client_mtts = 0;
        d->client_mtts_known = true;
        d->ttype_round = 4;                 /* the last answer there is */
        return;
    }
    if ( d->ttype_round <= 1 )
    {
        /* The client's name; Core.Hello, when it comes, says it better. */
        if ( d->client_name[0] == '\0' )
            snprintf( d->client_name, sizeof(d->client_name), "%s", value );
    }
    else
    {
        if ( ttype_same( value, d->client_term ) || ttype_same( value, d->client_name ) )
        {
            d->ttype_round = 4;             /* repeated: the list is done */
            return;
        }
        snprintf( d->client_term, sizeof(d->client_term), "%s", value );
    }
    if ( d->ttype_round < 3 )
    {
        d->ttype_round++;
        telnet_ask_ttype( d );
    }
}

/* ------------------------------------------------------------------ MSSP */

int telnet_count_players( void )
{
    DESCRIPTOR_DATA *d;
    int players = 0;

    for ( d = descriptor_list; d != NULL; d = d->next )
    {
        if ( d->connected == CON_PLAYING && d->character != NULL )
            players++;
    }

    return players;
}

/* Players who are not staff (is_staff, through a switch): the count an
   automatic deploy waits on (owner, 2026-11-29: "skip staff" -- the deploy
   held for the owner alone). Sent as MSSP's MORTALS; PLAYERS stays every
   playing descriptor, as listings expect. */
int telnet_count_mortals( void )
{
    DESCRIPTOR_DATA *d;
    int mortals = 0;

    for ( d = descriptor_list; d != NULL; d = d->next )
        if ( d->connected == CON_PLAYING && d->character != NULL
        &&   !is_staff( d->original != NULL ? d->original : d->character ) )
            mortals++;
    return mortals;
}

static void mssp_pair( char *buf, size_t size, size_t *len,
                       const char *name, const char *value )
{
    size_t need;

    if ( name == NULL || value == NULL )
        return;

    /* 1 marker + name + 1 marker + value */
    need = 1 + strlen(name) + 1 + strlen(value);
    if ( *len + need >= size )
        return;         /* Drop a field rather than emit a truncated block. */

    buf[(*len)++] = (char)MSSP_VAR;
    memcpy( buf + *len, name, strlen(name) );
    *len += strlen(name);

    buf[(*len)++] = (char)MSSP_VAL;
    memcpy( buf + *len, value, strlen(value) );
    *len += strlen(value);
}

static bool mssp_parse_port( const char *text, unsigned int *out )
{
    unsigned int val = 0;
    size_t i;

    if ( text == NULL || text[0] == '\0' || text[0] == '0' )
        return FALSE;
    for ( i = 0; text[i] != '\0'; i++ )
    {
        unsigned char c = (unsigned char)text[i];
        if ( i >= 5 || c < '0' || c > '9' )
            return FALSE;
        val = val * 10u + (unsigned int)( c - '0' );
        if ( val > 65535u )
            return FALSE;
    }
    if ( val == 0u )
        return FALSE;
    *out = val;
    return TRUE;
}

/*
 * Answer a crawler's MSSP request. Only public, already-advertised facts go
 * out here: name, player count, uptime, codebase. Nothing operational.
 */
static void telnet_send_mssp( DESCRIPTOR_DATA *d )
{
    char buf[MAX_TELNET_SUBNEG];
    char value[64];
    size_t len = 0;

    if ( d == NULL )
        return;
    d->guard_mssp = TRUE;   /* a listing crawler: never a connection-guard strike */

    buf[len++] = (char)(unsigned char)IAC;
    buf[len++] = (char)(unsigned char)SB;
    buf[len++] = (char)TELOPT_MSSP;

    mssp_pair( buf, sizeof(buf), &len, "NAME", "Times of Chaos" );

    snprintf( value, sizeof(value), "%d", telnet_count_players() );
    mssp_pair( buf, sizeof(buf), &len, "PLAYERS", value );

    snprintf( value, sizeof(value), "%d", telnet_count_mortals() );
    mssp_pair( buf, sizeof(buf), &len, "MORTALS", value );

    snprintf( value, sizeof(value), "%ld", (long)boot_time_stamp );
    mssp_pair( buf, sizeof(buf), &len, "UPTIME", value );

    mssp_pair( buf, sizeof(buf), &len, "CODEBASE", "ROM 2.4" );
    mssp_pair( buf, sizeof(buf), &len, "FAMILY", "DikuMUD" );
    mssp_pair( buf, sizeof(buf), &len, "CHARSET", "ISO-8859-1" );
    mssp_pair( buf, sizeof(buf), &len, "ANSI", "1" );
    mssp_pair( buf, sizeof(buf), &len, "GMCP", "1" );
    mssp_pair( buf, sizeof(buf), &len, "MCCP", "1" );
    mssp_pair( buf, sizeof(buf), &len, "PAY TO PLAY", "0" );
    mssp_pair( buf, sizeof(buf), &len, "PAY FOR PERKS", "0" );

    /* Advertise the TLS port only when TOC_MSSP_TLS_PORT names a valid port. */
    {
        const char *tls_port = getenv( "TOC_MSSP_TLS_PORT" );
        unsigned int port_num = 0;

        if ( mssp_parse_port( tls_port, &port_num ) )
        {
            snprintf( value, sizeof(value), "%u", port_num );
            mssp_pair( buf, sizeof(buf), &len, "TLS", value );
        }
    }

    if ( len + 2 >= sizeof(buf) )
        return;

    buf[len++] = (char)(unsigned char)IAC;
    buf[len++] = (char)(unsigned char)SE;

    telnet_send_raw( d, buf, len );
}

/* ------------------------------------------------------------------ GMCP */

void telnet_send_gmcp( DESCRIPTOR_DATA *d, const char *package, const char *json )
{
    char buf[MAX_TELNET_SUBNEG];
    size_t len = 0;
    size_t need;

    if ( d == NULL || !d->gmcp_enabled || package == NULL || json == NULL )
        return;

    need = 3 + strlen(package) + 1 + strlen(json) + 2;
    if ( need >= sizeof(buf) )
        return;

    buf[len++] = (char)(unsigned char)IAC;
    buf[len++] = (char)(unsigned char)SB;
    buf[len++] = (char)TELOPT_GMCP;

    memcpy( buf + len, package, strlen(package) );
    len += strlen(package);
    buf[len++] = ' ';

    memcpy( buf + len, json, strlen(json) );
    len += strlen(json);

    buf[len++] = (char)(unsigned char)IAC;
    buf[len++] = (char)(unsigned char)SE;

    telnet_send_raw( d, buf, len );
}

/*
 * The same frame for a payload too big for that stack buffer, written in
 * three pieces -- IAC SB GMCP and the package, the JSON, IAC SE -- so it
 * needs no copy. Each goes through write_to_descriptor, compressed when
 * MCCP is on; the client reads one subnegotiation from the stream however
 * it was cut. The JSON never holds an IAC byte: every string in a GMCP
 * payload is escaped past 0x7e (gmcp_json_char in gmcp.c).
 */
bool telnet_send_gmcp_large( DESCRIPTOR_DATA *d, const char *package,
                             const char *json, size_t max_json )
{
    char head[3 + 64];
    const char tail[2] = { (char)(unsigned char)IAC, (char)(unsigned char)SE };
    size_t package_len, json_len;

    if ( d == NULL || !d->gmcp_enabled || package == NULL || json == NULL )
        return false;

    package_len = strlen( package );
    json_len = strlen( json );
    if ( package_len + 4 > sizeof(head) || json_len > max_json
    ||   json_len > (size_t)INT_MAX )
        return false;

    head[0] = (char)(unsigned char)IAC;
    head[1] = (char)(unsigned char)SB;
    head[2] = (char)TELOPT_GMCP;
    memcpy( head + 3, package, package_len );
    head[3 + package_len] = ' ';

    telnet_send_raw( d, head, 3 + package_len + 1 );
    telnet_send_raw( d, json, json_len );
    telnet_send_raw( d, tail, sizeof(tail) );
    return true;
}

/* --------------------------------------------------------- subnegotiation */

static void telnet_handle_subneg( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;

    switch ( d->telnet_option )
    {
    case TELOPT_NAWS:
        /*
         * Two 16-bit big-endian values. Clamp to something sane: a hostile
         * or confused client must not be able to drive page length or wrap
         * width to absurd values.
         */
        if ( d->telnet_sb_len >= 4 )
        {
            int width  = ((unsigned char)d->telnet_sb[0] << 8)
                       |  (unsigned char)d->telnet_sb[1];
            int height = ((unsigned char)d->telnet_sb[2] << 8)
                       |  (unsigned char)d->telnet_sb[3];

            d->term_width  = (sh_int)URANGE( 40, width,  250 );
            d->term_height = (sh_int)URANGE( 10, height, 100 );

            /*
             * Deliberately does not touch the player's page length. In
             * do_scroll(), lines == 0 means "paging disabled", which is a
             * choice a player made; silently overriding it because their
             * client reported a window size would take that away. The size is
             * recorded here and applied only when the player asks for it with
             * `scroll auto`.
             */
        }
        break;

    case TELOPT_MSSP:
        telnet_send_mssp( d );
        break;

    case TELOPT_TTYPE:
        telnet_note_ttype( d );
        break;

    case TELOPT_GMCP:
        if ( d->telnet_sb_len < MAX_TELNET_SUBNEG )
        {
            d->telnet_sb[d->telnet_sb_len] = '\0';
            gmcp_handle_message( d, d->telnet_sb );
        }
        break;

    default:
        break;
    }
}

/* ------------------------------------------------------------ input filter */

size_t telnet_filter_input( DESCRIPTOR_DATA *d, const char *raw, size_t length,
                            char *out, size_t out_max )
{
    size_t i;
    size_t written = 0;

    if ( d == NULL || raw == NULL || out == NULL )
        return 0;

    for ( i = 0; i < length; i++ )
    {
        unsigned char c = (unsigned char)raw[i];

        switch ( d->telnet_state )
        {
        case TS_DATA:
            if ( c == (unsigned char)IAC )
            {
                d->telnet_state = TS_IAC;
                break;
            }
            if ( written < out_max )
                out[written++] = (char)c;
            break;

        case TS_IAC:
            switch ( c )
            {
            case IAC:
                /* Escaped 255: a literal data byte. */
                if ( written < out_max )
                    out[written++] = (char)c;
                d->telnet_state = TS_DATA;
                break;
            case WILL: case WONT: case DO: case DONT:
                d->telnet_option = c;
                d->telnet_state  = TS_NEGOTIATE;
                break;
            case SB:
                d->telnet_state  = TS_SB_OPTION;
                d->telnet_sb_len = 0;
                break;
            default:
                /* Standalone command (GA, NOP, ...): nothing to do. */
                d->telnet_state = TS_DATA;
                break;
            }
            break;

        case TS_NEGOTIATE:
        {
            unsigned char verb   = d->telnet_option;
            unsigned char option = c;

            if ( verb == DO || verb == DONT )
            {
                bool wanted = (verb == DO);

                switch ( option )
                {
                case TELOPT_ECHO:
                    /*
                     * Login sends WILL ECHO while reading a password. MUDs
                     * conventionally do not echo the input themselves; the
                     * negotiation tells the client to disable its local
                     * echo. DO ECHO is the required acknowledgement, not an
                     * unsupported option to reject with WONT ECHO. Sending
                     * that rejection immediately makes the password visible.
                     * DONT ECHO merely means the client declined the request.
                     */
                    break;
                case TELOPT_MSSP:
                    if ( wanted )
                        telnet_send_mssp( d );
                    break;
                case TELOPT_GMCP:
                    if ( wanted )
                        gmcp_on_enabled( d );
                    else
                        gmcp_on_disabled( d );
                    break;
                case TELOPT_COMPRESS2:
                    if ( wanted )
                        telnet_start_compression( d );
                    else if ( !telnet_finish_compression( d )
                         &&   d->descriptor >= 0 )
                        /* Nothing more can reach them readably: the main
                           loop reads end-of-file and closes it as usual. */
                        shutdown( d->descriptor, SHUT_RDWR );
                    break;
                default:
                    /* Refuse anything we do not implement, once. */
                    if ( wanted )
                        telnet_command( d, WONT, option );
                    break;
                }
            }
            else if ( verb == WILL || verb == WONT )
            {
                if ( option == TELOPT_NAWS )
                {
                    if ( verb == WONT )
                    {
                        d->term_width  = 0;
                        d->term_height = 0;
                    }
                }
                else if ( option == TELOPT_TTYPE )
                {
                    if ( verb == WILL && d->ttype_round == 0 )
                    {
                        d->ttype_round = 1;
                        telnet_ask_ttype( d );
                    }
                }
                else if ( verb == WILL )
                {
                    /* We did not ask; decline rather than stay silent. */
                    telnet_command( d, DONT, option );
                }
            }

            d->telnet_state = TS_DATA;
            break;
        }

        case TS_SB_OPTION:
            d->telnet_option = c;
            d->telnet_sb_len = 0;
            d->telnet_state  = TS_SB_DATA;
            break;

        case TS_SB_DATA:
            if ( c == (unsigned char)IAC )
            {
                d->telnet_state = TS_SB_IAC;
                break;
            }
            /*
             * Overlong payloads are dropped, not truncated: keep counting so
             * the terminating IAC SE still ends the subnegotiation cleanly.
             */
            if ( d->telnet_sb_len < MAX_TELNET_SUBNEG )
                d->telnet_sb[d->telnet_sb_len++] = (char)c;
            break;

        case TS_SB_IAC:
            if ( c == (unsigned char)IAC )
            {
                /* Escaped 255 inside the payload. */
                if ( d->telnet_sb_len < MAX_TELNET_SUBNEG )
                    d->telnet_sb[d->telnet_sb_len++] = (char)c;
                d->telnet_state = TS_SB_DATA;
                break;
            }
            if ( c == (unsigned char)SE )
                telnet_handle_subneg( d );
            /* Any other byte here is malformed; drop the subnegotiation. */
            d->telnet_sb_len = 0;
            d->telnet_state  = TS_DATA;
            break;

        default:
            d->telnet_state = TS_DATA;
            break;
        }
    }

    return written;
}
