#!/bin/sh
# Tests AI models in programs, and recording and replaying them, with a server that pretends to be one
# Usage: ai.sh path/to/madi path/to/stdlib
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

# Usage: replay name want arguments...
replay() {
    name=$1
    want=$2
    shift 2
    "$madi" -l "$lib" replay "$@" >out 2>err </dev/null
    got=$?
    [ "$got" = "$want" ] || fail "exit $got instead of $want"
}

has() {
    grep -qF -- "$1" "$2" || fail "no \"$1\" in $2"
}

requests() {
    wc -l <log | tr -d ' '
}

# An AI model, in a program with steps and in a script
sed "s#SITE#$site#g" "$here/ai.madi" >ai.madi
rm -f ./*.gibo
name='an AI model'
{
    printf 'ask=chai\nbit=one two\norder=mint\nlog=x\n'

    # Without more to type, the program can't ask again after looking for the tea
    tries=0
    until grep -qF 'You said 3 left' out || [ $tries -ge 300 ]; do
        tries=$((tries + 1))
        sleep 0.1
    done
} | "$madi" -l "$lib" record --web "$site" ai.madi >out 2>err || fail stopped
has 'Looked for chai' out
has 'You said 3 left' out
has 'one|two|' out
has '2 mint, hot True' out
before=$(requests)
mv ai.gibo first.gibo
replay 'an AI model again' 0 first.gibo
has 'You said 3 left' out
[ "$(requests)" = "$before" ] || fail 'it contacted the server'
name='an AI model without --web'
printf 'ask=chai\n' | "$madi" -l "$lib" run ai.madi >out 2>err
has 'To let it use the web, name the sites: madi run --web' err
name='madi check knows AI'
"$madi" -l "$lib" check ai.madi >out 2>err || fail 'found something'
name='try an AI model'
"$madi" -l "$lib" try --count 12 --seed 1 ai.madi >out 2>err && fail 'found nothing'
has 'Broken rule: more than five' out
name='try Claude'
sed "s/^ai := .*/ai := AI.claude('opus', secret('KEY'))/" ai.madi >claude.madi
"$madi" -l "$lib" try --count 12 --seed 1 claude.madi >out 2>err && fail 'found nothing'
has 'Broken rule: more than five' out
name='an AI model in a script'
cat >script.madi <<END
Order := type { name : String, count : Integer, hot? : Boolean }
ai := AI.like_openai('$site/ai', 'm', Nil)
writeLine(ai.ask('tea'))
ai.ask('a b') { part | writeLine(part, '.') }
writeLine(AI, ' ', ai.ask('mint', Order).count)
site := '$site'
access := Web.access([site], [Web.secret('KEY', site, 'hidden-value')])
secret := AI.over(access).like_openai(site ++ '/ai', 'm', access.secret('KEY'))
writeLine(secret.ask('tea'))
secret.ask('c') { part | writeLine(part, '.') }
gone := AI.like_openai('$site/ai', 'm', Nil).with { address = 'http://127.0.0.1:1'; retries = 1 }
once {
    rescue { e : AI.Failed | writeLine(e.reason) }
    gone.ask('tea')
}
END
"$madi" -l "$lib" script.madi >out 2>err || fail stopped
[ "$(tr '\n' ' ' <out)" = 'You said tea a. b. AI 2 You said tea c. no answer ' ] || fail 'printed something else'
[ "$(grep -c 'Bearer hidden-value' log)" = 2 ] || fail 'sent no key'

echo 'AI: all passed'
