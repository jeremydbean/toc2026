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

bool dlayout_generate( DLAYOUT *l, uint32_t seed, int floor, bool last,
                       const DLAYOUT_PARAMS *p )
{
    int cell[DLAYOUT_MAX_GRID][DLAYOUT_MAX_GRID];
    int stack[DLAYOUT_MAX_ROOMS], parent[DLAYOUT_MAX_ROOMS];
    int pick[DLAYOUT_MAX_ROOMS];
    int top = 0, target, i, x, y, want, attempts, npick;
    DRNG r;

    memset( l, 0, sizeof(*l) );
    if ( p == NULL || p->rooms_min < 2 || p->rooms_max > DLAYOUT_MAX_ROOMS
    ||   p->rooms_min > p->rooms_max || floor < 0 )
        return false;

    drng_seed( &r, seed, DRNG_LAYOUT, (uint32_t) floor );
    l->width  = drng_range( &r, 6, DLAYOUT_MAX_GRID );
    l->height = drng_range( &r, 6, DLAYOUT_MAX_GRID );
    /* Two short of the most, so a dead end can be added for each vault
       when the walk left too few (a walk that is one long corridor). */
    target = drng_range( &r, p->rooms_min, p->rooms_max - 2 < p->rooms_min
                                           ? p->rooms_min : p->rooms_max - 2 );
    l->guard = -1;

    for ( x = 0; x < DLAYOUT_MAX_GRID; x++ )
        for ( y = 0; y < DLAYOUT_MAX_GRID; y++ )
            cell[x][y] = -1;

    /* A randomized depth-first walk carves the rooms. */
    x = drng_range( &r, 0, l->width - 1 );
    y = drng_range( &r, 0, l->height - 1 );
    l->room[0].x = x;
    l->room[0].y = y;
    for ( i = 0; i < 4; i++ )
        l->room[0].exits[i] = -1;
    cell[x][y] = 0;
    l->count = 1;
    stack[top++] = 0;
    while ( l->count < target && top > 0 )
    {
        int at = stack[top - 1], open[4], nopen = 0, d;

        for ( d = 0; d < 4; d++ )
        {
            int nx = l->room[at].x + dx[d], ny = l->room[at].y + dy[d];

            if ( nx >= 0 && nx < l->width && ny >= 0 && ny < l->height
            &&   cell[nx][ny] < 0 )
                open[nopen++] = d;
        }
        if ( nopen == 0 )
        {
            top--;
            continue;
        }
        d = open[drng_range( &r, 0, nopen - 1 )];
        {
            int n = l->count++;
            int k;

            l->room[n].x = l->room[at].x + dx[d];
            l->room[n].y = l->room[at].y + dy[d];
            for ( k = 0; k < 4; k++ )
                l->room[n].exits[k] = -1;
            cell[l->room[n].x][l->room[n].y] = n;
            l->room[at].exits[d] = n;
            l->room[n].exits[opposite( d )] = at;
            stack[top++] = n;
        }
    }

    /* Two to four extra links make loops. */
    want = drng_range( &r, 2, 4 );
    for ( attempts = 0; attempts < 400 && l->loops < want; attempts++ )
    {
        int a = drng_range( &r, 0, l->count - 1 );
        int d = drng_range( &r, 0, 3 );
        int nx = l->room[a].x + dx[d], ny = l->room[a].y + dy[d];
        int b;

        if ( nx < 0 || nx >= l->width || ny < 0 || ny >= l->height )
            continue;
        b = cell[nx][ny];
        /* Never through a dead end: those are the vaults' and shrines'. */
        if ( b < 0 || l->room[a].exits[d] >= 0
        ||   dlayout_degree( l, a ) == 1 || dlayout_degree( l, b ) == 1 )
            continue;
        l->room[a].exits[d] = b;
        l->room[b].exits[opposite( d )] = a;
        l->loops++;
    }

    /* The entry is the walk's first room; the stairs the farthest. */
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

    /* Dead ends become vaults, then perhaps a shrine. Too few, and a
       room is added off a plain room into an empty cell. */
    want = drng_range( &r, p->vaults_min, p->vaults_max );
    for ( attempts = 0; attempts < 400 && l->count < DLAYOUT_MAX_ROOMS; attempts++ )
    {
        int have = 0, a, d, nx, ny, n, k;

        for ( i = 0; i < l->count; i++ )
            if ( l->room[i].feature == DFEAT_NONE && dlayout_degree( l, i ) == 1 )
                have++;
        if ( have >= want )
            break;
        a = drng_range( &r, 0, l->count - 1 );
        d = drng_range( &r, 0, 3 );
        nx = l->room[a].x + dx[d];
        ny = l->room[a].y + dy[d];
        if ( l->room[a].feature != DFEAT_NONE || dlayout_degree( l, a ) == 1
        ||   nx < 0 || nx >= l->width || ny < 0 || ny >= l->height || cell[nx][ny] >= 0 )
            continue;
        n = l->count++;
        l->room[n].x = nx;
        l->room[n].y = ny;
        for ( k = 0; k < 4; k++ )
            l->room[n].exits[k] = -1;
        l->room[n].dist = l->room[a].dist + 1;
        cell[nx][ny] = n;
        l->room[a].exits[d] = n;
        l->room[n].exits[opposite( d )] = a;
    }
    npick = 0;
    for ( i = 0; i < l->count; i++ )
        if ( l->room[i].feature == DFEAT_NONE && dlayout_degree( l, i ) == 1 )
            pick[npick++] = i;
    shuffle( &r, pick, npick );
    for ( i = 0; i < npick && l->vaults < want; i++ )
    {
        l->room[pick[i]].feature = DFEAT_VAULT;
        l->vaults++;
    }
    if ( drng_range( &r, 1, 100 ) <= p->shrine_pct )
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

    /* Corridors (two ways out) carry the traps. */
    npick = 0;
    for ( i = 0; i < l->count; i++ )
        if ( l->room[i].feature == DFEAT_NONE && dlayout_degree( l, i ) == 2 )
            pick[npick++] = i;
    if ( npick == 0 )
        for ( i = 0; i < l->count; i++ )
            if ( l->room[i].feature == DFEAT_NONE )
                pick[npick++] = i;
    shuffle( &r, pick, npick );
    want = drng_range( &r, p->traps_min, p->traps_max );
    for ( i = 0; i < npick && l->traps < want; i++ )
    {
        l->room[pick[i]].feature = DFEAT_TRAP;
        l->traps++;
    }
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

/* ------------------------------------------------- experience and pay */

double dxp_after_cap( double offered, double gained, double kill_max,
                      double cap, double taper, double *cut )
{
    double o = offered > 0.0 ? offered : 0.0;
    double start = cap * taper, paid = 0.0, rem, g = gained;

    if ( o > kill_max )
        o = kill_max;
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
    TD( "trash", "per_room", 0, 0, 3, 0.9, trash_per_room ),
    TI( "trash", "levels", 0, -10, 0, -4, trash_levels_lo ),
    TI( "trash", "levels", 1, -10, 0, 0, trash_levels_hi ),
    TD( "role.hp", "trash", 0, 0.1, 20, 0.8, hp_trash ),
    TD( "role.hp", "mini", 0, 0.1, 20, 2.5, hp_mini ),
    TD( "role.hp", "boss", 0, 0.1, 20, 6, hp_boss ),
    TD( "role.dmg", "trash", 0, 0.1, 10, 1.0, dmg_trash ),
    TD( "role.dmg", "mini", 0, 0.1, 10, 1.3, dmg_mini ),
    TD( "role.dmg", "boss", 0, 0.1, 10, 1.5, dmg_boss ),
    TD( "party", "trash_hp", 0, 0, 3, 0.4, party_trash_hp ),
    TD( "party", "boss_hp", 0, 0, 3, 0.6, party_boss_hp ),
    TD( "party", "extra_mobs", 0, 0, 2, 0.5, party_extra_mobs ),
    TI( "hard", "levels", 0, 0, 10, 3, hard_levels ),
    TD( "hard", "hp", 0, 1, 5, 1.4, hard_hp ),
    TD( "hard", "qp", 0, 1, 3, 1.15, hard_qp ),
    TI( "rescale", "per_floor", 0, 0, 1, 1, rescale_per_floor ),
    TD( "xp.weight", "trash", 0, 0, 100, 0.2, w_trash ),
    TD( "xp.weight", "mini", 0, 0, 100, 6, w_mini ),
    TD( "xp.weight", "boss", 0, 0, 100, 10, w_boss ),
    TD( "xp.run.levels", "normal", 0, 0, 10, 4.6, run_levels_normal ),
    TD( "xp.run.levels", "hard", 0, 0, 10, 4.9, run_levels_hard ),
    TD( "xp.run.hero", "normal", 0, 0, 100000, 7250, run_hero_normal ),
    TD( "xp.run.hero", "hard", 0, 0, 100000, 8700, run_hero_hard ),
    TD( "xp.kill.max", NULL, 0, 0.01, 5, 1.0, kill_max ),
    TD( "xp.cap.levels", NULL, 0, 0.5, 20, 5, cap_levels ),
    TD( "xp.cap.taper", NULL, 0, 0, 1, 0.8, cap_taper ),
    TI( "qp.below50", "per_level", 0, 0, 1000, 105, qp_per_level ),
    TD( "qp.below50", "remort", 0, 0, 2, 0.71, qp_remort ),
    TI( "qp.hero", "floor", 0, 0, 1000, 50, qp_floor ),
    TI( "qp.hero", "boss", 0, 0, 2000, 80, qp_boss ),
    TI( "qp.hero", "daily_full", 0, 0, 100000, 1000, qp_daily_full ),
    TI( "qp.hero", "daily_half", 0, 0, 100000, 600, qp_daily_half ),
    TI( "timers", "start_cooldown", 0, 0, 1440, 20, start_cooldown ),
    TI( "timers", "limit_normal", 0, 1, 600, 90, limit_normal ),
    TI( "timers", "limit_hard", 0, 1, 600, 110, limit_hard ),
    TI( "timers", "collapse_boss", 0, 0, 120, 10, collapse_boss ),
    TI( "timers", "collapse_empty", 0, 0, 120, 5, collapse_empty ),
    TI( "band", "width", 0, 0, 59, 5, band_width ),
    TI( "band", "width_low", 0, 0, 59, 3, band_width_low ),
    TI( "band", "min_level", 0, 1, 59, 5, band_min_level ),
    TD( "gearscale", "hp", 0, 0, 2, 0.40, gs_hp ),
    TD( "gearscale", "dmg", 0, 0, 2, 0.25, gs_dmg ),
    TD( "gearscale", "floor", 0, 0, 1, 0, gs_floor ),
    TD( "gearscale", "cap", 0, 0, 1, 1, gs_cap ),
    TI( "loot.level_offset", "junk", 0, 0, 5, 0, level_offset[0] ),
    TI( "loot.level_offset", "common", 0, 0, 5, 0, level_offset[1] ),
    TI( "loot.level_offset", "magic", 0, 0, 5, 0, level_offset[2] ),
    TI( "loot.level_offset", "rare", 0, 0, 5, 0, level_offset[3] ),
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
    DT_QUALITIES( "tier.mini", 1, 'd', 0, DT_WEIGHT_MAX ),
    { "tier.mini", "gem", 1, 'd', 0, 100 },
    { "tier.vault", "gem", 1, 'd', 0, 100 },
    DT_QUALITIES( "tier.boss", 1, 'd', 0, DT_WEIGHT_MAX ),
    { "tier.boss", "hard_epic", 1, 'd', 0, DT_WEIGHT_MAX },
    { "tier.boss", "hard_legendary", 1, 'd', 0, DT_WEIGHT_MAX },
    { "tier.boss", "gem", 1, 'd', 0, 100 },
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
        if ( *end != '\0' || num != num )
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
    if ( !dtune_validate_loot( t, err, errsz ) )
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
