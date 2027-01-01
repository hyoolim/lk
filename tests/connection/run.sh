#!/bin/sh
# Tests Connection with a server on this computer, also encrypted. Needs python3 and openssl
# Usage: run.sh path/to/madi path/to/stdlib
here=$(cd "$(dirname "$0")" && pwd)
dir=$(mktemp -d)
python3 "$here/server.py" "$dir" >"$dir/ports" 2>"$dir/err" &
server=$!
trap 'kill $server 2>/dev/null; rm -rf "$dir"' EXIT
tries=0
until [ -s "$dir/ports" ]; do
    tries=$((tries + 1))
    [ $tries -lt 600 ] || { echo 'FAILED: the server did not start'; cat "$dir/err"; exit 1; }
    sleep 0.1
done

# These must not change anything, since nothing here is for the web
http_proxy=http://127.0.0.1:1 https_proxy=http://127.0.0.1:1 all_proxy=http://127.0.0.1:1 \
    "$1" -l "$2" "$here/connection.madi" "$dir" $(cat "$dir/ports")
