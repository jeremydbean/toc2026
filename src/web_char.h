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
void char_create_send_welcome( CHAR_DATA *ch );

/* Helpers exposed by comm.c for web queue actions. */
bool check_parse_name( char *name );
bool web_result_id_ok( const char *id );
void web_result_write( const char *id, const char *text );
bool web_name_held_elsewhere( const char *name );
bool web_host_banned_newbies( const char *host );

/* Shared payload/validation helpers (used by web_create, web_options, web_prompt, web_password). */
void web_result_ok( const char *id );
void web_result_error( const char *id, const char *message );
bool web_hex_decode( const char *hex, char *out, size_t out_size );
bool web_kv_get( const char *payload, const char *key, char *out, size_t out_size );
bool web_pwdhash_valid( const char *hash );
bool web_prompt_apply( CHAR_DATA *ch, const char *format, char *err, size_t err_size );
bool web_apply_options_kv( CHAR_DATA *ch, const char *payload, char *err, size_t err_size );

/* Queue action handlers. */
void web_action_create( const char *id, const char *hex_payload );
void web_action_options( const char *id, const char *hex_payload );
void web_action_prompt( const char *id, const char *hex_payload );
void web_action_password( const char *id, const char *hex_payload );

#endif
