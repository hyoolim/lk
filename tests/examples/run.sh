#!/bin/sh
# Runs the examples in extra, so that changes to the language don't leave them behind. Then replays the
# recordings in examples, which has to give the same as when they were made, follows the tour, and runs madi check
# on all of them
# Not here: socket, which needs two programs and a port, and ext, which is built on its own
# Usage: run.sh path/to/madi path/to/stdlib path/to/extra path/to/examples
set -u

madi=$1
stdlib=$2
extra=$3
examples=$4
dir=$(mktemp -d)
actual=$dir/actual
failed=0
trap 'rm -rf "$dir"' EXIT

# check name input expected: runs an example and looks for a line in what it prints
check() {
    if ! printf "$2" | "$madi" -l "$stdlib" "$extra/$1.madi" > "$actual" 2>&1; then
        echo "$1: failed"
        cat "$actual"
        failed=1

    elif ! grep -qxF -- "$3" "$actual"; then
        echo "$1: expected a line with: $3"
        cat "$actual"
        failed=1
    fi
}

cd "$dir" || exit 1
check bt '' "    line 14: a('calling a', 'to die')"
check buffer '' "'# Buffer: reads the '"
check calendar '2024\n2\n' ' 25  26  27  28  29 '
check compose '' 'service needs image or build'
check datetime '' 'c date == b date: True'
check echo 'hello\nq\n' 'hello'
check error '' '## after 3'
check file '' 'Not there: No such file or directory'
check fork '' 'child: 3'
check string '' "['nows', '', 'the', 'time']"
check table '' 'True True True False '
check shootout/ackermann '' '125'
check shootout/fib '' '10946'
check shootout/objinst '' 'false'

# All at the same time, since none of them needs another
for program in "$examples"/*.madi; do
    name=$(basename "$program" .madi)
    { "$madi" -l "$stdlib" replay "$examples/$name.gibo" "$program" > "$dir/$name.out" 2> "$dir/$name.err" ||
        echo "exit status $?" >> "$dir/$name.err"; } &
done
wait

for program in "$examples"/*.madi; do
    name=$(basename "$program" .madi)

    # Says so only if the program is also the one in the recording
    if ! grep -q 'the same as recorded' "$dir/$name.err" || grep -q '^exit status' "$dir/$name.err"; then
        echo "$name.gibo: replayed differently"
        tail -5 "$dir/$name.err"
        failed=1
    fi
done

# The tour: what it says happens, before and after the line that it says to change, and with the one to add
tour=$examples/../tour
mkdir "$dir/tour"
cp "$tour/shop.madi" "$tour/shop.gibo" "$dir/tour"
fix=$(grep -F 'total = 0.max(' "$tour/README.md")
gift=$(grep "^on('gift')" "$tour/README.md")

# says line command...: runs it in a copy of the tour, and looks for a line in what it prints
says() {
    expected=$1
    shift
    (cd "$dir/tour" && "$madi" -l "$stdlib" "$@") > "$actual" 2>&1

    if ! grep -qxF -- "$expected" "$actual"; then
        echo "tour: madi $* didn't print: $expected"
        cat "$actual"
        failed=1
    fi
}

says 'Replayed 9 clicks, the same as recorded' replay shop.gibo
says 'Broken rule: the shop owes money' replay shop.gibo shop.madi
says '    click coupon' shorten shop.gibo shop.madi
sed "s/^ *total -= 5$/$fix/" "$tour/shop.madi" > "$dir/tour/shop.madi"
says 'Replayed 9 clicks with changed code' replay --rules stop shop.gibo shop.madi
echo "$gift" >> "$dir/tour/shop.madi"
says '    click gift' try --seed 1 shop.madi

# None of them has mistakes, so whatever madi check finds is a false alarm
for program in "$examples"/*.madi "$tour/shop.madi"; do
    "$madi" -l "$stdlib" check "$program" > "$dir/$(basename "$program").check" 2>&1 &
done
"$madi" -l "$stdlib" check "$extra"/[d-t]*.madi "$extra"/shootout/*.madi > "$dir/extra.check" 2>&1 &

# The pages about the library, which take a while
mkdir "$dir/pages"
"$madi" -l "$stdlib" "$stdlib/../builddocs.madi" "$dir/pages" > "$dir/pages.out" 2>&1 &
wait

if ! grep -q '^Wrote' "$dir/pages.out" || ! grep -q 'id="map"' "$dir/pages/List.html"; then
    echo "builddocs: failed"
    cat "$dir/pages.out"
    failed=1
fi

for found in "$dir"/*.check; do
    if ! grep -q '^No mistakes found' "$found"; then
        echo "madi check found something in $(basename "$found" .check)"
        cat "$found"
        failed=1
    fi
done

exit $failed
