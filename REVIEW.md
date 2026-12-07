# Review Notes: Website Character Wizard, Prompt Builder & Game Password Reset

Branch: `feature/web-character-wizard` (branched from `origin/main` at `69404f500`).

## Phase-by-phase summary

1. **Phase 1 — Creation-data dump, JSON, and match test**
   - Added `merc --dump-creation-data` (`src/comm.c`, `src/web_char.c`, `src/web_char.h`, `CMakeLists.txt`, `Makefile` `creation-data` target).
   - Exposed `prompt_codes[]` and `PROMPT_MAX_LENGTH` in `src/merc.h` (`src/act_info.c`) so prompt tokens come from the same compiled table.
   - Committed `webadmin/static/data/creation.json` (races, stats/maxima, size, bonus skills, affects/imm/res/vuln, classes, prime stats, HP/mana growth, weapon proficiencies, race×class refusals, per-class skills & groups, alignments, `prompt_codes`, `col_table` colour codes, and game defaults).
   - Added `tests/test_creation_data.py` verifying `creation.json` matches both the compiled binary and `src/act_info.c`.

2. **Phase 2 — Shared new-character setup refactor**
   - Extracted `char_create_name_is_npc`, `char_create_apply_race`, `char_create_apply_sex`, `char_create_apply_class_skills`, and `char_create_finalize_level1` into `src/web_char.c`, called by `nanny()` in `src/comm.c` with no behaviour change.
   - Added `tests/test_web_char_live.py` verifying consistent telnet player files and helper usage.

3. **Phase 3 — `web_create` queue action + live tests**
   - Implemented `web_create` in `src/comm.c` / `src/web_char.c` using the shared creation helpers, full `nanny()` name/NPC/rename-ledger/in-use/newlock/BAN_NEWBIES/race×class refusal checks, strict `$6$` SHA-512 hash validation (`web_pwdhash_valid`), registered stand-in descriptor (`mem_standin_begin`/`mem_standin_end`), option application, new-character identity/release markers, and `save_char_obj`.
   - Added `mudpass.make_sha512_hash()` in `webadmin/mudpass.py`.
   - Extended `tests/test_web_char_live.py` proving `web_create` produces byte-identical player files to telnet creation (apart from identity, timestamps, password salt, and rolled luck), logs in to Mud School with outfit & tutorial, applies options, and enforces all refusals.

4. **Phase 4 — Create endpoints, flavour data, and wizard UI**
   - Created separate hand-written flavour data in `webadmin/static/data/creation_flavour.json`.
   - Added `webadmin/char_api.py` mounted in `webadmin/server.py`: `GET /api/create/data`, `POST /api/create/check-name`, and `POST /api/create` (all behind `require_user`, same-origin, rate limits, verified-email requirement, configurable `TOC_WEB_CREATE_DAILY_LIMIT`, SHA-512 hashing before queueing, and auto-linking on success).
   - Added Create Character wizard (`webadmin/static/wizard.js`, `#create-view` in `index.html`, `app.js`, `portal.js`, dark/light styles in `theme-dragon.css`) with original SVG race emblems, stat bars, class role tags, difficulty meter, side-by-side compare mode, level-gated skill preview with live `/api/help/{topic}` lookups, sex/alignment, advisory name check, password entry, review, and Play/Armory success screen.
   - Added `tests/test_web_char_api.py`.

5. **Phase 5 — Game options in wizard + `web_options`**
   - Added `web_options` queue action (`src/comm.c`, `src/web_char.c`) handling both online and offline characters via `offline_player_load` / `save_char_obj`.
   - Added `POST /api/account/characters/{char_name}/options` in `webadmin/char_api.py` (linked + non-stale check).
   - Added the grouped Game Options step to `webadmin/static/wizard.js` with plain explanations, in-game commands, and game-default reset.
   - Added unit and live tests for `web_options`.

6. **Phase 6 — Prompt builder (`web_prompt`, endpoint, standalone & wizard UI)**
   - Added `web_prompt` queue action (`src/comm.c`, `src/web_char.c`) applying `prompt_store` rules online and offline.
   - Added `POST /api/account/characters/prompt` accepting `{prompt, names: [...] | "all"}` with stale-link refusal and per-character results.
   - Added `webadmin/static/prompt-builder.js` mounted both as standalone `#prompt-view` and as Step 7 of the Create Character wizard, using `creation.json`'s `prompt.codes` and `prompt.color_codes`, presets (including Screen-Reader Friendly), 160-char counter, dark/light live previews, and character checklist.
   - Added unit and live tests for `web_prompt`.

7. **Phase 7 — Game password reset (`web_password`, endpoint, email notice, UI)**
   - Added `web_password` queue action (`src/comm.c`, `src/web_char.c`) refusing online characters and rewriting `Pass` atomically via temp file + `file_write_finished` + `rename` (following `do_resetpwd`).
   - Added `AccountStore.verify_user_password` and `AccountStore.update_character_fingerprint` (`webadmin/accounts.py`), `mailer.send_character_password_changed_email` (`webadmin/mailer.py`), and `POST /api/account/characters/{char_name}/password` (`webadmin/char_api.py`) requiring website password re-entry, updating only this account's link fingerprint, and emailing a notice.
   - Added `#reset-char-pwd-dialog` and Reset Game Password button on verified character cards in `index.html` and `portal.js` (stale links show relink first instead).
   - Added unit, live, and UI review tests (`tests/test_webadmin_ui_review.py`).

8. **Phase 8 — Help, `changes.dat`, `AGENTS.md`, and wiki**
   - Updated `ACCOUNT`, `WEBSITE`, `PROMPT`, and `PASSWORD` help entries in `area/commands.are` (latin-1, preserving line endings) and ran `tools/help_audit.py --write-keywords`.
   - Added `@ 20261206webwizard` entry in `area/changes.dat`.
   - Appended a new section to `AGENTS.md` and updated `wiki/website-accounts.md`.

---

## New `area/webadmin.queue` actions and payload format

All four actions follow the same framing:
```text
<action>|<32-hex result id>|<lowercase ASCII hex payload>
```
- Because the payload is hex-encoded, `|`, control characters, newlines, and non-ASCII bytes never appear in `area/webadmin.queue`.
- Decoded payload is plain ASCII `key=value\n` lines (max 1900 bytes decoded). Every action dispatched by `webadmin/char_api.py` includes `expires=<unix epoch>`; `web_payload_expired` refuses stale queue entries once past expiry so a timed-out HTTP request cannot mutate a character later (e.g. after a restart).
- Each action writes JSON to `area/webcmd/<id>.txt` (already excluded by `deploy/windows-vm/toc-deploy` and `.gitignore`):
  - Success: `{"ok":true}`
  - Failure: `{"ok":false,"error":"<player-facing reason>"}`
- No plaintext password is ever written to the queue file or logged.

| Action | Keys | Online / Offline |
|---|---|---|
| `web_create` | `name`, `pwdhash` (`$6$` SHA-512), `race`, `sex` (`m`/`f`/`n`), `class`, `align` (`g`/`n`/`e`), `expires`, optional `actor`, `host`, optional game option keys & `prompt` | Creates offline level-1 save in Mud School (`ROOM_VNUM_SCHOOL`) with `WebWelcome 1` |
| `web_options` | `name`, `expires`, optional `actor`, plus any of `autoassist`, `autoexit`, `autogold`, `autoloot`, `autosac`, `autosplit`, `nosummon`, `noloot`, `nofollow`, `brief`, `compact`, `combine`, `prompt_on`, `color`, `screenreader`, `damagenumbers`, `tutorial` (`0`/`1`), `combat` (`full`/`brief`/`quiet`), `scroll` (`0` or `10..100`), `wimpy` (`0..max_hit/2`), `prompt` | Online (two-pass atomic validate+apply, saves & notifies) or offline (`offline_player_load` + `save_char_obj`) |
| `web_prompt` | `name`, `prompt` (0..160 printable ASCII; empty = default), `expires`, optional `actor` | Online (saves & notifies via shared `prompt_store`) or offline (`offline_player_load` + `save_char_obj`) |
| `web_password` | `name`, `pwdhash` (`$6$` SHA-512), `expires`, optional `actor` | Offline only (refuses online/logging-in characters); atomic temp file + rename on `Pass` line |

---

## Notes & review fixes

- **Auth on `GET /api/create/data`**: Public read-only endpoint so visitors can explore races, classes, skills, and options before creating an account (returns `email_verified`, `daily_limit`, `created_today`, and `remaining_today` only when signed in). `POST /api/create/check-name`, `POST /api/create`, and all `/api/account/characters/...` routes remain behind `require_user` and same-origin checks.
- **Queue expiry (`expires=<epoch>`)**: Every queued action carries a wall-clock deadline checked by `web_payload_expired()` in C before any mutation, and HTTP 504 informs the user that the request may still complete and to check My Characters.
- **First login of a web-created character**: `web_create` saves `WebWelcome 1` (`pcdata->web_welcome` in `save.c`). On first real login, `CON_READ_MOTD` calls `char_create_send_welcome(ch)` to show `NEWBIE INFO` and the `[Mudlet]` notice, clears the flag, and saves immediately, while placing the character straight into Mud School with outfit and tutorial.
- **Durable daily create cap**: `POST /api/create` validates name format locally before checking limits or queueing, and records successful creates only in SQLite (`character_creations` table in `accounts.db`).
- **Colour codes in Prompt Builder**: `src/color.c` resolves `{01`..`{12` via `ch->pcdata->col_table` categories (`COL_REGULAR`..`COL_WORSE`) and `{00` as reset. Both presets and live previews derive their colour codes dynamically from `creation.json`'s `prompt.color_codes`, matching `write_prompt()` rules (hiding `%R` for mortals and dropping lone trailing `%` / unknown tokens).
- **No new deploy excludes needed**: All four actions reuse `area/webadmin.queue` and `area/webcmd/`, which are already excluded in `deploy/windows-vm/toc-deploy`.

---

## How to run the tests

```bash
# Clean build + creation data check
make clean && make
python3 -m unittest tests.test_creation_data -v

# Website API, UI review, and account tests
PYTHONPATH=tests python3 -m unittest \
  tests.test_web_char_api \
  tests.test_webadmin_ui_review \
  tests.test_web_accounts \
  tests.test_web_portal -v

# Live game tests (disposable world, synthetic Z* characters)
PYTHONPATH=tests python3 -m unittest \
  tests.test_web_char_live \
  tests.test_web_notice \
  tests.test_weblogin_live \
  tests.test_web_command_live \
  tests.test_help_keywords \
  tests.test_changes \
  tests.test_memory_serials -v

# Quick validation gate
TOC_WHITESPACE_BASE=origin/main bash scripts/validate.sh quick

# Strict Linux GCC 13 + C17 CMake + Linux-only tests in Docker
bash scripts/prepush-linux.sh
```
