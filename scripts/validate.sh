#!/usr/bin/env bash
set -uo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# What to run. With no argument, everything, as a person would before a
# push. CI runs the same checks split across jobs so that a cheap failure
# shows in a minute instead of after the suite:
#   quick   source and generated-asset checks, no compiler (CI: quick)
#   build   the strict C17 Make build and the checks that need its binary (CI: build)
#   all     both, then the whole test suite (the default)
mode="${1:-all}"
case "$mode" in
  all|quick|build) ;;
  *) printf 'usage: %s [all|quick|build]\n' "$0" >&2; exit 2 ;;
esac
want() { [ "$mode" = all ] || [ "$mode" = "$1" ]; }
strict_warnings="-Wall -Wextra -Wshadow -Wsign-compare -Wconversion -Wsign-conversion -Wformat-overflow=2 -Wunused-parameter -Wstrict-prototypes -Wold-style-definition -Wmissing-prototypes -Wcast-qual"
# -Warith-conversion is gcc's alone (clang warns that it does not know
# it), so it is added only when the compiler make will use takes it.
if ${CC:-gcc} -Werror -Warith-conversion -x c -fsyntax-only /dev/null >/dev/null 2>&1; then
  # -Wformat-truncation=2 (an snprintf whose output may not fit, its
  # result used or not) rides with it: gcc reads the level, clang none.
  strict_warnings="$strict_warnings -Warith-conversion -Wformat-truncation=2"
  arith_error="-Werror=arith-conversion"
else
  arith_error=""
fi
# The tree is clean under the conversion class and the second pass's
# -Wcast-qual, -Wmissing-prototypes, -Wunused-parameter and
# -Warith-conversion (AGENTS.md, "Strict Warnings"); TOC_STRICT_CONVERSION=1,
# which CI sets, makes them errors.
if [ "${TOC_STRICT_CONVERSION:-0}" = "1" ]; then
  strict_warnings="$strict_warnings -Werror=shadow -Werror=sign-compare -Werror=conversion -Werror=sign-conversion"
  strict_warnings="$strict_warnings -Werror=cast-qual -Werror=missing-prototypes -Werror=unused-parameter $arith_error"
  strict_warnings="$strict_warnings -Werror=strict-prototypes -Werror=old-style-definition -Werror=format-overflow"
  # An snprintf that may cut its text short: -Wall's -Wformat-truncation,
  # which gcc reports only unoptimised (-O0, the sanitizer build) and
  # clang reads differently; gcc only, like -Warith-conversion.
  [ -n "$arith_error" ] && strict_warnings="$strict_warnings -Werror=format-truncation"
fi
python_bin="${PYTHON:-python3}"
run_smoke="${RUN_SMOKE:-0}"
smoke_port="${SMOKE_PORT:-9999}"

step() {
  printf '\n==> %s\n' "$1"
}

# Every check after the build runs, whatever happened before it, and the
# failures are listed together at the end.
#
# The script used to stop at the first one. From 2026-10-02 to 10-03 the
# Mudlet starter map was stale -- a room had been added without
# regenerating it -- and every push stopped at that check, so the unit
# tests did not run in CI for a day and nobody could see what else was
# broken. A stale generated file is one red line among the results now,
# with the command that fixes it, instead of a wall in front of them.
failures=()
fixes=()

check() {
  # check "<name>" "<how to fix>" command args...
  local name="$1" fix="$2"
  shift 2
  step "$name"
  if ! "$@"; then
    printf '\n!! FAILED: %s\n' "$name"
    failures+=("$name")
    fixes+=("$fix")
  fi
}

cd "$repo_root"

# One build, with the strict warnings on. It used to be two -- the
# default flags and then the strict ones -- which compiled every file
# twice to produce the same working binary. The strict set is the
# default set plus more, and neither uses -Werror, so the second build
# was only ever there to print the warnings; doing it once prints them
# just as well.
#
# The build is the one step that stops everything: nothing after it can
# run without a binary.
if want build; then
step "C clean build, strict warnings"
make clean || exit 1
make "WARNFLAGS=$strict_warnings" || { printf '\n!! FAILED: C build\n'; exit 1; }

check "C area validation mode" \
  "cd area && ../merc --check-area  (the log names the record)" \
  bash -c 'cd area && ../merc --check-area'

# The recovery script only matters in failure paths nobody runs by hand,
# so they are driven against stubbed systemctl/git/make.
check "Game recovery script scenarios" \
  "bash tests/test_game_recovery.sh" \
  bash tests/test_game_recovery.sh

# Guards the deferred-free contract in src/list.c. extract_char() removes the
# element a FOR_EACH_CHARACTER loop is standing on, so freeing nodes eagerly
# left the iterator cursor dangling. Run under ASan/UBSan so a regression
# fails loudly instead of corrupting memory once in a blue moon.
iterator_test() {
  local bin asan_options="detect_leaks=1"
  bin="$(mktemp)"
  gcc -g -fsanitize=address,undefined -Isrc -o "$bin" tests/test_list_iterator.c src/list.c || return 1
  if [ "$(uname -s)" = "Darwin" ]; then
    # Apple's AddressSanitizer runtime aborts when LeakSanitizer is requested.
    asan_options="detect_leaks=0"
  fi
  ASAN_OPTIONS="$asan_options" "$bin"
  local rc=$?
  rm -f "$bin"
  return $rc
}
check "C list iterator sanitizer test" \
  "see tests/test_list_iterator.c" \
  iterator_test

if [ "$run_smoke" = "1" ]; then
  smoke() { (cd area && timeout 25s ../merc "$smoke_port") || test "$?" -eq 124; }
  check "C startup smoke on port $smoke_port" "run the game by hand" smoke
fi
fi  # want build

if want quick; then
check "Python syntax" \
  "fix the file py_compile names" \
  "$python_bin" -m py_compile \
    webadmin/server.py \
    webadmin/area_parser.py \
    webadmin/area_health.py \
    scripts/player_watcher.py \
    scripts/web_server.py \
    scripts/area_lint.py \
    scripts/extract_zelda_reference.py \
    scripts/extract_zelda_entities.py \
    scripts/extract_zelda_doors.py \
    scripts/build_hyrule_manifest.py \
    scripts/build_hyrule_area.py \
    scripts/build_seasonal_areas.py \
    scripts/build_mudlet_package.py \
    scripts/test_mudlet_handshake.py \
    scripts/ci/run_module.py \
    scripts/ci/run_tests.py \
    scripts/ci/gate.py

# Generated from the rooms: any change to a room's name, exits or sector
# makes it stale, and it is committed so a fresh clone has a map.
check "Mudlet package and starter map" \
  "python3 scripts/build_mudlet_package.py   (then commit mudlet/)" \
  "$python_bin" scripts/build_mudlet_package.py --check

# The holiday copies of dresden, limbo and midennir are built from the base
# files plus data/seasonal/; a base edit without a rebuild leaves the
# in-season world behind it, which is how the Halloween dresden came to
# lack the death room (October 2026).
check "Seasonal area variants" \
  "python3 scripts/build_seasonal_areas.py   (then commit area/*_halloween.are and *_xmas.are)" \
  "$python_bin" scripts/build_seasonal_areas.py --check

area_checks() {
  local rc=0
  "$python_bin" scripts/check_parser.py || rc=1
  "$python_bin" scripts/check_exits.py || rc=1
  "$python_bin" scripts/check_resets.py || rc=1
  "$python_bin" scripts/check_shops.py || rc=1
  "$python_bin" scripts/area_lint.py --fail-on critical --limit 20 || rc=1
  return $rc
}
check "Area data checks" \
  "run the failing scripts/check_*.py / area_lint.py on its own" \
  area_checks
fi  # want quick

# Across every core rather than one at a time: most of these modules
# boot a real server and then spend their time waiting for it, so the
# cores are idle either way. See scripts/test-parallel.sh, which also
# keeps the timing-sensitive modules out of the crowd. CI runs the same
# runner in duration-balanced shards instead (.github/workflows/validate.yml).
if [ "$mode" = all ]; then
check "Unit tests" \
  "scripts/test-parallel.sh <module>   (the failures are reprinted above)" \
  env PYTHON="$python_bin" bash scripts/test-parallel.sh
fi

# Not log/. The game writes it, this script made it write to it two
# steps ago by running --check-area, and merc's own banner ends in a
# space -- so an unfiltered check fails on output this script caused,
# which is the worst kind of red. The check is about source hygiene.
#
# A bare `git diff --check` compares the working tree to the index, which
# in a fresh CI checkout is always clean, so committed whitespace was
# never checked there (audit, 2026-10-21). Locally it checks what is
# unstaged and what is staged; given TOC_WHITESPACE_BASE (CI passes the
# push's "before"), it checks the committed range too. The state the
# game writes is excluded with log/.
whitespace_check() {
  local exclude=(-- . ':(exclude)log' ':(exclude)player' ':(exclude)gods'
                 ':(exclude)heroes' ':(exclude,glob)area/*.txt')
  local status=0
  git diff --check "${exclude[@]}" || status=1
  git diff --cached --check "${exclude[@]}" || status=1
  local base="${TOC_WHITESPACE_BASE:-}"
  if [ -n "$base" ] && [ "${base//0/}" != "" ]; then
    if git cat-file -e "${base}^{commit}" 2>/dev/null; then
      git diff --check "$base" HEAD "${exclude[@]}" || status=1
    else
      printf 'whitespace: base %s is not available; committed range not checked\n' "$base"
    fi
  fi
  return "$status"
}

if want quick; then
check "Git whitespace check" \
  "remove the trailing whitespace git diff --check names" \
  whitespace_check
fi

if want quick; then
# The same range as the whitespace check: CI passes the push's "before".
check "Changes entry for game changes" \
  "add an entry to area/changes.dat, or [no changes entry] in a commit message" \
  scripts/check_changes_entry.sh "${TOC_WHITESPACE_BASE:-}"
fi

if [ "${#failures[@]}" -eq 0 ]; then
  printf '\nValidation complete.\n'
  if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    printf '### Validation passed\n' >> "$GITHUB_STEP_SUMMARY"
  fi
  exit 0
fi

printf '\n==> %d check(s) failed\n' "${#failures[@]}"
for i in "${!failures[@]}"; do
  printf '  FAILED  %s\n          fix: %s\n' "${failures[$i]}" "${fixes[$i]}"
done
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
  {
    printf '### Validation failed\n\n| Check | How to fix |\n| --- | --- |\n'
    for i in "${!failures[@]}"; do
      printf '| %s | `%s` |\n' "${failures[$i]}" "${fixes[$i]}"
    done
  } >> "$GITHUB_STEP_SUMMARY"
fi
exit 1
