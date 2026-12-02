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
    check( !strcmp( defaults->version, "12" ), "its version is 12", defaults->version );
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
    ok = near( hp, 2.8 * 1.4 ) && near( dmg, 1.3 * 1.25 );
    dscale_enemy( &tu, DROLE_TRASH, 2, 0.5, true, &hp, &dmg );
    ok &= near( hp, 1.4 * 1.2 * 1.4 ) && near( dmg, 1.0 * 1.125 );
    dscale_enemy( &tu, DROLE_ADD, 1, 3.0, false, &hp, &dmg );   /* g past 1 held at 1 */
    ok &= near( hp, 1.4 ) && near( dmg, 1.25 );
    check( ok, "party scaling composed with gear scaling and Hard mode", "wrong product" );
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
    for ( i = 0; i < 5; i++ )
    {
        static const char *const zero[] = { "crypt 0", "cave 0", "frost 0", "ember 0",
                                            "drowned 0" };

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

int main( int argc, char **argv )
{
    test_layouts();
    test_reproduce();
    test_cap();
    test_qp();
    test_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_loot_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_themes( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    test_affixes();
    test_party();
    test_phase2a_tuning( argc > 1 ? argv[1] : "area/dungeon/tuning.dat" );
    printf( "%d failure%s\n", failures, failures == 1 ? "" : "s" );
    return failures == 0 ? 0 : 1;
}
