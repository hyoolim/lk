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

# The expense tracker stays running and gets one command at a time
cat >live.lk <<END
include('$playground/live.lk')
live := Live('$playground', 'saved')
args.each { path | live.send(path) }
END
{
    printf 'open\ngibo 1\nprogram expenses.lk\nseed 1\ncode\n'
    sed 's/^/    /' "$playground/examples/expenses.lk"
    printf 'start 1798502400\nenter 1798502401 amount=4.35\nenter 1798502402 what=Tea\nclick 1798502403 save\n'
} >open
printf 'do\nenter 1798502404 amount=1' >type1
printf 'do\nenter 1798502405 amount=10' >type2
printf 'do\nclick 1798502406 save' >add
printf 'do\nclick 1798502407 delete=1798502403' >delete
printf 'do\nclick 1798502408 dance' >unknown
printf 'undo\n' >undo
printf 'look 1\n' >look
printf 'clear\n' >clear
{ echo code; sed 's/^budget := .*/budget := Money { cents = 5_00 }/' "$playground/examples/expenses.lk"; } >tight
{ echo code; sed "s/on('save')/on('keep')/" "$playground/examples/expenses.lk"; } >renamed
{ echo 'merge 1798502403.5'; tail -n +2 open; printf 'enter 1798502410 amount=2\nclick 1798502411 save\n'; } >merge

# Usage: live expected-line files...
live() {
    expected=$1
    shift
    "$lk" -l "$lib" live.lk "$@" >out 2>&1
    grep -q "^$expected" out || {
        echo "FAILED: live $* has no \"$expected\""
        tail -5 out
        exit 1
    }
}
live 'text	Tea' open
live 'text	\$1,785.65 left' open type1 type2 add
[ "$(grep -c '^enter.*amount' saved)" = 2 ] || { echo 'FAILED: kept every key that was typed'; exit 1; }
live 'text	Nothing yet' open delete
live 'text	\$1,795.65 left' open delete undo
live 'text	\$9.35 over' open type2 add tight
live "stopped	The program has no on('save')" open renamed
live "stopped	The program has no on('dance')" open unknown
live 'text	\$1,800.00 left' open look
live 'text	\$1,800.00 left' open clear

# Adds what was done here to what another device saved
live 'text	\$1,783.65 left' open type2 add merge
[ "$(grep -c '^click' saved)" = 3 ] || { echo 'FAILED: lost a click in a merge'; exit 1; }
echo 'Playground: all passed'
