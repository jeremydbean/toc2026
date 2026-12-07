/*
 * Strict PROXY protocol v1 parser and TLS backend peer allowlist.
 * See proxy_proto.h.
 */
#include "proxy_proto.h"

#include <string.h>

int proxy_parse_tcp_port( const char *text, size_t len, uint16_t *out )
{
    unsigned int val = 0;
    size_t i;

    if ( text == NULL || out == NULL || len == 0 || len > 5 )
        return 0;
    if ( text[0] == '0' )
        return 0;
    for ( i = 0; i < len; i++ )
    {
        unsigned char c = (unsigned char)text[i];
        if ( c < '0' || c > '9' )
            return 0;
        val = val * 10u + (unsigned int)( c - '0' );
        if ( val > 65535u )
            return 0;
    }
    if ( val == 0u )
        return 0;
    *out = (uint16_t)val;
    return 1;
}

static int parse_family_addr( const char *text, size_t len, int family, NET_ADDR *out )
{
    char buf[NET_ADDR_TEXT];
    int has_colon = 0;
    size_t i;

    if ( text == NULL || out == NULL || len == 0 || len >= sizeof(buf) )
        return 0;
    for ( i = 0; i < len; i++ )
    {
        unsigned char c = (unsigned char)text[i];
        if ( c <= 0x20u || c >= 0x7fu )
            return 0;
        if ( c == ':' )
            has_colon = 1;
        buf[i] = (char)c;
    }
    buf[len] = '\0';

    if ( family == 4 && has_colon )
        return 0;
    if ( family == 6 && !has_colon )
        return 0;

    if ( !net_addr_parse( buf, out ) )
        return 0;
    if ( family == 4 && out->family != 4 )
        return 0;
    return 1;
}

int proxy_v1_parse_strict( const char *raw, size_t raw_len, PROXY_V1_HEADER *out )
{
    const char *p;
    const char *end;
    const char *fields[4];
    size_t flens[4];
    int family;
    int field;
    size_t i;
    PROXY_V1_HEADER parsed;

    if ( raw == NULL || out == NULL )
        return 0;
    if ( raw_len < 12u || raw_len > PROXY_V1_MAX_LEN )
        return 0;
    if ( raw[raw_len - 2u] != '\r' || raw[raw_len - 1u] != '\n' )
        return 0;

    /* Reject embedded CR, LF, NUL, or non-ASCII bytes before CRLF. */
    for ( i = 0; i < raw_len - 2u; i++ )
    {
        unsigned char c = (unsigned char)raw[i];
        if ( c < 0x20u || c >= 0x7fu )
            return 0;
    }

    if ( memcmp( raw, "PROXY TCP4 ", 11u ) == 0 )
        family = 4;
    else if ( memcmp( raw, "PROXY TCP6 ", 11u ) == 0 )
        family = 6;
    else
        return 0;

    p = raw + 11u;
    end = raw + ( raw_len - 2u );

    for ( field = 0; field < 4; field++ )
    {
        const char *start = p;
        while ( p < end && *p != ' ' )
            p++;
        if ( p == start )
            return 0;
        fields[field] = start;
        flens[field] = (size_t)( p - start );
        if ( field < 3 )
        {
            if ( p >= end || *p != ' ' )
                return 0;
            p++;
        }
        else if ( p != end )
        {
            /* Trailing spaces or extra fields are malformed. */
            return 0;
        }
    }

    memset( &parsed, 0, sizeof(parsed) );
    parsed.family = family;

    if ( !parse_family_addr( fields[0], flens[0], family, &parsed.src ) )
        return 0;
    if ( !parse_family_addr( fields[1], flens[1], family, &parsed.dst ) )
        return 0;
    if ( !proxy_parse_tcp_port( fields[2], flens[2], &parsed.src_port ) )
        return 0;
    if ( !proxy_parse_tcp_port( fields[3], flens[3], &parsed.dst_port ) )
        return 0;

    *out = parsed;
    return 1;
}

static int is_peer_sep( unsigned char c )
{
    return c == ',' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int tls_peer_list_parse( const char *spec, TLS_PEER_LIST *out )
{
    const char *p;

    if ( out == NULL )
        return 0;
    memset( out, 0, sizeof(*out) );

    if ( spec == NULL || spec[0] == '\0' )
    {
        if ( net_addr_parse( "127.0.0.2", &out->addrs[0] ) )
            out->count = 1;
        return out->count;
    }

    p = spec;
    while ( *p != '\0' )
    {
        char tok[NET_ADDR_TEXT];
        size_t len = 0;
        NET_ADDR addr;

        while ( *p != '\0' && is_peer_sep( (unsigned char)*p ) )
            p++;
        if ( *p == '\0' )
            break;
        while ( *p != '\0' && !is_peer_sep( (unsigned char)*p ) )
        {
            if ( len + 1u < sizeof(tok) )
                tok[len++] = *p;
            else
                len = sizeof(tok);
            p++;
        }
        if ( len == 0 || len >= sizeof(tok) )
            continue;
        tok[len] = '\0';
        if ( net_addr_parse( tok, &addr )
          && !tls_peer_list_has( out, &addr )
          && out->count < TLS_PEERS_MAX )
        {
            out->addrs[out->count++] = addr;
        }
    }
    return out->count;
}

int tls_peer_list_has( const TLS_PEER_LIST *list, const NET_ADDR *peer )
{
    int i;

    if ( list == NULL || peer == NULL || peer->family == 0 )
        return 0;
    for ( i = 0; i < list->count; i++ )
    {
        if ( net_addr_equal( &list->addrs[i], peer ) )
            return 1;
    }
    return 0;
}
