/*
 * dungeon_rules.c -- the dungeons' arithmetic, free of game state
 * (dungeon_rules.h). tests/test_dungeon_rules.c checks all of it.
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dungeon_rules.h"
#include "dungeon_tiers_rules.h"   /* Nightmare tiers: dtier_validate */

/* ------------------------------------------------------------ the RNG */

static uint64_t splitmix64( uint64_t x )
{
    x += 0x9E3779B97F4A7C15ULL;
    x = ( x ^ ( x >> 30 ) ) * 0xBF58476D1CE4E5B9ULL;
    x = ( x ^ ( x >> 27 ) ) * 0x94D049BB133111EBULL;
    return x ^ ( x >> 31 );
}

void drng_seed( DRNG *r, uint32_t seed, uint32_t stream, uint32_t floor )
{
    uint64_t x = ( (uint64_t) seed << 32 ) ^ ( (uint64_t) stream << 16 ) ^ floor;

    r->s = splitmix64( x );
    if ( r->s == 0 )
        r->s = 0x2545F4914F6CDD1DULL;
}

uint32_t drng_next( DRNG *r )
{
    uint64_t x = r->s;

    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    r->s = x;
    return (uint32_t) ( ( x * 0x2545F4914F6CDD1DULL ) >> 32 );
}

int drng_range( DRNG *r, int lo, int hi )
{
    uint32_t span;

    if ( hi <= lo )
        return lo;
    span = (uint32_t) ( (long long) hi - lo + 1 );
    return lo + (int) ( drng_next( r ) % span );
}

/* ---------------------------------------------------------- a layout */

static const int dx[4] = { 0, 1, 0, -1 };
static const int dy[4] = { -1, 0, 1, 0 };

static int opposite( int d )
{
    return ( d + 2 ) % 4;
}

int dlayout_degree( const DLAYOUT *l, int room )
{
    int d, n = 0;

    for ( d = 0; d < 4; d++ )
        if ( l->room[room].exits[d] >= 0 )
            n++;
    return n;
}

/* Breadth-first distances from the entry; parent[] the step before. */
static int dlayout_bfs( DLAYOUT *l, int *parent )
{
    int queue[DLAYOUT_MAX_ROOMS];
    int head = 0, tail = 0, i, d, seen = 0;

    for ( i = 0; i < l->count; i++ )
    {
        l->room[i].dist = -1;
        parent[i] = -1;
    }
    l->room[l->entry].dist = 0;
    queue[tail++] = l->entry;
    while ( head < tail )
    {
        int at = queue[head++];

        seen++;
        for ( d = 0; d < 4; d++ )
        {
            int to = l->room[at].exits[d];

            if ( to >= 0 && l->room[to].dist < 0 )
            {
                l->room[to].dist = l->room[at].dist + 1;
                parent[to] = at;
                queue[tail++] = to;
            }
        }
    }
    return seen;
}

static void shuffle( DRNG *r, int *list, int n )
{
    int i;

    for ( i = n - 1; i > 0; i-- )
    {
        int j = drng_range( r, 0, i );
        int tmp = list[i];

        list[i] = list[j];
        list[j] = tmp;
    }
}

/*
 * Carving (Dec 2026: layout variety). Every shape lays rooms on a grid,
 * room 0 the entry, each new room linked to the one it grew from, then
 * the features are placed alike (dlayout_features). The classic maze is
 * the walk wave A shipped, its draws in the same order, so a floor laid
 * with no shape weights is the floor it always was.
 */
typedef struct dcarve
{
    DLAYOUT *l;
    DRNG    *r;
    int      cell[DLAYOUT_MAX_GRID][DLAYOUT_MAX_GRID];
    int      target;
} DCARVE;

bool dfeat_secret( int feature )
{
    return feature == DFEAT_CACHE || feature == DFEAT_HIDDEN_SHRINE;
}

static void dcarve_start( DCARVE *c, int x, int y )
{
    DLAYOUT *l = c->l;
    int k;

    l->room[0].x = x;
    l->room[0].y = y;
    for ( k = 0; k < 4; k++ )
        l->room[0].exits[k] = -1;
    c->cell[x][y] = 0;
    l->count = 1;
}

/* A new room the way d from room `from`, linked both ways; its index, or
   -1 off the grid, on a room, or with the floor full. */
static int dcarve_add( DCARVE *c, int from, int d )
{
    DLAYOUT *l = c->l;
    int nx, ny, n, k;

    if ( from < 0 || from >= l->count || d < 0 || d > 3 || l->count >= DLAYOUT_MAX_ROOMS )
        return -1;
    nx = l->room[from].x + dx[d];
    ny = l->room[from].y + dy[d];
    if ( nx < 0 || nx >= l->width || ny < 0 || ny >= l->height || c->cell[nx][ny] >= 0 )
        return -1;
    n = l->count++;
    l->room[n].x = nx;
    l->room[n].y = ny;
    for ( k = 0; k < 4; k++ )
        l->room[n].exits[k] = -1;
    c->cell[nx][ny] = n;
    l->room[from].exits[d] = n;
    l->room[n].exits[opposite( d )] = from;
    return n;
}

/* Grows from random rooms until the target, then from any room with a
   free side in order: a shape that ran out of its own moves still reaches
   its count (the grid always has more cells than a floor has rooms). */
static void dcarve_fill( DCARVE *c )
{
    int attempts, a, d;

    for ( attempts = 0; attempts < 600 && c->l->count < c->target; attempts++ )
    {
        a = drng_range( c->r, 0, c->l->count - 1 );
        d = drng_range( c->r, 0, 3 );
        dcarve_add( c, a, d );
    }
    for ( a = 0; a < c->l->count && c->l->count < c->target; a++ )
        for ( d = 0; d < 4 && c->l->count < c->target; d++ )
            dcarve_add( c, a, d );
}

/* Extra links between neighbours make loops, never through a dead end:
   those are the vaults' and shrines'. Open (caverns) links any two, and
   the features add a dead end for a vault where too few are left. */
static void dcarve_links( DCARVE *c, int want, bool open )
{
    DLAYOUT *l = c->l;
    int attempts;

    for ( attempts = 0; attempts < 400 && l->loops < want; attempts++ )
    {
        int a = drng_range( c->r, 0, l->count - 1 );
        int d = drng_range( c->r, 0, 3 );
        int nx = l->room[a].x + dx[d], ny = l->room[a].y + dy[d];
        int b;

        if ( nx < 0 || nx >= l->width || ny < 0 || ny >= l->height )
            continue;
        b = c->cell[nx][ny];
        if ( b < 0 || l->room[a].exits[d] >= 0
        ||   ( !open && ( dlayout_degree( l, a ) == 1 || dlayout_degree( l, b ) == 1 ) ) )
            continue;
        l->room[a].exits[d] = b;
        l->room[b].exits[opposite( d )] = a;
        l->loops++;
    }
}

static void dcarve_loops( DCARVE *c, int want )
{
    dcarve_links( c, want, false );
}

static int dcarve_target( DRNG *r, const DLAYOUT_PARAMS *p, int reserve )
{
    /* Two short of the most, so a dead end can be added for each vault
       when the walk left too few (a walk that is one long corridor); and
       short of the secret rooms to come. */
    int hi = p->rooms_max - 2 - reserve;

    return drng_range( r, p->rooms_min, hi < p->rooms_min ? p->rooms_min : hi );
}

/* The classic maze: a randomized depth-first walk, then two to four loops
   (wave A's, draw for draw). */
static void dcarve_classic( DCARVE *c, const DLAYOUT_PARAMS *p, int reserve )
{
    DLAYOUT *l = c->l;
    int stack[DLAYOUT_MAX_ROOMS], top = 0;

    l->width  = drng_range( c->r, 6, DLAYOUT_CLASSIC_GRID );
    l->height = drng_range( c->r, 6, DLAYOUT_CLASSIC_GRID );
    c->target = dcarve_target( c->r, p, reserve );
    {
        int x = drng_range( c->r, 0, l->width - 1 );
        int y = drng_range( c->r, 0, l->height - 1 );

        dcarve_start( c, x, y );
    }
    stack[top++] = 0;
    while ( l->count < c->target && top > 0 )
    {
        int at = stack[top - 1], open[4], nopen = 0, d;

        for ( d = 0; d < 4; d++ )
        {
            int nx = l->room[at].x + dx[d], ny = l->room[at].y + dy[d];

            if ( nx >= 0 && nx < l->width && ny >= 0 && ny < l->height && c->cell[nx][ny] < 0 )
                open[nopen++] = d;
        }
        if ( nopen == 0 )
        {
            top--;
            continue;
        }
        d = open[drng_range( c->r, 0, nopen - 1 )];
        stack[top++] = dcarve_add( c, at, d );
    }
    dcarve_loops( c, drng_range( c->r, 2, 4 ) );
}

/* Winding corridors: the walk keeps its heading three times in four, so
   passages run long before they turn; at most one loop. */
static void dcarve_winding( DCARVE *c, const DLAYOUT_PARAMS *p, int reserve )
{
    DLAYOUT *l = c->l;
    int stack[DLAYOUT_MAX_ROOMS], heading[DLAYOUT_MAX_ROOMS], top = 0;

    l->width  = drng_range( c->r, 7, DLAYOUT_MAX_GRID );
    l->height = drng_range( c->r, 6, DLAYOUT_MAX_GRID - 1 );
    c->target = dcarve_target( c->r, p, reserve );
    {
        int x = drng_range( c->r, 0, l->width - 1 );
        int y = drng_range( c->r, 0, l->height - 1 );

        dcarve_start( c, x, y );
    }
    heading[0] = -1;
    stack[top++] = 0;
    while ( l->count < c->target && top > 0 )
    {
        int at = stack[top - 1], open[4], nopen = 0, d, n, k;
        bool ahead = false;

        for ( d = 0; d < 4; d++ )
        {
            int nx = l->room[at].x + dx[d], ny = l->room[at].y + dy[d];

            if ( nx >= 0 && nx < l->width && ny >= 0 && ny < l->height && c->cell[nx][ny] < 0 )
            {
                open[nopen++] = d;
                if ( d == heading[at] )
                    ahead = true;
            }
        }
        if ( nopen == 0 )
        {
            top--;
            continue;
        }
        k = drng_range( c->r, 1, 100 );
        d = ahead && k <= 75 ? heading[at] : open[drng_range( c->r, 0, nopen - 1 )];
        if ( ( n = dcarve_add( c, at, d ) ) < 0 )
            break;
        heading[n] = d;
        stack[top++] = n;
    }
    dcarve_fill( c );
    dcarve_loops( c, drng_range( c->r, 0, 1 ) );
}

/* Open caverns: a wide grid grown from any room at random (short, bushy
   ways), then many loops. */
static void dcarve_caverns( DCARVE *c, const DLAYOUT_PARAMS *p, int reserve )
{
    DLAYOUT *l = c->l;
    int attempts;

    l->width  = drng_range( c->r, 8, DLAYOUT_MAX_GRID );
    l->height = drng_range( c->r, 8, DLAYOUT_MAX_GRID );
    c->target = dcarve_target( c->r, p, reserve );
    dcarve_start( c, l->width / 2 + drng_range( c->r, -1, 1 ),
                  l->height / 2 + drng_range( c->r, -1, 1 ) );
    for ( attempts = 0; attempts < 800 && l->count < c->target; attempts++ )
        dcarve_add( c, drng_range( c->r, 0, l->count - 1 ), drng_range( c->r, 0, 3 ) );
    dcarve_fill( c );
    dcarve_links( c, drng_range( c->r, 5, 9 ), true );
}

/* Halls with side chambers: a great hall runs east from the entry, and
   chambers one or two deep open north and south off it, some with a room
   beside. */
static void dcarve_halls( DCARVE *c, const DLAYOUT_PARAMS *p, int reserve )
{
    DLAYOUT *l = c->l;
    int spine[DLAYOUT_MAX_GRID], len, i, attempts;

    l->width  = drng_range( c->r, 8, DLAYOUT_MAX_GRID );
    l->height = drng_range( c->r, 7, DLAYOUT_MAX_GRID );
    c->target = dcarve_target( c->r, p, reserve );
    len = c->target / 2 < 3 ? 3 : c->target / 2;
    if ( len > l->width )
        len = l->width;
    dcarve_start( c, drng_range( c->r, 0, l->width - len ), drng_range( c->r, 2, l->height - 3 ) );
    spine[0] = 0;
    for ( i = 1; i < len; i++ )
        spine[i] = dcarve_add( c, spine[i - 1], 1 );
    for ( attempts = 0; attempts < 600 && l->count < c->target; attempts++ )
    {
        int at = spine[drng_range( c->r, 1, len - 1 )], d = drng_range( c->r, 0, 1 ) ? 0 : 2;
        int depth = drng_range( c->r, 1, 2 ), k, n;

        for ( k = 0; k < depth && l->count < c->target; k++ )
        {
            if ( ( n = dcarve_add( c, at, d ) ) < 0 )
                break;
            at = n;
        }
        if ( k > 0 && l->count < c->target && drng_range( c->r, 1, 100 ) <= 40 )
            dcarve_add( c, at, drng_range( c->r, 0, 1 ) ? 1 : 3 );
    }
    dcarve_fill( c );
    dcarve_loops( c, drng_range( c->r, 0, 2 ) );
}

/* Branching wings: three or four corridors leave a hub (the entry); each
   forks at its end into shorter branches, and those again: many dead
   ends and no loops. */
static void dcarve_wings( DCARVE *c, const DLAYOUT_PARAMS *p, int reserve )
{
#define DWING_QUEUE 128
    DLAYOUT *l = c->l;
    int qroom[DWING_QUEUE], qdir[DWING_QUEUE], qleft[DWING_QUEUE], head = 0, tail = 0;
    int dirs[4] = { 0, 1, 2, 3 }, wings, i;

    l->width  = drng_range( c->r, 8, DLAYOUT_MAX_GRID );
    l->height = drng_range( c->r, 8, DLAYOUT_MAX_GRID );
    c->target = dcarve_target( c->r, p, reserve );
    dcarve_start( c, l->width / 2 + drng_range( c->r, -1, 0 ),
                  l->height / 2 + drng_range( c->r, -1, 0 ) );
    shuffle( c->r, dirs, 4 );
    wings = drng_range( c->r, 3, 4 );
    for ( i = 0; i < wings; i++ )
    {
        qroom[tail] = 0;
        qdir[tail] = dirs[i];
        qleft[tail++] = drng_range( c->r, 2, 3 );
    }
    while ( head < tail && l->count < c->target )
    {
        int at = qroom[head], d = qdir[head], left = qleft[head++], n, side;

        if ( left > 0 )
        {
            if ( ( n = dcarve_add( c, at, d ) ) >= 0 && tail < DWING_QUEUE )
            {
                qroom[tail] = n;
                qdir[tail] = d;
                qleft[tail++] = left - 1;
            }
            continue;
        }
        /* A wing's end: it forks to either side. */
        for ( side = 1; side <= 3; side += 2 )
            if ( tail < DWING_QUEUE && drng_range( c->r, 1, 100 ) <= 65 )
            {
                qroom[tail] = at;
                qdir[tail] = ( d + side ) % 4;
                qleft[tail++] = drng_range( c->r, 1, 3 );
            }
    }
#undef DWING_QUEUE
    dcarve_fill( c );
}

/* A ring: a corridor round a rectangle, closed on itself (one loop),
   entered at a random place on it, with chambers grown off it. A floor
   too small for a ring is grown from its entry instead. */
static void dcarve_ring( DCARVE *c, const DLAYOUT_PARAMS *p, int reserve )
{
    DLAYOUT *l = c->l;
    int px[4 * DLAYOUT_MAX_GRID], py[4 * DLAYOUT_MAX_GRID], a, b, x0, y0, n = 0, i, start, prev;

    l->width  = drng_range( c->r, 7, DLAYOUT_MAX_GRID );
    l->height = drng_range( c->r, 7, DLAYOUT_MAX_GRID );
    c->target = dcarve_target( c->r, p, reserve );
    a = drng_range( c->r, 3, l->width - 2 );
    b = drng_range( c->r, 3, l->height - 2 );
    while ( 2 * ( a + b ) - 4 > c->target - 3 && ( a > 3 || b > 3 ) )
    {
        if ( a >= b && a > 3 )
            a--;
        else
            b--;
    }
    if ( 2 * ( a + b ) - 4 > c->target - 3 )
    {
        dcarve_start( c, drng_range( c->r, 0, l->width - 1 ), drng_range( c->r, 0, l->height - 1 ) );
        dcarve_fill( c );
        return;
    }
    x0 = drng_range( c->r, 1, l->width - a - 1 );
    y0 = drng_range( c->r, 1, l->height - b - 1 );
    /* The rectangle's edge, clockwise from its north-west corner. */
    for ( i = 0; i < a; i++ )
    {
        px[n] = x0 + i;
        py[n++] = y0;
    }
    for ( i = 1; i < b; i++ )
    {
        px[n] = x0 + a - 1;
        py[n++] = y0 + i;
    }
    for ( i = a - 2; i >= 0; i-- )
    {
        px[n] = x0 + i;
        py[n++] = y0 + b - 1;
    }
    for ( i = b - 2; i >= 1; i-- )
    {
        px[n] = x0;
        py[n++] = y0 + i;
    }
    start = drng_range( c->r, 0, n - 1 );
    dcarve_start( c, px[start], py[start] );
    prev = 0;
    for ( i = 1; i < n; i++ )
    {
        int k = ( start + i ) % n, d;

        for ( d = 0; d < 4; d++ )
            if ( l->room[prev].x + dx[d] == px[k] && l->room[prev].y + dy[d] == py[k] )
                break;
        if ( ( prev = dcarve_add( c, prev, d ) ) < 0 )
            break;
    }
    if ( prev < 0 )
    {
        dcarve_fill( c );
        return;
    }
    /* Closed: the last room of the round links back to the first. */
    {
        int d;

        for ( d = 0; d < 4; d++ )
            if ( l->room[prev].x + dx[d] == l->room[0].x && l->room[prev].y + dy[d] == l->room[0].y )
            {
                l->room[prev].exits[d] = 0;
                l->room[0].exits[opposite( d )] = prev;
                l->loops++;
                break;
            }
    }
    dcarve_fill( c );
}

/* The features, alike for every shape: the entry is room 0 and the stairs
   the farthest room; dead ends become vaults (one added off a plain room
   into an empty cell when there are too few), then perhaps a shrine;
   corridors carry the traps. */
static void dlayout_features( DCARVE *c, bool last, const DLAYOUT_PARAMS *p )
{
    DLAYOUT *l = c->l;
    DRNG *r = c->r;
    int parent[DLAYOUT_MAX_ROOMS], pick[DLAYOUT_MAX_ROOMS];
    int i, x, want, attempts, npick;

    l->entry = 0;
    dlayout_bfs( l, parent );
    l->stairs = 0;
    for ( i = 1; i < l->count; i++ )
        if ( l->room[i].dist > l->room[l->stairs].dist )
            l->stairs = i;
    l->room[l->entry].feature = DFEAT_ENTRY;
    l->room[l->stairs].feature = DFEAT_STAIRS;
    if ( last && parent[l->stairs] >= 0 && parent[l->stairs] != l->entry )
    {
        l->guard = parent[l->stairs];
        l->room[l->guard].feature = DFEAT_GUARD;
    }

    want = drng_range( r, p->vaults_min, p->vaults_max );
    for ( attempts = 0; attempts < 400 && l->count < DLAYOUT_MAX_ROOMS; attempts++ )
    {
        int have = 0, a, d, nx, ny, n;

        for ( i = 0; i < l->count; i++ )
            if ( l->room[i].feature == DFEAT_NONE && dlayout_degree( l, i ) == 1 )
                have++;
        if ( have >= want )
            break;
        a = drng_range( r, 0, l->count - 1 );
        d = drng_range( r, 0, 3 );
        nx = l->room[a].x + dx[d];
        ny = l->room[a].y + dy[d];
        if ( l->room[a].feature != DFEAT_NONE || dlayout_degree( l, a ) == 1
        ||   nx < 0 || nx >= l->width || ny < 0 || ny >= l->height || c->cell[nx][ny] >= 0 )
            continue;
        n = dcarve_add( c, a, d );
        l->room[n].dist = l->room[a].dist + 1;
    }
    npick = 0;
    for ( i = 0; i < l->count; i++ )
        if ( l->room[i].feature == DFEAT_NONE && dlayout_degree( l, i ) == 1 )
            pick[npick++] = i;
    shuffle( r, pick, npick );
    for ( i = 0; i < npick && l->vaults < want; i++ )
    {
        l->room[pick[i]].feature = DFEAT_VAULT;
        l->vaults++;
    }
    if ( drng_range( r, 1, 100 ) <= p->shrine_pct )
    {
        int at = -1;

        for ( ; i < npick; i++ )
            if ( l->room[pick[i]].feature == DFEAT_NONE )
            {
                at = pick[i];
                break;
            }
        if ( at < 0 )
            for ( x = 0; x < l->count; x++ )
                if ( l->room[x].feature == DFEAT_NONE )
                {
                    at = x;
                    break;
                }
        if ( at >= 0 )
        {
            l->room[at].feature = DFEAT_SHRINE;
            l->shrines++;
        }
    }

    npick = 0;
    for ( i = 0; i < l->count; i++ )
        if ( l->room[i].feature == DFEAT_NONE && dlayout_degree( l, i ) == 2 )
            pick[npick++] = i;
    if ( npick == 0 )
        for ( i = 0; i < l->count; i++ )
            if ( l->room[i].feature == DFEAT_NONE )
                pick[npick++] = i;
    shuffle( r, pick, npick );
    want = drng_range( r, p->traps_min, p->traps_max );
    for ( i = 0; i < npick && l->traps < want; i++ )
    {
        l->room[pick[i]].feature = DFEAT_TRAP;
        l->traps++;
    }
}

/* Secret rooms, last of all on their own stream: each a dead end off a
   plain room (no feature) into an empty cell, a cache or a shrine, within
   the floor's most rooms. */
static void dlayout_secrets( DCARVE *c, DRNG *sr, int wanted, const DLAYOUT_PARAMS *p )
{
    DLAYOUT *l = c->l;
    int k;

    for ( k = 0; k < wanted; k++ )
    {
        int cand[DLAYOUT_MAX_ROOMS], ncand = 0, i, d, host, open[4], nopen = 0, n;

        if ( l->count >= p->rooms_max || l->count >= DLAYOUT_MAX_ROOMS )
            break;
        for ( i = 0; i < l->count; i++ )
        {
            if ( l->room[i].feature != DFEAT_NONE )
                continue;
            for ( d = 0; d < 4; d++ )
            {
                int nx = l->room[i].x + dx[d], ny = l->room[i].y + dy[d];

                if ( nx >= 0 && nx < l->width && ny >= 0 && ny < l->height && c->cell[nx][ny] < 0 )
                {
                    cand[ncand++] = i;
                    break;
                }
            }
        }
        if ( ncand == 0 )
            break;
        host = cand[drng_range( sr, 0, ncand - 1 )];
        for ( d = 0; d < 4; d++ )
        {
            int nx = l->room[host].x + dx[d], ny = l->room[host].y + dy[d];

            if ( nx >= 0 && nx < l->width && ny >= 0 && ny < l->height && c->cell[nx][ny] < 0 )
                open[nopen++] = d;
        }
        if ( ( n = dcarve_add( c, host, open[drng_range( sr, 0, nopen - 1 )] ) ) < 0 )
            break;
        l->room[n].dist = l->room[host].dist + 1;
        l->room[n].feature = drng_range( sr, 1, 100 ) <= p->secret_cache_pct
                           ? DFEAT_CACHE : DFEAT_HIDDEN_SHRINE;
        l->secrets++;
    }
}

static int dlayout_shape_pick( uint32_t seed, int floor, const DLAYOUT_PARAMS *p )
{
    DRNG r;
    int total = 0, k, roll;

    for ( k = 0; k < DSHAPE_N; k++ )
        total += p->shape_weight[k] > 0 ? p->shape_weight[k] : 0;
    if ( total <= 0 )
        return DSHAPE_CLASSIC;
    drng_seed( &r, seed, DRNG_SHAPE, (uint32_t) floor );
    roll = drng_range( &r, 1, total );
    for ( k = 0; k < DSHAPE_N; k++ )
        if ( p->shape_weight[k] > 0 && ( roll -= p->shape_weight[k] ) <= 0 )
            return k;
    return DSHAPE_CLASSIC;
}

bool dlayout_generate( DLAYOUT *l, uint32_t seed, int floor, bool last,
                       const DLAYOUT_PARAMS *p )
{
    DCARVE c;
    DRNG r, sr;
    int x, y, wanted = 0;

    memset( l, 0, sizeof(*l) );
    if ( p == NULL || p->rooms_min < 2 || p->rooms_max > DLAYOUT_MAX_ROOMS
    ||   p->rooms_min > p->rooms_max || floor < 0 )
        return false;

    l->shape = dlayout_shape_pick( seed, floor, p );
    if ( p->secret_pct > 0 )
    {
        drng_seed( &sr, seed, DRNG_SECRET, (uint32_t) floor );
        if ( drng_range( &sr, 1, 100 ) <= p->secret_pct )
            wanted = drng_range( &sr, 1, 100 ) <= p->secret_second_pct ? 2 : 1;
    }
    drng_seed( &r, seed, DRNG_LAYOUT, (uint32_t) floor );
    memset( &c, 0, sizeof(c) );
    c.l = l;
    c.r = &r;
    for ( x = 0; x < DLAYOUT_MAX_GRID; x++ )
        for ( y = 0; y < DLAYOUT_MAX_GRID; y++ )
            c.cell[x][y] = -1;
    l->guard = -1;
    switch ( l->shape )
    {
    case DSHAPE_WINDING: dcarve_winding( &c, p, wanted ); break;
    case DSHAPE_CAVERNS: dcarve_caverns( &c, p, wanted ); break;
    case DSHAPE_HALLS:   dcarve_halls( &c, p, wanted );   break;
    case DSHAPE_WINGS:   dcarve_wings( &c, p, wanted );   break;
    case DSHAPE_RING:    dcarve_ring( &c, p, wanted );    break;
    default:             dcarve_classic( &c, p, wanted ); break;
    }
    dlayout_features( &c, last, p );
    if ( wanted > 0 )
        dlayout_secrets( &c, &sr, wanted, p );
    return true;
}

bool dlayout_reachable( const DLAYOUT *l )
{
    DLAYOUT copy = *l;
    int parent[DLAYOUT_MAX_ROOMS], i, d;

    if ( l->count < 1 || l->entry < 0 || l->entry >= l->count
    ||   l->stairs < 0 || l->stairs >= l->count )
        return false;
    /* Every exit has its way back. */
    for ( i = 0; i < l->count; i++ )
        for ( d = 0; d < 4; d++ )
        {
            int to = l->room[i].exits[d];

            if ( to < -1 || to >= l->count )
                return false;
            if ( to >= 0 && l->room[to].exits[opposite( d )] != i )
                return false;
        }
    if ( dlayout_bfs( &copy, parent ) != l->count )
        return false;
    return copy.room[l->stairs].dist >= 0;
}

uint32_t dlayout_hash( const DLAYOUT *l )
{
    uint32_t h = 2166136261u;
    int i, d;

#define MIX(v) do { h ^= (uint32_t) ( (v) + 7 ); h *= 16777619u; } while ( 0 )
    MIX( l->width );
    MIX( l->height );
    MIX( l->count );
    MIX( l->entry );
    MIX( l->stairs );
    MIX( l->guard );
    if ( l->shape != DSHAPE_CLASSIC )   /* a classic floor hashes as it always did */
        MIX( 100 + l->shape );
    for ( i = 0; i < l->count; i++ )
    {
        MIX( l->room[i].x );
        MIX( l->room[i].y );
        MIX( l->room[i].feature );
        for ( d = 0; d < 4; d++ )
            MIX( l->room[i].exits[d] );
    }
#undef MIX
    return h;
}


int dlayout_secret_host( const DLAYOUT *l, int room, int *dir )
{
    int d;

    if ( l == NULL || room < 0 || room >= l->count || !dfeat_secret( l->room[room].feature ) )
        return -1;
    for ( d = 0; d < 4; d++ )
        if ( l->room[room].exits[d] >= 0 )
        {
            if ( dir != NULL )
                *dir = opposite( d );
            return l->room[room].exits[d];
        }
    return -1;
}

static const char *const dshape_keys[DSHAPE_N] =
    { "classic", "winding", "caverns", "halls", "wings", "ring" };
static const char *const dshape_names[DSHAPE_N] =
    { "a maze of passages", "winding corridors", "open caverns", "halls with side chambers",
      "branching wings", "a ring of corridors" };

const char *dshape_key( int shape )
{
    return shape >= 0 && shape < DSHAPE_N ? dshape_keys[shape] : "classic";
}

const char *dshape_name( int shape )
{
    return shape >= 0 && shape < DSHAPE_N ? dshape_names[shape] : dshape_names[0];
}

int dshape_find( const char *key )
{
    int k;

    for ( k = 0; key != NULL && k < DSHAPE_N; k++ )
        if ( !strcmp( key, dshape_keys[k] ) )
            return k;
    return -1;
}

/* ------------------------------------------------- experience and pay */

double dxp_after_cap( double offered, double gained, double kill_max,
                      double cap, double taper, double *cut )
{
    double o = offered > 0.0 ? offered : 0.0;
    double start = cap * taper, paid = 0.0, rem, g = gained;

    if ( o > kill_max )
        o = kill_max;
    if ( cap <= 0.0 )
    {
        if ( cut != NULL )
            *cut = offered > o ? offered - o : 0.0;
        return o;
    }
    rem = o;
    if ( g < start && rem > 0.0 )
    {
        double take = start - g < rem ? start - g : rem;

        paid += take;
        g += take;
        rem -= take;
    }
    if ( rem > 0.0 && g < cap )
    {
        double room = cap - g;

        if ( cap - start <= 0.0 )
            paid += rem < room ? rem : room;
        else
            paid += room * ( 1.0 - exp( -rem / ( cap - start ) ) );
    }
    if ( cut != NULL )
        *cut = offered > paid ? offered - paid : 0.0;
    return paid;
}

/* xp_compute's base experience by level_range (fight.c). */
static double gap_base( int range )
{
    static const int table[] = { 1, 2, 5, 10, 15, 25, 35, 45, 60, 100, 125, 150, 175, 200 };

    if ( range < -9 )
        return 0.0;
    if ( range > 4 )
        return 200.0 + 50.0 * ( range - 4 );
    return (double) table[range + 9];
}

double dxp_gap_weight( int victim_level, int member_level, int role )
{
    double norm, w;

    if ( role == DROLE_TRASH )
        norm = ( gap_base( -1 ) + gap_base( 0 ) + gap_base( 1 ) + gap_base( 2 )
               + gap_base( 3 ) ) / 5.0;
    else
        norm = gap_base( 3 );
    w = gap_base( victim_level - member_level + 3 ) / norm;
    if ( w < 0.0 )
        w = 0.0;
    if ( w > 1.5 )
        w = 1.5;
    return w;
}

int dqp_below50( double floor_levels, int per_level, double remort_mult, bool remorted )
{
    double pay;

    if ( floor_levels <= 0.0 || per_level <= 0 )
        return 0;
    pay = floor_levels * per_level * ( remorted ? remort_mult : 1.0 );
    if ( pay > 1000000.0 )
        pay = 1000000.0;
    return (int) floor( pay + 0.5 );
}

int dqp_hero_step( const DUNGEON_TUNING *tu, int floor1, bool hard, int tier )
{
    double mult, pay;

    if ( tu == NULL || floor1 < 1 )
        return 0;
    if ( tier > 0 )
        mult = tu->qp_nm + tu->qp_nm_tier * tier;
    else
        mult = hard ? tu->hard_qp : tu->qp_normal;
    pay = tu->qp_quest * tu->qp_unit * ( floor1 + 2 ) * mult;
    if ( pay <= 0.0 )
        return 0;
    if ( pay > 100000.0 )
        pay = 100000.0;
    return (int) floor( pay + 0.5 );
}

int dqp_hero_capped( int amount, int *today, int full, int half )
{
    int t = *today, paid = 0, rem = amount;

    if ( rem <= 0 )
        return 0;
    if ( t < 0 )
        t = 0;
    if ( t < full )
    {
        int a = full - t < rem ? full - t : rem;

        paid += a;
        t += a;
        rem -= a;
    }
    if ( rem > 0 && t < full + half )
    {
        int a = full + half - t < rem ? full + half - t : rem;

        paid += a / 2;
        t += a;
    }
    *today = t;
    return paid;
}

/* -------------------------------------------------------------- tuning */

static bool token_char_ok( int c )
{
    return isalnum( c ) || c == '_' || c == '.' || c == '-' || c == '+';
}

static bool is_number_token( const char *s )
{
    char *end;

    if ( s == NULL || *s == '\0' )
        return false;
    (void) strtod( s, &end );
    return *end == '\0';
}

const DTUNE_ROW *dtune_find( const DTUNE_TABLE *t, const char *key )
{
    int i;

    for ( i = 0; i < t->nrows; i++ )
        if ( !strcmp( t->row[i].key, key ) )
            return &t->row[i];
    return NULL;
}

static DTUNE_ROW *dtune_find_mut( DTUNE_TABLE *t, const char *key )
{
    int i;

    for ( i = 0; i < t->nrows; i++ )
        if ( !strcmp( t->row[i].key, key ) )
            return &t->row[i];
    return NULL;
}

/* Splits a line into words, at most `max`; -1 when there are more, -2
   for a word too long, -3 for a character no word may hold. */
static int split_words( const char *line, char words[][DTUNE_TOKEN], int max )
{
    int n = 0;
    const char *s = line;

    for ( ;; )
    {
        size_t len = 0;

        while ( *s == ' ' || *s == '\t' || *s == '\r' )
            s++;
        if ( *s == '\0' || *s == '\n' || *s == '#' )
            break;
        if ( n >= max )
            return -1;
        while ( *s != '\0' && *s != ' ' && *s != '\t' && *s != '\r'
        &&      *s != '\n' && *s != '#' )
        {
            if ( !token_char_ok( (unsigned char) *s ) )
                return -3;
            if ( len + 1 >= DTUNE_TOKEN )
                return -2;
            words[n][len++] = *s++;
        }
        words[n][len] = '\0';
        n++;
    }
    return n;
}

bool dtune_parse( DTUNE_TABLE *t, const char *text, char *err, size_t errsz )
{
    static char words[DTUNE_MAX_TOKENS + 1][DTUNE_TOKEN];
    const char *line = text;
    int lineno = 0;

    memset( t, 0, sizeof(*t) );
    while ( line != NULL && *line != '\0' )
    {
        const char *next = strchr( line, '\n' );
        char buf[2048];
        size_t len = next != NULL ? (size_t) ( next - line ) : strlen( line );
        int n, i;

        lineno++;
        if ( len >= sizeof(buf) )
        {
            snprintf( err, errsz, "line %d is too long", lineno );
            return false;
        }
        memcpy( buf, line, len );
        buf[len] = '\0';
        line = next != NULL ? next + 1 : NULL;

        n = split_words( buf, words, DTUNE_MAX_TOKENS + 1 );
        if ( n == -1 )
        {
            snprintf( err, errsz, "line %d has more than %d values", lineno,
                      DTUNE_MAX_TOKENS );
            return false;
        }
        if ( n == -2 )
        {
            snprintf( err, errsz, "line %d has a word of %d characters or more",
                      lineno, DTUNE_TOKEN );
            return false;
        }
        if ( n == -3 )
        {
            snprintf( err, errsz, "line %d has a character no key or value has",
                      lineno );
            return false;
        }
        if ( n == 0 )
            continue;
        if ( n == 1 )
        {
            snprintf( err, errsz, "line %d: %s has no value", lineno, words[0] );
            return false;
        }
        if ( !strcmp( words[0], "version" ) )
        {
            if ( n != 2 )
            {
                snprintf( err, errsz, "line %d: version takes one word", lineno );
                return false;
            }
            memcpy( t->version, words[1], sizeof(t->version) );
            continue;
        }
        if ( dtune_find( t, words[0] ) != NULL )
        {
            snprintf( err, errsz, "line %d: %s is there twice", lineno, words[0] );
            return false;
        }
        if ( t->nrows >= DTUNE_MAX_ROWS )
        {
            snprintf( err, errsz, "line %d: more than %d keys", lineno, DTUNE_MAX_ROWS );
            return false;
        }
        {
            DTUNE_ROW *r = &t->row[t->nrows++];

            memcpy( r->key, words[0], sizeof(r->key) );
            r->ntok = n - 1;
            for ( i = 1; i < n; i++ )
                memcpy( r->tok[i - 1], words[i], sizeof(r->tok[0]) );
        }
    }
    if ( t->version[0] == '\0' )
        strcpy( t->version, "0" );
    if ( err != NULL && errsz > 0 )
        err[0] = '\0';
    return true;
}

/* A row of named fields ("name n [n ...] name n ..."): the index of each
   name in its words, -1 ended; false when it is not one -- a value first,
   a name with no number after it, a name twice, or more fields than fit. */
static bool dtune_named_fields( const DTUNE_ROW *r, int *at, int max )
{
    int i = 0, n = 0, k;

    while ( i < r->ntok )
    {
        if ( is_number_token( r->tok[i] ) || n + 1 >= max )
            return false;
        for ( k = 0; k < n; k++ )
            if ( !strcmp( r->tok[at[k]], r->tok[i] ) )
                return false;
        at[n++] = i++;
        if ( i >= r->ntok || !is_number_token( r->tok[i] ) )
            return false;
        while ( i < r->ntok && is_number_token( r->tok[i] ) )
            i++;
    }
    at[n] = -1;
    return n > 0;
}

/* An event.* override is laid over its default field by field (post-fix
   audit 2, 2026-12-04): a whole row TUNE SAVE wrote before a field was
   added (event.size champion_first, event.power champion_dmg, both Dec 4)
   keeps every staff value and takes the default's for each field it
   lacks, instead of failing the whole table and with it unrelated staff
   tuning. A row that is not plain named fields -- a name twice, a value
   with no name -- is laid whole, so the events' check refuses it as
   before; so is a field the default lacks. out holds the default's row. */
static void dtune_merge_fields( DTUNE_ROW *out, const DTUNE_ROW *o )
{
    int dat[DTUNE_MAX_TOKENS + 1], oat[DTUNE_MAX_TOKENS + 1];
    DTUNE_ROW merged;
    int f, k;

    if ( !dtune_named_fields( out, dat, DTUNE_MAX_TOKENS + 1 )
    ||   !dtune_named_fields( o, oat, DTUNE_MAX_TOKENS + 1 ) )
    {
        memcpy( out, o, sizeof(*out) );
        return;
    }
    memcpy( &merged, o, sizeof(merged) );
    for ( f = 0; dat[f] >= 0; f++ )
    {
        int from = dat[f], to = dat[f + 1] >= 0 ? dat[f + 1] : out->ntok;
        bool have = false;

        for ( k = 0; oat[k] >= 0; k++ )
            if ( !strcmp( o->tok[oat[k]], out->tok[from] ) )
                have = true;
        if ( have )
            continue;
        if ( merged.ntok + ( to - from ) > DTUNE_MAX_TOKENS )
        {
            memcpy( out, o, sizeof(*out) );
            return;
        }
        for ( k = from; k < to; k++ )
            memcpy( merged.tok[merged.ntok++], out->tok[k], sizeof(merged.tok[0]) );
    }
    memcpy( out, &merged, sizeof(*out) );
}

void dtune_layer( DTUNE_TABLE *out, const DTUNE_TABLE *defaults,
                  const DTUNE_TABLE *overrides, char *dropped, size_t dsz )
{
    int i;

    if ( out != defaults )
        memcpy( out, defaults, sizeof(*out) );
    if ( dropped != NULL && dsz > 0 )
        dropped[0] = '\0';
    if ( overrides == NULL )
        return;
    for ( i = 0; i < overrides->nrows; i++ )
    {
        const DTUNE_ROW *o = &overrides->row[i];
        DTUNE_ROW *d = dtune_find_mut( out, o->key );

        if ( d == NULL )
        {
            if ( dropped != NULL && dsz > 0
            &&   strlen( dropped ) + strlen( o->key ) + 2 < dsz )
            {
                if ( dropped[0] != '\0' )
                    strcat( dropped, " " );
                strcat( dropped, o->key );
            }
            continue;
        }
        if ( !strncmp( o->key, "event.", 6 ) )
            dtune_merge_fields( d, o );
        else
            memcpy( d, o, sizeof(*d) );
    }
}

typedef struct dtune_field
{
    const char *row;
    const char *field;      /* NULL: the row's values by position */
    int         idx;
    char        kind;       /* 'i' an integer, 'd' a number */
    double      min, max, def;
    size_t      off;
} DTUNE_FIELD;

#define TI(r,f,i,lo,hi,d,m) { r, f, i, 'i', lo, hi, d, offsetof(DUNGEON_TUNING, m) }
#define TD(r,f,i,lo,hi,d,m) { r, f, i, 'd', lo, hi, d, offsetof(DUNGEON_TUNING, m) }

/* Every number wave A reads, with its range and the design's default. */
static const DTUNE_FIELD dtune_fields[] =
{
    TI( "floors", "normal", 0, 1, 5, 4, floors_normal ),
    TI( "floors", "hard", 0, 1, 5, 5, floors_hard ),
    TI( "rooms", NULL, 0, 5, DLAYOUT_MAX_ROOMS, 20, rooms_min ),
    TI( "rooms", NULL, 1, 5, DLAYOUT_MAX_ROOMS, 30, rooms_max ),
    TI( "features", "vaults", 0, 0, 4, 1, vaults_min ),
    TI( "features", "vaults", 1, 0, 4, 2, vaults_max ),
    TI( "features", "shrine", 0, 0, 100, 50, shrine_pct ),
    TI( "features", "traps", 0, 0, 6, 1, traps_min ),
    TI( "features", "traps", 1, 0, 6, 2, traps_max ),
    TD( "trash", "per_room", 0, 0, 3, 0.7, trash_per_room ),
    TI( "trash", "levels", 0, -10, 0, -4, trash_levels_lo ),
    TI( "trash", "levels", 1, -10, 0, 0, trash_levels_hi ),
    TD( "role.hp", "trash", 0, 0.1, 20, 0.48, hp_trash ),
    TD( "role.hp", "mini", 0, 0.1, 20, 1.75, hp_mini ),
    TD( "role.hp", "boss", 0, 0.1, 20, 6, hp_boss ),
    TD( "role.dmg", "trash", 0, 0.1, 10, 0.85, dmg_trash ),
    TD( "role.dmg", "mini", 0, 0.1, 10, 1.3, dmg_mini ),
    TD( "role.dmg", "boss", 0, 0.1, 10, 1.5, dmg_boss ),
    TD( "party", "trash_hp", 0, 0, 3, 0.4, party_trash_hp ),
    TD( "party", "boss_hp", 0, 0, 3, 0.6, party_boss_hp ),
    TD( "party", "extra_mobs", 0, 0, 2, 0.5, party_extra_mobs ),
    TI( "hard", "levels", 0, 0, 10, 3, hard_levels ),
    TD( "hard", "hp", 0, 1, 5, 1.4, hard_hp ),
    TD( "hard", "qp", 0, 0, 3, 1.0, hard_qp ),
    TI( "rescale", "per_floor", 0, 0, 1, 1, rescale_per_floor ),
    TD( "xp.weight", "trash", 0, 0, 100, 1, w_trash ),
    TD( "xp.weight", "mini", 0, 0, 100, 3, w_mini ),
    TD( "xp.weight", "boss", 0, 0, 100, 8, w_boss ),
    TD( "xp.run.levels", "normal", 0, 0, 10, 3.68, run_levels_normal ),
    TD( "xp.run.levels", "hard", 0, 0, 10, 4.6, run_levels_hard ),
    TD( "xp.run.hero", "normal", 0, 0, 100000, 9500, run_hero_normal ),
    TD( "xp.run.hero", "hard", 0, 0, 100000, 13300, run_hero_hard ),
    TD( "xp.kill.max", NULL, 0, 0.01, 5, 1.0, kill_max ),
    TD( "xp.cap.levels", NULL, 0, 0, 20, 0, cap_levels ),
    TD( "xp.cap.taper", NULL, 0, 0, 1, 0.8, cap_taper ),
    /* Dec 6, 2026: Hard's own cap, and what a Nightmare tier adds to
       experience and to that cap (dungeon.c dungeon_xp_factor).
       Dec 15, 2026: 0 = uncapped (default for Normal and Hard). */
    TD( "xp.cap.hard", NULL, 0, 0, 20, 0, cap_hard ),
    TD( "xp.nightmare", "per", 0, 0, 0.2, 0.03, nm_xp_per ),
    TD( "xp.nightmare", "cap", 0, 1, 3, 1.3, nm_xp_cap ),
    TI( "qp.below50", "per_level", 0, 0, 1000, 185, qp_per_level ),
    TD( "qp.below50", "remort", 0, 0, 2, 0.71, qp_remort ),
    TI( "qp.hero", "quest", 0, 0, 1000, 30, qp_quest ),
    TD( "qp.hero", "unit", 0, 0, 5, 0.3, qp_unit ),
    TD( "qp.hero", "normal", 0, 0, 3, 0.6, qp_normal ),
    TD( "qp.hero", "nightmare", 0, 0, 5, 1.25, qp_nm ),
    TD( "qp.hero", "tier", 0, 0, 1, 0.05, qp_nm_tier ),
    TI( "qp.hero", "daily_full", 0, 0, 100000, 1000, qp_daily_full ),
    TI( "qp.hero", "daily_half", 0, 0, 100000, 600, qp_daily_half ),
    TI( "timers", "start_cooldown", 0, 0, 1440, 20, start_cooldown ),
    TI( "timers", "limit_normal", 0, 1, 600, 240, limit_normal ),
    TI( "timers", "limit_hard", 0, 1, 600, 270, limit_hard ),
    TI( "timers", "collapse_boss", 0, 0, 120, 10, collapse_boss ),
    TI( "timers", "collapse_empty", 0, 0, 120, 5, collapse_empty ),
    TI( "band", "width", 0, 0, 59, 5, band_width ),
    TI( "band", "width_low", 0, 0, 59, 3, band_width_low ),
    TI( "band", "min_level", 0, 1, 59, 5, band_min_level ),
    TD( "gearscale", "hp", 0, 0, 2, 0.15, gs_hp ),
    TD( "gearscale", "dmg", 0, 0, 2, 0.10, gs_dmg ),
    TD( "gearscale", "floor", 0, 0, 1, 0, gs_floor ),
    TD( "gearscale", "cap", 0, 0, 1, 1, gs_cap ),
    TI( "loot.level_offset", "junk", 0, 0, 5, 0, level_offset[0] ),
    TI( "loot.level_offset", "common", 0, 0, 5, 0, level_offset[1] ),
    TI( "loot.level_offset", "magic", 0, 0, 5, 0, level_offset[2] ),
    TI( "loot.level_offset", "rare", 0, 0, 5, 0, level_offset[3] ),
    /* Phase 2a: party scaling's damage and its caps (new rows, so an
       overrides file written before them still lays over cleanly). */
    TD( "party.dmg", "trash", 0, 0, 3, 0, party_trash_dmg ),
    TD( "party.dmg", "boss", 0, 0, 3, 0.1, party_boss_dmg ),
    TD( "party.cap", "hp", 0, 1, 10, 3, party_cap_hp ),
    TD( "party.cap", "dmg", 0, 1, 10, 1.5, party_cap_dmg ),
    /* The boss's affixes: how many from which level, which, and what each
       does. */
    TI( "boss.affixes", "count", 0, 0, DAFFIX_N, 1, boss_affix_count[0] ),
    TI( "boss.affixes", "count", 1, 0, DAFFIX_N, 2, boss_affix_count[1] ),
    TI( "boss.affixes", "count", 2, 0, DAFFIX_N, 3, boss_affix_count[2] ),
    TI( "boss.affixes", "levels", 0, 1, 70, 1, boss_affix_level[0] ),
    TI( "boss.affixes", "levels", 1, 1, 70, 20, boss_affix_level[1] ),
    TI( "boss.affixes", "levels", 2, 1, 70, 40, boss_affix_level[2] ),
    TD( "boss.affix.weight", "strong", 0, 0, 1000, 1, affix_weight[DAFFIX_STRONG] ),
    TD( "boss.affix.weight", "stoneskin", 0, 0, 1000, 1, affix_weight[DAFFIX_STONESKIN] ),
    TD( "boss.affix.weight", "fire", 0, 0, 1000, 1, affix_weight[DAFFIX_FIRE] ),
    TD( "boss.affix.weight", "vampiric", 0, 0, 1000, 1, affix_weight[DAFFIX_VAMPIRIC] ),
    TD( "boss.affix.weight", "summoner", 0, 0, 1000, 1, affix_weight[DAFFIX_SUMMONER] ),
    TD( "boss.affix.weight", "frenzied", 0, 0, 1000, 1, affix_weight[DAFFIX_FRENZIED] ),
    TD( "affix.strong", "dmg", 0, 1, 3, 1.3, affix_strong_dmg ),
    TI( "affix.stoneskin", "ac", 0, 0, 20, 4, affix_stone_ac ),
    TI( "affix.stoneskin", "resist", 0, 0, 1, 1, affix_stone_resist ),
    TI( "affix.fire", "every", 0, 1, 20, 3, affix_fire_every ),
    TD( "affix.fire", "burst", 0, 0, 5, 0.5, affix_fire_burst ),
    TI( "affix.vampiric", "every", 0, 1, 20, 2, affix_vamp_every ),
    TD( "affix.vampiric", "drain", 0, 0, 5, 0.5, affix_vamp_drain ),
    TD( "affix.vampiric", "heal", 0, 0, 5, 1, affix_vamp_heal ),
    TI( "affix.summoner", "every", 0, 1, 20, 8, affix_summon_every ),
    TI( "affix.summoner", "max", 0, 0, 6, 2, affix_summon_max ),
    TD( "affix.summoner", "hp", 0, 0.05, 5, 0.35, affix_summon_hp ),
    TI( "affix.frenzied", "blows", 0, 0, 3, 1, affix_frenzy_blows ),
    TI( "affix.frenzied", "below", 0, 0, 100, 30, affix_frenzy_below ),
    /* Five more themes: the chance in a hundred that a floor holds a
       named unique, the most a run meets, and how many rounds of its fight
       between its signature's uses (a new row, as phase 2a's). */
    TI( "uniques", "chance", 0, 0, 100, 10, unique_chance ),
    TI( "uniques", "max", 0, 0, 5, 2, unique_max ),     /* 5: the most floors */
    TI( "uniques", "every", 0, 1, 20, 3, unique_every ),
    /* Dec 2026: a floor's shape (weights; one above 0, checked below),
       its secret rooms, the rare side passage to a vault level, and the
       floor modifiers with what each does. */
    TI( "layout.weight", "classic", 0, 0, 1000, 30, shape_weight[DSHAPE_CLASSIC] ),
    TI( "layout.weight", "winding", 0, 0, 1000, 14, shape_weight[DSHAPE_WINDING] ),
    TI( "layout.weight", "caverns", 0, 0, 1000, 14, shape_weight[DSHAPE_CAVERNS] ),
    TI( "layout.weight", "halls", 0, 0, 1000, 14, shape_weight[DSHAPE_HALLS] ),
    TI( "layout.weight", "wings", 0, 0, 1000, 14, shape_weight[DSHAPE_WINGS] ),
    TI( "layout.weight", "ring", 0, 0, 1000, 14, shape_weight[DSHAPE_RING] ),
    TI( "secret", "chance", 0, 0, 100, 45, secret_pct ),
    TI( "secret", "second", 0, 0, 100, 25, secret_second_pct ),
    TI( "secret", "cache", 0, 0, 100, 60, secret_cache_pct ),
    TI( "bonus", "chance", 0, 0, 100, 6, bonus_pct ),
    TI( "bonus", "rooms", 0, 4, DLAYOUT_BONUS_ROOMS, 5, bonus_rooms_min ),
    TI( "bonus", "rooms", 1, 4, DLAYOUT_BONUS_ROOMS, 9, bonus_rooms_max ),
    TD( "bonus", "foes", 0, 0, 2, 0.6, bonus_foes ),
    TI( "modifier", "normal", 0, 0, 100, 30, mod_pct_normal ),
    TI( "modifier", "hard", 0, 0, 100, 50, mod_pct_hard ),
    TI( "modifier.weight", "darkness", 0, 0, 1000, 1, mod_weight[DMOD_DARKNESS] ),
    TI( "modifier.weight", "bountiful", 0, 0, 1000, 1, mod_weight[DMOD_BOUNTIFUL] ),
    TI( "modifier.weight", "cursed", 0, 0, 1000, 1, mod_weight[DMOD_CURSED] ),
    TI( "modifier.weight", "frenzied", 0, 0, 1000, 1, mod_weight[DMOD_FRENZIED] ),
    TI( "modifier.weight", "haunted", 0, 0, 1000, 1, mod_weight[DMOD_HAUNTED] ),
    TI( "modifier.weight", "treasure", 0, 0, 1000, 1, mod_weight[DMOD_TREASURE] ),
    TI( "modifier.weight", "echoing", 0, 0, 1000, 1, mod_weight[DMOD_ECHOING] ),
    TD( "mod.bountiful", "foes", 0, 1, 2, 1.3, bountiful_foes ),
    TI( "mod.bountiful", "drop", 0, 0, 100, 40, bountiful_drop ),
    TD( "mod.cursed", "dmg", 0, 1, 2, 1.15, cursed_dmg ),
    TI( "mod.cursed", "regen", 0, 0, 1, 1, cursed_regen ),
    TI( "mod.cursed", "drop", 0, 0, 100, 30, cursed_drop ),
    TD( "mod.haunted", "foes", 0, 0, 1, 0.3, haunted_foes ),
    TI( "mod.treasure", "chests", 0, 1, 6, 2, treasure_min ),
    TI( "mod.treasure", "chests", 1, 1, 6, 3, treasure_max ),
    TI( "mod.echoing", "draw", 0, 0, 4, 2, echoing_draw ),
};

#undef TI
#undef TD

static void field_store( DUNGEON_TUNING *tu, const DTUNE_FIELD *f, double v )
{
    char *base = (char *) tu + f->off;

    if ( f->kind == 'i' )
    {
        int iv = (int) v;

        memcpy( base, &iv, sizeof(iv) );
    }
    else
        memcpy( base, &v, sizeof(v) );
}

void dtune_builtin( DUNGEON_TUNING *tu )
{
    size_t i;

    memset( tu, 0, sizeof(*tu) );
    for ( i = 0; i < sizeof(dtune_fields) / sizeof(dtune_fields[0]); i++ )
        field_store( tu, &dtune_fields[i], dtune_fields[i].def );
}

/* The word of a row a field names, or NULL. */
static const char *field_word( const DTUNE_ROW *r, const DTUNE_FIELD *f )
{
    int i;

    if ( f->field == NULL )
        return f->idx < r->ntok ? r->tok[f->idx] : NULL;
    for ( i = 0; i < r->ntok; i++ )
        if ( !strcmp( r->tok[i], f->field ) )
            return i + 1 + f->idx < r->ntok ? r->tok[i + 1 + f->idx] : NULL;
    return NULL;
}

/* ------------------------------------------------- wave B's loot rows */

/* Wave B's rows (dungeon_loot.c, dungeon_compare.c) are read where they
   are used, not into DUNGEON_TUNING; their numbers are checked here all
   the same, so TUNE SET or a reload cannot keep an infinity that a roll
   later casts to int, or a negative jeweler fee. Chances are percents
   (0-100), weights 0 or more, fees and kill counts 0 or more. */
typedef struct dtune_loot_field
{
    const char *row;
    const char *field;
    int         count;      /* values after the field's word */
    char        kind;       /* 'i' an integer, 'd' a number */
    double      min, max;
} DTUNE_LOOT_FIELD;

#define DT_WEIGHT_MAX  1000000.0
#define DT_QUALITIES(r, n, k, lo, hi) \
    { r, "junk", n, k, lo, hi }, { r, "common", n, k, lo, hi }, { r, "magic", n, k, lo, hi }, \
    { r, "rare", n, k, lo, hi }, { r, "epic", n, k, lo, hi }, { r, "legendary", n, k, lo, hi }

static const DTUNE_LOOT_FIELD dtune_loot_fields[] =
{
    { "loot.trash", "chance", 1, 'd', 0, 100 },
    DT_QUALITIES( "loot.trash", 1, 'd', 0, DT_WEIGHT_MAX ),
    { "loot.trash.extra", "consumable", 1, 'd', 0, 100 },
    { "loot.trash.extra", "coin", 1, 'd', 0, 100 },
    { "loot.trash.extra", "gem", 1, 'd', 0, 100 },
    { "loot.draught", "restore", 1, 'd', 0, 100 },
    DT_QUALITIES( "tier.mini", 1, 'd', 0, DT_WEIGHT_MAX ),
    { "tier.mini", "gem", 1, 'd', 0, 100 },
    { "tier.vault", "gem", 1, 'd', 0, 100 },
    DT_QUALITIES( "tier.boss", 1, 'd', 0, DT_WEIGHT_MAX ),
    { "tier.boss", "hard_epic", 1, 'd', 0, DT_WEIGHT_MAX },
    { "tier.boss", "hard_legendary", 1, 'd', 0, DT_WEIGHT_MAX },
    { "tier.boss", "gem", 1, 'd', 0, 100 },
    { "loot.hard", "drop", 1, 'd', 1, 5 },
    { "loot.hard", "rare", 1, 'd', 1, 10 },
    { "loot.hard", "epic", 1, 'd', 1, 10 },
    { "loot.hard", "legendary", 1, 'd', 1, 10 },
    { "loot.hard", "top", 1, 'd', 0, 0.9 },
    { "loot.hard", "extra", 1, 'd', 0, 100 },
    { "loot.hard", "tier_drop", 1, 'd', 0, 1 },
    { "loot.hard", "tier_top", 1, 'd', 0, 0.5 },
    { "loot.hard", "tier_extra", 1, 'd', 0, 50 },
    { "loot.hard", "tier_ceil", 1, 'd', 0, 5 },
    DT_QUALITIES( "ceiling", 2, 'd', 0, 110 ),
    { "gem.allowance", NULL, 1, 'd', 0, 100 },
    { "sockets", "weapon", 6, 'i', 0, DTUNE_SOCKETS_MAX },
    { "sockets", "body", 6, 'i', 0, DTUNE_SOCKETS_MAX },
    { "sockets", "other", 6, 'i', 0, DTUNE_SOCKETS_MAX },
    { "sockets", "jewel", 6, 'i', 0, DTUNE_SOCKETS_MAX },
    { "gems", "k", 10, 'i', 0, 100 },
    { "gems", "h", 10, 'i', 0, 1000 },
    { "gems", "minlevel", 10, 'i', 1, 59 },
    { "jeweler", "unsocket", 1, 'd', 0, 1000 },
    { "jeweler", "combine", 9, 'd', 0, 1000 },
    { "jeweler", "add_socket", 1, 'd', 0, 10000 },
    DT_QUALITIES( "cost.kills", 1, 'd', 0, 100 ),
    { "cost.kills", "gem", 1, 'd', 0, 100 },
    DT_QUALITIES( "aim.offclass", 1, 'd', 0, 100 ),
    { "aim.gem", "class", 1, 'd', 0, 100 },
    { "aim.gem", "any", 1, 'd', 0, 100 },
    { "aim.gem", "boss_class", 1, 'd', 0, 100 },
    { "aim.gem", "bound_salvage_class", 1, 'd', 0, 100 },
    { "weights.all", "armour", 1, 'd', 0, 100 },
    /* Phase 2b (jeweler.c): SALVAGE's gems and kills' worth of coin by
       quality, and the gem shop's price in kills' worth at the stone's
       level. The relationships are checked below (dtune_validate_2b). */
    DT_QUALITIES( "salvage", 2, 'd', 0, 1000 ),
    { "salvage", "legendary_up", 1, 'i', 0, DTUNE_SALVAGE_GEMS_MAX },
    { "gem.shop", "chipped", 1, 'd', 0, 10000 },
    { "gem.shop", "flawed", 1, 'd', 0, 10000 },
};

#undef DT_QUALITIES

/* A finite number, the whole word (strtod's "inf", "nan" and an overflow
   to HUGE_VAL are not). */
static bool dtune_finite_word( const char *word, double *out )
{
    char *end;
    double v;

    if ( word == NULL || *word == '\0' )
        return false;
    v = strtod( word, &end );
    if ( end == word || *end != '\0' || !isfinite( v ) )
        return false;
    *out = v;
    return true;
}

static bool dtune_loot_number( const char *row, const char *field, const char *word,
                               char kind, double min, double max, double *out,
                               char *err, size_t errsz )
{
    if ( !dtune_finite_word( word, out ) )
    {
        snprintf( err, errsz, "%s %s: \"%s\" is not a finite number", row,
                  field != NULL ? field : "", word != NULL ? word : "" );
        return false;
    }
    if ( kind == 'i' && *out != floor( *out ) )
    {
        snprintf( err, errsz, "%s %s: %s is not a whole number", row,
                  field != NULL ? field : "", word );
        return false;
    }
    if ( *out < min || *out > max )
    {
        snprintf( err, errsz, "%s %s: %s is outside %g to %g", row,
                  field != NULL ? field : "", word, min, max );
        return false;
    }
    return true;
}

/* A row of "<name> <number>" pairs (weights.<class>, aim.base.<class>,
   and aim.gem.<class> up to its "boss"; after it, stone names each with
   an optional weight). */
static bool dtune_loot_pairs( const DTUNE_ROW *r, double max, bool boss_tail, char *err,
                              size_t errsz )
{
    int i = 0;
    double v;

    if ( r->ntok == 0 )
    {
        snprintf( err, errsz, "%s has no values", r->key );
        return false;
    }
    while ( i < r->ntok )
    {
        const char *name = r->tok[i];

        if ( dtune_finite_word( name, &v ) || is_number_token( name ) )
        {
            snprintf( err, errsz, "%s: a number (%s) where a name belongs", r->key, name );
            return false;
        }
        if ( boss_tail && !strcmp( name, "boss" ) )
        {
            for ( i++; i < r->ntok; i++ )
            {
                if ( !isalpha( (unsigned char) r->tok[i][0] )
                &&   !dtune_loot_number( r->key, "boss", r->tok[i], 'd', 0, max, &v, err, errsz ) )
                    return false;
            }
            return true;
        }
        if ( i + 1 >= r->ntok )
        {
            snprintf( err, errsz, "%s %s has no value", r->key, name );
            return false;
        }
        if ( !dtune_loot_number( r->key, name, r->tok[i + 1], 'd', 0, max, &v, err, errsz ) )
            return false;
        i += 2;
    }
    return true;
}

/* One number of a row already range-checked: the `which`th value after
   the word `field`. */
static double dtune_loot_value( const DTUNE_TABLE *t, const char *row, const char *field,
                                int which )
{
    const DTUNE_ROW *r = dtune_find( t, row );
    double v = 0.0;
    int k;

    if ( r != NULL )
        for ( k = 0; k + 1 + which < r->ntok; k++ )
            if ( !strcmp( r->tok[k], field ) )
                return dtune_finite_word( r->tok[k + 1 + which], &v ) ? v : 0.0;
    return v;
}

/* Phase 2b's relationships (jeweler.c): COMBINE's fees never fall from
   one grade to the next (design, section 5: "fees rise with grade");
   SALVAGE gives whole gems, at most DTUNE_SALVAGE_GEMS_MAX, and the
   legendary's grade-higher ones are among its own; the gem shop never
   sells a stone for less than its worth (cost.kills gem a grade), so
   buying and selling back can never make coin. */
static bool dtune_validate_2b( const DTUNE_TABLE *t, char *err, size_t errsz )
{
    static const char *const quality[6] =
        { "junk", "common", "magic", "rare", "epic", "legendary" };
    double worth = dtune_loot_value( t, "cost.kills", "gem", 0 ), v;
    int k;

    for ( k = 1; k < 9; k++ )
        if ( dtune_loot_value( t, "jeweler", "combine", k )
           < dtune_loot_value( t, "jeweler", "combine", k - 1 ) )
        {
            snprintf( err, errsz, "jeweler combine: a grade's fee is below the one before it" );
            return false;
        }
    for ( k = 0; k < 6; k++ )
    {
        v = dtune_loot_value( t, "salvage", quality[k], 0 );
        if ( v != floor( v ) || v > DTUNE_SALVAGE_GEMS_MAX )
        {
            snprintf( err, errsz, "salvage %s: gems must be a whole number, 0 to %d",
                      quality[k], DTUNE_SALVAGE_GEMS_MAX );
            return false;
        }
    }
    if ( dtune_loot_value( t, "salvage", "legendary_up", 0 )
       > dtune_loot_value( t, "salvage", "legendary", 0 ) )
    {
        snprintf( err, errsz, "salvage legendary_up: more than the legendary's own gems" );
        return false;
    }
    if ( dtune_loot_value( t, "gem.shop", "chipped", 0 ) < worth
    ||   dtune_loot_value( t, "gem.shop", "flawed", 0 ) < 2 * worth )
    {
        snprintf( err, errsz, "gem.shop: a stone priced below its worth (cost.kills gem, a "
                  "grade)" );
        return false;
    }
    return true;
}

static bool dtune_validate_loot( const DTUNE_TABLE *t, char *err, size_t errsz )
{
    double ceil_lo[6] = { 0 }, ceil_hi[6] = { 0 }, minlevel[10] = { 0 };
    size_t i;
    int k, q = 0;
    const DTUNE_ROW *r;

    for ( i = 0; i < sizeof(dtune_loot_fields) / sizeof(dtune_loot_fields[0]); i++ )
    {
        const DTUNE_LOOT_FIELD *f = &dtune_loot_fields[i];
        int at = -1;

        if ( ( r = dtune_find( t, f->row ) ) == NULL )
        {
            snprintf( err, errsz, "%s is missing", f->row );
            return false;
        }
        if ( f->field == NULL )
            at = 0;
        else
            for ( k = 0; k < r->ntok; k++ )
                if ( !strcmp( r->tok[k], f->field ) )
                {
                    at = k + 1;
                    break;
                }
        if ( at < 0 )
        {
            snprintf( err, errsz, "%s %s is missing", f->row, f->field );
            return false;
        }
        for ( k = 0; k < f->count; k++ )
        {
            double v;

            if ( at + k >= r->ntok )
            {
                snprintf( err, errsz, "%s %s takes %d value%s", f->row,
                          f->field != NULL ? f->field : "", f->count, f->count == 1 ? "" : "s" );
                return false;
            }
            if ( !dtune_loot_number( f->row, f->field, r->tok[at + k], f->kind, f->min, f->max,
                                     &v, err, errsz ) )
                return false;
            if ( !strcmp( f->row, "ceiling" ) )
            {
                if ( k == 0 )
                    ceil_lo[q] = v;
                else
                    ceil_hi[q++] = v;
            }
            else if ( !strcmp( f->row, "gems" ) && !strcmp( f->field, "minlevel" ) )
                minlevel[k] = v;
        }
    }
    /* The relationships: a quality's share runs low to high (and its top
       at least 1: dl_share's floor); stones come in by level. */
    for ( q = 0; q < 6; q++ )
        if ( ceil_lo[q] > ceil_hi[q] || ceil_hi[q] < 1 )
        {
            snprintf( err, errsz, "ceiling: a quality's least is above its most (or its most "
                      "below 1)" );
            return false;
        }
    for ( k = 1; k < 10; k++ )
        if ( minlevel[k] < minlevel[k - 1] )
        {
            snprintf( err, errsz, "gems minlevel: the grades' levels must not go down" );
            return false;
        }
    /* weights.all's weapon_dice is "<n>x_damroll" (or a bare number). */
    if ( ( r = dtune_find( t, "weights.all" ) ) != NULL )
        for ( k = 0; k + 1 < r->ntok; k++ )
            if ( !strcmp( r->tok[k], "weapon_dice" ) )
            {
                char word[DTUNE_TOKEN];
                size_t len = strlen( r->tok[k + 1] );
                double v;

                memcpy( word, r->tok[k + 1], len + 1 );
                if ( len > 9 && !strcmp( word + len - 9, "x_damroll" ) )
                    word[len - 9] = '\0';
                if ( !dtune_loot_number( "weights.all", "weapon_dice", word, 'd', 0, 100, &v,
                                         err, errsz ) )
                    return false;
            }
    /* The rows by class: every value a weight. */
    for ( k = 0; k < t->nrows; k++ )
    {
        const char *key = t->row[k].key;

        if ( !strncmp( key, "weights.", 8 ) && strcmp( key, "weights.all" ) )
        {
            if ( !dtune_loot_pairs( &t->row[k], 100, false, err, errsz ) )
                return false;
        }
        else if ( !strncmp( key, "aim.base.", 9 ) )
        {
            if ( !dtune_loot_pairs( &t->row[k], DT_WEIGHT_MAX, false, err, errsz ) )
                return false;
        }
        else if ( !strncmp( key, "aim.gem.", 8 ) )
        {
            if ( !dtune_loot_pairs( &t->row[k], DT_WEIGHT_MAX, true, err, errsz ) )
                return false;
        }
    }
    return dtune_validate_2b( t, err, errsz );
}

#undef DT_WEIGHT_MAX

/* Phase 2a: the themes row, "<key> <weight>" pairs: a key a theme file
   may have (dtheme_key_ok), a weight from 0 to 1000, and at least one
   above 0. A theme the row does not name is never chosen. */
static bool dtune_validate_themes( const DTUNE_TABLE *t, char *err, size_t errsz )
{
    const DTUNE_ROW *r = dtune_find( t, "themes" );
    double v, total = 0.0;
    int i;

    if ( r == NULL )
    {
        snprintf( err, errsz, "themes is missing" );
        return false;
    }
    if ( r->ntok == 0 || r->ntok % 2 != 0 )
    {
        snprintf( err, errsz, "themes: a name and a weight for each theme" );
        return false;
    }
    for ( i = 0; i < r->ntok; i += 2 )
    {
        if ( !dtheme_key_ok( r->tok[i] ) )
        {
            snprintf( err, errsz, "themes: \"%s\" is not a theme's name", r->tok[i] );
            return false;
        }
        if ( !dtune_loot_number( "themes", r->tok[i], r->tok[i + 1], 'd', 0, 1000, &v, err,
                                 errsz ) )
            return false;
        total += v;
    }
    if ( total <= 0.0 )
    {
        snprintf( err, errsz, "themes: every weight is 0, so no theme could be chosen" );
        return false;
    }
    return true;
}

bool dtune_validate( const DTUNE_TABLE *t, DUNGEON_TUNING *tu, char *err, size_t errsz )
{
    DUNGEON_TUNING v;
    size_t i;

    dtune_builtin( &v );
    for ( i = 0; i < sizeof(dtune_fields) / sizeof(dtune_fields[0]); i++ )
    {
        const DTUNE_FIELD *f = &dtune_fields[i];
        const DTUNE_ROW *r = dtune_find( t, f->row );
        const char *word;
        char *end;
        double num;

        if ( r == NULL )
        {
            snprintf( err, errsz, "%s is missing", f->row );
            return false;
        }
        if ( ( word = field_word( r, f ) ) == NULL )
        {
            snprintf( err, errsz, "%s %s is missing", f->row,
                      f->field != NULL ? f->field : "(a value)" );
            return false;
        }
        num = strtod( word, &end );
        /* Finite only: "inf", "nan" and an overflow such as 1e999 are not
           numbers a run may keep (phase 2a; wave B's rows did this). */
        if ( end == word || *end != '\0' || !isfinite( num ) )
        {
            snprintf( err, errsz, "%s %s: \"%s\" is not a number", f->row,
                      f->field != NULL ? f->field : "", word );
            return false;
        }
        if ( f->kind == 'i' && num != floor( num ) )
        {
            snprintf( err, errsz, "%s %s: %s is not a whole number", f->row,
                      f->field != NULL ? f->field : "", word );
            return false;
        }
        if ( num < f->min || num > f->max )
        {
            snprintf( err, errsz, "%s %s: %s is outside %g to %g", f->row,
                      f->field != NULL ? f->field : "", word, f->min, f->max );
            return false;
        }
        field_store( &v, f, num );
    }
    if ( v.rooms_min > v.rooms_max )
    {
        snprintf( err, errsz, "rooms: the least is more than the most" );
        return false;
    }
    if ( v.vaults_min > v.vaults_max || v.traps_min > v.traps_max )
    {
        snprintf( err, errsz, "features: a least is more than its most" );
        return false;
    }
    if ( v.trash_levels_lo > v.trash_levels_hi )
    {
        snprintf( err, errsz, "trash levels: the lower is above the upper" );
        return false;
    }
    if ( v.boss_affix_level[0] > v.boss_affix_level[1]
    ||   v.boss_affix_level[1] > v.boss_affix_level[2]
    ||   v.boss_affix_count[0] > v.boss_affix_count[1]
    ||   v.boss_affix_count[1] > v.boss_affix_count[2] )
    {
        snprintf( err, errsz, "boss.affixes: the levels and counts must not go down" );
        return false;
    }
    {
        /* Dec 2026: a shape must be possible, and a modifier when one may
           roll; ranges in order. */
        int k, shapes = 0, mods = 0;

        for ( k = 0; k < DSHAPE_N; k++ )
            shapes += v.shape_weight[k];
        for ( k = DMOD_NONE + 1; k < DMOD_N; k++ )
            mods += v.mod_weight[k];
        if ( shapes <= 0 )
        {
            snprintf( err, errsz, "layout.weight: every weight is 0, so no shape could be chosen" );
            return false;
        }
        if ( mods <= 0 && ( v.mod_pct_normal > 0 || v.mod_pct_hard > 0 ) )
        {
            snprintf( err, errsz, "modifier.weight: every weight is 0, so no modifier could be "
                      "chosen (set modifier normal 0 hard 0 for none)" );
            return false;
        }
        if ( v.bonus_rooms_min > v.bonus_rooms_max )
        {
            snprintf( err, errsz, "bonus rooms: the least is more than the most" );
            return false;
        }
        if ( v.treasure_min > v.treasure_max )
        {
            snprintf( err, errsz, "mod.treasure chests: the least is more than the most" );
            return false;
        }
    }
    if ( !dtune_validate_loot( t, err, errsz ) || !dtune_validate_themes( t, err, errsz ) )
        return false;
    if ( !dtier_validate( t, err, errsz ) )    /* Nightmare tiers (dungeon_tiers_rules.c) */
        return false;
    if ( tu != NULL )
        *tu = v;
    if ( err != NULL && errsz > 0 )
        err[0] = '\0';
    return true;
}

void dtune_row_text( const DTUNE_ROW *r, char *buf, size_t size )
{
    size_t at = 0;
    int i;
    const char *s;

    if ( size == 0 )
        return;
    /* Word by word, whole words only: a line is never cut mid-word. */
    for ( i = -1; i < r->ntok; i++ )
    {
        const char *word = i < 0 ? r->key : r->tok[i];
        size_t len = strlen( word ) + ( i < 0 ? 0 : 1 );

        if ( at + len + 1 > size )
            break;
        if ( i >= 0 )
            buf[at++] = ' ';
        for ( s = word; *s != '\0'; s++ )
            buf[at++] = *s;
    }
    buf[at] = '\0';
}

uint32_t dtune_hash( const DTUNE_TABLE *t )
{
    uint32_t h = 2166136261u;
    char line[DTUNE_TOKEN * ( DTUNE_MAX_TOKENS + 2 )];
    int i;
    const char *s;

    for ( i = 0; i < t->nrows; i++ )
    {
        dtune_row_text( &t->row[i], line, sizeof(line) );
        for ( s = line; *s != '\0'; s++ )
        {
            h ^= (unsigned char) *s;
            h *= 16777619u;
        }
        h ^= '\n';
        h *= 16777619u;
    }
    return h;
}

bool dtune_set( DTUNE_TABLE *t, const char *key, const char *args, char *err,
                size_t errsz )
{
    static char words[DTUNE_MAX_TOKENS + 1][DTUNE_TOKEN];
    DTUNE_ROW *r = dtune_find_mut( t, key );
    int n, i, at = -1;

    if ( r == NULL )
    {
        snprintf( err, errsz, "there is no key %s", key );
        return false;
    }
    n = split_words( args, words, DTUNE_MAX_TOKENS + 1 );
    if ( n <= 0 )
    {
        snprintf( err, errsz, n == 0 ? "give a value" : "those values cannot be read" );
        return false;
    }
    if ( !is_number_token( words[0] ) )
        for ( i = 0; i < r->ntok; i++ )
            if ( !strcmp( r->tok[i], words[0] ) )
            {
                at = i;
                break;
            }
    if ( at >= 0 )
    {
        int count = 0;

        for ( i = at + 1; i < r->ntok && is_number_token( r->tok[i] ); i++ )
            count++;
        if ( count == 0 && at + 1 < r->ntok )
            count = 1;
        if ( n - 1 != count )
        {
            snprintf( err, errsz, "%s %s takes %d value%s", key, words[0], count,
                      count == 1 ? "" : "s" );
            return false;
        }
        for ( i = 0; i < count; i++ )
            memcpy( r->tok[at + 1 + i], words[1 + i], sizeof(r->tok[0]) );
        return true;
    }
    if ( n > DTUNE_MAX_TOKENS )
    {
        snprintf( err, errsz, "too many values" );
        return false;
    }
    r->ntok = n;
    for ( i = 0; i < n; i++ )
        memcpy( r->tok[i], words[i], sizeof(r->tok[0]) );
    return true;
}

bool dtune_remove( DTUNE_TABLE *t, const char *key )
{
    int i;

    for ( i = 0; i < t->nrows; i++ )
        if ( !strcmp( t->row[i].key, key ) )
        {
            if ( i + 1 < t->nrows )
                memmove( &t->row[i], &t->row[i + 1],
                         (size_t) ( t->nrows - i - 1 ) * sizeof(t->row[0]) );
            t->nrows--;
            return true;
        }
    return false;
}

bool dtune_put( DTUNE_TABLE *t, const DTUNE_ROW *r )
{
    DTUNE_ROW *have = dtune_find_mut( t, r->key );

    if ( have != NULL )
    {
        memcpy( have, r, sizeof(*have) );
        return true;
    }
    if ( t->nrows >= DTUNE_MAX_ROWS )
        return false;
    memcpy( &t->row[t->nrows++], r, sizeof(*r) );
    return true;
}

/* ======================================== phase 2a: party and bosses */

void dscale_enemy( const DUNGEON_TUNING *tu, int role, int party, double gear, bool hard,
                   double *hp, double *dmg )
{
    bool boss = role == DROLE_MINI || role == DROLE_BOSS;
    double extra, h, d;

    if ( party < 1 )
        party = 1;
    if ( party > 4 )
        party = 4;
    if ( !( gear >= 0.0 ) )     /* nan too */
        gear = 0.0;
    if ( gear > 1.0 )
        gear = 1.0;
    extra = (double) ( party - 1 );
    /* Party scaling, each held under its cap... */
    h = 1.0 + ( boss ? tu->party_boss_hp : tu->party_trash_hp ) * extra;
    d = 1.0 + ( boss ? tu->party_boss_dmg : tu->party_trash_dmg ) * extra;
    if ( h > tu->party_cap_hp )
        h = tu->party_cap_hp;
    if ( d > tu->party_cap_dmg )
        d = tu->party_cap_dmg;
    /* ...then the party's gear, then Hard mode, on top (section 2). */
    h *= 1.0 + tu->gs_hp * gear;
    d *= 1.0 + tu->gs_dmg * gear;
    if ( hard )
        h *= party == 1 && tu->hard_hp > DSCALE_HARD_SOLO_HP ? DSCALE_HARD_SOLO_HP : tu->hard_hp;
    if ( hp != NULL )
        *hp = h;
    if ( dmg != NULL )
        *dmg = d;
}

double dscale_level_taper( int level, int role )
{
    double low = role == DROLE_MINI || role == DROLE_BOSS ? DSCALE_TAPER_BIG : DSCALE_TAPER_TRASH;

    if ( level <= DSCALE_TAPER_FROM )
        return 1.0;
    if ( level >= DSCALE_TAPER_TO )
        return low;
    return 1.0 + ( low - 1.0 ) * (double) ( level - DSCALE_TAPER_FROM )
                               / (double) ( DSCALE_TAPER_TO - DSCALE_TAPER_FROM );
}

static const char *const daffix_keys[DAFFIX_N] =
    { "strong", "stoneskin", "fire", "vampiric", "summoner", "frenzied" };
static const char *const daffix_names[DAFFIX_N] =
    { "Extra Strong", "Stoneskin", "Fire Enchanted", "Vampiric", "Summoner", "Frenzied" };

const char *daffix_key( int affix )
{
    return affix >= 0 && affix < DAFFIX_N ? daffix_keys[affix] : "?";
}

const char *daffix_name( int affix )
{
    return affix >= 0 && affix < DAFFIX_N ? daffix_names[affix] : "?";
}

int dboss_affix_count( const DUNGEON_TUNING *tu, int level )
{
    int i, n = 0;

    for ( i = 0; i < 3; i++ )
        if ( level >= tu->boss_affix_level[i] )
            n = tu->boss_affix_count[i];
    return n < 0 ? 0 : n > DAFFIX_N ? DAFFIX_N : n;
}

int dboss_affix_roll( const DUNGEON_TUNING *tu, uint32_t seed, int level, int out[DAFFIX_N] )
{
    double w[DAFFIX_N];
    int want = dboss_affix_count( tu, level ), got = 0, i;
    DRNG r;

    drng_seed( &r, seed, DRNG_BOSS, (uint32_t) ( level < 0 ? 0 : level ) );
    for ( i = 0; i < DAFFIX_N; i++ )
        w[i] = tu->affix_weight[i] > 0.0 && isfinite( tu->affix_weight[i] )
             ? tu->affix_weight[i] : 0.0;
    while ( got < want )
    {
        double total = 0.0, x;

        for ( i = 0; i < DAFFIX_N; i++ )
            total += w[i];
        if ( total <= 0.0 )
            break;
        x = drng_next( &r ) / 4294967296.0 * total;
        for ( i = 0; i < DAFFIX_N; i++ )
        {
            if ( w[i] <= 0.0 )
                continue;
            if ( x < w[i] )
                break;
            x -= w[i];
        }
        if ( i >= DAFFIX_N )                /* rounding past the end */
            for ( i = DAFFIX_N - 1; i > 0 && w[i] <= 0.0; i-- )
                ;
        out[got++] = i;
        w[i] = 0.0;                         /* each affix once */
    }
    return got;
}

/* ============================================================ themes */

static char *dtheme_dup( const char *s )
{
    size_t len = strlen( s );
    char *d = malloc( len + 1 );

    if ( d != NULL )
        memcpy( d, s, len + 1 );
    return d;
}

static bool dtheme_add( DTHEME_LIST *l, const char *s, bool lower )
{
    char *d;

    if ( l->n >= DTHEME_WORDS )
        return true;            /* a long list keeps its first entries */
    if ( ( d = dtheme_dup( s ) ) == NULL )
        return false;
    if ( lower )
    {
        char *c;

        for ( c = d; *c != '\0'; c++ )
            *c = (char) tolower( (unsigned char) *c );
    }
    l->s[l->n++] = d;
    return true;
}

static void dtheme_list_free( DTHEME_LIST *l )
{
    int i;

    for ( i = 0; i < l->n; i++ )
        free( l->s[i] );
    l->n = 0;
}

void dtheme_free( DTHEME_TEXT *t )
{
    int i;

    dtheme_list_free( &t->names );
    dtheme_list_free( &t->open );
    dtheme_list_free( &t->detail );
    dtheme_list_free( &t->races );
    dtheme_list_free( &t->kinds );
    dtheme_list_free( &t->nots );
    dtheme_list_free( &t->bossname );
    dtheme_list_free( &t->epithet );
    dtheme_list_free( &t->pose );
    dtheme_list_free( &t->bosses );
    dtheme_list_free( &t->uniques );
    for ( i = 0; i < DTHEME_KINDS; i++ )
    {
        free( t->title[i] );
        free( t->text[i] );
        t->title[i] = t->text[i] = NULL;
    }
}

static int dtheme_feature_kind( const char *word )
{
    static const struct { const char *name; int kind; } kinds[] =
    {
        { "entry", DFEAT_ENTRY }, { "stairs", DFEAT_STAIRS }, { "guard", DFEAT_GUARD },
        { "boss", DTHEME_BOSS }, { "vault", DFEAT_VAULT }, { "shrine", DFEAT_SHRINE },
        { "trap", DFEAT_TRAP },
    };
    size_t i;

    for ( i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++ )
        if ( !strcmp( word, kinds[i].name ) )
            return kinds[i].kind;
    return -1;
}

bool dtheme_parse( DTHEME_TEXT *t, const char *text, char *err, size_t errsz )
{
    static const struct { const char *name; size_t at; bool words; } sections[] =
    {
        { "#NAMES", offsetof(DTHEME_TEXT, names), false },
        { "#OPEN", offsetof(DTHEME_TEXT, open), false },
        { "#DETAIL", offsetof(DTHEME_TEXT, detail), false },
        { "#RACES", offsetof(DTHEME_TEXT, races), true },
        { "#KINDS", offsetof(DTHEME_TEXT, kinds), true },
        { "#NOT", offsetof(DTHEME_TEXT, nots), true },
        { "#BOSSNAME", offsetof(DTHEME_TEXT, bossname), false },
        { "#EPITHET", offsetof(DTHEME_TEXT, epithet), false },
        { "#POSE", offsetof(DTHEME_TEXT, pose), false },
        { "#BOSSES", offsetof(DTHEME_TEXT, bosses), false },
        { "#UNIQUES", offsetof(DTHEME_TEXT, uniques), false },
    };
    const char *line = text;
    DTHEME_LIST *into = NULL;
    bool words = false, features = false, ok = true;
    int lineno = 0, k;

    memset( t, 0, sizeof(*t) );
    while ( ok && line != NULL && *line != '\0' )
    {
        const char *next = strchr( line, '\n' );
        size_t len = next != NULL ? (size_t) ( next - line ) : strlen( line );
        char buf[512];

        lineno++;
        if ( len >= sizeof(buf) )
        {
            snprintf( err, errsz, "line %d is too long", lineno );
            ok = false;
            break;
        }
        memcpy( buf, line, len );
        buf[len] = '\0';
        line = next != NULL ? next + 1 : NULL;
        while ( len > 0 && ( buf[len - 1] == '\r' || buf[len - 1] == ' ' ) )
            buf[--len] = '\0';
        if ( len == 0 || ( buf[0] == '#' && buf[1] == ' ' ) )
            continue;
        if ( buf[0] == '#' )
        {
            size_t i;

            into = NULL;
            features = !strcmp( buf, "#FEATURES" );
            for ( i = 0; i < sizeof(sections) / sizeof(sections[0]); i++ )
                if ( !strcmp( buf, sections[i].name ) )
                {
                    into = (DTHEME_LIST *) ( (char *) t + sections[i].at );
                    words = sections[i].words;
                }
            continue;
        }
        if ( features )
        {
            char *bar1 = strchr( buf, '|' ), *bar2;

            if ( bar1 == NULL || ( bar2 = strchr( bar1 + 1, '|' ) ) == NULL )
            {
                snprintf( err, errsz, "line %d: a feature is kind|title|sentence", lineno );
                ok = false;
                break;
            }
            *bar1++ = '\0';
            *bar2++ = '\0';
            if ( ( k = dtheme_feature_kind( buf ) ) < 0 )
            {
                snprintf( err, errsz, "line %d: no feature is called %s", lineno, buf );
                ok = false;
                break;
            }
            if ( t->title[k] == NULL )
            {
                t->title[k] = dtheme_dup( bar1 );
                t->text[k] = dtheme_dup( bar2 );
                if ( t->title[k] == NULL || t->text[k] == NULL )
                {
                    snprintf( err, errsz, "out of memory" );
                    ok = false;
                }
            }
            continue;
        }
        if ( into == NULL )
            continue;
        if ( words )
        {
            char *w = buf;

            for ( ;; )
            {
                char *end;

                while ( *w == ' ' || *w == '\t' )
                    w++;
                if ( *w == '\0' )
                    break;
                for ( end = w; *end != '\0' && *end != ' ' && *end != '\t'; end++ )
                    ;
                if ( *end != '\0' )
                    *end++ = '\0';
                if ( !dtheme_add( into, w, true ) )
                {
                    snprintf( err, errsz, "out of memory" );
                    ok = false;
                    break;
                }
                w = end;
            }
        }
        else if ( !dtheme_add( into, buf, false ) )
        {
            snprintf( err, errsz, "out of memory" );
            ok = false;
        }
    }
    if ( ok )
    {
        static const struct { const char *name; size_t at; } needed[] =
        {
            { "#NAMES", offsetof(DTHEME_TEXT, names) }, { "#OPEN", offsetof(DTHEME_TEXT, open) },
            { "#DETAIL", offsetof(DTHEME_TEXT, detail) }, { "#RACES", offsetof(DTHEME_TEXT, races) },
        };
        static const char *const kind_names[DTHEME_KINDS] =
            { "", "entry", "stairs", "vault", "shrine", "trap", "guard", "boss" };
        size_t i;

        for ( i = 0; ok && i < sizeof(needed) / sizeof(needed[0]); i++ )
            if ( ( (const DTHEME_LIST *) ( (const char *) t + needed[i].at ) )->n == 0 )
            {
                snprintf( err, errsz, "%s has nothing in it", needed[i].name );
                ok = false;
            }
        for ( k = 1; ok && k < DTHEME_KINDS; k++ )
            if ( t->title[k] == NULL )
            {
                snprintf( err, errsz, "#FEATURES has no %s", kind_names[k] );
                ok = false;
            }
        /* Five more themes: a boss from #BOSSES, or from #BOSSNAME and
           #EPITHET as phase 2a's files had it; every line of both new
           sections whole. */
        if ( ok && t->bosses.n == 0 && ( t->bossname.n == 0 || t->epithet.n == 0 ) )
        {
            snprintf( err, errsz, "#BOSSES has nothing in it" );
            ok = false;
        }
        for ( i = 0; ok && i < (size_t) t->bosses.n; i++ )
        {
            char name[DTHEME_BOSS_NAME], flavour[DTHEME_FLAVOUR];

            if ( !dtheme_boss_split( t->bosses.s[i], name, sizeof(name), flavour,
                                     sizeof(flavour) ) )
            {
                snprintf( err, errsz, "#BOSSES: \"%.60s\" is not name|epithet|flavour, "
                          "the name and epithet under %d letters together, the flavour a "
                          "sentence", t->bosses.s[i], DTHEME_BOSS_NAME - 1 );
                ok = false;
            }
        }
        for ( i = 0; ok && i < (size_t) t->uniques.n; i++ )
        {
            DUNIQUE u;
            char why[160];

            if ( !dunique_split( t->uniques.s[i], &u, why, sizeof(why) ) )
            {
                snprintf( err, errsz, "#UNIQUES: \"%.40s\": %s", t->uniques.s[i], why );
                ok = false;
            }
        }
    }
    if ( !ok )
    {
        dtheme_free( t );
        return false;
    }
    if ( err != NULL && errsz > 0 )
        err[0] = '\0';
    return true;
}

void dtheme_room( const DTHEME_TEXT *t, int feature, bool last, DRNG *r, const char **title,
                  char *text, size_t size )
{
    int kind = last && feature == DFEAT_STAIRS ? DTHEME_BOSS : feature, a, b;

    /* A secret room reads as the theme's vault or shrine (Dec 2026). */
    if ( feature == DFEAT_CACHE )
        kind = DFEAT_VAULT;
    else if ( feature == DFEAT_HIDDEN_SHRINE )
        kind = DFEAT_SHRINE;
    if ( kind < 0 || kind >= DTHEME_KINDS )
        kind = DFEAT_NONE;
    /* Two sentences of detail (one when there is only one), then the
       feature's own: the same draws, in the same order, as wave A's. */
    a = drng_range( r, 0, t->detail.n - 1 );
    b = t->detail.n > 1 ? drng_range( r, 0, t->detail.n - 2 ) : a;
    if ( b >= a && t->detail.n > 1 )
        b++;
    *title = kind != DFEAT_NONE && t->title[kind] != NULL
           ? t->title[kind] : t->open.s[drng_range( r, 0, t->open.n - 1 )];
    snprintf( text, size, "%s %s %s", t->detail.s[a], a != b ? t->detail.s[b] : "",
              kind != DFEAT_NONE && t->text[kind] != NULL ? t->text[kind] : "" );
}

static bool dtheme_word_in( const DTHEME_LIST *l, const char *word )
{
    int i;

    for ( i = 0; i < l->n; i++ )
        if ( !strcmp( l->s[i], word ) )
            return true;
    return false;
}

bool dtheme_look_fits( const DTHEME_TEXT *t, const char *short_descr )
{
    const char *s = short_descr;
    bool kind = t->kinds.n == 0;

    if ( short_descr == NULL || strstr( short_descr, " of " ) != NULL )
        return false;
    while ( *s != '\0' )
    {
        char word[64];
        size_t len = 0;

        while ( *s != '\0' && !isalpha( (unsigned char) *s ) )
            s++;
        while ( isalpha( (unsigned char) *s ) )
        {
            if ( len + 1 < sizeof(word) )
                word[len++] = (char) tolower( (unsigned char) *s );
            s++;
        }
        word[len] = '\0';
        if ( len == 0 )
            continue;
        if ( dtheme_word_in( &t->nots, word ) )
            return false;
        if ( !kind && dtheme_word_in( &t->kinds, word ) )
            kind = true;
    }
    return kind;
}

bool dtheme_key_ok( const char *key )
{
    size_t i;

    if ( key == NULL || key[0] == '\0' || strlen( key ) >= DTHEME_KEY )
        return false;
    for ( i = 0; key[i] != '\0'; i++ )
        if ( key[i] < 'a' || key[i] > 'z' )
            return false;
    return true;
}

int dtheme_pick( const DTUNE_TABLE *t, uint32_t seed, const char *const keys[], int nkeys )
{
    const DTUNE_ROW *r = t != NULL ? dtune_find( t, "themes" ) : NULL;
    double w[64], total = 0.0, x;
    int i, j;
    DRNG rng;

    if ( r == NULL || nkeys <= 0 )
        return -1;
    if ( nkeys > 64 )
        nkeys = 64;
    for ( i = 0; i < nkeys; i++ )
    {
        w[i] = 0.0;
        for ( j = 0; j + 1 < r->ntok; j += 2 )
            if ( !strcmp( r->tok[j], keys[i] ) )
            {
                char *end;
                double v = strtod( r->tok[j + 1], &end );

                if ( *end == '\0' && isfinite( v ) && v > 0.0 )
                    w[i] = v;
                break;
            }
        total += w[i];
    }
    if ( total <= 0.0 )
        return -1;
    drng_seed( &rng, seed, DRNG_THEME, 0 );
    x = drng_next( &rng ) / 4294967296.0 * total;
    for ( i = 0; i < nkeys; i++ )
    {
        if ( w[i] > 0.0 && x < w[i] )
            return i;
        x -= w[i];
    }
    for ( i = nkeys - 1; i >= 0; i-- )     /* rounding past the end */
        if ( w[i] > 0.0 )
            return i;
    return -1;
}

/* ============================ five more themes: bosses and uniques */

/* How many '|' a line has. */
static int dtheme_bars( const char *line )
{
    int n = 0;

    for ( ; *line != '\0'; line++ )
        if ( *line == '|' )
            n++;
    return n;
}

/* The n-th '|' field of a line into out, without spaces at its ends;
   false when it has fewer fields or the field will not fit. */
static bool dtheme_field( const char *line, int n, char *out, size_t size )
{
    const char *start = line, *end;
    size_t len;

    while ( n-- > 0 )
    {
        if ( ( start = strchr( start, '|' ) ) == NULL )
            return false;
        start++;
    }
    if ( ( end = strchr( start, '|' ) ) == NULL )
        end = start + strlen( start );
    while ( start < end && *start == ' ' )
        start++;
    while ( end > start && end[-1] == ' ' )
        end--;
    len = (size_t) ( end - start );
    if ( size == 0 || len >= size )
        return false;
    memcpy( out, start, len );
    out[len] = '\0';
    return true;
}

/* Text a player sees as it stands: printable, no colour code ({), no
   string end (~) and no act() code ($) unless `codes` lets $n and $N by. */
static bool dtheme_plain( const char *s, bool codes )
{
    for ( ; *s != '\0'; s++ )
    {
        unsigned char c = (unsigned char) *s;

        if ( c < 32 || c > 126 || c == '{' || c == '~' )
            return false;
        if ( c == '$' && ( !codes || ( s[1] != 'n' && s[1] != 'N' ) ) )
            return false;
    }
    return true;
}

/* A sentence: some words, ending in a full stop, ! or ?. */
static bool dtheme_sentence( const char *s, bool codes )
{
    size_t len = strlen( s );

    return len >= 8 && dtheme_plain( s, codes ) && strchr( ".!?", s[len - 1] ) != NULL;
}

bool dtheme_boss_split( const char *line, char *name, size_t nsz, char *flavour, size_t fsz )
{
    char first[DTHEME_BOSS_NAME], epithet[DTHEME_BOSS_NAME];

    if ( line == NULL || name == NULL || flavour == NULL || dtheme_bars( line ) != 2
    ||   !dtheme_field( line, 0, first, sizeof(first) )
    ||   !dtheme_field( line, 1, epithet, sizeof(epithet) )
    ||   !dtheme_field( line, 2, flavour, fsz )
    ||   first[0] == '\0' || epithet[0] == '\0'
    ||   !dtheme_plain( first, false ) || !dtheme_plain( epithet, false )
    ||   !dtheme_sentence( flavour, false )
    ||   strlen( first ) + 1 + strlen( epithet ) >= DTHEME_BOSS_NAME
    ||   strlen( first ) + 1 + strlen( epithet ) >= nsz )
        return false;
    {
        /* Lengths checked above: memcpy, never a formatted copy. */
        size_t a = strlen( first ), b = strlen( epithet );

        memcpy( name, first, a );
        name[a] = ' ';
        memcpy( name + a + 1, epithet, b + 1 );
    }
    return true;
}

int dtheme_boss_pick( const DTHEME_TEXT *t, DRNG *r, char *name, size_t nsz )
{
    if ( t->bosses.n > 0 )
    {
        char flavour[DTHEME_FLAVOUR];
        int i = drng_range( r, 0, t->bosses.n - 1 );

        if ( dtheme_boss_split( t->bosses.s[i], name, nsz, flavour, sizeof(flavour) ) )
            return i;
    }
    if ( t->bossname.n > 0 && t->epithet.n > 0 )
    {
        int a = drng_range( r, 0, t->bossname.n - 1 );
        int b = drng_range( r, 0, t->epithet.n - 1 );

        snprintf( name, nsz, "%s %s", t->bossname.s[a], t->epithet.s[b] );
    }
    else
        snprintf( name, nsz, "%s", "the Nameless One" );
    return -1;
}

/* The spells a unique may cast: harm that needs nothing carried and takes
   no experience (energy drain), sends nobody away (teleport, maze) and
   charms nobody; and the shields it casts on itself. */
static const char *const dunique_spells[] =
{
    "acid blast", "blindness", "burning hands", "cause critical", "chill touch",
    "colour spray", "curse", "dispel magic", "dust devil", "faerie fire", "fireball",
    "flamestrike", "harm", "icicle", "lightning bolt", "poison", "shocking grasp",
    "vampiric touch", "weaken",
};
static const char *const dunique_shields[] =
{
    "fire shield", "frost shield", "haste", "sanctuary", "shield", "stone skin",
};

static bool dunique_in( const char *const *list, size_t n, const char *name )
{
    size_t i;

    for ( i = 0; i < n; i++ )
        if ( !strcmp( list[i], name ) )
            return true;
    return false;
}

bool dunique_spell_ok( const char *name )
{
    return name != NULL
        && ( dunique_in( dunique_spells, sizeof(dunique_spells) / sizeof(dunique_spells[0]), name )
          || dunique_in( dunique_shields, sizeof(dunique_shields) / sizeof(dunique_shields[0]),
                         name ) );
}

/* A spell of the shields: the unique casts it on itself. */
bool dunique_spell_self( const char *name )
{
    return name != NULL
        && dunique_in( dunique_shields, sizeof(dunique_shields) / sizeof(dunique_shields[0]), name );
}

bool dunique_split( const char *line, DUNIQUE *u, char *err, size_t errsz )
{
    static const char *const bursts[] = { "fire", "frost", "acid", "gas", "lightning" };
    char ability[64];
    const char *w;
    size_t i;

    memset( u, 0, sizeof(*u) );
    if ( line == NULL || dtheme_bars( line ) != 4
    ||   !dtheme_field( line, 0, u->words, sizeof(u->words) )
    ||   !dtheme_field( line, 1, u->shortd, sizeof(u->shortd) )
    ||   !dtheme_field( line, 2, u->longd, sizeof(u->longd) )
    ||   !dtheme_field( line, 3, ability, sizeof(ability) )
    ||   !dtheme_field( line, 4, u->line, sizeof(u->line) ) )
    {
        snprintf( err, errsz, "not words|short|long|ability|line, each under its size" );
        return false;
    }
    for ( w = u->words; *w != '\0'; w++ )
        if ( !( *w >= 'a' && *w <= 'z' ) && *w != ' ' && *w != '-' )
            break;
    if ( u->words[0] == '\0' || *w != '\0' )
    {
        snprintf( err, errsz, "its words are lower-case letters" );
        return false;
    }
    if ( u->shortd[0] == '\0' || !dtheme_plain( u->shortd, false ) )
    {
        snprintf( err, errsz, "its name is plain text" );
        return false;
    }
    if ( !dtheme_sentence( u->longd, false ) )
    {
        snprintf( err, errsz, "its long description is a sentence" );
        return false;
    }
    if ( !dtheme_sentence( u->line, true ) || strstr( u->line, "$n" ) == NULL )
    {
        snprintf( err, errsz, "its line is a sentence with $n (and no $ code but $n, $N)" );
        return false;
    }
    if ( !strcmp( ability, "drain" ) )
        u->kind = DUNIQUE_DRAIN;
    else if ( !strcmp( ability, "frenzy" ) )
        u->kind = DUNIQUE_FRENZY;
    else if ( !strncmp( ability, "spell:", 6 ) )
    {
        char *c;
        size_t len = strlen( ability + 6 );

        if ( len >= sizeof(u->arg) )
        {
            snprintf( err, errsz, "a spell's name is under %d letters", (int) sizeof(u->arg) );
            return false;
        }
        memcpy( u->arg, ability + 6, len + 1 );
        for ( c = u->arg; *c != '\0'; c++ )
            if ( *c == '_' )
                *c = ' ';
        if ( !dunique_spell_ok( u->arg ) )
        {
            snprintf( err, errsz, "no unique may cast %s", u->arg );
            return false;
        }
        u->kind = DUNIQUE_SPELL;
    }
    else if ( !strncmp( ability, "burst:", 6 ) )
    {
        for ( i = 0; i < sizeof(bursts) / sizeof(bursts[0]); i++ )
            if ( !strcmp( ability + 6, bursts[i] ) )
                break;
        if ( i == sizeof(bursts) / sizeof(bursts[0]) )
        {
            snprintf( err, errsz, "no burst is called %s", ability + 6 );
            return false;
        }
        snprintf( u->arg, sizeof(u->arg), "%s", bursts[i] );
        u->kind = DUNIQUE_BURST;
    }
    else
    {
        snprintf( err, errsz, "no ability is called %s", ability );
        return false;
    }
    if ( err != NULL && errsz > 0 )
        err[0] = '\0';
    return true;
}

int dunique_roll( uint32_t seed, int floor, int chance, int max, int count, uint32_t seen,
                  int n, int nrooms, int *room )
{
    DRNG r;
    int i, avail = 0, pick;

    if ( room != NULL )
        *room = -1;
    drng_seed( &r, seed, DRNG_UNIQUE, (uint32_t) ( floor < 0 ? 0 : floor ) );
    if ( drng_range( &r, 0, 99 ) >= chance || n <= 0 || count >= max )
        return -1;
    if ( n > DUNIQUE_MAX )
        n = DUNIQUE_MAX;
    for ( i = 0; i < n; i++ )
        if ( !( seen & ( 1u << i ) ) )
            avail++;
    if ( avail == 0 )
        return -1;
    pick = drng_range( &r, 0, avail - 1 );
    for ( i = 0; i < n; i++ )
        if ( !( seen & ( 1u << i ) ) && pick-- == 0 )
            break;
    if ( room != NULL && nrooms > 0 )
        *room = drng_range( &r, 0, nrooms - 1 );
    return i;
}

/* ------------------- Dec 2026: layouts, side vaults, floor modifiers */

void dlayout_params_of( const DUNGEON_TUNING *tu, DLAYOUT_PARAMS *p )
{
    int k;

    memset( p, 0, sizeof(*p) );
    p->rooms_min = tu->rooms_min;
    p->rooms_max = tu->rooms_max;
    p->vaults_min = tu->vaults_min;
    p->vaults_max = tu->vaults_max;
    p->shrine_pct = tu->shrine_pct;
    p->traps_min = tu->traps_min;
    p->traps_max = tu->traps_max;
    for ( k = 0; k < DSHAPE_N; k++ )
        p->shape_weight[k] = tu->shape_weight[k];
    p->secret_pct = tu->secret_pct;
    p->secret_second_pct = tu->secret_second_pct;
    p->secret_cache_pct = tu->secret_cache_pct;
}

int dheal_pick( const DLAYOUT *l, uint32_t seed, int floor )
{
    int dist[DLAYOUT_MAX_ROOMS], queue[DLAYOUT_MAX_ROOMS], order[DLAYOUT_MAX_ROOMS];
    int head = 0, tail = 0, n = 0, near, cand[DLAYOUT_MAX_ROOMS], nc = 0, i, d;
    DRNG r;

    if ( l == NULL || l->count <= 1 || l->entry < 0 || l->entry >= l->count )
        return -1;
    for ( i = 0; i < l->count; i++ )
        dist[i] = -1;
    /* Steps from the entry, breadth first: rooms come out nearest first. */
    dist[l->entry] = 0;
    queue[tail++] = l->entry;
    while ( head < tail )
    {
        int at = queue[head++];

        order[n++] = at;
        for ( d = 0; d < 4; d++ )
        {
            int to = l->room[at].exits[d];

            if ( to >= 0 && to < l->count && dist[to] < 0 )
            {
                dist[to] = dist[at] + 1;
                queue[tail++] = to;
            }
        }
    }
    /* The nearest 15% of the floor's rooms (one at least), the entry not
       counted; of those, the plain ones. */
    near = ( l->count * DHEAL_NEAR_PCT + 99 ) / 100;
    if ( near < 1 )
        near = 1;
    for ( i = 1; i < n && i <= near; i++ )
    {
        int k = order[i];

        if ( l->room[k].feature == DFEAT_NONE && k != l->stairs && k != l->guard )
            cand[nc++] = k;
    }
    /* None that near (a floor of dead ends and corridors): the nearest
       plain room at all. */
    for ( i = 1; i < n && nc == 0; i++ )
        if ( l->room[order[i]].feature == DFEAT_NONE && order[i] != l->stairs
        &&   order[i] != l->guard )
            cand[nc++] = order[i];
    if ( nc == 0 )
        return -1;
    drng_seed( &r, seed, DRNG_HEAL, (uint32_t) floor );
    return cand[drng_range( &r, 0, nc - 1 )];
}

int dbonus_floor( const DUNGEON_TUNING *tu, uint32_t seed, int floors )
{
    DRNG r;
    int f;

    if ( tu == NULL || tu->bonus_pct <= 0 )
        return -1;
    drng_seed( &r, seed, DRNG_BONUS, 0 );
    for ( f = 0; f < floors - 1; f++ )
        if ( drng_range( &r, 1, 100 ) <= tu->bonus_pct )
            return f;
    return -1;
}

int dbonus_passage( const DLAYOUT *l, uint32_t seed, int floor )
{
    int cand[DLAYOUT_MAX_ROOMS], n = 0, i;
    DRNG r;

    for ( i = 0; i < l->count; i++ )
        if ( l->room[i].feature == DFEAT_NONE )
            cand[n++] = i;
    if ( n == 0 )
        return -1;
    drng_seed( &r, seed, DRNG_BONUS, 100u + (uint32_t) floor );
    return cand[drng_range( &r, 0, n - 1 )];
}

bool dbonus_generate( DLAYOUT *out, const DUNGEON_TUNING *tu, uint32_t seed, int parent )
{
    DLAYOUT_PARAMS p;
    int k;

    memset( &p, 0, sizeof(p) );
    p.rooms_min = tu->bonus_rooms_min;
    p.rooms_max = tu->bonus_rooms_max < DLAYOUT_BONUS_ROOMS ? tu->bonus_rooms_max
                                                            : DLAYOUT_BONUS_ROOMS;
    for ( k = 0; k < DSHAPE_N; k++ )
        p.shape_weight[k] = tu->shape_weight[k];
    /* Floors 40 and on: its own draws, never a floor's of the run. */
    return parent >= 0 && dlayout_generate( out, seed, 40 + parent, false, &p )
        && out->count <= DLAYOUT_BONUS_ROOMS && dlayout_reachable( out );
}

static const char *const dmod_keys[DMOD_N] =
    { "none", "darkness", "bountiful", "cursed", "frenzied", "haunted", "treasure", "echoing" };
static const char *const dmod_names[DMOD_N] =
    { "None", "Darkness", "Bountiful", "Cursed", "Frenzied", "Haunted", "Treasure-laden",
      "Echoing" };
static const char *const dmod_lines[DMOD_N] =
{
    "",
    "Darkness swallows this floor: without a light or infravision you will see little.",
    "This floor teems with creatures, and they carry more than usual.",
    ( "A curse lies on this floor: its creatures hit harder and mend their wounds, but its "
      "treasure is richer." ),
    "A frenzy grips this floor: its creatures move and strike with unnatural speed.",
    "This floor is haunted: the restless dead walk among its creatures.",
    "Treasure lies scattered about this floor: look for extra chests.",
    "Every sound carries on this floor: a creature's death cry draws its neighbours.",
};

const char *dmod_key( int mod )
{
    return mod > DMOD_NONE && mod < DMOD_N ? dmod_keys[mod] : "none";
}

const char *dmod_name( int mod )
{
    return mod > DMOD_NONE && mod < DMOD_N ? dmod_names[mod] : "None";
}

const char *dmod_says( int mod )
{
    return mod > DMOD_NONE && mod < DMOD_N ? dmod_lines[mod] : "";
}

int dmod_find( const char *key )
{
    int k;

    for ( k = 0; key != NULL && k < DMOD_N; k++ )
        if ( !strcmp( key, dmod_keys[k] ) )
            return k;
    return -1;
}

int dmod_roll( const DUNGEON_TUNING *tu, uint32_t seed, int floor, bool hard )
{
    DRNG r;
    int pct, total = 0, k, roll;

    if ( tu == NULL || floor < 0 )
        return DMOD_NONE;
    /* A normal run's first floor is plain (owner, Dec 4, 2026: a Frenzied
       floor 1, every creature hasted, beat a geared solo player at the
       first door). Hard keeps its odds; staff's DUNGEON MODIFIER still
       sets one. */
    if ( floor == 0 && !hard )
        return DMOD_NONE;
    pct = hard ? tu->mod_pct_hard : tu->mod_pct_normal;
    for ( k = DMOD_NONE + 1; k < DMOD_N; k++ )
        total += tu->mod_weight[k] > 0 ? tu->mod_weight[k] : 0;
    if ( pct <= 0 || total <= 0 )
        return DMOD_NONE;
    drng_seed( &r, seed, DRNG_MODIFIER, (uint32_t) floor );
    if ( drng_range( &r, 1, 100 ) > pct )
        return DMOD_NONE;
    roll = drng_range( &r, 1, total );
    for ( k = DMOD_NONE + 1; k < DMOD_N; k++ )
        if ( tu->mod_weight[k] > 0 && ( roll -= tu->mod_weight[k] ) <= 0 )
            return k;
    return DMOD_NONE;
}
