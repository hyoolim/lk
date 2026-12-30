#!/bin/sh
# Runs one file with tests, and checks that it got to its end. Usage: run.sh path/to/madi path/to/stdlib file.madi
out=$("$1" -l "$2" "$3")
status=$?
printf '%s\n' "$out"
[ "$status" = 0 ] || exit "$status"

# These two have no tests of their own
case $(basename "$3") in tester.madi | included.madi) exit 0 ;; esac

ran=$(printf '%s\n' "$out" | sed -n 's/.*: Ran \([0-9]*\) test(s) successfully$/\1/p' | tail -1)
written=$(grep -c '^[^#]*\.test(' "$3")

if [ "${ran:-0}" -lt "$written" ]; then
    echo "FAILED: ran ${ran:-0} of the $written tests in $3. Is .finish missing?"
    exit 1
fi
