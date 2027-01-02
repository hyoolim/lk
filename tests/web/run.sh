#!/bin/sh
# Tests web requests, and recording and replaying them, with a server on this computer
# Usage: run.sh path/to/madi path/to/stdlib
here=$(cd "$(dirname "$0")" && pwd)
madi=$1
lib=$2
dir=$(mktemp -d)
cd "$dir" || exit 1
unset http_proxy HTTP_PROXY https_proxy HTTPS_PROXY all_proxy ALL_PROXY

# A visitor who hangs up in the middle of a reply must not end it
(trap '' PIPE; exec "$madi" -l "$lib" "$here/server.madi" log) >port 2>server-err &
server=$!
trap 'kill $server 2>/dev/null; rm -rf "$dir"' EXIT
tries=0
until [ -s port ]; do
    tries=$((tries + 1))
    [ $tries -lt 600 ] || { echo 'FAILED: the server did not start'; cat server-err; exit 1; }
    sleep 0.1
done
site=http://127.0.0.1:$(cat port)
touch out err log
sed "s#SITE#$site#g" "$here/rates.madi" >rates.madi

fail() {
    echo "FAILED: $name: $1"
    cat out err
    exit 1
}

# A program can only ask for more before the input ends. After replies=2, that's when it has two, or when it stopped by
# itself. On a slow computer that can take a while
replies=0

# Usage: record name input options...
record() {
    name=$1
    input=$2
    shift 2
    rm -f ./*.gibo got
    { printf "$input"; stay_open "$replies"; } | {
        "$madi" -l "$lib" record "$@" rates.madi >out 2>err
        echo $? >got
    }
    got=$(cat got)
    replies=0
}

stay_open() {
    tries=0
    until [ "$(grep '^reply' rates.gibo 2>/dev/null | wc -l)" -ge "$1" ] || [ -s got ] || [ $tries = 600 ]; do
        tries=$((tries + 1))
        sleep 0.1
    done
}

# Usage: replay name want arguments...
replay() {
    name=$1
    want=$2
    shift 2
    "$madi" -l "$lib" replay "$@" >out 2>err </dev/null
    got=$?
    [ "$got" = "$want" ] || fail "exit $got instead of $want"
}

# The names of secrets end in something that's another one in each recording
without_tail() {
    sed "s/$(sed -n 's/^marks //p' rates.gibo)//g" rates.gibo >plain
}
has() {
    grep -qF -- "$1" "$2" || fail "no \"$1\" in $2"
}

# The numbers a program printed, in any order, because replies can arrive in any order. 404 is a status
numbers() {
    tr ' ' '\n' <"$1" | grep -E '^[0-9][0-9/.]*$' | grep -vx 404 | sort -u
}

requests() {
    wc -l <log | tr -d ' '
}

# Without recording
name=fetch
sed "s#SITE#$site#g" "$here/fetch.madi" >fetch.madi
"$madi" -l "$lib" fetch.madi >out 2>err || fail 'stopped'
has 'Web: Ran' out

# Replies arrive in another order than the requests, and stay with their own block
record 'out of order' 'luck\nboth\n' --web "$site"
[ $got = 0 ] || fail 'stopped'
[ "$(grep '^reply' rates.gibo | cut -d' ' -f3 | tr '\n' ' ')" = '2 1 ' ] || fail 'wrong order'
has 'early late' out

# Also while it waits for the next click
name='while waiting'
rm -f ./*.gibo

# Sends the next click once both replies are there, or after ten seconds without them
wait_for_replies() {
    tries=0
    until [ "$(grep -c '^reply' rates.gibo 2>/dev/null)" = 2 ] || [ $tries = 100 ]; do
        tries=$((tries + 1))
        sleep 0.1
    done
}

{ printf 'both\n'; wait_for_replies; printf 'luck\n'; } | "$madi" -l "$lib" record --web "$site" rates.madi >out 2>err || fail stopped
[ "$(grep -E '^(reply|click)' rates.gibo | cut -d' ' -f1 | tr '\n' ' ')" = 'click reply reply click ' ] || fail 'wrong order'

# A replay does the same and sends nothing. The count would be higher if it did
export SHOP_KEY='s3cr/t"k+&ey'
record everything 'count\ncount\nodd\nmissing\nbroken\nlogin\nmoved\nlured\nluck\n' --web "$site" --secret SHOP_KEY
[ $got = 0 ] || fail 'stopped'
has 'missing 404' out
has 'It redirects to http://localhost:1, which this program may not reach' out
has 'click 5 fake' out
cp out live
before=$(requests)
unset SHOP_KEY
replay 'same code' 0 rates.gibo
cmp -s live out || fail 'printed something else'
has 'the same as recorded' err
[ "$(requests)" = "$before" ] || fail 'it contacted the server'

# The server got the secret, and the recording and the program didn't
name=secrets
has 'POST /echo?key=s3cr%2Ft%22k%2B%26ey Bearer s3cr/t"k+&ey buy s3cr/t"k+&ey' log
grep -qF -e 's3cr' -e 'cookie-value' rates.gibo live && fail 'the recording has a secret'
has 'Bearer {secret:SHOP_KEY}' live
without_tail; has 'authorization: Bearer {secret:SHOP_KEY}' plain

# Changed code gets the saved replies, or stops when there's none
sed "s/write(r.body)/write('odd')/; s/'missing '/'gone '/" rates.madi >words.madi
replay 'changed words' 0 rates.gibo words.madi
has 'gone 404' out
sed "s#/count'#/count?new=1'#" rates.madi >other.madi
replay 'another request' 1 rates.gibo other.madi
has "Replay stopped at click 1 of" err
has "other.madi asks for GET $site/count?new=1, and there is no saved reply for that. The recording has: GET $site/count," err
has "make one up with --reply 'GET $site/count?new=1 200 text'" err
replay 'a made-up reply' 0 rates.gibo other.madi --reply "GET $site/*count?new* 200 made up"
has "[made-up reply for GET $site/count?new=1: 200]" err
has 'made up' out
has ' with changed code, and ' err
replay 'a made-up one that is not needed' 0 rates.gibo --reply '* 200'
has '. Nothing asked for a made-up reply' err
replay 'another one that is made up' 1 rates.gibo other.madi --reply '*/other 200'
has 'there is no saved reply for that' err
replay 'a wrong one' 1 rates.gibo other.madi --reply 'x'
has 'There is no address in the made-up reply' err
sed "s#^on('count') {#on('count') { rescue { e | 1 }; #; s#/count'#/count?new=1'#" rates.madi >quiet.madi
replay 'a rescued one' 1 rates.gibo quiet.madi
has 'there is no saved reply for that' err
sed "s#^on('luck') {#on('luck') { fetch('SITE/count') { r | 1 }; #; s#SITE#$site#" rates.madi >again.madi
replay 'one more' 1 rates.gibo again.madi
has 'It asks more often than before' err
has 'With --similar, it gets the one of a similar request' err
sed "s#^on('missing') .*#on('missing') { 1 }#; s#^on('broken') .*#on('broken') { 1 }#" rates.madi >fewer.madi
replay 'fewer requests' 0 rates.gibo fewer.madi
[ "$(numbers live)" = "$(numbers out)" ] || fail 'other random numbers'
[ "$(requests)" = "$before" ] || fail 'it contacted the server'

# Asking later than before gets the reply that's already there
record later 'missing\nluck\n' --web "$site"
sed "s#^on('missing') .*#on('missing') { 1 }#; s#^on('luck') .*#on('luck') { fetch('$site/nope') { r | writeLine('late ', r.status) } }#" rates.madi >late.madi
replay 'later' 0 rates.gibo late.madi
has 'late 404' out

# The steps after a made-up reply have saved states too, and say the same with them.
# A program with secrets has none
mkdir states-shop
cat >states-shop/shop.madi <<EOF
bodies := []
sent := []
on('count') { sent.push!(sent.size); fetch('$site/count') { r | bodies.push!(r.body.size) } }
on('note') { bodies.push!('note') }
EOF
printf 'count\nnote\ncount\ncount\nnote\n' | (cd states-shop && "$madi" -l "$lib" record --web "$site" shop.madi) >/dev/null 2>err || fail 'record for states'
sed "s#/count'#/count?new=' ++ sent.size.toString#; s#r.body.size#r.body#" states-shop/shop.madi >states-shop/kept.madi
show() { "$madi" -l "$lib" show states-shop/shop.gibo bodies states-shop/kept.madi "$@" >out 2>err || fail "$name"; }
states() {
    name=$1
    shift
    show "$@"
    mv out without
    export MADI_STATES=0 XDG_CACHE_HOME="$PWD/states"
    "$madi" -l "$lib" replay states-shop/shop.gibo states-shop/kept.madi "$@" >/dev/null 2>err || fail "$name: replay"
    ls states/madi/states/*/*-fixed-* >/dev/null 2>&1 || fail "$name: nothing saved"
    show "$@"
    cmp -s out without || fail "$name: something else"
    grep -q 'Cannot go on' err && fail "$name: does not go on from it"
    unset MADI_STATES XDG_CACHE_HOME
}
states 'states with made-up replies' --reply '*/count?new=* 200 made up' --reply '*/count?new=* 200 and then'
has 'made up' out
has 'and then' out

# Another reply has states of its own
states 'states with another reply' --reply '*/count?new=* 200 other'
has 'other' out
states 'states from a step' --from 3 --reply '*/count?new=* 200 other'
find states -name '*-fixed-*' | while read -r f; do echo broken >"$f"; done
states 'broken states' --reply '*/count?new=* 200 other'

# Only the last steps, where the numbers of the requests go on
record 'the last steps' 'count\ncount\nmissing\nodd\ncount\ncount\nluck\n' --web "$site" --last 0.00001
[ $got = 0 ] || fail 'stopped'
[ "$(grep -c '^ask' rates.gibo)" -lt 4 ] || fail 'has everything'
cp out live
before=$(requests)
replay 'the last steps' 0 rates.gibo
tail -n "$(wc -l <out)" live | cmp -s - out || fail 'printed something else'
[ "$(requests)" = "$before" ] || fail 'it contacted the server'

# What a program can't do
export SHOP_KEY='s3cr/t"k+&ey'
before=$(requests)
record 'not allowed' 'elsewhere\n' --web "$site"
[ $got = 1 ] || fail "exit $got"
has 'This program may not reach https://example.org' err
replay 'not allowed again' 0 rates.gibo
record 'no web' 'count\n'
has 'Unknown word fetch' err
has 'madi record --web example.com' err
record 'no secret' 'login\n' --web "$site"
has 'There is no secret named SHOP_KEY' err
record 'typed secret' 'typed=Bearer abc\n' --web "$site"
has 'The header Authorization would be readable in the recording' err
record 'secret for another site' 'login\n' --web "$site" --web example.com --secret SHOP_KEY@example.com
has "The secret SHOP_KEY is for https://example.com, not for $site" err
[ "$(requests)" = "$before" ] || fail 'it contacted the server'
record 'typed the value' 'typed=Bearer s3cr/t"k+&ey\n' --web "$site" --secret SHOP_KEY
[ $got = 0 ] || fail 'stopped'
without_tail; has 'typed=Bearer {secret:SHOP_KEY}' plain
grep -qF s3cr rates.gibo && fail 'the recording has a secret'

# Options
record 'secret without a site' '' --secret SHOP_KEY
has '--secret needs a --web' err
record 'which site' '' --web "$site" --web example.com --secret SHOP_KEY
has 'Say which site SHOP_KEY is for' err
unset SHOP_KEY
record 'no value' '' --web "$site" --secret SHOP_KEY
has 'There is no value for SHOP_KEY' err
[ -f rates.gibo ] && fail 'made a recording'

# Values from files, where a later one wins. An error doesn't show the line, since it may have a value
printf '# For testing\nSHOP_KEY = from-file\r\nOTHER_KEY=not-given\n\n' >test.env
printf 'SHOP_KEY="quoted value"\n' >more.env
printf 'SHOP_KEY from-file\n' >bad.env
record 'secret not given' 'other\n' --web "$site" --secret SHOP_KEY --secrets test.env
[ $got = 1 ] || fail "exit $got"
has 'There is no secret named OTHER_KEY' err
record 'secrets file' 'login\n' --web "$site" --secret SHOP_KEY --secrets test.env
has 'Bearer from-file' log
grep -qF -e from-file -e not-given rates.gibo && fail 'the recording has a secret'
record 'two files' 'login\n' --web "$site" --secret SHOP_KEY --secrets test.env --secrets more.env
has 'Bearer quoted value' log
record 'bad file' '' --web "$site" --secret SHOP_KEY --secrets bad.env
has 'Line 1 of bad.env is not like NAME=value' err
grep -qF from-file err && fail 'the error has a secret'

# A header that is a Secret, and a Secret in a declared type
record 'secret type' 'typed secret\n' --web "$site" --secret SHOP_KEY --secrets test.env
[ $got = 0 ] || fail stopped
has 'account {secret:SHOP_KEY}' out
has 'GET /echo from-file' log
replay 'secret type again' 0 rates.gibo

# A user and a password, which go out in Base64 and come back from this server
cat >rates.madi <<END
ask := { name, request | fetch(request) { r | writeLine(name, ' ', JSON.read(r.body).at('authorization')) } }
on('basic') { ask('basic', Request { url = '$site/echo' }.login('jo', secret('SHOP_KEY'))) }
on('aws') { ask('aws', Request { url = '$site/echo?b&a=1'; method = 'PUT'; body = 'x' }.aws('eu-west-1', 's3', 'AKIA', secret('SHOP_KEY'))) }
on('by hand') { ask('by hand', Request { url = '$site/echo'; headers = [['Authorization', 'Basic ' ++ Base64.write('jo:' ++ secret('SHOP_KEY'))]] }) }
END
replies=2
record 'signed requests' 'basic\naws\n' --web "$site" --secret SHOP_KEY --secrets test.env
[ $got = 0 ] || fail stopped
in_base64=$(printf 'jo:from-file' | base64)
has "GET /echo Basic $in_base64" log
has 'PUT /echo?a=1&b= AWS4-HMAC-SHA256 Credential=AKIA/' log
has 'basic Basic {login:jo:{secret:SHOP_KEY}}' out
without_tail; has 'authorization: {aws:eu-west-1/s3/AKIA/{secret:SHOP_KEY}}' plain
signature=$(grep -o 'Signature=.*' log | cut -c 11-74)
[ ${#signature} = 64 ] || fail 'no signature'
grep -qF -e "$in_base64" -e from-file -e "$signature" rates.gibo out && fail 'the recording has a secret'
cp out live
replay 'signed requests again' 0 rates.gibo
cmp -s live out || fail 'printed something else'
record 'login by hand' 'by hand\n' --web "$site" --secret SHOP_KEY --secrets test.env
has 'has the name of a secret in Base64' err

# Tokens that arrive in a reply. The server writes one of them with escapes
sed "s#SITE#$site#g" "$here/tokens.madi" >rates.madi
replies=4
record tokens 'login\nlogin\n' --web "$site" --web http://localhost:1
[ $got = 0 ] || fail stopped
for file in out err rates.gibo; do
    grep -qF -e 'tok/en' -e 'tok\/en' -e me-1 -e 'u006b\/' $file && fail "$file has a token"
done
has 'Login { access_token = {secret:reply-1-1}; more = [{secret:reply-1-2}]; hours = 1 }' out
has 'GET /echo Bearer tok/en-1' log
has 'used Bearer {secret:reply-1-1}' out
before=$(requests)
cp out live
replay 'tokens again' 0 rates.gibo
cmp -s live out || fail 'printed something else'
[ "$(requests)" = "$before" ] || fail 'it contacted the server'
replies=9
record 'token for another site' 'login\nelsewhere\n' --web "$site" --web http://localhost:1
[ $got = 1 ] || fail "exit $got"
replay 'token for another site again' 0 rates.gibo
replies=2
record 'token shared' 'shared\n' --web "$site" --web http://localhost:1
has 'shared: ' out
grep -q 'shared: Nil' out && fail 'reached a server that is not there'
record 'shared too far' 'too far\n' --web "$site"
has 'This program may not reach https://example.com' err
record 'not hidden' 'plain\n' --web "$site"
has 'has to be hidden before it is read' err
grep -q '^! .*tok' rates.gibo && fail 'the error has a token'
record 'not JSON' 'broken\nshort\n' --web "$site"
[ "$(grep -c 'not kept' out)" = 2 ] || fail 'kept it'

# The version of Madi and the names of secrets can have an abc too
without_tail
grep -v '^madi ' plain | grep -qF -e 'half-token' -e 'abc' && fail 'the recording has a token'

# A damaged recording
sed "s#SITE#$site#g" "$here/rates.madi" >rates.madi
record damaged 'count\n' --web "$site"
sed 's/^ask 1 /ask x /' rates.gibo >bad.gibo
replay damaged 1 bad.gibo
has 'Cannot read line' err
sed 's#^> \([0-9]*\)/#> 9\1/#' rates.gibo >edited.gibo
replay edited 1 edited.gibo
has 'The same code did something else' err
# What a refused click asks for is never sent, and the numbers go on without a gap
cat >rates.madi <<END
stock := 1
price := 5
on('buy') { stock -= 1; fetch('$site/echo?buy') { r | writeLine('bought') } }
on('bad') { fetch('$site/echo?bad') { r | price = 0 } }
always('stock stays at 0 or more') { stock >= 0 }
always('has a price') { price > 0 }
END
: >log
replies=2
record 'refuse a request' 'buy\nbuy\nbad\n' --web "$site"
[ $got = 0 ] || fail 'stopped'
has 'Refused buy. Broken rule: stock stays at 0 or more' err
has 'Broken rule: has a price' err
[ "$(grep -c 'echo?buy' log)" = 1 ] || fail 'sent a refused request'
[ "$(grep -c '^ask' rates.gibo)" = 2 ] && grep -q '^ask 2 .*bad' rates.gibo || fail 'wrong requests in the recording'
replay 'replay a refused request' 0 rates.gibo
has 'the same as recorded' err

# A reply that comes bit by bit, while other clicks go on
sed "s#SITE#$site#g" "$here/story.madi" >rates.madi
rm -f ./*.gibo
wait_for_end() {
    tries=0
    until grep -q "^reply $1" rates.gibo 2>/dev/null || [ $tries = 100 ]; do
        tries=$((tries + 1))
        sleep 0.1
    done
}
name='a stream'
{ printf 'tell\n'; wait_for_end '.* 1 200'; printf 'show\nrefused\nstops\ntell\nclear\n'; } | "$madi" -l "$lib" record --web "$site" rates.madi >out 2>err || fail stopped
has 'Once upon x' out
has 'over 200 True' out
has 'rescued enough of a' out
has 'no' out
grep -q never out && fail 'gave the error as an event'
[ "$(grep -c '^event .* 1$' rates.gibo)" = 3 ] || fail 'wrong parts in the recording'
cp out live
before=$(requests)
replay 'a stream again' 0 rates.gibo
cmp -s live out || fail 'printed something else'
[ "$(requests)" = "$before" ] || fail 'it contacted the server'

# Asking later gets the parts that are already there, and in order
sed "s/^on('tell') {/on('tell') { }\non('show') {/; s/^on('show') { writeLine(text) }//" rates.madi >late.madi
replay 'a stream later' 0 rates.gibo late.madi
has 'over 200 True' out
[ "$(grep -v over out | head -3 | cut -d' ' -f1 | tr '\n' ' ')" = 'message message done ' ] || fail 'wrong order'
sed "s/stream(\(.*\)) { e | writeLine('never') }/fetch(\1)/" rates.madi >other.madi
replay 'not a stream anymore' 1 rates.gibo other.madi
has 'there is no saved reply for that' err

# What comes after a click that should have stopped it
cat >>rates.madi <<END
never('goes on after it was cleared') { cleared? && text != '' }
END
sed "s/^text := ''/&\ncleared? := False/; s/^on('clear') { text = '' }/on('clear') { text = ''; cleared? = True }/" rates.madi >tried.madi
name='try a stream'
"$madi" -l "$lib" try --seed 1 tried.madi >out 2>err && fail 'found nothing'
has 'Broken rule: goes on after it was cleared' out
has 'event for 1, GET' out
replay 'what it found' 0 tried.gibo
name='shorten a stream'
"$madi" -l "$lib" shorten tried.gibo >out 2>err || fail stopped

echo 'Web: all passed'
