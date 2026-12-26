/*
 * Nightmare tiers' arithmetic on its own (src/dungeon_tiers_rules.c), driven
 * by tests/test_dungeon_tiers.py: cc -I src this.c src/dungeon_tiers_rules.c
 * src/dungeon_rules.c -lm, then run with the shipped area/dungeon/tuning.dat
 * as its argument. Prints "ok <name>" or "FAIL <name>: why" per check.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dungeon_rules.h"
#include "dungeon_tiers_rules.h"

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

static char *slurp( const char *path )
{
    FILE *fp = fopen( path, "rb" );
    char *text;
    long n;

    if ( fp == NULL )
        return NULL;
    fseek( fp, 0, SEEK_END );
    n = ftell( fp );
    fseek( fp, 0, SEEK_SET );
    text = calloc( 1, (size_t) n + 1 );
    if ( text != NULL && fread( text, 1, (size_t) n, fp ) != (size_t) n )
    {
        free( text );
        text = NULL;
    }
    fclose( fp );
    return text;
}

/* The shipped table with one row's line replaced (or the row removed). */
static int table_with( const char *shipped, const char *key, const char *line,
                       DTUNE_TABLE *t, char *err, size_t errsz )
{
    size_t size = strlen( shipped ) + 512;
    char *text = calloc( 1, size ), *out = text;
    const char *p = shipped;
    size_t klen = strlen( key );

    while ( *p != '\0' )
    {
        const char *end = strchr( p, '\n' );
        size_t len = end != NULL ? (size_t) ( end - p + 1 ) : strlen( p );

        if ( !strncmp( p, key, klen ) && ( p[klen] == ' ' ) )
        {
            if ( line != NULL )
                out += sprintf( out, "%s\n", line );
        }
        else
        {
            memcpy( out, p, len );
            out += len;
        }
        p += len;
    }
    {
        int ok = dtune_parse( t, text, err, errsz );

        free( text );
        return ok;
    }
}

int main( int argc, char **argv )
{
    static DTUNE_TABLE t;
    DTIER_TUNING tu, builtin;
    DUNGEON_TUNING wave;
    char err[256], why[512];
    char *shipped;
    int tier, ok;

    if ( argc < 2 || ( shipped = slurp( argv[1] ) ) == NULL )
    {
        printf( "FAIL setup: no tuning file\n" );
        return 2;
    }

    /* The shipped rows read, and equal the built-in defaults. */
    ok = dtune_parse( &t, shipped, err, sizeof(err) ) && dtune_validate( &t, &wave, err, sizeof(err) )
      && dtier_read( &t, &tu, err, sizeof(err) );
    check( ok, "the shipped table holds valid nightmare rows", err );
    dtier_builtin( &builtin );
    check( dtune_find( &t, "nightmare" ) != NULL && dtune_find( &t, "nightmare.loot" ) != NULL,
           "both rows ship", "a row is missing from tuning.dat" );
    check( tu.max == builtin.max && tu.hp == builtin.hp && tu.dmg == builtin.dmg
           && tu.levels == builtin.levels && tu.cap_hp == builtin.cap_hp
           && tu.cap_dmg == builtin.cap_dmg && tu.cap_levels == builtin.cap_levels
           && tu.limit == builtin.limit && tu.limit_step == builtin.limit_step
           && tu.limit_min == builtin.limit_min && tu.q_rare == builtin.q_rare
           && tu.q_epic == builtin.q_epic && tu.q_legendary == builtin.q_legendary
           && tu.q_cap == builtin.q_cap,
           "the shipped rows equal dtier_builtin", "tuning.dat and dtier_builtin differ" );

    /* Scaling: no tier is 1; each tier at least the last; never past its cap. */
    {
        int good = dtier_hp_mult( &tu, 0 ) == 1.0 && dtier_dmg_mult( &tu, 0 ) == 1.0
                && dtier_levels( &tu, 0 ) == 0 && dtier_hp_mult( &tu, -3 ) == 1.0;
        double hp = 1.0, dmg = 1.0;
        int lv = 0;

        for ( tier = 1; tier <= DTIER_MAX_CAP * 2; tier++ )
        {
            double h = dtier_hp_mult( &tu, tier ), d = dtier_dmg_mult( &tu, tier );
            int l = dtier_levels( &tu, tier );

            if ( h < hp || d < dmg || l < lv || h > tu.cap_hp + 1e-9 || d > tu.cap_dmg + 1e-9
            ||   l > tu.cap_levels )
            {
                snprintf( why, sizeof(why), "tier %d: hp %g dmg %g levels %d", tier, h, d, l );
                good = 0;
            }
            hp = h, dmg = d, lv = l;
        }
        if ( fabs( dtier_hp_mult( &tu, 1 ) - 1.15 ) > 1e-9 || fabs( dtier_dmg_mult( &tu, 1 ) - 1.08 ) > 1e-9
        ||   dtier_levels( &tu, 1 ) != 1 || fabs( dtier_hp_mult( &tu, 10 ) - 2.5 ) > 1e-9
        ||   dtier_levels( &tu, 10 ) != 6 )
        {
            snprintf( why, sizeof(why), "defaults: t1 hp %g dmg %g lv %d, t10 hp %g lv %d",
                      dtier_hp_mult( &tu, 1 ), dtier_dmg_mult( &tu, 1 ), dtier_levels( &tu, 1 ),
                      dtier_hp_mult( &tu, 10 ), dtier_levels( &tu, 10 ) );
            good = 0;
        }
        check( good, "tier scaling grows and stays under its caps", why );
    }

    /* The timer: 130 at tier 1, three fewer a tier, never under 90. */
    {
        int good = dtier_limit( &tu, 1 ) == 130 && dtier_limit( &tu, 2 ) == 127
                && dtier_limit( &tu, 10 ) == 103 && dtier_limit( &tu, 25 ) == 90;

        snprintf( why, sizeof(why), "%d %d %d %d", dtier_limit( &tu, 1 ), dtier_limit( &tu, 2 ),
                  dtier_limit( &tu, 10 ), dtier_limit( &tu, 25 ) );
        check( good, "the timer shortens a tier and stops at its least", why );
    }

    /* Quality odds: only rare, epic and legendary move, upward, capped. */
    {
        int good = 1, q;
        double base[6] = { 0, 20, 45, 26, 7, 6 }, prev_share = 0.0;

        for ( tier = 0; tier <= DTIER_MAX_CAP; tier++ )
        {
            double w[6], total = 0.0, share;

            memcpy( w, base, sizeof(w) );
            dtier_quality_weights( &tu, tier, w );
            for ( q = 0; q < 3; q++ )
                if ( w[q] != base[q] )
                    good = 0;
            for ( q = 3; q < 6; q++ )
                if ( w[q] < base[q] || w[q] > base[q] * tu.q_cap + 1e-9 )
                    good = 0;
            for ( q = 0; q < 6; q++ )
                total += w[q];
            /* The chance of rare or better never falls a tier (each of
               the three may reach its cap at a different tier, so one
               quality's own share may dip by a hair once it has). */
            share = ( w[3] + w[4] + w[5] ) / total;
            if ( share + 1e-12 < prev_share )
                good = 0;
            prev_share = share;
            if ( w[5] / total + 1e-12 < base[5] / 104.0 )
                good = 0;
        }
        /* At the cap (3x) a Hard boss's rare/epic/legendary weights reach
           3x their base (26->78, 7->21, 6->18). */
        {
            double w[6];

            memcpy( w, base, sizeof(w) );
            dtier_quality_weights( &tu, DTIER_MAX_CAP, w );
            snprintf( why, sizeof(why), "rare %g epic %g legendary %g", w[3], w[4], w[5] );
            if ( fabs( w[5] - base[5] * tu.q_cap ) > 1e-9
            ||   fabs( w[4] - base[4] * tu.q_cap ) > 1e-9
            ||   fabs( w[3] - base[3] * tu.q_cap ) > 1e-9 )
                good = 0;
        }
        check( good, "quality odds shift upward a tier, rare/epic/legendary only, capped", why );
    }

    /* Who may start what. */
    check( dtier_open_max( &tu, 0, 0 ) == 0 && dtier_open_max( &tu, 0, 1 ) == 1
           && dtier_open_max( &tu, 1, 0 ) == 2 && dtier_open_max( &tu, 4, 1 ) == 5
           && dtier_open_max( &tu, 10, 1 ) == 10 && dtier_open_max( &tu, 25, 1 ) == 10,
           "the unlock chain: a Hard clear opens 1, each tier the next, never past max",
           "dtier_open_max" );

    /* Refused rows: each bad line must fail the whole table. */
    {
        static const char *bad[] =
        {
            "nightmare max 0 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 26 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp 5 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp -0.1 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp inf dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp nan dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp 0.15 dmg 1e999 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1.5 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 0.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 9 cap_levels 6 limit 100 limit_step 3 limit_min 70",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 5 limit_step 3 limit_min 5",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min 200",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3",
            "nightmare max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2 cap_levels 6 limit 100 limit_step 3 limit_min seventy",
        };
        static const char *bad_loot[] =
        {
            "nightmare.loot rare 0.12 epic 0.15 legendary 0.15 cap 5",
            "nightmare.loot rare 0.12 epic 0.15 legendary 0.15 cap 0.5",
            "nightmare.loot rare 0.12 epic 2 legendary 0.15 cap 2",
            "nightmare.loot rare 0.12 epic 0.15 legendary -1 cap 2",
            "nightmare.loot rare 0.12 epic 0.15 cap 2",
        };
        int good = 1;
        size_t i;

        why[0] = '\0';
        for ( i = 0; i < sizeof(bad) / sizeof(bad[0]); i++ )
            if ( table_with( shipped, "nightmare", bad[i], &t, err, sizeof(err) )
            &&   dtune_validate( &t, &wave, err, sizeof(err) ) )
            {
                snprintf( why, sizeof(why), "accepted: %s", bad[i] );
                good = 0;
            }
        for ( i = 0; i < sizeof(bad_loot) / sizeof(bad_loot[0]); i++ )
            if ( table_with( shipped, "nightmare.loot", bad_loot[i], &t, err, sizeof(err) )
            &&   dtune_validate( &t, &wave, err, sizeof(err) ) )
            {
                snprintf( why, sizeof(why), "accepted: %s", bad_loot[i] );
                good = 0;
            }
        check( good, "dtune_validate refuses bad nightmare rows", why );
    }

    /* A table without the rows (a host's from before them) runs on the
       defaults; a good change is kept. */
    {
        int good = table_with( shipped, "nightmare", NULL, &t, err, sizeof(err) )
                && dtune_validate( &t, &wave, err, sizeof(err) )
                && dtier_read( &t, &tu, err, sizeof(err) ) && tu.max == builtin.max
                && tu.limit == builtin.limit;

        good = good && table_with( shipped, "nightmare",
                                   "nightmare max 12 hp 0.2 dmg 0.1 levels 2 cap_hp 3 cap_dmg 2.5 cap_levels 8 limit 90 limit_step 5 limit_min 60",
                                   &t, err, sizeof(err) )
                && dtune_validate( &t, &wave, err, sizeof(err) )
                && dtier_read( &t, &tu, err, sizeof(err) ) && tu.max == 12 && tu.limit_min == 60
                && dtier_open_max( &tu, 11, 1 ) == 12;
        check( good, "a table without the rows runs on the defaults; a good row is kept", err );
    }

    free( shipped );
    return failures > 0 ? 1 : 0;
}
