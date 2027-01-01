#!/bin/sh
# Taps through Meals on the Android device or emulator that's connected, and then gives it recordings from the other
# devices, in dark mode. After that the screen becomes as big as that of a tablet for a moment.
# Usage: test.sh path/to/new/folder
# The folder gets android.gibo, which is what was done on the device, and pictures. What the app had saved there is gone
# after this. Needs the Android SDK, and Madi from make build PRESET=release, or another one in MADI
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$1
[ -n "$out" ] && [ ! -e "$out" ] || { echo "Usage: test.sh path/to/new/folder" >&2; exit 1; }
madi=${MADI:-$here/../../build/release/madi}
command -v "$madi" >/dev/null || { echo "$madi isn't there. Run make build PRESET=release first" >&2; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd)
app=io.github.hyoolim.madi.meals
recordings="$here/../../tests/ui"

(cd "$here" && ./gradlew --console=plain -q :app:installDebug :app:installDebugAndroidTest)

# The recipes that the tests know, on a port that the device can reach
"$madi" -l "$here/../../stdlib" run --port 8091 "$recordings/recipes.madi" </dev/null &
recipes=$!
trap 'kill $recipes' EXIT
adb reverse tcp:8091 tcp:8091 >/dev/null

run_test() {
    echo "$1 $2"
    adb shell am instrument -w -e class "io.github.hyoolim.madi.MealsTests#$1" "$app.test/androidx.test.runner.AndroidJUnitRunner" >"$out/$1$2.txt" </dev/null
    grep -q '^OK (1 test)' "$out/$1$2.txt" || failed=1
    adb exec-out run-as "$app" tar -cf - -C files pictures </dev/null | tar -xf - -C "$out" || true
    adb shell run-as "$app" rm -rf files/pictures
    [ ! -f "$out/pictures/from-elsewhere.jpg" ] || mv "$out/pictures/from-elsewhere.jpg" "$out/from-$2.jpg"
    [ -z "$failed" ] || { cat "$out/$1$2.txt" >&2; adb logcat -d -t 300 '*:E' >&2; exit 1; }
}

# The app opens what was saved last, so this is like opening a recording that someone sent
give() {
    adb shell am force-stop "$app"
    adb shell "run-as $app sh -c 'mkdir -p files && cat > files/saved.gibo'" <"$recordings/$1"
}

adb shell pm clear "$app" >/dev/null
run_test meals
adb exec-out run-as "$app" cat files/saved.gibo >"$out/android.gibo"

# Only what someone did is in the recording. Here that's one tap on Cancel and one on the way back
[ "$(grep -c '^click .* close$' "$out/android.gibo")" = 1 ] && [ "$(grep -c '^click .* back$' "$out/android.gibo")" = 1 ] || { echo 'The recording has steps that nobody did' >&2; exit 1; }

# The app has to end up with the same as the device that made the recording
trap 'kill $recipes; adb shell cmd uimode night no; adb shell wm size reset; adb shell wm density reset' EXIT
adb shell cmd uimode night yes
for from in web iphone mac; do
    [ -f "$recordings/meals-$from.gibo" ] || continue
    give "meals-$from.gibo"
    run_test recordingFromElsewhere $from
done
adb shell cmd uimode night no

adb shell wm size 2560x1600
adb shell wm density 320
run_test besideEachOther
