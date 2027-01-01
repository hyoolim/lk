#!/bin/sh
# Builds the playground, the expense tracker and the currency rates into a folder: build.sh path/to/folder. Needs emcc and python3
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out=$1
[ -n "$out" ] || { echo "Usage: build.sh path/to/folder" >&2; exit 1; }
mkdir -p "$out"
cp "$root/LICENSE" "$root/THIRD-PARTY-NOTICES.md" "$out"
cp "$root/logo/icon.svg" "$root/logo/icon.png" "$root/logo/apple-touch-icon.png" "$out"

# Emscripten puts some of its own code into madi.js, and of musl, the C library
tools=$(em-config EMSCRIPTEN_ROOT)
for part in Emscripten:LICENSE musl:system/lib/libc/musl/COPYRIGHT; do
    printf '\n## %s\n\n```text\n' "${part%%:*}"
    cat "$tools/${part#*:}"
    printf '```\n'
done >>"$out/THIRD-PARTY-NOTICES.md"

# Errors in Madi use longjmp, which makes everything slower without -sSUPPORT_LONGJMP=wasm
emcc -O3 -std=gnu11 -w -DMADI_INSTALL_PATH='""' -DMADI_VERSION="\"$("$root/version.sh")\"" -I"$root/include" -I"$root/src" -I"$root/src/rt" \
    "$root"/src/*.c "$root"/src/rt/*.c "$here/live.c" -o "$out/madi.js" \
    -sSUPPORT_LONGJMP=wasm -sMODULARIZE -sEXPORT_NAME=MadiVM -sSINGLE_FILE -sINVOKE_RUN=0 -sEXIT_RUNTIME=1 \
    -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=4MB -sEXPORTED_RUNTIME_METHODS=FS,callMain,HEAPU8 -sENVIRONMENT=web,worker,node \
    --embed-file "$root/stdlib/init.madi@/stdlib/init.madi" \
    --embed-file "$root/stdlib/_modules.madi@/stdlib/_modules.madi" \
    --embed-file "$root/stdlib/_csv.madi@/stdlib/_csv.madi" \
    --embed-file "$root/stdlib/_toml.madi@/stdlib/_toml.madi" \
    --embed-file "$root/stdlib/_yaml.madi@/stdlib/_yaml.madi" \
    --embed-file "$root/stdlib/_api.madi@/stdlib/_api.madi" \
    --embed-file "$root/stdlib/_address.madi@/stdlib/_address.madi" \
    --embed-file "$root/stdlib/_expect.madi@/stdlib/_expect.madi" \
    --embed-file "$root/stdlib/_time.madi@/stdlib/_time.madi" \
    --embed-file "$root/stdlib/_time_zones.madi@/stdlib/_time_zones.madi" \
    --embed-file "$root/stdlib/_money.madi@/stdlib/_money.madi" \
    --embed-file "$root/stdlib/database@/stdlib/database" \
    --embed-file "$root/stdlib/replay@/stdlib/replay" \
    --embed-file "$root/stdlib/pattern.madi@/stdlib/pattern.madi" \
    --embed-file "$root/stdlib/arguments.madi@/stdlib/arguments.madi" \
    --embed-file "$root/stdlib/command.madi@/stdlib/command.madi" \
    --embed-file "$root/stdlib/container.madi@/stdlib/container.madi" \
    --embed-file "$root/stdlib/password.madi@/stdlib/password.madi" \
    --embed-file "$root/stdlib/path.madi@/stdlib/path.madi" \
    --embed-file "$root/stdlib/token.madi@/stdlib/token.madi" \
    --embed-file "$root/stdlib/language.madi@/stdlib/language.madi" \
    --embed-file "$root/stdlib/html@/stdlib/html" \
    --embed-file "$root/stdlib/markdown@/stdlib/markdown" \
    --embed-file "$root/stdlib/html_rules.madi@/stdlib/html_rules.madi" \
    --embed-file "$root/stdlib/ai@/stdlib/ai" \
    --embed-file "$root/stdlib/mail.madi@/stdlib/mail.madi" \
    --embed-file "$root/stdlib/telemetry.madi@/stdlib/telemetry.madi" \
    --embed-file "$root/stdlib/web.madi@/stdlib/web.madi" \
    --embed-file "$root/stdlib/connection.madi@/stdlib/connection.madi" \
    --embed-file "$root/stdlib/bytes.madi@/stdlib/bytes.madi" \
    --embed-file "$root/stdlib/log.madi@/stdlib/log.madi" \
    --embed-file "$root/stdlib/signed_request.madi@/stdlib/signed_request.madi" \
    --embed-file "$root/stdlib/key_signer.madi@/stdlib/key_signer.madi" \
    --embed-file "$root/stdlib/service_tools@/stdlib/service_tools" \
    --embed-file "$root/stdlib/redis@/stdlib/redis" \
    --embed-file "$root/stdlib/my_sql@/stdlib/my_sql" \
    --embed-file "$root/stdlib/postgres@/stdlib/postgres" \
    --embed-file "$root/stdlib/mongo@/stdlib/mongo" \
    --embed-file "$root/stdlib/rabbit@/stdlib/rabbit" \
    --embed-file "$root/stdlib/mqtt@/stdlib/mqtt" \
    --embed-file "$root/stdlib/kafka@/stdlib/kafka" \
    --embed-file "$root/stdlib/sql_server@/stdlib/sql_server" \
    --embed-file "$root/stdlib/page_server@/stdlib/page_server" \
    --embed-file "$root/stdlib/what_ran.madi@/stdlib/what_ran.madi" \
    --embed-file "$root/stdlib/past@/stdlib/past" \
    --embed-file "$root/stdlib/code_change.madi@/stdlib/code_change.madi" \
    --embed-file "$root/stdlib/old_code.madi@/stdlib/old_code.madi" \
    --embed-file "$root/stdlib/check@/stdlib/check" \
    --embed-file "$root/stdlib/css@/stdlib/css" \
    --embed-file "$root/stdlib/css_from_mdn.madi@/stdlib/css_from_mdn.madi" \
    --embed-file "$here/warnings.madi@/playground/warnings.madi" \
    --embed-file "$here/play.madi@/playground/play.madi" \
    --embed-file "$here/around.madi@/playground/around.madi" \
    --embed-file "$here/follow.madi@/playground/follow.madi" \
    --embed-file "$here/earlier.madi@/playground/earlier.madi" \
    --embed-file "$here/live.madi@/playground/live.madi" \
    --embed-file "$here/sample.madi@/playground/sample.madi" \
    --embed-file "$here/calendar.madi@/playground/calendar.madi" \
    --embed-file "$here/draw.madi@/playground/draw.madi" \
    --embed-file "$here/languages@/playground/languages"

# Checks the styles once, here, since a page would have to wait for it
"${EMSDK_NODE:-node}" - "$root" "$out" <<'JS'
const fs = require('fs'), [root, out] = process.argv.slice(2), path = require('path').resolve(out, 'madi.js');
const madi = require(path);
const check = async name => {
  const printed = [], m = await madi({ print: l => printed.push(l), printErr: l => printed.push(l) });
  for (const file of [name, 'make_looks']) m.FS.writeFile(`/${file}.madi`, fs.readFileSync(`${root}/playground/${file}.madi`));
  try { m.callMain(['-l', '/stdlib', '/make_looks.madi', `/${name}.madi`, '/made.css', '/made.madi']); } catch (e) { if (e?.name !== 'ExitStatus') throw e; }
  if (!m.FS.analyzePath('/made.madi').exists) throw Error(printed.join('\n'));
  fs.writeFileSync(`${out}/${name}.css`, m.FS.readFile('/made.css'));
  return JSON.stringify(m.FS.readFile('/made.madi', { encoding: 'utf8' }));
};
// The code of each example, and what the opening looks like, so that the page can show it before Madi is there
const first = async looks => {
  let printed = [];
  const m = await madi({ print: l => printed.push(l), printErr: l => printed.push('stopped\t' + l) }), made = {};
  m.FS.writeFile('/playground/play_looks.madi', JSON.parse(looks));
  m._play_start();
  for (const name of ['page', 'infra', 'billing', 'home', 'bee', 'twice']) {
    printed = [];
    m.FS.writeFile('/old.gibo', fs.readFileSync(`${root}/playground/examples/${name}.gibo`));
    m.FS.writeFile('/change', '');
    m.FS.writeFile('/what', '');
    // The opening shows one variable below the timeline too. Without this file it's everything but that
    if (name === 'twice') m.FS.writeFile('/want', 'pages 0 1 2 3 4\nfollow');
    m._play_run(0);
    if (!printed.includes('done\tsame')) throw Error(printed.join('\n'));
    made[name] = { code: m.FS.readFile('/code.madi', { encoding: 'utf8' }) };
  }
  if (!printed.some(l => l.startsWith('broken'))) throw Error(printed.join('\n'));
  made.twice.first = printed;
  fs.writeFileSync(`${out}/made.json`, JSON.stringify(made));
};
Promise.all([check('looks'), check('play_looks')]).then(async ([looks, play]) => {
  await first(play);
  fs.appendFileSync(path, `\nvar LOOKS = ${looks};\nvar PLAY_LOOKS = ${play};\n`);
}).catch(e => { console.error(e.message); process.exitCode = 1; });
JS

# The page holds the examples and languages, so the code tabs can show them
python3 - "$here" "$out" <<'PY'
import base64, json, sys
from pathlib import Path

here, out = Path(sys.argv[1]), Path(sys.argv[2])
made = json.loads((out / "made.json").read_text())
data = {
    name: {
        **made[name],
        "words": (here / "languages" / f"{name}.madi").read_text(),
        "gibo": (here / "examples" / f"{name}.gibo").read_text(),
    }
    for name in ("page", "infra", "billing", "home", "bee")
}
data["twice"] = {"gibo": (here / "examples" / "twice.gibo").read_text(), **made["twice"]}
warnings = (here / "warnings.js").read_text().strip()
page = (here / "index.html").read_text().replace("@@WARNINGS@@", warnings).replace("@@COLORS@@", (here / "colors.js").read_text().strip())
page = page.replace("@@LOOKS@@", (out / "play_looks.css").read_text().strip())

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

(out / "made.json").unlink()
(out / "looks.css").unlink()
(out / "play_looks.css").unlink()
(out / "web.js").write_text((here / "web.js").read_text())
PY
