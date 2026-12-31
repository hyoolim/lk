#!/bin/sh
# Tests the words for apps, and that recordings from each device still do the same here.
# Usage: run.sh path/to/madi path/to/stdlib path/to/root
madi=$1
lib=$2
root=$3
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir" || exit 1
cat >live.madi <<END
live := use('$root/playground/live') { Mirror = Mirror } .Live('$root/ui', 'saved')
args.each { path | live.send(path) }
END

# Usage: shows expected files... What's there after those commands. The last screen counts
shows() {
    expected=$1
    shift
    "$madi" -l "$lib" live.madi "$@" >out 2>&1
    grep '^screen' out | tail -1 | grep -qF "$expected" || {
        echo "FAILED: after $* there is no $expected"
        tail -3 out
        exit 1
    }
}
says() {
    grep -q "^stopped	$1" out || { echo "FAILED: it doesn't say $1"; tail -3 out; exit 1; }
}
with_code() { printf 'open\ngibo 11\nprogram app.madi\nseed 1\ncode\n'; sed 's/^/    /' "$1"; echo 'start 1798502400'; }

with_code "$root/ui/groceries.madi" >open
printf 'do\nclick 1798502401 new\n' >new
printf 'do\nenter 1798502402 what=Oat milk\n' >what
printf 'do\nclick 1798502403 Add\n' >add
printf 'do\nclick 1798502404 Tick {"id":"1798502403"}\n' >tick
printf 'do\nenter 1798502405 hide=yes\n' >hide
printf 'do\nclick 1798502406 tidy\n' >tidy

shows '"words":"0 of 0"' open
shows '"close":"cancel","is":"sheet"' open new
shows '"words":"What do you need?"' open new add
shows '{"box":"what","is":"field","kind":"text","label":"What","value":"Oat milk"}' open new what
shows '"done":false,"id":"1798502403","is":"item","label":"Oat milk"' open new what add
grep '^screen' out | tail -1 | grep -q sheet && { echo 'FAILED: the sheet stays'; exit 1; }
shows '"words":"1 of 1"' open new what add tick hide
grep '^screen' out | tail -1 | grep -q '"is":"item"' && { echo 'FAILED: it is not hidden'; exit 1; }
shows '"words":"0 of 0"' open new what add tick tidy

# Both have the same time here, so the second one is for the rule
sed 's/1798502402/1798502412/' what >what2
sed 's/1798502403/1798502413/' add >add2
printf 'do\nclick 1798502404 open=1798502403\n' >item
printf 'do\nenter 1798502405 count=many\n' >many
printf 'do\nenter 1798502406 count=2\n' >two
printf 'do\nclick 1798502407 Change\n' >change
printf 'do\nclick 1798502408 back\n' >back
shows '"value":"Oat milk"' open new what add new what2 add2
says 'Refused: that is on the list already'

# The screen of an item is in the one that it was opened from
shows '{"close":"back","is":"screen","parts"' open new what add item
grep -q '"selected":true' out || { echo 'FAILED: the open item is not selected'; exit 1; }
shows "'many' is not a whole number" open new what add item many change
shows '"note":"Buy 2"' open new what add item two change
shows '"selected":false' open new what add item two back
grep '^screen' out | tail -1 | grep -q '"note":""' || { echo 'FAILED: going back saved something'; exit 1; }

# The habit tracker has the other words. The first step is the time zone, five hours behind
do_step() { file=$1; shift; printf 'do\n%s\n' "$*" >"$file"; }
with_code "$root/ui/habits.madi" | sed 's/^start .*/start 1798680000/' >habits
do_step zone enter 1798680001 zone=-18000
do_step new click 1798680002 new
do_step name enter 1798680003 name=Read
do_step since enter 1798680004 since=2026-12-01
do_step future enter 1798680004 since=2027-01-01
do_step add click 1798680005 Add
do_step tick click 1798680006 'Tick {"id":"1798680005","day":"2026-12-30"}'
do_step tick2 click 1798680007 'Tick {"id":"1798680005","day":"2026-12-29"}'
do_step ahead click 1798680008 'Tick {"id":"1798680005","day":"2026-12-31"}'
do_step days click 1798680009 tab=Calendar
do_step day enter 1798680010 picked=2026-12-29
do_step weeks click 1798680011 tab=Progress
do_step one click 1798680012 open=1798680005
shows '"day":"2026-12-31"' habits
shows '"day":"2026-12-30"' habits zone
grep '^screen' out | tail -1 | grep -q '"zone":-18000' || { echo 'FAILED: it does not say which zone it used'; exit 1; }
shows '"kind":"date","label":"Since","value":"2026-12-30"' habits zone new
shows '"kind":"number","label":"Times a week","max":7,"min":1,"value":"5"' habits zone new
shows 'It can only start today or before' habits zone new name future add
shows '{"is":"progress","label":"Read","max":5,"value":2}' habits zone new name since add tick tick2
shows '"note":"2 days in a row"' habits zone new name since add tick tick2
shows '"marked":["2026-12-30","2026-12-29"],"value":"2026-12-29"' habits zone new name since add tick tick2 days day
shows '{"is":"point","label":"Dec 28","value":2}' habits zone new name since add tick tick2 weeks
shows '"confirm":"This also removes the 2 days that you did it."' habits zone new name since add tick tick2 one
shows '"value":1}' habits zone new name since add tick ahead
says 'Refused: that day has not come yet'

# What was done on one device is the same on another, down to every letter of the recording
for path in "$root"/tests/ui/*.gibo; do
    name=$(basename "$path" .gibo)
    { echo open; cat "$path"; } >"$name"
    case $name in
    groceries-*) shows '"words":"1 of ' "$name" ;;
    *) shows '"is":"tab"' "$name" ;;
    esac
    cmp saved "$path" || { echo "FAILED: the recording from $name changed"; exit 1; }
done

# Mistakes are about the words, at the line where they are
fails() {
    printf '%s\n' "$1" >app.madi
    with_code app.madi >wrong
    "$madi" -l "$lib" live.madi wrong >out 2>&1
    says "$2"
}
fails "screen('A') { item('1', 'B') }" 'Cannot put item in screen, .* It goes in section'
fails "screen('A') { button('B', 5) }" 'does of button must be an Object with the name of a click or an action, not 5'
fails "screen('A') { screen('B') { } }" "a screen in another one needs close"
fails "x := input('x', '')
screen('A') { section('B') { field(x, 'X') { color = 'red' } } }" 'field has no color'
fails "screen('A') { tab('B', 'b') }" 'one of the tabs has to be selected'
fails "x := input('x', '')
screen('A') { section('B') { field(x, 'X') { min = 1; max = 2 } } }" 'only a number can have min and max'

# A function of the program can make a part of a screen
printf '%s\n' "part := { | section('B') { text('C') } }" "screen('A') { part() }" >app.madi
with_code app.madi >parts
shows '"words":"C"' parts
"$madi" -l "$lib" check --words "$root/ui/languages/app.madi" "$root/ui/groceries.madi" "$root/ui/habits.madi" >out 2>&1 || { cat out; exit 1; }
