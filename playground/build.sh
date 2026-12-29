#!/bin/sh
# Builds the playground, the expense tracker and the currency rates into a folder: build.sh path/to/folder. Needs emcc and python3
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=$1
[ -n "$out" ] || { echo "Usage: build.sh path/to/folder" >&2; exit 1; }
mkdir -p "$out"

# Errors in Link use longjmp, which makes everything slower without -sSUPPORT_LONGJMP=wasm
emcc -O3 -std=gnu11 -w -DLK_INSTALL_PATH='""' -I"$root/include" -I"$root/src" -I"$root/src/rt" \
    "$root"/src/*.c "$root"/src/rt/*.c "$here/live.c" -o "$out/link.js" \
    -sSUPPORT_LONGJMP=wasm -sMODULARIZE -sEXPORT_NAME=LinkVM -sSINGLE_FILE -sINVOKE_RUN=0 -sEXIT_RUNTIME=1 \
    -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB -sEXPORTED_RUNTIME_METHODS=FS,callMain,HEAPU8 -sENVIRONMENT=web,worker,node \
    --embed-file "$root/stdlib/Init.lk@/stdlib/Init.lk" \
    --embed-file "$root/stdlib/Replay.lk@/stdlib/Replay.lk" \
    --embed-file "$root/stdlib/Language.lk@/stdlib/Language.lk" \
    --embed-file "$root/stdlib/HTML.lk@/stdlib/HTML.lk" \
    --embed-file "$root/stdlib/Web.lk@/stdlib/Web.lk" \
    --embed-file "$here/main.lk@/playground/main.lk" \
    --embed-file "$here/live.lk@/playground/live.lk" \
    --embed-file "$here/draw.lk@/playground/draw.lk" \
    --embed-file "$here/languages@/playground/languages"

# The page holds the examples and languages, so the code tabs can show them
python3 - "$here" "$out" <<'PY'
import json, sys
from pathlib import Path

here, out = Path(sys.argv[1]), Path(sys.argv[2])
data = {
    name: {
        "words": (here / "languages" / f"{name}.lk").read_text(),
        "gibo": (here / "examples" / f"{name}.gibo").read_text(),
    }
    for name in ("page", "infra", "bee", "game")
}
page = (here / "index.html").read_text()
page = page.replace("@@DATA@@", json.dumps(data).replace("<", "\\u003c"))
(out / "index.html").write_text(page)

# These are pages of their own, with the same link.js next to them
for name in ("expenses", "rates"):
    page = (here / f"{name}.html").read_text()
    code = (here / "examples" / f"{name}.lk").read_text()
    (out / f"{name}.html").write_text(page.replace("@@CODE@@", code.replace("&", "&amp;").replace("<", "&lt;")))

(out / "web.js").write_text((here / "web.js").read_text())
PY
