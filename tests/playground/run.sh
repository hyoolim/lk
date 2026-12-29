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

# Every element has a look that was defined before it, or none
styled() {
    missing=$(awk -F '\t' '$1 == "look" { looks[$2] = 1 } $1 == "open" && $4 != "" && !($4 in looks) { print $4 }' out | sort -u)
    [ -z "$missing" ] || { echo "FAILED: $1 has no look for $missing"; exit 1; }
}

for name in page infra bee game; do
    cp "$playground/examples/$name.gibo" old.gibo
    replay 'now 100' 'done	changed'
    replay '' 'done	same'
    styled "$name"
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

# A page can use the elements of HTML, but only where the standard has them
page() {
    printf 'gibo 1\nprogram page.lk\nseed 1\ncode\n    section := 5\n    page {\n      %s\n    }\nstart 0\n' "$1" >old.gibo
}
page "ul { li('One') { style = 'color:red' }; li { em(section) } }"
replay '' 'open	3	li		style	color:red'
page "p('Hi ', section) { strong('you') }"
replay '' 'text	Hi 5'
page 'title = 5'
replay '' 'stopped	Replay stopped at the start	page.lk: Cannot set title outside of an element (line 3)'
page "p { ul { li('One') } }"
replay '' 'stopped	Replay stopped at the start	page.lk: Cannot put ul in p, which only takes phrasing content (line 3)'
rm -f old.gibo new.gibo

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
styled 'the tracker'
printf 'do\nenter 1798502404 search=te' >search
printf 'do\nenter 1798502404 only=Groceries' >only
printf 'do\nenter 1798502404 category=Fun' >pick
printf 'do\nclick 1798502404 edit=1798502403' >edit
printf 'do\nclick 1798502404 save' >nothing_to_save
live 'text	Save changes' open search only edit
styled 'editing'
live 'open.*	click	edit=1798502403	aria-label	Edit Tea' open
live 'open.*	inputmode	decimal	placeholder	0.00' open
live 'open	[0-9]*	option		value	Fun	selected' open pick
live 'text	Enter an amount' open nothing_to_save
styled 'a problem'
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

# Requests of a page. It sends them itself, and does a step with each reply
program() {
    printf 'gibo 1\nprogram a.lk\nseed 1\nweb https://example.com\ncode\n'
    printf "    got := []\n    ask := { p | fetch('https://example.com/' ++ p) { r | got.push!(r.problem ||| r.body) } }\n"
    printf "    ask('first')\n    on('more') { ask('more') }\n    page { got.each { g | note(g) } }\n"
}
{ echo open; program; echo 'start 100'; } >web
printf 'do\nreply 101 1 200\n    a: b\n    \n    one\n' >reply1
printf 'do\nclick 102 more' >more
printf 'do\nreply 103 2 200\n    a: b\n    \n    two\n' >reply2
printf 'do\nreply 104 3 200\n    a: b\n    \n    three\n' >reply3
live 'fetch	1	GET	https%3A%2F%2Fexample.com%2Ffirst	$' web
live 'text	one' web reply1
live 'text	two' web reply1 more reply2
live 'stopped	Nothing waits for this reply' web reply1 reply1

# Another reply to a click that was taken back, or to a number that's used again, isn't mixed up
live 'stopped	Nothing waits for this reply' web more undo reply2
live 'fetch	3	' web more undo more
live 'text	three' web more undo more reply3
live 'done' web reply1 more reply2 undo
grep -q '^reply .* 2 ' saved && { echo 'FAILED: kept the reply of a click that was taken back'; exit 1; }

# Opening it again uses the replies, and says which ones never came
"$lk" -l "$lib" live.lk web reply1 more reply2 >out 2>&1
{ echo open; cat saved; } >again
live 'text	two' again
grep -q '^fetch' out && { echo 'FAILED: asked again for what was saved'; exit 1; }
"$lk" -l "$lib" live.lk web reply1 more >out 2>&1
{ echo open; cat saved; } >again
live 'text	The page was closed before the reply came' again
{ echo code; program | sed -n 's/^    //p' | sed "s/ask('more')/ask('less')/"; } >less
live 'stopped	The program asks for GET https://example.com/less, and there is no saved reply' web reply1 more reply2 less
{ echo code; program | sed -n 's/^    //p' | sed 's/note(g)/strong(g)/'; } >strong
live 'text	two' web reply1 more reply2 strong
{ echo code; program | sed -n 's/^    //p' | sed "s/^page {/page { ask('drawing');/"; } >drawing
live 'stopped	Use fetch at the start' web drawing

# Two devices can use the same number
{ echo 'merge 100.5'; program; printf "start 100\nask 1 GET https://example.com/first\nreply 100.2 1 200\n    a: b\n    \n    one\nclick 101.5 more\nask 2 GET https://example.com/more\nreply 101.6 2 200\n    a: b\n    \n    other\n"; } >merge2
live 'text	two' web reply1 more reply2 merge2
live 'text	other' web reply1 more reply2 merge2

# The currency rates, which come from a server
{
    printf 'open\ngibo 1\nprogram rates.lk\nseed 1\nweb https://api.frankfurter.dev\ncode\n'
    sed 's/^/    /' "$playground/examples/rates.lk"
    echo 'start 100'
} >rates
printf 'do\nreply 101 1 200\n    a: b\n    \n    {"amount":1.0,"base":"USD","date":"2026-12-28","rates":{"EUR":0.5,"GBP":0.25,"JPY":150.5,"KRW":1400}}' >answer
printf 'do\nreply 101 1 failed no network\n' >nothing
live 'text	140000.00 KRW' rates answer
styled 'the rates'
live 'text	Rates of 2026-12-28' rates answer
live 'text	No new rates: no network' rates nothing
printf 'do\nreply 101 1 200\n    a: b\n    \n    {"date":"2026-12-28","rates":{"EUR":"half"}}' >changed
live "text	No new rates: rates('EUR') in the JSON must be a Number, not 'half'" rates changed
echo 'Playground: all passed'
