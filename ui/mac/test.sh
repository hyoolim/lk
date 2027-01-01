#!/bin/sh
# Clicks through Meals in the window that madi run opens on a Mac, and then gives it recordings from other devices.
# Usage: test.sh path/to/new/folder
# The folder gets mac.gibo, which is what was done in the window, and pictures. Needs make build PRESET=release, and the
# permissions for Accessibility and Screen Recording for the terminal. The Mac can't be used in the meantime
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$1
[ -n "$out" ] && [ ! -e "$out" ] || { echo "Usage: test.sh path/to/new/folder" >&2; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd -P)
cp "$root/ui/meals.madi" "$root/ui/meals.sites" "$out"
xcrun swiftc -parse-as-library "$root"/ui/mac/Tests/*.swift -o "$out/tapping"

# A folder for recordings that isn't the one of whoever runs this
export CFFIXED_USER_HOME="$out/home"

# The recipes that the tests know. Nothing listens on the other port
"$root/build/release/madi" -l "$root/stdlib" run --port 8091 "$root/tests/ui/recipes.madi" </dev/null &
recipes=$!
trap 'kill $recipes; pkill -f "$out/meals.madi" || true' EXIT
online=http://localhost:8091
offline=http://localhost:1

open_window() {
    MADI_WEB=$1 "$root/build/release/madi" -l "$root/stdlib" run "$out/meals.madi" 2>"$out/terminal" &
    madi=$!
    for _ in $(seq 100); do
        window=$(pgrep -f "/Meals $out/meals.madi") && return
        sleep 0.1
    done
    echo 'There is no window' >&2
    exit 1
}
ends() { wait $madi || { echo "madi run ended with status $?" >&2; cat "$out/terminal" >&2; exit 1; }; }
saved() { ls "$out"/home/Library/Application\ Support/Madi/meals-*/saved.gibo; }

open_window $offline
"$out/tapping" offline "$window" "$out"
ends
open_window $online
"$out/tapping" meals "$window" "$out"
ends
cp "$(saved)" "$out/mac.gibo"

# Only what someone did is in the recording. Here that is one Escape and one way back
[ "$(grep -c '^click .* close$' "$out/mac.gibo")" = 1 ] && [ "$(grep -c '^click .* back$' "$out/mac.gibo")" = 1 ] || { echo 'The recording has steps that nobody did' >&2; exit 1; }

# A change of the program is there without starting it again
open_window $offline
sed -i '' "s/? 'Recipes' ! chosen/? 'Dishes' ! chosen/" "$out/meals.madi"
"$out/tapping" changed "$window" "$out"
grep -q 'Going on with the changed meals.madi' "$out/terminal" || { cat "$out/terminal" >&2; exit 1; }

# Nothing stays when the window is gone. That's how Ctrl-C ends it too, which a script can't do for what it has started
kill "$window"
wait $madi || true
sleep 1
! pgrep -f "$out/meals.madi" >/dev/null || { echo 'Something still runs after the window is gone' >&2; exit 1; }
cp "$root/ui/meals.madi" "$out"

for from in web android iphone; do
    cp "$root/tests/ui/meals-$from.gibo" "$(saved)"
    open_window $offline
    "$out/tapping" elsewhere "$window" "$out"
    ends
done
echo "All of it works. The recording is $out/mac.gibo"
