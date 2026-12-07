/*
 * Strict PROXY protocol v1 parser and TLS backend peer allowlist.
 *
 * Used by the loopback-only TLS backend listener (src/comm.c) where nginx's
 * stream module sends a PROXY v1 header immediately upon connect. Nothing
 * here touches game state, so this module includes no merc.h and
 * tests/test_proxy_proto.c exercises it standalone.
 */
#ifndef TOC_PROXY_PROTO_H
#define TOC_PROXY_PROTO_H

#include <stddef.h>
#include <stdint.h>

#include "netaddr.h"

/* Maximum PROXY protocol v1 line length including trailing CRLF. */
#define PROXY_V1_MAX_LEN 107

/* Maximum entries accepted in TOC_TLS_PEERS. */
#define TLS_PEERS_MAX 16

typedef struct proxy_v1_header
{
    int      family;      /* 4 (TCP4) or 6 (TCP6) */
    NET_ADDR src;         /* canonical source address (::ffff:a.b.c.d -> v4) */
    NET_ADDR dst;         /* canonical destination address */
    uint16_t src_port;
    uint16_t dst_port;
} PROXY_V1_HEADER;

typedef struct tls_peer_list
{
    NET_ADDR addrs[TLS_PEERS_MAX];
    int      count;
} TLS_PEER_LIST;

/*
 * Parse a strict TCP port string ("1".."65535", ASCII digits only, no leading
 * zero or sign): returns 1 and writes *out, or 0 on any invalid input.
 */
int proxy_parse_tcp_port( const char *text, size_t len, uint16_t *out );

/*
 * Parse a raw PROXY protocol v1 header line including its trailing "\r\n".
 *
 * Strict rules (TLS backend listener):
 *   - raw_len <= PROXY_V1_MAX_LEN (107) and ends with "\r\n"
 *   - no embedded CR, LF, NUL, or non-ASCII bytes
 *   - exact uppercase "PROXY TCP4 " or "PROXY TCP6 " (UNKNOWN is refused)
 *   - exactly four single-space-separated fields: src dst srcport dstport
 *   - TCP4 addresses must be IPv4 syntax; TCP6 addresses must be IPv6 syntax
 *     (including IPv4-mapped ::ffff:a.b.c.d, canonicalized to family 4 by
 *     net_addr_parse)
 *   - ports must be decimal 1..65535 with no leading zero
 *
 * Returns 1 and fills *out on success, 0 on any malformed input.
 */
int proxy_v1_parse_strict( const char *raw, size_t raw_len, PROXY_V1_HEADER *out );

/*
 * Parse a comma- or whitespace-separated list of allowed transport peer
 * addresses (TOC_TLS_PEERS). NULL or empty defaults to 127.0.0.2.
 * A non-empty string with no valid addresses yields count == 0 (fail closed).
 * Returns the number of valid addresses stored (0..TLS_PEERS_MAX).
 */
int tls_peer_list_parse( const char *spec, TLS_PEER_LIST *out );

/* Returns 1 if peer matches any entry in list, 0 otherwise. */
int tls_peer_list_has( const TLS_PEER_LIST *list, const NET_ADDR *peer );

#endif
