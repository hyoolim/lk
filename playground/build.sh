#!/bin/sh
# Builds the playground, the expense tracker and the currency rates into a folder: build.sh path/to/folder. Needs emcc and python3
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=$1
[ -n "$out" ] || { echo "Usage: build.sh path/to/folder" >&2; exit 1; }
mkdir -p "$out"
cp "$root/LICENSE" "$root/THIRD-PARTY-NOTICES.md" "$out"

# Errors in Link use longjmp, which makes everything slower without -sSUPPORT_LONGJMP=wasm
emcc -O3 -std=gnu11 -w -DLK_INSTALL_PATH='""' -I"$root/include" -I"$root/src" -I"$root/src/rt" \
    "$root"/src/*.c "$root"/src/rt/*.c "$here/live.c" -o "$out/link.js" \
    -sSUPPORT_LONGJMP=wasm -sMODULARIZE -sEXPORT_NAME=LinkVM -sSINGLE_FILE -sINVOKE_RUN=0 -sEXIT_RUNTIME=1 \
    -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB -sEXPORTED_RUNTIME_METHODS=FS,callMain,HEAPU8 -sENVIRONMENT=web,worker,node \
    --embed-file "$root/stdlib/Init.lk@/stdlib/Init.lk" \
    --embed-file "$root/stdlib/Replay.lk@/stdlib/Replay.lk" \
    --embed-file "$root/stdlib/Language.lk@/stdlib/Language.lk" \
    --embed-file "$root/stdlib/HTML.lk@/stdlib/HTML.lk" \
    --embed-file "$root/stdlib/HTMLRules.lk@/stdlib/HTMLRules.lk" \
    --embed-file "$root/stdlib/Web.lk@/stdlib/Web.lk" \
    --embed-file "$root/stdlib/Past.lk@/stdlib/Past.lk" \
    --embed-file "$root/stdlib/CodeChange.lk@/stdlib/CodeChange.lk" \
    --embed-file "$root/stdlib/OldCode.lk@/stdlib/OldCode.lk" \
    --embed-file "$root/stdlib/Check.lk@/stdlib/Check.lk" \
    --embed-file "$root/stdlib/CSS.lk@/stdlib/CSS.lk" \
    --embed-file "$root/stdlib/css-from-mdn.lk@/stdlib/css-from-mdn.lk" \
    --embed-file "$here/warnings.lk@/playground/warnings.lk" \
    --embed-file "$here/play.lk@/playground/play.lk" \
    --embed-file "$here/live.lk@/playground/live.lk" \
    --embed-file "$here/draw.lk@/playground/draw.lk" \
    --embed-file "$here/languages@/playground/languages"

# Checks the styles once, here, since a page would have to wait for it
"${EMSDK_NODE:-node}" - "$root" "$out" <<'JS'
const fs = require('fs'), [root, out] = process.argv.slice(2), path = require('path').resolve(out, 'link.js');
const link = require(path);
const check = async name => {
  const printed = [], m = await link({ print: l => printed.push(l), printErr: l => printed.push(l) });
  for (const file of [name, 'make-looks']) m.FS.writeFile(`/${file}.lk`, fs.readFileSync(`${root}/playground/${file}.lk`));
  try { m.callMain(['-l', '/stdlib', '/make-looks.lk', `/${name}.lk`, '/made.css', '/made.lk']); } catch (e) { if (e?.name !== 'ExitStatus') throw e; }
  if (!m.FS.analyzePath('/made.lk').exists) throw Error(printed.join('\n'));
  fs.writeFileSync(`${out}/${name}.css`, m.FS.readFile('/made.css'));
  return JSON.stringify(m.FS.readFile('/made.lk', { encoding: 'utf8' }));
};
Promise.all([check('looks'), check('play-looks')]).then(([looks, play]) => {
  fs.appendFileSync(path, `\nvar LOOKS = ${looks};\nvar PLAY_LOOKS = ${play};\n`);
}).catch(e => { console.error(e.message); process.exitCode = 1; });
JS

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
    for name in ("page", "infra", "billing", "home", "bee")
}
warnings = (here / "warnings.js").read_text().strip()
page = (here / "index.html").read_text().replace("@@WARNINGS@@", warnings)
page = page.replace("@@LOOKS@@", (out / "play-looks.css").read_text().strip())
page = page.replace("@@DATA@@", json.dumps(data).replace("<", "\\u003c"))
(out / "index.html").write_text(page)

# These are pages of their own, with the same link.js next to them
for name in ("expenses", "rates"):
    page = (here / f"{name}.html").read_text().replace("@@LOOKS@@", (out / "looks.css").read_text().strip()).replace("@@WARNINGS@@", warnings)
    code = (here / "examples" / f"{name}.lk").read_text()
    (out / f"{name}.html").write_text(page.replace("@@CODE@@", code.replace("&", "&amp;").replace("<", "&lt;")))

(out / "looks.css").unlink()
(out / "play-looks.css").unlink()
(out / "web.js").write_text((here / "web.js").read_text())
PY
