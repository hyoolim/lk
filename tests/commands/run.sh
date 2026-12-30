#!/bin/sh
# Tests lk check, lk record and lk replay. Usage: run.sh path/to/lk path/to/stdlib
here=$(cd "$(dirname "$0")" && pwd)
lk=$1
lib=$2
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cp "$here"/*.lk "$here"/*.gibo "$dir"
cd "$dir" || exit 1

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
    "$lk" -l "$lib" "$@" >out 2>err </dev/null
    got=$?
    [ "$got" = "$want" ] || fail "$name: exit $got instead of $want"
}

has() {
    grep -qF -- "$1" "$2" || fail "$name: no \"$1\" in $2"
}

# The recordings here were made on Linux, so this also compares computers
for file in shop-linux values-linux; do
    check "$file" 0 replay $file.gibo
    has 'the same as recorded' err
done

# Record and replay on this computer
printf 'latte\nmocha\n  latte\n\nluck' | "$lk" -l "$lib" record shop.lk >live 2>err || fail record
has "shop.lk has no on('mocha'). It has: 'latte', 'luck'" err
check replay 0 replay shop.gibo
cmp -s live out || fail 'replay: printed something else'
printf 'latte\n' | "$lk" -l "$lib" record shop.lk >out 2>err || fail 'second recording'
[ -f shop-2.gibo ] || fail 'second recording: wrote over the first'

printf 'numbers\nrandom\nobjects\nmaps\ntwo words\nrandom\nfail\nrandom\n' | "$lk" -l "$lib" record values.lk >live 2>err
[ $? = 1 ] || fail 'record an error: exit status'
check 'replay an error' 0 replay values.gibo
cmp -s live out || fail 'replay an error: printed something else'

# Files of the new name, and the command of that name
cp shop.lk cafe.madi
printf 'latte\n' | "$(dirname "$lk")/madi" -l "$lib" record cafe.madi >live 2>err || fail 'record a .madi file'
check 'replay a .madi file' 0 replay cafe.gibo cafe.madi
cmp -s live out || fail 'replay a .madi file: printed something else'

# Changed code
sed 's/latte := 5/latte := 9/' shop.lk >dear.lk
check 'new price' 0 replay shop-linux.gibo dear.lk
sed 's/\$5$/$9/; s/\$10$/$18/; s/now \$7/now $15/' "$here/shop-linux.out" | cmp -s - out || fail 'new price: totals'
sed "s/on('latte')/on('flat white')/" shop.lk >renamed.lk
check 'renamed click' 1 replay shop-linux.gibo renamed.lk
has "Replay stopped at click 1 of 3: 'latte'" err
has "renamed.lk has no on('latte'). It has: 'flat white', 'luck'" err
sed "s/raise('failed on purpose')/write('fixed')/" values.lk >fixed.lk
check 'fixed error' 0 replay values.gibo fixed.lk
has fixed out

# The file changes while it's recorded. One that doesn't work isn't used
cp shop.lk edit.lk
{ echo latte; sleep 1; sed 's/latte := 5/latte := 9/' shop.lk >edit.lk; echo latte; sleep 1; echo 'zork(' >edit.lk; echo latte; } |
    "$lk" -l "$lib" record edit.lk >live 2>err || fail 'record an edit'
name='record an edit'
has 'Going on with the changed edit.lk' err
has 'Going on with the old code' err
[ "$(grep -c '^code' edit.gibo)" = 2 ] || fail 'record an edit: steps'
check 'replay an edit' 0 replay edit.gibo
cmp -s live out || fail 'replay an edit: printed something else'
has '$23' out

# Clicks that wait for something in the middle, also when one is refused meanwhile
cat >kettle.lk <<'EOF'
cups := 0
hot := 0
boil := { n | sleep(0.2); hot += n; n }
on('tea') { a := ~boil(1); b := ~boil(2); cups += 1; writeLine('tea ', a + b, ' ', cups, ' ', hot) }
on('flood') { ~boil(100); cups += 10 }
always('no flood') { cups < 5 }
EOF
{ echo tea; echo flood; echo tea; sleep 0.5; echo tea; sleep 0.5; } | "$lk" -l "$lib" record kettle.lk >live 2>err || fail 'record waiting'
name='record waiting'
has 'Refused flood: no flood' err
has 'tea 3 3 9' live
check 'replay waiting' 0 replay kettle.gibo
cmp -s live out || fail 'replay waiting: printed something else'

# Actions are typed as their name and JSON
cat >notes.lk <<'EOF'
Note := action { text : String, size : Integer = 1 }
total := 0
on(Note) { n | total += n.size; writeLine(n.text, ' ', total) }
EOF
printf 'Note {"text": "tea", "size": 4}\nNote {"size": 4}\nNote {"text": "pie"}\nWord {"text": "x"}\n' | "$lk" -l "$lib" record notes.lk >live 2>err || fail 'record an action'
name='record an action'
has 'pie 5' live
has 'Note needs text' err
has "notes.lk has no on('Word" err
has ' Note {"text": "tea", "size": 4}' notes.gibo
check 'replay an action' 0 replay notes.gibo
cmp -s live out || fail 'replay an action: printed something else'

# Older actions follow the rules of the new code, and the file stays as it was
cp notes.gibo before.gibo
cat >notes2.lk <<'EOF'
Memo := action { words : String, size : Integer = 1 }
total := 0
formerly('Note') { old | old.words := old.text; Memo }
on(Memo) { n | total += n.size; writeLine(n.words, ' ', total) }
EOF
check 'carry an action over' 0 replay notes.gibo notes2.lk
cmp -s live out || fail 'carry an action over: printed something else'
cmp -s before.gibo notes.gibo || fail 'carry an action over: changed the recording'

# A click that breaks a rule is refused, and things are as they were. A replay
# does the same, and lets it through if the rule is fine with the new code
cat >rules.lk <<'EOF'
stock := 1
on('buy') { stock -= 1; writeLine('left ', stock) }
on('look') { writeLine('see ', stock, ' ', [1]._id, ' ', random(1000000)) }
on('fill') { stock += 5 }
always('stock ran out') { stock >= 0 }
eventually('sold out') { stock == 0 }
eventually('full') { stock > 9 }
EOF
printf 'buy\nbuy\nlook\nfill\nbuy\n' >clicks
"$lk" -l "$lib" record rules.lk <clicks >live 2>err || fail 'refuse a click'
name='refuse a click'
has 'Refused buy: stock ran out' err
has 'Did not happen: full' err
grep -q 'Did not happen: sold out' err && fail "$name: it happened"
grep -q 'left -1' live && fail "$name: printed what did not happen"
has 'see 0 ' live
has 'left 4' live
[ "$(grep -A1 'buy$' rules.gibo | grep -c '^refused stock ran out$')" = 1 ] || fail "$name: not in the recording"
check 'replay a refused click' 0 replay rules.gibo
cmp -s live out || fail "$name: printed something else"
has 'the same as recorded' err
sed 's/stock := 1/stock := 2/' rules.lk >more.lk
check 'let a refused click through' 0 replay rules.gibo more.lk
grep -q Refused err && fail "$name: refused"
has 'left 1' out
sed 's/^refused.*/refused something/; s/stock >= 0/stock > -9/' rules.gibo >edited.gibo
check 'refused for no reason' 1 replay edited.gibo
has 'and is not anymore' err

# It can also go on, or stop
"$lk" -l "$lib" record --rules mark rules.lk <clicks >live 2>err || fail 'mark a click'
name='mark a click'
has 'Broken rule: stock ran out' err
has 'left -1' live
check 'replay a broken rule' 0 replay rules-2.gibo
cmp -s live out || fail "$name: printed something else"
has "A rule broke, first at click 2 of 5: 'buy': stock ran out" err
check 'stop at a broken rule' 1 replay --rules stop rules-2.gibo
has "Broken rule at click 2 of 5: 'buy': stock ran out" err
grep -q see out && fail "$name: went on"
check 'stop without a broken rule' 0 replay --rules mark rules.gibo
check 'stop when something did not happen' 1 replay --rules stop rules.gibo
has 'Did not happen: full' err
"$lk" -l "$lib" record --rules stop rules.lk <clicks >live 2>err && fail 'stop while recording: exit status'
check 'another word for --rules' 1 replay --rules maybe rules.gibo
has 'needs refuse, mark or stop' err
check 'a replay that refuses' 1 replay --rules refuse rules.gibo

# Neither can the start break one, or code that takes over
echo 'always("bad") { False }' >bad-start.lk
check 'a start that breaks a rule' 1 record bad-start.lk
has 'The start already breaks a rule: bad' err
check 'a replay of a start that breaks a rule' 0 replay bad-start.gibo
sed '/eventually/d' rules.lk >over.lk
{ echo buy; sleep 1; echo "always('plenty') { stock > 3 }" >>over.lk; echo look; } | "$lk" -l "$lib" record over.lk >live 2>err || fail 'code that breaks a rule'
name='code that breaks a rule'
has 'it breaks a rule: plenty' err
grep -q '^code [0-9]' over.gibo && fail "$name: it is in the recording"
check 'replay without that code' 0 replay over.gibo
cmp -s live out || fail "$name: printed something else"

# Timers before a refused click still count
cat >ticks.lk <<'EOF'
x := 0
every(0.2) { x += 1; writeLine('tick ', x) }
on('a') { x += 100; writeLine('done') }
on('b') { writeLine('x ', x) }
always('small') { x < 100 }
EOF
{ sleep 1; echo a; echo b; } | "$lk" -l "$lib" record ticks.lk >live 2>err || fail 'timers before a refused click'
name='timers before a refused click'
[ "$(grep -c 'tick 1$' live)" = 1 ] || fail "$name: printed twice, or not at all"
grep -q 'done\|x 1..' live && fail "$name: not refused"
check 'replay timers before a refused click' 0 replay ticks.gibo
cmp -s live out || fail "$name: printed something else"

# Random clicks. What breaks a rule is a recording like any other
cat >sale.lk <<'EOF'
Rate := type { euro : Integer }
stock := 2
on('buy') { stock -= 1; writeLine('left ', stock) }
on('look') { r := fetch(Request { url = 'https://example.com/rate', expects = Rate }); writeLine(r.body) }
always('stock ran out') { stock >= 0 }
double := { n | n * 2 }
always('double is even') { n : Integer | double(n) % 2 == 0 }
EOF
check 'try a program' 1 try --seed 3 --count 40 sale.lk
printf 'Broken rule: stock ran out\n    click buy\n    click buy\n    click buy\n  lk replay sale.gibo\n\n' | cmp -s - out || fail "$name: something else"
has 'Found 1 way to break it, with 40 tries and --seed 3' err
check 'replay what was tried' 1 replay --rules stop sale.gibo
has "Broken rule at click 3 of 3: 'buy': stock ran out" err
check 'the same as recorded' 0 replay sale.gibo
has 'the same as recorded' err
sed 's/stock -= 1/stock = (stock - 1).max(0)/' sale.lk >fair.lk
check 'replay it fixed' 0 replay --rules stop sale.gibo fair.lk
check 'try it again' 1 try --seed 3 --count 40 sale.lk
[ -f sale-2.gibo ] && fail "$name: saved the same thing twice"
check 'try it fixed' 0 try --seed 3 --count 40 fair.lk
has 'Nothing broke' err
check 'try what is refused' 0 try --rules refuse --seed 3 --count 40 sale.lk
printf "half := { n | n // 2 }\nalways('less') { n : Integer | half(n) < n }\n" >half.lk
check 'try values' 1 try --seed 3 half.lk
printf 'Broken rule: less\n    n = 0\n\n' | cmp -s - out || fail "$name: something else"
check 'try a missing file' 1 try missing.lk
has 'Cannot find missing.lk' err
check 'try nothing' 1 try
has Usage: err

# A click is saved before it runs, even if Link is killed during it
printf 'hang\n' | "$lk" -l "$lib" record endless.lk >out 2>err &
pid=$!
tries=0
until grep -q '^click .* hang$' endless.gibo 2>/dev/null; do
    tries=$((tries + 1))
    [ $tries -lt 100 ] || fail 'killed: click was not saved'
    sleep 0.1
done
kill -9 $pid
wait $pid 2>/dev/null
sed 's/while(True) { 1 }/1/' endless.lk >ends.lk
check 'killed' 0 replay endless.gibo ends.lk
has before out

# Bad input
sed 's/\$10$/$11/' shop-linux.gibo >edited.gibo
check edited 1 replay edited.gibo
has "Replay stopped at click 2 of 3: 'latte'" err
check 'not a recording' 1 replay shop.lk
check missing 1 replay missing.gibo
check 'no arguments' 1 replay
has Usage: err
check 'no program' 1 record
has Usage: err

# Mistakes in a program that never runs
printf 'total := 5\nwriteLine("ran")\nwriteLine(totl)\n' >typo.lk
check 'check a mistake' 1 check shop.lk typo.lk
has 'typo.lk:3: Unknown word totl. Did you mean total?' out
has '1 mistake' err
grep -q ran out && fail 'check a mistake: ran the program'
check 'check without mistakes' 0 check shop.lk values.lk endless.lk shop.gibo
has 'No mistakes found in 4 files' out
echo 'on("tea") { serve("tea") }' >tea.lk
echo 'language := { host | serve := { name | host.write(name) }; SCOPE }' >words.lk
check 'check other words' 1 check tea.lk
check 'check with words' 0 check --words words.lk tea.lk
echo 'serve := { name | name }' >serve.lk
check 'check with a file' 0 check --with serve.lk tea.lk
check 'check a missing file' 1 check missing.lk
has 'Cannot find missing.lk' err
check 'check nothing' 1 check
has Usage: err
# Errors that nothing rescues say where they happened and what led there, and end the program
is() {
    printf "$1" | cmp -s - err || fail "$name: not the right report"
}

printf 'writeLine("before")\nf := { n |\n    n.zork\n}\ng := { x, y | f(x) }\ng(3, "a")\nwriteLine("after")\n' >error.lk
check 'an error' 1 error.lk
is "error.lk:3: Error: Cannot find slot named zork\n    @ error.lk 5: f(3)\n    @ error.lk 6: g(3; 'a')\n"
echo before | cmp -s - out || fail 'an error: went on'
echo 'raise("oh no")' >raise.lk
check 'a raised error' 1 raise.lk
is "raise.lk:1: Error: oh no\n    @ raise.lk 1: raise('oh no')\n"
echo 'include("raise.lk")' >include.lk
check 'an error in another file' 1 include.lk
is "raise.lk:1: Error: oh no\n    @ raise.lk 1: raise('oh no')\n    @ include.lk 1: include('raise.lk')\n"
echo 'require("raise.lk")' >require.lk
check 'an error in a file of its own' 1 require.lk
is "raise.lk:1: Error: oh no\n    @ raise.lk 1: raise('oh no')\n    @ require.lk 1: require('raise.lk')\n"

# What files ask for
printf '# Sells tea\nneeds(File, now, Web)\nage := { | now }\nopen := { | Directory.new(File) }\n' >needy.lk
printf 'needs(now)\nneedy := require("needy.lk") { Web = Nil }\ninclude("more.lk")\n' >middle.lk
echo 'home := { | Environment.at("HOME") }' >more.lk
printf 'now := "text"\nmiddle := require("middle.lk") { now = 5; Wbe = 6 }\nwriteLine(now ++ "a", middle.zork)\n' >top.lk
check 'check what files need' 1 check top.lk
has 'needy.lk:4: needy.lk uses Directory without asking for it. Start it with needs(File, now, Directory)' out
has 'needy.lk:2: needs asks for Web, which nothing here uses' out
has 'middle.lk:2: needy.lk needs Web, so it cannot be Nil' out
has 'middle.lk:2: middle.lk uses File without asking for it. Start it with needs(now, File, Environment)' out
has 'more.lk:1: middle.lk uses Environment without asking for it. Start it with needs(now, File, Environment)' out
has "top.lk:2: middle.lk doesn't ask for Wbe" out
[ "$(wc -l <out)" = 6 ] || fail 'check what files need: something else'
check 'a file without the line is a program' 0 check more.lk
printf 'needs(File)\nf := { path | File.new(path).path }\n' >fine.lk
printf 'needs(File, random)\ng := { path | require(path).f }\n' >unsure.lk
check 'files that ask for the right things' 0 check fine.lk unsure.lk

printf 'x := 1\ny := (1\n' >syntax.lk
check 'a syntax error' 1 syntax.lk
is 'syntax.lk:2: Error: Cannot find ) to close group\n'
check 'a missing file' 1 missing.lk
is 'Error: Cannot open file named missing.lk\n'
printf 'rescue { e | raise("again") }\nraise("first")\n' >again.lk
check 'an error while rescuing' 1 again.lk
has 'again.lk:1: Error: again' err
echo 'raise(Error.new)' >empty.lk
check 'an error without a message' 1 empty.lk
has 'Error: (unknown)' err
printf 'f := { n | n == 0 ? { raise("deep") }; f(n - 1) }\nf(100)\n' >deep.lk
check 'an error far inside' 1 deep.lk
has 'Error: deep' err
has '    and ' err
printf 'f := { text | raise("long") }\nf("%0500d")\n' 7 >long.lk
check 'a long argument' 1 long.lk
has '000...)' err
printf 'f := { rescue { e | writeLine("rescued ", e) }; raise("oh no") }\nf()\n' >rescued.lk
check 'a rescued error' 0 rescued.lk
has 'rescued oh no' out
[ -s err ] && fail 'a rescued error: printed a report'

# Without a report that works, there's a plain one
printf 'Global._rescue = { e | raise("bad report") }\nraise("first")\n' >bad.lk
check 'an error in the report' 1 bad.lk
has 'The report of this error failed' err
has '* text: first' out
has '* line: 2' out
"$lk" raise.lk >out 2>err && fail 'an error without the standard library: exit status'
name='an error without the standard library'
has '* text: oh no' out
has '* rsrc: raise.lk' out

# Both sides of a fork share what was waiting to be written
printf 'writeLine("once")\nVirtualMachine.fork { writeLine("child") }\nVirtualMachine.wait\nVirtualMachine.fork\nVirtualMachine.wait\n' >fork.lk
check fork 0 fork.lk
[ "$(grep -c once out)" = 1 ] || fail 'fork: printed twice'
[ "$(grep -c child out)" = 1 ] || fail 'fork: child'

# The comment above a function outlives the code that it was read from
cat >comment.lk <<'EOT'
x := 1
# Adds one to a number, which is what this function is for
add := { n | n + 1 }
GarbageCollector.collect!
i := 0
while(i < 300) { i += 1 }
Scope.sealed(SCOPE)
writeLine(_retrieve('add')._retrieve('doc'))
EOT
check comment 0 comment.lk
has 'Adds one to a number, which is what this function is for' out

# 4295 seconds used to end right away, since that's just over 32 bits of microseconds
printf 'VirtualMachine.sleep(0.01)\nSTDERR.write("slept")\nVirtualMachine.sleep(4295)\nSTDERR.write("woke")\n' >sleep.lk
name=sleep
"$lk" -l "$lib" sleep.lk >out 2>err &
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

# How a program ends, and what it gets
printf 'write("half")\nVirtualMachine.exit(3)\nwrite("more")\n' >exit.lk
check 'exit with a status' 3 exit.lk
echo 'write("half"); VirtualMachine.exit; write("more")' >exit.lk
check exit 0 exit.lk
[ "$(cat out)" = half ] || fail 'exit: went on'
echo 'writeLine(arguments.toCode)' >arguments.lk
check arguments 0 arguments.lk -l 'two words' ''
[ "$(cat out)" = "('-l'; 'two words'; '')" ] || fail arguments
check 'an unknown option' 1 -z exit.lk
has '-z is not a valid option' err
check 'no file' 1
has 'script file is required' err
"$lk" -l >out 2>err && fail 'no directory after -l'
name='no directory after -l'
has '-l requires an argument' err

# The plain report shows the code itself
printf 'x := [1, 0cb, "c", { y | y.do(2) }] # note\nx.zork(1, [2.5])@at\n' >plain.lk
"$lk" plain.lk >out 2>err && fail 'plain report'
name='plain report'
has '* line: 2' out
has 'zork' out
has '2.5' out
printf 'a := { x, y | x.b }; [1, 0cb, "c", a@at, { z | 1 }] #* note *# .zork(1); 2\n' >plain.lk
"$lk" plain.lk >out 2>err && fail 'plain report of many things'
name='plain report of many things'
has "'c'; a[] @at[]" out

# Nothing to go back to
echo 'return(1)' >outside.lk
check 'return outside of a function' 1 outside.lk
has 'Cannot return without a function to leave' err
echo retry >outside.lk
check 'retry outside of a function' 1 outside.lk
has 'Cannot retry without a call to go back to' err

# A program can report errors itself
printf 's := SELF._id\nGlobal._rescue = { e | m := Mirror.of(SCOPE); STDERR.writeLine(e.message, " ", m.args.size, " ", m.function.nil?, " ", SELF._id == s) }\nf := { x | raise("mine") }\nf(1)\n' >own.lk
check 'an own report' 1 own.lk
has 'mine 1 False True' err
printf 'Global._rescue = { e, more | writeLine("no") }\nraise("not five")\n' >five.lk
check 'a report that does not take the error' 1 five.lk
has '* text: not five' out

# The block of a fork belongs to whoever forks
printf 'VirtualMachine.fork { writeLine(SELF == VirtualMachine) }\nVirtualMachine.wait\n' >self.lk
check 'SELF in a fork' 0 self.lk
has True out

# With nothing around it, this ends the program
printf 'rescue(Object@is?)\nwriteLine("before")\nraise("x")\nwriteLine("after")\n' >c.lk
check 'a rescue in C' 0 c.lk
[ "$(cat out)" = before ] || fail 'a rescue in C: went on'
# Formatting. A file that's fine isn't written, and one that can't be read stays
printf 'x:=1\nwriteLine( x )\n' >ugly.lk
check 'check the format' 1 format --check ugly.lk
has ugly.lk out
grep -q 'x:=1' ugly.lk || fail 'check the format: changed the file'
check format 0 format ugly.lk
printf 'x := 1\nwriteLine(x)\n' | cmp -s - ugly.lk || fail 'format: wrong result'
check 'check it again' 0 format --check ugly.lk
[ -s out ] && fail 'check it again: printed something'
printf 'x:=1\nf(\n' >open.lk
check 'format broken code' 1 format open.lk ugly.lk
has 'open.lk:2: Cannot find ) to close group' err
grep -q 'x:=1' open.lk || fail 'format broken code: changed the file'
check 'format nothing' 1 format
has 'Usage: lk format' err
echo 'Commands: all passed'
