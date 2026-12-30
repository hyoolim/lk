#!/bin/sh
# Builds the playground, the expense tracker and the currency rates into a folder: build.sh path/to/folder. Needs emcc and python3
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=$1
[ -n "$out" ] || { echo "Usage: build.sh path/to/folder" >&2; exit 1; }
mkdir -p "$out"
cp "$root/LICENSE" "$root/THIRD-PARTY-NOTICES.md" "$out"

# Emscripten puts some of its own code into madi.js, and of musl, the C library
tools=$(em-config EMSCRIPTEN_ROOT)
for part in Emscripten:LICENSE musl:system/lib/libc/musl/COPYRIGHT; do
    printf '\n## %s\n\n```text\n' "${part%%:*}"
    cat "$tools/${part#*:}"
    printf '```\n'
done >>"$out/THIRD-PARTY-NOTICES.md"

# Errors in Madi use longjmp, which makes everything slower without -sSUPPORT_LONGJMP=wasm
emcc -O3 -std=gnu11 -w -DMADI_INSTALL_PATH='""' -I"$root/include" -I"$root/src" -I"$root/src/rt" \
    "$root"/src/*.c "$root"/src/rt/*.c "$here/live.c" -o "$out/madi.js" \
    -sSUPPORT_LONGJMP=wasm -sMODULARIZE -sEXPORT_NAME=MadiVM -sSINGLE_FILE -sINVOKE_RUN=0 -sEXIT_RUNTIME=1 \
    -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB -sEXPORTED_RUNTIME_METHODS=FS,callMain,HEAPU8 -sENVIRONMENT=web,worker,node \
    --embed-file "$root/stdlib/Init.madi@/stdlib/Init.madi" \
    --embed-file "$root/stdlib/Replay.madi@/stdlib/Replay.madi" \
    --embed-file "$root/stdlib/Language.madi@/stdlib/Language.madi" \
    --embed-file "$root/stdlib/HTML.madi@/stdlib/HTML.madi" \
    --embed-file "$root/stdlib/HTMLRules.madi@/stdlib/HTMLRules.madi" \
    --embed-file "$root/stdlib/Web.madi@/stdlib/Web.madi" \
    --embed-file "$root/stdlib/Past.madi@/stdlib/Past.madi" \
    --embed-file "$root/stdlib/CodeChange.madi@/stdlib/CodeChange.madi" \
    --embed-file "$root/stdlib/OldCode.madi@/stdlib/OldCode.madi" \
    --embed-file "$root/stdlib/Check.madi@/stdlib/Check.madi" \
    --embed-file "$root/stdlib/check@/stdlib/check" \
    --embed-file "$root/stdlib/CSS.madi@/stdlib/CSS.madi" \
    --embed-file "$root/stdlib/css-from-mdn.madi@/stdlib/css-from-mdn.madi" \
    --embed-file "$here/warnings.madi@/playground/warnings.madi" \
    --embed-file "$here/play.madi@/playground/play.madi" \
    --embed-file "$here/live.madi@/playground/live.madi" \
    --embed-file "$here/draw.madi@/playground/draw.madi" \
    --embed-file "$here/languages@/playground/languages"

# Checks the styles once, here, since a page would have to wait for it
"${EMSDK_NODE:-node}" - "$root" "$out" <<'JS'
const fs = require('fs'), [root, out] = process.argv.slice(2), path = require('path').resolve(out, 'madi.js');
const madi = require(path);
const check = async name => {
  const printed = [], m = await madi({ print: l => printed.push(l), printErr: l => printed.push(l) });
  for (const file of [name, 'make-looks']) m.FS.writeFile(`/${file}.madi`, fs.readFileSync(`${root}/playground/${file}.madi`));
  try { m.callMain(['-l', '/stdlib', '/make-looks.madi', `/${name}.madi`, '/made.css', '/made.madi']); } catch (e) { if (e?.name !== 'ExitStatus') throw e; }
  if (!m.FS.analyzePath('/made.madi').exists) throw Error(printed.join('\n'));
  fs.writeFileSync(`${out}/${name}.css`, m.FS.readFile('/made.css'));
  return JSON.stringify(m.FS.readFile('/made.madi', { encoding: 'utf8' }));
};
// What the opening looks like, so that the page can show it before Madi is there
const first = async looks => {
  const printed = [], m = await madi({ print: l => printed.push(l), printErr: l => printed.push('stopped\t' + l) });
  m.FS.writeFile('/playground/play-looks-made.madi', JSON.parse(looks));
  m.FS.writeFile('/old.gibo', fs.readFileSync(`${root}/playground/examples/twice.gibo`));
  m.FS.writeFile('/change', '');
  m._play_start();
  m._play_run(0);
  if (!printed.includes('done\tsame') || !printed.some(l => l.startsWith('broken'))) throw Error(printed.join('\n'));
  fs.writeFileSync(`${out}/first.json`, JSON.stringify(printed));
};
Promise.all([check('looks'), check('play-looks')]).then(async ([looks, play]) => {
  await first(play);
  fs.appendFileSync(path, `\nvar LOOKS = ${looks};\nvar PLAY_LOOKS = ${play};\n`);
}).catch(e => { console.error(e.message); process.exitCode = 1; });
JS

# The page holds the examples and languages, so the code tabs can show them
python3 - "$here" "$out" <<'PY'
import base64, json, sys
from pathlib import Path

here, out = Path(sys.argv[1]), Path(sys.argv[2])
data = {
    name: {
        "words": (here / "languages" / f"{name}.madi").read_text(),
        "gibo": (here / "examples" / f"{name}.gibo").read_text(),
    }
    for name in ("page", "infra", "billing", "home", "bee")
}
data["twice"] = {"gibo": (here / "examples" / "twice.gibo").read_text(), "first": json.loads((out / "first.json").read_text())}
warnings = (here / "warnings.js").read_text().strip()
page = (here / "index.html").read_text().replace("@@WARNINGS@@", warnings)
page = page.replace("@@LOOKS@@", (out / "play-looks.css").read_text().strip())

# The fonts are in the page, so it doesn't ask another server for them
page = page.replace("@@FONTS@@", "\n".join(
    f"@font-face{{font-family:'{family}';font-weight:{weight};font-display:swap;"
    f"src:url(data:font/woff2;base64,{base64.b64encode((here / 'fonts' / f'{file}.woff2').read_bytes()).decode()}) format('woff2')}}"
    for family, weight, file in (
        ("Inter", "100 900", "inter-latin-wght-normal"),
        ("Spectral", 500, "spectral-latin-500-normal"),
        ("Spectral", 600, "spectral-latin-600-normal"),
        ("IBM Plex Mono", 400, "ibm-plex-mono-latin-400-normal"),
        ("IBM Plex Mono", 500, "ibm-plex-mono-latin-500-normal"),
    )))
page = page.replace("@@DATA@@", json.dumps(data).replace("<", "\\u003c"))
(out / "index.html").write_text(page)

# These are pages of their own, with the same madi.js next to them
for name in ("expenses", "rates"):
    page = (here / f"{name}.html").read_text().replace("@@LOOKS@@", (out / "looks.css").read_text().strip()).replace("@@WARNINGS@@", warnings)
    code = (here / "examples" / f"{name}.madi").read_text()
    (out / f"{name}.html").write_text(page.replace("@@CODE@@", code.replace("&", "&amp;").replace("<", "&lt;")))

(out / "first.json").unlink()
(out / "looks.css").unlink()
(out / "play-looks.css").unlink()
(out / "web.js").write_text((here / "web.js").read_text())
PY
