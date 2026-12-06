/*
 * Website character creation, options, prompt, and password helpers.
 *
 * Single source of truth for compiled creation tables (--dump-creation-data),
 * shared new-character initialization, and narrow webadmin.queue actions.
 */
#ifndef TOC_WEB_CHAR_H
#define TOC_WEB_CHAR_H

#include <stdio.h>
#include "merc.h"

/* Dump compiled creation tables (races, classes, refusals, skills, groups,
   alignments, prompt codes, and defaults) as JSON. Returns true on success. */
bool web_dump_creation_data( FILE *out );

/* Shared character creation steps, used by both telnet nanny() and web_create. */
bool char_create_name_is_npc( const char *name );
void char_create_apply_race( CHAR_DATA *ch, int race );
void char_create_apply_sex( CHAR_DATA *ch, int sex );
void char_create_apply_class_skills( CHAR_DATA *ch, int iClass, int alignment );
void char_create_finalize_level1( CHAR_DATA *ch );

#endif
