#!/bin/sh
# Builds an app for browsers into a folder: build.sh path/to/app.madi path/to/folder. Needs emcc and python3
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$(dirname "$here")")
app=$1
out=$2
[ -n "$out" ] || { echo "Usage: build.sh path/to/app.madi path/to/folder" >&2; exit 1; }
mkdir -p "$out"

# What live.madi needs, without the pages and fonts of the playground
set --
for file in "$root"/playground/*.madi; do
    set -- "$@" --embed-file "$file@/playground/$(basename "$file")"
done

emcc -O3 -std=gnu11 -w -DMADI_INSTALL_PATH='""' -DMADI_VERSION="\"$("$root/version.sh")\"" -I"$root/include" -I"$root/src" -I"$root/src/rt" \
    "$root"/src/*.c "$root"/src/rt/*.c "$root/ui/host.c" -o "$out/madi.js" \
    -sSUPPORT_LONGJMP=wasm -sMODULARIZE -sEXPORT_NAME=MadiVM -sSINGLE_FILE -sINVOKE_RUN=0 -sEXIT_RUNTIME=1 \
    -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB -sEXPORTED_FUNCTIONS=_main,_ui_start,_ui_send \
    -sEXPORTED_RUNTIME_METHODS=FS,ccall -sENVIRONMENT=web,node \
    --embed-file "$root/stdlib@/stdlib" --embed-file "$root/ui/languages@/ui/languages" "$@"

# The sites that the app may use are in a file next to it, if there are any
python3 - "$here/index.html" "$app" "$root/playground/web.js" "$out/index.html" <<'PY'
import html, sys
from pathlib import Path

page, app, web, out = map(Path, sys.argv[1:])
sites = app.with_suffix(".sites")
sites = " ".join(sites.read_text().split()) if sites.exists() else ""
page = page.read_text().replace("@@WEB@@", web.read_text()).replace("@@SITES@@", sites)
out.write_text(page.replace("@@NAME@@", app.name).replace("@@CODE@@", html.escape(app.read_text(), quote=False)))
PY
