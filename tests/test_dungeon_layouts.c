/*
 * Layout variety, secret rooms, side vaults and floor modifiers (Dec 2026)
 * on their own: src/dungeon_rules.c, driven by tests/test_dungeon_layouts.py
 * (cc -I src this.c src/dungeon_rules.c -lm, run with the shipped
 * area/dungeon/tuning.dat). Prints "ok <name>" or "FAIL <name>: why".
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dungeon_rules.h"

static int failures;

static void check( int good, const char *name, const char *why )
{
    if ( good )
        printf( "ok %s\n", name );
    else
    {
        printf( "FAIL %s: %s\n", name, why );
        failures++;
    }
}

static char *read_file( const char *path )
{
    FILE *fp = fopen( path, "rb" );
    long len;
    char *buf;

    if ( fp == NULL )
        return NULL;
    fseek( fp, 0, SEEK_END );
    len = ftell( fp );
    fseek( fp, 0, SEEK_SET );
    buf = malloc( (size_t) len + 1 );
    if ( buf == NULL || fread( buf, 1, (size_t) len, fp ) != (size_t) len )
    {
        fclose( fp );
        free( buf );
        return NULL;
    }
    buf[len] = '\0';
    fclose( fp );
    return buf;
}

static DTUNE_TABLE *defaults;
static DUNGEON_TUNING tune;

/* What makes a floor sound, whatever its shape; "" when it is. */
static const char *floor_fault( const DLAYOUT *l, bool last, const DLAYOUT_PARAMS *p,
                                char *why, size_t size )
{
    int seen[DLAYOUT_MAX_GRID][DLAYOUT_MAX_GRID], i, vaults = 0, traps = 0, secrets = 0, plain;

    memset( seen, 0, sizeof(seen) );
    if ( !dlayout_reachable( l ) )
        return "a room is unreachable, or an exit has no way back";
    if ( l->count > p->rooms_max || l->count > DLAYOUT_MAX_ROOMS )
    {
        snprintf( why, size, "%d rooms, over the most", l->count );
        return why;
    }
    if ( l->stairs == l->entry || l->entry != 0 )
        return "the stairs are the entry";
    if ( last && l->guard < 0 )
        return "the last floor has no guard room";
    if ( l->width > DLAYOUT_MAX_GRID || l->height > DLAYOUT_MAX_GRID )
        return "off the grid";
    for ( i = 0; i < l->count; i++ )
    {
        const DLAYOUT_ROOM *r = &l->room[i];
        int dir = -1, host;

        if ( r->x < 0 || r->y < 0 || r->x >= l->width || r->y >= l->height )
            return "a room off its grid";
        if ( seen[r->x][r->y]++ )
            return "two rooms in one cell";
        if ( r->feature == DFEAT_VAULT )
        {
            vaults++;
            if ( dlayout_degree( l, i ) != 1 )
                return "a vault that is not a dead end";
        }
        if ( r->feature == DFEAT_TRAP )
            traps++;
        if ( dfeat_secret( r->feature ) )
        {
            secrets++;
            host = dlayout_secret_host( l, i, &dir );
            if ( dlayout_degree( l, i ) != 1 || host < 0 || dir < 0
            ||   l->room[host].exits[dir] != i || l->room[host].feature != DFEAT_NONE )
                return "a secret room that is not a dead end off a plain room";
            if ( i == l->stairs || i == l->entry || i == l->guard )
                return "a secret room is the stairs, entry or guard";
        }
        else if ( dlayout_secret_host( l, i, NULL ) >= 0 )
            return "a host for a room that is not secret";
    }
    plain = l->count - secrets;
    if ( plain < p->rooms_min )
    {
        snprintf( why, size, "%d rooms besides secrets, under %d", plain, p->rooms_min );
        return why;
    }
    if ( secrets != l->secrets || secrets > 2 )
        return "the secret count is off";
    if ( vaults < p->vaults_min || vaults > p->vaults_max || traps < p->traps_min
    ||   traps > p->traps_max )
    {
        snprintf( why, size, "%d vaults, %d traps", vaults, traps );
        return why;
    }
    return "";
}

static void test_every_shape( void )
{
    int shape, mode;

    for ( shape = 0; shape < DSHAPE_N; shape++ )
        for ( mode = 0; mode < 2; mode++ )
        {
            DLAYOUT_PARAMS p;
            char name[160], why[300] = "", buf[200];
            int seed, floor, floors = mode == 0 ? tune.floors_normal : tune.floors_hard, k;
            int bad = 0, loops = 0, total = 0, secrets = 0, deadends = 0, longest = 0;

            dlayout_params_of( &tune, &p );
            for ( k = 0; k < DSHAPE_N; k++ )
                p.shape_weight[k] = k == shape ? 1 : 0;
            for ( seed = 1; seed <= 1000 && !bad; seed++ )
                for ( floor = 0; floor < floors && !bad; floor++ )
                {
                    DLAYOUT l, again;
                    bool last = floor == floors - 1;
                    const char *fault;
                    int i;

                    if ( !dlayout_generate( &l, (uint32_t) seed, floor, last, &p ) )
                    {
                        snprintf( why, sizeof(why), "seed %d floor %d: not generated", seed, floor );
                        bad = 1;
                        break;
                    }
                    if ( l.shape != shape )
                    {
                        snprintf( why, sizeof(why), "seed %d floor %d: shape %d", seed, floor,
                                  l.shape );
                        bad = 1;
                        break;
                    }
                    if ( ( fault = floor_fault( &l, last, &p, buf, sizeof(buf) ) )[0] != '\0' )
                    {
                        snprintf( why, sizeof(why), "seed %d floor %d: %s", seed, floor, fault );
                        bad = 1;
                        break;
                    }
                    dlayout_generate( &again, (uint32_t) seed, floor, last, &p );
                    if ( memcmp( &l, &again, sizeof(l) ) != 0 )
                    {
                        snprintf( why, sizeof(why), "seed %d floor %d: not reproduced", seed, floor );
                        bad = 1;
                        break;
                    }
                    total++;
                    loops += l.loops;
                    secrets += l.secrets;
                    longest += l.room[l.stairs].dist;
                    for ( i = 0; i < l.count; i++ )
                        if ( dlayout_degree( &l, i ) == 1 )
                            deadends++;
                }
            snprintf( name, sizeof(name), "%s floors sound across 1000 seeds, %s mode",
                      dshape_key( shape ), mode == 0 ? "Normal" : "Hard" );
            check( !bad, name, why );
            if ( bad || mode == 1 )
                continue;
            /* Each shape has its own character. */
            snprintf( why, sizeof(why), "loops %.2f, dead ends %.2f, stairs %.2f steps a floor",
                      (double) loops / total, (double) deadends / total, (double) longest / total );
            printf( "# %s: %s, secrets %.2f\n", dshape_key( shape ), why,
                    (double) secrets / total );
            snprintf( name, sizeof(name), "%s floors have their own character", dshape_key( shape ) );
            switch ( shape )
            {
            case DSHAPE_CLASSIC:
                check( loops >= 2 * total, name, why );
                break;
            case DSHAPE_WINDING:
                check( loops <= total && longest > 10 * total, name, why );
                break;
            case DSHAPE_CAVERNS:
                check( loops >= 3 * total, name, why );
                break;
            case DSHAPE_HALLS:
                check( deadends >= 6 * total, name, why );
                break;
            case DSHAPE_WINGS:
                check( loops == 0 && deadends >= 6 * total, name, why );
                break;
            case DSHAPE_RING:
                check( loops >= total, name, why );
                break;
            }
            check( secrets > total / 3 && secrets < total, "secret rooms come about as tuned",
                   why );
        }
}

static void test_shapes_drawn( void )
{
    DLAYOUT_PARAMS p, none;
    int count[DSHAPE_N] = { 0 }, seed, floor, k, all = 1, classic_same = 1;
    char why[200] = "";

    dlayout_params_of( &tune, &p );
    memset( &none, 0, sizeof(none) );
    none.rooms_min = p.rooms_min;
    none.rooms_max = p.rooms_max;
    none.vaults_min = p.vaults_min;
    none.vaults_max = p.vaults_max;
    none.shrine_pct = p.shrine_pct;
    none.traps_min = p.traps_min;
    none.traps_max = p.traps_max;
    for ( seed = 1; seed <= 1000; seed++ )
        for ( floor = 0; floor < 4; floor++ )
        {
            DLAYOUT l, old;

            dlayout_generate( &l, (uint32_t) seed, floor, floor == 3, &p );
            count[l.shape]++;
            dlayout_generate( &old, (uint32_t) seed, floor, floor == 3, &none );
            if ( old.shape != DSHAPE_CLASSIC || old.secrets != 0 )
                classic_same = 0;
        }
    for ( k = 0; k < DSHAPE_N; k++ )
    {
        snprintf( why + strlen( why ), sizeof(why) - strlen( why ), "%s %d ", dshape_key( k ),
                  count[k] );
        if ( count[k] < 4000 * tune.shape_weight[k] / 120 / 2 )
            all = 0;
    }
    check( all, "every shape is drawn about by its weight", why );
    check( classic_same, "no shape weights and no secret chance: the classic floor as before",
           "a shape or a secret" );
    check( dshape_find( "ring" ) == DSHAPE_RING && dshape_find( "nope" ) < 0
           && !strcmp( dshape_key( DSHAPE_HALLS ), "halls" ), "shapes by name", "lookup" );
}

static void test_secret_texts( void )
{
    check( dfeat_secret( DFEAT_CACHE ) && dfeat_secret( DFEAT_HIDDEN_SHRINE )
           && !dfeat_secret( DFEAT_VAULT ) && !dfeat_secret( DFEAT_SHRINE )
           && DFEAT_CACHE > DTHEME_BOSS, "secret features stand apart from the themes' kinds",
           "a clash" );
}

static void test_bonus( void )
{
    int seed, parent, bad = 0, runs = 0, with = 0, last = 0;
    char why[200] = "";

    for ( seed = 1; seed <= 1000 && !bad; seed++ )
    {
        int f = dbonus_floor( &tune, (uint32_t) seed, tune.floors_normal );

        runs++;
        if ( f >= 0 )
            with++;
        if ( f == tune.floors_normal - 1 || dbonus_floor( &tune, (uint32_t) seed, 5 ) == 4 )
            last++;
        if ( f != dbonus_floor( &tune, (uint32_t) seed, tune.floors_normal ) )
        {
            snprintf( why, sizeof(why), "seed %d: not reproduced", seed );
            bad = 1;
        }
        for ( parent = 0; parent < 4 && !bad; parent++ )
        {
            DLAYOUT l, floor;
            DLAYOUT_PARAMS p;
            int i, at;

            if ( !dbonus_generate( &l, &tune, (uint32_t) seed, parent ) )
            {
                snprintf( why, sizeof(why), "seed %d below %d: not generated", seed, parent );
                bad = 1;
                break;
            }
            if ( l.count < tune.bonus_rooms_min || l.count > DLAYOUT_BONUS_ROOMS
            ||   l.count > tune.bonus_rooms_max || l.stairs == l.entry || l.vaults || l.traps
            ||   l.shrines || l.secrets || l.guard >= 0 )
            {
                snprintf( why, sizeof(why), "seed %d below %d: %d rooms, %d vaults %d traps "
                          "%d secrets", seed, parent, l.count, l.vaults, l.traps, l.secrets );
                bad = 1;
                break;
            }
            for ( i = 0; i < l.count; i++ )
                if ( l.room[i].feature != DFEAT_NONE && i != l.entry && i != l.stairs )
                    bad = 1;
            dlayout_params_of( &tune, &p );
            dlayout_generate( &floor, (uint32_t) seed, parent, false, &p );
            at = dbonus_passage( &floor, (uint32_t) seed, parent );
            if ( at < 0 || floor.room[at].feature != DFEAT_NONE
            ||   at != dbonus_passage( &floor, (uint32_t) seed, parent ) )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: passage room %d", seed, parent, at );
                bad = 1;
            }
        }
    }
    check( !bad, "vault levels are small, plain and reachable across 1000 seeds", why );
    check( last == 0, "the side passage is never on the boss's floor", "it was" );
    snprintf( why, sizeof(why), "%d of %d runs", with, runs );
    {
        double p = 1.0 - pow( 1.0 - tune.bonus_pct / 100.0, tune.floors_normal - 1 );

        check( with > runs * p * 0.6 && with < runs * p * 1.4 + 5,
               "a side passage in about the runs bonus chance gives", why );
    }
    {
        DUNGEON_TUNING off = tune;

        off.bonus_pct = 0;
        check( dbonus_floor( &off, 7, 4 ) < 0, "bonus chance 0: never", "one came" );
    }
}

static void test_modifiers( void )
{
    int seen[DMOD_N] = { 0 }, hard = 0, normal = 0, seed, k, bad = 0;
    char why[300] = "";
    DUNGEON_TUNING t = tune;

    for ( seed = 1; seed <= 4000; seed++ )
    {
        int m = dmod_roll( &tune, (uint32_t) seed, seed % 5, false );
        int h = dmod_roll( &tune, (uint32_t) seed, seed % 5, true );

        if ( m != dmod_roll( &tune, (uint32_t) seed, seed % 5, false ) )
            bad = 1;
        seen[m]++;
        normal += m != DMOD_NONE;
        hard += h != DMOD_NONE;
    }
    for ( k = 1; k < DMOD_N; k++ )
    {
        snprintf( why + strlen( why ), sizeof(why) - strlen( why ), "%s %d ", dmod_key( k ),
                  seen[k] );
        if ( seen[k] < 60 || dmod_find( dmod_key( k ) ) != k || dmod_says( k )[0] == '\0'
        ||   dmod_name( k )[0] == '\0' )
            bad = 1;
    }
    check( !bad, "every modifier comes, by name, reproduced", why );
    snprintf( why, sizeof(why), "normal %d hard %d of 4000", normal, hard );
    check( normal > 4000 * tune.mod_pct_normal / 100 * 8 / 10
           && normal < 4000 * tune.mod_pct_normal / 100 * 12 / 10
           && hard > normal, "more modifiers on Hard, each mode about its chance", why );
    t.mod_weight[DMOD_DARKNESS] = 0;
    for ( seed = 1, bad = 0; seed <= 2000; seed++ )
        if ( dmod_roll( &t, (uint32_t) seed, 1, true ) == DMOD_DARKNESS )
            bad = 1;
    check( !bad, "a modifier weighted 0 never comes", "darkness came" );
    t = tune;
    t.mod_pct_normal = 0;
    for ( seed = 1, bad = 0; seed <= 2000; seed++ )
        if ( dmod_roll( &t, (uint32_t) seed, 1, false ) != DMOD_NONE )
            bad = 1;
    check( !bad, "modifier chance 0: none", "one came" );
}

static void test_tuning_rows( const char *path )
{
    static const struct { const char *key, *args, *says; } bad[] =
    {
        { "layout.weight", "classic -1", "layout.weight" },
        { "layout.weight", "ring inf", "layout.weight" },
        { "layout.weight", "winding 1.5", "layout.weight" },
        { "layout.weight", "caverns 1001", "layout.weight" },
        { "secret", "chance 101", "secret" }, { "secret", "second nan", "secret" },
        { "secret", "cache -5", "secret" }, { "secret", "chance 1e999", "secret" },
        { "bonus", "chance 200", "bonus" }, { "bonus", "rooms 3 9", "bonus" },
        { "bonus", "rooms 5 11", "bonus" }, { "bonus", "rooms 9 5", "bonus" },
        { "bonus", "foes nan", "bonus" }, { "bonus", "foes 3", "bonus" },
        { "modifier", "hard inf", "modifier" }, { "modifier", "normal -1", "modifier" },
        { "modifier.weight", "darkness -1", "modifier.weight" },
        { "modifier.weight", "echoing x", "modifier.weight" },
        { "mod.bountiful", "foes 0.5", "mod.bountiful" },
        { "mod.bountiful", "drop 101", "mod.bountiful" },
        { "mod.cursed", "dmg 2.5", "mod.cursed" }, { "mod.cursed", "regen 2", "mod.cursed" },
        { "mod.haunted", "foes -0.1", "mod.haunted" },
        { "mod.treasure", "chests 4 2", "mod.treasure" },
        { "mod.treasure", "chests 0 2", "mod.treasure" },
        { "mod.echoing", "draw 5", "mod.echoing" },
    };
    static const struct { const char *key, *args; } good[] =
    {
        { "layout.weight", "classic 0" }, { "secret", "chance 0" }, { "secret", "chance 100" },
        { "bonus", "chance 0" }, { "bonus", "rooms 4 4" }, { "bonus", "rooms 10 10" },
        { "modifier", "normal 100" }, { "modifier.weight", "darkness 0" },
        { "mod.echoing", "draw 0" }, { "mod.treasure", "chests 6 6" },
    };
    char *text = read_file( path );
    DTUNE_TABLE *cut = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char err[256] = "", name[200];
    size_t i;
    int refused = 0, kept = 0, k;

    free( text );
    for ( i = 0; i < sizeof(bad) / sizeof(bad[0]); i++ )
    {
        memcpy( cut, defaults, sizeof(*cut) );
        snprintf( name, sizeof(name), "refused: %s %s", bad[i].key, bad[i].args );
        if ( !dtune_set( cut, bad[i].key, bad[i].args, err, sizeof(err) ) )
        {
            check( 0, name, err );
            continue;
        }
        if ( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, bad[i].says ) != NULL )
            refused++;
        else
            check( 0, name, err[0] != '\0' ? err : "accepted" );
    }
    for ( i = 0; i < sizeof(good) / sizeof(good[0]); i++ )
    {
        memcpy( cut, defaults, sizeof(*cut) );
        snprintf( name, sizeof(name), "accepted: %s %s", good[i].key, good[i].args );
        if ( dtune_set( cut, good[i].key, good[i].args, err, sizeof(err) )
        &&   dtune_validate( cut, &tu, err, sizeof(err) ) )
            kept++;
        else
            check( 0, name, err );
    }
    check( refused == (int) ( sizeof(bad) / sizeof(bad[0]) ),
           "the new rows' bad numbers are refused", "see above" );
    check( kept == (int) ( sizeof(good) / sizeof(good[0]) ), "the new rows' numbers in range are kept",
           "see above" );
    /* Every shape weight 0: refused; every modifier weight 0 only while a
       modifier may roll. */
    memcpy( cut, defaults, sizeof(*cut) );
    for ( k = 0; k < DSHAPE_N; k++ )
    {
        snprintf( name, sizeof(name), "%s 0", dshape_key( k ) );
        dtune_set( cut, "layout.weight", name, err, sizeof(err) );
    }
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "layout.weight" ),
           "every shape weighted 0 is refused", err );
    memcpy( cut, defaults, sizeof(*cut) );
    for ( k = DMOD_NONE + 1; k < DMOD_N; k++ )
    {
        snprintf( name, sizeof(name), "%s 0", dmod_key( k ) );
        dtune_set( cut, "modifier.weight", name, err, sizeof(err) );
    }
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "modifier.weight" ),
           "every modifier weighted 0 while one may roll is refused", err );
    dtune_set( cut, "modifier", "normal 0", err, sizeof(err) );
    dtune_set( cut, "modifier", "hard 0", err, sizeof(err) );
    check( dtune_validate( cut, &tu, err, sizeof(err) ), "...and kept with no chance of one", err );
    for ( k = 0; k < 3; k++ )
    {
        static const char *const rows[] = { "layout.weight", "secret", "mod.echoing" };

        memcpy( cut, defaults, sizeof(*cut) );
        dtune_remove( cut, rows[k] );
        snprintf( name, sizeof(name), "a missing %s row is refused", rows[k] );
        check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, rows[k] ), name, err );
    }
    /* An overrides file from before these rows lays over the new defaults. */
    {
        DTUNE_TABLE *over = calloc( 1, sizeof(DTUNE_TABLE) ), *eff = calloc( 1, sizeof(DTUNE_TABLE) );
        char dropped[64];

        dtune_parse( over, "version 4\ntimers start_cooldown 20 limit_normal 90 limit_hard 110 "
                     "collapse_boss 10 collapse_empty 3\n", err, sizeof(err) );
        dtune_layer( eff, defaults, over, dropped, sizeof(dropped) );
        check( dtune_validate( eff, &tu, err, sizeof(err) ) && tu.collapse_empty == 3
               && tu.secret_pct == tune.secret_pct && tu.mod_pct_hard == tune.mod_pct_hard,
               "an older overrides file still lays over", err );
        free( over );
        free( eff );
    }
    free( cut );
}

int main( int argc, char **argv )
{
    const char *path = argc > 1 ? argv[1] : "area/dungeon/tuning.dat";
    char *text = read_file( path ), err[256] = "";
    DUNGEON_TUNING built;

    defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    if ( text == NULL || defaults == NULL || !dtune_parse( defaults, text, err, sizeof(err) )
    ||   !dtune_validate( defaults, &tune, err, sizeof(err) ) )
    {
        printf( "FAIL the shipped tuning reads: %s\n", err );
        return 1;
    }
    free( text );
    dtune_builtin( &built );
    check( !memcmp( &tune, &built, sizeof(tune) ), "the built-in fallback is the shipped file",
           "they differ" );
    check( tune.secret_pct > 0 && tune.bonus_pct > 0 && tune.mod_pct_hard > tune.mod_pct_normal,
           "the shipped file has secrets, side vaults and modifiers on", "one is off" );
    test_every_shape();
    test_shapes_drawn();
    test_secret_texts();
    test_bonus();
    test_modifiers();
    test_tuning_rows( path );
    free( defaults );
    printf( "%d failure%s\n", failures, failures == 1 ? "" : "s" );
    return failures == 0 ? 0 : 1;
}
