#!/bin/sh
# Prints which Madi this is, as the day and number of the last commit. Prints nothing without git.
# With a file it writes the header for src/machine.c there, but only if it changed, so nothing is built again
cd "$(dirname "$0")" || exit 1
version=
if [ -e .git ]; then
    version=$(TZ=UTC git log -1 --date=format-local:%Y-%m-%d --abbrev=7 --format='%cd %h' 2>/dev/null)
    [ -z "$version" ] || git diff --quiet HEAD -- src include stdlib 2>/dev/null || version="$version changed"
fi
[ -n "$1" ] || { echo "$version"; exit 0; }
line="#define MADI_VERSION \"$version\""
[ -f "$1" ] && [ "$(cat "$1")" = "$line" ] || echo "$line" >"$1"
