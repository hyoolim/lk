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
# The styles are checked first, like build.sh does
cp -r "$playground" app
"$lk" -l "$lib" app/make-looks.lk looks.css app/looks-made.lk >out 2>&1 && grep -q '^banner := ' app/looks-made.lk && grep -q '{' looks.css || {
    echo 'FAILED: the looks have a mistake'
    cat out
    exit 1
}

# Every class of an element has a rule in the stylesheet
in_stylesheet() {
    for class in $(awk -F '\t' '$1 == "open" && $4 != "" { print $4 }' out | sort -u); do
        grep -q "\.$class\([^0-9A-Za-z_-]\|\$\)" looks.css || { echo "FAILED: $1 has no style for $class"; exit 1; }
    done
    awk -F '\t' '$1 == "open" && $4 != "" { n++ } END { exit n < 3 }' out || { echo "FAILED: $1 has no classes"; exit 1; }
}
cat >live.lk <<END
include('app/live.lk')
live := Live('app', 'saved')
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
printf 'do\ndo 1798502407 Delete {"id":"1798502403"}' >delete
printf 'do\ndo 1798502407 Delete {"name":"Tea"}' >wrong_delete
printf 'do\nclick 1798502408 dance' >unknown
printf 'undo\n' >undo
printf 'look 1\n' >look
printf 'clear\n' >clear
{ echo code; sed 's/^budget := .*/budget := Money { cents = 5_00 }/' "$playground/examples/expenses.lk"; } >tight
{ echo code; sed "s/on('edit')/on('change')/" "$playground/examples/expenses.lk"; } >renamed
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
in_stylesheet 'the tracker'
printf 'do\nenter 1798502404 search=te' >search
printf 'do\nenter 1798502404 only=Groceries' >only
printf 'do\nenter 1798502404 category=Fun' >pick
printf 'do\nclick 1798502404 edit=1798502403' >edit
printf 'do\nclick 1798502404 save' >nothing_to_save
live 'text	Save changes' open search only edit
in_stylesheet 'editing'
live 'open.*	click	edit=1798502403	aria-label	Edit Tea' open
live 'open.*	inputmode	decimal	placeholder	0.00' open
live 'open	[0-9]*	option		value	Fun	selected' open pick
live 'text	Enter an amount' open nothing_to_save
in_stylesheet 'a problem'
live 'text	Nothing yet' open delete
live 'text	\$1,795.65 left' open delete undo
live 'text	\$9.35 over' open type2 add tight
live "stopped	The program has no on('edit')" open edit renamed
live 'stopped	' open wrong_delete
live "stopped	The program has no on('dance')" open unknown
live 'text	\$1,800.00 left' open look
live 'text	\$1,800.00 left' open clear

# Adds what was done here to what another device saved
live 'text	\$1,783.65 left' open type2 add merge
[ "$(grep -c '^do .* Save ' saved)" = 3 ] || { echo 'FAILED: lost an expense in a merge'; exit 1; }

# Nothing is there twice if the other device already had some of it
sed '1s/.*/merge 0/' open >merge_same
live 'text	\$1,785.65 left' open type2 add merge_same
live 'text	\$1,785.65 left' open type2 add merge_same merge_same
[ "$(grep -c '^enter.*what=Tea' saved)" = 1 ] || { echo 'FAILED: a merge added a step twice'; exit 1; }

# A recording from before there were actions has clicks. They become
# actions when it's opened, and opening that again changes nothing
{
    sed '/^start/,$d' open
    printf 'start 1798502400\nenter 1798502401 amount=4.35\nenter 1798502402 what=Tea\nclick 1798502403 save\n'
    printf 'enter 1798502404 amount=x\nclick 1798502405 save\nenter 1798502406 amount=7\nclick 1798502407 save\n'
    printf 'click 1798502408 edit=1798502403\nenter 1798502409 amount=5\nclick 1798502410 save\nclick 1798502411 delete=1798502407\n'
} >clicks
live 'text	\$1,795.00 left' clicks
grep -q '^click .* \(save\|delete\)' saved && { echo 'FAILED: a click is not an action yet'; exit 1; }
[ "$(grep -c '^do ' saved)" = 4 ] || { echo 'FAILED: wrong actions'; exit 1; }
grep -q '^do 1798502403 Save {"id":"1798502403","amount":"4.35"' saved || { echo 'FAILED: wrong action'; cat saved; exit 1; }
cp saved first
{ echo open; cat first; } >again
live 'text	\$1,795.00 left' again
cmp -s saved first || { echo 'FAILED: opening it again changed the recording'; exit 1; }

# Newer code can come with a recording, and with one to merge. Its rules
# only go for what was made with the older code
sed "s/^  amount : Money/  sum : Money/; s/e\\.amount/e.sum/g; s/^amount := input('amount'/sum := input('sum'/; s/\\[amount, /[sum, /; s/ amount\\.set/ sum.set/; s/field(amount/field(sum/" \
    "$playground/examples/expenses.lk" >newer
echo "formerly('Save') { old | old.sum := old.amount; Save }" >>newer
{ echo "open $(($(wc -l <newer)))"; cat newer first; } >open_newer
live 'text	\$1,795.00 left' open_newer
grep -q '^do 1798502403 Save {"id":"1798502403","sum":"4.35"' saved || { echo 'FAILED: the action has no new field'; cat saved; exit 1; }
cp saved second
{ echo open; cat second; } >again
live 'text	\$1,795.00 left' again
cmp -s saved second || { echo 'FAILED: opening the newer one again changed it'; exit 1; }
{ echo "merge 0 $(($(wc -l <newer)))"; cat newer first; } >merge_older
live 'text	\$1,795.00 left' again merge_older
[ "$(grep -c '"amount"' saved)" = 0 ] || { echo 'FAILED: a merge kept an old action'; exit 1; }

# The program can look at how it was, without drawing it all again
{ echo code; sed "s/^on(Delete) .*/on(Delete) { d | expenses.remove!(d.id); what.set('was ' ++ past.expenses.size.toString) }/" "$playground/examples/expenses.lk"; } >with_past
live 'open.*	value	was 2' open type2 add delete with_past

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
in_stylesheet 'the rates'
live 'text	Rates of 2026-12-28' rates answer
live 'text	No new rates: no network' rates nothing
printf 'do\nreply 101 1 200\n    a: b\n    \n    {"date":"2026-12-28","rates":{"EUR":"half"}}' >changed
live "text	No new rates: rates('EUR') in the JSON must be a Number, not 'half'" rates changed

# What the page shows while a program is being edited
warned() {
    want=$1
    printf '%s\n' "$3" >edited.lk
    echo "include('$playground/warnings.lk'); Warnings('$playground/languages').of('edited.lk', '$2')" >warn.lk
    "$lk" -l "$lib" warn.lk >out 2>&1
    [ "$(cat out)" = "$(printf "$want")" ] || { echo "FAILED: warnings for $2"; cat out; exit 1; }
}
warned 'warning\t2\tUnknown word buton. Did you mean button?\nchecked' page.lk "x := 1
page { buton('Go') { x += 1 } }"
warned 'checked' page.lk "page { h1('Hi') }"
warned 'checked' missing.lk 'totl'

# Half of a program isn't a reason to stop
warned 'warning\t1\tCannot find ) to close group\nchecked' page.lk 'page { h1('

# Nothing here has mistakes, so whatever lk check finds is a false alarm
unmistaken() {
    "$lk" -l "$lib" check "$@" >"$(basename "$last").check" 2>&1 &
}
with="--with $playground/draw.lk --with $playground/looks.lk"
for last in live main draw looks warnings; do unmistaken "$playground/$last.lk"; done
for last in app bee game infra page; do unmistaken $with "$playground/languages/$last.lk"; done
wait
for last in expenses.lk rates.lk; do unmistaken $with --words "$playground/languages/app.lk" "$playground/examples/$last"; done
for last in bee game infra page; do unmistaken $with --words "$playground/languages/$last.lk" "$playground/examples/$last.gibo"; done
wait
for found in *.check; do
    grep -q '^No mistakes found' "$found" || { echo "FAILED: lk check found something in $found"; cat "$found"; exit 1; }
done
echo 'Playground: all passed'
