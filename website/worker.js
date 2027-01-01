// Runs examples in Madi for browser.js. Each has a Madi of its own, so nothing is left from the one before.
// website/check.cjs uses runExample too
const runExample = async (next, program, request) => {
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
  } else {
    at('/examples.madi', program)
    at('/page.md', request.blocks.map(code => `\`\`\`madi\n${code}\n\`\`\`\n`).join('\n'))
    args = ['/examples.madi', '/page.md', ...(request.all ? [] : ['show'])]
  }

  printed.length = 0
  let failed

  try { madi.callMain(['-l', '/stdlib', ...args]) } catch (e) {
    if (e?.name !== 'ExitStatus') failed = /stack|recursion/i.test(e?.message) ? 'It calls itself too often' : 'Madi stopped'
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
  const program = fetch('examples.madi').then(r => r.text())
  let next = prepare(MadiVM)

  onmessage = async ({ data }) => {
    const answer = await runExample(next, await program, data)

    postMessage(answer)
    next = prepare(MadiVM)
  }
}
