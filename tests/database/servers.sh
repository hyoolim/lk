#!/bin/sh
# Runs database.py with a real Postgres and a real MySQL that are installed here, for computers without Docker such as
# the Macs of GitHub. Both only listen on this computer, and are gone at the end.
# Usage: servers.sh path/to/madi path/to/stdlib [count]
set -u
here=$(cd "$(dirname "$0")" && pwd)
madi=$1
lib=$2
count=${3:-12}
dir=$(mktemp -d)
failed=0
stop() {
    [ -f "$dir/postgres/postmaster.pid" ] && pg_ctl -D "$dir/postgres" -m immediate stop >/dev/null 2>&1
    [ -f "$dir/mysql.pid" ] && kill "$(cat "$dir/mysql.pid")" && sleep 2
    rm -rf "$dir"
}
trap stop EXIT

echo test >"$dir/password"

if initdb -D "$dir/postgres" -U test --auth=scram-sha-256 --pwfile="$dir/password" >"$dir/log" 2>&1 &&
    pg_ctl -D "$dir/postgres" -w -o "-p 15433 -c listen_addresses=127.0.0.1 -k $dir" -l "$dir/log" start >/dev/null; then
    python3 "$here/database.py" "$madi" "$lib" 1 "$count" postgres://test:test@127.0.0.1:15433/postgres || failed=1
else
    cat "$dir/log"
    failed=1
fi

if mysqld --no-defaults --initialize-insecure --datadir="$dir/mysql" >"$dir/log" 2>&1; then
    mysqld --no-defaults --datadir="$dir/mysql" --port=13307 --bind-address=127.0.0.1 --socket="$dir/s" \
        --mysqlx=OFF --pid-file="$dir/mysql.pid" >"$dir/log" 2>&1 &
    tries=0
    until mysqladmin --no-defaults -u root -S "$dir/s" ping >/dev/null 2>&1 || [ $tries = 120 ]; do
        tries=$((tries + 1))
        sleep 0.5
    done
    python3 "$here/database.py" "$madi" "$lib" 1 "$count" mysql://root@127.0.0.1:13307/mysql || { tail -5 "$dir/log"; failed=1; }
else
    cat "$dir/log"
    failed=1
fi

exit $failed
