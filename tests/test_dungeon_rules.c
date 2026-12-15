/*
 * The dungeons' arithmetic on its own (src/dungeon_rules.c), driven by
 * tests/test_dungeon_core.py: cc -I src this.c src/dungeon_rules.c
 * src/dungeon_tiers_rules.c -lm (dtune_validate checks the Nightmare rows),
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
    DLAYOUT_PARAMS p;

    /* Wave A's numbers; no shape weights or secret chance (Dec 2026's
       fields, all 0): the classic floor, as these checks always knew it. */
    memset( &p, 0, sizeof(p) );
    p.rooms_min = 20;
    p.rooms_max = 30;
    p.vaults_min = 1;
    p.vaults_max = 2;
    p.shrine_pct = 50;
    p.traps_min = 1;
    p.traps_max = 2;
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
    paid = dxp_after_cap( 0.5, 12.0, 1.0, 0.0, 0.8, &cut );
    check( fabs( paid - 0.5 ) < 1e-9 && fabs( cut ) < 1e-9,
           "cap 0 is uncapped at any level gained", "capped when cap is 0" );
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

    check( dqp_below50( 1.0, 185, 0.71, false ) == 185, "185 a level below 50", "not 185" );
    check( dqp_below50( 1.2, 185, 0.71, false ) == 222, "a share of a level pays its share",
           "share wrong" );
    check( dqp_below50( 1.0, 185, 0.71, true ) == 131, "a remort is paid 0.71", "remort wrong" );
    check( dqp_below50( 0.0, 185, 0.71, false ) == 0, "no experience, no points", "paid for none" );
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
    check( !strcmp( defaults->version, "17" ), "its version is 17", defaults->version );
    check( dtune_validate( defaults, &tu, err, sizeof(err) ), "the shipped tuning.dat is in range",
           err );
    dtune_builtin( &built );
    check( !memcmp( &tu, &built, sizeof(tu) ), "the built-in fallback is the shipped file",
           "they differ" );
    /* At 50+ a guardian pays a quest x 0.3 x (floor + 2), by mode (owner,
       Dec 11, 2026): Hard level with questing, Normal under, Nightmare over. */
    check( dqp_hero_step( &tu, 1, true, 0 ) == 27 && dqp_hero_step( &tu, 5, true, 0 ) == 63,
           "Hard: 27 for floor 1, 63 for the boss of five", "Hard steps wrong" );
    {
        int f, hard = 0, normal = 0, nm1 = 0, nm10 = 0;

        for ( f = 1; f <= 5; f++ )
        {
            hard += dqp_hero_step( &tu, f, true, 0 );
            nm1 += dqp_hero_step( &tu, f, true, 1 );
            nm10 += dqp_hero_step( &tu, f, true, 10 );
        }
        for ( f = 1; f <= 4; f++ )
            normal += dqp_hero_step( &tu, f, false, 0 );
        check( hard == 225 && normal == 97 && nm1 == 293 && nm10 == 394,
               "a run: Hard 225, Normal 97, Nightmare 293 at tier 1 and 394 at 10",
               "run totals wrong" );
    }
    check( dqp_hero_step( &tu, 0, true, 0 ) == 0, "no floor 0", "paid floor 0" );
    check( tu.level_offset[0] == 0 && tu.level_offset[1] == 0 && tu.level_offset[2] == 0
           && tu.level_offset[3] == 0, "loot.level_offset ships at zero", "not zero" );
    check( tu.floors_normal == 4 && tu.rooms_min == 20 && tu.rooms_max == 30
           && fabs( tu.cap_levels ) < 1e-9 && tu.qp_per_level == 185
           && tu.qp_daily_full == 1000 && tu.start_cooldown == 20,
           "the design's numbers", "a number differs" );
    /* Dec 6, 2026: Hard pays 1.25x Normal's levels, and a Nightmare tier 3%
       more, at most 1.3x. Dec 15, 2026: both caps ship at 0 (uncapped). */
    check( fabs( tu.run_levels_hard - 1.25 * tu.run_levels_normal ) < 1e-9
           && fabs( tu.run_hero_hard - 1.4 * tu.run_hero_normal ) < 1e-9
           && fabs( tu.cap_hard ) < 1e-9
           && fabs( tu.nm_xp_per - 0.03 ) < 1e-9 && fabs( tu.nm_xp_cap - 1.3 ) < 1e-9,
           "Hard and Nightmare pay more", "a number differs" );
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
        dtune_set( cut, "qp.hero", "quest abc", err, sizeof(err) );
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

/* ------------------------------------------------------------ phase 2a */

/* Every theme the shipped themes row names: it reads, and across 1,000
   seeds every floor of a Normal (4) and a Hard (5) run is reachable and
   every room gets its title and words from the theme. */
static void test_themes( const char *tuning_path )
{
    char *text = read_file( tuning_path ), dir[512], why[300] = "", err[256] = "";
    DTUNE_TABLE *t = calloc( 1, sizeof(DTUNE_TABLE) );
    const DTUNE_ROW *row;
    const char *slash = strrchr( tuning_path, '/' );
    int k, themes = 0, bad = 0;

    if ( text == NULL || t == NULL || !dtune_parse( t, text, err, sizeof(err) )
    ||   ( row = dtune_find( t, "themes" ) ) == NULL )
    {
        check( 0, "every theme reads", "no themes row" );
        free( text );
        free( t );
        return;
    }
    snprintf( dir, sizeof(dir), "%.*s", slash != NULL ? (int) ( slash - tuning_path ) : 1,
              slash != NULL ? tuning_path : "." );
    for ( k = 0; k + 1 < row->ntok && !bad; k += 2 )
    {
        char path[700], *body;
        DTHEME_TEXT th;
        DLAYOUT_PARAMS p = params();
        int seed, floor, mode;

        snprintf( path, sizeof(path), "%s/themes/%s.dat", dir, row->tok[k] );
        if ( ( body = read_file( path ) ) == NULL || !dtheme_parse( &th, body, err, sizeof(err) ) )
        {
            snprintf( why, sizeof(why), "%s: %s", row->tok[k], body == NULL ? "no file" : err );
            bad = 1;
            free( body );
            break;
        }
        free( body );
        themes++;
        if ( strstr( th.text[DFEAT_SHRINE], "(DUNGEON SHRINE)" ) == NULL || th.pose.n == 0
        ||   th.kinds.n == 0 || th.names.n < 3 || th.detail.n < 6 || th.open.n < 6 )
        {
            snprintf( why, sizeof(why), "%s: thin, or no SHRINE word or #POSE", row->tok[k] );
            bad = 1;
        }
        for ( mode = 0; mode < 2 && !bad; mode++ )
            for ( seed = 1; seed <= 1000 && !bad; seed++ )
            {
                int floors = mode == 0 ? 4 : 5;

                for ( floor = 0; floor < floors && !bad; floor++ )
                {
                    DLAYOUT l;
                    DRNG r;
                    bool last = floor == floors - 1;
                    int i;

                    if ( !dlayout_generate( &l, (uint32_t) seed, floor, last, &p )
                    ||   !dlayout_reachable( &l ) )
                    {
                        snprintf( why, sizeof(why), "%s seed %d floor %d: unreachable",
                                  row->tok[k], seed, floor );
                        bad = 1;
                        break;
                    }
                    drng_seed( &r, (uint32_t) seed, DRNG_ENEMIES, (uint32_t) floor );
                    for ( i = 0; i < l.count; i++ )
                    {
                        const char *title = NULL;
                        char words[1024];

                        dtheme_room( &th, l.room[i].feature, last, &r, &title, words,
                                     sizeof(words) );
                        if ( title == NULL || title[0] == '\0' || strlen( words ) < 20
                        ||   ( last && i == l.stairs && strcmp( title, th.title[DTHEME_BOSS] ) ) )
                        {
                            snprintf( why, sizeof(why), "%s seed %d floor %d room %d: no words",
                                      row->tok[k], seed, floor, i );
                            bad = 1;
                            break;
                        }
                    }
                }
            }
        dtheme_free( &th );
    }
    check( !bad && themes >= 5, "every theme reachable and worded across 1000 seeds", why );

    /* The draw: by weight, only the weighted, every one in its turn. */
    {
        static const char *const keys[] = { "crypt", "cave", "frost", "ember", "drowned" };
        int seen[5] = { 0 }, seed, i, never = 0;

        for ( seed = 1; seed <= 5000; seed++ )
        {
            int pick = dtheme_pick( t, (uint32_t) seed, keys, 5 );

            if ( pick >= 0 )
                seen[pick]++;
        }
        for ( i = 0; i < 5; i++ )
            if ( seen[i] < 800 || seen[i] > 1200 )
                never = 1;
        check( !never && dtheme_pick( t, 77, keys, 5 ) == dtheme_pick( t, 77, keys, 5 ),
               "each theme drawn about a fifth of the time, the same for a seed",
               "uneven or unstable" );
        dtune_set( t, "themes", "crypt 0", err, sizeof(err) );
        dtune_set( t, "themes", "frost 0", err, sizeof(err) );
        dtune_set( t, "themes", "ember 0", err, sizeof(err) );
        dtune_set( t, "themes", "drowned 0", err, sizeof(err) );
        for ( seed = 1, never = 0; seed <= 500; seed++ )
            if ( dtheme_pick( t, (uint32_t) seed, keys, 5 ) != 1 )
                never = 1;
        check( !never, "a weight of 0 never comes up", "it did" );
        check( dtheme_pick( t, 5, keys + 2, 3 ) == -1, "no weighted theme loaded: none", "one" );
        check( dtheme_pick( t, 5, keys, 2 ) == 1, "a theme the row weighs, among those loaded",
               "another" );
    }
    {
        DTHEME_TEXT th;
        const char *mini = "#NAMES\nA\n#OPEN\nB\n#DETAIL\nC c c c c c c c c c c.\n#RACES\nundead\n"
                           "#KINDS\nghoul wolf\n#NOT\nsnail\n#BOSSNAME\nD\n#EPITHET\nE\n"
                           "#FEATURES\nentry|a|b\nstairs|a|b\nguard|a|b\nboss|a|b\nvault|a|b\n"
                           "shrine|a|b\ntrap|a|b\n";

        check( dtheme_parse( &th, mini, err, sizeof(err) ), "a small theme reads", err );
        check( dtheme_look_fits( &th, "the ghoul" ) && dtheme_look_fits( &th, "A Grey WOLF" )
               && !dtheme_look_fits( &th, "the ghoul of Platus" )
               && !dtheme_look_fits( &th, "the wolf snail" ) && !dtheme_look_fits( &th, "a bat" ),
               "a look fits by #KINDS, never by #NOT or a name", "wrong fit" );
        dtheme_free( &th );
        check( !dtheme_parse( &th, "#NAMES\nA\n#FEATURES\nentry|a|b\n", err, sizeof(err) ),
               "a theme missing a section or a feature is refused", "accepted" );
        check( !dtheme_parse( &th, "#FEATURES\nporch|a|b\n", err, sizeof(err) ),
               "an unknown feature is refused", "accepted" );
        check( dtheme_key_ok( "drowned" ) && !dtheme_key_ok( ".." ) && !dtheme_key_ok( "Cave" )
               && !dtheme_key_ok( "" ) && !dtheme_key_ok( "abcdefghijklmnop" ),
               "theme keys are lower-case words", "a bad key passed" );
    }
    free( text );
    free( t );
}

/* The boss's affixes: as many as its level gives, distinct, by weight. */
static void test_affixes( void )
{
    DUNGEON_TUNING tu;
    int out[DAFFIX_N], seed, n, i, j, bad = 0, counts[DAFFIX_N] = { 0 };
    char why[160] = "";

    dtune_builtin( &tu );
    check( dboss_affix_count( &tu, 5 ) == 1 && dboss_affix_count( &tu, 19 ) == 1
           && dboss_affix_count( &tu, 20 ) == 2 && dboss_affix_count( &tu, 39 ) == 2
           && dboss_affix_count( &tu, 40 ) == 3 && dboss_affix_count( &tu, 62 ) == 3,
           "one affix below 20, two from 20, three from 40", "wrong count" );
    for ( seed = 1; seed <= 3000 && !bad; seed++ )
    {
        int level = 1 + seed % 62;

        n = dboss_affix_roll( &tu, (uint32_t) seed, level, out );
        if ( n != dboss_affix_count( &tu, level ) )
            bad = 1;
        for ( i = 0; i < n; i++ )
        {
            if ( out[i] < 0 || out[i] >= DAFFIX_N )
                bad = 1;
            else
                counts[out[i]]++;
            for ( j = 0; j < i; j++ )
                if ( out[i] == out[j] )
                    bad = 1;
        }
        if ( bad )
            snprintf( why, sizeof(why), "seed %d level %d: %d affixes", seed, level, n );
    }
    for ( i = 0; i < DAFFIX_N; i++ )
        if ( counts[i] < 800 )
            bad = 1;
    check( !bad, "boss affixes roll distinct, as many as the level gives, all six about evenly",
           why );
    {
        int a[DAFFIX_N], b[DAFFIX_N], na = dboss_affix_roll( &tu, 4242, 45, a );
        int nb = dboss_affix_roll( &tu, 4242, 45, b );

        check( na == nb && !memcmp( a, b, sizeof(int) * (size_t) na ),
               "a seed rolls the same affixes", "differ" );
    }
    for ( i = 0; i < DAFFIX_N; i++ )
        tu.affix_weight[i] = 0;
    tu.affix_weight[DAFFIX_VAMPIRIC] = 1;
    n = dboss_affix_roll( &tu, 9, 50, out );
    check( n == 1 && out[0] == DAFFIX_VAMPIRIC, "a weight of 0 never rolls: fewer when "
           "fewer are weighted", "wrong roll" );
    check( !strcmp( daffix_name( DAFFIX_FIRE ), "Fire Enchanted" )
           && !strcmp( daffix_key( DAFFIX_FRENZIED ), "frenzied" ), "the affixes' names",
           "wrong name" );
}

static int near( double a, double b )
{
    return fabs( a - b ) < 1e-9;
}

/* Party scaling at 1, 2 and 4, its caps, gear and Hard on top. */
static void test_party( void )
{
    DUNGEON_TUNING tu;
    double hp, dmg;
    int ok = 1;

    dtune_builtin( &tu );
    dscale_enemy( &tu, DROLE_TRASH, 1, 0.0, false, &hp, &dmg );
    ok &= near( hp, 1.0 ) && near( dmg, 1.0 );
    dscale_enemy( &tu, DROLE_TRASH, 2, 0.0, false, &hp, &dmg );
    ok &= near( hp, 1.4 ) && near( dmg, 1.0 );
    dscale_enemy( &tu, DROLE_TRASH, 4, 0.0, false, &hp, &dmg );
    ok &= near( hp, 2.2 ) && near( dmg, 1.0 );
    dscale_enemy( &tu, DROLE_BOSS, 1, 0.0, false, &hp, &dmg );
    ok &= near( hp, 1.0 ) && near( dmg, 1.0 );
    dscale_enemy( &tu, DROLE_BOSS, 2, 0.0, false, &hp, &dmg );
    ok &= near( hp, 1.6 ) && near( dmg, 1.1 );
    dscale_enemy( &tu, DROLE_MINI, 4, 0.0, false, &hp, &dmg );
    ok &= near( hp, 2.8 ) && near( dmg, 1.3 );
    check( ok, "party scaling at 1, 2 and 4", "wrong multiplier" );

    tu.party_cap_hp = 2.5;
    tu.party_cap_dmg = 1.2;
    dscale_enemy( &tu, DROLE_BOSS, 4, 0.0, false, &hp, &dmg );
    check( near( hp, 2.5 ) && near( dmg, 1.2 ), "party scaling held under party.cap", "uncapped" );
    dscale_enemy( &tu, DROLE_BOSS, 9, 0.0, false, &hp, &dmg );
    check( near( hp, 2.5 ), "a party past four counts as four", "more" );

    dtune_builtin( &tu );
    dscale_enemy( &tu, DROLE_BOSS, 4, 1.0, false, &hp, &dmg );
    ok = near( hp, 2.8 * 1.15 ) && near( dmg, 1.3 * 1.10 );
    dscale_enemy( &tu, DROLE_TRASH, 2, 0.5, true, &hp, &dmg );
    ok &= near( hp, 1.4 * 1.075 * 1.4 ) && near( dmg, 1.0 * 1.05 );
    dscale_enemy( &tu, DROLE_ADD, 1, 3.0, false, &hp, &dmg );   /* g past 1 held at 1 */
    ok &= near( hp, 1.15 ) && near( dmg, 1.10 );
    check( ok, "party scaling composed with gear scaling and Hard mode", "wrong product" );
    dscale_enemy( &tu, DROLE_TRASH, 1, 0.0, true, &hp, &dmg );
    check( near( hp, DSCALE_HARD_SOLO_HP ), "Hard alone: its own, smaller hit points", "hard.hp" );

    /* High levels' hit points tapered, nothing at 30 and below. */
    ok = near( dscale_level_taper( 10, DROLE_TRASH ), 1.0 )
      && near( dscale_level_taper( 30, DROLE_BOSS ), 1.0 )
      && near( dscale_level_taper( 40, DROLE_TRASH ), ( 1.0 + DSCALE_TAPER_TRASH ) / 2.0 )
      && near( dscale_level_taper( 40, DROLE_MINI ), ( 1.0 + DSCALE_TAPER_BIG ) / 2.0 )
      && near( dscale_level_taper( 50, DROLE_ADD ), DSCALE_TAPER_TRASH )
      && near( dscale_level_taper( 90, DROLE_BOSS ), DSCALE_TAPER_BIG );
    check( ok, "high levels' hit points tapered from 30 to 50", "wrong taper" );

    /* A normal run's first floor is plain; Hard's and deeper floors still
       roll (owner, Dec 4, 2026). */
    {
        int s, plain = 1, hard_any = 0, later_any = 0;

        for ( s = 1; s <= 400; s++ )
        {
            if ( dmod_roll( &tu, (uint32_t) s, 0, false ) != DMOD_NONE )
                plain = 0;
            if ( dmod_roll( &tu, (uint32_t) s, 0, true ) != DMOD_NONE )
                hard_any = 1;
            if ( dmod_roll( &tu, (uint32_t) s, 1, false ) != DMOD_NONE )
                later_any = 1;
        }
        check( plain && hard_any && later_any, "a normal run's first floor rolls no modifier",
               "rolled one" );
    }
}

/* The new keys are checked like the old: finite, in range, in order. */
static void test_phase2a_tuning( const char *path )
{
    static const struct { const char *key, *args, *says; } bad[] =
    {
        { "party.dmg", "boss inf", "party.dmg" }, { "party.dmg", "trash -0.1", "party.dmg" },
        { "party.dmg", "boss nan", "party.dmg" }, { "party.cap", "hp 0.5", "party.cap" },
        { "party.cap", "dmg 1e999", "party.cap" }, { "party.cap", "hp abc", "party.cap" },
        { "boss.affixes", "count 1 2 7", "boss.affixes" },
        { "boss.affixes", "count 3 2 1", "boss.affixes" },
        { "boss.affixes", "levels 1 40 20", "boss.affixes" },
        { "boss.affixes", "levels 1 20 40.5", "boss.affixes" },
        { "boss.affix.weight", "fire -1", "boss.affix.weight" },
        { "boss.affix.weight", "summoner inf", "boss.affix.weight" },
        { "affix.strong", "dmg 0.5", "affix.strong" }, { "affix.strong", "dmg 9", "affix.strong" },
        { "affix.stoneskin", "resist 2", "affix.stoneskin" },
        { "affix.fire", "every 0", "affix.fire" }, { "affix.fire", "burst nan", "affix.fire" },
        { "affix.vampiric", "heal -1", "affix.vampiric" },
        { "affix.summoner", "max 9", "affix.summoner" }, { "affix.summoner", "hp 0", "affix.summoner" },
        { "affix.frenzied", "blows 4", "affix.frenzied" },
        { "affix.frenzied", "below 101", "affix.frenzied" },
        { "themes", "crypt -1", "themes" }, { "themes", "cave inf", "themes" },
        { "themes", "frost nan", "themes" }, { "themes", "drowned 5000", "themes" },
        { "themes", "ember x", "themes" }, { "themes", "Cave 1", "themes" },
        { "themes", "lair 1 den", "themes" }, { "themes", "x9 1", "themes" },
    };
    static const struct { const char *key, *args; } good[] =
    {
        { "party.cap", "hp 1" }, { "boss.affixes", "count 0 0 0" },
        { "boss.affix.weight", "strong 0" }, { "themes", "crypt 1" },
        { "themes", "cave 5" }, { "affix.frenzied", "blows 0" }, { "themes", "crypt 0" },
    };
    char *text = read_file( path );
    DTUNE_TABLE *defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *cut = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char err[256] = "", name[200];
    size_t i;
    int refused = 0, kept = 0;

    if ( text == NULL || defaults == NULL || cut == NULL
    ||   !dtune_parse( defaults, text, err, sizeof(err) ) )
    {
        check( 0, "phase 2a's numbers are checked", "no tuning file" );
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
           "phase 2a's bad keys are refused", "see above" );
    check( kept == (int) ( sizeof(good) / sizeof(good[0]) ), "phase 2a's keys in range are kept",
           "see above" );
    memcpy( cut, defaults, sizeof(*cut) );
    for ( i = 0; i < 10; i++ )
    {
        static const char *const zero[] = { "crypt 0", "cave 0", "frost 0", "ember 0",
                                            "drowned 0", "fungal 0", "forge 0", "jungle 0",
                                            "bandit 0", "void 0" };

        dtune_set( cut, "themes", zero[i], err, sizeof(err) );
    }
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "themes" ) != NULL,
           "themes with every weight 0 are refused", err );
    memcpy( cut, defaults, sizeof(*cut) );
    dtune_remove( cut, "themes" );
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "themes" ) != NULL,
           "a missing themes row is refused", err );
    /* An overrides file from before phase 2a lays over the new defaults. */
    {
        DTUNE_TABLE *over = calloc( 1, sizeof(DTUNE_TABLE) ), *eff = calloc( 1, sizeof(DTUNE_TABLE) );
        char dropped[64];

        dtune_parse( over, "version 4\nparty trash_hp 0.5 boss_hp 0.6 extra_mobs 0.5\n", err,
                     sizeof(err) );
        dtune_layer( eff, defaults, over, dropped, sizeof(dropped) );
        check( dtune_validate( eff, &tu, err, sizeof(err) ) && near( tu.party_trash_hp, 0.5 )
               && near( tu.party_boss_dmg, 0.1 ), "an older overrides file still lays over", err );
        free( over );
        free( eff );
    }
    free( text );
    free( defaults );
    free( cut );
}

/* ------------------------------------------------- five more themes */

/* Every theme of the themes row: three to five bosses, each drawn in its
   turn; two or three uniques, each one that reads; and the five new ones
   among them. */
static void test_more_themes( const char *tuning_path )
{
    static const char *const fresh[] = { "fungal", "forge", "jungle", "bandit", "void" };
    char *text = read_file( tuning_path ), dir[512], why[300] = "", err[256] = "";
    DTUNE_TABLE *t = calloc( 1, sizeof(DTUNE_TABLE) );
    const DTUNE_ROW *row;
    const char *slash = strrchr( tuning_path, '/' );
    int k, bad = 0, themes = 0, found = 0;
    size_t i;

    if ( text == NULL || t == NULL || !dtune_parse( t, text, err, sizeof(err) )
    ||   ( row = dtune_find( t, "themes" ) ) == NULL )
    {
        check( 0, "every theme has its bosses and uniques", "no themes row" );
        free( text );
        free( t );
        return;
    }
    snprintf( dir, sizeof(dir), "%.*s", slash != NULL ? (int) ( slash - tuning_path ) : 1,
              slash != NULL ? tuning_path : "." );
    for ( i = 0; i < sizeof(fresh) / sizeof(fresh[0]); i++ )
        for ( k = 0; k + 1 < row->ntok; k += 2 )
            if ( !strcmp( row->tok[k], fresh[i] ) && strtod( row->tok[k + 1], NULL ) > 0 )
                found++;
    check( found == 5, "the five new themes are weighted in the themes row", "one is missing" );
    for ( k = 0; k + 1 < row->ntok && !bad; k += 2 )
    {
        char path[700], *body, name[DTHEME_BOSS_NAME];
        DTHEME_TEXT th;
        int seen[DTHEME_WORDS] = { 0 }, seed, j;

        snprintf( path, sizeof(path), "%s/themes/%s.dat", dir, row->tok[k] );
        if ( ( body = read_file( path ) ) == NULL || !dtheme_parse( &th, body, err, sizeof(err) ) )
        {
            snprintf( why, sizeof(why), "%s: %s", row->tok[k], body == NULL ? "no file" : err );
            bad = 1;
            free( body );
            break;
        }
        free( body );
        themes++;
        if ( th.bosses.n < 3 || th.bosses.n > 5 || th.uniques.n < 2 || th.uniques.n > 3
        ||   th.pose.n == 0 )
        {
            snprintf( why, sizeof(why), "%s: %d bosses, %d uniques", row->tok[k], th.bosses.n,
                      th.uniques.n );
            bad = 1;
        }
        for ( seed = 1; seed <= 400 && !bad; seed++ )
        {
            DRNG r;
            int pick;

            drng_seed( &r, (uint32_t) seed, DRNG_ENEMIES, 999 );
            drng_range( &r, 0, th.names.n - 1 );    /* the run's name first, as the game */
            pick = dtheme_boss_pick( &th, &r, name, sizeof(name) );
            if ( pick < 0 || pick >= th.bosses.n || strlen( name ) < 4 )
            {
                snprintf( why, sizeof(why), "%s seed %d: boss %d", row->tok[k], seed, pick );
                bad = 1;
            }
            else
                seen[pick]++;
        }
        for ( j = 0; j < th.bosses.n && !bad; j++ )
            if ( seen[j] == 0 )
            {
                snprintf( why, sizeof(why), "%s: boss %d never drawn", row->tok[k], j );
                bad = 1;
            }
        for ( j = 0; j < th.uniques.n && !bad; j++ )
        {
            DUNIQUE u;

            if ( !dunique_split( th.uniques.s[j], &u, err, sizeof(err) ) )
            {
                snprintf( why, sizeof(why), "%s unique %d: %s", row->tok[k], j, err );
                bad = 1;
            }
        }
        dtheme_free( &th );
    }
    check( !bad && themes >= 10, "every theme has three to five bosses and two or three uniques",
           why );
    free( text );
    free( t );
}

/* A floor's unique: at the chance asked, never twice in a run, never more
   than max, the same for a seed. */
static void test_uniques( void )
{
    int seed, f, hits = 0, rolls = 0, twice = 0, over = 0, unstable = 0, room_bad = 0;
    int zero = 0, full = 0;
    DUNIQUE u;
    DTHEME_TEXT th;
    char err[256];

    for ( seed = 1; seed <= 4000; seed++ )
    {
        uint32_t seen = 0;
        int count = 0;

        for ( f = 0; f < 5; f++ )
        {
            int room, again, pick = dunique_roll( (uint32_t) seed, f, 10, 5, 0, 0, 3, 20, &room );

            rolls++;
            if ( pick >= 0 )
            {
                hits++;
                if ( room < 0 || room >= 20 )
                    room_bad = 1;
            }
            again = dunique_roll( (uint32_t) seed, f, 10, 5, 0, 0, 3, 20, &room );
            if ( again != pick )
                unstable = 1;
            /* A whole run at chance 100: one a floor until the pool or
               max runs out, never the same twice. */
            pick = dunique_roll( (uint32_t) seed, f, 100, 2, count, seen, 3, 20, &room );
            if ( pick >= 0 )
            {
                if ( seen & ( 1u << pick ) )
                    twice = 1;
                seen |= 1u << pick;
                count++;
            }
            if ( dunique_roll( (uint32_t) seed, f, 0, 5, 0, 0, 3, 20, &room ) >= 0 )
                zero = 1;
        }
        if ( count > 2 )
            over = 1;
        if ( count == 2 )
            full++;
    }
    {
        char why[120];

        snprintf( why, sizeof(why), "%d of %d floors", hits, rolls );
        check( hits * 100 >= rolls * 8 && hits * 100 <= rolls * 12,
               "uniques come at the chance asked (10 in a hundred)", why );
    }
    check( !twice && !over && full == 4000, "a unique never twice in a run, never past max",
           "repeated or over" );
    check( !zero, "a chance of 0 brings none", "one came" );
    check( !unstable && !room_bad, "a seed's unique is the same, in one of its rooms",
           "unstable" );
    {
        uint32_t all = 0;
        int pick;

        for ( pick = 0; pick < 3; pick++ )
            all |= 1u << pick;
        check( dunique_roll( 7, 0, 100, 5, 0, all, 3, 20, NULL ) < 0
               && dunique_roll( 7, 0, 100, 5, 0, 0, 0, 20, NULL ) < 0,
               "no unique once all are met, or for a theme with none", "one came" );
    }

    /* The lines: what reads and what is refused. */
    check( dunique_split( "ilka spore|Ilka|Ilka drifts here on spores.|spell:faerie_fire|"
                          "$n points at $N!", &u, err, sizeof(err) )
           && u.kind == DUNIQUE_SPELL && !strcmp( u.arg, "faerie fire" )
           && dunique_split( "a|B|B stands here quietly.|burst:frost|$n breathes frost!", &u, err,
                             sizeof(err) ) && u.kind == DUNIQUE_BURST
           && dunique_split( "a|B|B stands here quietly.|drain|$n drinks from $N!", &u, err,
                             sizeof(err) ) && u.kind == DUNIQUE_DRAIN
           && dunique_split( "a|B|B stands here quietly.|frenzy|$n goes wild!", &u, err,
                             sizeof(err) ) && u.kind == DUNIQUE_FRENZY
           && dunique_spell_self( "stone skin" ) && !dunique_spell_self( "poison" ),
           "a unique's line reads: spell, burst, drain, frenzy", err );
    {
        static const char *const refused[] =
        {
            "a|B|B stands here quietly.|spell:teleport|$n waves!",
            "a|B|B stands here quietly.|spell:energy_drain|$n waves!",
            "a|B|B stands here quietly.|spell:maze|$n waves!",
            "a|B|B stands here quietly.|burst:water|$n waves!",
            "a|B|B stands here quietly.|sing|$n waves!",
            "a|B|B stands here quietly.|frenzy|Nobody waves!",
            "a|B|B stands here quietly.|frenzy|$n waves at $r!",
            "a|B|B stands here quietly.|frenzy",
            "A Capital|B|B stands here quietly.|frenzy|$n waves!",
            "a|B|B stands here|frenzy|$n waves!",
            "a|{RB|B stands here quietly.|frenzy|$n waves!",
            "a|B|B stands here quietly.|frenzy|$n waves!|extra",
        };
        size_t i;
        int kept = 0;

        for ( i = 0; i < sizeof(refused) / sizeof(refused[0]); i++ )
            if ( dunique_split( refused[i], &u, err, sizeof(err) ) )
            {
                printf( "  kept: %s\n", refused[i] );
                kept++;
            }
        check( kept == 0, "a bad unique line is refused (spell, burst, ability, $ codes, shape)",
               "one was kept" );
    }
    {
        char name[DTHEME_BOSS_NAME], flavour[DTHEME_FLAVOUR];
        const char *base = "#NAMES\nA\n#OPEN\nB\n#DETAIL\nC c c c c c c c c c c.\n#RACES\nundead\n"
                           "#FEATURES\nentry|a|b\nstairs|a|b\nguard|a|b\nboss|a|b\nvault|a|b\n"
                           "shrine|a|b\ntrap|a|b\n";
        char buf[2048];

        check( dtheme_boss_split( "Morthal|the Hollow King|He would not be buried.", name,
                                  sizeof(name), flavour, sizeof(flavour) )
               && !strcmp( name, "Morthal the Hollow King" )
               && !dtheme_boss_split( "Morthal|the Hollow King", name, sizeof(name), flavour,
                                      sizeof(flavour) )
               && !dtheme_boss_split( "Morthal|the Hollow King|no stop", name, sizeof(name),
                                      flavour, sizeof(flavour) )
               && !dtheme_boss_split( "Morthalmorthalmorthalmorthal|the Hollow King of the Very "
                                      "Long Name|He would not be buried.", name, sizeof(name),
                                      flavour, sizeof(flavour) ),
               "a boss line reads, and a short or too long one is refused", "wrong" );
        snprintf( buf, sizeof(buf), "%s", base );
        check( !dtheme_parse( &th, buf, err, sizeof(err) ) && strstr( err, "#BOSSES" ) != NULL,
               "a theme with no boss at all is refused", err );
        snprintf( buf, sizeof(buf), "%s#BOSSES\nD|E|He waits below.\n#UNIQUES\n"
                  "a|B|B stands here quietly.|spell:teleport|$n waves!\n", base );
        check( !dtheme_parse( &th, buf, err, sizeof(err) ) && strstr( err, "#UNIQUES" ) != NULL,
               "a theme with a bad unique is refused", err );
        snprintf( buf, sizeof(buf), "%s#BOSSES\nD|E|He waits below.\n", base );
        if ( dtheme_parse( &th, buf, err, sizeof(err) ) )
        {
            check( th.bosses.n == 1 && th.uniques.n == 0, "a theme with no uniques reads",
                   "wrong counts" );
            dtheme_free( &th );
        }
        else
            check( 0, "a theme with no uniques reads", err );
    }
}

/* The uniques row: its numbers checked, the row required. */
static void test_unique_tuning( const char *path )
{
    static const char *const bad[] =
    {
        "chance -1", "chance 101", "chance 2.5", "chance nan", "chance inf", "max 6", "max -1",
        "every 0", "every 21", "every 1e999", "chance x",
    };
    static const char *const good[] = { "chance 0", "chance 100", "max 0", "max 5", "every 1" };
    char *text = read_file( path );
    DTUNE_TABLE *defaults = calloc( 1, sizeof(DTUNE_TABLE) );
    DTUNE_TABLE *cut = calloc( 1, sizeof(DTUNE_TABLE) );
    DUNGEON_TUNING tu;
    char err[256] = "";
    size_t i;
    int refused = 0, kept = 0;

    if ( text == NULL || defaults == NULL || cut == NULL
    ||   !dtune_parse( defaults, text, err, sizeof(err) ) )
    {
        check( 0, "the uniques row is checked", "no tuning file" );
        free( text );
        free( defaults );
        free( cut );
        return;
    }
    check( dtune_validate( defaults, &tu, err, sizeof(err) ) && tu.unique_chance == 10
           && tu.unique_max == 2 && tu.unique_every == 3, "the shipped uniques row reads", err );
    for ( i = 0; i < sizeof(bad) / sizeof(bad[0]); i++ )
    {
        memcpy( cut, defaults, sizeof(*cut) );
        if ( dtune_set( cut, "uniques", bad[i], err, sizeof(err) )
        &&   !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "uniques" ) != NULL )
            refused++;
        else
            printf( "  not refused: uniques %s (%s)\n", bad[i], err );
    }
    for ( i = 0; i < sizeof(good) / sizeof(good[0]); i++ )
    {
        memcpy( cut, defaults, sizeof(*cut) );
        if ( dtune_set( cut, "uniques", good[i], err, sizeof(err) )
        &&   dtune_validate( cut, &tu, err, sizeof(err) ) )
            kept++;
        else
            printf( "  not kept: uniques %s (%s)\n", good[i], err );
    }
    check( refused == (int) ( sizeof(bad) / sizeof(bad[0]) ), "bad uniques numbers are refused",
           "see above" );
    check( kept == (int) ( sizeof(good) / sizeof(good[0]) ), "uniques numbers in range are kept",
           "see above" );
    memcpy( cut, defaults, sizeof(*cut) );
    dtune_remove( cut, "uniques" );
    check( !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "uniques" ) != NULL,
           "a missing uniques row is refused", err );
    memcpy( cut, defaults, sizeof(*cut) );
    check( dtune_set( cut, "themes", "void 0", err, sizeof(err) )
           && dtune_validate( cut, &tu, err, sizeof(err) )
           && dtune_set( cut, "themes", "fungal -2", err, sizeof(err) )
           && !dtune_validate( cut, &tu, err, sizeof(err) ) && strstr( err, "themes" ) != NULL,
           "a new theme's weight is checked as the others'", err );
    {
        /* A host's overrides from before (version 12, a themes row of
           five): it still lays over, the five new themes weighted 0 there
           until the row is reset. */
        DTUNE_TABLE *over = calloc( 1, sizeof(DTUNE_TABLE) ), *eff = calloc( 1, sizeof(DTUNE_TABLE) );
        static const char *const keys[] = { "crypt", "cave", "frost", "ember", "drowned",
                                            "fungal", "forge", "jungle", "bandit", "void" };
        char dropped[64];
        int seed, newer = 0;

        dtune_parse( over, "version 12\nthemes crypt 1 cave 1 frost 1 ember 1 drowned 1\n", err,
                     sizeof(err) );
        dtune_layer( eff, defaults, over, dropped, sizeof(dropped) );
        for ( seed = 1; seed <= 500; seed++ )
            if ( dtheme_pick( eff, (uint32_t) seed, keys, 10 ) >= 5 )
                newer++;
        check( dtune_validate( eff, &tu, err, sizeof(err) ) && tu.unique_chance == 10 && newer == 0,
               "an overrides file of five themes still lays over", err );
        free( over );
        free( eff );
    }
    {
        DUNGEON_TUNING built;

        dtune_builtin( &built );
        check( built.unique_chance == 10 && built.unique_max == 2 && built.unique_every == 3,
               "the built-in uniques numbers are the shipped file's", "differ" );
    }
    free( text );
    free( defaults );
    free( cut );
}

/* The floor's healing room (Dec 5, 2026): always one, a plain room, never
   the entry, the stair or the guardian's, among the nearest 15% of the
   rooms by steps from the entry whenever a plain room is that near, and
   the same for the same seed. */
static void test_healing_room( void )
{
    DLAYOUT_PARAMS p = params();
    char why[256] = "";
    int seed, floor, bad = 0;

    for ( seed = 1; seed <= 1000 && !bad; seed++ )
        for ( floor = 0; floor < 4 && !bad; floor++ )
        {
            DLAYOUT l;
            int dist[DLAYOUT_MAX_ROOMS], queue[DLAYOUT_MAX_ROOMS], order[DLAYOUT_MAX_ROOMS];
            int head = 0, tail = 0, n = 0, i, d, near, h, rank = -1, plain_near = 0;

            if ( !dlayout_generate( &l, (uint32_t) seed, floor, floor == 3, &p ) )
                continue;
            h = dheal_pick( &l, (uint32_t) seed, floor );
            if ( h < 0 || h >= l.count || l.room[h].feature != DFEAT_NONE || h == l.entry
            ||   h == l.stairs || h == l.guard || h != dheal_pick( &l, (uint32_t) seed, floor ) )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: picked %d", seed, floor, h );
                bad = 1;
                break;
            }
            for ( i = 0; i < l.count; i++ )
                dist[i] = -1;
            dist[l.entry] = 0;
            queue[tail++] = l.entry;
            while ( head < tail )
            {
                int at = queue[head++];

                order[n++] = at;
                for ( d = 0; d < 4; d++ )
                    if ( l.room[at].exits[d] >= 0 && dist[l.room[at].exits[d]] < 0 )
                    {
                        dist[l.room[at].exits[d]] = dist[at] + 1;
                        queue[tail++] = l.room[at].exits[d];
                    }
            }
            near = ( l.count * 15 + 99 ) / 100;
            for ( i = 1; i < n; i++ )
            {
                if ( order[i] == h )
                    rank = i;
                if ( i <= near && l.room[order[i]].feature == DFEAT_NONE
                &&   order[i] != l.stairs && order[i] != l.guard )
                    plain_near++;
            }
            if ( plain_near > 0 && ( rank < 1 || rank > near ) )
            {
                snprintf( why, sizeof(why), "seed %d floor %d: room %d is %d of %d from the entry",
                          seed, floor, h, rank, l.count );
                bad = 1;
            }
        }
    check( !bad, "healing room near the entry", why );
}

int main( int argc, char **argv )
{
    test_layouts();
    test_healing_room();
    test_reproduce();
    test_cap();
    test_qp();
    test_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_loot_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_themes( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_affixes();
    test_party();
    test_phase2a_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_more_themes( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_uniques();
    test_unique_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    printf( "%d failure%s\n", failures, failures == 1 ? "" : "s" );
    return failures == 0 ? 0 : 1;
}
