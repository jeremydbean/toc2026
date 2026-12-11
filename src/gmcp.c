/***************************************************************************
 * High-level GMCP messages used by the official Times of Chaos Mudlet UI. *
 *                                                                         *
 * telnet_proto.c owns option negotiation, framing, and input filtering.   *
 * This module owns package discovery and game-state JSON.                 *
 ***************************************************************************/

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "merc.h"
#include "dstring.h"
#include "telnet_proto.h"
#include "dungeon_map.h"
#include "dungeon.h"

#define TOC_MUDLET_PACKAGE_VERSION "1.5.38"
#define TOC_MUDLET_PACKAGE_URL \
    "https://raw.githubusercontent.com/jeremydbean/toc2026/main/mudlet/TimesOfChaos.mpackage"
#define TOC_MUDLET_MAP_URL \
    "https://raw.githubusercontent.com/jeremydbean/toc2026/main/mudlet/toc-world-map.xml"

static const char * const gmcp_direction_name[10] =
{
    "n", "e", "s", "w", "u", "d", "ne", "nw", "se", "sw"
};

static const char * const gmcp_sector_name[SECT_MAX] =
{
    "inside", "city", "field", "forest", "hills", "mountains",
    "water", "deep-water", "underwater", "air", "desert", "underground"
};

#define GMCP_ROLE_MAX 5

/*
 * Room flags worth telling a client about: the ones that change how a
 * player treats a room rather than how the game implements it.
 *
 * ROOM_DT is in here and it is not the spoiler it looks like. Room.Info
 * describes the room you are standing in, and a death trap kills you on
 * the way in -- so the only character who ever receives this flag is one
 * it has already killed. What it buys is a map that remembers, which is
 * the difference between dying there once and dying there twice.
 */
static const struct
{
    long        flag;
    const char *name;
} gmcp_room_flag[] =
{
    { ROOM_DT,          "deathtrap" },
    { ROOM_SAFE,        "safe" },
    { ROOM_NO_RECALL,   "norecall" },
    { ROOM_JAIL,        "jail" },
    { ROOM_LAW,         "law" },
    { ROOM_PRIVATE,     "private" },
    { ROOM_SOLITARY,    "solitary" },
    { ROOM_NO_MOB,      "nomob" },
    { ROOM_ARENA,       "arena" },
    { ROOM_SILENT,      "silent" },
    { ROOM_PET_SHOP,    "petshop" },
    { ROOM_HP_REGEN,    "hpregen" },
    { ROOM_MANA_REGEN,  "manaregen" },
    { ROOM_DARK,        "dark" },
    { 0,                NULL }
};

static bool gmcp_token_equal( const char *message, const char *token )
{
    size_t i;
    size_t token_length;

    if ( message == NULL || token == NULL )
        return false;

    token_length = strlen( token );
    for ( i = 0; i < token_length; ++i )
    {
        if ( message[i] == '\0'
          || tolower((unsigned char)message[i])
             != tolower((unsigned char)token[i]) )
            return false;
    }

    return message[token_length] == '\0'
        || isspace((unsigned char)message[token_length]);
}

static const char *gmcp_payload( const char *message )
{
    while ( message != NULL && *message != '\0'
         && !isspace((unsigned char)*message) )
        ++message;
    while ( message != NULL && isspace((unsigned char)*message) )
        ++message;
    return message != NULL ? message : "";
}

/*
 * Every GMCP string goes through here, and none carries colour: a client
 * draws GMCP text in its own windows, so a "{0B" in a coloured gossip, a
 * builder's coloured short description or anything else is dropped
 * rather than shown as the letters (2026-10-23). The main window still
 * gets the colour.
 */
/*
 * The JSON for the character at *cursor, written into escaped (eight
 * bytes), or "" for a colour token -- *taken is then how many bytes the
 * token used, so the caller steps past all of it. The one rule for every
 * GMCP string: both writers below use it.
 */
static const char *gmcp_json_char( const unsigned char *cursor, char escaped[8],
                                   size_t *taken )
{
    unsigned char slot;

    *taken = 1;
    if ( color_token_prefix( (char)*cursor )
      && color_parse_slot( (const char *)cursor + 1, &slot ) )
    {
        *taken = 3;
        return "";
    }
    switch ( *cursor )
    {
    case '\"': return "\\\"";
    case '\\': return "\\\\";
    case '\b': return "\\b";
    case '\f': return "\\f";
    case '\n': return "\\n";
    case '\r': return "\\r";
    case '\t': return "\\t";
    default:
        if ( *cursor < 0x20 || *cursor >= 0x7f )
            snprintf( escaped, 8, "\\u%04x", (unsigned int)*cursor );
        else
        {
            escaped[0] = (char)*cursor;
            escaped[1] = '\0';
        }
        return escaped;
    }
}

static void gmcp_json_append_quoted( char *buffer, size_t buffer_size,
                                     const char *value )
{
    const unsigned char *cursor;
    char escaped[8];
    size_t taken;

    toc_strlcat( buffer, "\"", buffer_size );
    if ( value != NULL )
        for ( cursor = (const unsigned char *)value; *cursor != '\0'; cursor += taken )
            toc_strlcat( buffer, gmcp_json_char( cursor, escaped, &taken ), buffer_size );
    toc_strlcat( buffer, "\"", buffer_size );
}

/* The same, onto a growing string: false when it would not fit whole. */
static bool gmcp_dstring_append_quoted( DString *out, const char *value )
{
    const unsigned char *cursor;
    char escaped[8];
    size_t taken;
    bool ok;

    ok = dstring_append_char( out, '"' );
    if ( value != NULL )
        for ( cursor = (const unsigned char *)value; ok && *cursor != '\0'; cursor += taken )
            ok = dstring_append_cstr( out, gmcp_json_char( cursor, escaped, &taken ) );
    return ok && dstring_append_char( out, '"' );
}

/* For dungeon_map.c: the same writer, and a sector's GMCP name. */
bool gmcp_json_quote_onto( struct dstring *out, const char *value )
{
    return out != NULL && gmcp_dstring_append_quoted( out, value );
}

const char *gmcp_sector_text( int sector )
{
    return sector >= 0 && sector < SECT_MAX ? gmcp_sector_name[sector] : "unknown";
}

static const char *gmcp_area_name( const char *raw_name )
{
    const char *name;
    const char *brace;

    if ( raw_name == NULL )
        return "Unknown Area";

    name = raw_name;
    while ( isspace((unsigned char)*name) )
        ++name;

    if ( *name == '{' && (brace = strchr(name, '}')) != NULL )
    {
        name = brace + 1;
        while ( isspace((unsigned char)*name) )
            ++name;
    }

    return *name != '\0' ? name : "Unknown Area";
}

static uint32_t gmcp_room_hash( const char *json )
{
    const unsigned char *cursor;
    uint32_t hash;

    hash = UINT32_C(2166136261);
    for ( cursor = (const unsigned char *)json; *cursor != '\0'; ++cursor )
    {
        hash ^= (uint32_t)*cursor;
        hash *= UINT32_C(16777619);
    }

    return hash;
}

/* ------------------------------------------------------------------
 * Mudlet's extras (2026-11-07): who the client is, Discord status,
 * sounds and GMCP login. Wire formats are Mudlet's own (Host.cpp,
 * TMedia.cpp, GMCPAuthenticator.cpp in Mudlet's source).
 * ------------------------------------------------------------------ */

#define TOC_GAME_NAME   "Times of Chaos"
#define TOC_MEDIA_URL \
    "https://raw.githubusercontent.com/jeremydbean/toc2026/main/mudlet/media/"

/* Printable ASCII only, cut to fit: a client names itself, and nothing a
   client sends may reach a log or a staff screen as control bytes. */
static void gmcp_copy_clean( char *out, size_t size, const char *in, size_t len )
{
    size_t i, n = 0;

    if ( size == 0 )
        return;
    for ( i = 0; in != NULL && i < len && in[i] != '\0' && n + 1 < size; i++ )
        if ( (unsigned char)in[i] >= 0x20 && (unsigned char)in[i] < 0x7f )
            out[n++] = in[i];
    out[n] = '\0';
}

/* A JSON string member's value, unescaped, into out. Only what GMCP sends
   us needs reading, so this is small: "key" : "value", with the common
   escapes; a \u escape outside ASCII becomes '?'. False when absent or
   not a string, or when it does not fit. */
static bool gmcp_json_string( const char *json, const char *key, char *out, size_t size )
{
    char quoted[64];
    const char *p;
    size_t n = 0;

    if ( json == NULL || key == NULL || out == NULL || size == 0 )
        return false;
    out[0] = '\0';
    snprintf( quoted, sizeof(quoted), "\"%s\"", key );
    for ( p = strstr( json, quoted ); p != NULL; p = strstr( p + 1, quoted ) )
    {
        const char *v = p + strlen( quoted );

        while ( isspace( (unsigned char)*v ) )
            v++;
        if ( *v != ':' )
            continue;
        v++;
        while ( isspace( (unsigned char)*v ) )
            v++;
        if ( *v != '"' )
            return false;
        for ( v++; *v != '\0' && *v != '"'; v++ )
        {
            char c = *v;

            if ( c == '\\' )
            {
                v++;
                switch ( *v )
                {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'u':
                {
                    int k;
                    unsigned int code = 0;

                    for ( k = 1; k <= 4; k++ )
                    {
                        if ( !isxdigit( (unsigned char)v[k] ) )
                            return false;
                        code = code * 16 + (unsigned int)( isdigit( (unsigned char)v[k] )
                               ? v[k] - '0' : tolower( (unsigned char)v[k] ) - 'a' + 10 );
                    }
                    v += 4;
                    c = code < 0x80 ? (char)code : '?';
                    break;
                }
                case '\0': return false;
                default: c = *v; break;     /* \" \\ \/ */
                }
            }
            if ( n + 1 >= size )
                return false;
            out[n++] = c;
        }
        out[n] = '\0';
        return *v == '"';
    }
    return false;
}

/* Whether a Core.Supports list names package (any case), as "Pkg 1". */
static bool gmcp_list_has( const char *payload, const char *package )
{
    size_t len = strlen( package );
    const char *p;

    for ( p = payload; p != NULL && *p != '\0'; p++ )
        if ( *p == '"' && !str_prefix( package, p + 1 )
          && ( p[1 + len] == ' ' || p[1 + len] == '"' ) )
            return true;
    return false;
}

/* "Mudlet 4.19.1, 256 colours, screen reader" for staff screens. */
const char *client_describe( const DESCRIPTOR_DATA *d, char *buf, size_t size )
{
    if ( buf == NULL || size == 0 )
        return "";
    buf[0] = '\0';
    if ( d == NULL )
        return buf;
    /* Display only, into the caller's buffer: copied, not printed, so a
       short buffer cuts the text cleanly (the compiler could not bound
       an snprintf into a size it cannot see). */
    if ( d->client_name[0] != '\0' )
    {
        toc_strlcpy( buf, d->client_name, size );
        if ( d->client_version[0] != '\0' )
        {
            toc_strlcat( buf, " ", size );
            toc_strlcat( buf, d->client_version, size );
        }
    }
    else if ( d->client_term[0] != '\0' )
        toc_strlcpy( buf, d->client_term, size );
    if ( d->client_mtts_known )
    {
        if ( d->client_mtts & 256 )
            toc_strlcat( buf, buf[0] ? ", truecolor" : "truecolor", size );
        else if ( d->client_mtts & 8 )
            toc_strlcat( buf, buf[0] ? ", 256 colours" : "256 colours", size );
        if ( d->client_mtts & 64 )
            toc_strlcat( buf, buf[0] ? ", screen reader" : "screen reader", size );
    }
    return buf;
}

static void gmcp_send_media_default( DESCRIPTOR_DATA *d )
{
    if ( d == NULL || !d->gmcp_enabled || !d->gmcp_media || d->gmcp_media_default_sent )
        return;
    d->gmcp_media_default_sent = true;
    telnet_send_gmcp( d, "Client.Media.Default", "{\"url\":\"" TOC_MEDIA_URL "\"}" );
}

/*
 * A sound for something that happened to ch: levelup, achievement, quest,
 * death, tell, secret. Only to a client that said it plays Client.Media,
 * never to one whose player typed SOUND OFF, and only in the game. The
 * files are mudlet/media/toc-<sound>.wav, generated by
 * tools/build_sounds.py (nothing anybody else owns).
 */
void gmcp_play_sound( CHAR_DATA *ch, const char *sound )
{
    DESCRIPTOR_DATA *d;
    char json[256];
    const char *p;

    if ( ch == NULL || IS_NPC(ch) || sound == NULL || sound[0] == '\0' )
        return;
    for ( p = sound; *p != '\0'; p++ )
        if ( !isalnum( (unsigned char)*p ) )
            return;
    d = ch->desc;
    if ( d == NULL || !d->gmcp_enabled || !d->gmcp_media || d->connected != CON_PLAYING
      || IS_SET(ch->comm, COMM_NOSOUND) )
        return;
    gmcp_send_media_default( d );
    snprintf( json, sizeof(json),
              "{\"name\":\"toc-%s.wav\",\"type\":\"sound\",\"tag\":\"toc\","
              "\"volume\":60,\"key\":\"toc-%s\"}", sound, sound );
    telnet_send_gmcp( d, "Client.Media.Play", json );
}

/*
 * The player's Discord status, for a client that relays it: the game, who
 * they are and where. Sent when any of it changes. A wizinvis player's
 * whereabouts stay their own.
 */
void gmcp_send_discord( DESCRIPTOR_DATA *d )
{
    char json[MAX_STRING_LENGTH];
    char text[MAX_INPUT_LENGTH];
    CHAR_DATA *ch;
    uint32_t hash;

    if ( d == NULL || !d->gmcp_enabled || !d->gmcp_discord )
        return;
    ch = d->original != NULL ? d->original : d->character;

    toc_strlcpy( json, "{\"game\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json), TOC_GAME_NAME );
    if ( d->connected == CON_PLAYING && ch != NULL && !IS_NPC(ch) )
    {
        snprintf( text, sizeof(text), "%s, level %d %s", ch->name, ch->level,
                  ch->class >= 0 && ch->class < MAX_CLASS ? class_table[ch->class].name : "adventurer" );
        toc_strlcat( json, ",\"details\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), text );
        if ( IS_SET(ch->act, PLR_WIZINVIS) || ch->in_room == NULL || ch->in_room->area == NULL )
            toc_strlcpy( text, "Somewhere unseen", sizeof(text) );
        else
            snprintf( text, sizeof(text), "In %s", gmcp_area_name( ch->in_room->area->name ) );
        toc_strlcat( json, ",\"state\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), text );
        snprintf( text, sizeof(text), ",\"starttime\":%ld", (long) ch->logon );
        toc_strlcat( json, text, sizeof(json) );
    }
    else
    {
        toc_strlcat( json, ",\"details\":\"Logging in\",\"state\":\"\"", sizeof(json) );
    }
    toc_strlcat( json, "}", sizeof(json) );

    hash = gmcp_room_hash( json );
    if ( hash == d->gmcp_last_discord_hash )
        return;
    d->gmcp_last_discord_hash = hash;
    telnet_send_gmcp( d, "External.Discord.Status", json );
}

void gmcp_login_result( DESCRIPTOR_DATA *d, bool success, const char *message )
{
    char json[MAX_STRING_LENGTH];

    if ( d == NULL || !d->gmcp_enabled )
        return;
    if ( success )
        toc_strlcpy( json, "{\"success\":true}", sizeof(json) );
    else
    {
        toc_strlcpy( json, "{\"success\":false,\"message\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), message != NULL ? message : "" );
        toc_strlcat( json, "}", sizeof(json) );
    }
    telnet_send_gmcp( d, "Char.Login.Result", json );
}

/*
 * Offer Char.Login.Default once, at the name prompt. On a TLS backend
 * connection, wait until the strict PROXY v1 header has been consumed so
 * Char.Login.Credentials can never race the header line.
 */
void gmcp_maybe_offer_login( DESCRIPTOR_DATA *d )
{
    if ( d == NULL || !d->gmcp_login || d->gmcp_login_offered
      || d->connected != CON_GET_NAME || d->tls_awaiting_header )
        return;
    d->gmcp_login_offered = true;
    telnet_send_gmcp( d, "Char.Login.Default", "{\"type\":[\"password-credentials\"]}" );
}

/* What Core.Supports said, kept: Set replaces the list, Add and Remove
   change it. Then whatever the newly named packages want sent. */
static void gmcp_note_supports( DESCRIPTOR_DATA *d, const char *payload, int mode )
{
    bool media = gmcp_list_has( payload, "Client.Media" );
    bool discord = gmcp_list_has( payload, "External.Discord" );
    bool login = gmcp_list_has( payload, "Char.Login" );
    /* "Dungeon 1": the package draws dungeon floors (dungeon_map.c). */
    bool dungeon = gmcp_list_has( payload, "Dungeon" );

    if ( mode == 0 )
    {
        d->gmcp_media = media;
        d->gmcp_discord = discord;
        d->gmcp_login = login;
        d->gmcp_dungeon = dungeon;
    }
    else if ( mode == 1 )
    {
        d->gmcp_media = d->gmcp_media || media;
        d->gmcp_discord = d->gmcp_discord || discord;
        d->gmcp_login = d->gmcp_login || login;
        d->gmcp_dungeon = d->gmcp_dungeon || dungeon;
    }
    else
    {
        if ( media )   d->gmcp_media = false;
        if ( discord ) d->gmcp_discord = false;
        if ( login )   d->gmcp_login = false;
        if ( dungeon ) d->gmcp_dungeon = false;
    }

    if ( d->gmcp_media )
        gmcp_send_media_default( d );
    if ( d->gmcp_discord )
    {
        d->gmcp_last_discord_hash = 0;
        gmcp_send_discord( d );
    }
    /* Offered once, at the name prompt (after PROXY header on TLS). */
    gmcp_maybe_offer_login( d );
}

static void gmcp_reset_snapshots( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;

    d->gmcp_vitals_valid = false;
    d->gmcp_status_valid = false;
    d->gmcp_last_discord_hash = 0;
    d->gmcp_last_character = NULL;
    d->gmcp_last_room = -1;
    d->gmcp_last_room_hash = 0;
    d->hyrule_maps_sent = 0;
    d->dungeon_map_run = 0;     /* the next Room.Info sends a whole floor */
    d->dungeon_map_floor = 0;
    d->gmcp_map_known_sent = false;
    d->gmcp_last_affect_hash = 0;
    d->gmcp_last_quest_hash = 0;
    d->gmcp_last_target_hash = 0;
    d->gmcp_last_online_hash = 0;
    d->gmcp_last_chars_hash = 0;
    d->gmcp_last_items_sig = 0;
    d->gmcp_affects_valid = false;
    d->gmcp_quest_valid = false;
    d->gmcp_target_valid = false;
    d->gmcp_online_valid = false;
    d->gmcp_chars_valid = false;
    d->gmcp_last_wait = -1;
    d->gmcp_last_group_hash = 0;
    d->gmcp_group_valid = false;
    d->gmcp_items_valid = false;
    d->gmcp_last_dungeon[0] = '\0';
}

static void gmcp_send_initial( DESCRIPTOR_DATA *d )
{
    char json[MAX_STRING_LENGTH];

    if ( d == NULL || !d->gmcp_enabled || d->gmcp_initial_sent )
        return;

    d->gmcp_initial_sent = true;

    snprintf( json, sizeof(json), "{\"url\":\"%s\"}",
              TOC_MUDLET_MAP_URL );
    telnet_send_gmcp( d, "Client.Map", json );

    snprintf( json, sizeof(json),
              "{\"version\":\"%s\",\"url\":\"%s\"}",
              TOC_MUDLET_PACKAGE_VERSION, TOC_MUDLET_PACKAGE_URL );
    telnet_send_gmcp( d, "Client.GUI", json );
}

void gmcp_on_enabled( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;

    d->gmcp_enabled = true;
    gmcp_reset_snapshots( d );
    gmcp_send_initial( d );

    if ( d->connected == CON_PLAYING )
    {
        gmcp_send_room( d );
        gmcp_send_character( d );
        gmcp_send_affects( d );
        gmcp_send_quest( d );
        gmcp_send_target( d );
        gmcp_send_online( d );
        gmcp_send_chars( d );
        gmcp_send_items( d );
        gmcp_send_lag( d );
        gmcp_send_group( d );
        dungeon_gmcp_status( d );
    }
}

void gmcp_on_disabled( DESCRIPTOR_DATA *d )
{
    if ( d == NULL )
        return;

    d->gmcp_enabled = false;
    d->gmcp_initial_sent = false;
    d->gmcp_media = false;
    d->gmcp_media_default_sent = false;
    d->gmcp_discord = false;
    d->gmcp_login = false;
    d->gmcp_dungeon = false;    /* re-asked for after GMCP comes back (review, Dec 4, 2026) */
    gmcp_reset_snapshots( d );
}

void gmcp_handle_message( DESCRIPTOR_DATA *d, const char *message )
{
    const char *payload;

    if ( d == NULL || message == NULL )
        return;

    if ( gmcp_token_equal(message, "Core.Ping") )
    {
        payload = gmcp_payload( message );
        telnet_send_gmcp( d, "Core.Ping",
                          payload[0] != '\0' ? payload : "{}" );
        return;
    }

    if ( gmcp_token_equal(message, "Core.Hello") )
    {
        char value[64];

        payload = gmcp_payload( message );
        if ( gmcp_json_string( payload, "client", value, sizeof(value) ) )
            gmcp_copy_clean( d->client_name, sizeof(d->client_name), value, strlen(value) );
        if ( gmcp_json_string( payload, "version", value, sizeof(value) ) )
            gmcp_copy_clean( d->client_version, sizeof(d->client_version), value, strlen(value) );
        return;
    }

    if ( gmcp_token_equal(message, "Char.Login.Credentials") )
    {
        char account[MAX_INPUT_LENGTH], password[MAX_INPUT_LENGTH];

        payload = gmcp_payload( message );
        /* No account is the client's hand-off: the player signs in by
           typing, as ever. Neither word is ever logged. */
        if ( gmcp_json_string( payload, "account", account, sizeof(account) )
          && gmcp_json_string( payload, "password", password, sizeof(password) )
          && account[0] != '\0' && password[0] != '\0' )
            gmcp_login_begin( d, account, password );
        memset( password, 0, sizeof(password) );
        return;
    }

    if ( gmcp_token_equal(message, "Core.Supports.Remove") )
    {
        gmcp_note_supports( d, gmcp_payload( message ), 2 );
        return;
    }

    if ( gmcp_token_equal(message, "Core.Supports.Set")
      || gmcp_token_equal(message, "Core.Supports.Add") )
    {
        gmcp_note_supports( d, gmcp_payload( message ),
                            gmcp_token_equal(message, "Core.Supports.Set") ? 0 : 1 );
        /* A package installed after login can miss the first state snapshot. */
        gmcp_send_initial( d );
        gmcp_reset_snapshots( d );
        if ( d->connected == CON_PLAYING )
        {
            gmcp_send_room( d );
            gmcp_send_character( d );
            gmcp_send_affects( d );
            gmcp_send_quest( d );
            gmcp_send_target( d );
            gmcp_send_online( d );
            gmcp_send_chars( d );
            gmcp_send_items( d );
            gmcp_send_lag( d );
            gmcp_send_group( d );
            dungeon_gmcp_status( d );
        }
    }
}

void gmcp_send_character( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    const char *class_name;
    long maximum_exp;
    long to_level;
    int exp_pct;
    char json[MAX_STRING_LENGTH];
    char number[64];

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL )
        return;

    maximum_exp = IS_NPC(ch) ? ch->exp : next_xp_level( ch );
    to_level = maximum_exp > ch->exp ? maximum_exp - ch->exp : 0;

    /* Progress through the current level, 0-100, for a WoW-style bar
       that fills across the level rather than sitting near the top of a
       cumulative total. The floor is exp_per_level * level -- the baseline
       this codebase uses everywhere for "the exp to be at this level" --
       and the band runs from there to the next level's threshold. */
    {
        long floor = IS_NPC(ch) ? 0
            : (long) exp_per_level( ch, ch->pcdata->points ) * ch->level;
        long band = maximum_exp - floor;
        exp_pct = ( band > 0 && ch->exp > floor )
            ? (int) ( ( ch->exp - floor ) * 100 / band ) : 0;
        if ( exp_pct < 0 ) exp_pct = 0;
        if ( exp_pct > 100 ) exp_pct = 100;
    }

    if ( !d->gmcp_vitals_valid
      || d->gmcp_last_hit != ch->hit
      || d->gmcp_last_max_hit != ch->max_hit
      || d->gmcp_last_mana != ch->mana
      || d->gmcp_last_max_mana != ch->max_mana
      || d->gmcp_last_move != ch->move
      || d->gmcp_last_max_move != ch->max_move
      || d->gmcp_last_exp != ch->exp
      || d->gmcp_last_max_exp != maximum_exp )
    {
        snprintf( json, sizeof(json),
            "{\"hp\":%d,\"maxhp\":%d,\"mana\":%d,\"maxmana\":%d,"
            "\"move\":%d,\"maxmove\":%d,\"moves\":%d,\"maxmoves\":%d,"
            "\"exp\":%ld,\"maxexp\":%ld,\"tnl\":%ld,\"level\":%d,"
            "\"exp_pct\":%d}",
            ch->hit, ch->max_hit, ch->mana, ch->max_mana,
            ch->move, ch->max_move, ch->move, ch->max_move,
            ch->exp, maximum_exp, to_level, ch->level, exp_pct );
        telnet_send_gmcp( d, "Char.Vitals", json );

        d->gmcp_last_hit = ch->hit;
        d->gmcp_last_max_hit = ch->max_hit;
        d->gmcp_last_mana = ch->mana;
        d->gmcp_last_max_mana = ch->max_mana;
        d->gmcp_last_move = ch->move;
        d->gmcp_last_max_move = ch->max_move;
        d->gmcp_last_exp = ch->exp;
        d->gmcp_last_max_exp = maximum_exp;
        d->gmcp_vitals_valid = true;
    }

    if ( !d->gmcp_status_valid
      || d->gmcp_last_character != ch
      || d->gmcp_last_level != ch->level
      || d->gmcp_last_class != ch->class
      || d->gmcp_last_race != ch->race
      || d->gmcp_last_tier != alignment_tier( ch->alignment ) )
    {
        class_name = IS_NPC(ch) ? "mobile" : class_table[ch->class].name;
        toc_strlcpy( json, "{\"name\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), ch->name );
        toc_strlcat( json, ",\"level\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d", ch->level );
        toc_strlcat( json, number, sizeof(json) );
        toc_strlcat( json, ",\"class\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), class_name );
        toc_strlcat( json, ",\"race\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), race_table[ch->race].name );
        /* The alignment tier (alignment.c), for the status bar. Only the
           tier: it is what changes the payload, so a vampiric weapon's
           point a swing does not resend Char.Status every blow, and a
           number sent alongside would go stale between tiers. */
        toc_strlcat( json, ",\"tier\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), alignment_tier_name( ch->alignment ) );
        /* SCREENREADER (act_info.c), so a client can go quiet with it;
           the command marks the snapshot stale when it changes. */
        toc_strlcat( json, ",\"reader\":", sizeof(json) );
        toc_strlcat( json, !IS_NPC(ch) && ch->pcdata != NULL && ch->pcdata->screenreader
                           ? "true" : "false", sizeof(json) );
        toc_strlcat( json, "}", sizeof(json) );
        telnet_send_gmcp( d, "Char.Status", json );

        d->gmcp_last_character = ch;
        d->gmcp_last_level = ch->level;
        d->gmcp_last_class = ch->class;
        d->gmcp_last_race = ch->race;
        d->gmcp_last_tier = (sh_int) alignment_tier( ch->alignment );
        d->gmcp_status_valid = true;
        gmcp_send_discord( d );     /* a level or class changed */
    }
}

/*
 * One line of channel talk, to one descriptor that has just been sent
 * it. Callers stand beside the delivery rather than guessing at the
 * audience, so there is deliberately no filtering here: if you are
 * calling this, the player heard it.
 */
/*
 * What is currently on the character, so a client can show it rather
 * than the player typing AFFECTS to find out.
 *
 * Shadowmeld is listed by hand for the same reason do_affect lists it
 * by hand: it is a bare bit in affected_by2 with no duration and no
 * AFFECT_DATA behind it, so walking ch->affected cannot see it, and a
 * melded character would otherwise be told they were affected by
 * nothing at all.
 *
 * The walk is bounded. affect_data is a linked list and a corrupt or
 * pathological one would otherwise spin here with the descriptor
 * blocked behind it.
 */
void gmcp_send_affects( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    AFFECT_DATA *paf;
    char json[MAX_STRING_LENGTH];
    char number[64];
    sh_int seen[64];
    uint32_t hash;
    int seen_count;
    int count;
    int i;
    bool first;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL )
        return;

    toc_strlcpy( json, "{\"affects\":[", sizeof(json) );
    first = true;
    count = 0;
    seen_count = 0;

    for ( paf = ch->affected; paf != NULL && count < 64; paf = paf->next )
    {
        const char *name;

        count++;
        if ( paf->type < 0 || paf->type >= MAX_SKILL )
            continue;
        name = skill_table[paf->type].name;
        if ( name == NULL || name[0] == '\0' )
            continue;

        /* One row per spell. Several spells are modelled as a pair of
           affects sharing one name -- bless carries a hitroll affect
           and a saving-throw affect, both called "bless" -- and a
           list that says so twice is reporting the implementation
           rather than the character. The pair is added together with
           the same duration, so the first is as good as either. */
        for ( i = 0; i < seen_count; i++ )
            if ( seen[i] == paf->type )
                break;
        if ( i < seen_count )
            continue;
        if ( seen_count < (int)(sizeof(seen) / sizeof(seen[0])) )
            seen[seen_count++] = paf->type;

        if ( !first )
            toc_strlcat( json, ",", sizeof(json) );
        first = false;

        /* Silence is Throat Jab's, and AFFECTS names it so. */
        if ( paf->type == gsn_silence )
            name = skill_table[gsn_throat_jab].name;
        toc_strlcat( json, "{\"name\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), name );
        toc_strlcat( json, ",\"duration\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d", paf->duration );
        toc_strlcat( json, number, sizeof(json) );
        toc_strlcat( json, ",\"level\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d", paf->level );
        toc_strlcat( json, number, sizeof(json) );
        /* A round-length affect (abilities_round.c): combat rounds left,
           which the package shows in place of the hours. */
        if ( paf->rounds > 0 )
        {
            toc_strlcat( json, ",\"rounds\":", sizeof(json) );
            snprintf( number, sizeof(number), "%d", paf->rounds );
            toc_strlcat( json, number, sizeof(json) );
        }
        toc_strlcat( json, "}", sizeof(json) );
    }

    /* Gear that grants a spell is a bit, not an AFFECT_DATA, so the
       walk above cannot see it: the Red Ring's sanctuary and the Master
       Sword's haste are listed here, as lasting while worn, unless a
       cast of the same spell is already in the list. */
    {
        const char *gear_names[MAX_GEAR_AFFECTS];
        OBJ_DATA *gear_sources[MAX_GEAR_AFFECTS];
        int gear_count = equipment_affects( ch, gear_names, gear_sources,
                                            MAX_GEAR_AFFECTS );
        int g;

        for ( g = 0; g < gear_count; g++ )
        {
            int sn = skill_lookup( gear_names[g] );

            for ( i = 0; i < seen_count; i++ )
                if ( sn >= 0 && seen[i] == sn )
                    break;
            if ( i < seen_count )
                continue;

            if ( !first )
                toc_strlcat( json, ",", sizeof(json) );
            first = false;
            toc_strlcat( json, "{\"name\":", sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json), gear_names[g] );
            toc_strlcat( json, ",\"duration\":-1,\"level\":0,\"source\":",
                         sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json),
                gear_sources[g]->short_descr != NULL
                    ? gear_sources[g]->short_descr : "" );
            toc_strlcat( json, "}", sizeof(json) );
        }
    }

    /* Holy sight: the staff flag or the Triforce, at the level it sees. */
    {
        OBJ_DATA *holy_source;
        int holy_level = holylight_level( ch, &holy_source );

        if ( holy_level > 0 )
        {
            if ( !first )
                toc_strlcat( json, ",", sizeof(json) );
            first = false;
            toc_strlcat( json, "{\"name\":\"holylight\",\"duration\":-1,\"level\":",
                         sizeof(json) );
            snprintf( number, sizeof(number), "%d", holy_level );
            toc_strlcat( json, number, sizeof(json) );
            if ( holy_source != NULL )
            {
                toc_strlcat( json, ",\"source\":", sizeof(json) );
                gmcp_json_append_quoted( json, sizeof(json),
                    holy_source->short_descr != NULL ? holy_source->short_descr : "" );
            }
            toc_strlcat( json, "}", sizeof(json) );
        }
    }

    if ( !IS_NPC(ch) && IS_AFFECTED2(ch, AFF2_SHADOWMELD) )
    {
        if ( !first )
            toc_strlcat( json, ",", sizeof(json) );
        first = false;
        /* No duration: it holds until you leave the room, strike, or
           go visible, which is not a number of ticks. */
        toc_strlcat( json,
            "{\"name\":\"shadowmeld\",\"duration\":-1,\"level\":0}",
            sizeof(json) );
    }

    toc_strlcat( json, "]", sizeof(json) );

    /* Abilities cooling down (abilities_round.c): each with the epoch
       second it is ready ("ready") and, for a client that would rather
       not trust its own clock against ours, the seconds left as this is
       sent ("seconds"). Only the names and ready times are hashed: the
       seconds change every second, and with them in the hash the whole
       payload went again at every prompt while a cooldown ran (review,
       2026-12-01). The package counts down between sends. */
    {
        char sent[MAX_STRING_LENGTH];

        toc_strlcat( json, ",\"cooldowns\":[", sizeof(json) );
        toc_strlcpy( sent, json, sizeof(sent) );
        if ( !IS_NPC(ch) && ch->pcdata != NULL )
        {
            bool cfirst = true;

            for ( i = 0; i < MAX_COOLDOWNS; i++ )
            {
                int csn = ch->pcdata->cooldown[i].sn;
                int left = cooldown_left( ch, csn );

                if ( ch->pcdata->cooldown[i].ready <= current_time || left <= 0
                ||   csn <= 0 || csn >= MAX_SKILL || skill_table[csn].name == NULL )
                    continue;
                if ( !cfirst )
                {
                    toc_strlcat( json, ",", sizeof(json) );
                    toc_strlcat( sent, ",", sizeof(sent) );
                }
                cfirst = false;
                toc_strlcat( json, "{\"name\":", sizeof(json) );
                gmcp_json_append_quoted( json, sizeof(json), skill_table[csn].name );
                toc_strlcat( sent, "{\"name\":", sizeof(sent) );
                gmcp_json_append_quoted( sent, sizeof(sent), skill_table[csn].name );
                snprintf( number, sizeof(number), ",\"ready\":%ld}",
                          (long) ( current_time + left ) );
                toc_strlcat( json, number, sizeof(json) );
                snprintf( number, sizeof(number), ",\"ready\":%ld,\"seconds\":%d}",
                          (long) ( current_time + left ), left );
                toc_strlcat( sent, number, sizeof(sent) );
            }
        }
        toc_strlcat( json, "]}", sizeof(json) );
        toc_strlcat( sent, "]}", sizeof(sent) );

        hash = gmcp_room_hash( json );
        if ( d->gmcp_affects_valid && d->gmcp_last_affect_hash == hash )
            return;

        telnet_send_gmcp( d, "Char.Affects", sent );
        d->gmcp_last_affect_hash = hash;
        d->gmcp_affects_valid = true;
    }
}


/*
 * Percent of a maximum, clamped, for a health bar. max_hit can be
 * zero or negative on a half-built mobile, and a bar is better empty
 * than dividing by it.
 */
static int gmcp_percent( long value, long maximum )
{
    if ( maximum <= 0 )
        return 0;
    if ( value <= 0 )
        return 0;
    if ( value >= maximum )
        return 100;
    return (int)( ( value * 100L ) / maximum );
}


/*
 * The quest a character is on, for a panel that can count the timer
 * down where AQUEST TIME has to be asked. The countdown moves once a
 * minute, so this re-sends about that often and no more.
 */
void gmcp_send_quest( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    MOB_INDEX_DATA *mob;
    OBJ_INDEX_DATA *obj;
    char json[MAX_STRING_LENGTH];
    char number[64];
    uint32_t hash;
    bool active;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL || IS_NPC(ch) )
        return;

    active = IS_SET(ch->act, PLR_QUESTOR);

    toc_strlcpy( json, "{\"active\":", sizeof(json) );
    toc_strlcat( json, active ? "true" : "false", sizeof(json) );

    toc_strlcat( json, ",\"kind\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json),
        !active ? "none"
      : ch->questdaily ? "daily"
      : ch->questemergency ? "emergency"
      : ch->questrush ? "rush" : "normal" );

    toc_strlcat( json, ",\"countdown\":", sizeof(json) );
    snprintf( number, sizeof(number), "%d", active ? (int)ch->countdown : 0 );
    toc_strlcat( json, number, sizeof(json) );

    /* What the questmaster actually asked for. */
    toc_strlcat( json, ",\"target\":", sizeof(json) );
    mob = ch->questmob > 0 ? get_mob_index( ch->questmob ) : NULL;
    obj = ch->questobj > 0 ? get_obj_index( ch->questobj ) : NULL;
    gmcp_json_append_quoted( json, sizeof(json),
          mob != NULL && mob->short_descr != NULL ? mob->short_descr
        : obj != NULL && obj->short_descr != NULL ? obj->short_descr
        : active ? "the questmaster" : "" );

    toc_strlcat( json, ",\"kill\":", sizeof(json) );
    toc_strlcat( json, mob != NULL ? "true" : "false", sizeof(json) );

    /* Where the quest master said it was last seen. Only while there is
       still a target: once it is dealt with, the next stop is the
       quest master, and the room is history. */
    {
        ROOM_INDEX_DATA *where = ( active && ( mob != NULL || obj != NULL )
                                   && ch->questroom > 0 )
                                 ? get_room_index( ch->questroom ) : NULL;

        if ( where != NULL && where->name != NULL )
        {
            char region[MAX_INPUT_LENGTH];

            quest_area_name( where->area != NULL ? where->area->name : NULL,
                             region, sizeof(region) );
            /* The target room's vnum, so the Mudlet client can walk
               there: the map keys rooms by vnum, so WALK QUEST is just
               gotoRoom(num). Staff only, as WALKTO QUEST is (owner,
               2026-10-20): a mortal's client falls back to the area. */
            if ( is_staff( ch ) )
            {
                toc_strlcat( json, ",\"num\":", sizeof(json) );
                snprintf( number, sizeof(number), "%d", ch->questroom );
                toc_strlcat( json, number, sizeof(json) );
            }
            toc_strlcat( json, ",\"room\":", sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json), where->name );
            toc_strlcat( json, ",\"area\":", sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json), region );
        }
    }

    toc_strlcat( json, ",\"streak\":", sizeof(json) );
    snprintf( number, sizeof(number), "%d", (int)ch->queststreak );
    toc_strlcat( json, number, sizeof(json) );

    toc_strlcat( json, ",\"points\":", sizeof(json) );
    snprintf( number, sizeof(number), "%d", ch->questpoints );
    toc_strlcat( json, number, sizeof(json) );

    /* Minutes until they may ask for another one. */
    toc_strlcat( json, ",\"wait\":", sizeof(json) );
    snprintf( number, sizeof(number), "%d", (int)ch->nextquest );
    toc_strlcat( json, number, sizeof(json) );
    toc_strlcat( json, "}", sizeof(json) );

    hash = gmcp_room_hash( json );
    if ( d->gmcp_quest_valid && d->gmcp_last_quest_hash == hash )
        return;

    telnet_send_gmcp( d, "Char.Quest", json );
    d->gmcp_last_quest_hash = hash;
    d->gmcp_quest_valid = true;
}


/*
 * Who you are fighting and how they are doing. The game says this in
 * prose -- "is in awful condition" -- which a bar can say better, and
 * which is the one number a player watches hardest.
 */
/*
 * The fight meter's figures, appended to a Char.Target object: the
 * running fight while it lasts, the last one after. Per round divides
 * by at least one, because a fight won with its opening blow has
 * damage and no completed round.
 */
static void gmcp_meter_append( char *json, size_t size, const PC_DATA *pc )
{
    char number[128];

    snprintf( number, sizeof(number),
              "\"rounds\":%d,\"damage\":%ld,\"per_round\":%ld",
              pc->meter_rounds, pc->meter_damage,
              pc->meter_damage / UMAX( 1, pc->meter_rounds ) );
    toc_strlcat( json, number, size );
}


void gmcp_send_target( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    CHAR_DATA *victim;
    const PC_DATA *pc;
    char json[MAX_STRING_LENGTH];
    char number[64];
    uint32_t hash;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL )
        return;

    victim = ch->fighting;
    /* A switched character is driving a mobile, which keeps no meter. */
    pc = IS_NPC(ch) ? NULL : ch->pcdata;

    if ( victim == NULL || !can_see( ch, victim ) )
    {
        toc_strlcpy( json, "{\"fighting\":false", sizeof(json) );
        if ( pc != NULL && ( pc->meter_rounds > 0 || pc->meter_damage > 0 ) )
        {
            toc_strlcat( json, ",\"last\":{", sizeof(json) );
            gmcp_meter_append( json, sizeof(json), pc );
            toc_strlcat( json, "}", sizeof(json) );
        }
        toc_strlcat( json, "}", sizeof(json) );
    }
    else
    {
        toc_strlcpy( json, "{\"fighting\":true,\"name\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), PERS( victim, ch ) );
        toc_strlcat( json, ",\"level\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d", victim->level );
        toc_strlcat( json, number, sizeof(json) );
        toc_strlcat( json, ",\"percent\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d",
                  gmcp_percent( victim->hit, victim->max_hit ) );
        toc_strlcat( json, number, sizeof(json) );
        if ( pc != NULL )
        {
            toc_strlcat( json, ",", sizeof(json) );
            gmcp_meter_append( json, sizeof(json), pc );
        }
        toc_strlcat( json, "}", sizeof(json) );
    }

    hash = gmcp_room_hash( json );
    if ( d->gmcp_target_valid && d->gmcp_last_target_hash == hash )
        return;

    telnet_send_gmcp( d, "Char.Target", json );
    d->gmcp_last_target_hash = hash;
    d->gmcp_target_valid = true;
}


/*
 * Who else is on, as far as you could tell -- the client's online
 * roster. online_can_list() decides, not can_see(), so the list does not
 * flicker with a concealment roll. Names only, alphabetical, and the
 * count is of the names sent: a hidden player is not a number either.
 */
/* An ordering, which str_cmp() is not: it answers only whether two
   strings differ, so as a qsort comparator it left the roster in no
   order at all. Found by the hero plaque's test. */
static int gmcp_name_order( const void *a, const void *b )
{
    const char *x = *(const char * const *) a;
    const char *y = *(const char * const *) b;

    while ( *x != '\0' && LOWER(*x) == LOWER(*y) )
    {
        x++;
        y++;
    }
    return LOWER(*x) - LOWER(*y);
}


void gmcp_send_online( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    DESCRIPTOR_DATA *od;
    const char *names[128];
    char json[MAX_STRING_LENGTH];
    char number[32];
    uint32_t hash;
    int count = 0;
    int i;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->original ? d->original : d->character;
    if ( ch == NULL )
        return;

    for ( od = descriptor_list; od != NULL; od = od->next )
    {
        CHAR_DATA *wch;

        if ( od->connected != CON_PLAYING || od->character == NULL )
            continue;
        wch = od->original ? od->original : od->character;

        /* WHO's own rule: a switched immortal stays out of sight of
           anybody below it. */
        if ( od->original != NULL && staff_trust( ch ) < 67 )
            continue;
        if ( !online_can_list( ch, wch ) )
            continue;
        if ( count < (int)( sizeof(names) / sizeof(names[0]) ) )
            names[count++] = wch->name;
    }

    qsort( names, (size_t) count, sizeof(names[0]), gmcp_name_order );

    snprintf( number, sizeof(number), "{\"count\":%d,", count );
    toc_strlcpy( json, number, sizeof(json) );
    toc_strlcat( json, "\"players\":[", sizeof(json) );
    for ( i = 0; i < count; i++ )
    {
        if ( i > 0 )
            toc_strlcat( json, ",", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), names[i] );
    }
    toc_strlcat( json, "]}", sizeof(json) );

    hash = gmcp_room_hash( json );
    if ( d->gmcp_online_valid && d->gmcp_last_online_hash == hash )
        return;

    telnet_send_gmcp( d, "Char.Online", json );
    d->gmcp_last_online_hash = hash;
    d->gmcp_online_valid = true;
}


/*
 * How long until the character can act again, for a lag bar.
 *
 * Sent when the wait *changes* -- an action that lagged, or the wait
 * running down or out -- and never while it sits at zero, so a quiet
 * character costs nothing. It rides the output flush like every other
 * feed rather than firing per pulse, which is what keeps it from
 * flooding the link four times a second. The client drains its bar
 * between messages; each one is the authoritative remainder, so a
 * client clock that drifts is corrected by the next.
 *
 * Staff are never held by a wait (comm.c skips it for IS_IMMORTAL), so
 * they are sent no lag rather than a bar for a pause that never comes.
 */
void gmcp_send_lag( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    char json[64];
    int wait;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL )
        return;

    wait = IS_IMMORTAL( ch ) ? 0 : UMAX( 0, (int) ch->wait );

    /* Only when a fresh wait is applied (or extended), and once when it
       clears. The steady per-pulse decrements in between are predictable,
       so the client drains its own bar rather than being told four times
       a second -- the whole point of not flooding the link. */
    if ( wait > d->gmcp_last_wait
      || ( wait == 0 && d->gmcp_last_wait > 0 ) )
    {
        snprintf( json, sizeof(json), "{\"ms\":%d}",
                  wait * ( 1000 / PULSE_PER_SECOND ) );
        telnet_send_gmcp( d, "Char.Lag", json );
    }
    d->gmcp_last_wait = wait;
}


/*
 * The group you are in, for a party panel: each member's level and
 * how they are holding up, whether they are the leader and whether
 * they are in the room with you.
 *
 * Players only, walked off the descriptor list -- a pet or a charmed
 * mobile follows its master but is not a party member, and walking the
 * whole character list for every flush would cost thousands of checks
 * to find a handful of people. Alone is not a group: a list of one,
 * which is only you, is sent empty so a solo player draws nothing.
 */
#define GMCP_GROUP_MAX 16

void gmcp_send_group( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    DESCRIPTOR_DATA *od;
    char json[MAX_STRING_LENGTH];
    char number[192];
    uint32_t hash;
    int count = 0;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL )
        return;

    toc_strlcpy( json, "{\"members\":[", sizeof(json) );
    for ( od = descriptor_list; od != NULL && count < GMCP_GROUP_MAX;
          od = od->next )
    {
        CHAR_DATA *gch;

        if ( od->connected != CON_PLAYING || od->character == NULL )
            continue;
        gch = od->character;
        if ( !is_same_group( ch, gch ) )
            continue;

        if ( count > 0 )
            toc_strlcat( json, ",", sizeof(json) );
        toc_strlcat( json, "{\"name\":", sizeof(json) );
        /* By name, as GROUP lists them; a wizinvis member stays hidden. */
        gmcp_json_append_quoted( json, sizeof(json),
            IS_NPC(gch) ? gch->short_descr
            : wizinvis_hides( gch, ch ) ? "someone" : gch->name );
        snprintf( number, sizeof(number),
            ",\"level\":%d,\"hp\":%d,\"mana\":%d,\"move\":%d,"
            "\"leader\":%s,\"here\":%s,\"you\":%s}",
            gch->level,
            gmcp_percent( gch->hit, gch->max_hit ),
            gmcp_percent( gch->mana, gch->max_mana ),
            gmcp_percent( gch->move, gch->max_move ),
            gch->leader == NULL ? "true" : "false",
            gch->in_room == ch->in_room ? "true" : "false",
            gch == ch ? "true" : "false" );
        toc_strlcat( json, number, sizeof(json) );
        count++;
    }
    toc_strlcat( json, "]}", sizeof(json) );

    if ( count < 2 )
        toc_strlcpy( json, "{\"members\":[]}", sizeof(json) );

    hash = gmcp_room_hash( json );
    if ( d->gmcp_group_valid && d->gmcp_last_group_hash == hash )
        return;

    telnet_send_gmcp( d, "Char.Group", json );
    d->gmcp_last_group_hash = hash;
    d->gmcp_group_valid = true;
}


/*
 * Who and what is in the room with you. Room.Info says what the room
 * is for; this says who is standing in it, which changes constantly
 * and so is its own message rather than another field there.
 */
void gmcp_send_chars( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    CHAR_DATA *rch;
    char json[MAX_STRING_LENGTH];
    char number[64];
    uint32_t hash;
    int count;
    bool first;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL || ch->in_room == NULL )
        return;

    toc_strlcpy( json, "{\"chars\":[", sizeof(json) );
    first = true;
    count = 0;

    for ( rch = ch->in_room->people; rch != NULL && count < 40;
          rch = rch->next_in_room )
    {
        if ( rch == ch || !can_see( ch, rch ) )
            continue;
        count++;

        if ( !first )
            toc_strlcat( json, ",", sizeof(json) );
        first = false;

        toc_strlcat( json, "{\"name\":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), PERS( rch, ch ) );
        toc_strlcat( json, ",\"npc\":", sizeof(json) );
        toc_strlcat( json, IS_NPC(rch) ? "true" : "false", sizeof(json) );
        toc_strlcat( json, ",\"aggressive\":", sizeof(json) );
        toc_strlcat( json,
            IS_NPC(rch) && IS_SET(rch->act, ACT_AGGRESSIVE) ? "true" : "false",
            sizeof(json) );
        toc_strlcat( json, ",\"level\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d", rch->level );
        toc_strlcat( json, number, sizeof(json) );
        toc_strlcat( json, ",\"percent\":", sizeof(json) );
        snprintf( number, sizeof(number), "%d",
                  gmcp_percent( rch->hit, rch->max_hit ) );
        toc_strlcat( json, number, sizeof(json) );
        toc_strlcat( json, ",\"fighting\":", sizeof(json) );
        toc_strlcat( json, rch->fighting != NULL ? "true" : "false",
                     sizeof(json) );
        toc_strlcat( json, "}", sizeof(json) );
    }

    toc_strlcat( json, "]}", sizeof(json) );

    hash = gmcp_room_hash( json );
    if ( d->gmcp_chars_valid && d->gmcp_last_chars_hash == hash )
        return;

    telnet_send_gmcp( d, "Room.Chars", json );
    d->gmcp_last_chars_hash = hash;
    d->gmcp_chars_valid = true;
}


/*
 * What is carried and what is worn.
 *
 * Unlike the others this hashes a cheap signature rather than the
 * finished payload: an inventory runs to dozens of items, this is
 * called from the main loop, and building all that string only to
 * throw it away four times a second is work nobody asked for. The
 * signature is integer arithmetic over what the pane shows of each
 * object: its vnum and wear slot, the bytes of its name as the payload
 * sends it, and whether this character can see it. The name is hashed
 * as text, never by pointer: REDEEM RESTRING and STRING free the old
 * name and str_dup the new, and the allocator may hand back the very
 * same address (2026-11-12: a renamed weapon kept its old name in the
 * pane). Sight is asked as the payload asks it (can_see_obj), so an
 * invisible thing appearing when DETECT INVIS lands, or going when it
 * wears off, sends the list again.
 */
static uint32_t gmcp_items_signature( const DESCRIPTOR_DATA *d, CHAR_DATA *ch )
{
    OBJ_DATA *obj;
    const unsigned char *name;
    uint32_t sig = 2166136261u;
    uint32_t count = 0;
    DString extra;

    /* Phase 3b: a dungeon item's own field (quality, sockets, binding) for
       a client that takes it; hashed as sent, so a stone set or a piece
       bound sends the list again, and so does taking up "Dungeon 1". */
    dstring_init( &extra );
    sig = ( sig ^ ( d->gmcp_dungeon ? 0x3du : 0xc2u ) ) * 16777619u;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        count++;
        sig = ( sig ^ (uint32_t)( obj->pIndexData != NULL
                                ? obj->pIndexData->vnum : 0 ) ) * 16777619u;
        sig = ( sig ^ (uint32_t)( obj->wear_loc + 2 ) ) * 16777619u;
        sig = ( sig ^ ( can_see_obj( ch, obj ) ? 0x5eu : 0xa1u ) ) * 16777619u;
        for ( name = (const unsigned char *)( obj->short_descr != NULL
                                              ? obj->short_descr : "" );
              *name != '\0'; ++name )
            sig = ( sig ^ (uint32_t)*name ) * 16777619u;
        sig = ( sig ^ 0xffu ) * 16777619u;     /* where one name ends */
        if ( d->gmcp_dungeon )
        {
            dstring_clear( &extra );
            if ( dungeon_item_gmcp( obj, &extra ) )
                for ( name = (const unsigned char *) dstring_cstr( &extra );
                      *name != '\0'; ++name )
                    sig = ( sig ^ (uint32_t)*name ) * 16777619u;
        }
    }
    dstring_free( &extra );

    return sig ^ count;
}

/*
 * How much Char.Items carries. It used to be built in a 4,096-byte array
 * and handed to telnet_send_gmcp, which drops anything past its 2,048-byte
 * frame: 72 things with 45-letter names (REDEEM RESTRING allows 45) ran
 * off the end, toc_strlcat cut the JSON mid-string, nothing reached the
 * client, and the signature was marked sent, so the pane kept showing a
 * list that was no longer true (review, 2026-11-12). Now the payload is a
 * bounded DString sent through telnet_send_gmcp_large, and it is always
 * whole: worn things first, each whole or not at all, within
 * GMCP_ITEMS_WORN_BYTES; then carried things, each whole or not at all,
 * at most GMCP_ITEMS_MAX_ENTRIES of them and only while what is worn and
 * the closing counts still fit in GMCP_ITEMS_MAX_BYTES. What was left out
 * is said: inventory_total and equipment_total are everything this
 * character carries or wears and can see, truncated and
 * equipment_truncated how many of those the lists leave out. The Mudlet
 * package draws the cut ("... and 3 more not shown").
 */
#define GMCP_ITEMS_MAX_ENTRIES  200
#define GMCP_ITEMS_MAX_BYTES    ( 24 * 1024 )
#define GMCP_ITEMS_WORN_BYTES   ( 8 * 1024 )
#define GMCP_ITEMS_TRAILER      192     /* the counts and the closing */

/* One object as the pane shows it: {"name":"..."}, and its slot if worn;
   a dungeon item's "dungeon" field for a client that takes it (phase 3b). */
static bool gmcp_items_entry( DString *entry, const OBJ_DATA *obj, bool worn,
                              bool dungeon )
{
    dstring_clear( entry );
    return dstring_append_cstr( entry, "{\"name\":" )
        && gmcp_dstring_append_quoted( entry,
               obj->short_descr != NULL ? obj->short_descr : "something" )
        && ( !worn || dstring_printf( entry, ",\"slot\":%d", obj->wear_loc ) )
        && ( !dungeon || dungeon_item_gmcp( obj, entry ) )
        && dstring_append_char( entry, '}' );
}

void gmcp_send_items( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    OBJ_DATA *obj;
    DString out, worn, entry;
    uint32_t sig;
    int worn_total = 0, worn_shown = 0;
    int carried_total = 0, carried_shown = 0;
    bool full = false;
    bool sent = false;
    bool ok = true;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL )
        return;

    sig = gmcp_items_signature( d, ch );
    if ( d->gmcp_items_valid && d->gmcp_last_items_sig == sig )
        return;

    dstring_init_limit( &out, GMCP_ITEMS_MAX_BYTES );
    dstring_init_limit( &worn, GMCP_ITEMS_WORN_BYTES );
    dstring_init( &entry );

    /* What is worn, whole entries only. */
    ok = dstring_append_char( &worn, '[' ) && ok;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc == WEAR_NONE || !can_see_obj( ch, obj ) )
            continue;
        worn_total++;
        if ( !full && gmcp_items_entry( &entry, obj, true, d->gmcp_dungeon )
          && dstring_fits( &worn, dstring_length( &entry ) + 2 ) )
        {
            if ( worn_shown > 0 )
                ok = dstring_append_char( &worn, ',' ) && ok;
            ok = dstring_append_cstr( &worn, dstring_cstr( &entry ) ) && ok;
            worn_shown++;
        }
        else
            full = true;
    }
    ok = dstring_append_char( &worn, ']' ) && ok;

    /* What is carried, while it and everything after it fit. */
    full = false;
    ok = dstring_append_cstr( &out, "{\"inventory\":[" ) && ok;
    for ( obj = ch->carrying; obj != NULL; obj = obj->next_content )
    {
        if ( obj->wear_loc != WEAR_NONE || !can_see_obj( ch, obj ) )
            continue;
        carried_total++;
        if ( !full && carried_shown < GMCP_ITEMS_MAX_ENTRIES
          && gmcp_items_entry( &entry, obj, false, d->gmcp_dungeon )
          && dstring_fits( &out, dstring_length( &entry ) + 1
                                 + dstring_length( &worn ) + GMCP_ITEMS_TRAILER ) )
        {
            if ( carried_shown > 0 )
                ok = dstring_append_char( &out, ',' ) && ok;
            ok = dstring_append_cstr( &out, dstring_cstr( &entry ) ) && ok;
            carried_shown++;
        }
        else
            full = true;        /* the list stops here, in order */
    }

    ok = dstring_append_cstr( &out, "],\"equipment\":" ) && ok;
    ok = dstring_append_cstr( &out, dstring_cstr( &worn ) ) && ok;
    ok = dstring_printf( &out,
        ",\"inventory_total\":%d,\"equipment_total\":%d,"
        "\"truncated\":%d,\"equipment_truncated\":%d}",
        carried_total, worn_total, carried_total - carried_shown,
        worn_total - worn_shown ) && ok;

    /* Room for all of that was kept at every step; a refusal now would be
       a broken payload, so nothing is sent and the next prompt tries
       again rather than marking a list the client never had. */
    if ( ok )
        sent = telnet_send_gmcp_large( d, "Char.Items", dstring_cstr( &out ),
                                       GMCP_ITEMS_MAX_BYTES );
    else
        bug( "gmcp_send_items: the payload did not fit its own bounds", 0 );

    dstring_free( &entry );
    dstring_free( &worn );
    dstring_free( &out );

    if ( sent )
    {
        d->gmcp_last_items_sig = sig;
        d->gmcp_items_valid = true;
    }
}


/*
 * One achievement, at the moment it is earned. Sent from the same
 * branch that prints the banner, so a client is told exactly when the
 * player is told and never for the silent catch-up awards a login can
 * hand out in bulk.
 */
void gmcp_send_achievement( CHAR_DATA *ch, const char *title,
                            const char *description, int points, int total )
{
    char json[MAX_STRING_LENGTH];
    char number[64];

    if ( ch == NULL || ch->desc == NULL || title == NULL )
        return;
    if ( !ch->desc->gmcp_enabled || ch->desc->connected != CON_PLAYING )
        return;
    gmcp_play_sound( ch, "achievement" );

    toc_strlcpy( json, "{\"title\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json), title );
    toc_strlcat( json, ",\"description\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json),
                             description != NULL ? description : "" );
    toc_strlcat( json, ",\"points\":", sizeof(json) );
    snprintf( number, sizeof(number), "%d", points );
    toc_strlcat( json, number, sizeof(json) );
    toc_strlcat( json, ",\"total\":", sizeof(json) );
    snprintf( number, sizeof(number), "%d", total );
    toc_strlcat( json, number, sizeof(json) );
    toc_strlcat( json, "}", sizeof(json) );

    telnet_send_gmcp( ch->desc, "Char.Achievement", json );
}


void gmcp_send_channel( DESCRIPTOR_DATA *d, const char *channel,
                        const char *speaker, const char *text )
{
    char json[MAX_STRING_LENGTH];
    char number[64];

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;
    if ( channel == NULL || text == NULL )
        return;

    toc_strlcpy( json, "{\"channel\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json), channel );
    toc_strlcat( json, ",\"speaker\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json),
                             speaker != NULL ? speaker : "" );
    toc_strlcat( json, ",\"text\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json), text );

    /* The colour this listener chose for the channel, so the client's
       chat window matches its main window. Absent with colour off. */
    {
        CHAR_DATA *who = d->original != NULL ? d->original : d->character;
        const char *colour = who != NULL
            ? color_name( who, channel_color_category( channel ) ) : NULL;

        if ( colour != NULL )
        {
            toc_strlcat( json, ",\"color\":", sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json), colour );
        }
    }
    toc_strlcat( json, ",\"time\":", sizeof(json) );
    snprintf( number, sizeof(number), "%ld", (long)current_time );
    toc_strlcat( json, number, sizeof(json) );
    toc_strlcat( json, "}", sizeof(json) );

    telnet_send_gmcp( d, "Comm.Channel", json );
}


/*
 * One room of a Hyrule dungeon's floor plan, for the client's map: sent by
 * hyrule_send_map (hyrule.c), room by room, when the character comes to hold
 * that dungeon's map. The starter map leaves the dungeons out (owner,
 * 2026-10-04), so a dungeon is drawn only once its map is found -- or room
 * by room as it is walked. x and y are the plan's column and row, z is -1
 * for a cellar. Exits are the ones Room.Info would name: a wall not yet
 * bombed is still secret and is left out.
 */
void gmcp_send_map_room( DESCRIPTOR_DATA *d, ROOM_INDEX_DATA *room, int level,
                         int x, int y, int z )
{
    char json[MAX_TELNET_SUBNEG - 64];
    char number[96];
    int direction;
    bool first = true;

    if ( d == NULL || room == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    snprintf( json, sizeof(json), "{\"level\":%d,\"num\":%d,\"name\":", level, room->vnum );
    gmcp_json_append_quoted( json, sizeof(json), room->name );
    /* The dungeon's own map area (hyrule_map_area_name), the one Room.Info
       names for it too, never the overworld's. */
    toc_strlcat( json, ",\"area\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json),
        hyrule_map_area_name( level ) != NULL ? hyrule_map_area_name( level )
        : room->area != NULL ? gmcp_area_name(room->area->name) : "Unknown Area" );
    toc_strlcat( json, ",\"environment\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json),
        room->sector_type >= 0 && room->sector_type < SECT_MAX
            ? gmcp_sector_name[room->sector_type] : "unknown" );
    snprintf( number, sizeof(number), ",\"x\":%d,\"y\":%d,\"z\":%d,\"exits\":{", x, y, z );
    toc_strlcat( json, number, sizeof(json) );
    for ( direction = 0; direction < 10; ++direction )
    {
        EXIT_DATA *exit_data = room->exit[direction];

        if ( exit_data == NULL || exit_data->u1.to_room == NULL
        ||   IS_SET(exit_data->exit_info, EX_SECRET) )
            continue;
        if ( !first )
            toc_strlcat( json, ",", sizeof(json) );
        first = false;
        gmcp_json_append_quoted( json, sizeof(json), gmcp_direction_name[direction] );
        snprintf( number, sizeof(number), ":%d", exit_data->u1.to_room->vnum );
        toc_strlcat( json, number, sizeof(json) );
    }
    toc_strlcat( json, "}}", sizeof(json) );
    telnet_send_gmcp( d, "Hyrule.MapRoom", json );
}

/* The end of a floor plan: the client links the rooms it has been sent. */
void gmcp_send_map_done( DESCRIPTOR_DATA *d, int level, int rooms )
{
    char json[96];

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;
    snprintf( json, sizeof(json), "{\"level\":%d,\"rooms\":%d}", level, rooms );
    telnet_send_gmcp( d, "Hyrule.MapDone", json );
}

void gmcp_send_room( DESCRIPTOR_DATA *d )
{
    CHAR_DATA *ch;
    ROOM_INDEX_DATA *room;
    EXIT_DATA *exit_data;
    char json[MAX_STRING_LENGTH];
    char number[64];
    int direction;
    bool first_exit;
    uint32_t room_hash;

    if ( d == NULL || !d->gmcp_enabled || d->connected != CON_PLAYING )
        return;

    ch = d->character;
    if ( ch == NULL || ch->in_room == NULL )
        return;

    room = ch->in_room;
    gmcp_send_discord( d );     /* the area may have changed */

    snprintf( json, sizeof(json), "{\"num\":%d,\"name\":", room->vnum );
    gmcp_json_append_quoted( json, sizeof(json), room->name );
    toc_strlcat( json, ",\"area\":", sizeof(json) );
    {
        /* A random dungeon's room: its floor's own area, "Dungeon
           <run>-<floor>", so a mapper keeps each floor of each run apart
           (map audit, Dec 3, 2026). */
        char floor_area[48];
        int fx, fy, fz;
        bool fwhole = false;

        gmcp_json_append_quoted( json, sizeof(json),
            dungeon_map_place( d, room, floor_area, sizeof(floor_area), &fx, &fy, &fz, &fwhole )
                ? floor_area
                : room->area != NULL ? gmcp_area_name(room->area->name) : "Unknown Area" );
    }
    toc_strlcat( json, ",\"environment\":", sizeof(json) );
    gmcp_json_append_quoted( json, sizeof(json),
        room->sector_type >= 0 && room->sector_type < SECT_MAX
            ? gmcp_sector_name[room->sector_type] : "unknown" );
    toc_strlcat( json, ",\"exits\":{", sizeof(json) );

    first_exit = true;
    for ( direction = 0; direction < 10; ++direction )
    {
        exit_data = room->exit[direction];
        if ( exit_data == NULL || exit_data->u1.to_room == NULL
          || IS_SET(exit_data->exit_info, EX_SECRET)
          || !can_see_room(ch, exit_data->u1.to_room)
          /* A dungeon's compass way not yet made (the side passage, until
             first taken) leads back to its own room: a loop on the map. */
          || ( exit_data->u1.to_room == room && direction < 4 && dungeon_room( room ) ) )
            continue;

        if ( !first_exit )
            toc_strlcat( json, ",", sizeof(json) );
        first_exit = false;
        gmcp_json_append_quoted( json, sizeof(json),
                                 gmcp_direction_name[direction] );
        toc_strlcat( json, ":", sizeof(json) );
        snprintf( number, sizeof(number), "%d", exit_data->u1.to_room->vnum );
        toc_strlcat( json, number, sizeof(json) );
    }

    /*
     * Doors, for the exits listed above. A client that knows a door is
     * shut can open it before walking into it rather than after; one
     * that does not spends a timeout finding out.
     */
    toc_strlcat( json, "},\"doors\":{", sizeof(json) );

    first_exit = true;
    for ( direction = 0; direction < 10; ++direction )
    {
        const char *state;

        exit_data = room->exit[direction];
        if ( exit_data == NULL || exit_data->u1.to_room == NULL
          || IS_SET(exit_data->exit_info, EX_SECRET)
          || !IS_SET(exit_data->exit_info, EX_ISDOOR)
          || !can_see_room(ch, exit_data->u1.to_room) )
            continue;

        state = IS_SET(exit_data->exit_info, EX_LOCKED) ? "locked"
              : IS_SET(exit_data->exit_info, EX_CLOSED) ? "closed"
              : "open";

        if ( !first_exit )
            toc_strlcat( json, ",", sizeof(json) );
        first_exit = false;
        gmcp_json_append_quoted( json, sizeof(json),
                                 gmcp_direction_name[direction] );
        toc_strlcat( json, ":", sizeof(json) );
        gmcp_json_append_quoted( json, sizeof(json), state );
    }

    toc_strlcat( json, "},\"flags\":[", sizeof(json) );

    first_exit = true;
    for ( direction = 0; gmcp_room_flag[direction].name != NULL; ++direction )
    {
        if ( !IS_SET(room->room_flags, gmcp_room_flag[direction].flag) )
            continue;
        if ( !first_exit )
            toc_strlcat( json, ",", sizeof(json) );
        first_exit = false;
        gmcp_json_append_quoted( json, sizeof(json),
                                 gmcp_room_flag[direction].name );
    }

    /*
     * What the room is for. A shopkeeper or a guildmaster is the reason
     * to come back to a room and the reason to label it on a map. These
     * are services and not an inventory of who is standing about, so a
     * mobile wandering through changes nothing and does not churn the
     * payload hash.
     */
    toc_strlcat( json, "],\"services\":[", sizeof(json) );

    first_exit = true;
    {
        static const char * const role_name[GMCP_ROLE_MAX] =
            { "shop", "quest", "practice", "train", "healer" };
        CHAR_DATA *rch;
        bool seen[GMCP_ROLE_MAX];
        int index;

        for ( index = 0; index < GMCP_ROLE_MAX; ++index )
            seen[index] = false;

        for ( rch = room->people; rch != NULL; rch = rch->next_in_room )
        {
            int role = -1;

            if ( !IS_NPC(rch) || !can_see(ch, rch) )
                continue;

            if ( rch->pIndexData != NULL && rch->pIndexData->pShop != NULL )
                role = 0;
            else if ( IS_SET(rch->act, ACT_QUESTM) )
                role = 1;
            else if ( IS_SET(rch->act, ACT_PRACTICE) )
                role = 2;
            else if ( IS_SET(rch->act, ACT_TRAIN) )
                role = 3;
            else if ( IS_SET(rch->act, ACT_IS_HEALER) )
                role = 4;

            /* Two shopkeepers in a room is one "shop", not two. */
            if ( role < 0 || seen[role] )
                continue;
            seen[role] = true;

            if ( !first_exit )
                toc_strlcat( json, ",", sizeof(json) );
            first_exit = false;
            gmcp_json_append_quoted( json, sizeof(json), role_name[role] );
        }
    }

    toc_strlcat( json, "],\"indoors\":", sizeof(json) );
    toc_strlcat( json,
        IS_SET(room->room_flags, ROOM_INDOORS) ? "true" : "false",
        sizeof(json) );

    /*
     * Where the map draws a room the atlas does not hold: a Hyrule dungeon's
     * room, in that dungeon's own area at its square of the floor plan
     * (hyrule_map_place), the same square Hyrule.MapRoom gives it. "area"
     * above stays the game's area name; this is only the map's.
     */
    {
        int level;
        int x;
        int y;
        int z;
        char dungeon_area[48];
        bool whole = false;

        if ( hyrule_map_place( room, &level, &x, &y, &z ) )
        {
            toc_strlcat( json, ",\"map\":{\"area\":", sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json), hyrule_map_area_name( level ) );
            snprintf( number, sizeof(number), ",\"x\":%d,\"y\":%d,\"z\":%d}", x, y, z );
            toc_strlcat( json, number, sizeof(json) );
        }
        /* A random dungeon's floor: its own map area, "Dungeon <run>-<floor>",
           for a client that takes the floor maps (dungeon_map.c). */
        else if ( dungeon_map_place( d, room, dungeon_area, sizeof(dungeon_area),
                                     &x, &y, &z, &whole ) )
        {
            toc_strlcat( json, ",\"map\":{\"area\":", sizeof(json) );
            gmcp_json_append_quoted( json, sizeof(json), dungeon_area );
            snprintf( number, sizeof(number), ",\"x\":%d,\"y\":%d,\"z\":%d%s}", x, y, z,
                      whole ? ",\"whole\":true" : "" );
            toc_strlcat( json, number, sizeof(json) );
        }
    }
    toc_strlcat( json, "}", sizeof(json) );

    room_hash = gmcp_room_hash( json );
    if ( d->gmcp_last_room == room->vnum
      && d->gmcp_last_room_hash == room_hash )
        return;

    telnet_send_gmcp( d, "Room.Info", json );

    d->gmcp_last_room = room->vnum;
    d->gmcp_last_room_hash = room_hash;

    /* A random dungeon's floor map: Dungeon.End for a floor left, then the
       floor (Dungeon.Map) or what this room reveals (Dungeon.Room). */
    dungeon_map_room_sent( d, room );

    /* Walking into a Hyrule dungeon with its map in hand draws the whole
       dungeon, once a session (hyrule.c). */
    hyrule_map_on_arrival( ch );
}
