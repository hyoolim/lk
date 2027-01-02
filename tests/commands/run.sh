#!/bin/sh
# Tests madi check, madi record and madi replay. Usage: run.sh path/to/madi path/to/stdlib
here=$(cd "$(dirname "$0")" && pwd)
madi=$1
lib=$2
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cp "$here"/*.madi "$here"/*.gibo "$dir"
cd "$dir" || exit 1
export XDG_CACHE_HOME="$dir/cache"

fail() {
    echo "FAILED: $1"
    cat out err
    exit 1
}

# Usage: check name status command...
check() {
    name=$1
    want=$2
    shift 2
    "$madi" -l "$lib" "$@" >out 2>err </dev/null
    got=$?
    [ "$got" = "$want" ] || fail "$name: exit $got instead of $want"
}

has() {
    grep -qF -- "$1" "$2" || fail "$name: no \"$1\" in $2"
}

# Waits until a recording has that many lines of a kind, up to a minute. A line is there before its step runs, so
# what's done next doesn't depend on how fast the computer is. Usage: wait_for count kind recording
wait_for() {
    tries=0
    until found=$(grep -c "^$2 " "$3" 2>/dev/null); [ "${found:-0}" -ge "$1" ] || [ $tries = 600 ]; do
        tries=$((tries + 1))
        sleep 0.1
    done
}

# The recordings here were made on Linux, so this also compares computers
for file in shop-linux values-linux; do
    check "$file" 0 replay $file.gibo
    has 'the same as recorded' err
done

# Record and replay on this computer
printf 'latte\nmocha\n  latte\n\nluck' | "$madi" -l "$lib" record shop.madi >live 2>err || fail record
has "shop.madi has no on('mocha'). It has: 'latte', 'luck'" err
check replay 0 replay shop.gibo
cmp -s live out || fail 'replay: printed something else'

# It says which Madi and what kind of machine it's from, and a replay somewhere else what's different about that
[ "$(grep -c '^machine [A-Za-z]* [A-Za-z0-9-]*$' shop.gibo)" = 1 ] || fail "$name: no machine"
grep -q 'Recorded on' err && fail "$name: this is the same machine"
sed '/^madi /d; s/^machine .*/machine Abacus Wood/' shop.gibo >moved.gibo
check 'replay from another machine' 0 replay moved.gibo
has 'Recorded on Abacus Wood, replayed on ' err
sed 's/^machine /madi 2020-01-01 1234567\nmachine /; s/^> \$10$/> $10.0/' moved.gibo >moved2.gibo
check 'the first step that differs' 1 replay moved2.gibo
has "Replay stopped at click 2 of 3: 'latte'" err
has 'Recorded on Abacus Wood with Madi 2020-01-01 1234567, replayed on ' err
has 'That can be the reason' err
has 'Recorded: > $10.0' err
has 'Replayed: > $10' err
check 'changed code from another machine' 0 replay moved.gibo shop.madi
printf 'latte\n' | "$madi" -l "$lib" record shop.madi >out 2>err || fail 'second recording'
[ -f shop-2.gibo ] || fail 'second recording: wrote over the first'

printf 'numbers\nrandom\nobjects\nmaps\ntwo words\nrandom\nfail\nrandom\n' | "$madi" -l "$lib" record values.madi >live 2>err
[ $? = 1 ] || fail 'record an error: exit status'
check 'replay an error' 0 replay values.gibo
cmp -s live out || fail 'replay an error: printed something else'

# Files and names from when the language was called Link. The recordings of Linux above are from then too
cp shop.madi cafe.lk
printf 'latte\n' | "$madi" -l "$lib" record cafe.lk >live 2>err || fail 'record a .lk file'
# From when the name of a function called it whatever its type was, also in a module and an isolate
check 'replay other names' 0 replay names.gibo
has 'the same as recorded' err

check 'replay a .lk file' 0 replay cafe.gibo cafe.lk
cmp -s live out || fail 'replay a .lk file: printed something else'
mkdir -p old/Both
echo 'Global.Older := { | "older" }' >older.lk && mv older.lk old/Older.lk
echo 'Global.Both := { | "both" }' >old/Both/one.lk
echo 'writeLine(Older(), " ", Both(), " ", Link.parse("1 + 2").in(Core), " ", { x | x }.is?(LinkFunction), " ", Mirror.of({ x | x }).type_name)' >names.madi
"$madi" -l old -l "$lib" names.madi >out 2>err || fail 'old names'
name='old names'
has 'older both 3 True MadiFunction' out

# Changed code
sed 's/latte := 5/latte := 9/' shop.madi >dear.madi
check 'new price' 0 replay shop-linux.gibo dear.madi
sed 's/\$5$/$9/; s/\$10$/$18/; s/now \$7/now $15/' "$here/shop-linux.out" | cmp -s - out || fail 'new price: totals'
sed "s/on('latte')/on('flat white')/" shop.madi >renamed.madi
check 'renamed click' 1 replay shop-linux.gibo renamed.madi
has "Replay stopped at click 1 of 3: 'latte'" err
has "renamed.madi has no on('latte'). It has: 'flat white', 'luck'" err
sed "s/raise('failed on purpose')/write('fixed')/" values.madi >fixed.madi
check 'fixed error' 0 replay values.gibo fixed.madi
has fixed out

# What each variable was, for a program and for a step of a recording
printf 'sum := 0\n[4, 5].each { n | sum += n }\nwriteLine(args.first, sum)\n' >sum.madi
check 'show a program' 0 show sum.madi x
[ "$(head -1 out)" = x9 ] || fail 'show a program: what it prints'
has 'sum = 4 | 9' out
printf 'x := 3\nraise("mine")\n' >mine.madi
check 'show an error' 1 show mine.madi
has 'x = 3' out
has 'Error: mine (line 2)' out
check 'show the steps' 0 show shop-linux.gibo
has '3  click luck' out
check 'show a step' 0 show shop-linux.gibo 2
has 'cart = [5] → [5, 5]' out
check 'show a step with other code' 0 show shop-linux.gibo 2 dear.madi
has 'cart = [9] → [9, 9]' out
check 'show a step that is not there' 1 show shop-linux.gibo 9
has 'There are 3 steps, so there is no step 9' err
printf "n := 0\nnever('two') { n > 1 }\non('up') { n += 1 }\n" >up.madi
printf 'up\nup\n' | "$madi" -l "$lib" record up.madi >live 2>err || fail 'record a refused click'
check 'show the refused click' 0 show up.gibo
has '2  click up  # Refused: two' out
check 'show inside the refused click' 0 show up.gibo 2
has 'n = 1 → 2' out
has 'Broken rule: two' out
name='show for an editor'
echo 'x := (' >broken.madi
"$madi" -l "$lib" show --editor shop-linux.gibo 2 <dear.madi >out 2>err || fail "$name"
has 'cart = [9] → [9, 9]' out
has '"steps":["the start"' out
has '"step":2' out
"$madi" -l "$lib" show --editor shop-linux.gibo <dear.madi >out 2>err || fail "$name: last step"
has '"step":3' out
"$madi" -l "$lib" show --editor shop-linux.gibo 2 <broken.madi >out 2>err || fail "$name: broken code"
has '"problem":"Step 2 never happened' out
check 'follow a variable' 0 show up.gibo n
has '1  click up   n = 0 → 1' out
has '2  click up     # Refused: two' out
check 'follow a variable that is not there' 1 show up.gibo m
has 'up.madi has no variable m. It has: n' err

# With saved states after every step it says the same, and a broken one doesn't matter
check 'follow without saved states' 0 show shop-linux.gibo cart
mv out without
export MADI_STATES=0
check 'follow and save states' 0 show shop-linux.gibo cart
cmp -s out without || fail 'follow and save states: something else'
check 'follow with saved states' 0 show shop-linux.gibo cart
cmp -s out without || fail 'follow with saved states: something else'
[ -n "$(find cache/madi/states -name '*.2')" ] || fail 'save states'
find cache/madi/states -name '*.[0-9]' | while read -r f; do echo broken >"$f"; done
check 'follow with broken states' 0 show shop-linux.gibo cart
cmp -s out without || fail 'follow with broken states: something else'

# Also for changed code from a step on, with modules
mkdir -p modules-states/shop
cat >modules-states/shop/teas.madi <<EOF
Tea := type { name : String; parent : String }
all : List(Tea) = []
add := { name | all.push!(Tea { name = name; parent = 'tea' }); Nil }
EOF
printf "shop := use('shop')\non('add') { shop.add('chai'); writeLine(shop.all.size) }\n" >modules-states/main.madi
printf 'add\nadd\nadd\nadd\n' | (cd modules-states && "$madi" -l "$lib" record main.madi) >/dev/null 2>err || fail 'record with modules'
sed "s/'chai'/'mint'/" modules-states/main.madi >modules-states/new.madi
check 'from a step and save states' 0 show modules-states/main.gibo shop.all modules-states/new.madi --from 3 --last
mv out without
[ "$(grep -c mint without)" = 2 ] || fail 'from a step: the last value'
[ -n "$(find cache/madi/states -name '*-*-*-*.4')" ] || fail 'save states after a step'
check 'from a step with saved states' 0 show modules-states/main.gibo shop.all modules-states/new.madi --from 3 --last
cmp -s out without || fail 'from a step with saved states: something else'
grep -q 'Cannot go on' err && fail 'from a step with saved states: does not go on from it'
unset MADI_STATES

# Only from a step on, and the last value
check 'the last value' 0 show shop-linux.gibo cart --last
printf '5\n5\n' >want
cmp -s out want || fail 'the last value: something else'
check 'the last value without a name' 1 show shop-linux.gibo --last
has '--last needs the name of a variable' err
check 'two files' 1 show shop-linux.gibo shop.madi shop.madi
has 'shop.madi is a file, and not a step or a variable' err
check 'from a step' 0 replay shop-linux.gibo dear.madi --from 2
has '[latte]' err
has 'Replayed steps 2 to 3 with changed code' err
[ "$(wc -l <out)" -eq 2 ] || fail 'from a step: what it prints'
check 'from a step that is not there' 1 replay shop-linux.gibo dear.madi --from 9
has 'There are 3 steps, so nothing starts from step 9' err
check 'from a step without that on' 1 replay shop-linux.gibo renamed.madi --from 2
has "Replay stopped at click 2 of 3: 'latte'" err
has "renamed.madi has no on('latte')" err
check 'show from a step' 1 show shop-linux.gibo cart --from 2
has '--from needs the changed program' err
{ cat dear.madi; echo "never('too much') { total > 13 }"; } >limit.madi
check 'from a step with another rule' 0 replay shop-linux.gibo limit.madi --from 2
has 'Broken rule: too much' err
has "A rule broke, first at click 2 of 3: 'latte': too much" err
check 'stop at it' 1 replay shop-linux.gibo limit.madi --from 2 --rules stop
has "Broken rule at click 2 of 3: 'latte': too much" err
check 'only the last step' 0 replay shop-linux.gibo dear.madi --from 3
has 'Replayed step 3 with changed code' err
check 'show nothing' 1 show
has 'Usage: madi show' err
check 'show a folder' 1 show .
has 'madi show takes a file, and not a folder' err
echo 'gibo 20' >odd.gibo
check 'show something else' 1 show odd.gibo
has 'odd.gibo: The recording is not complete' err
check 'show too much' 1 show shop-linux.gibo 2 shop.madi shop.madi
has 'Usage: madi show [--last]' err
check 'show a word to an editor' 1 show --editor shop-linux.gibo two
has 'Usage: madi show --editor recording.gibo' err

# What the program gets of the web. A wrong option stops it before anything runs
printf '# Keys\nSHOP_KEY="a b c d"\nTINY=abc\n' >keys.env
echo 'SHOP_KEY' >odd.env
cp shop.madi no_web.madi
while IFS='|' read -r options message; do
    # shellcheck disable=SC2086
    check "record with $options" 1 record no_web.madi $options
    has "$message" err
done <<'END'
--secret KEY|--secret needs a --web to go to
--web a.example --web b.example --secret KEY|Say which site KEY is for, such as --secret KEY@example.com
--web a.example --secret KEY@b.example|KEY is for https://b.example, which has no --web
--web a.example --secret K-Y|Cannot use 'K-Y' as the name of a secret
--web a.example --secret MADI_NO_KEY|There is no value for MADI_NO_KEY. Set it in the environment, or in a file for --secrets
--web a.example --secret TINY --secrets keys.env|TINY is too short to hide it well. It needs at least 6 characters
--web a.example --secret SHOP_KEY --secrets odd.env|Line 1 of odd.env is not like NAME=value
END
ls | grep -q '^no_web.*gibo$' && fail 'a wrong option still made a recording'

# The file changes while it's recorded. One that doesn't work isn't used
cp shop.madi edit.madi
{ echo latte; wait_for 1 click edit.gibo; sed 's/latte := 5/latte := 9/' shop.madi >edit.madi; echo latte; wait_for 2 click edit.gibo; echo 'zork(' >edit.madi; echo latte; } |
    "$madi" -l "$lib" record edit.madi >live 2>err || fail 'record an edit'
name='record an edit'
has 'Going on with the changed edit.madi' err
has 'Going on with the old code' err
[ "$(grep -c '^code' edit.gibo)" = 2 ] || fail 'record an edit: steps'
check 'replay an edit' 0 replay edit.gibo
cmp -s live out || fail 'replay an edit: printed something else'
has '$23' out

# Many editors empty a file before they write it
cp shop.madi half.madi
{ echo latte; wait_for 1 click half.gibo; : >half.madi; echo latte; } | "$madi" -l "$lib" record half.madi >live 2>err || fail 'record while an editor saves'
name='record while an editor saves'
has '$10' live
[ "$(grep -c '^code' half.gibo)" = 1 ] || fail "$name: steps"

# The same without a recording
printf "stock := 1\non('buy') { stock -= 1; writeLine(stock) }\nnever('sold out') { stock < 0 }\non('oops') { Nil.foo }\n" >sell.madi
printf 'buy\nbuy\n' | "$madi" -l "$lib" run sell.madi >out 2>err || fail 'run'
name='run'
[ "$(cat out)" = 0 ] || fail "$name: $(cat out)"
[ "$(cat err)" = 'Refused buy. Broken rule: sold out' ] || fail "$name: $(cat err)"
printf 'oops\n' | "$madi" -l "$lib" run sell.madi >out 2>err && fail 'run with an error'
printf 'buy\nbuy\n' | "$madi" -l "$lib" run --rules stop sell.madi >out 2>err && fail 'run until a rule breaks'
[ -e sell.gibo ] && fail 'run: saved something'
printf "report := { name | on(name) { writeLine('hi') } }\nreport('a')\n" >inside.madi
echo a | "$madi" -l "$lib" run inside.madi >out 2>&1 || fail 'run with on in a function'
[ "$(cat out)" = hi ] || fail "run with on in a function: $(cat out)"
echo 'writeLine(args.at(0), Environment.at("HOME").nil?)' >once.madi
check 'run a program without steps' 0 run once.madi tea
has 'teaFalse' out
check 'run a missing file' 1 run missing.madi
has 'Cannot find missing.madi' err
check 'run nothing' 1 run
has 'Usage: madi run' err

# Many refused clicks, which are undone without doing everything before them again
printf "stock := 3\nseen := []\non('buy') { stock -= 1; seen.push!(stock) }\non('add') { stock += 1; seen.push!('add') }\nalways('stock stays at 0 or more') { stock >= 0 }\non('show') { writeLine(stock, ' ', seen.size) }\n" >many.madi
{ i=0; while [ $i -lt 1500 ]; do echo buy; i=$((i + 1)); done; printf 'add\nbuy\nbuy\nshow\n'; } >clicks
"$madi" -l "$lib" record many.madi <clicks >live 2>err || fail 'refuse many clicks'
name='refuse many clicks'
[ "$(cat live)" = '0 5' ] || fail "$name: $(cat live)"
[ "$(grep -c 'Refused buy. Broken rule: stock stays at 0 or more' err)" = 1498 ] || fail "$name: how many"
check 'replay many refused clicks' 0 replay many.gibo
[ "$(cat out)" = '0 5' ] || fail "$name: $(cat out)"

# A replay undoes a refused click too, and the timers before it have printed already
printf "n := 0\nevery(0.1) { writeLine('tick') }\non('up') { n += 1 }\nalways('two') { n < 2 }\n" >beats.madi
{ echo up; sleep 0.3; echo up; sleep 0.3; echo up; } | "$madi" -l "$lib" record beats.madi >live 2>err || fail 'refuse between timers'
name='refuse between timers'
has 'Refused up. Broken rule: two' err
check 'replay timers and refused clicks' 0 replay beats.gibo
cmp -s live out || fail "$name: printed something else"

# Clicks that wait for something in the middle, also when one is refused meanwhile
cat >kettle.madi <<'EOF'
cups := 0
hot := 0
boil := { n | sleep(0.2); hot += n; n }
on('tea') { a := ~boil(1); b := ~boil(2); cups += 1; writeLine('tea ', a + b, ' ', cups, ' ', hot) }
on('flood') { ~boil(100); cups += 10 }
always('few cups') { cups < 5 }
EOF
{ echo tea; echo flood; echo tea; sleep 0.5; echo tea; wait_for 4 click kettle.gibo; sleep 0.5; } | "$madi" -l "$lib" record kettle.madi >live 2>err || fail 'record waiting'
name='record waiting'
has 'Refused flood. Broken rule: few cups' err
has 'tea 3 3 9' live
check 'replay waiting' 0 replay kettle.gibo
cmp -s live out || fail 'replay waiting: printed something else'

# Only the last part of a long session. With refused clicks, timers, other code and clicks that wait
cat >long.madi <<'EOF'
stock := 3
ticks := 0
sizes := Map.new
every(0.05) { ticks += 1 }
on('buy') { stock -= 1; writeLine('stock ', stock, ' ', ticks, ' ', random(1000)) }
on('fill') { stock += 2; sizes.set!(stock, now); writeLine('filled ', sizes) }
on('slow') { sleep(0.5); writeLine('slow ', stock) }
on('back') { past }
always('some left') { stock >= 0 }
EOF
cp long.madi first.madi
rm -f live
{
    # A slow start would put the clicks closer together
    echo buy
    tries=0
    until grep -q stock live 2>/dev/null || [ $tries = 100 ]; do tries=$((tries + 1)); sleep 0.1; done
    for click in buy buy buy fill slow buy; do echo $click; sleep 0.06; done
    sleep 0.6
    sed 's/filled/more/' first.madi >long.madi
    for click in fill buy buy buy buy fill buy; do echo $click; sleep 0.06; done
} | "$madi" -l "$lib" record --last 0.002 long.madi >live 2>err || fail 'record the last part'
name='record the last part'
has 'Refused buy. Broken rule: some left' err
has 'Keeping more than the last minutes for now. Cannot save while something waits' err
has 'gibo 20' long.gibo
has 'last 0.002' long.gibo
[ -f long.gibo.new ] && fail "$name: left a file"
steps=$(grep -c '^click' long.gibo)

# A slow computer has more time between two clicks than it keeps, and then only the last one is left
[ "$steps" -ge 1 ] && [ "$steps" -le 8 ] || fail "$name: has $steps steps"
check 'replay the last part' 0 replay long.gibo
has 'the same as recorded' err
lines=$(wc -l <out)
[ "$lines" -ge 1 ] || fail "$name: printed too little"
tail -n "$lines" live | cmp -s - out || fail "$name: printed something else"
sed 's/more/much more/' long.madi >longer.madi
check 'replay the last part with other code' 0 replay long.gibo longer.madi
tail -n "$lines" live | sed 's/more/much more/' | cmp -s - out || fail "$name: printed something else"
check 'show the last part' 0 show long.gibo 1
has 'stock = ' out
check 'try on the last part' 1 try long.gibo
has 'This recording only has the last minutes' err
printf 'buy\nback\n' | "$madi" -l "$lib" record --last 5 long.madi >live 2>err
name='past in the last part'
has 'past needs everything since the start' err
check 'replay past in the last part' 0 replay long-2.gibo
cmp -s live out || fail "$name: printed something else"
printf "ok? := True\non('look') { writeLine('looked') }\non('bad') { ok? = False }\nalways('ok') { ok? }\n" >fine.madi
rm -f live
{
    echo look
    tries=0
    until grep -q looked live 2>/dev/null || [ $tries = 100 ]; do tries=$((tries + 1)); sleep 0.1; done
    # The part before the last click has another one in it
    for click in 1 2 3; do sleep 0.7; echo look; done
    echo bad
} | "$madi" -l "$lib" record --rules mark --last 0.01 fine.madi >live 2>/dev/null
grep -q '^state$' fine.gibo || fail 'keep the last part of a session with a mistake'
check 'shorten the last part' 0 shorten fine.gibo
printf 'Broken rule: ok\n    click bad\n  madi replay fine-short.gibo\n\n' | cmp -s - out || fail "$name: something else"
check 'replay what is left of the last part' 0 replay fine-short.gibo
check 'last without a length' 1 record --last 0 long.madi
has "'0' is not a Number with more than 0" err

# Actions are typed as their name and JSON
cat >notes.madi <<'EOF'
Note := action { text : String; size : Integer = 1 }
total := 0
on(Note) { n | total += n.size; writeLine(n.text, ' ', total) }
EOF
printf 'Note {"text": "tea", "size": 4}\nNote {"size": 4}\nNote {"text": "pie"}\nWord {"text": "x"}\n' | "$madi" -l "$lib" record notes.madi >live 2>err || fail 'record an action'
name='record an action'
has 'pie 5' live
has 'Note needs text' err
has "notes.madi has no on('Word" err
has ' Note {"text": "tea", "size": 4}' notes.gibo
check 'replay an action' 0 replay notes.gibo
cmp -s live out || fail 'replay an action: printed something else'

# Older actions follow the rules of the new code, and the file stays as it was
cp notes.gibo before.gibo
cat >notes2.madi <<'EOF'
Memo := action { words : String; size : Integer = 1 }
total := 0
formerly('Note') { old | old.words := old.text; Memo }
on(Memo) { n | total += n.size; writeLine(n.words, ' ', total) }
EOF
check 'carry an action over' 0 replay notes.gibo notes2.madi
cmp -s live out || fail 'carry an action over: printed something else'
cmp -s before.gibo notes.gibo || fail 'carry an action over: changed the recording'

# A click that breaks a rule is refused, and things are as they were. A replay
# does the same, and lets it through if the rule is fine with the new code
cat >rules.madi <<'EOF'
stock := 1
on('buy') { stock -= 1; writeLine('left ', stock) }
on('look') { write('see ', stock, ' '); [1].do { write(._id) }; writeLine(' ', random(1000000)) }
on('fill') { stock += 5 }
always('stock stays at 0 or more') { stock >= 0 }
eventually('sold out') { stock == 0 }
eventually('full') { stock > 9 }
EOF
printf 'buy\nbuy\nlook\nfill\nbuy\n' >clicks
"$madi" -l "$lib" record rules.madi <clicks >live 2>err || fail 'refuse a click'
name='refuse a click'
has 'Refused buy. Broken rule: stock stays at 0 or more' err
has 'Did not happen: full' err
grep -q 'Did not happen: sold out' err && fail "$name: it happened"
grep -q 'left -1' live && fail "$name: printed what did not happen"
has 'see 0 ' live
has 'left 4' live
[ "$(grep -A1 'buy$' rules.gibo | grep -c '^refused stock stays at 0 or more$')" = 1 ] || fail "$name: not in the recording"
check 'replay a refused click' 0 replay rules.gibo
cmp -s live out || fail "$name: printed something else"
has 'the same as recorded' err
sed 's/stock := 1/stock := 2/' rules.madi >more.madi
check 'let a refused click through' 0 replay rules.gibo more.madi
grep -q Refused err && fail "$name: refused"
has 'left 1' out
sed 's/^refused.*/refused something/; s/stock >= 0/stock > -9/' rules.gibo >edited.gibo
check 'refused for no reason' 1 replay edited.gibo
has 'and is not anymore' err

# It can also go on, or stop
"$madi" -l "$lib" record --rules mark rules.madi <clicks >live 2>err || fail 'mark a click'
name='mark a click'
has 'Broken rule: stock stays at 0 or more' err
has 'left -1' live
check 'replay a broken rule' 0 replay rules-2.gibo
cmp -s live out || fail "$name: printed something else"
has "A rule broke, first at click 2 of 5: 'buy': stock stays at 0 or more" err
check 'stop at a broken rule' 1 replay --rules stop rules-2.gibo
has "Broken rule at click 2 of 5: 'buy': stock stays at 0 or more" err
grep -q see out && fail "$name: went on"
check 'stop without a broken rule' 0 replay --rules mark rules.gibo
check 'stop when something did not happen' 1 replay --rules stop rules.gibo
has 'Did not happen: full' err
"$madi" -l "$lib" record --rules stop rules.madi <clicks >live 2>err && fail 'stop while recording: exit status'
check 'another word for --rules' 1 replay --rules maybe rules.gibo
has "--rules: 'maybe' is not one of 'mark', 'stop'" err
check 'a replay that refuses' 1 replay --rules refuse rules.gibo

# Neither can the start break one, or code that takes over
echo 'always("bad") { False }' >bad-start.madi
check 'a start that breaks a rule' 1 record bad-start.madi
has 'The start already breaks a rule: bad' err
check 'a replay of a start that breaks a rule' 0 replay bad-start.gibo
sed '/eventually/d' rules.madi >over.madi
{ echo buy; wait_for 1 click over.gibo; echo "always('plenty') { stock > 3 }" >>over.madi; echo look; } | "$madi" -l "$lib" record over.madi >live 2>err || fail 'code that breaks a rule'
name='code that breaks a rule'
has 'it breaks a rule: plenty' err
grep -q '^code [0-9]' over.gibo && fail "$name: it is in the recording"
check 'replay without that code' 0 replay over.gibo
cmp -s live out || fail "$name: printed something else"

# Timers before a refused click still count
cat >ticks.madi <<'EOF'
x := 0
every(0.2) { x += 1; writeLine('tick ', x) }
on('a') { x += 100; writeLine('done') }
on('b') { writeLine('x ', x) }
always('small') { x < 100 }
EOF
{ wait_for 1 start ticks.gibo; sleep 1; echo a; echo b; } | "$madi" -l "$lib" record ticks.madi >live 2>err || fail 'timers before a refused click'
name='timers before a refused click'
[ "$(grep -c 'tick 1$' live)" = 1 ] || fail "$name: printed twice, or not at all"
grep -q 'done\|x 1..' live && fail "$name: not refused"
check 'replay timers before a refused click' 0 replay ticks.gibo
cmp -s live out || fail "$name: printed something else"

# Random clicks. What breaks a rule is a recording like any other
cat >sale.madi <<'EOF'
Rate := type { euro : Integer }
stock := 2
on('buy') { stock -= 1; writeLine('left ', stock) }
on('look') { r := fetch(Request { url = 'https://example.com/rate'; expects = Rate }); writeLine(r.body) }
always('stock stays at 0 or more') { stock >= 0 }
double := { n | n * 2 }
always('double is even') { n : Integer | double(n) % 2 == 0 }
EOF
check 'try a program' 1 try --seed 3 --count 40 sale.madi
printf 'Broken rule: stock stays at 0 or more\n    click buy\n    click buy\n    click buy\n  madi replay sale.gibo\n\n' | cmp -s - out || fail "$name: something else"
has 'Found 1 way to break it, with 40 tries and --seed 3' err
check 'replay what was tried' 1 replay --rules stop sale.gibo
has "Broken rule at click 3 of 3: 'buy': stock stays at 0 or more" err
check 'the same as recorded' 0 replay sale.gibo
has 'the same as recorded' err
sed 's/stock -= 1/stock = (stock - 1).max(0)/' sale.madi >fair.madi
check 'replay it fixed' 0 replay --rules stop sale.gibo fair.madi
check 'try it again' 1 try --seed 3 --count 40 sale.madi
[ -f sale-2.gibo ] && fail "$name: saved the same thing twice"
check 'try it fixed' 0 try --seed 3 --count 40 fair.madi
has 'Nothing broke' err
check 'try what is refused' 0 try --rules refuse --seed 3 --count 40 sale.madi
printf "half := { n | n // 2 }\nalways('less') { n : Integer | half(n) < n }\n" >half.madi

# A long session where a click breaks a rule, and what's left of it
cat >till.madi <<'EOF'
total := 0
on('tea') { total += 4 }
on('coupon') { total -= 5 }
on('say') { text | writeLine(text) }
always('nobody gets money') { total >= 0 }
EOF
{ printf 'gibo 20\nprogram till.madi\nseed 5\ncode\n'; sed 's/^/    /' till.madi; } >till.gibo
printf 'start 1\nclick 2 say=hi\n> hi\nclick 3 tea\nclick 4 coupon\nclick 5 say=bye\n> bye\nclick 6 tea\nend 7\n' >>till.gibo
check 'shorten a recording' 0 shorten till.gibo
printf 'Broken rule: nobody gets money\n    click coupon\n  madi replay till-short.gibo\n\n' | cmp -s - out || fail "$name: something else"
has '1 of 5 steps is left' err
check 'replay the short one' 1 replay --rules stop till-short.gibo
has "Broken rule at click 1 of 1: 'coupon': nobody gets money" err
check 'shorten it again' 0 shorten till-short.gibo
has 'It needs all of its steps' err
[ -f till-short-short.gibo ] && fail "$name: saved the same thing twice"
sed 's/total -= 5/total = (total - 5).max(0)/' till.madi >fair_till.madi
check 'shorten it fixed' 1 shorten till.gibo fair_till.madi
has 'Nothing goes wrong' err
check 'shorten at a step where nothing is wrong' 1 shorten --step 2 till.gibo
check 'shorten a missing file' 1 shorten missing.gibo
check 'try values' 1 try --seed 3 half.madi
printf 'Broken rule: less\n    n = 0\n\n' | cmp -s - out || fail "$name: something else"
# Recordings next to a program say what replies and clicks are like. The program writes both backwards, so
# that nothing in its code gives them away
cat >rates.madi <<'EOF'
rate := 1
on('ask') { r := fetch('https://example.com/rate'); if(r.body == '0=etar'.reverse) { rate = 0 } }
on('say') { text | if(text == 'ahcom'.reverse) { rate = 90 } }
never('rate of 0') { rate == 0 }
never('rate of 90') { rate == 90 }
EOF
{ printf 'gibo 20\nprogram rates.madi\nseed 5\ncode\n'; sed 's/^/    /' rates.madi; } >monday.gibo
printf 'start 1\nclick 2 ask\nask 1 GET https://example.com/rate\nreply 3 1 200\n    content-type: text/plain\n    \n    rate=0\nclick 4 say=mocha\nend 7\n' >>monday.gibo
check 'try without the recording' 0 try --seed 1 --count 100 rates.madi
for tried in 'rates.madi monday.gibo' monday.gibo; do
    check "try $tried" 1 try --seed 1 --count 100 $tried
    has 'click say=mocha' out
    has "reply 1 to GET https://example.com/rate: 200 'rate=0'" out
    has 'Found 2 ways to break it' err
done
echo no >other.gibo
check 'try with something else as a recording' 1 try rates.madi other.gibo
has 'other.gibo: This is not a recording' err
printf 'x := 5\n' >nothing.madi
check 'try a program without anything to try' 1 try nothing.madi
has 'has nothing to try' err
printf 'grown := { n | loop { n = n * 10 } }\non("grow") { grown(1) }\n' >grow.madi
check 'try numbers that get too big' 1 try --seed 1 --count 20 grow.madi
has 'Numbers can be very big here' err

# Others that come in while a call waits, for a program with another file
mkdir -p stall
cat >stall/till.madi <<'EOF'
cheap := 1
price := { | cheap > 0 ? 5 ! 10 }
sell := { paid | if(paid == 5) { cheap -= 1 } }
EOF
cat >stall/main.madi <<'EOF'
till := use('till')
on('buy') {
    paid := till.price
    sleep(5.s)
    till.sell(paid)
    writeLine('paid ', paid)
}
on('never') { text | writeLine(text) }
EOF
echo buy | "$madi" -l "$lib" record stall/main.madi >/dev/null 2>&1 || fail 'record the stall'
check 'try overlaps' 1 try --overlaps stall/main.madi stall/main.gibo
cat >wanted <<'EOF'
till.madi:3: This was decided by cheap at till.madi:2, and another call changed that while it waited
    Meanwhile: click buy
  madi replay stall/main-overlap.gibo

EOF
cmp -s wanted out || fail "$name: something else"
has '1 place decides by something, waits, and then changes it: 1 went wrong' err
check 'replay what overlaps' 0 replay stall/main-overlap.gibo
has 'the same as recorded' err
sed 's/paid == 5/paid == 5 \&\& cheap > 0/' stall/till.madi >till && mv till stall/till.madi
check 'try overlaps again' 0 try --overlaps stall/main.madi stall/main-overlap.gibo
printf "on('wave') { writeLine('hi') }\n" >wave.madi
check 'try overlaps without a recording' 1 try --overlaps wave.madi
has 'needs a recording to start from' err
check 'try a missing file' 1 try missing.madi
has 'Cannot find missing.madi' err
check 'try nothing' 1 try
has Usage: err

# A click is saved before it runs, even if Madi is killed during it
printf 'hang\n' | "$madi" -l "$lib" record endless.madi >out 2>err &
pid=$!
tries=0
until grep -q '^click .* hang$' endless.gibo 2>/dev/null; do
    tries=$((tries + 1))
    [ $tries -lt 100 ] || fail 'killed: click was not saved'
    sleep 0.1
done
kill -9 $pid
wait $pid 2>/dev/null
sed 's/while(True) { 1 }/1/' endless.madi >ends.madi
check 'killed' 0 replay endless.gibo ends.madi
has before out

# Bad input
sed 's/\$10$/$11/' shop-linux.gibo >edited.gibo
check edited 1 replay edited.gibo
has "Replay stopped at click 2 of 3: 'latte'" err
check 'not a recording' 1 replay shop.madi
check missing 1 replay missing.gibo
check 'no arguments' 1 replay
has Usage: err
check 'no program' 1 record
has Usage: err

# Mistakes in a program that never runs
printf 'total := 5\nwriteLine("ran")\nwriteLine(totl)\n' >typo.madi
check 'check a mistake' 1 check shop.madi typo.madi
has 'typo.madi:3: Unknown word totl. Did you mean total?' out
has '1 mistake' err
grep -q ran out && fail 'check a mistake: ran the program'
printf "Add := action { size : Integer }\nother := type { .count := 1 }\non(Add) { a | writeLine(a.count, other.count) }\non(Add) { a | writeLine(a.size) }\n" >add.madi
check 'check what an action does' 1 check add.madi
has 'add.madi:3: Add has no count. Did you mean size?' out
has '1 mistake' err
printf "n := 0\non('a') { n -= 1 }\n" >bare.madi
printf "n := 0\nloop { line := readLine; if(line.nil?) { break }; n += 1 }\n" >lines.madi
printf "on('a') { writeLine(1) }\n" >steps.madi
printf "n := 0\nnever('low') { n < 0 }\n" >fair.madi
check 'suggest rules' 0 check bare.madi
has "such as never('n below 0') { n < 0 }" out
check 'suggest actions' 0 check lines.madi
has 'lines.madi reads its input in a loop' out
check 'suggest nothing' 0 check steps.madi fair.madi
[ "$(cat out)" = 'No mistakes found in 2 files' ] || fail "suggest nothing: $(cat out)"
check 'check without mistakes' 0 check shop.madi values.madi endless.madi shop.gibo
has 'No mistakes found in 4 files' out
echo 'on("tea") { serve("tea") }' >tea.madi
echo 'language := { host | serve := { name | host.write(name) }; SCOPE }' >words.madi
check 'check other words' 1 check tea.madi
check 'check with words' 0 check --words words.madi tea.madi
echo 'serve := { name | name }' >serve.madi
check 'check with a file' 0 check --with serve.madi tea.madi

# This also finds a wrong name between its parts
for part in check replay past try css; do
    check "check $part" 0 check "$lib/$part"
done
check 'check a missing file' 1 check missing.madi
has 'Cannot find missing.madi' err
check 'check nothing' 1 check
has Usage: err
# Errors that nothing rescues say where they happened and what led there, and end the program
is() {
    printf -- "$1" | cmp -s - err || fail "$name: not the right report"
}

printf 'writeLine("before")\nf := { n |\n    n.zork\n}\ng := { x, y | f(x) }\ng(3, "a")\nwriteLine("after")\n' >error.madi
check 'an error' 1 error.madi
is "error.madi:3: Error: Cannot find slot named zork\n    @ error.madi 5: f(3)\n    @ error.madi 6: g(3, 'a')\n"
echo before | cmp -s - out || fail 'an error: went on'
echo 'raise("oh no")' >raise.madi
check 'a raised error' 1 raise.madi
is "raise.madi:1: Error: oh no\n    @ raise.madi 1: raise('oh no')\n"

# Showing two records that have each other would go on forever
printf '%s\n' "T := type { name : String; up : Object? }" "a := T { name = 'a' }" "a.up = T { name = 'b'; up = a }" \
    'f := { x, y | raise("no") }' 'f(Map.new([[1, []]]), a)' >each_other.madi
check 'records that have each other' 1 each_other.madi
is "each_other.madi:4: Error: no\n    @ each_other.madi 4: raise('no')\n    @ each_other.madi 5: f(Map.new([[1, []]]), T { name = 'a'; up = T { name = 'b'; up = T { name = 'a'...)\n"
echo 'use("raise")' >other.madi
check 'an error in another file' 1 other.madi
is "raise.madi:1: Error: oh no\n    @ raise.madi 1: raise('oh no')\n    @ other.madi 1: use('raise')\n"

# What files ask for
printf '# Sells tea\nneeds(File, now, Web)\nage := { | now }\nopen := { | Directory.new(File) }\n' >needy.madi
printf 'needs(now)\nneedy := use("needy") { Web = Nil }\nuse("more")\n' >middle.madi
echo 'home := { | Environment.at("HOME") }' >more.madi
printf 'now := "text"\nmiddle := use("middle") { now = 5; Wbe = 6 }\nwriteLine(now ++ "a", middle.zork)\n' >top.madi
check 'check what files need' 1 check top.madi
has 'needy.madi:4: needy.madi uses Directory without asking for it. Start it with needs(File, now, Directory)' out
has 'needy.madi:2: needs asks for Web, which nothing here uses' out
has 'middle.madi:2: needy needs Web, so it cannot be Nil' out
has 'middle.madi:2: middle.madi uses File without asking for it. Start it with needs(now, File)' out
has 'more.madi:1: more.madi uses Environment without asking for it. Start it with needs(Environment)' out
has "top.madi:2: middle doesn't ask for Wbe" out
has 'top.madi:3: middle has no zork' out
[ "$(wc -l <out)" -eq 7 ] || fail 'check what files need: something else'
check 'a file without the line is a program' 0 check more.madi
printf 'needs(File)\nf := { path | File.new(path).path }\n' >fine.madi
printf 'needs(File, random)\ng := { path | use(path).f }\n' >unsure.madi
check 'files that ask for the right things' 0 check fine.madi unsure.madi

# A folder is a program or a module
mkdir -p store/tax store/_cellar
printf 'writeLine(price(2), args)\n_cellar := use("_cellar")\n' >store/main.madi
printf 'tax := use("tax")\n_most := 5\nprice := { n | n + tax.rate }\n' >store/price.madi
echo 'rate := 1' >store/tax/rate.madi
echo 'raise("cold")' >store/_cellar/door.madi
check 'a folder' 1 store/ a b
has '3a b' out
is "store/_cellar/door.madi:1: Error: cold\n    @ store/_cellar/door.madi 1: raise('cold')\n    @ store/main.madi 2: use('_cellar')\n"
check 'a folder without main.madi' 1 store/tax
is 'Cannot run the folder store/tax, since it has no main.madi\n'
printf 'if(price(2) != 3 || _most != 5) { raise("wrong") }\nwriteLine("tested")\n' >store/price_test.madi
check 'a test' 0 store/price_test.madi
has tested out
echo 'writeLine(rate)' >store/tax/rate_test.madi
check 'a test of a module' 0 store/tax/rate_test.madi
has 1 out
echo 'x := 1' >store/Big-Tax.madi
printf 'use("store/_cellar")\nshop := use("store")\nwriteLine(shop._most, shop.nope, shop.price(1))\nuse("store/Big-Tax")\n' >customer.madi
check 'check a folder' 1 check store customer.madi
has 'store/Big-Tax.madi:1: A file is named like a variable, so Big-Tax would be big_tax' out
has 'customer.madi:1: _cellar is private to store' out
has 'customer.madi:3: _most is private to store' out
has 'customer.madi:3: store has no nope' out
has 'customer.madi:4: A file is named like a variable, so Big-Tax would be big_tax' out
[ "$(wc -l <out)" -eq 5 ] || fail 'check a folder: something else'

# One module of a program can be recorded, and another version tried on that
mkdir -p pantry pantry_new
printf 'needs(File)\nprice := { name | name == "tea" ? 4 ! 5 }\nold? := { path | File.new(path).exists? }\n' >pantry/price.madi
sed 's/4 !/4.5 !/' pantry/price.madi >pantry_new/price.madi
printf 'pantry := use("pantry")\nargs.each { a | writeLine(a, " ", pantry.price(a)) }\nwriteLine(pantry.old?("drinks.madi"))\n' >drinks.madi
check 'a program without recording' 0 drinks.madi tea cake tea
cp out live
check 'record a module' 0 record --module pantry drinks.madi tea cake tea
cmp -s live out || fail "$name: the program did something else"
has 'Saved pantry.gibo with 4 calls' err
grep -q 'Not all' err && fail "$name: not the same"
mv drinks.madi gone.madi
check 'compare a module with itself' 0 compare pantry.gibo
has 'All 4 calls give the same' err
sed 's/^machine .*/machine Abacus Wood/' pantry.gibo >moved.gibo
check 'compare a module from another machine' 0 compare moved.gibo
has 'Recorded on Abacus Wood, compared on ' err
check 'compare a new version' 1 compare pantry.gibo pantry_new/
printf "price('tea')  4  →  4.5  (2 times)\n" | cmp -s - out || fail "$name: something else"
has '2 of 4 calls differ' err
cp gone.madi drinks.madi
mkdir -p bar && sed 's/"pantry"/"..\/pantry"/' drinks.madi >bar/main.madi
check 'record a module of a folder' 0 record --module pantry/ bar/ tea
has 'Saved pantry-2.gibo with 2 calls' err
check 'replay a module' 1 replay pantry.gibo
has 'Use madi compare' err
check 'compare a whole program' 1 compare shop.gibo
has 'Which program should run on this?' err

# Many recordings of a whole program, enough for several processes
mkdir -p many/runs many/none
cat >many/teas.madi <<'END'
total := 0
on('tea') { text | total += text.toInteger * 3; writeLine(text, ' teas make $', total) }
on('rates') { writeLine('none') }
END
for n in 1 2 3 4 5 6; do
    (cd many && printf "tea=$n\nrates\n" | "$madi" -l "$lib" record --web http://localhost:9 teas.madi >/dev/null 2>&1) || fail "record many: $n"
done
mv many/*.gibo many/runs
check 'compare many with themselves' 0 compare many/runs many/teas.madi
printf '6 recordings with 12 steps\n      6 give the same\n' | cmp -s - out || fail "$name: something else"
sed 's/text.toInteger \* 3/text.toInteger * (text == "6" ? 2 ! 3)/' many/teas.madi >many/new.madi
check 'compare many with a new version' 1 compare many/runs many/new.madi
has '1. tea, in 1 recording (1 of 6 times)' out
has 'For example many/runs/teas-6.gibo, step 1: tea=6' out
has '6 teas make $18  →  6 teas make $12' out
sed 's/writeLine(.none.)/writeLine(fetch("http:\/\/localhost:9\/tea").body)/' many/teas.madi >many/new.madi
check 'compare with a new request' 1 compare many/runs many/new.madi
has '6 ask for something that is not in the recording' out
has 'rates asks for GET http://localhost:9/tea, in 6 recordings' out
echo 'x := (1' >many/new.madi
check 'compare with a mistake' 1 compare many/runs many/new.madi
has "many/new.madi can't be read: Cannot find ) to close group" err
check 'compare without recordings' 1 compare many/none many/teas.madi
has 'There is no recording in many/none' err
echo 'writeLine(1)' >alone.madi
check 'record a module that is not used' 1 record --module pantry alone.madi
has 'alone.madi never used pantry' err
[ -f pantry-3.gibo ] && fail "$name: left a recording"
check 'compare nothing' 1 compare
has Usage: err

check 'record a module without a program' 1 record --module pantry
has Usage: err
check 'record a module for no program' 1 record --module pantry missing.madi
has 'Cannot find missing.madi' err
check 'record a missing module' 1 record --module zork drinks.madi
has zork err
check 'compare with a missing module' 1 compare pantry.gibo zork
has zork err
check 'compare two versions at once' 1 compare pantry.gibo pantry pantry_new
has 'This needs recordings and one program or module, and got pantry and pantry_new' err
check 'compare two recordings of modules' 1 compare pantry.gibo pantry-2.gibo
has 'can only be compared one at a time' err
check 'compare without a recording' 1 compare drinks.madi
has 'There is no recording in drinks.madi' err
sed 's/^call 1 .*/call 1/' pantry.gibo >damaged.gibo
check 'compare a damaged recording' 1 compare damaged.gibo
has 'damaged.gibo: Cannot read line' err
printf 'needs(random)\nlucky := { | random(1000000) }\nkeep := { x | x }\n' >luck.madi
printf 'l := use("luck")\nthis := [1]\nl.lucky\nT := type { n : Integer }\nl.keep(T)\n' >lucky.madi
check 'record what cannot be compared' 0 record --module luck lucky.madi
has 'Not all of it can be compared, since the same module does something else with the recording:' err
check 'compare what cannot be made' 1 compare luck.gibo
has "1 call could not be made. The first is keep(type_of('T')): there is no type T" err
printf 'x := 1\nneeds_more(1)\n' >broken_pantry.madi
check 'compare with one that cannot start' 1 compare pantry.gibo broken_pantry.madi
has 'cannot start: Unknown word needs_more' err
printf 'each_one := { f | f("a"); 5 }\n' >pass.madi
printf 'each_one := { f | 5 }\n' >pass_new.madi
printf 'm := use("pass")\nm.each_one { a | m.each_one { b | 1 } }\n' >passes.madi
check 'record calls in calls' 0 record --module pass passes.madi
check 'compare without some of them' 1 compare pass.gibo pass_new.madi
has 'could not be made. The first is in a block that was not called' err

printf 'x := 1\ny := (1\n' >syntax.madi
check 'a syntax error' 1 syntax.madi
is 'syntax.madi:2: Error: Cannot find ) to close group\n'
check 'a missing file' 1 missing.madi
is 'Error: Cannot open file named missing.madi\n'
printf 'rescue { e | raise("again") }\nraise("first")\n' >again.madi
check 'an error while rescuing' 1 again.madi
has 'again.madi:1: Error: again' err
echo 'raise(Error.new)' >empty.madi
check 'an error without a message' 1 empty.madi
has 'Error: (unknown)' err
printf 'f := { n | n == 0 ? { raise("deep") }; f(n - 1) }\nf(100)\n' >deep.madi
check 'an error far inside' 1 deep.madi
has 'Error: deep' err
has '    and ' err
printf 'f := { text | raise("long") }\nf("%0500d")\n' 7 >long.madi
check 'a long argument' 1 long.madi
has '000...)' err
printf 'f := { rescue { e | writeLine("rescued ", e) }; raise("oh no") }\nf()\n' >rescued.madi
check 'a rescued error' 0 rescued.madi
has 'rescued oh no' out
[ -s err ] && fail 'a rescued error: printed a report'

# Without a report that works, there's a plain one
printf 'Global._rescue = { e | raise("bad report") }\nraise("first")\n' >bad.madi
check 'an error in the report' 1 bad.madi
has 'The report of this error failed' err
has '* text: first' out
has '* line: 2' out
"$madi" raise.madi >out 2>err && fail 'an error without the standard library: exit status'
name='an error without the standard library'
has '* text: oh no' out
has '* rsrc: raise.madi' out

# Both sides of a fork share what was waiting to be written
printf 'writeLine("once")\nVirtualMachine.fork { writeLine("child") }\nVirtualMachine.wait\nVirtualMachine.fork\nVirtualMachine.wait\n' >fork.madi
check fork 0 fork.madi
[ "$(grep -c once out)" = 1 ] || fail 'fork: printed twice'
[ "$(grep -c child out)" = 1 ] || fail 'fork: child'

# The comment above a function outlives the code that it was read from
cat >comment.madi <<'EOT'
x := 1
# Adds one to a number, which is what this function is for
add := { n | n + 1 }
GarbageCollector.collect!
i := 0
while(i < 300) { i += 1 }
Scope.sealed(SCOPE)
writeLine(Mirror.of(@add).get('doc'))
EOT
check comment 0 comment.madi
has 'Adds one to a number, which is what this function is for' out

# 4295 seconds used to end right away, since that's just over 32 bits of microseconds
printf 'VirtualMachine.sleep(0.01)\nSTDERR.write("slept")\nVirtualMachine.sleep(4295)\nSTDERR.write("woke")\n' >sleep.madi
name=sleep
"$madi" -l "$lib" sleep.madi >out 2>err &
pid=$!
tries=0
until grep -q slept err; do
    tries=$((tries + 1))
    [ $tries -lt 100 ] || fail 'sleep: never woke up'
    sleep 0.1
done
sleep 0.5
grep -q woke err && fail 'sleep: too short'
kill -9 $pid
wait $pid 2>/dev/null

# A program can say what it needs too, which loads that. Its own function with that name is something else
printf 'needs(File, Web, now)\nwriteLine(File.new("/").exists?, " ", now > 5)\n' >needs.madi
check needs 0 needs.madi
[ "$(cat out)" = 'True True' ] || fail needs
printf 'x := 1\nneeds(File)\n' >needs.madi
check 'needs after something else' 1 needs.madi
has 'needs.madi:2: Error: needs has to be the first thing in a file' err
printf 'needs := { a | writeLine("got ", a) }\nneeds(5)\n' >needs.madi
check 'a function named needs' 0 needs.madi
[ "$(cat out)" = 'got 5' ] || fail 'a function named needs'

# How a program ends, and what it gets
printf 'write("half")\nVirtualMachine.exit(3)\nwrite("more")\n' >exit.madi
check 'exit with a status' 3 exit.madi
echo 'write("half"); VirtualMachine.exit; write("more")' >exit.madi
check exit 0 exit.madi
[ "$(cat out)" = half ] || fail 'exit: went on'
echo 'writeLine(arguments.toCode)' >arguments.madi
check arguments 0 arguments.madi -l 'two words' ''
[ "$(cat out)" = "['-l', 'two words', '']" ] || fail arguments
check 'an unknown option' 1 -z exit.madi
has '-z is not a valid option' err
check 'no file' 1
has 'script file is required' err
for how in --help -h help; do
    check "$how" 0 "$how"
    has 'madi show bug.gibo total' out
done
"$madi" -l >out 2>err && fail 'no directory after -l'
name='no directory after -l'
has '-l requires an argument' err

# All tests in a folder, each as a program of its own
mkdir -p tested/_tax tested/.old "tested/it's"
echo 'rate := { | 2 }' >tested/_tax/rate.madi
echo 'if(rate() != 2) { raise("no") }; readLine; writeLine("quiet")' >tested/_tax/rate_test.madi
echo 'raise("hidden")' >tested/.old/a_test.madi
echo 'writeLine("fine")' >"tested/it's/a_test.madi"
ln -s .. tested/_tax/up
check 'all tests pass' 0 test tested
[ "$(cat out)" = "ok      tested/_tax/rate_test.madi
ok      tested/it's/a_test.madi
All 2 tests passed" ] || fail 'all tests pass: printed something else'
rm tested/_tax/up
echo 'writeLine("before"); raise("Too much")' >tested/b_test.madi
echo 'VirtualMachine.exit(3)' >tested/c_test.madi
check 'a test fails' 1 test tested/
has 'failed  tested/b_test.madi' out
has '    before' out
has 'Too much' out
has '    It failed with status 3' out
has '2 of 4 tests failed' out
echo 'writeLine("before"); skip("no time today"); raise("no")' >tested/_tax/skip_test.madi
check 'skip without madi test' 77 tested/_tax/skip_test.madi
has 'Skipped: no time today' err
check 'a test is skipped' 0 test tested/_tax
[ "$(cat out)" = "ok      tested/_tax/rate_test.madi
skipped tested/_tax/skip_test.madi: no time today
1 of 2 tests passed, 1 skipped" ] || fail 'a test is skipped: printed something else'
check 'a test is skipped and others fail' 1 test tested
has '2 of 5 tests failed, 1 skipped' out
check 'no test may be skipped' 1 test --no-skips tested/_tax
has 'failed  tested/_tax/skip_test.madi' out
has 'Skipped: no time today' out
has '1 of 2 tests failed' out
rm tested/_tax/skip_test.madi
check 'one test' 0 test tested/_tax/rate_test.madi
has 'It passed' out
(cd tested/_tax && "$madi" -l "$lib" test) >out 2>err || fail 'tests in this folder'
grep -qx 'ok      rate_test.madi' out || fail 'tests in this folder: printed something else'
mkdir only_tests
echo 'writeLine(1)' >only_tests/a_test.madi
check 'check a folder with only tests' 0 check only_tests
has 'No mistakes found in 1 file' out
echo 'writeLin(1)' >only_tests/a_test.madi
check 'a mistake in a folder with only tests' 1 check only_tests
has 'only_tests/a_test.madi:1: ' out
check 'no tests' 1 test tested/.old/..x
has 'There is no tested/.old/..x' err

# How much of the code the tests ran
mkdir -p counted/inner
cat >counted/a.madi <<'END'
Tea := type {
    name : String
    price : Integer = 3
}
f := { x | x > 2 ? 'a' ! 'b' }
g := { x |
    if(x > 5) { return(1) }
    if(x > 3 && x < 9) { 2 } else if(x == 0) { 3 } else { 4 }
}
unused := { y |
    y += 1
    { { y } }
}
i := 0
while(i < 3) { i += 1 }
h := { n | n ||| 5 }
k := { | n := 1; n }
j := { b | b || b }
tea := { | Tea {
    name = 'x'
} }
END
echo "f(3); g(4); g(0); h(Nil); j(True); tea()" >counted/a_test.madi
echo '5' >counted/inner/b.madi
echo '# Only this' >counted/inner/c.madi
check 'coverage' 0 test --coverage counted
[ "$(cat out)" = "ok      counted/a_test.madi
It passed

counted/a.madi:5: never ran: 'b'
counted/a.madi:7: never ran: { return(1) }
counted/a.madi:8: never ran: { 4 }
counted/a.madi:10: never ran, up to line 13 (3 pieces)
counted/a.madi:17: never ran: { | n := 1; n }
counted/a.madi:18: never ran: b
counted/inner/b.madi:1: never ran

 65.2%  counted/a.madi
  0.0%  counted/inner/b.madi
 62.5%  all 2 files" ] || fail 'coverage: printed something else'
check 'too little coverage' 1 test --least 90 counted/a_test.madi
has "That's less than 90%" err
check 'enough coverage' 0 test --least 60 counted
echo 'raise("no")' >counted/z_test.madi
check 'coverage of a test that fails' 1 test --coverage counted
has ' 65.2%  ' out
echo 'x := {' >counted/bad.madi
check 'coverage of code with a mistake' 1 test --coverage counted
has 'Cannot find } to close function' err
rm counted/bad.madi

# What a program defines itself counts the same as if and ?. Code after an error or a return is a place of its own,
# and so is what's behind a text with signs in it
cat >pieces.madi <<'END'
report := { list |
    names := list.map { v | v.name }
    sorted := names.sort
    if(sorted.size > 3) { writeLine('Many') }
}
END
MADI_COVERAGE=piece "$madi" -l "$lib" counted/inner/c.madi >out 2>err || fail 'coverage of an empty file'
check 'pieces that never ran' 0 coverage piece pieces.madi
[ "$(cat out)" = "pieces.madi:1: never ran, up to line 5 (4 pieces)

  0.0%  pieces.madi" ] || fail 'pieces that never ran: printed something else'
cat >>pieces.madi <<'END'
report([])
unless := { wrong?, block | wrong? ? Nil ! { block() } }
unless(True) { 'é ' ++ "a } b" }
unless(False) { 2 }
early := { x |
    if(x) { return(1) }
    [x].each { y | y }
}
early(True)
size := { x : Integer | x }
size += { x : String | x.size }
size(1)
text := { a, b | a && b && a ? ' ! ' ++ ("?)" ++ 'x') ! 'no' }
text(True, False)
nothing := { | }
END
rm piece
MADI_COVERAGE=piece "$madi" -l "$lib" pieces.madi >out 2>err || fail 'coverage of pieces'
check 'pieces' 0 coverage piece pieces.madi
[ "$(cat out)" = "pieces.madi:2: never ran: { v | v.name }
pieces.madi:4: never ran: { writeLine('Many') }
pieces.madi:8: never ran: { 'é ' ++ \"a } b\" }
pieces.madi:12: never got here (2 pieces)
pieces.madi:16: never ran: { x : String | x.size }
pieces.madi:18: never ran: a
pieces.madi:18: never ran: ' ! ' ++ (\"?)\" ++ 'x')

 57.8%  pieces.madi" ] || fail 'pieces: printed something else'

# Also for programs that are recorded, and with files of their own
printf 'Order := action { tea : String }\nstock := 1\non(Order) { o | stock -= 1 }\non("no") {\n    stock = 5\n}\nlogs := use("logs")\non("log") { logs.put(stock) }\n' >counted.madi
mkdir -p counting/logs
mv counted.madi counting/main.madi
printf 'needs(on, now)\nput := { t | now; t }\nnope := { |\n    5\n}\n' >counting/logs/logs.madi
printf 'Order {"tea":"a"}\nlog\n' >clicks
MADI_COVERAGE=ran "$madi" -l "$lib" record counting <clicks >out 2>err || fail 'coverage of a recording'
check 'coverage of a recorded folder' 0 coverage ran counting
[ "$(cat out)" = "counting/logs/logs.madi:3: never ran, up to line 5
counting/main.madi:4: never ran, up to line 6

 66.6%  counting/logs/logs.madi
 80.0%  counting/main.madi
 75.0%  all 2 files" ] || fail 'coverage of a recorded folder: printed something else'
MADI_COVERAGE=again "$madi" -l "$lib" replay counting.gibo >out 2>err || fail 'coverage of a replay'
check 'coverage of a replay' 0 coverage --least 75 again counting/main.madi
check 'no file for coverage' 1 coverage nothing counting
has 'There is no nothing' err
check 'not a file for coverage' 1 coverage counting/main.madi counting
has 'is not a file from MADI_COVERAGE' err
MADI_COVERAGE=/no/such/file "$madi" -l "$lib" counted/inner/b.madi 2>err && fail 'coverage without a place'
grep -q 'Cannot keep what runs in /no/such/file' err || fail 'coverage without a place: says something else'
mkdir empty
check 'an empty folder' 1 test empty
has 'There are no tests in empty' err

# The plain report shows the code itself
printf 'x := [1, 0_cb, "c", { y | y.do(2) }] # note\nx.zork(1, [2.5])@at\n' >plain.madi
"$madi" plain.madi >out 2>err && fail 'plain report'
name='plain report'
has '* line: 2' out
has 'zork' out
has '2.5' out
printf 'a := { x, y | x.b }; [1, 0_cb, "c", a@at, { z | 1 }] #* note *# .zork(1); 2\n' >plain.madi
"$madi" plain.madi >out 2>err && fail 'plain report of many things'
name='plain report of many things'
has "'c'; a[] @at[]" out

# Nothing to go back to
echo 'return(1)' >outside.madi
check 'return outside of a function' 1 outside.madi
has 'Cannot return without a function to leave' err
echo retry >outside.madi
check 'retry outside of a function' 1 outside.madi
has 'Cannot retry without a call to go back to' err

# madi run can look inside of Madi, and the program that it runs can't
echo 'writeLine([1]._CLASS)' >inside.madi
check 'run something private' 1 run inside.madi
has '_CLASS is private to Madi. Write Mirror.of(value).type_name' err

# A program can report errors itself
printf 's := SELF\nGlobal._rescue = { e | m := Mirror.of(SCOPE); STDERR.writeLine(e.message, " ", m.args.size, " ", m.function.nil?, " ", s.same_object?(SELF)) }\nf := { x | raise("mine") }\nf(1)\n' >own.madi
check 'an own report' 1 own.madi
has 'mine 1 False True' err
printf 'Global._rescue = { e, more | writeLine("no") }\nraise("not five")\n' >five.madi
check 'a report that does not take the error' 1 five.madi
has '* text: not five' out

# The block of a fork belongs to whoever forks
printf 'VirtualMachine.fork { writeLine(SELF == VirtualMachine) }\nVirtualMachine.wait\n' >self.madi
check 'SELF in a fork' 0 self.madi
has True out

# With nothing around it, this ends the program
printf 'rescue(Object@is?)\nwriteLine("before")\nraise("x")\nwriteLine("after")\n' >c.madi
check 'a rescue in C' 0 c.madi
[ "$(cat out)" = before ] || fail 'a rescue in C: went on'
# Formatting. A file that's fine isn't written, and one that can't be read stays
printf 'x:=1\nwriteLine( x )\n' >ugly.madi
check 'check the format' 1 format --check ugly.madi
has ugly.madi out
grep -q 'x:=1' ugly.madi || fail 'check the format: changed the file'
check format 0 format ugly.madi
printf 'x := 1\nwriteLine(x)\n' | cmp -s - ugly.madi || fail 'format: wrong result'
check 'check it again' 0 format --check ugly.madi
[ -s out ] && fail 'check it again: printed something'
printf 'x:=1\nf(\n' >open.madi
check 'format broken code' 1 format open.madi ugly.madi
has 'open.madi:2: Cannot find ) to close group' err
grep -q 'x:=1' open.madi || fail 'format broken code: changed the file'
check 'format nothing' 1 format
has 'Usage: madi format' err

# For editors. The file is part of its folder if it uses names from there
name='format what an editor has'
printf 'x:=1' | "$madi" -l "$lib" format - >out 2>err || fail "$name"
echo 'x := 1' | cmp -s - out || fail "$name: wrong result"
printf 'x:=(1' | "$madi" -l "$lib" format - >out 2>err && fail "$name: exit status"
[ -s out ] && fail "$name: printed broken code"
mkdir -p rooms
printf 'chairs := 4\n' >rooms/kitchen.madi
printf 'seats := { | chairs * 2 }\n' >rooms/hall.madi
printf 'lamps := { | chairs + lights }\n' >rooms/attic.madi
check 'check a file alone' 1 check rooms/hall.madi
check 'check a file of a folder' 0 check --editor rooms/hall.madi
check 'check a mistake in a file of a folder' 1 check --editor rooms/attic.madi
[ "$(cat out)" = 'rooms/attic.madi:1: Unknown word lights' ] || fail "$name: something else"
printf 'open := { | File.new(chairs) }\n' >rooms/door.madi
check 'check what a file of a folder needs' 1 check --editor rooms/door.madi
has 'Start it with needs(File)' out

# A recorded program with modules. The recording has all of their files
mkdir -p app/shop app/tax
cat >app/main.madi <<'EOF'
shop := use("shop")
on("buy") { shop.buy!; writeLine(shop.count) }
always("some left") { shop.count > 0 }
EOF
cat >app/shop/stock.madi <<'EOF'
needs(on)
stock := Map.new([['tea', 3]])
count := { | stock.at('tea') }
buy! := { | stock.set!('tea', count - 1); log! }
Add := action { n : Integer }
on(Add) { a | stock.set!('tea', count + a.n); writeLine('added ', rate(a.n)) }
rate := use('../tax')@rate
EOF
cat >app/shop/log.madi <<'EOF'
lines := []
log! := { | lines.push!("x"); if(lines.size > 4) { raise("too many") } }
EOF
echo 'rate := { n | n * 2 }' >app/tax/rate.madi
check 'check modules' 0 check app
has 'No mistakes' out
check 'check a file of a module' 1 check app/shop/stock.madi
has 'log.madi has log!, so check both together with madi check app/shop' out
name='record modules'
printf 'buy\nbuy\nbuy\nAdd {"n": 4}\nbuy\nbuy\nbuy\n' | "$madi" -l "$lib" record app >live 2>err
has 'Refused buy. Broken rule: some left' err
has 'app: too many (line 2 of shop/log.madi)' err
printf '2\n1\nadded 8\n4\n3\n' | cmp -s live - || fail "$name: printed something else"
mv app moved
check 'replay modules' 0 replay app.gibo
cmp -s live out || fail "$name: printed something else"
has '7 clicks, the same as recorded' err
check 'check recorded modules' 0 check app.gibo
check 'show a variable of a module' 0 show app.gibo shop.stock
has '{ tea = 3 } → { tea = 2 }' out
check 'show a step in modules' 0 show app.gibo 4
has 'shop/stock.madi' out
has ' 6  on(Add) { a |' out
mv moved app
echo 'rate := { n | n * 3 }' >app/tax/rate.madi
check 'replay with a changed module' 1 replay app.gibo app
has 'added 12' out
check 'try modules' 1 try --seed 1 --count 100 app
has 'Error: too many (line 2 of shop/log.madi)' out
has 'Broken rule: some left' out
check 'shorten modules' 0 shorten --step 7 app.gibo
has 'too many (line 2 of shop/log.madi)' out

# A module gets fetch and on by itself, and an action without fields needs no braces
mkdir -p net/asks
printf 'needs(on, fetch, Request)\nShow := action { }\non(Show) { a | writeLine("shown") }\nask := { | fetch(Request { url = "https://example.com" }) }\n' >net/asks/asks.madi
printf 'asks := use("asks")\non("ask") { asks.ask }\n' >net/main.madi
check 'check what modules get from the session' 0 check net
name='an action without fields'
echo Show | "$madi" -l "$lib" run --web https://example.com net >out 2>err
[ "$(cat out)" = shown ] || fail "$name: something else"

# A module can change while it's recorded, and its variables stay. With --last the recording starts with those
{
    echo buy
    wait_for 1 click app/main.gibo
    sleep 0.3
    echo 'rate := { n | n * 5 }' >app/tax/rate.madi
    echo 'Add {"n": 1}'
    sleep 0.5
    echo buy
} | "$madi" -l "$lib" record --last 0.005 app/main.madi >live 2>err
name='record a module that changes'
has 'Going on with the changed main.madi' err
printf '2\nadded 5\n2\n' | cmp -s live - || fail "$name: printed something else"
check 'replay a module that changed' 0 replay app/main.gibo
has 'the same as recorded' err

# What a module can't do there
echo 'x := File.new("a")' >app/tax/rate.madi
check 'record a module without needs' 1 run app
has 'Unknown word File' err
echo 'needs(File)' >app/tax/rate.madi
check 'record a module with File' 1 run app
has "tax/rate.madi needs File, which a program with on doesn't have" err
check 'check a module with File' 1 check app
has "rate.madi asks for File, which a program with on doesn't have" out
echo 'x := 1' >app/more.madi
check 'record a folder with other files' 1 run app
has 'more.madi is next to main.madi' err

# The documentation of this version
check 'topics of the guide' 0 guide
grep -q '^types  *Types$' out || fail "$name: no types"
grep -q '^skill  *How to write programs' out || fail "$name: no skill"
check 'a topic' 0 guide types
cmp -s "$here/../../docs/types.md" out || fail "$name: something else"
check 'a section' 0 guide types 'choices with ONE_OF'
[ "$(head -1 out)" = '## Choices with one_of' ] || fail "$name: another heading"
[ "$(grep -c '^## ' out)" = 1 ] || fail "$name: more than one section"
check 'a part of a title' 0 guide library Map
[ "$(head -1 out)" = '## Map' ] || fail "$name: not the exact title first"
check 'a whole topic by its title' 0 guide types types
[ "$(grep -c '^## ' out)" -gt 3 ] || fail "$name: no smaller sections"
check 'a word in the guide' 0 guide sort_by
has "madi guide library 'Enumerable'" out
check 'a section that is not there' 1 guide types zork
has "types has no 'zork'. It has: Types, " err
check 'nothing in the guide' 1 guide zork snork
has "Nothing has 'zork snork' in it. The topics are skill, " err
check 'arguments for the server' 1 server now
has 'see madi guide editors' err

# Options of the commands and of programs
for command in check compare coverage format record replay shorten test try; do
    check "help of $command" 0 $command --help
    has "Usage: madi $command" out
    [ -s err ] && fail "$name: complained"
done
check 'a wrong option' 1 try --sed 3 shop.madi
has 'There is no --sed. Did you mean --seed?' err
cat >options.madi <<'END'
Options := type { word : String; limit : Integer = 10 }
options := Arguments.read(args, Options, 'Prints a word') { limit = 'How often' }
writeLine(options.word, ' ', options.limit)
END
check 'options of a program' 0 options.madi tea --limit 5
[ "$(cat out)" = 'tea 5' ] || fail "$name: something else"
check 'help of a program' 0 options.madi --help
has 'Usage: madi options.madi [--limit number] word' out
check 'wrong options of a program' 1 options.madi tea --limit x
is "--limit: 'x' is not a whole number\nUsage: madi options.madi [--limit number] word\nmadi options.madi --help says more\n"
[ -s out ] && fail "$name: went on"
check 'check options' 0 check options.madi
sed 's/limit = .How often./limt = "How often"/; s/options.word/options.wrod/' options.madi >wrong_options.madi
check 'check wrong options' 1 check wrong_options.madi
has 'wrong_options.madi:2: Options has no limt. Did you mean limit?' out
has 'wrong_options.madi:3: Options has no wrod. Did you mean word?' out

# --strict only runs a program where everything is clear
mkdir strict
cat >strict/prices.madi <<'END'
double := {
    n
    factor : Integer
    ---
    n * factor
}
END
cat >strict/main.madi <<'END'
prices := use('prices')
writeLine('runs ', prices.double(4, 2), ' ', args.join(','))
END
check 'an unclear program' 1 --strict strict/main.madi
has 'prices.madi:2: n in double has no type' err
has "strict/main.madi didn't start, with 1 thing that isn't clear" err
[ -s out ] && fail "$name: ran it"
check 'check an unclear program' 1 check --strict strict/main.madi
has 'prices.madi:2: n in double has no type' out
check 'an unclear program without --strict' 0 strict/main.madi
sed 's/^    n$/    n : Integer/' strict/prices.madi >prices.new && mv prices.new strict/prices.madi
check 'a clear program' 0 --strict strict/main.madi a b
[ "$(cat out)" = 'runs 8 a,b' ] || fail "$name: something else"
check 'a clear program with run' 0 --strict run strict/main.madi a b
[ "$(cat out)" = 'runs 8 a,b' ] || fail "$name: something else"
check 'check a clear program' 0 check --strict strict/main.madi
has 'Everything is clear, so madi --strict runs it' out
echo 'writeLine(totl)' >>strict/main.madi
check 'a strict program with a mistake' 1 --strict strict/main.madi
has 'Unknown word totl' err
[ -s out ] && fail "$name: ran it"

# What passed isn't checked again until something changes, which saves it again
mkdir strict/teas
echo 'one := { | 1 }' >strict/teas/a.madi
echo 'three := 3' >strict/teas/b.madi
cat >strict/main.madi <<'END'
prices := use('prices')
teas := use('teas')
writeLine(prices.double(teas.one(), 2))
END
saved() { find "$XDG_CACHE_HOME/madi/strict" -type f -newer mark | grep -c .; }
start() {
    touch mark
    sleep 0.02
    check "$1" "$2" --strict strict/main.madi
    [ "$(saved)" = "$3" ] || fail "$1: saved $(saved) times instead of $3"
}
start 'a first start' 0 1
start 'a second start' 0 0
[ "$(cat out)" = 2 ] || fail "$name: something else"
echo '# Changed' >>strict/prices.madi
start 'after a change in a module' 0 1
echo 'two := { a | a + 1 }' >strict/teas/c.madi
start 'after a new file in a module' 1 0
has 'a in two has no type' err
start 'again without a change' 1 0
rm strict/teas/c.madi
start 'after it is gone' 0 0
mkdir strict/prices
echo 'x := 1' >strict/prices/x.madi
start 'after a folder with the same name' 1 0
has 'There is a file prices.madi and also a folder prices' err
rm -r strict/prices
echo 'writeLine(1 + args)' >>strict/main.madi
start 'after a change in the program' 1 0
sed '$d' strict/main.madi >main.new && mv main.new strict/main.madi
start 'after that is taken back' 0 0
cp -R "$lib" other_library
lib_before=$lib
lib=$dir/other_library
start 'with another library' 0 1
echo '# Changed' >>other_library/tester_other.madi
start 'after a change in the library' 0 1
start 'with the same library' 0 0
lib=$lib_before
for file in "$XDG_CACHE_HOME"/madi/strict/*; do echo odd >"$file"; done
start 'with something odd saved' 0 1

# madi check --strict saves it too, and it doesn't matter how the path is written
rm "$XDG_CACHE_HOME"/madi/strict/*
touch mark
sleep 0.02
check 'check --strict before a start' 0 check --strict strict/main.madi
[ "$(saved)" = 1 ] || fail "$name: not saved"
start 'a start after check --strict' 0 0
touch mark
sleep 0.02
for path in ./strict/main.madi "$dir/strict/main.madi" strict/teas/../main.madi; do
    check "a start of $path" 0 --strict "$path"
done
cd strict/teas || exit 1
check 'a start from another folder' 0 --strict ../main.madi
cd "$dir" || exit 1
[ "$(saved)" = 0 ] || fail 'another path: checked again'
mkdir strict/shop
cp -R strict/teas strict/shop
printf "teas := use('teas')\nwriteLine(teas.one())\n" >strict/shop/main.madi
check 'check --strict of a folder' 0 check --strict strict/shop
[ "$(saved)" = 1 ] || fail "$name: not saved"
touch mark
sleep 0.02
check 'a folder after check --strict' 0 --strict strict/shop/
[ "$(saved)" = 0 ] || fail "$name: checked again"

# Found in PATH, it only knows its own name
rm "$XDG_CACHE_HOME"/madi/strict/*
mkdir in_path
ln -s "$madi" in_path/madi
for run in 1 0; do
    touch mark
    sleep 0.02
    PATH="$dir/in_path:$PATH" madi -l "$lib" --strict strict/main.madi >out 2>err || fail 'started as madi'
    [ "$(saved)" = "$run" ] || fail "started as madi: saved $(saved) times instead of $run"
done
(
    unset XDG_CACHE_HOME HOME
    check 'without a place to save it' 0 --strict strict/main.madi
) || exit 1

# Its functions stay as they were checked, but a variable for one can change
cat >strict/shop.madi <<'END'
greet := { | writeLine('hello') }
later : Function = { | writeLine('later') }
on('a') { greet(); later() }
on('b') { later = { | writeLine('changed') }; greet() }
END
name='a strict program that changes'
rm -f out
{
    echo a

    # It's slow to start with the memory checks, and the change only counts once it runs
    for i in $(seq 1 100); do
        grep -q later out 2>/dev/null && break
        sleep 0.1
    done

    sed -i.old 's/hello/hi/' strict/shop.madi
    echo b
    echo a
    sleep 0.3
} |
    "$madi" -l "$lib" --strict strict/shop.madi >out 2>err || fail "$name"
has "Going on with the old code, since madi --strict doesn't change a program that runs" err
printf 'hello\nlater\nhello\nhello\nchanged\n' | cmp -s out - || fail "$name: printed something else"
echo 'on("c") { greet = { | writeLine("new") } }' >>strict/shop.madi
check 'a strict program that replaces a function' 1 --strict strict/shop.madi
has "strict/shop.madi:5: greet can't change once the program is loaded" err
printf 'price := 5\nprice.foo\n' >wrong_strict.madi
check 'check --strict with only a mistake' 1 check --strict wrong_strict.madi
has 'Integer has no foo' out
grep -q 'is clear' out && fail "$name: says that it runs"
check 'no strict program' 1 --strict none-here.madi
has "There's no none-here.madi" err
echo 'Commands: all passed'
