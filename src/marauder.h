#ifndef TOC_MARAUDER_H
#define TOC_MARAUDER_H

#include <stdbool.h>

struct char_data;
struct obj_data;

bool marauder_map_is( const struct obj_data *obj );
bool marauder_map_awake( const struct char_data *ch );
bool marauder_map_look( struct char_data *ch, const char *argument );
bool marauder_map_held_named( struct char_data *ch, const char *argument );
void marauder_map_say( struct char_data *ch, const char *argument );

#endif
