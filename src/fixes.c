/*
 * Fixing characters at their next login (owner, 2026-10-21: a standard
 * way to correct players after a bug fix).
 *
 * Player files live on the game host, and the state sync only ever
 * copies them from the host to git, never back, so a character cannot be
 * corrected by editing a file in the repository: the next sync overwrites
 * the edit and the game never reads it. A correction is code instead --
 * a row in player_fixes below -- and it runs when the character next
 * logs in, where it can tell them what changed.
 *
 * Each fix has an id that is never changed and never reused. A character
 * keeps the ids of the fixes already applied to them, saved as
 * `Fixes <id> <id> ...~` under case 'F', so each fix runs once per
 * character. A character made after a fix was written was made correct,
 * so a brand new character is marked as having every fix without running
 * any. An old file with no Fixes line has had none, and gets each one at
 * its next login.
 *
 * Writing a fix:
 *  - a static function `bool fix_<what>( CHAR_DATA *ch )` that decides
 *    for itself whether the character needs it (staff, class, level...),
 *    changes what it must, tells the player in plain words, and returns
 *    true when it changed anything. It must be safe to run on anyone.
 *  - a row at the end of player_fixes with a new id (date and a word or
 *    two), a line for the log, and whether staff get it too: a fix
 *    that is not for staff skips them and leaves them unmarked, so it
 *    reaches a builder whose trust is later taken away.
 *  - a test that plants the bug's leftovers in a test character's file,
 *    logs in and checks the correction, and that a second login does
 *    nothing.
 * The runner logs and WIZINFOs every fix that changed something, and
 * saves the character once afterwards.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "merc.h"
#include "interp.h"

typedef struct player_fix
{
    const char *id;                     /* never changed, never reused */
    const char *what;                   /* for the log */
    bool      (*apply)( CHAR_DATA *ch );
    bool        staff_too;              /* false: staff skip it, unmarked */
} PLAYER_FIX;

/* Whether this login's mage-groups fix found the creation bug's groups:
   the weapon fix, which runs next, trusts that over its own guess. Reset
   by player_fixes_login for every character. */
static bool fix_found_mage_groups;

static bool fix_stray_mage_groups( CHAR_DATA *ch )
{
    fix_found_mage_groups = rescind_stray_mage_groups( ch );
    return fix_found_mage_groups;
}

/*
 * The same creation bug ran the class's weapon floors for class 0 too,
 * so every new non-mage started with the mage's -- dagger at 80, whip at
 * 20 -- wherever those beat their own, and a weapon still at exactly that
 * value goes back to the class's own; anything trained off it stays.
 *
 * Only for a character the bug made. Nothing on file dates a character,
 * and the small mage values (spear 8, axe 10, flail 7) are easy to reach
 * by use, so one weapon on one of them proves nothing: an older thief
 * whose spear had climbed to 8 would have lost three points (found in
 * review, 2026-10-21, before it touched anyone). A victim is a character
 * this same login just took the mage groups from, or one holding two or
 * more weapons at exactly the mage's values -- the bug set them all at
 * once, and use does not land two of them on the mark by chance.
 */
static bool fix_mage_weapon_floors( CHAR_DATA *ch )
{
    static sh_int *const prof_gsn[8] =
    {
        &gsn_sword, &gsn_dagger, &gsn_spear,  &gsn_mace,
        &gsn_axe,   &gsn_flail,  &gsn_whip,   &gsn_polearm
    };
    char list[MAX_STRING_LENGTH];
    char buf[MAX_STRING_LENGTH * 2];
    int i, matches;

    if ( IS_NPC(ch) || ch->pcdata == NULL || ch->class == CLASS_MAGE
    ||   ch->class < 0 || ch->class >= MAX_CLASS )
        return false;
    list[0] = '\0';
    matches = 0;
    for ( i = 0; i < 8; i++ )
    {
        int sn = *prof_gsn[i];
        int mage = class_table[CLASS_MAGE].weapon_prof[i];

        if ( sn > 0 && mage > class_table[ch->class].weapon_prof[i]
        &&   ch->pcdata->learned[sn] == mage )
            matches++;
    }
    if ( matches == 0 || ( matches < 2 && !fix_found_mage_groups ) )
        return false;
    for ( i = 0; i < 8; i++ )
    {
        int sn = *prof_gsn[i];
        int mage = class_table[CLASS_MAGE].weapon_prof[i];
        int own = class_table[ch->class].weapon_prof[i];

        if ( sn <= 0 || mage <= own || ch->pcdata->learned[sn] != mage )
            continue;
        ch->pcdata->learned[sn] = (int16_t) own;
        snprintf( buf, sizeof(buf), "%s%s %d%% to %d%%",
                  list[0] != '\0' ? ", " : "", skill_table[sn].name, mage, own );
        toc_strlcat( list, buf, sizeof(list) );
    }
    if ( list[0] == '\0' )
        return false;
    snprintf( buf, sizeof(buf), "{0BA correction:{00 the same mistake started you "
              "with a mage's weapon skills.  Back to your class's own: %s.\n\r",
              list );
    send_to_char( buf, ch );
    snprintf( buf, sizeof(buf), "Mage weapon floors: %s's %s.", ch->name, list );
    log_string( buf );
    return true;
}

/*
 * A Hyrule chest refills at every reset, and until 2026-10-29 nothing
 * stopped a character who already held a dungeon's Triforce shard from
 * taking it again (get_obj now refuses). Trentlin replayed Level 1 on
 * 2026-10-21 and came out with two first shards. They are NODROP, so the
 * spare could go nowhere; it is taken back, keeping one of each.
 */
static bool fix_spare_triforce_shards( CHAR_DATA *ch )
{
    int spare[HYRULE_PIECE_LAST_VNUM - HYRULE_PIECE_FIRST_VNUM + 1];
    bool seen[HYRULE_PIECE_LAST_VNUM - HYRULE_PIECE_FIRST_VNUM + 1];
    OBJ_DATA *obj;
    OBJ_DATA *obj_next;
    char buf[MAX_STRING_LENGTH];
    int count = 0;
    int i;

    if ( IS_NPC(ch) )
        return false;
    memset( seen, 0, sizeof(seen) );
    memset( spare, 0, sizeof(spare) );
    /* Every spare, however many: the fix is marked done once it runs, so
       one it left would stay for good (review, 2026-10-30: a cap of 64
       left 16 of 80). A shard holds nothing, so taking one out leaves
       the rest of the list as it was; the next is read first. */
    for ( obj = ch->carrying; obj != NULL; obj = obj_next )
    {
        int vnum = obj->pIndexData != NULL ? obj->pIndexData->vnum : 0;

        obj_next = obj->next_content;
        if ( vnum < HYRULE_PIECE_FIRST_VNUM || vnum > HYRULE_PIECE_LAST_VNUM )
            continue;
        if ( !seen[vnum - HYRULE_PIECE_FIRST_VNUM] )
        {
            seen[vnum - HYRULE_PIECE_FIRST_VNUM] = true;
            continue;
        }
        spare[vnum - HYRULE_PIECE_FIRST_VNUM]++;
        count++;
        extract_obj( obj );
    }
    if ( count == 0 )
        return false;
    for ( i = 0; i < HYRULE_PIECE_LAST_VNUM - HYRULE_PIECE_FIRST_VNUM + 1; i++ )
        if ( spare[i] > 0 )
        {
            snprintf( buf, sizeof(buf), "Spare Triforce shard: %d of %s's object %d "
                      "taken back.", spare[i], ch->name, HYRULE_PIECE_FIRST_VNUM + i );
            log_string( buf );
        }
    snprintf( buf, sizeof(buf), "{0BA correction:{00 you were carrying %s Triforce "
              "shard%s you already had, from a chest that refilled.  The spare%s "
              "%s been taken back; you keep one of each.\n\r",
              count == 1 ? "a" : "copies of", count == 1 ? "" : "s",
              count == 1 ? "" : "s", count == 1 ? "has" : "have" );
    send_to_char( buf, ch );
    return true;
}

/*
 * Quest tokens were bound to the file Id, which two characters can share
 * (review, 2026-11-12). Those a character carries, wears or keeps that
 * carry their own old tag are bound to their serial (quest.c); one with
 * somebody else's tag, or naming somebody else, is left alone and stays
 * unusable to them. Tokens are not saved in a player file, so this finds
 * one only where a corpse brought it back; it is harmless on anyone.
 */
static bool fix_quest_token_serials( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int count = quest_token_rebind_legacy( ch );

    if ( count == 0 )
        return false;
    snprintf( buf, sizeof(buf), "{0BA correction:{00 %s quest item%s you hold %s been "
              "bound to you alone; nobody who shares your old number can take %s.\n\r",
              count == 1 ? "a" : "your", count == 1 ? "" : "s",
              count == 1 ? "has" : "have", count == 1 ? "it" : "them" );
    send_to_char( buf, ch );
    return true;
}

/*
 * A Hyrule dungeon's map, compass and small keys crumble once it is left
 * (hyrule.c, owner 2026-11-12). Characters who left one before that carry
 * them still: those that serve a dungeon they are not in now go the same
 * way (inside a dungeon, its own stay). The maps they taught are kept.
 */
static bool fix_hyrule_dungeon_leftovers( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int count;

    if ( IS_NPC(ch) || IS_IMMORTAL(ch) )
        return false;
    count = hyrule_crumble_leftovers( ch );
    if ( count == 0 )
        return false;
    snprintf( buf, sizeof(buf), "Hyrule leftovers: %d of %s's dungeon-only objects crumbled.",
              count, ch->name );
    log_string( buf );
    return true;
}

/* Visits and maps saved under a holiday copy's own name (Hallows End
   2026, before the copy came to stand for its area): moved to the area. */
static bool fix_season_area_ids( CHAR_DATA *ch )
{
    if ( achievement_season_ids_migrate( ch ) == 0 )
        return false;
    map_known_changed( ch );
    send_to_char( "{0BA correction:{00 the areas you visited, mapped or explored during a "
                  "holiday are now counted as the areas they stand for.\n\r", ch );
    return true;
}

/* Mana or endurance a 16-bit store wrapped negative before 2026-11-13
   (a step stored (int16_t)(move - cost): 41,287 read -24,249) and the
   tick has been climbing back from at a few dozen a tick ever since. A
   negative mana or endurance is never legitimate, so put back what was
   there: the wrapped value plus 65,536 when that is a value the maximum
   allows, else nothing below zero. Hit points are left alone -- below
   zero is a death the loader already answers (revive_at_load). */
static bool fix_pool_unwrap( long *pool, long max )
{
    long unwrapped;

    if ( *pool >= 0 )
        return false;
    unwrapped = *pool + 65536L;
    *pool = ( max > 32767L && unwrapped >= 0 && unwrapped <= max ) ? unwrapped : 0;
    return true;
}

static bool fix_wrapped_pools( CHAR_DATA *ch )
{
    long mana = ch->mana, move = ch->move;
    bool fixed_mana = fix_pool_unwrap( &mana, ch->max_mana );
    bool fixed_move = fix_pool_unwrap( &move, ch->max_move );
    char buf[MAX_STRING_LENGTH];

    if ( !fixed_mana && !fixed_move )
        return false;
    snprintf( buf, sizeof(buf), "Wrapped pools: %s's mana %d -> %ld, endurance %d -> %ld.",
              ch->name, ch->mana, mana, ch->move, move );
    log_string( buf );
    ch->mana = (int) mana;
    ch->move = (int) move;
    send_to_char( "{0BA correction:{00 an old bug had turned your endurance or mana negative; "
                  "it is back to what it was.\n\r", ch );
    return true;
}

/* Hyrule's boss and chest achievements for every Triforce piece held
   (achievement_hyrule_piece_credit, achievements.c). */
static bool fix_hyrule_piece_credit( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    int given;

    if ( IS_NPC(ch) || ( given = achievement_hyrule_piece_credit( ch ) ) == 0 )
        return false;
    snprintf( buf, sizeof(buf), "Hyrule piece credit: %s given %d achievement%s.",
              ch->name, given, given == 1 ? "" : "s" );
    log_string( buf );
    send_to_char( "{0BA correction:{00 the Triforce pieces you hold prove guardians beaten "
                  "and chests opened that an old bug never credited you for; those "
                  "achievements are yours now.\n\r", ch );
    return true;
}

/*
 * Shout bans saved before COMM_SHOUTBAN (2026-12-01). Until then
 * COMM_NOSHOUT was both staff NOSHOUT's ban and the player's own SHOUT
 * typed alone, and since then it is only the second, so a ban saved
 * earlier could be lifted by typing SHOUT. Not every one is a ban, and
 * nothing the game keeps records who set it: NOSHOUT wrote no ledger or
 * penalty line, and the WARN and jail records do not mention shouts. What
 * does tell is the bits staff alone set (review, 2026-12-01):
 *  - COMM_MUTE: MUTE set NOSHOUT along with it;
 *  - COMM_NOTELL or COMM_NOEMOTE: only NOTELL, NOEMOTE and MUTE set them;
 *  - COMM_NOCHANNELS, unless a sentence imposed it (JAIL set it, and a
 *    sentence from before JailInfo cannot say whether it did).
 * With any of them the bit is taken for the ban: COMM_SHOUTBAN, and the
 * shouts-off setting the player never chose is cleared (the old bit kept
 * them from hearing shouts as well). With none it is kept as the player's
 * own setting -- one plain NOSHOUT looks exactly like it -- and the log
 * and online staff are told, once, so a ban can be given again.
 */
static bool fix_shout_ban_bit( CHAR_DATA *ch )
{
    char buf[MAX_STRING_LENGTH];
    char evidence[64];          /* " mute notell noemote nochannels" */
    bool jail_may_own;

    if ( IS_NPC(ch) || ch->pcdata == NULL
    ||   !IS_SET(ch->comm, COMM_NOSHOUT) || IS_SET(ch->comm, COMM_SHOUTBAN) )
        return false;

    jail_may_own = is_jailed( ch )
        && ( ch->pcdata->jail_added & ( JAIL_ADDED_NOCHANNELS | JAIL_LEGACY ) );
    evidence[0] = '\0';
    if ( IS_SET(ch->comm, COMM_MUTE) )
        toc_strlcat( evidence, " mute", sizeof(evidence) );
    if ( IS_SET(ch->comm, COMM_NOTELL) )
        toc_strlcat( evidence, " notell", sizeof(evidence) );
    if ( IS_SET(ch->comm, COMM_NOEMOTE) )
        toc_strlcat( evidence, " noemote", sizeof(evidence) );
    if ( IS_SET(ch->comm, COMM_NOCHANNELS) && !jail_may_own )
        toc_strlcat( evidence, " nochannels", sizeof(evidence) );

    if ( evidence[0] == '\0' )
    {
        snprintf( buf, sizeof(buf),
                  "Shout ban check: %s has shouts off and no other restriction, "
                  "kept as their own setting; if it was a NOSHOUT, give it again.",
                  ch->name );
        log_string( buf );
        wizinfo( buf, LEVEL_IMMORTAL );
        return false;
    }

    REMOVE_BIT( ch->comm, COMM_NOSHOUT );
    SET_BIT( ch->comm, COMM_SHOUTBAN );
    snprintf( buf, sizeof(buf),
              "Shout ban: %s's saved NOSHOUT stood with%s; it is the staff shout ban now.",
              ch->name, evidence );
    log_string( buf );
    send_to_char( "{0BA correction:{00 the shout ban staff placed on you stays; "
                  "SHOUT on its own now only turns hearing shouts off and on.\n\r", ch );
    return true;
}

/* Whether sn belongs to any group other than `skip_gn` that ch knows. */
static bool fix_spell_in_other_known_group( const CHAR_DATA *ch, int sn, int skip_gn )
{
    int gn, i;

    if ( sn <= 0 || sn >= MAX_SKILL || skill_table[sn].name == NULL )
        return false;
    for ( gn = 0; gn < MAX_GROUP; gn++ )
    {
        if ( gn == skip_gn || !ch->pcdata->group_known[gn] || group_table[gn].name == NULL )
            continue;
        for ( i = 0; i < MAX_IN_GROUP && group_table[gn].spells[i] != NULL; i++ )
            if ( !str_cmp( group_table[gn].spells[i], skill_table[sn].name ) )
                return true;
    }
    return false;
}

/* Arcane studies was restricted to mages and clerics (owner, 2026-12-16).
   Remove it and its spells from any non-mage/non-cleric who does not have
   them from another known group (e.g. cleric/mage guild or prior life), and
   refund the 8 trains plus estimated practices spent on those spells. */
static bool fix_arcane_studies( CHAR_DATA *ch )
{
    static const char *const spells[] = {
        "earthquake", "plague", "harm", "major globe", "vortex"
    };
    int gn, i, removed = 0, trains = 0, pracs = 0;
    bool had_group = false;

    if ( ch->class == CLASS_MAGE || ch->class == CLASS_CLERIC )
        return false;
    gn = group_lookup( "arcane studies" );
    if ( gn >= 0 && ch->pcdata->group_known[gn] )
    {
        ch->pcdata->group_known[gn] = false;
        had_group = true;
        trains = 8;
        ch->train = sh_int_clamp( ch->train + trains );
    }
    for ( i = 0; i < (int)( sizeof(spells) / sizeof(spells[0]) ); i++ )
    {
        int sn = skill_lookup( spells[i] );

        if ( sn <= 0 || ch->pcdata->learned[sn] <= 0 )
            continue;
        if ( ch->pcdata->granted[sn] )
            continue;
        if ( fix_spell_in_other_known_group( ch, sn, gn ) )
            continue;
        if ( had_group && ch->pcdata->learned[sn] > 1 )
        {
            int step = UMAX( 10, int_app[get_curr_stat( ch, STAT_INT )].learn );
            int spent = ( ch->pcdata->learned[sn] - 1 + step - 1 ) / step;

            pracs += spent;
        }
        ch->pcdata->learned[sn] = 0;
        removed++;
    }
    if ( !had_group && removed == 0 )
        return false;
    if ( pracs > 0 )
        ch->practice = sh_int_clamp( ch->practice + pracs );
    {
        char buf[MAX_STRING_LENGTH];

        if ( trains > 0 || pracs > 0 )
            snprintf( buf, sizeof(buf),
                      "{0BA correction:{00 Arcane Studies is now for mages and clerics only.  "
                      "It has been removed from your character, and %d train%s and %d practice%s "
                      "have been refunded.\n\r",
                      trains, trains == 1 ? "" : "s",
                      pracs, pracs == 1 ? "" : "s" );
        else
            snprintf( buf, sizeof(buf),
                      "{0BA correction:{00 Arcane Studies spells are now for mages and clerics only "
                      "and have been removed from your character.\n\r" );
        send_to_char( buf, ch );
    }
    return true;
}

static const PLAYER_FIX player_fixes[] =
{
    /* Creation gave every new non-mage the mage's starting groups,
       2026-09-19 to 2026-10-21 (skills.c). */
    { "20261021-mage-groups", "mage spells from the creation bug",
      fix_stray_mage_groups, false },
    /* The same bug's mage weapon floors (dagger 80, whip 20...). */
    { "20261021-mage-weapons", "mage weapon skills from the creation bug",
      fix_mage_weapon_floors, false },
    /* A refilled Hyrule chest gave a second copy of a held shard. */
    { "20261029-spare-shards", "spare Triforce shards from a refilled chest",
      fix_spare_triforce_shards, false },
    /* The same sweep again, for those the first visited: it took back at
       most 64 and was marked done whatever it left, so lifting the cap
       reached nobody it had already marked (review, 2026-10-30). The
       sweep keeps one of each and takes nothing from anyone without a
       spare, so running it twice is harmless. */
    { "20261030-spare-shards-again", "spare Triforce shards the first sweep left",
      fix_spare_triforce_shards, false },
    /* Quest tokens bound to the shared Id, bound to the serial. Staff
       too: binding a token to its holder takes nothing from anybody. */
    { "20261112-quest-serial", "quest items bound to the old Id",
      fix_quest_token_serials, true },
    /* Hyrule dungeon maps, compasses and small keys carried out of their
       dungeon before they crumbled on leaving. Run for every trust, so a
       mortal trusted to build gets it too; the function leaves immortals
       by level alone, as the crumbling does. */
    { "20261112-hyrule-crumble", "Hyrule dungeon items carried out of their dungeon",
      fix_hyrule_dungeon_leftovers, true },
    /* Areas recorded under dresden_halloween.are and the other holiday
       copies, moved to the base area (season_base_area, 2026-11-13).
       Moving an id takes nothing from anybody, so staff too. */
    { "20261114-season-area-ids", "holiday areas recorded under the copy's name",
      fix_season_area_ids, true },
    /* Mana and endurance a 16-bit store wrapped negative before the
       2026-11-13 fix (Killuminati's endurance, -24,249 of 100,000). Staff
       too: it gives back only what the wrap took. */
    { "20261116-wrapped-pools", "mana or endurance wrapped negative by an old 16-bit store",
      fix_wrapped_pools, true },
    /* Boss and chest achievements a held Triforce piece proves: a guardian
       that died outside its chamber gave none, and before 2026-11-13 only
       the first to open a chest got its row (players' logs, 2026-11-23).
       Staff skip without marking; the function gives mortals only. */
    { "20261123-hyrule-piece-credit", "Hyrule boss and chest achievements a held piece proves",
      fix_hyrule_piece_credit, false },
    /* A shout ban saved in COMM_NOSHOUT, before COMM_SHOUTBAN: moved to
       the new bit where the file shows staff set it, kept as the player's
       setting and named to staff where it does not. Staff too: an
       immortal can be shout-banned by a higher one. */
    { "20261201-shout-ban", "a shout ban saved in the old shouts-off bit",
      fix_shout_ban_bit, true },
    /* Arcane studies restricted to mages and clerics (owner, 2026-12-16):
       remove from non-mage/cleric characters and refund trains/practices. */
    { "20261216-arcane-studies", "arcane studies removed from non-mage/cleric with refund",
      fix_arcane_studies, true },
};

#define PLAYER_FIX_COUNT ( (int)( sizeof(player_fixes) / sizeof(player_fixes[0]) ) )

/* Whether `id` is one of the space-separated words in `done`. */
static bool fix_done( const char *done, const char *id )
{
    char word[MAX_INPUT_LENGTH];
    const char *p = done;

    if ( done == NULL )
        return false;
    while ( *p != '\0' )
    {
        size_t n = 0;

        while ( *p == ' ' )
            p++;
        while ( *p != '\0' && *p != ' ' && n < sizeof(word) - 1 )
            word[n++] = *p++;
        word[n] = '\0';
        while ( *p != '\0' && *p != ' ' )
            p++;
        if ( word[0] != '\0' && !strcmp( word, id ) )
            return true;
    }
    return false;
}

/*
 * The Fixes list holds two kinds of word: the ids of login fixes, which
 * are kept for ever, and restore:<receipt> marks, which say a transfer
 * reached the player's file. A mark matters only while its receipt is
 * open: once the ledger says committed, the ledger is the record, and the
 * mark is dropped the next time the list is written. Nothing else is
 * ever dropped -- not a migration marker, not a mark whose receipt is
 * pending or unknown to the ledger (a git restore from before it).
 *
 * The list was built in a 4096-byte buffer, so a long one lost its tail
 * -- the newest mark and every word after the cut -- without a word
 * (review, 2026-10-27). It is built to its real size now, and a mark that
 * would take it past PLAYER_FIXES_MAX is refused, so a caller can say no
 * before it moves anything.
 */
static bool fix_word_spent( const char *word )
{
    return !strncmp( word, "restore:", 8 )
        && recovery_request_state( word + 8 ) == RECOVERY_COMMITTED;
}

/* The list with every spent mark taken out, `skip` (if any) left out,
   and `add` (if any) put on the end, freshly allocated; NULL past the
   limit or out of memory. */
static char *fix_list_build( const char *done, const char *skip, const char *add )
{
    size_t cap = ( done != NULL ? strlen( done ) : 0 ) + ( add != NULL ? strlen( add ) : 0 ) + 2;
    char *out = malloc( cap );
    size_t len = 0;
    const char *p = done != NULL ? done : "";

    if ( out == NULL )
        return NULL;
    out[0] = '\0';
    while ( *p != '\0' )
    {
        const char *w;
        size_t n;

        while ( *p == ' ' )
            p++;
        w = p;
        while ( *p != '\0' && *p != ' ' )
            p++;
        n = (size_t)( p - w );
        if ( n == 0 )
            continue;
        {
            char word[MAX_INPUT_LENGTH];

            if ( n < sizeof(word) )
            {
                memcpy( word, w, n );
                word[n] = '\0';
                if ( ( skip != NULL && !strcmp( word, skip ) )
                ||   ( add != NULL && !strcmp( word, add ) )
                ||   fix_word_spent( word ) )
                    continue;
            }
        }
        if ( len > 0 )
            out[len++] = ' ';
        memcpy( out + len, w, n );
        len += n;
        out[len] = '\0';
    }
    if ( add != NULL && add[0] != '\0' )
    {
        if ( len > 0 )
            out[len++] = ' ';
        memcpy( out + len, add, strlen( add ) + 1 );
        len += strlen( add );
    }
    if ( len > PLAYER_FIXES_MAX )
    {
        free( out );
        return NULL;
    }
    return out;
}

static bool fix_list_set( CHAR_DATA *ch, const char *skip, const char *add )
{
    char *built;

    if ( add != NULL && ( add[0] == '\0' || strchr( add, ' ' ) != NULL
                       || strchr( add, '~' ) != NULL || strlen( add ) >= MAX_INPUT_LENGTH ) )
        return false;
    if ( ( built = fix_list_build( ch->pcdata->fixes_done, skip, add ) ) == NULL )
        return false;
    free_string( ch->pcdata->fixes_done );
    ch->pcdata->fixes_done = str_dup( built );
    free( built );
    return true;
}

static bool fix_mark( CHAR_DATA *ch, const char *id )
{
    if ( !fix_list_set( ch, NULL, id ) )
    {
        char buf[MAX_STRING_LENGTH];

        snprintf( buf, sizeof(buf), "Fixes: %s's list could not take %.80s (%d bytes "
                  "already); nothing was changed.", ch->name, id,
                  ch->pcdata->fixes_done != NULL ? (int) strlen( ch->pcdata->fixes_done ) : 0 );
        log_string( buf );
        return false;
    }
    return true;
}

/* The same record, for other once-per-character work (restores.c). */
bool player_fix_has( CHAR_DATA *ch, const char *id )
{
    return ch != NULL && !IS_NPC(ch) && ch->pcdata != NULL
        && fix_done( ch->pcdata->fixes_done, id );
}

/* Whether a mark would fit, spent marks taken out: asked before a
   transfer moves anything, so a full list refuses it cleanly. */
bool player_fix_can_record( CHAR_DATA *ch, const char *id )
{
    char *built;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return false;
    if ( ( built = fix_list_build( ch->pcdata->fixes_done, NULL, id ) ) == NULL )
        return false;
    free( built );
    return true;
}

/* Puts the mark on; false, and nothing changed, if it cannot be (the
   list is full) -- callers that keep a receipt on it must check, and
   player_fix_has() afterwards proves the whole word went in. */
bool player_fix_record( CHAR_DATA *ch, const char *id )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return false;
    return fix_mark( ch, id ) && fix_done( ch->pcdata->fixes_done, id );
}

/* A mark taken back: a transfer that did not reach the disk is undone in
   memory too, and must not leave a mark behind to be saved later; or a
   transfer settled, whose mark the ledger now stands for. */
void player_fix_forget( CHAR_DATA *ch, const char *id )
{
    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL || ch->pcdata->fixes_done == NULL )
        return;
    if ( !fix_list_set( ch, id, NULL ) )
        bug( "player_fix_forget: out of memory; the mark stays", 0 );
}

/*
 * One whole line from a file, however long, in a buffer the caller frees
 * (the newline kept); NULL at the end. Readers of player files must not
 * use a fixed fgets buffer for a line that can be long: the Fixes line
 * split at 4096 bytes and its mark read as missing.
 */
char *read_whole_line( FILE *fp )
{
    size_t cap = 256, len = 0;
    char *buf = malloc( cap );

    if ( buf == NULL )
        return NULL;
    while ( fgets( buf + len, (int)( cap - len ), fp ) != NULL )
    {
        len += strlen( buf + len );
        if ( len > 0 && buf[len - 1] == '\n' )
            return buf;
        if ( len + 1 >= cap )
        {
            char *grown = realloc( buf, cap * 2 );

            if ( grown == NULL )
            {
                free( buf );
                return NULL;
            }
            buf = grown;
            cap *= 2;
        }
    }
    if ( len > 0 && !ferror( fp ) )
        return buf;
    free( buf );
    return NULL;
}

/* Whether a player's FILE holds a mark: its Fixes line, as written. For
   settling at boot, before anybody is loaded. -1 if the file cannot be
   read, so a caller can tell "not there" from "cannot say". */
int player_file_fix_has( const char *name, const char *id )
{
    char path[MAX_INPUT_LENGTH];
    char *line;
    FILE *fp;
    int found = 0;
    bool ended = false;

    player_file_read_path( name, path, sizeof(path) );
    if ( ( fp = fopen( path, "r" ) ) == NULL )
        return -1;
    while ( ( line = read_whole_line( fp ) ) != NULL )
    {
        bool stop = false;

        if ( !strcmp( line, "End\n" ) || !strcmp( line, "End\r\n" ) )
        {
            ended = true;
            stop = true;
        }
        else if ( !strncmp( line, "Fixes ", 6 ) )
        {
            char *tilde = strchr( line + 6, '~' );

            if ( tilde == NULL )
                found = -1;             /* a line cut short: cannot say */
            else
            {
                *tilde = '\0';
                found = fix_done( line + 6, id ) ? 1 : 0;
            }
            ended = true;
            stop = true;
        }
        free( line );
        if ( stop )
            break;
    }
    if ( ferror( fp ) || !ended )
        found = -1;                     /* never reached the line or the End */
    fclose( fp );
    return found;
}

/*
 * From the nanny, once the character is in their room: every fix not yet
 * applied to them runs (or, for a character just made, is only marked).
 */
void player_fixes_login( CHAR_DATA *ch, bool new_character )
{
    char buf[MAX_STRING_LENGTH];
    bool marked = false;
    int i;

    if ( ch == NULL || IS_NPC(ch) || ch->pcdata == NULL )
        return;
    fix_found_mage_groups = false;
    for ( i = 0; i < PLAYER_FIX_COUNT; i++ )
    {
        if ( fix_done( ch->pcdata->fixes_done, player_fixes[i].id ) )
            continue;
        /* Staff are left alone and left unmarked, so a builder whose
           trust is taken away gets the fix at the next login. */
        if ( !player_fixes[i].staff_too && !new_character
        &&   is_staff( ch ) )
            continue;
        /* Never run a fix whose id could not then be kept: it would run
           again at every login. */
        if ( !player_fix_can_record( ch, player_fixes[i].id ) )
        {
            bug( "player_fixes_login: the Fixes list is full; a fix waits", 0 );
            continue;
        }
        if ( !new_character && (*player_fixes[i].apply)( ch ) )
        {
            snprintf( buf, sizeof(buf), "Login fix %s (%s) applied to %s.",
                      player_fixes[i].id, player_fixes[i].what, ch->name );
            log_string( buf );
            wizinfo( buf, LEVEL_IMMORTAL );
        }
        fix_mark( ch, player_fixes[i].id );
        marked = true;
    }
    if ( marked )
        save_char_obj( ch );
}

/* FIXES: staff list the fixes and which ones a character has had. */
void do_fixes( CHAR_DATA *ch, char *argument )
{
    char arg[MAX_INPUT_LENGTH];
    char buf[MAX_STRING_LENGTH];
    CHAR_DATA *victim = NULL;
    int i;

    one_argument( argument, arg );
    if ( arg[0] != '\0' )
    {
        DESCRIPTOR_DATA *d;

        /* Players only, by whole name, seen or not: get_char_world takes
           a mobile in the room first and misses a wizinvis immortal. */
        for ( d = descriptor_list; d != NULL; d = d->next )
            if ( d->connected == CON_PLAYING && d->character != NULL
            &&   !IS_NPC(d->character) && d->character->pcdata != NULL
            &&   !str_cmp( d->character->name, arg ) )
            {
                victim = d->character;
                break;
            }
        if ( victim == NULL )
        {
            send_to_char( "No player by that name is online.\n\r", ch );
            return;
        }
    }
    send_to_char( "Login fixes, oldest first:\n\r", ch );
    for ( i = 0; i < PLAYER_FIX_COUNT; i++ )
    {
        snprintf( buf, sizeof(buf), "  %-24s %s%s\n\r", player_fixes[i].id,
                  player_fixes[i].what,
                  victim == NULL ? ""
                  : fix_done( victim->pcdata->fixes_done, player_fixes[i].id )
                      ? "  (applied)" : "  (pending)" );
        send_to_char( buf, ch );
    }
}
