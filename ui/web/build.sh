#!/bin/sh
# Builds an app for browsers into a folder: build.sh path/to/app.madi path/to/folder. Needs emcc, and Madi from
# make build PRESET=release, or another one in MADI
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$(dirname "$here")")
app=$1
out=$2
[ -n "$out" ] || { echo "Usage: build.sh path/to/app.madi path/to/folder" >&2; exit 1; }

# Makes the page at the end
madi=${MADI:-$root/build/release/madi}
command -v "$madi" >/dev/null || { echo "$madi isn't there. Run make build PRESET=release first" >&2; exit 1; }
mkdir -p "$out"

# What live.madi needs, without the pages and fonts of the playground
set --
for file in "$root"/playground/*.madi; do
    [ "$(basename "$file")" = make_pages.madi ] || set -- "$@" --embed-file "$file@/playground/$(basename "$file")"
done

emcc -O3 -std=gnu11 -w -DMADI_INSTALL_PATH='""' -DMADI_VERSION="\"$("$root/version.sh")\"" -I"$root/include" -I"$root/src" -I"$root/src/rt" \
    "$root"/src/*.c "$root"/src/rt/*.c "$root/ui/host.c" -o "$out/madi.js" \
    -sSUPPORT_LONGJMP=wasm -sMODULARIZE -sEXPORT_NAME=MadiVM -sSINGLE_FILE -sINVOKE_RUN=0 -sEXIT_RUNTIME=1 \
    -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB -sEXPORTED_FUNCTIONS=_main,_ui_start,_ui_send \
    -sEXPORTED_RUNTIME_METHODS=FS,ccall -sENVIRONMENT=web,node \
    --embed-file "$root/stdlib@/stdlib" --embed-file "$root/ui/languages@/ui/languages" "$@"

"$madi" -l "$root/stdlib" "$here/make_page.madi" "$app" "$out/index.html"
