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
        tail -3 out | tail -c 1200
        exit 1
    }
}
says() {
    grep -q "^stopped	$1" out || { echo "FAILED: it doesn't say $1"; tail -3 out | tail -c 1200; exit 1; }
}
stays_away() { grep '^screen' out | tail -1 | grep -qF "$1" && { echo "FAILED: there still is $1"; exit 1; }; true; }
with_code() {
    printf 'open\ngibo 11\nprogram app.madi\nseed 1\n'
    for site in $2; do echo "web $site"; done
    echo code
    sed 's/^/    /' "$1"
    echo 'start 1798680000'
}
do_step() { file=$1; shift; printf 'do\n%s\n' "$*" >"$file"; }

# The page for browsers, with the code of an app and the sites next to it
mkdir page
echo 'writeLine("<b> & more")' >page/tiny.madi
printf 'https://a.example.com\nhttps://b.example.com\n' >page/tiny.sites
"$madi" -l "$lib" "$root/ui/web/make_page.madi" page/tiny.madi page/index.html >out 2>&1 || { echo 'FAILED: the page was not made'; cat out; exit 1; }
for part in 'id="code">writeLine("&lt;b&gt; &amp; more")' "'https://a.example.com https://b.example.com'" "'madi-ui-tiny.madi'"; do
    grep -qF "$part" page/index.html || { echo "FAILED: the page has no $part"; exit 1; }
done
! grep '@@[A-Z]*@@' page/index.html || { echo 'FAILED: the page has a part that was not filled in'; exit 1; }

# The list of beef recipes is what the app asks for first. The time zone is five hours behind, where it's still the 30th
with_code "$root/ui/meals.madi" "$(cat "$root/ui/meals.sites")" >open
do_step zone enter 1798680001 zone=-18000
do_step failed reply 1798680002 '1 failed No network'
do_step again click 1798680003 more
python3 - "$root/tests/ui" <<'END'
import sys

sys.path.insert(0, sys.argv[1])
import recipes

for name, number, ask in [("short", 1, "filter.php?c=Beef"), ("later", 2, "filter.php?c=Beef"), ("whole", 2, "lookup.php?i=10001"),
                          ("many", 2, "filter.php?c=Vegetarian")]:
    status, kind, body = recipes.answer("/" + ask)
    open(name, "w").write(f"do\nreply 1798680004 {number} {status}\n    content-type: {kind}\n    \n    {body.decode()}\n")
END
do_step beef click 1798680005 open=10001
do_step plan click 1798680006 sheet=plan
do_step late enter 1798680007 time=25:00
do_step evening enter 1798680007 time=19:15
do_step tomorrow enter 1798680007 day=2026-12-31
do_step planned click 1798680008 Plan
do_step shop click 1798680009 shop=10001
do_step shopping click 1798680010 tab=Shopping
do_step tick click 1798680011 'Tick {"id":"10001-0"}'
do_step gone click 1798680012 'Remove {"id":"10001-1"}'
do_step undo click 1798680013 undo
do_step hide enter 1798680014 hide=yes
do_step tidy click 1798680015 tidy
do_step sheet click 1798680016 sheet=thing
do_step empty click 1798680017 Buy
do_step soap enter 1798680018 what=Soap
do_step buy click 1798680019 Buy
do_step soap2 enter 1798680020 what=soap
do_step buy2 click 1798680021 Buy
do_step close click 1798680022 close
do_step calendar click 1798680023 tab=Plan
do_step had click 1798680024 eaten=2026-12-30
do_step ahead click 1798680024 eaten=2026-12-31
do_step stars enter 1798680025 stars=5
do_step rate click 1798680026 Rate
do_step cooked click 1798680027 tab=Cooked
do_step goal enter 1798680028 goal=3
do_step green enter 1798680003 kind=Vegetarian
do_step remove click 1798680029 sheet=meal
do_step name enter 1798680030 name=Toast
do_step own click 1798680031 Add_meal
do_step look click 1798680032 open=own-1798680031
do_step seat click 1798680033 seat=2
do_step ana enter 1798680034 guest=Ana
do_step add_guest click 1798680035 Invite
do_step seat6 click 1798680036 seat=6
do_step ben enter 1798680037 guest=Ben
do_step seat4 click 1798680038 seat=4
do_step moved click 1798680041 at 0 248.25 190.5
do_step not_moved click 1798680042 at 0 170 60
do_step nowhere click 1798680043 at 9 170 60
do_step leave click 1798680044 leave=2

# Web requests: what's on its way, what went wrong, and what came
shows '{"is":"progress","label":"Getting recipes"}' open
grep -q '^fetch	1	GET	https%3A%2F%2Fwww.themealdb.com%2Fapi%2Fjson%2Fv1%2F1%2Ffilter.php%3Fc%3DBeef	' out || { echo 'FAILED: nothing is asked'; tail -3 out | tail -c 1200; exit 1; }
shows '"words":"No network"' open failed
stays_away '"label":"Getting recipes"'
shows '"label":"Getting recipes"' open failed again
shows '"label":"Smoky beef stew"' open failed again later
shows '"image":"https://www.themealdb.com/images/media/meals/10001.png","is":"item","label":"Quick beef soup"' open short
grep -q '"more":"more"' out || { echo 'FAILED: there is no more'; exit 1; }

# A long list only shows a part of it
shows '"label":"Smoky vegetarian stew"' open short green again many
grep '^screen' out | tail -1 | grep -o '"is":"item"' | wc -l | grep -qw 50 || { echo 'FAILED: a long list is all there'; exit 1; }

# The screen of a recipe is in the one that it was opened from
to_recipe='open zone short beef whole'
shows '{"address":"https://www.themealdb.com/images/media/meals/10001.png","is":"image","label":"Quick beef soup"}' $to_recipe
shows '"close":"back"' $to_recipe
grep -q '"selected":true' out || { echo 'FAILED: the open item is not selected'; exit 1; }
shows '"words":"Cook it slowly."' $to_recipe

# Days and times
shows '"day":"2026-12-31"' open calendar
shows '"day":"2026-12-30"' open zone calendar
grep '^screen' out | tail -1 | grep -q '"zone":-18000' || { echo 'FAILED: it does not say which zone it used'; exit 1; }
shows '"kind":"date","label":"Day","value":"2026-12-30"' $to_recipe plan
shows '"kind":"time","label":"Time","value":"18:30"' $to_recipe plan
shows 'a time like 18:30' $to_recipe plan late planned
shows '"toast":{"does":"tab=Plan","label":"Show","words":"Planned for Wednesday"}' $to_recipe plan evening planned

# The message is only there for one step
shows '"note":"At 19:15"' $to_recipe plan evening planned calendar
stays_away toast
shows '"marked":["2026-12-30"],"value":"2026-12-30"' $to_recipe plan evening planned calendar
shows '{"box":"stars","is":"slider","label":"Stars","max":5,"min":1,"value":"4"}' $to_recipe plan planned calendar had
shows '"note":"★★★★★"' $to_recipe plan planned calendar had stars rate
shows '{"is":"point","label":"Dec 28","value":1}' $to_recipe plan planned calendar had stars rate cooked
shows '{"is":"progress","label":"Dinners","max":3,"value":1}' $to_recipe plan planned calendar had stars rate cooked goal
shows '"value":0}' $to_recipe plan tomorrow planned calendar ahead rate cooked
says 'Refused: that day has not come yet'

# Drawings. A shape that's moved only says where it ends, and the program makes something of it
to_table="$to_recipe plan planned calendar seat ana add_guest seat6 ben add_guest"
shows '"color":"brown","corner":24,"height":80,"is":"rectangle","thick":2,"width":260,"x":30,"y":80}' $to_recipe plan planned calendar
shows '{"is":"circle","label":"Seat 2","outline":"gray","press":"seat=2","radius":24,"thick":2,"x":160,"y":42}' $to_recipe plan planned calendar
shows '{"drag":"at 0","is":"group","label":"Ana"' $to_table
stays_away '"label":"Seat 2"'
shows '"press":"leave=2","x":160,"y":42}' $to_table
shows '"words":"Ben","x":0,"y":-33}],"press":"leave=2","x":160,"y":42}' $to_table moved
grep -q '^do 1798680041 Change_seat {"from":2,"to":6}$' saved || { echo 'FAILED: the move is not in the recording'; tail -3 saved; exit 1; }
shows '"label":"Ana"' $to_table not_moved
grep -q '1798680042' saved && { echo 'FAILED: a move to the same place is in the recording'; exit 1; }
shows '"label":"Ana"' $to_table nowhere
says 'There is nothing to move here'
shows '"value":"Ana"' $to_table seat4 ana add_guest
says 'Refused: that guest has a seat already'
shows '"words":"Ana is not coming"' $to_table leave

# The shopping list
to_list="$to_recipe shop shopping"
shows '"max":5,"value":0' $to_list
shows '"done":true,"id":"10001-0","image":"","is":"item","label":"2 Onions"' $to_list tick
shows '"toast":{"does":"undo","label":"Undo","words":"Removed 2 tbsp Olive oil"}' $to_list tick gone
stays_away '"label":"2 tbsp Olive oil"'
shows '"label":"2 tbsp Olive oil"' $to_list tick gone undo
shows '"max":5,"value":1' $to_list tick hide
stays_away '"label":"2 Onions"'
shows '"max":4,"value":0' $to_list tick tidy
shows '"words":"What do you need?"' $to_list sheet empty
shows '{"box":"what","is":"field","kind":"text","label":"What","value":"Soap"}' $to_list sheet soap
shows '"label":"Soap"' $to_list sheet soap buy
stays_away '"is":"sheet"'
shows '"value":"soap"' $to_list sheet soap buy sheet soap2 buy2
says 'Refused: that is on the list already'
shows '"label":"Soap"' $to_list sheet soap buy sheet soap2 buy2 close
stays_away '"is":"sheet"'

# Some things ask before they're done
shows '"confirm":"This also takes it out of your plan.","does":"Remove_meal {\"id\":\"own-1798680031\"}"' open short remove name own look

# What was done on one device is the same on another, down to every letter of the recording
for path in "$root"/tests/ui/*.gibo; do
    name=$(basename "$path" .gibo)
    { echo open; cat "$path"; } >"$name"
    shows '"words":"Cook it slowly."' "$name"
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
fails "screen('A') { section('B') { image('http://c.d/e.png', 'F') } }" 'address of image must be .*an address that starts with https'
fails "x := input('x', '')
screen('A') { section('B') { slider(x, 'X') { min = 5; max = 5 } } }" 'max has to be more than min'
fails "screen('A') { section('B') { progress('C') { value = 5 } } }" '.*max'
fails "screen('A') { tab('B', 'b') }" 'one of the tabs has to be selected'
fails "x := input('x', '')
screen('A') { section('B') { field(x, 'X') { min = 1; max = 2 } } }" 'only a number can have min and max'

# What's wrong with a drawing. The place after a move is a whole number of steps from where the shape was
drawn() { printf '%s\n' "screen('A') { section('B') { drawing('C', 100, 50) { $1 } } }"; }
fails "$(drawn "circle(1, 2, 3) { color = 'rd' }")" "color of circle must be .*one of ink, paper, .*, not 'rd'"
fails "$(drawn "circle(1, 2, 3) { press = 'go' }")" 'press of circle needs label'
fails "$(drawn "circle(1, 2, 3) { label = 'D'; drag = 'go' }")" "drag of circle must be .*a block such as"
fails "$(drawn "text('D')")" 'a text in a drawing needs a place'
fails "$(drawn "group(1, 2) { press = 'go'; circle(0, 0, 3) }")" 'a group needs a label or a text'
fails "$(drawn "path([[1, 2]])")" 'a path needs two points'
fails "screen('A') { section('B') { text('C', 1, 2) } }" 'only a text in a drawing has a place'
fails "screen('A') { section('B') { text('C') { size = 20 } } }" 'size of text needs x. Only a text in a drawing has one'
printf '%s\n' "at := [0.3, 7]" "Put := action { x : Number, y : Number }" "on(Put) { p | at = [p.x, p.y] }" "$(drawn "
    grid = 0.1
    press = { x, y | Put { x = x, y = y } }
    polygon([at, [5, 5], [9, 9]]) { label = 'D'; color = '#ff8800'; drag = { x, y | Put { x = x, y = y } } }")" >app.madi
with_code app.madi >shapes
do_step pulled click 1798680001 at 1 0.6123 7.04
do_step pressed click 1798680002 at 0 20.26 30
shows '"points":[[0.6,7],[5,5],[9,9]]' shapes pulled
shows '"points":[[20.3,30],[5,5],[9,9]]' shapes pulled pressed

# A function of the program can make a part of a screen
printf '%s\n' "part := { | section('B') { text('C') } }" "screen('A') { part() }" >app.madi
with_code app.madi >parts
shows '"words":"C"' parts
"$madi" -l "$lib" check --words "$root/ui/languages/app.madi" "$root/ui/meals.madi" >out 2>&1 || { cat out; exit 1; }

# What madi run does for an app with screens. The real window is only on a Mac, so this one just passes on what's typed.
# It's next to a link to madi, where madi looks for it first
mkdir bin app folder
ln -s "$madi" bin/madi
cp "$root/ui/meals.sites" app/tiny.sites
printf '%s\n' "screen('Tiny') { section('B') { text('C') } }" >app/tiny.madi
cat >bin/madi-window <<'END'
#!/bin/sh
echo "program $1"
shift 2
exec "$@" folder
END
chmod +x bin/madi-window
with_code app/tiny.madi >tiny
window() { bin/madi -l "$lib" run "$@" >out 2>&1 || { echo "FAILED: run $*"; cat out; exit 1; }; }
in_window() { grep -qF "$1" out || { echo "FAILED: the window gets no $1"; cat out; exit 1; }; }
echo about | window --web example.com app/tiny.madi
in_window "/app/tiny.madi"
in_window '"name":"tiny.madi"'
in_window '"sites":["https://www.themealdb.com","https://example.com"]'
{
    echo "send $dir/tiny"
    until grep -q '^start' folder/saved.gibo 2>/dev/null; do sleep 0.1; done
    echo look
    sleep 1
    sed -i.old "s/'C'/'Changed'/" app/tiny.madi
    echo look
    until grep -q "Changed" folder/saved.gibo; do sleep 0.1; done
    sleep 1
    echo 'x :=' >>app/tiny.madi
    echo look
} | window app/tiny.madi
in_window '"words":"C"'
in_window '"words":"Changed"'
in_window 'stopped	Cannot find expression'
[ "$(grep -c '^app' out)" = 2 ] || { echo 'FAILED: the code changed twice'; cat out; exit 1; }

# Without a window it says so, and a program with a function of that name is like any other
rm bin/madi-window
printf '%s\n' "screen := { n | writeLine(n) }" "screen('plain')" >plain.madi
[ "$(bin/madi -l "$lib" run plain.madi)" = plain ] || { echo 'FAILED: plain.madi has no screens'; exit 1; }
[ -e /usr/local/lib/madi/madi-window ] || {
    ! bin/madi -l "$lib" run app/tiny.madi 2>err || { echo 'FAILED: there is no window'; exit 1; }
    grep -q 'tiny.madi has screens, and madi run can only show those on a Mac so far' err || { cat err; exit 1; }
}
