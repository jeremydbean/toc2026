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

#endif
