#!/bin/sh
# Records programs that ask another service, and looks at the recordings. notes.madi is the service, and keeps a log of
# what it was asked. Usage: services.sh path/to/madi path/to/stdlib
set -u
here=$(cd "$(dirname "$0")" && pwd)
madi=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
lib=$(cd "$2" && pwd)
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cd "$dir" || exit 1
failed=0
name=
fail() { echo "FAILED: $name"; cat out err 2>/dev/null; failed=1; }
notes() { "$madi" -l "$lib" "$here/notes.madi" "$@" >out 2>err; }

# check name status command...
check() {
    name=$1 status=$2
    shift 2
    notes "$@"
    got=$?
    [ $got = "$status" ] || { echo "exit status $got"; fail; }
}
has() { grep -qF -- "$1" "$2" || { echo "$2 has no: $1"; fail; }; }
has_not() { if grep -qF -- "$1" "$2"; then echo "$2 has: $1"; fail; fi; }

# The lines of a file have to be these, in this order
lines() { printf '%s\n' "$@" >want; diff want "$file" || fail; }
wait_for() {
    tries=0
    until [ "$(grep "^$2" "$3" 2>/dev/null | wc -l)" -ge "$1" ] || [ $tries = 200 ]; do tries=$((tries + 1)); sleep 0.05; done
}

cat >shop.madi <<'END'
notes := service('notes')
count := (notes.get('count') ||| 0)
notes.set('count', count)
on('add') { count = count + 1; notes.set('count', count); notes.get('count') }
on('look') { writeLine(notes.get('count')) }
on('bad') { rescue { e | writeLine(e.message, ' ', e.code) }; notes.break }
on('odd') { notes.set('odd', [String.from_bytes([255, 0]), 'inf'.toNumber, Map.new([['$a', 1.0]])]); writeLine(notes.get('odd')) }
never('too many') { notes.get('count') > 2 }
END
name='record'
printf 'add\nlook\nbad\nodd\nadd\nadd\nlook\n' | notes record --service "notes=notes://$dir/data" shop.madi || fail
has 'Refused add. Broken rule: too many' err
has '{"count":2' data
has 'gibo 17' shop.gibo
has 'service notes notes' shop.gibo
has_not "$dir" shop.gibo
has 'failed notes ["break"]' shop.gibo
has '    ["no such thing","E1"]' shop.gibo
has '{"$base64":"/wA="}' shop.gibo
cp data.log log

# What the refused step did is gone, and nothing was asked twice
[ "$(grep -c '"count",3' log)" = 1 ] || fail
[ "$(grep -c '^undo' log)" = 1 ] || fail
mv data.log gone.log
check 'replay' 0 replay shop.gibo
has 'Replayed 7 clicks, the same as recorded' err
has 'no such thing E1' out
[ ! -f data.log ] || fail

# Other code can only ask what the recording knows
sed "s/writeLine(notes.get('count'))/writeLine('now ', notes.get('count'))/" shop.madi >other.madi
check 'other code' 0 replay shop.gibo other.madi
has 'now 2' out
sed "s/writeLine(notes.get('count'))/writeLine(notes.get('tea'))/" shop.madi >other.madi
check 'another question' 1 replay shop.gibo other.madi
has 'asks notes ["get","tea"], and there is no saved answer for that' err
sed "s/writeLine(notes.get('count'))/rescue { e | writeLine('no') }; notes.get('tea')/" shop.madi >other.madi
check 'a question that hides the error' 1 replay shop.gibo other.madi
has 'asks notes ["get","tea"], and there is no saved answer for that' err
sed 's/> 2/> 1/' shop.madi >other.madi
check 'another rule' 0 replay shop.gibo other.madi
check 'compare' 0 compare shop.gibo shop.madi
cat >ask.madi <<'END'
shop := Replay.open('shop.gibo')
writeLine(shop.at(1).count, shop.at(5).count, shop.count, ' ', shop.without(1).problem)
writeLine(shop.with { count = 1 }.problem)
END
check 'a past' 0 past ask.madi
has '122 shop.madi stopped at click 5 of 7' out
has 'There is no saved answer for notes ["set","count",1]' out

# One that changes while the program runs
cat >tick.madi <<'END'
notes := service('notes')
notes.set('starts', (notes.get('starts') ||| 0) + 1)
ticks := 0
every(0.2) { ticks += 1; notes.set('ticks', (notes.get('ticks') ||| 0) + 1) }
on('look') { writeLine('ticks ', notes.get('ticks') ||| 0, ' ', notes.get('starts')) }
on('stop') { notes.set('stopped', True) }
never('stopped') { notes.get('stopped') == True }
END
cp tick.madi first.madi
rm -f data data.log
name='changed code'
{
    wait_for 1 start tick.gibo
    sleep 0.5
    echo stop
    wait_for 1 refused tick.gibo
    sed "s/'ticks '/'now '/; s/'starts', /'starts', 10 + /" first.madi >tick.madi
    echo look
    wait_for 1 'code [0-9]' tick.gibo
    sed "s/^ticks := 0/nothing(1)/" first.madi >tick.madi
    echo look
    wait_for 3 '>' tick.gibo
    sleep 0.3
    echo stop
} | notes record --service "notes=notes://$dir/data" tick.madi || fail
has 'Refused stop. Broken rule: stopped' err
has 'Going on with the changed tick.madi' err
has 'Going on with the old code, since the changed one does not work' err

# Starting with the other code asked the same as before, which isn't asked again
[ "$(grep -c '"starts",11' data.log)" = 1 ] || fail
has_not stopped data
check 'replay changed code' 0 replay tick.gibo
check 'replay with the first code' 0 replay tick.gibo first.madi
check 'shorten' 0 shorten tick.gibo
has ' steps is left' err
check 'replay a short one' 0 replay tick-short.gibo

# What its timers did before the change happens only once, although the new code is tried first
cat >twice.madi <<'END'
notes := service('notes')
saved := { | notes.get('n') ||| 0 }
n := saved()
every(0.2) { n += 1; notes.set('n', saved() + 1) }
on('look') { writeLine('saved ', saved(), ' ', n) }
always('the same') { saved() == n }
END
cp twice.madi first.madi
rm -f data data.log
name='timers before changed code'
{
    wait_for 1 start twice.gibo
    sleep 0.7
    sed "s/'saved '/'now '/" first.madi >twice.madi
    echo look
} | notes record --service "notes=notes://$dir/data" twice.madi || fail
has 'Going on with the changed twice.madi' err
has_not 'Broken rule' err
has 'now ' out
check 'replay timers before changed code' 0 replay twice.gibo

# Without saving anything
name='run'
printf 'add\nadd\nadd\nadd\nlook\n' | notes run --service "notes=notes://$dir/new" shop.madi || fail
has '{"count":2}' new

# What can be wrong with an address
check 'no name' 1 record --service notes://x shop.madi
has '--service needs a name and an address' err
check 'another kind' 1 record --service a=ftp://x shop.madi
has 'The address of a has to begin with' err
check 'nothing in the environment' 1 record --service notes=NOTES_URL shop.madi
has 'There is no value for NOTES_URL' err
check 'the same name twice' 1 record --service a=notes://x --service a=notes://y shop.madi
has 'There are two services named a' err
check 'with --last' 1 record --last 1 --service a=notes://x shop.madi
has '--last cannot be used with --service' err
name='in the environment'
export NOTES_URL="notes://$dir/env"
echo add | notes record --service notes=NOTES_URL shop.madi || fail
has '{"count":1}' env
echo "NOTES_FILE=notes://$dir/file" >secrets
echo add | notes record --service notes=NOTES_FILE --secrets secrets shop.madi || fail
has '{"count":1}' file
check 'another name' 1 record --service other=NOTES_URL shop.madi
has 'There is no service named notes. There are other.' err
check 'no service' 1 record shop.madi
has 'To let it use another service' err
check 'try' 1 try shop.madi
has 'madi try cannot make up what a service answers' err
check 'try a recording' 1 try shop.gibo
has 'madi try cannot make up what a service answers' err

# While drawing it can't change anything
cat >draw.madi <<'END'
notes := service('notes')
never('odd') { notes.set('a', 1) == 2 }
END
check 'change in a rule' 1 record --service notes=NOTES_URL draw.madi
has 'This only reads' err

# One that someone damaged
LC_ALL=C sed 's/^    \["no such.*/    ["no/' shop.gibo >bad.gibo
check 'damaged' 1 replay bad.gibo
has 'Cannot read line' err
# An error before the program can even start
echo "notes := service('notes'); notes.set('a', 1); notes.break" >start.madi
check 'error at the start' 1 record --service notes=NOTES_URL start.madi
check 'replay of an error at the start' 0 replay start.gibo
[ $failed = 0 ] && echo 'Services: all passed'

# Messages of queues are the same steps as if someone did them, and are done once those are over
cat >queue.madi <<'END2'
Order := action { tea : String; count : Integer = 1 }
Seen := action { message : Notes.Message }
notes := service('notes')
sold := 0
on(Order) { order | sold += order.count; notes.set('sold', sold); writeLine(order.tea, ' ', sold) }
on(Seen) { seen | writeLine(seen.message.queue, ' said ', seen.message.text) }
on('look') { writeLine('sold ', sold) }
never('sold out') { sold > 5 }
notes.listen('orders', Order)
notes.listen('news', Seen)
END2
cp queue.madi first.madi
rm -f data data.log
printf '%s\n' '{"tea":"chai"}' '{"count":2,"tea":"mint"}' '{"tea":"chai","count":9}' nonsense '{"count":1}' >data.orders
echo hello >data.news
name='messages'
{
    wait_for 5 '[dr]' data.log
    echo look
    echo break >>data.news
    wait_for 2 'listen news' data.log
    echo again >>data.news
    wait_for 1 'done again' data.log
    sed "s/ said / says /; s/^notes.listen('orders', Order)//" first.madi >queue.madi
    echo bye >>data.news
    wait_for 1 'close orders' data.log
    sed "s/'news', Seen/'nothing', Seen/" queue.madi >other.madi
    cp other.madi queue.madi
    echo look

    # Without a terminal it goes on after the last line, so this is what stops it
    wait_for 2 '> sold' queue.gibo
    kill -INT $(pgrep -f "notes=notes://$dir/data")
} | notes record --service "notes=notes://$dir/data" queue.madi || fail
has 'Waiting for messages. Ctrl-C stops it' err
has 'Refused Order {"count":9,"tea":"chai"}. Broken rule: sold out' err
has 'A message of notes orders is no Order: Cannot read JSON at line 1' err
has 'A message of notes orders is no Order: Order needs tea' err
has 'Cannot listen to notes news anymore, and tries again: The line broke' err
has 'Listening to notes news again' err
has 'Cannot say that a message of notes news is done: The line is gone' err
has 'Cannot listen to notes nothing: There is no queue nothing' err
has 'Saved queue.gibo' err
file=log

# Each queue in its order, while the two can come in between each other
grep -E '^(done|refuse) ([{]|nonsense)' data.log >log
lines 'done {"tea":"chai"}' 'done {"count":2,"tea":"mint"}' 'refuse {"tea":"chai","count":9}' 'refuse nonsense' 'refuse {"count":1}'
grep -E '^(done|refuse) (hello|again|bye)' data.log >log
lines 'done hello' 'done again' 'done bye'
check 'replay messages' 0 replay queue.gibo
has 'the same as recorded' err
has 'mint 3' out
has 'news said hello' out
has 'news says bye' out

# What can't work is an error at the start
start_with() {
    printf '%s\n' "$2" >wrong.madi
    name=$1
    notes run --service "notes=notes://$dir/data" wrong.madi </dev/null && fail
    has "$1" err
}
start_with 'There is no queue tea' "Seen := action { message : Notes.Message }; on(Seen) { seen | 1 }; service('notes').listen('tea', Seen)"
start_with 'Messages of notes news are Seen, and there is no on(Seen)' "Seen := action { a : String }; service('notes').listen('news', Seen)"
start_with "listen needs the type that a message is at its end, made with action, as in listen('orders', Order)" "service('notes').listen('news')"
start_with "listen needs the name of what to listen to, as in listen('orders', Order)" "Seen := action { a : String }; service('notes').listen(Seen)"

# Together with pages
cat >page.madi <<'END2'
Seen := action { message : Notes.Message }
seen := []
on(Seen) { one | seen.push!(one.message.text) }
on(Get('/')) { seen.join(',') }
service('notes').listen('news', Seen)
END2
printf 'one\ntwo\n' >data.news
rm -f data.log
name='messages and pages'
port=$((20000 + $$ % 20000))
notes run --port $port --service "notes=notes://$dir/data" page.madi </dev/null &
wait_for 2 done data.log
[ "$(curl -s "http://localhost:$port/")" = one,two ] || fail
kill -INT $(pgrep -f "notes=notes://$dir/data")
wait
exit $failed
