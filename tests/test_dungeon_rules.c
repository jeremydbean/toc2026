/*
 * The dungeons' arithmetic on its own (src/dungeon_rules.c), driven by
 * tests/test_dungeon_core.py: cc -I src this.c src/dungeon_rules.c -lm,
 * then run with the shipped area/dungeon/tuning.dat as its argument.
 * Prints "ok <name>" or "FAIL <name>: why" per check.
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

static DLAYOUT_PARAMS params( void )
{
    DLAYOUT_PARAMS p = { 20, 30, 1, 2, 50, 1, 2 };
    return p;
}

static void test_layouts( void )
{
    DLAYOUT_PARAMS p = params();
    char why[256] = "";
    int seed, floor, bad = 0, shrines = 0, loops = 0, floors = 0;

    for ( seed = 1; seed <= 1000 && !bad; seed++ )
        for ( floor = 0; floor < 4 && !bad; floor++ )
        {
            DLAYOUT l;
            int i, vaults = 0, traps = 0;
            bool last = floor == 3;

            floors++;
            if ( !dlayout_generate( &l, (uint32_t) seed, floor, last, &p ) )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: not generated", seed, floor );
                bad = 1;
                break;
            }
            if ( !dlayout_reachable( &l ) )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: a room is unreachable", seed, floor );
                bad = 1;
                break;
            }
            if ( l.count < 20 || l.count > 30 || l.stairs == l.entry )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: %d rooms, stairs %d entry %d",
                          seed, floor, l.count, l.stairs, l.entry );
                bad = 1;
                break;
            }
            if ( last && l.guard < 0 )
            {
                snprintf( why, sizeof(why), "seed %d: the last floor has no guard room", seed );
                bad = 1;
                break;
            }
            for ( i = 0; i < l.count; i++ )
            {
                if ( l.room[i].feature == DFEAT_VAULT )
                {
                    vaults++;
                    if ( dlayout_degree( &l, i ) != 1 )
                        bad = 1;
                }
                if ( l.room[i].feature == DFEAT_TRAP )
                    traps++;
                if ( l.room[i].feature == DFEAT_SHRINE )
                    shrines++;
            }
            if ( bad || vaults < 1 || vaults > 2 || traps < 1 || traps > 2 )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: %d vaults, %d traps",
                          seed, floor, vaults, traps );
                bad = 1;
            }
            loops += l.loops;
        }
    check( !bad, "every room reachable across 1000 seeds", why );
    check( shrines > floors / 3 && shrines < floors * 2 / 3,
           "a shrine about half the time", "shrine share off" );
    check( loops >= floors * 2, "two to four loops a floor", "too few loops" );
}

static void test_reproduce( void )
{
    DLAYOUT_PARAMS p = params();
    DLAYOUT a, b, c;
    int same = 1, differ = 0, seed;

    for ( seed = 1; seed <= 200; seed++ )
    {
        dlayout_generate( &a, (uint32_t) seed, 1, false, &p );
        dlayout_generate( &b, (uint32_t) seed, 1, false, &p );
        dlayout_generate( &c, (uint32_t) seed + 1, 1, false, &p );
        if ( dlayout_hash( &a ) != dlayout_hash( &b ) || memcmp( &a, &b, sizeof(a) ) )
            same = 0;
        if ( dlayout_hash( &a ) != dlayout_hash( &c ) )
            differ++;
    }
    check( same, "a seed reproduces its layout", "two layouts of one seed differ" );
    check( differ > 190, "different seeds make different layouts", "too many alike" );
    dlayout_generate( &a, 77, 0, false, &p );
    dlayout_generate( &b, 77, 1, false, &p );
    check( dlayout_hash( &a ) != dlayout_hash( &b ), "each floor of a seed is its own",
           "floors 0 and 1 alike" );
}

static void test_cap( void )
{
    double g = 0.0, cut, paid, total_cut = 0.0;
    int i;
    char why[160];

    /* Below the taper a kill is paid whole, but never above kill_max. */
    paid = dxp_after_cap( 0.5, 0.0, 1.0, 5.0, 0.8, &cut );
    check( fabs( paid - 0.5 ) < 1e-9 && cut == 0.0, "a kill below the taper is paid whole",
           "not whole" );
    paid = dxp_after_cap( 1.7, 0.0, 1.0, 5.0, 0.8, &cut );
    check( fabs( paid - 1.0 ) < 1e-9 && fabs( cut - 0.7 ) < 1e-9,
           "no kill pays more than kill_max", "kill_max not held" );
    /* From 4.0 each kill pays less, and the run never reaches 5. */
    for ( i = 0; i < 20000; i++ )
    {
        g += dxp_after_cap( 0.018, g, 1.0, 5.0, 0.8, &cut );
        total_cut += cut;
    }
    snprintf( why, sizeof(why), "gained %.6f", g );
    check( g < 5.0 && g > 4.99, "the run approaches the cap and never passes it", why );
    check( total_cut > 0.0, "what the cap takes is counted", "nothing cut" );
    {
        double early = dxp_after_cap( 0.53, 4.0, 1.0, 5.0, 0.8, NULL );
        double later = dxp_after_cap( 0.53, 4.5, 1.0, 5.0, 0.8, NULL );

        check( early < 0.53 && later < early && later > 0.0,
               "the taper shrinks a kill as the run nears the cap", "not shrinking" );
    }
    paid = dxp_after_cap( 0.3, 3.9, 1.0, 5.0, 0.8, NULL );
    check( paid > 0.1 && paid < 0.3, "a kill crossing the taper is paid whole to 4.0, then less",
           "crossing wrong" );
    check( dxp_after_cap( 0.5, 5.0, 1.0, 5.0, 0.8, NULL ) == 0.0, "nothing at the cap",
           "paid at the cap" );
    check( fabs( dxp_after_cap( 2.0, 4.5, 3.0, 5.0, 1.0, NULL ) - 0.5 ) < 1e-9,
           "taper 1 is a hard cap", "hard cap wrong" );
    {
        double mean = ( dxp_gap_weight( 6, 10, DROLE_TRASH ) + dxp_gap_weight( 7, 10, DROLE_TRASH )
                      + dxp_gap_weight( 8, 10, DROLE_TRASH ) + dxp_gap_weight( 9, 10, DROLE_TRASH )
                      + dxp_gap_weight( 10, 10, DROLE_TRASH ) ) / 5.0;

        check( fabs( mean - 1.0 ) < 1e-9, "trash at the floor's spread averages one",
               "trash weight not normalised" );
        check( fabs( dxp_gap_weight( 10, 10, DROLE_BOSS ) - 1.0 ) < 1e-9
               && dxp_gap_weight( 10, 25, DROLE_BOSS ) == 0.0,
               "a boss at your level is one, far below you nothing", "boss weight wrong" );
    }
}

static void test_qp( void )
{
    int today = 0, paid = 0, i;

    check( dqp_below50( 1.0, 105, 0.71, false ) == 105, "105 a level below 50", "not 105" );
    check( dqp_below50( 1.2, 105, 0.71, false ) == 126, "a share of a level pays its share",
           "share wrong" );
    check( dqp_below50( 1.0, 105, 0.71, true ) == 75, "a remort is paid 0.71", "remort wrong" );
    check( dqp_below50( 0.0, 105, 0.71, false ) == 0, "no experience, no points", "paid for none" );
    for ( i = 0; i < 40; i++ )
        paid += dqp_hero_capped( 50, &today, 1000, 600 );
    check( paid == 1300, "the daily cap: 1000 whole, 600 at half, then nothing",
           "cap total wrong" );
    today = 990;
    check( dqp_hero_capped( 80, &today, 1000, 600 ) == 10 + 35 && today == 1070,
           "a payment straddling the cap is split", "split wrong" );
}

static void test_tuning( const char *path )
{
    char *text = read_file( path );
    DTUNE_TABLE *defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *over = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *eff = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu, built;
    char err[256] = "", dropped[256];
    uint32_t h1, h2;

    if ( text == NULL || defaults == NULL || over == NULL || eff == NULL )
    {
        check( 0, "the shipped tuning.dat reads", "no file" );
        return;
    }
    check( dtune_parse( defaults, text, err, sizeof(err) ), "the shipped tuning.dat reads", err );
    check( !strcmp( defaults->version, "11" ), "its version is 11", defaults->version );
    check( dtune_validate( defaults, &tu, err, sizeof(err) ), "the shipped tuning.dat is in range",
           err );
    dtune_builtin( &built );
    check( !memcmp( &tu, &built, sizeof(tu) ), "the built-in fallback is the shipped file",
           "they differ" );
    check( tu.level_offset[0] == 0 && tu.level_offset[1] == 0 && tu.level_offset[2] == 0
           && tu.level_offset[3] == 0, "loot.level_offset ships at zero", "not zero" );
    check( tu.floors_normal == 4 && tu.rooms_min == 20 && tu.rooms_max == 30
           && fabs( tu.cap_levels - 5.0 ) < 1e-9 && tu.qp_per_level == 105
           && tu.qp_daily_full == 1000 && tu.start_cooldown == 20,
           "the design's numbers", "a number differs" );
    check( dtune_find( defaults, "aim.power" ) != NULL && dtune_find( defaults, "weights.monk" ) != NULL,
           "wave B's rows are kept", "a row was lost" );

    /* Overrides are laid over the defaults; a stray key is dropped. */
    check( dtune_parse( over, "version 3\ntimers start_cooldown 20 limit_normal 90 "
                        "limit_hard 110 collapse_boss 10 collapse_empty 0\nno.such.key 4\n",
                        err, sizeof(err) ), "an overrides file reads", err );
    dtune_layer( eff, defaults, over, dropped, sizeof(dropped) );
    check( !strcmp( dropped, "no.such.key" ), "a key the defaults lack is dropped", dropped );
    check( dtune_validate( eff, &tu, err, sizeof(err) ) && tu.collapse_empty == 0
           && tu.collapse_boss == 10, "the override wins, the rest are the defaults'", err );
    h1 = dtune_hash( defaults );
    h2 = dtune_hash( eff );
    check( h1 != h2, "the hash moves with the numbers", "same hash" );
    check( h1 == dtune_hash( defaults ), "the hash is stable", "hash moved" );

    /* A bad overrides file is rejected as a whole. */
    dtune_parse( over, "timers start_cooldown 20 limit_normal 0 limit_hard 110 "
                       "collapse_boss 10 collapse_empty 5\n", err, sizeof(err) );
    dtune_layer( eff, defaults, over, dropped, sizeof(dropped) );
    check( !dtune_validate( eff, &tu, err, sizeof(err) ) && strstr( err, "limit_normal" ),
           "an override out of range is refused", err );
    dtune_parse( over, "rooms 25 22\n", err, sizeof(err) );
    dtune_layer( eff, defaults, over, dropped, sizeof(dropped) );
    check( !dtune_validate( eff, &tu, err, sizeof(err) ), "rooms upside down are refused", err );

    /* Broken files. */
    check( !dtune_parse( over, "rooms 20 30\nrooms 20 30\n", err, sizeof(err) ),
           "a key twice is refused", "accepted" );
    check( !dtune_parse( over, "rooms 20 $30\n", err, sizeof(err) ),
           "a stray character is refused", "accepted" );
    check( !dtune_parse( over, "rooms\n", err, sizeof(err) ), "a key alone is refused",
           "accepted" );
    {
        DTUNE_TABLE *cut = calloc( 1, sizeof(DTUNE_TABLE) );

        memcpy( cut, defaults, sizeof(*cut) );
        dtune_remove( cut, "xp.cap.levels" );
        check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "xp.cap.levels" ),
               "a missing row is refused", err );
        memcpy( cut, defaults, sizeof(*cut) );
        dtune_set( cut, "qp.hero", "floor abc", err, sizeof(err) );
        check( !dtune_validate( cut, &tu, err, sizeof(err) ), "a word for a number is refused",
               err );
        free( cut );
    }

    /* TUNE SET: a named field, or a whole row. */
    memcpy( eff, defaults, sizeof(*eff) );
    check( dtune_set( eff, "timers", "collapse_empty 1", err, sizeof(err) )
           && dtune_validate( eff, &tu, err, sizeof(err) ) && tu.collapse_empty == 1,
           "TUNE SET a field", err );
    check( !dtune_set( eff, "features", "vaults 1", err, sizeof(err) ),
           "TUNE SET with the wrong count is refused", "accepted" );
    check( dtune_set( eff, "rooms", "22 28", err, sizeof(err) )
           && dtune_validate( eff, &tu, err, sizeof(err) ) && tu.rooms_min == 22
           && tu.rooms_max == 28, "TUNE SET a whole row", err );
    check( !dtune_set( eff, "nothing", "1", err, sizeof(err) ), "TUNE SET an unknown key",
           "accepted" );
    free( text );
    free( defaults );
    free( over );
    free( eff );
}

/* Wave B's loot rows (read in dungeon_loot.c and dungeon_compare.c, not
   into DUNGEON_TUNING) are checked by dtune_validate too: finite, in
   range, and in order. */
static void test_loot_tuning( const char *path )
{
    static const struct { const char *key, *args, *says; } bad[] =
    {
        { "loot.trash", "chance inf", "loot.trash" },
        { "loot.trash", "chance nan", "loot.trash" },
        { "loot.trash", "chance -inf", "loot.trash" },
        { "loot.trash", "chance 1e999", "loot.trash" },
        { "loot.trash", "chance -1", "loot.trash" },
        { "loot.trash", "chance 101", "loot.trash" },
        { "loot.trash", "chance abc", "loot.trash" },
        { "loot.trash", "legendary -0.5", "loot.trash" },
        { "loot.trash.extra", "consumable inf", "loot.trash.extra" },
        { "tier.mini", "gem 1000", "tier.mini" },
        { "tier.mini", "epic 1e300x", "tier.mini" },
        { "tier.vault", "gem nan", "tier.vault" },
        { "tier.boss", "hard_epic -1", "tier.boss" },
        { "ceiling", "legendary 104 96", "ceiling" },
        { "ceiling", "rare 82 inf", "ceiling" },
        { "gem.allowance", "-6", "gem.allowance" },
        { "sockets", "weapon 0 1 1 2 2 9", "sockets" },
        { "sockets", "body 0 1 1 2 2 1.5", "sockets" },
        { "gems", "minlevel 1 6 12 18 24 30 36 42 48 5", "gems" },
        { "jeweler", "unsocket -5", "jeweler" },
        { "jeweler", "unsocket inf", "jeweler" },
        { "jeweler", "5", "jeweler" },
        { "cost.kills", "gem nan", "cost.kills" },
        { "cost.kills", "legendary 1e9", "cost.kills" },
        { "aim.offclass", "junk -10", "aim.offclass" },
        { "aim.gem", "class 150", "aim.gem" },
        { "weights.warrior", "hitroll inf", "weights.warrior" },
        { "weights.mage", "int -1", "weights.mage" },
        { "weights.all", "weapon_dice infx_damroll", "weights.all" },
        { "weights.all", "armour nan", "weights.all" },
        { "aim.base.thief", "dagger -75", "aim.base.thief" },
        { "aim.base.monk", "hands inf", "aim.base.monk" },
        { "aim.gem.mage", "sapphire nan", "aim.gem.mage" },
        /* Phase 2b: COMBINE's ladder, SALVAGE and the gem shop. */
        { "jeweler", "combine 2 4 7 10 15 20 30 45 5", "jeweler" },
        { "jeweler", "add_socket -60", "jeweler" },
        { "salvage", "rare 1.5 3", "salvage" },
        { "salvage", "epic 11 5", "salvage" },
        { "salvage", "junk 0 inf", "salvage" },
        { "salvage", "magic 0 -2", "salvage" },
        { "salvage", "legendary_up 4", "salvage" },
        { "gem.shop", "chipped 0.5", "gem.shop" },
        { "gem.shop", "flawed 1", "gem.shop" },
        { "gem.shop", "chipped nan", "gem.shop" },
    };
    static const struct { const char *key, *args; } good[] =
    {
        { "loot.trash", "chance 0" }, { "loot.trash", "chance 100" },
        { "jeweler", "unsocket 0" }, { "ceiling", "legendary 40 50" },
        { "tier.mini", "legendary 100" }, { "weights.all", "weapon_dice 0.25x_damroll" },
        { "sockets", "weapon 0 0 0 0 0 3" },
        { "salvage", "legendary 3 8" }, { "salvage", "junk 0 0" },
        { "gem.shop", "chipped 1" }, { "jeweler", "combine 0 0 0 0 0 0 0 0 0" },
    };
    char *text = read_file( path );
    DTUNE_TABLE *defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *cut = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char err[256] = "", name[160];
    size_t i;
    int refused = 0, kept = 0;

    if ( text == NULL || defaults == NULL || cut == NULL
    ||   !dtune_parse( defaults, text, err, sizeof(err) ) )
    {
        check( 0, "wave B's numbers are checked", "no tuning file" );
        free( text );
        free( defaults );
        free( cut );
        return;
    }
    for ( i = 0; i < sizeof(bad) / sizeof(bad[0]); i++ )
    {
        memcpy( cut, defaults, sizeof(*cut) );
        snprintf( name, sizeof(name), "refused: %s %s", bad[i].key, bad[i].args );
        if ( !dtune_set( cut, bad[i].key, bad[i].args, err, sizeof(err) ) )
        {
            check( 0, name, err );      /* the case itself is wrong */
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
           "wave B's malformed, negative, oversized and inf/nan numbers are refused", "see above" );
    check( kept == (int) ( sizeof(good) / sizeof(good[0]) ),
           "wave B's numbers in range are kept", "see above" );
    /* A missing wave B row is refused like an older one. */
    memcpy( cut, defaults, sizeof(*cut) );
    dtune_remove( cut, "jeweler" );
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "jeweler" ) != NULL,
           "a missing wave B row is refused", err );
    memcpy( cut, defaults, sizeof(*cut) );
    dtune_remove( cut, "salvage" );
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "salvage" ) != NULL,
           "a missing phase 2b row is refused", err );
    free( text );
    free( defaults );
    free( cut );
}

int main( int argc, char **argv )
{
    test_layouts();
    test_reproduce();
    test_cap();
    test_qp();
    test_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_loot_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    printf( "%d failure%s\n", failures, failures == 1 ? "" : "s" );
    return failures == 0 ? 0 : 1;
}
