#!/bin/sh
# Runs the tests of the language while the garbage collector works at bad moments. Needs a build with MADI_ASAN, since
# that's what finds an object that's used after it's gone. Usage: run.sh path/to/madi path/to/stdlib
madi=$1
lib=$2
cd "$(dirname "$0")/../lang" || exit 1

if ! grep -q MADI_GC_FULL "$madi"; then
    echo "FAILED: $madi was built without MADI_ASAN"
    exit 1
fi

jobs=$(getconf _NPROCESSORS_ONLN)
out=$(mktemp)
trap 'rm -f "$out"' EXIT

# The ones left out take minutes with this, or count objects themselves
for test in *.madi; do
    case $test in
    css*.madi | html_conformance.madi | change.madi | check.madi | isolate_try.madi | leaks.madi | try.madi | tester.madi) continue ;;
    esac

    for mode in 331 997; do
        echo "$mode $test"
    done
done | xargs -P "$jobs" -L 1 sh -c '
    # Everything becomes compact steps in one of them, see src/exec.h
    if ! text=$(env "MADI_GC_FULL=$2" "MADI_RUNS=$(($2 == 331 ? 0 : 2))" ASAN_OPTIONS=detect_leaks=0 "$0" -l "$1" "$3" 2>&1 </dev/null); then
        echo "FAILED: MADI_GC_FULL=$2 $3"
        echo "$text" | grep -E "SUMMARY|text:|Error: |^    #[0-6] " | head -12
    fi' "$madi" "$lib" >"$out"

if [ -s "$out" ]; then
    cat "$out"
    exit 1
fi

echo 'Garbage collector: all passed'
