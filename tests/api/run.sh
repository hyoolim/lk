#!/bin/sh
# Tests madi api, and a recorded program with a file that it wrote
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

fail() {
    echo "FAILED: $name: $1"
    cat out err
    exit 1
}

# Usage: run name want arguments...
run() {
    name=$1
    want=$2
    shift 2
    "$madi" -l "$lib" "$@" >out 2>err </dev/null
    got=$?
    [ "$got" = "$want" ] || fail "exit $got instead of $want"
}

has() {
    grep -qF -- "$1" "$2" || fail "no \"$1\" in $2"
}

# Without --to, it says what there is
run list 0 api "$site/tea.yaml"
has 'teas_list      GET    /teas  List the teas, see the guide' out
has "12 calls. To write a file with some of them: madi api $site/tea.yaml --only name --to file.madi" err
run 'list some' 0 api "$site/tea.yaml" --only 'teas/get'
has '1 call. ' err
[ "$(wc -l <out | tr -d ' ')" = 1 ] || fail 'listed more'

# Writing a file, and writing it again as its first lines say
run write 0 api "$site/tea.yaml" --only 'teas_*' --only login --field 'LoginReply.access_token=Secret' --to tea.madi
has 'Wrote tea.madi with 7 calls and 8 types' err
has "#   madi api $site/tea.yaml --only 'teas_*' --only login --field LoginReply.access_token=Secret --to tea.madi" tea.madi
run check 0 check tea.madi
run format 0 format --check tea.madi
cp tea.madi before.madi
run again 0 api tea.madi
cmp -s tea.madi before.madi || fail 'wrote something else'
run 'one more call' 0 api tea.madi --only events --field 'Tea.name=one_of("it'\''s")' --nullable
has '--only events' tea.madi
has "--field 'Tea.name=one_of(\"it'\\''s\")' --nullable --to tea.madi" tea.madi
run 'again with quotes' 0 api tea.madi
cp before.madi tea.madi

run 'all of it' 0 api "$site/tea.yaml" --to all.madi
has 'Left out picture_add, since it sends multipart/form-data' err
has "LoginReply.access_token would be in a recording. To keep it out, add --field 'LoginReply.access_token=Secret'" err

# What doesn't work
run 'no such address' 1 api "$site/v1/nope"
has "Cannot get $site/v1/nope: the server answered 401" err
run 'no such file' 1 api nope.madi
has 'There is no nope.madi' err
run 'another file' 1 api before.txt.madi
echo 'writeLine(1)' >mine.madi
run 'somebody wrote it' 1 api mine.madi
has "mine.madi isn't a file that madi api wrote" err
run 'a wrong name' 1 api tea.madi --to tea.txt
has '--to needs a name that ends with .madi' err
run 'a wrong field' 1 api tea.madi --field Tea.name
has "--field needs a field and its type, such as 'Issue.body=String?', not 'Tea.name'" err

run 'a broken field' 1 api tea.madi --field 'Tea.name=one_of('
has "--field cannot read the type in 'Tea.name=one_of('" err

# In a program with steps, all of it is recorded apart from the keys
sed "s#SITE#$site#" "$here/shop.madi" >shop.madi
run 'check the program' 0 check shop.madi
name=record

# At the end nothing new is sent, so this waits for the last reply first
clicks() {
    printf 'list\nadd\nmissing\nwrong\nlogin\n'
    tries=0
    until grep -q '^logged in' out || [ $tries = 100 ]; do
        tries=$((tries + 1))
        sleep 0.1
    done
}
clicks | TEA_KEY=key-of-tea "$madi" -l "$lib" record --web "$site" --secret TEA_KEY shop.madi >out 2>err || fail stopped
has 'Sencha 4.5 2026-12-31' out
has 'added Oolong' out
has '404 teas_get got 404: There is no such tea' out
has "price in the JSON must be a Number, not Nil. If that's how it is, write the file again with --field 'Tea.price=Number?'" out
has 'logged in 1' out
has 'GET /v1/teas?page%5Bsize%5D=2 Bearer key-of-tea' log
has 'GET /v1/teas Bearer token-of-jo' log
grep -qF -e key-of-tea -e token-of-jo shop.gibo out && fail 'the recording has a key'
cp out live
requests=$(wc -l <log)
run replay 0 replay shop.gibo
cmp -s live out || fail 'printed something else'
[ "$(wc -l <log)" = "$requests" ] || fail 'it contacted the server'

# madi try makes up replies that fit the types
run try 1 try --seed 1 --count 60 shop.madi
has 'Broken rule: prices are not below 0' out
has 'Found 1 way to break it' err
echo 'madi api works'
