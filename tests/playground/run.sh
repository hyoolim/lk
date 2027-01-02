#!/bin/sh
# Tests the Madi side of the playground. Usage: run.sh path/to/madi path/to/stdlib path/to/playground
madi=$1
lib=$2
playground=$3
here=$(cd "$(dirname "$0")" && pwd)
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir" || exit 1

# Usage: replay change last-line [edited]. It asks for everything, since there's no file with that name
replay() {
    printf '%s\n' "$1" >change
    "$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what "$3" everything "$playground/examples/$name.gibo" >out 2>&1
    grep -q "^$2" out || {
        echo "FAILED: $name: '$1' has no \"$2\""
        cat out
        exit 1
    }
    [ -f new.gibo ] && mv new.gibo old.gibo
}

# Usage: looks name. Checks the styles first, like build.sh does
looks() {
    "$madi" -l "$lib" "$playground/make_looks.madi" "$1.madi" "$1.css" "$1-made.madi" >out 2>&1 && grep -q "^[a-z]* := '" "$1-made.madi" && grep -q '{' "$1.css" || {
        echo "FAILED: $1.madi has a mistake"
        cat out
        exit 1
    }
}

# Usage: in_stylesheet stylesheet what least. Every class of an element has a rule
in_stylesheet() {
    for class in $(awk -F '\t' '$1 == "part" { exit } $1 == "open" && $4 != "" { print $4 }' out | sort -u); do
        grep -q "\.$class\([^0-9A-Za-z_-]\|\$\)" "$1.css" || { echo "FAILED: $2 has no style for $class"; exit 1; }
    done
    awk -F '\t' '$1 == "part" { exit } $1 == "open" && $4 != "" { n++ } END { exit n < 3 }' out || { echo "FAILED: $2 has no classes"; exit 1; }

    # What's around the program has classes of the page itself
    for class in $(awk -F '\t' '$1 == "part" { is_part = 1 } is_part && $1 == "open" { print $4 }' out | sort -u); do
        grep -q "\.$class\([^0-9A-Za-z_-]\|\$\)" "$playground/index.html" || { echo "FAILED: index.html has no style for $class"; exit 1; }
    done
}

# Usage: part name lines. The texts of something around the program, after their class and what pressing them changes
part() {
    [ "$(awk -F '\t' -v name="$1" '
        $1 == "part" { is_it = $2 == name; next }
        !/^(open|text|close)/ { is_it = 0 }
        is_it && $1 == "open" { look = $4; for (i = 5; i < NF; i += 2) if ($i == "change") look = look " " $(i + 1); if ($0 ~ /pressed\ttrue/) look = look " on" }
        is_it && $1 == "text" && $2 != "" { print (look == "" ? "" : look ": ") $2; look = "" }' out)" = "$2" ] || {
        echo "FAILED: $name has another $1 than:"
        echo "$2"
        cat out
        exit 1
    }
}
# Asking for a few pages at a time gives the same ones as asking for all of them. Usage: in_pieces recording code edited steps
in_pieces() {
    for steps in 0 "$4"; do
        rm -f what
        "$madi" -l "$lib" "$here/pieces.madi" "$dir/app" "$1" "$2" "$3" "$steps" >"pieces$steps" 2>&1
        awk -F '\t' '
            function done() { if (page != "") { if (page in all && all[page] != text) print "FAILED: page " page " changed"; all[page] = text }; page = "" }
            $1 == "run" { done(); which = $2; i = 0 }
            $1 == "step" { done(); if ($3 != "later") page = which " " i; i++; text = ""; n = 0 }
            /^(step|open|text|close)/ { text = text page " " n++ ": " $0 "\n"; next }
            { done() }
            /^(note|stopped)/ { print }
            END { done(); for (p in all) printf "%s", all[p] }' "pieces$steps" | sort >"pages$steps"
    done
    [ "$(wc -l <pages0)" -gt 9 ] && cmp -s pages0 "pages$4" || { echo "FAILED: $name in pieces"; diff pages0 "pages$4" | head -20; exit 1; }
}
cp -r "$playground" app
looks play_looks
cp play_looks-made.madi app/play_looks.madi

for name in page infra billing home bee; do
    # As people saved it before files had another ending
    sed 's/^\(program .*\)\.madi$/\1.lk/' "$playground/examples/$name.gibo" >old.gibo
    grep -q '^program .*\.lk$' old.gibo || { echo "FAILED: $name has no old name"; exit 1; }
    rm -f what
    replay 'now 100' 'done	same'
    replay '' 'done	same'
    in_stylesheet play_looks "$name"
    sed -n '/^code/,/^start/s/^    //p' old.gibo | sed 's/price = 5;/price = 9;/; s/gravity := 1.0/gravity := 1.1/; s/most = 6/most = 3/; s/pro := 30/pro := 45/; s/away := 16/away := 18/' >changed.madi
    steps=$(grep -c '^\(click\|do\|run\|end\) ' old.gibo)
    [ "$name" = page ] && in_pieces old.gibo changed.madi '' "$steps"
    in_pieces old.gibo changed.madi edited "$steps"
    rm -f what
    case $name in infra | home | bee) grep -q '^text.*new$' out && { echo "FAILED: $name marks what no step changed"; exit 1; } ;; esac
done

# A click goes at the end, or replaces the later ones if there's an end
replay 'click 3 Flap' 'done	same'
[ "$(grep -c '^click' old.gibo)" = 5 ] || { echo 'FAILED: later clicks are still there'; exit 1; }
name=page
cp "$playground/examples/page.gibo" old.gibo
replay 'keep 2
click 9 Buy {"what":"beans"}' 'done	same'
replay 'click 10 Buy {"what":"latte"}' 'done	same'
[ "$(grep -c '^do' old.gibo)" = 3 ] || { echo 'FAILED: wrong actions'; exit 1; }

# What a step changed is marked, also what's there once more, and nothing else
marked() {
    [ "$(awk -v n="$1" '$1 == "step" { i++ } i == n + 1' out | sed -n 's/^text	\(.*\)	new$/\1/p' | tr '\n' ' ')" = "$2" ] || { echo "FAILED: step $1 has other marks than $2"; cat out; exit 1; }
}
marked 0 ''
marked 1 '●●●○ latte $5 '
marked 3 '●●○○ latte $28 '

# Another price from the start, or only from the last step on. What
# happened stays as it was
sed 's/price = 5;/price = 9;/' code.madi >edited && mv edited code.madi
replay '' 'note	In the end total is 36 and was 28' edited
grep -q '^text	\$36	different' out || { echo 'FAILED: what changed has no mark'; exit 1; }
grep -q '^    latte := .*price = 5;' old.gibo || { echo 'FAILED: the recording has the new code'; exit 1; }
replay 'from 3' 'note	In the end total is 32 and was 28' edited
replay 'without 2' 'note	In the end total is 14 and was 28' edited
replay 'click 11 Buy {"what":"beans"}' 'note	In the end total is 32 and was 46' edited
replay 'accept' 'done	same' edited
grep -q '^code 10' old.gibo && [ "$(grep -c '^do' old.gibo)" = 3 ] || { echo 'FAILED: the new run is not the recording'; exit 1; }
grep -q '^text	\$32' out || { echo 'FAILED: the new run is different when it is kept'; exit 1; }

# With less in stock, an old step breaks the rule of the shop. The rest still
# plays, and only the run with that code has it
cp "$playground/examples/page.gibo" old.gibo
rm -f what
replay '' 'done	same'
grep -q '^broken' out && { echo 'FAILED: a rule broke that is fine'; exit 1; }
sed "/'beans'/s/stock = 2/stock = 1/" code.madi >edited && mv edited code.madi
replay '' 'broken	4	Everything sold is in stock' edited
[ "$(grep -c '^broken' out)" = 1 ] || { echo 'FAILED: it breaks more than once'; exit 1; }
grep -q '^note	Broken rule at step 4, Buy beans: Everything sold is in stock.' out || { echo 'FAILED: no note about the rule'; cat out; exit 1; }
replay 'without 2' 'done	changed' edited
grep -q '^broken' out && { echo 'FAILED: it breaks without the step'; exit 1; }
replay 'back' 'done	same' edited
grep -q '^broken' out && { echo 'FAILED: it breaks with the old code'; exit 1; }

# An order goes all the way around, and buying what's sold out breaks a rule
cp "$playground/examples/page.gibo" old.gibo
replay 'click 12 Buy {"what":"beans"}' 'broken	7	Everything sold is in stock'
grep -q 'Sold out' out || { echo 'FAILED: what is sold out has a button'; exit 1; }
replay 'click 13 Order {"is":"ready"}' 'text	Start over	new'
replay 'click 14 Order {"is":"open"}' 'text	Your cart is empty	new'

# A button that only the new code has makes that what happened
cp "$playground/examples/page.gibo" old.gibo
replay '' 'done	same'
sed "s/^cart := .*/&\nDouble := action { }\non(Double) { total *= 2 }/" code.madi >edited && mv edited code.madi
replay 'click 12 Double {}' 'done	same' edited
replay '' 'text	\$78, with \$4 off'

# What you did stays when the new code stops, and all of it can go back
sed 's/total += item.price/total += itm.price/' code.madi >edited && mv edited code.madi
replay '' "stopped	page.madi stopped at do 1 of 7: .*Unknown word itm" edited
[ "$(grep -c '^do' old.gibo)" = 7 ] || { echo 'FAILED: lost a step'; exit 1; }
replay 'back' 'done	same' edited

# What's around the program: the steps, the timeline, and what's different
cp "$playground/examples/page.gibo" old.gibo
rm -f what
replay 'keep 3' 'times	still	0.0 1.4 3.1$'
grep -q '^said	Replayed 2 steps	, and everything came out as recorded$' out || { echo 'FAILED: it says something else'; exit 1; }
part dials 'Change the code, or press × at a step to leave it out. Then you see both versions.'
sed "/'beans'/s/stock = 2/stock = 0/" code.madi >edited && mv edited code.madi
replay 'from 2
without 1' 'said	Replayed 2 steps in both versions	$' edited
part log 'cap: Start
cap: Buy latte
ask: Left out
x without 1: ↺
cut: New code
cap: Buy beans
ask bad: Everything sold is in stock
x without 2: ×'
part captions 'Start
1 of 2: Buy latte, left out
2 of 2: Buy beans
bad:  · Everything sold is in stock'
part dials 'New code counts
ui from 0: From the start
ui from 1: From step 1 on
ui from 2 on: From step 2 on
ui from 3: From now on
Left out:
 Buy latte
ui accept: Keep the new run
ui back: Undo changes'

# The page of a time before there were actions, which nobody changed
old_page() {
    cat <<'END'
gibo 1
program page.lk
seed 10
code
    latte := 5
    beans := 18
    freeShipping := 30
    
    cart := []
    off := 0
    total := { cart.reduce(0) { sum, price | sum + price } - off }
    
    card := style { hue = 28; padding = 22; radius = 16 }
    
    page {
      box(card) {
        h1('Corner coffee')
        row {
          button('Add latte') { cart.push!(latte) }
          button('Add beans') { cart.push!(beans) }
          button('Try my luck') { off = random(6) }
        }
        p(cart.size, ' in the cart, $', off, ' off')
        h1('$', total)
        total >= freeShipping ?
          { p('Shipping is free') } !
          { p('$', freeShipping - total, ' more for free shipping') }
      }
    }
start 0
click 1.4 Add latte
click 2 Add latte
END
}
for edited in '' edited; do
    old_page >old.gibo
    rm -f what
    old_page | sed -n 's/^    //p' >code.madi
    replay 'renew' 'done	same' $edited
    [ "$(grep -c '^do .* Buy {"what":"latte"}' old.gibo)" = 2 ] || { echo 'FAILED: the clicks are not actions'; cat old.gibo; exit 1; }
    sed -n 's/^    //p' "$playground/examples/page.gibo" | cmp -s - code.madi || { echo 'FAILED: it has no newer code'; exit 1; }
done

# Whoever changed something in it keeps that
old_page | sed 's/latte := 5/latte := 6/' >old.gibo
replay 'renew' 'did	click	2	Add latte'
grep -q '^    latte := 6' old.gibo || { echo 'FAILED: lost a change in old code'; exit 1; }

# Newer code with an older recording is new already, and other code of that time runs both sides of &&
sed 's/^gibo 17/gibo 4/' "$playground/examples/page.gibo" >old.gibo
sed -n 's/^    //p' old.gibo >code.madi
replay 'renew' 'done	same' edited
grep -q ' && ' old.gibo && ! grep -q '&&\*' old.gibo code.madi || { echo 'FAILED: newer code was changed like old code'; exit 1; }
sed 's/^gibo 17/gibo 4/' "$playground/examples/page.gibo" >old.gibo
replay '' 'done	same'
grep -q ' &&\* ' code.madi || { echo 'FAILED: old code runs one side of &&'; exit 1; }

# The configuration has rules, and a line that changes it follows them
name=infra
cat >list.gibo <<'END'
gibo 3
program infra.madi
seed 1
code
    Env := one_of('prod', 'test')
    env : Env := 'prod'
    
    config {
      defaults {
        region = 'us-west-2'
        disk = 40
      }
    
      server('web') {
        count = env == 'prod' ? 3 ! 1
        open = [80, 443]
        uses = ['db']
      }
    
      server('db') {
        size = 'large'
        disk = 200
      }
    
      ['logs', 'backups'].each { name |
        bucket(name) { keep = 30 }
      }
    }
start 0
run 4 web.disk = 500
END
cp list.gibo old.gibo
rm -f what
replay 'renew' 'did	click	.*	Go viral'
sed '/^[>|]/d' "$playground/examples/infra.gibo" >day
sed '/^[>|]/d; /^madi /d; /^machine /d' old.gibo | diff day - || { echo 'FAILED: the list is not the day'; exit 1; }
cp list.gibo old.gibo
replay '' 'text	changed while running'
replay 'run 5 db.disk = 5' "stopped	.*disk of server must be an Integer from 10 to 4000"
cp list.gibo old.gibo
replay '' 'done	same'
sed "s/'large'/'huge'/" code.madi >edited && mv edited code.madi
replay '' "stopped	.*size of server must be one of 'small', 'medium', 'large', not 'huge' (line 17)" edited
sed "s/'huge'/'medium'/" code.madi >edited && mv edited code.madi
replay 'from 2' 'text	medium	different' edited
replay 'back' 'done	same' edited
printf "gibo 1\nprogram infra.madi\nseed 1\ncode\n    defaults { disk = 40 }\n    web := server('web') { count = 2 }\nstart 0\nrun 1 web.disk = 500\n" >old.gibo
replay '' 'text	changed while running'

# Uses the example with one other word in its code
other() {
    cp "$playground/examples/$name.gibo" old.gibo
    replay '' 'done	same'
    sed "$1" code.madi >edited && mv edited code.madi
}

# The same day goes down with fewer servers, and nobody waits with more
other 's/most = 6/most = 3/'
replay '' 'broken	3	The site was down' edited
grep -q '^note	Broken rule at step 1, Go viral: The site was down' out || { echo 'FAILED: another step broke it'; cat out; exit 1; }
other 's/count = 2/count = 4/'
replay '' 'note	No longer broken: Visitors had to wait' edited
sed '1,/^run	now/d' out | grep -q '^broken' && { echo 'FAILED: a day with more servers breaks a rule'; exit 1; }
cp "$playground/examples/infra.gibo" old.gibo
replay 'run 1 web.most = 3' 'broken	.	The site was down'

# Another click soon after is only another bill if the rule says so
name=billing
other 's/same_click := 1/same_click := 0/'
replay '' 'broken	2	Charged twice' edited
grep -q '^text	\$46	different' out || { echo 'FAILED: wrong sum of the bills'; cat out; exit 1; }
other 's/basic := 12/basic := 60/'
replay '' 'broken	4	Paid someone to switch' edited
other 's/refund_days := 14/refund_days := 9/'
replay '' 'text	\$64	different' edited

# It's cold when someone comes home, unless it stays warmer, which costs more
name=home
other 's/away := 16/away := 18/'
replay '' 'note	No longer broken: Cold at home' edited
sed '1,/^run	now/d' out | grep -q '^broken' && { echo 'FAILED: a warm house breaks a rule'; exit 1; }
other 's/away := 16/away := 20/'
replay '' 'broken	.*	More than \$4.60 a day' edited

# The opening charges twice, and doesn't with the change that it asks for
name=twice
other "s/^  if (seat != '')/  if (seat != '' \&\& charges.size == 0)/"
replay '' 'broken	3	Charged twice' edited
replay '' 'note	No longer broken: Charged twice' edited
grep -q '&& charges.size == 0) { charges.push!(40) }' code.madi || { echo 'FAILED: the opening has no line to change'; exit 1; }
grep -q '^pending' out && { echo 'FAILED: Mia cannot pay'; exit 1; }
sed '1,/^run	now/d' out | grep -q '^broken' && { echo 'FAILED: the opening still charges twice'; exit 1; }
other "s/^  if (seat != '')/  if (False)/"
replay '' 'pending	Paid' edited
name=page

# One Madi that stays there gives the same as a new one every time, also when
# only some pages are asked for. The words that changed show which page is from
# before
cat >many.madi <<'END'
Play := use('app/play') { Mirror = Mirror } .Play
save := { name, text | file := File.new(name); file.open('w'); file.write(text); file.close! }
go := { change, want, is_edited |
    save('change', change)
    save('want', want)
    writeLine("asked\t", want)
    Play.run([args.at(0) ++ '/app/languages', 'old.gibo', 'change', 'new.gibo', 'code.madi', 'what', is_edited ? 'edited' ! '', 'want'])
    save('old.gibo', Replay.read_file('new.gibo'))
}
go('', 'pages 0 1', False)
code := Replay.read_file('code.madi')
go('', 'pages 2 3', False)
go('keep 2\nclick 9 Buy {"what":"latte"}', 'pages -2 -1', False)
go('click 10 Buy {"what":"latte"}', 'pages -2 -1', False)
save('code.madi', code.replace('price = 5;', 'price = 9;'))
go('', 'pages 1', True)
go('', 'notes', True)
go('from 3', 'pages 3', True)
go("from 0\nwithout 2", 'pages 3', True)
save('code.madi', code.replace('page {', 'page { nope'))
go('', 'pages 0', True)
save('code.madi', code)
go('without 2', 'pages 3', True)
save('code.madi', code.replace("name = 'latte'; price = 5; stock = 4", "name = 'latte'; price = 5; stock = 2"))
go('', 'pages 1', True)
go('', 'pages 2', True)
save('code.madi', code)
go('', 'pages 1', True)
END
# A page that changes a variable while it's drawn needs every page before it
sed 's/^    page {/    seen := 0\n    page {\n      seen += 1; p("seen ", seen)/' "$playground/examples/page.gibo" | sed "s/\"seen \"/'seen '/" >new-page.gibo
# Only the ones in older recordings can
sed 's/^gibo 17/gibo 11/' new-page.gibo >old.gibo
rm -f what
printf 'pages 3\n' >want
: >change
"$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what '' want >out 2>&1
grep -q '^text	seen 4' out || { echo 'FAILED: a drawing that counts missed some'; cat out; exit 1; }
grep -q '^loose drawing' new.gibo || { echo 'FAILED: the recording does not say that drawing can change things'; exit 1; }
cp new-page.gibo old.gibo
rm -f what
"$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what '' want >out 2>&1
grep -q 'Cannot change seen here, since this is drawn again after every step. Change it in an on' out || { echo 'FAILED: a page can change a variable'; cat out; exit 1; }

# What a button does isn't a part of drawing
cat >old.gibo <<'END'
gibo 17
program page.madi
seed 1
code
    n := 0
    page {
        box(CSS.inline { padding = 8.px }) {
            p('n is ', n)
            button('More') { n += 1 }
        }
    }
start 100
click 101 More
click 102 More
END
"$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what '' everything >out 2>&1
grep -q '^text	n is 2' out || { echo 'FAILED: a button inside of a page cannot change a variable'; cat out; exit 1; }

cp "$playground/examples/page.gibo" old.gibo
"$madi" -l "$lib" many.madi "$dir" >out 2>&1
asked=$(grep -c '^asked' out)
[ "$asked" = 13 ] || { echo 'FAILED: one Madi for many runs stopped'; cat out; exit 1; }
one_run() {
    awk -v n="$1" '$1 == "asked" { i++; next } i == n' out
}
one_run 4 >four
[ "$(sed -n 's/^text	\(.*\)	new$/\1/p' four | tr '\n' ' ')" = '●●○○ latte $10 ●○○○ latte $15 ' ] || { echo 'FAILED: a page is from other steps'; cat four; exit 1; }
[ "$(grep -c '^step		later' four)" = 2 ] || { echo 'FAILED: it drew other pages than asked for'; exit 1; }
one_run 5 | grep -q '^text	\$9	different' || { echo 'FAILED: other code gives the same page'; exit 1; }
one_run 5 | grep -q '^note' && { echo 'FAILED: notes that nobody asked for'; exit 1; }
one_run 6 | grep -q '^note	In the end total is 27 and was 15' || { echo 'FAILED: no notes'; one_run 6; exit 1; }
one_run 7 | grep -q '^text	\$19	different' || { echo 'FAILED: wrong page from step 3 on'; one_run 7; exit 1; }
one_run 8 | grep -q '^text	\$18	different' || { echo 'FAILED: wrong page without step 2'; one_run 8; exit 1; }
one_run 9 | grep -q '^stopped	page.madi stopped at the start' || { echo 'FAILED: a mistake was not found'; one_run 9; exit 1; }
one_run 10 | grep -q '^text	\$15' || { echo 'FAILED: a mistake stays'; one_run 10; exit 1; }
for n in 11 12; do
    [ "$(one_run $n | grep -c '^broken	3	Everything sold is in stock')" = 1 ] || { echo 'FAILED: no broken rule when other pages are asked for'; one_run $n; exit 1; }
done
one_run 13 | grep -q '^broken' && { echo 'FAILED: a broken rule stays'; one_run 13; exit 1; }

# A page can use the elements of HTML, but only where the standard has them
page() {
    printf 'gibo 1\nprogram page.madi\nseed 1\ncode\n    section := 5\n    page {\n      %s\n    }\nstart 0\n' "$1" >old.gibo
}
page "ul { li('One') { style = 'color:red' }; li { em(section) } }"
replay '' 'open	3	li		style	color:red'
page "p('Hi ', section) { strong('you') }"
replay '' 'text	Hi 5'
page 'title = 5'
replay '' 'stopped	page.madi stopped at the start: Cannot set title outside of an element (line 3)'
page "p { ul { li('One') } }"
replay '' 'stopped	page.madi stopped at the start: Cannot put ul in p, which only takes phrasing content (line 3)'
rm -f old.gibo new.gibo

# The same flaps end differently when a rule changes, and a new game has none
name=bee
cp "$playground/examples/bee.gibo" old.gibo
replay '' 'text	Bonk!'
replay '' 'text	4'
sed 's/^gravity := 1.0/gravity := 0.8/' code.madi >edited && mv edited code.madi
replay '' 'text	Bonk!' edited
sed -n '/^run	now/,$p' out | sed '/^part/,$d' | grep -q '^text	4' && { echo 'FAILED: the flight is still the same'; exit 1; }
replay 'from 7' 'text	Bonk!' edited
replay 'clear all' 'done	same' edited
[ "$(grep -c '^click' old.gibo)" = 0 ] || { echo 'FAILED: the new game has clicks'; exit 1; }

# The expense tracker stays running and gets one command at a time
looks looks
cp looks-made.madi app/looks.madi
cat >live.madi <<END
live := use('app/live') { Mirror = Mirror } .Live('$dir/app', 'saved')
args.each { path | live.send(path) }
END
{
    printf 'open\ngibo 1\nprogram expenses.madi\nseed 1\ncode\n'
    sed 's/^/    /' "$playground/examples/expenses.madi"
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
{ echo code; sed 's/^budget := .*/budget := Money { cents = 5_00 }/' "$playground/examples/expenses.madi"; } >tight
{ echo code; sed "s/on('edit')/on('change')/" "$playground/examples/expenses.madi"; } >renamed
{ echo 'merge 1798502403.5'; tail -n +2 open; printf 'enter 1798502410 amount=2\nclick 1798502411 save\n'; } >merge

# Usage: live expected-line files...
live() {
    expected=$1
    shift
    "$madi" -l "$lib" live.madi "$@" >out 2>&1
    grep -q "^$expected" out || {
        echo "FAILED: live $* has no \"$expected\""
        tail -5 out
        exit 1
    }
}
live 'text	Tea' open
live 'text	\$1,785.65 left' open type1 type2 add
[ "$(grep -c '^enter.*amount' saved)" = 2 ] || { echo 'FAILED: kept every key that was typed'; exit 1; }
in_stylesheet looks 'the tracker'
printf 'do\nenter 1798502404 search=te' >search
printf 'do\nenter 1798502404 only=Groceries' >only
printf 'do\nenter 1798502404 category=Fun' >pick
printf 'do\nclick 1798502404 edit=1798502403' >edit
printf 'do\nclick 1798502404 save' >nothing_to_save
live 'text	Save changes' open search only edit
in_stylesheet looks 'editing'
live 'open.*	click	edit=1798502403	aria-label	Edit Tea' open
live 'open.*	inputmode	decimal	placeholder	0.00' open
live 'open	[0-9]*	option		value	Fun	selected' open pick
live 'text	Enter an amount' open nothing_to_save
in_stylesheet looks 'a problem'
live 'text	Nothing yet' open delete
live 'text	\$1,795.65 left' open delete undo
live 'text	\$9.35 over' open type2 add tight
live "stopped	The program has no on('edit')" open edit renamed
live 'stopped	' open wrong_delete
live "stopped	The program has no on('dance')" open unknown

# What breaks a rule is refused, and isn't in the recording
{ cat open | sed "s/^start /    always('Only one') { expenses.size < 2 }\n&/"; } >one
live 'stopped	Refused: Only one' one type1 type2 add
[ "$(grep -c '^do .* Save ' saved)" = 1 ] && grep -q '^text	Tea' out || { echo 'FAILED: a refused step is still there'; exit 1; }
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
sed "s/^\( *\)amount : Money/\1sum : Money/; s/e\\.amount/e.sum/g; s/^amount := input('amount'/sum := input('sum'/; s/\\[amount, /[sum, /; s/ amount\\.set/ sum.set/; s/field(amount/field(sum/" \
    "$playground/examples/expenses.madi" >newer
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

# Newer code that's only for whoever never changed the older one, and only if everything works with it
earlier() {
    echo "open $(wc -l <"$1") earlier"
    cat "$1"
    tail -n +2 "$2"
}
sed 's/^budget := .*/budget := Money { cents = 5_00 }/' "$playground/examples/expenses.madi" >newer
sed 's/^    budget := .*/    budget := Money { cents = 900_00 }/' open >open_changed
earlier newer open >open_earlier
live 'text	\$0.65 left' open_earlier
earlier newer open_changed >open_earlier
live 'text	\$895.65 left' open_earlier
sed 's/Save/Keep/g' "$playground/examples/expenses.madi" >newer
echo "nope" >>newer
earlier newer open >open_earlier
live 'text	\$1,795.65 left' open_earlier

# Example expenses for six months, which are the same at the same time
{ echo 'example 1798677600.5 -18000'; cat "$playground/examples/expenses.madi"; } >example
live 'text	Pizza night' example
[ "$(grep -c '^do .* Save ' saved)" = 81 ] || { echo 'FAILED: other example expenses'; exit 1; }
grep -q '^start 1782910800$' saved && grep -q '^do 1783033200 Save {"amount":"96.83",.*"day":"2026-07-02"' saved || { echo 'FAILED: other days or amounts'; exit 1; }

# Starting over at another time
printf 'clear 1798677600 -18000\n' >clear_at
live 'text	Nothing yet' open clear_at
[ "$(grep -A9 '^start' saved)" = 'start 1798677600
enter 1798677600 zone=-18000' ] || { echo 'FAILED: something is left'; exit 1; }

# The program can look at how it was, without drawing it all again
{ echo code; sed "s/^on(Delete) .*/on(Delete) { d | expenses.remove!(d.id); what.set('was ' ++ past.expenses.size.toString) }/" "$playground/examples/expenses.madi"; } >with_past
live 'open.*	value	was 2' open type2 add delete with_past

# Requests of a page. It sends them itself, and does a step with each reply
program() {
    printf 'gibo 1\nprogram a.madi\nseed 1\nweb https://example.com\ncode\n'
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
"$madi" -l "$lib" live.madi web reply1 more reply2 >out 2>&1
{ echo open; cat saved; } >again
live 'text	two' again
grep -q '^fetch' out && { echo 'FAILED: asked again for what was saved'; exit 1; }
"$madi" -l "$lib" live.madi web reply1 more >out 2>&1
{ echo open; cat saved; } >again
live 'text	It was closed before the reply came' again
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
    printf 'open\ngibo 1\nprogram rates.madi\nseed 1\nweb https://api.frankfurter.dev\ncode\n'
    sed 's/^/    /' "$playground/examples/rates.madi"
    echo 'start 100'
} >rates
printf 'do\nreply 101 1 200\n    a: b\n    \n    {"amount":1.0,"base":"USD","date":"2026-12-28","rates":{"EUR":0.5,"GBP":0.25,"JPY":150.5,"KRW":1400}}' >answer
printf 'do\nreply 101 1 failed no network\n' >nothing
live 'text	140000.00 KRW' rates answer
in_stylesheet looks 'the rates'
live 'text	Rates of 2026-12-28' rates answer
live 'text	No new rates: no network' rates nothing
printf 'do\nreply 101 1 200\n    a: b\n    \n    {"date":"2026-12-28","rates":{"EUR":"half"}}' >changed
live "text	No new rates: rates('EUR') in the JSON must be a Number, not 'half'" rates changed

# What each variable was in a step, for the code on the screen. Usage: values step [edited]
values() {
    printf 'values %s\n' "$1" >want
    : >change
    "$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what "$2" want >out 2>&1
    rm -f new.gibo
}
cp "$playground/examples/twice.gibo" old.gibo
rm -f what
values 3
grep -q "^value	6	39	charges = \[40\] → \[40, 40\]	seat = 'B12'$" out && grep -q '^done	' out || { echo 'FAILED: no values of the second Pay'; cat out; exit 1; }
sed "s/if (seat != '')/if (seat != '' \&\& charges.size == 0)/" code.madi >edited && mv edited code.madi
values 3 edited
grep -q "^value	6	[0-9]*	seat = 'B12'	charges = \[40\]$" out || { echo 'FAILED: no values of the changed code'; cat out; exit 1; }

# Before the new code counts, the lines that ran aren't on the screen
printf 'from 3\nwithout \n' >what
values 2 edited
grep -q '^value' out && { echo 'FAILED: values of other code'; exit 1; }

# One variable after every step, in both versions
printf 'from 0\nwithout \n' >what
printf 'follow charges\n' >want
"$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what edited want >out 2>&1
grep -q '^variables	seat charges done?$' out || { echo 'FAILED: other variables to follow'; cat out; exit 1; }
name=twice
part follow 'charges
before
[]
[40]
[40, 40]
charges
now
[]
[40]'
printf 'follow p\n' >want
"$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what edited want >inside 2>&1
grep -q '^text	p is only there while its part of the code runs' inside || { echo 'FAILED: a variable inside of a function shows nothing'; exit 1; }
[ "$(grep -c '	part broke	' out)" = 1 ] || { echo 'FAILED: the step that broke a rule is not marked'; exit 1; }

# Without a name, Madi picks what the broken rule looks at. In a day or a game timers count too
rm -f what
picks() {
    cp "$playground/examples/$1.gibo" old.gibo
    printf 'pages -1\nfollow%s\n' "$4" >want
    "$madi" -l "$lib" "$dir/app/main.madi" "$dir/app/languages" old.gibo change new.gibo code.madi what '' want >out 2>&1
    grep -q "^variables	$2\$" out && [ "$(grep -c '	polyline		points	[0-9.]*,.* 1000.0,' out)" = "$3" ] || { echo "FAILED: $1 has something else to follow"; cat out; exit 1; }
}
picks twice 'seat charges done?	charges' 0
picks home 'room.inside room.is_home room.window_until cost	room.inside' 1
picks home 'room.inside room.is_home room.window_until cost' 1 ' cost'
picks home 'room.inside room.is_home room.window_until cost' 0 ' room.is_home'
picks infra 'web.running web.waiting	web.waiting' 0
picks bee 'bee.x bee.y rise passed' 0
picks bee 'bee.x bee.y rise passed' 1 ' bee.y'
rm -f what want

# What the page shows while a program is being edited
warned() {
    want=$1
    printf '%s\n' "$3" >edited.madi
    echo "use('$playground/warnings').Warnings('$playground/languages').of('edited.madi', '$2')" >warn.madi
    "$madi" -l "$lib" warn.madi >out 2>&1
    [ "$(cat out)" = "$(printf "$want")" ] || { echo "FAILED: warnings for $2"; cat out; exit 1; }
}
warned 'warning\t2\tUnknown word buton. Did you mean button?\nchecked' page.madi "x := 1
page { buton('Go') { x += 1 } }"
warned 'checked' page.madi "page { h1('Hi') }"
warned 'checked' missing.madi 'totl'

# Half of a program isn't a reason to stop
warned 'warning\t1\tCannot find ) to close group\nchecked' page.madi 'page { h1('

# Nothing here has mistakes, so whatever madi check finds is a false alarm
unmistaken() {
    "$madi" -l "$lib" check "$@" >"$(basename "$last").check" 2>&1 &
}
for last in live main play draw looks warnings; do unmistaken "$playground/$last.madi"; done
for last in app bee billing home infra page; do unmistaken "$playground/languages/$last.madi"; done
wait
for last in expenses.madi rates.madi; do unmistaken --words "$playground/languages/app.madi" "$playground/examples/$last"; done
for last in bee billing home infra page; do unmistaken --words "$playground/languages/$last.madi" "$playground/examples/$last.gibo"; done
wait
for found in *.check; do
    grep -q '^No mistakes found' "$found" || { echo "FAILED: madi check found something in $found"; cat "$found"; exit 1; }
done

# The playground only has the files that build.sh lists, so those can't need any others
mkdir "$dir/embedded"
grep -o 'embed-file "$root/stdlib/[^@]*' "$playground/build.sh" | sed 's/.*stdlib.//' | while read -r file; do
    cp -R "$lib/$file" "$dir/embedded/"
done
echo 'Replay; Past; Check; WhatRan; Web; HTML; CSS; Pattern; writeLine("fine")' >"$dir/embedded.madi"
[ "$("$madi" -l "$dir/embedded" "$dir/embedded.madi" 2>&1 | tail -1)" = fine ] || {
    "$madi" -l "$dir/embedded" "$dir/embedded.madi"
    echo 'FAILED: a library in the playground needs a file that build.sh leaves out'
    exit 1
}

# The pages that build.sh makes, without what the browser's own Madi finds out before
mkdir "$dir/pages"
echo '{"page":{"code":"a < b"},"infra":{},"billing":{},"home":{},"bee":{},"twice":{"code":"","first":["done"]}}' >"$dir/pages/made.json"
echo '.made { color: red }' | tee "$dir/pages/looks.css" >"$dir/pages/play_looks.css"
"$madi" -l "$lib" "$playground/make_pages.madi" "$dir/pages" >out 2>&1 || { echo 'FAILED: the pages were not made'; cat out; exit 1; }
has() { grep -qF "$2" "$dir/pages/$1.html" || { echo "FAILED: $1.html has no $2"; exit 1; }; }
has index '"code":"a \u003c b"'
has index "font-family:'Spectral';font-weight:600;font-display:swap;src:url(data:font/woff2;base64,d09GMg"
has index '.made { color: red }'
has expenses '<script type="text/plain" id="program"># '
has rates '.made { color: red }'
! grep -l '@@[A-Z]*@@' "$dir"/pages/*.html || { echo 'FAILED: a page has a part that was not filled in'; exit 1; }
echo 'Playground: all passed'
