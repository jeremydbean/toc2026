/*
 * dungeon_tiers_rules.c -- Nightmare tiers' arithmetic (dungeon_tiers_rules.h).
 *
 * Two rows of area/dungeon/tuning.dat:
 *
 *   nightmare       max 10 hp 0.15 dmg 0.08 levels 1 cap_hp 2.5 cap_dmg 2
 *                   cap_levels 6 limit 130 limit_step 3 limit_min 90
 *   nightmare.loot  rare 0.12 epic 0.15 legendary 0.15 cap 2
 *
 * A tier multiplies on top of Hard mode, party and gear scaling (dungeon.c
 * dungeon_mob_new), raises the creatures' level, shortens the run's timer
 * and multiplies the rare, epic and legendary weights of every drop's
 * quality roll -- odds only: a legendary's power is its ceiling's, which
 * a tier never touches. Experience and quest points never read a tier.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dungeon_tiers_rules.h"

typedef struct dtier_field
{
    const char *row, *field;
    char kind;                  /* 'i' whole, 'd' any finite number */
    double min, max;
    size_t offset;
} DTIER_FIELD;

#define DTF( row, field, kind, min, max, member ) \
    { row, field, kind, min, max, offsetof( DTIER_TUNING, member ) }

static const DTIER_FIELD dtier_fields[] =
{
    DTF( "nightmare", "max",        'i', 1, DTIER_MAX_CAP, max ),
    DTF( "nightmare", "hp",         'd', 0, 1, hp ),
    DTF( "nightmare", "dmg",        'd', 0, 1, dmg ),
    DTF( "nightmare", "levels",     'i', 0, 5, levels ),
    DTF( "nightmare", "cap_hp",     'd', 1, 5, cap_hp ),
    DTF( "nightmare", "cap_dmg",    'd', 1, 3, cap_dmg ),
    DTF( "nightmare", "cap_levels", 'i', 0, 20, cap_levels ),
    DTF( "nightmare", "limit",      'i', 10, 600, limit ),
    DTF( "nightmare", "limit_step", 'i', 0, 60, limit_step ),
    DTF( "nightmare", "limit_min",  'i', 10, 600, limit_min ),
    DTF( "nightmare.loot", "rare",      'd', 0, 1, q_rare ),
    DTF( "nightmare.loot", "epic",      'd', 0, 1, q_epic ),
    DTF( "nightmare.loot", "legendary", 'd', 0, 1, q_legendary ),
    DTF( "nightmare.loot", "cap",       'd', 1, 3, q_cap ),
};

void dtier_builtin( DTIER_TUNING *tu )
{
    tu->max = 10;
    tu->hp = 0.15;
    tu->dmg = 0.08;
    tu->levels = 1;
    tu->cap_hp = 2.5;
    tu->cap_dmg = 2.0;
    tu->cap_levels = 6;
    tu->limit = 130;
    tu->limit_step = 3;
    tu->limit_min = 90;
    tu->q_rare = 0.12;
    tu->q_epic = 0.15;
    tu->q_legendary = 0.15;
    tu->q_cap = 2.0;
}

static void dtier_store( DTIER_TUNING *tu, const DTIER_FIELD *f, double v )
{
    char *at = (char *) tu + f->offset;

    if ( f->kind == 'i' )
    {
        int n = (int) v;

        memcpy( at, &n, sizeof(n) );
    }
    else
        memcpy( at, &v, sizeof(v) );
}

bool dtier_read( const DTUNE_TABLE *t, DTIER_TUNING *tu, char *err, size_t errsz )
{
    DTIER_TUNING v;
    size_t i;

    dtier_builtin( &v );
    for ( i = 0; i < sizeof(dtier_fields) / sizeof(dtier_fields[0]); i++ )
    {
        const DTIER_FIELD *f = &dtier_fields[i];
        const DTUNE_ROW *r = t != NULL ? dtune_find( t, f->row ) : NULL;
        const char *word = NULL;
        char *end;
        double num;
        int k;

        if ( r == NULL )
            continue;           /* a table from before the rows: the defaults */
        for ( k = 0; k + 1 < r->ntok; k += 2 )
            if ( !strcmp( r->tok[k], f->field ) )
            {
                word = r->tok[k + 1];
                break;
            }
        if ( word == NULL )
        {
            snprintf( err, errsz, "%s %s is missing", f->row, f->field );
            return false;
        }
        num = strtod( word, &end );
        if ( end == word || *end != '\0' || !isfinite( num ) )
        {
            snprintf( err, errsz, "%s %s: \"%s\" is not a number", f->row, f->field, word );
            return false;
        }
        if ( f->kind == 'i' && num != floor( num ) )
        {
            snprintf( err, errsz, "%s %s: %s is not a whole number", f->row, f->field, word );
            return false;
        }
        if ( num < f->min || num > f->max )
        {
            snprintf( err, errsz, "%s %s: %s is outside %g to %g", f->row, f->field, word,
                      f->min, f->max );
            return false;
        }
        dtier_store( &v, f, num );
    }
    if ( v.limit_min > v.limit )
    {
        snprintf( err, errsz, "nightmare: limit_min is longer than limit" );
        return false;
    }
    if ( tu != NULL )
        *tu = v;
    if ( err != NULL && errsz > 0 )
        err[0] = '\0';
    return true;
}

bool dtier_validate( const DTUNE_TABLE *t, char *err, size_t errsz )
{
    return dtier_read( t, NULL, err, errsz );
}

static double dtier_grow( double step, int tier, double cap )
{
    double m;

    if ( tier < 1 )
        return 1.0;
    m = 1.0 + step * tier;
    return m < cap ? m : cap;
}

double dtier_hp_mult( const DTIER_TUNING *tu, int tier )
{
    return dtier_grow( tu->hp, tier, tu->cap_hp );
}

double dtier_dmg_mult( const DTIER_TUNING *tu, int tier )
{
    return dtier_grow( tu->dmg, tier, tu->cap_dmg );
}

int dtier_levels( const DTIER_TUNING *tu, int tier )
{
    int n;

    if ( tier < 1 )
        return 0;
    n = tu->levels * tier;
    return n < tu->cap_levels ? n : tu->cap_levels;
}

int dtier_limit( const DTIER_TUNING *tu, int tier )
{
    int m = tu->limit - tu->limit_step * ( tier > 1 ? tier - 1 : 0 );

    return m > tu->limit_min ? m : tu->limit_min;
}

double dtier_quality_mult( const DTIER_TUNING *tu, int tier, int quality )
{
    switch ( quality )
    {
    case 3: return dtier_grow( tu->q_rare, tier, tu->q_cap );
    case 4: return dtier_grow( tu->q_epic, tier, tu->q_cap );
    case 5: return dtier_grow( tu->q_legendary, tier, tu->q_cap );
    default: return 1.0;
    }
}

void dtier_quality_weights( const DTIER_TUNING *tu, int tier, double w[6] )
{
    int q;

    for ( q = 3; q < 6; q++ )
        w[q] *= dtier_quality_mult( tu, tier, q );
}

int dtier_open_max( const DTIER_TUNING *tu, int best, bool hard_cleared )
{
    int open;

    if ( best <= 0 && !hard_cleared )
        return 0;
    open = ( best > 0 ? best : 0 ) + 1;
    return open < tu->max ? open : tu->max;
}
