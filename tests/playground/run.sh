#!/bin/sh
# Tests the Link side of the playground. Usage: run.sh path/to/lk path/to/stdlib path/to/playground
lk=$1
lib=$2
playground=$3
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir" || exit 1

# Usage: replay change last-line [edited]
replay() {
    printf '%s\n' "$1" >change
    "$lk" -l "$lib" "$playground/main.lk" "$playground/languages" old.gibo change new.gibo code.lk $3 >out 2>&1
    grep -q "^$2" out || {
        echo "FAILED: $name: '$1' has no \"$2\""
        cat out
        exit 1
    }
    [ -f new.gibo ] && mv new.gibo old.gibo
}

for name in page infra bee game; do
    cp "$playground/examples/$name.gibo" old.gibo
    replay 'now 100' 'done	changed'
    replay '' 'done	same'
done

# A click goes at the end, or replaces the later ones if there's an end
replay 'click 3 jump' 'done	changed'
[ "$(grep -c '^click' old.gibo)" = 2 ] || { echo 'FAILED: later clicks are still there'; exit 1; }
name=page
cp "$playground/examples/page.gibo" old.gibo
replay 'keep 2
click 9 Add beans' 'done	changed'
replay 'click 10 Add latte' 'done	same'
[ "$(grep -c '^click' old.gibo)" = 3 ] || { echo 'FAILED: wrong clicks'; exit 1; }
replay 'remove 1' 'done	changed'

# What you did stays when the replay stops
sed 's/Add beans/Add bag/' code.lk >edited && mv edited code.lk
replay '' "stopped	Replay stopped at click 1 of 2: 'Add beans'" edited
[ "$(grep -c '^click' old.gibo)" = 2 ] || { echo 'FAILED: lost a click'; exit 1; }

# The same flaps end differently when a rule changes, and a new game has none
name=bee
cp "$playground/examples/bee.gibo" old.gibo
replay '' 'text	Bonk!'
replay '' 'text	4'
sed 's/^gravity := 1.0/gravity := 0.8/' code.lk >edited && mv edited code.lk
replay '' 'text	Bonk!' edited
grep -q '^text	4' out && { echo 'FAILED: the flight is still the same'; exit 1; }
replay 'clear all' 'done	changed'
[ "$(grep -c '^click' old.gibo)" = 0 ] || { echo 'FAILED: the new game has clicks'; exit 1; }
echo 'Playground: all passed'
