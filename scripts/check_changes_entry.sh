#!/usr/bin/env bash
# Every pushed range that changes the game says so in area/changes.dat,
# which both CHANGES in the game and the website's changes page read
# (owner, 2026-12-04: luck and the Dec 3 dungeon work shipped without an
# entry, so the website never showed them).
#
#   check_changes_entry.sh <base> [head]
#
# Fails when base..head touches the game's code or world (src/, area/*.are,
# area/dungeon/) but not area/changes.dat, unless a commit in the range says
# [no changes entry] in its message: for fixes, tests and work players do
# not see. With no usable base (a local run, a new branch) it checks nothing.
set -u
base="${1:-}"
head="${2:-HEAD}"

if [ -z "$base" ] || [ "${base//0/}" = "" ]; then
  echo "changes entry: no base given; nothing checked"
  exit 0
fi
if ! git cat-file -e "${base}^{commit}" 2>/dev/null; then
  echo "changes entry: base $base is not available; nothing checked"
  exit 0
fi

game=$(git diff --name-only "$base" "$head" -- 'src/*.c' 'src/*.h' 'area/*.are' 'area/dungeon/' | head -5)
if [ -z "$game" ]; then
  echo "changes entry: no game code or areas changed"
  exit 0
fi
if git diff --name-only "$base" "$head" -- area/changes.dat | grep -q .; then
  echo "changes entry: area/changes.dat has the entry"
  exit 0
fi
if git log --format=%B "$base..$head" | grep -qiF '[no changes entry]'; then
  echo "changes entry: a commit says [no changes entry]"
  exit 0
fi
echo "changes entry: these game files changed with no entry in area/changes.dat:"
printf '  %s\n' $game
echo "Add a player-facing entry to area/changes.dat (newest first, see its header),"
echo "or put [no changes entry] in a commit message if players will not notice it."
exit 1
