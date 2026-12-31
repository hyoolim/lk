#!/bin/sh
# Taps through the app on an iPhone simulator, and then gives it a recording from a browser. Usage: test.sh path/to/new/folder
# The folder gets iphone.gibo, which is what was done on the phone, and pictures. Needs a Mac with Xcode
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
[ -n "$out" ] && [ ! -e "$out" ] || { echo "Usage: test.sh path/to/new/folder" >&2; exit 1; }
mkdir -p "$out"
app=io.github.hyoolim.madi.groceries

# The last iPhone in the list, which is of the newest iOS that this Mac has
phone=$(xcrun simctl list devices available | awk '/^--/ { ios = /iOS/ } ios && /iPhone/' | tail -1 | grep -oE '[0-9A-F-]{36}')
[ -n "$phone" ] || { echo 'There is no iPhone simulator. Xcode can download one' >&2; exit 1; }
xcrun simctl bootstatus "$phone" -b >/dev/null

build() {
    xcodebuild "$@" -quiet -project "$here/Groceries.xcodeproj" -scheme Groceries -destination "id=$phone" -derivedDataPath "$out/build"
}
run_test() {
    build test-without-building -parallel-testing-enabled NO -resultBundlePath "$out/$1.xcresult" "-only-testing:GroceriesTests/GroceriesTests/$1" || failed=1
    xcrun xcresulttool export attachments --path "$out/$1.xcresult" --output-path "$out/$1"
    [ -z "$failed" ] || exit 1
}
saved() { echo "$(xcrun simctl get_app_container "$phone" "$app" data)/Library/Application Support/saved.gibo"; }

build build-for-testing
run_test testShopping
cp "$(saved)" "$out/iphone.gibo"

# Only what someone did is in the recording, and that's one tap on Cancel
[ "$(grep -c '^click .* cancel$' "$out/iphone.gibo")" = 1 ] || { echo 'The recording has steps that nobody did' >&2; exit 1; }

# The app opens what was saved last, so this is like opening a recording that someone sent
xcrun simctl terminate "$phone" "$app" 2>/dev/null || true
cp "$here/../../tests/ui/web.gibo" "$(saved)"
run_test testRecordingFromElsewhere
