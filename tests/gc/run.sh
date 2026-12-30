#!/bin/sh
# Runs the tests of the language while the garbage collector works at bad moments. Needs a build with LK_ASAN, since
# that's what finds an object that's used after it's gone. Usage: run.sh path/to/lk path/to/stdlib
lk=$1
lib=$2
cd "$(dirname "$0")/../lang" || exit 1

if ! grep -q LK_GC_FULL "$lk"; then
    echo "FAILED: $lk was built without LK_ASAN"
    exit 1
fi

jobs=$(getconf _NPROCESSORS_ONLN)
out=$(mktemp)
trap 'rm -f "$out"' EXIT

# The ones left out take minutes with this, or count objects themselves
for test in *.lk; do
    case $test in
    css*.lk | html-conformance.lk | change.lk | check.lk | leaks.lk | try.lk | tester.lk | included.lk) continue ;;
    esac

    for mode in 331 997; do
        echo "$mode $test"
    done
done | xargs -P "$jobs" -L 1 sh -c '
    # Everything becomes compact steps in one of them, see src/exec.h
    if ! text=$(env "LK_GC_FULL=$2" "LK_RUNS=$(($2 == 331 ? 0 : 2))" ASAN_OPTIONS=detect_leaks=0 "$0" -l "$1" "$3" 2>&1 </dev/null); then
        echo "FAILED: LK_GC_FULL=$2 $3"
        echo "$text" | grep -E "SUMMARY|text:|Error: |^    #[0-6] " | head -12
    fi' "$lk" "$lib" >"$out"

if [ -s "$out" ]; then
    cat "$out"
    exit 1
fi

echo 'Garbage collector: all passed'
