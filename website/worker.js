// Runs examples in Madi for browser.js. Each has a Madi of its own, so nothing is left from the one before.
// website/check.cjs uses runExample too. Code has examples.madi and recorded.madi
const PLAY = `play := use('/site/recorded')
writeLine(JSON.write(play.play_steps(File.read('/program.madi'), JSON.read(File.read('/steps.json')))))`
const runExample = async (next, code, request) => {
  const { madi, printed } = await next
  const at = (path, text) => {
    madi.FS.mkdirTree(path.replace(/[^/]*$/, '') || '/')
    madi.FS.writeFile(path, text)
  }
  let args

  if (request.kind === 'program') {
    for (const [name, code] of request.files) at(`/page/${name}`, code)
    madi.FS.chdir('/page')
    args = request.args
  } else if (request.kind === 'recorded') {
    at('/site/recorded.madi', code.recorded)
    at('/play.madi', PLAY)
    at('/program.madi', request.code)
    at('/steps.json', JSON.stringify(request.steps))
    args = ['/play.madi']
  } else {
    at('/examples.madi', code.examples)
    at('/page.md', request.blocks.map(code => `\`\`\`madi\n${code}\n\`\`\`\n`).join('\n'))
    args = ['/examples.madi', '/page.md', ...(request.all ? [] : ['show'])]
  }

  printed.length = 0
  let failed

  try { madi.callMain(['-l', '/stdlib', ...args]) } catch (e) {
    if (e?.name !== 'ExitStatus') failed = /stack|recursion/i.test(e?.message) ? 'It calls itself too often' : 'Madi stopped'
  }

  if (request.kind === 'recorded') {
    try { return { failed, answer: JSON.parse(printed.at(-1)) } } catch { return { failed: failed ?? printed[0] ?? 'Madi stopped' } }
  }

  // Lines that start with this are from examples.madi, and the others from the example
  const lines = [], results = []

  for (const line of printed) {
    if (line[0] !== '\x01') lines.push(line)
    else if (line === '\x01start') lines.length = 0
    else {
      const said = JSON.parse(line.slice(1))

      if (said.marked) results.push(said)
      else lines.push(said.text)
    }
  }

  return { failed, lines, results }
}
const prepare = MadiVM => {
  const printed = [], print = line => printed.push(line)

  return MadiVM({ print, printErr: print }).then(madi => ({ madi, printed }))
}

if (typeof module !== 'undefined') module.exports = { runExample, prepare }
else {
  importScripts('../madi.js')
  const load = name => fetch(name).then(r => r.text())
  const code = Promise.all([load('examples.madi'), load('recorded.madi')]).then(([examples, recorded]) => ({ examples, recorded }))
  let next = prepare(MadiVM)

  onmessage = async ({ data }) => {
    const answer = await runExample(next, await code, data)

    postMessage(answer)
    next = prepare(MadiVM)
  }
}
