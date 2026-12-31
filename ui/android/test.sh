#!/bin/sh
# Taps through an app on the Android device or emulator that's connected, and then gives it recordings from a browser
# and from an iPhone, in dark mode. After that the screen becomes as big as that of a tablet for a moment.
# Usage: test.sh path/to/new/folder [Groceries or Habits]
# The folder gets android.gibo, which is what was done on the device, and pictures. What the app had saved there is gone
# after this. Needs the Android SDK
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
[ -n "$out" ] && [ ! -e "$out" ] || { echo "Usage: test.sh path/to/new/folder [Groceries or Habits]" >&2; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd)
name=${2:-Groceries}
case $name in
Groceries) test=shopping ;;
Habits) test=habits ;;
*) echo "There is no $name" >&2; exit 1 ;;
esac
small=$(echo "$name" | tr '[:upper:]' '[:lower:]')
app=io.github.hyoolim.madi.$small
recordings="$here/../../tests/ui"

(cd "$here" && ./gradlew --console=plain -q ":app:install${name}Debug" ":app:install${name}DebugAndroidTest")

run_test() {
    echo "$1"
    adb shell am instrument -w -e class "io.github.hyoolim.madi.${name}Tests#$1" "$app.test/androidx.test.runner.AndroidJUnitRunner" >"$out/$1.txt" </dev/null
    grep -q '^OK (1 test)' "$out/$1.txt" || failed=1
    adb exec-out run-as "$app" tar -cf - -C files pictures </dev/null | tar -xf - -C "$out" || true
    [ -z "$failed" ] || { cat "$out/$1.txt" >&2; adb logcat -d -t 300 '*:E' >&2; exit 1; }
}

# The app opens what was saved last, so this is like opening a recording that someone sent
give() {
    adb shell am force-stop "$app"
    adb shell "run-as $app sh -c 'mkdir -p files && cat > files/saved.gibo'" <"$recordings/$1"
}

adb shell pm clear "$app" >/dev/null
run_test $test
adb exec-out run-as "$app" cat files/saved.gibo >"$out/android.gibo"

# Only what someone did is in the recording. For the shopping list that's one tap on Cancel and one on the way back
if [ "$name" = Groceries ]; then
    [ "$(grep -c '^click .* cancel$' "$out/android.gibo")" = 1 ] && [ "$(grep -c '^click .* back$' "$out/android.gibo")" = 1 ] || { echo 'The recording has steps that nobody did' >&2; exit 1; }
fi

give "$small-web.gibo"
run_test recordingFromElsewhere

# The app has to end up with the same as the phone that made the recording
trap 'adb shell cmd uimode night no; adb shell wm size reset; adb shell wm density reset' EXIT
adb shell cmd uimode night yes
give "$small-iphone.gibo"
run_test recordingFromIphone
adb shell cmd uimode night no

adb shell wm size 2560x1600
adb shell wm density 320
give "$small-web.gibo"
run_test besideEachOther
