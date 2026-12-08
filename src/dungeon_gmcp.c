/*
 * dungeon_gmcp.c -- dungeon items in Char.Items, phase 3b
 * (wiki/dungeon-design.md, sections 10 and 12; AGENTS.md, "Dungeons phase
 * 3b"; the format is wiki/game-client-guide.md's "Random Dungeon Floors").
 *
 * gmcp_send_items gives a dungeon item's entry one more field, "dungeon",
 * for a client whose Core.Supports names "Dungeon" (d->gmcp_dungeon, the
 * package's "Dungeon 1"); every other client's Char.Items is unchanged:
 *
 *   "dungeon":{"quality":"rare","rank":3,"bound":false,"binds":false,
 *              "sockets":["flawed ruby",""],"hidden":true,"power":"flying"}
 *   "dungeon":{"gem":"flawed ruby","type":"ruby","grade":"flawed","level":6}
 *
 * quality/rank for any item with a dungeon quality (a piece, or one staff
 * marked); bound, binds, sockets (filled first, "" an empty one), hidden
 * (an unrevealed hidden affix) and power (a legendary's) for a dungeon
 * piece; gem, type, grade and level for a gem. Read only through the
 * loot's public accessors.
 */
#include <sys/types.h>
#include <stdio.h>
#include <string.h>
#include "merc.h"
#include "dstring.h"
#include "dungeon.h"
#include "dungeon_loot.h"
#include "dungeon_map.h"

static bool dgmcp_gem_word( DString *out, int id )
{
    char name[64];

    snprintf( name, sizeof(name), "%s %s", dgem_grade_word( DGEM_GRADE( id ) ),
              dgem_type_word( DGEM_TYPE( id ) ) );
    return gmcp_json_quote_onto( out, name );
}

bool dungeon_item_gmcp( const OBJ_DATA *obj, DString *out )
{
    int quality, id;
    bool ok = true;

    if ( obj == NULL || out == NULL )
        return true;
    if ( ( id = dgem_id( obj ) ) != 0 )
    {
        ok = dstring_append_cstr( out, ",\"dungeon\":{\"gem\":" ) && dgmcp_gem_word( out, id );
        ok = ok && dstring_append_cstr( out, ",\"type\":" )
                && gmcp_json_quote_onto( out, dgem_type_word( DGEM_TYPE( id ) ) );
        ok = ok && dstring_append_cstr( out, ",\"grade\":" )
                && gmcp_json_quote_onto( out, dgem_grade_word( DGEM_GRADE( id ) ) );
        return ok && dstring_printf( out, ",\"level\":%d}", dgem_min_level( id ) );
    }
    if ( ( quality = dungeon_item_quality( obj ) ) < 0 )
        return true;
    ok = dstring_append_cstr( out, ",\"dungeon\":{\"quality\":" )
      && gmcp_json_quote_onto( out, dloot_quality_name( quality ) )
      && dstring_printf( out, ",\"rank\":%d", quality );
    if ( ok && dungeon_loot_item( obj ) )
    {
        int ids[DLOOT_MAX_SOCKETS + 4];
        int n = dloot_sockets( obj, ids, DLOOT_MAX_SOCKETS + 4 ), i;
        bool bound = dungeon_bound_object( obj );
        const AFFECT_DATA *paf;

        ok = dstring_printf( out, ",\"bound\":%s,\"binds\":%s,\"sockets\":[",
                             bound ? "true" : "false",
                             !bound && quality >= DQUALITY_EPIC ? "true" : "false" );
        for ( i = 0; ok && i < n; i++ )
        {
            if ( i > 0 )
                ok = dstring_append_char( out, ',' );
            ok = ok && ( ids[i] > 0 ? dgmcp_gem_word( out, ids[i] )
                                    : dstring_append_cstr( out, "\"\"" ) );
        }
        ok = ok && dstring_append_char( out, ']' );
        ok = ok && dstring_printf( out, ",\"hidden\":%s",
                                   dloot_has_hidden( obj ) ? "true" : "false" );
        for ( paf = obj->affected; ok && paf != NULL; paf = paf->next )
            if ( paf->type != gsn_socket && paf->location == APPLY_NONE && paf->bitvector != 0 )
            {
                ok = dstring_append_cstr( out, ",\"power\":" )
                  && gmcp_json_quote_onto( out, affect_bit_name( paf->bitvector ) );
                break;
            }
    }
    return ok && dstring_append_char( out, '}' );
}
