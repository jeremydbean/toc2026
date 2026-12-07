/*
 * Standalone C harness for src/proxy_proto.c and src/netaddr.c.
 * Built and run by tests/test_proxy_proto.py; prints "ok" or "FAIL ...".
 */
#include <stdio.h>
#include <string.h>

#include "netaddr.h"
#include "proxy_proto.h"

static int failures = 0;

#define CHECK(cond, msg)                                                 \
    do {                                                                 \
        if ( !(cond) ) {                                                 \
            printf( "FAIL %s (line %d)\n", (msg), __LINE__ );            \
            failures++;                                                  \
        }                                                                \
    } while ( 0 )

static void test_ports( void )
{
    uint16_t p = 0;

    CHECK( proxy_parse_tcp_port( "1", 1, &p ) && p == 1, "port 1" );
    CHECK( proxy_parse_tcp_port( "9443", 4, &p ) && p == 9443, "port 9443" );
    CHECK( proxy_parse_tcp_port( "65535", 5, &p ) && p == 65535, "port 65535" );

    CHECK( !proxy_parse_tcp_port( "", 0, &p ), "empty port" );
    CHECK( !proxy_parse_tcp_port( "0", 1, &p ), "port 0" );
    CHECK( !proxy_parse_tcp_port( "080", 3, &p ), "leading zero port" );
    CHECK( !proxy_parse_tcp_port( "65536", 5, &p ), "port 65536" );
    CHECK( !proxy_parse_tcp_port( "100000", 6, &p ), "port 6 digits" );
    CHECK( !proxy_parse_tcp_port( "-1", 2, &p ), "negative port" );
    CHECK( !proxy_parse_tcp_port( "+80", 3, &p ), "plus port" );
    CHECK( !proxy_parse_tcp_port( "80a", 3, &p ), "alpha in port" );
    CHECK( !proxy_parse_tcp_port( " 80", 3, &p ), "space in port" );
}

static void test_valid_headers( void )
{
    PROXY_V1_HEADER h;
    char text[NET_ADDR_TEXT];
    const char *line;

    line = "PROXY TCP4 203.0.113.5 198.51.100.2 54321 9443\r\n";
    CHECK( proxy_v1_parse_strict( line, strlen( line ), &h ), "valid TCP4" );
    CHECK( h.family == 4 && h.src.family == 4 && h.dst.family == 4, "TCP4 families" );
    net_addr_text( &h.src, text, sizeof(text) );
    CHECK( strcmp( text, "203.0.113.5" ) == 0, "TCP4 src text" );
    net_addr_text( &h.dst, text, sizeof(text) );
    CHECK( strcmp( text, "198.51.100.2" ) == 0, "TCP4 dst text" );
    CHECK( h.src_port == 54321 && h.dst_port == 9443, "TCP4 ports" );

    /* Loopback source is accepted (local health probe through nginx). */
    line = "PROXY TCP4 127.0.0.1 127.0.0.1 40000 9443\r\n";
    CHECK( proxy_v1_parse_strict( line, strlen( line ), &h ), "loopback TCP4" );
    CHECK( net_addr_is_loopback( &h.src ), "loopback src recognized" );

    /* Valid TCP6. */
    line = "PROXY TCP6 2001:0db8::42 2001:db8::1 12345 9443\r\n";
    CHECK( proxy_v1_parse_strict( line, strlen( line ), &h ), "valid TCP6" );
    CHECK( h.family == 6 && h.src.family == 6, "TCP6 family" );
    net_addr_text( &h.src, text, sizeof(text) );
    CHECK( strcmp( text, "2001:db8::42" ) == 0, "TCP6 compressed canonical" );
    CHECK( h.src_port == 12345 && h.dst_port == 9443, "TCP6 ports" );

    /* IPv4-mapped IPv6 under TCP6 canonicalizes to IPv4. */
    line = "PROXY TCP6 ::ffff:203.0.113.8 ::ffff:198.51.100.1 50001 9443\r\n";
    CHECK( proxy_v1_parse_strict( line, strlen( line ), &h ), "mapped IPv4 in TCP6" );
    CHECK( h.family == 6 && h.src.family == 4, "mapped IPv4 canonical family 4" );
    net_addr_text( &h.src, text, sizeof(text) );
    CHECK( strcmp( text, "203.0.113.8" ) == 0, "mapped IPv4 text" );

    /* Full 8-group IPv6 (104 bytes) and exact 107-byte v1 ceiling (mapped IPv6). */
    line = "PROXY TCP6 ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff "
           "ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff 65535 65535\r\n";
    CHECK( proxy_v1_parse_strict( line, strlen( line ), &h ), "104-byte full TCP6 valid" );
    CHECK( h.src_port == 65535 && h.dst_port == 65535, "max ports" );

    line = "PROXY TCP6 0000:0000:0000:0000:0000:ffff:203.0.113.55 "
           "0000:0000:0000:0000:0000:ffff:127.0.0.1 65535 65535\r\n";
    CHECK( strlen( line ) == PROXY_V1_MAX_LEN, "max length is 107" );
    CHECK( proxy_v1_parse_strict( line, strlen( line ), &h ), "107-byte TCP6 valid" );
    CHECK( h.src.family == 4 && h.src_port == 65535 && h.dst_port == 65535, "107-byte parsed" );
}

static void test_invalid_headers( void )
{
    static const struct
    {
        const char *label;
        const char *line;
    } bad[] = {
        { "empty", "" },
        { "plain name", "Zwizard\r\n" },
        { "UNKNOWN", "PROXY UNKNOWN\r\n" },
        { "UNKNOWN with fields", "PROXY UNKNOWN 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "lowercase proxy", "proxy TCP4 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "lowercase tcp4", "PROXY tcp4 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "mixed case", "Proxy TCP4 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "bad family TCP5", "PROXY TCP5 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "bad family UDP4", "PROXY UDP4 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "bare LF", "PROXY TCP4 203.0.113.1 127.0.0.1 1 2\n" },
        { "no terminator", "PROXY TCP4 203.0.113.1 127.0.0.1 1 2" },
        { "leading space", " PROXY TCP4 203.0.113.1 127.0.0.1 1 2\r\n" },
        { "trailing space", "PROXY TCP4 203.0.113.1 127.0.0.1 1 2 \r\n" },
        { "double space", "PROXY TCP4  203.0.113.1 127.0.0.1 1 2\r\n" },
        { "tab separator", "PROXY TCP4 203.0.113.1\t127.0.0.1 1 2\r\n" },
        { "missing dst port", "PROXY TCP4 203.0.113.1 127.0.0.1 1\r\n" },
        { "extra field", "PROXY TCP4 203.0.113.1 127.0.0.1 1 2 3\r\n" },
        { "bad src ip", "PROXY TCP4 not-an-ip 127.0.0.1 1 2\r\n" },
        { "bad dst ip", "PROXY TCP4 203.0.113.1 999.0.0.1 1 2\r\n" },
        { "TCP4 with IPv6 src", "PROXY TCP4 ::1 127.0.0.1 1 2\r\n" },
        { "TCP4 with mapped IPv6", "PROXY TCP4 ::ffff:203.0.113.1 127.0.0.1 1 2\r\n" },
        { "TCP6 with bare IPv4 src", "PROXY TCP6 203.0.113.1 ::1 1 2\r\n" },
        { "TCP6 with bare IPv4 dst", "PROXY TCP6 2001:db8::1 127.0.0.1 1 2\r\n" },
        { "port 0 src", "PROXY TCP4 203.0.113.1 127.0.0.1 0 9443\r\n" },
        { "port 0 dst", "PROXY TCP4 203.0.113.1 127.0.0.1 12345 0\r\n" },
        { "port 65536", "PROXY TCP4 203.0.113.1 127.0.0.1 65536 9443\r\n" },
        { "leading zero port", "PROXY TCP4 203.0.113.1 127.0.0.1 0123 9443\r\n" },
        { "non-numeric port", "PROXY TCP4 203.0.113.1 127.0.0.1 abc 9443\r\n" },
        { "negative port", "PROXY TCP4 203.0.113.1 127.0.0.1 -5 9443\r\n" },
        { "embedded CR", "PROXY TCP4 203.0.113.1\r127.0.0.1 1 2\r\n" },
        { "embedded LF", "PROXY TCP4 203.0.113.1\n127.0.0.1 1 2\r\n" },
        { "108 bytes over max",
          "PROXY TCP6 0000:0000:0000:0000:0000:ffff:203.0.113.155 "
          "0000:0000:0000:0000:0000:ffff:127.0.0.1 65535 65535\r\n" },
    };
    size_t i;
    PROXY_V1_HEADER h;

    for ( i = 0; i < sizeof(bad) / sizeof(bad[0]); i++ )
    {
        CHECK( !proxy_v1_parse_strict( bad[i].line, strlen( bad[i].line ), &h ),
               bad[i].label );
    }

    /* Embedded NUL must be rejected even when explicit length is passed. */
    {
        const char nul_hdr[] = "PROXY TCP4 203.0.113.1\0 127.0.0.1 1 2\r\n";
        CHECK( !proxy_v1_parse_strict( nul_hdr, sizeof(nul_hdr) - 1u, &h ),
               "embedded NUL" );
    }
}

static void test_peer_list( void )
{
    TLS_PEER_LIST list;
    NET_ADDR a1, a2, a3;

    CHECK( net_addr_parse( "127.0.0.1", &a1 ), "parse 127.0.0.1" );
    CHECK( net_addr_parse( "127.0.0.2", &a2 ), "parse 127.0.0.2" );
    CHECK( net_addr_parse( "127.0.0.3", &a3 ), "parse 127.0.0.3" );

    /* NULL / empty defaults to 127.0.0.2 only. */
    CHECK( tls_peer_list_parse( NULL, &list ) == 1, "NULL defaults to 127.0.0.2" );
    CHECK( tls_peer_list_has( &list, &a2 ), "default has 127.0.0.2" );
    CHECK( !tls_peer_list_has( &list, &a1 ), "default rejects 127.0.0.1" );

    CHECK( tls_peer_list_parse( "", &list ) == 1, "empty defaults to 127.0.0.2" );
    CHECK( tls_peer_list_has( &list, &a2 ), "empty has 127.0.0.2" );

    /* Comma/space list with duplicates. */
    CHECK( tls_peer_list_parse( "127.0.0.1, 127.0.0.2 127.0.0.1", &list ) == 2,
           "deduped two peers" );
    CHECK( tls_peer_list_has( &list, &a1 ), "has 127.0.0.1" );
    CHECK( tls_peer_list_has( &list, &a2 ), "has 127.0.0.2" );
    CHECK( !tls_peer_list_has( &list, &a3 ), "rejects 127.0.0.3" );

    /* Non-empty garbage fails closed (0 peers). */
    CHECK( tls_peer_list_parse( "not-an-ip, bogus", &list ) == 0, "invalid fails closed" );
    CHECK( !tls_peer_list_has( &list, &a1 ), "fail-closed rejects 127.0.0.1" );
    CHECK( !tls_peer_list_has( &list, &a2 ), "fail-closed rejects 127.0.0.2" );
}

int main( void )
{
    test_ports();
    test_valid_headers();
    test_invalid_headers();
    test_peer_list();

    if ( failures == 0 )
        printf( "ok\n" );
    return failures == 0 ? 0 : 1;
}
