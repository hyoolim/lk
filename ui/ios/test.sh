#!/bin/sh
# Taps through an app on an iPhone simulator, and then gives it recordings from a browser and from Android.
# Usage: test.sh path/to/new/folder [Groceries or Habits]
# The folder gets iphone.gibo, which is what was done on the phone, and pictures. If there's an iPad simulator too, that
# opens the same recording. Needs a Mac with Xcode
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
[ -n "$out" ] && [ ! -e "$out" ] || { echo "Usage: test.sh path/to/new/folder [Groceries or Habits]" >&2; exit 1; }
mkdir -p "$out"
name=${2:-Groceries}
case $name in
Groceries) test=testShopping ;;
Habits) test=testHabits ;;
*) echo "There is no $name" >&2; exit 1 ;;
esac
small=$(echo "$name" | tr '[:upper:]' '[:lower:]')
app=io.github.hyoolim.madi.$small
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
    build test-without-building -parallel-testing-enabled NO -resultBundlePath "$out/$1.xcresult" "-only-testing:${name}Tests/${name}Tests/$1" || failed=1
    xcrun xcresulttool export attachments --path "$out/$1.xcresult" --output-path "$out/$1"
    [ -z "$failed" ] || {
        xcrun xcresulttool get test-results summary --path "$out/$1.xcresult" | grep -A20 '"testFailures"' >&2
        exit 1
    }
}
saved() { echo "$(xcrun simctl get_app_container "$phone" "$app" data)/Library/Application Support/saved.gibo"; }

build build-for-testing
run_test $test
cp "$(saved)" "$out/iphone.gibo"

# Only what someone did is in the recording. For the shopping list that's one tap on Cancel and one on the way back
if [ "$name" = Groceries ]; then
    [ "$(grep -c '^click .* cancel$' "$out/iphone.gibo")" = 1 ] && [ "$(grep -c '^click .* back$' "$out/iphone.gibo")" = 1 ] || { echo 'The recording has steps that nobody did' >&2; exit 1; }
fi

# The app opens what was saved last, so this is like opening a recording that someone sent
give() {
    xcrun simctl terminate "$phone" "$app" 2>/dev/null || true
    cp "$recordings/$1" "$(saved)"
}
give "$small-web.gibo"
run_test testRecordingFromElsewhere
give "$small-android.gibo"
run_test testRecordingFromAndroid

pad=$(find_device iPad) || { echo 'There is no iPad simulator, so that was not tried'; exit 0; }

# Two simulators at once are too much for a small Mac. One that someone had open stays
[ -n "$was_on" ] || xcrun simctl shutdown "$phone"
phone=$pad
start_phone
build build-for-testing
xcrun simctl install "$phone" "$out/build/Build/Products/Debug-iphonesimulator/$name.app"
mkdir -p "$(dirname "$(saved)")"
give "$small-web.gibo"
run_test testBesideEachOther
