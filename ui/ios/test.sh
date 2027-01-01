#!/bin/sh
# Taps through Meals on an iPhone simulator, and then gives it recordings from the other devices.
# Usage: test.sh path/to/new/folder
# The folder gets iphone.gibo, which is what was done on the phone, and pictures. If there's an iPad simulator too, that
# opens the same recording. Needs a Mac with Xcode, and Madi from make build PRESET=release, or another one in MADI
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
[ -n "$out" ] && [ ! -e "$out" ] || { echo "Usage: test.sh path/to/new/folder" >&2; exit 1; }
madi=${MADI:-$here/../../build/release/madi}
command -v "$madi" >/dev/null || { echo "$madi isn't there. Run make build PRESET=release first" >&2; exit 1; }
mkdir -p "$out"
name=Meals
app=io.github.hyoolim.madi.meals
recordings="$here/../../tests/ui"

# The last one in the list, which is of the newest iOS that this Mac has. Usage: find_device iPhone
find_device() {
    xcrun simctl list devices available | awk -v kind="$1" '/^--/ { ios = /iOS/ } ios && $0 ~ kind' | tail -1 | grep -oE '[0-9A-F-]{36}'
}
phone=$(find_device iPhone) || { echo 'There is no iPhone simulator. Xcode can download one' >&2; exit 1; }

start_phone() {
    was_on=
    xcrun simctl list devices booted | grep -q "$phone" && was_on=yes
    xcrun simctl bootstatus "$phone" -b >/dev/null

    # On a slow Mac, Xcode doesn't know any simulators for a while
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        ! xcodebuild -showdestinations -project "$here/Apps.xcodeproj" -scheme "$name" 2>/dev/null | grep -q "$phone" || return 0
        sleep 5
    done
    echo "Xcode can't find the simulator $phone" >&2
    exit 1
}
start_phone

build() {
    xcodebuild "$@" -quiet -project "$here/Apps.xcodeproj" -scheme "$name" -destination "id=$phone" -derivedDataPath "$out/build"
}
run_test() {
    result="$out/$1$2"
    build test-without-building -parallel-testing-enabled NO -resultBundlePath "$result.xcresult" "-only-testing:MealsTests/MealsTests/$1" || failed=1
    xcrun xcresulttool export attachments --path "$result.xcresult" --output-path "$result"
    [ -z "$failed" ] || {
        xcrun xcresulttool get test-results summary --path "$result.xcresult" | grep -A20 '"testFailures"' >&2
        exit 1
    }
}
saved() { echo "$(xcrun simctl get_app_container "$phone" "$app" data)/Library/Application Support/saved.gibo"; }

# The recipes that the tests know
"$madi" -l "$here/../../stdlib" run --port 8091 "$recordings/recipes.madi" </dev/null &
recipes=$!
trap 'kill $recipes' EXIT

build build-for-testing
run_test testMeals
cp "$(saved)" "$out/iphone.gibo"

# Only what someone did is in the recording. Here that's one tap on Cancel and one on the way back
[ "$(grep -c '^click .* close$' "$out/iphone.gibo")" = 1 ] && [ "$(grep -c '^click .* back$' "$out/iphone.gibo")" = 1 ] || { echo 'The recording has steps that nobody did' >&2; exit 1; }

# The app opens what was saved last, so this is like opening a recording that someone sent
for from in web android mac; do
    [ -f "$recordings/meals-$from.gibo" ] || continue
    xcrun simctl terminate "$phone" "$app" 2>/dev/null || true
    cp "$recordings/meals-$from.gibo" "$(saved)"
    run_test testRecordingFromElsewhere $from
done

pad=$(find_device iPad) || { echo 'There is no iPad simulator, so that was not tried'; exit 0; }

# Two simulators at once are too much for a small Mac. One that someone had open stays
[ -n "$was_on" ] || xcrun simctl shutdown "$phone"
phone=$pad
start_phone
build build-for-testing
run_test testBesideEachOther
