// Runs every example that has a Run button on the website in the Madi for browsers, since that one can't do everything.
// Usage: node check.cjs path/to/site, where that has madi.js and docs/
const { readFileSync, readdirSync } = require('node:fs')
const { resolve } = require('node:path')
const [site] = process.argv.slice(2).map(path => resolve(path))
const MadiVM = require(`${site}/madi.js`)
const { runExample, prepare } = require(`${site}/docs/worker.js`)
const read = name => readFileSync(`${site}/docs/${name}.madi`, 'utf8')
const program = { examples: read('examples'), recorded: read('recorded') }
const plain = html => html.replace(/<[^>]*>/g, '').replace(/&(lt|gt|quot|amp);/g, (_, name) => ({ lt: '<', gt: '>', quot: '"', amp: '&' })[name])

const check = async () => {
  let examples = 0, programs = 0, recorded = 0, mistakes = 0

  for (const name of readdirSync(`${site}/docs`).filter(name => name.endsWith('.html'))) {
    const html = readFileSync(`${site}/docs/${name}`, 'utf8')
    const boxes = [...html.matchAll(/<div data-example="(\w+)"([^>]*)>.*?<pre[^>]*>([^]*?)<\/pre>/g)].map(([, kind, more, code]) => {
      const data = Object.fromEntries([...more.matchAll(/data-(\w+)="([^"]*)"/g)].map(([, key, value]) => [key, plain(value)]))

      return { kind, code: plain(code), ...data }
    })
    const wrong = text => { console.log(`${name}: ${text}`); mistakes++ }
    const blocks = boxes.filter(box => box.kind === 'example').flatMap(box => [...(box.before ? [box.before] : []), box.code])

    examples += blocks.length

    if (blocks.length) {
      const { failed, lines } = await runExample(prepare(MadiVM), program, { kind: 'example', all: true, blocks })

      if (failed || lines.some(line => line.startsWith('    gives '))) wrong([failed, ...lines].join('\n'))

      const last = await runExample(prepare(MadiVM), program, { kind: 'example', blocks })

      if (last.failed || last.results.some(result => !result.same)) wrong(JSON.stringify(last))
    }

    // The page has what Madi said on the computer that made it
    for (const box of boxes) if (box.kind === 'recorded') {
      const { failed, answer } = await runExample(prepare(MadiVM), program, { kind: 'recorded', code: box.code, steps: JSON.parse(box.args) })

      recorded++
      if (failed || JSON.stringify(answer) !== JSON.stringify(JSON.parse(box.answer))) wrong(`${box.file}: ${failed ?? JSON.stringify(answer)}`)
    }

    for (const [i, box] of boxes.entries()) if (box.kind === 'program') {
      const files = boxes.slice(0, i + 1).filter(box => box.file).map(box => [box.file, box.code])
      const { failed, lines } = await runExample(prepare(MadiVM), program, { kind: 'program', files, args: JSON.parse(box.args) })

      programs++
      if (failed || !lines.length || lines.some(line => line.includes(' Error: '))) wrong([box.file, failed, ...lines].join('\n'))
    }
  }

  if (!examples || !programs || !recorded) { console.log('There are no examples'); mistakes++ }
  console.log(`${examples} examples and ${programs} programs ran, and ${recorded} recordings played, like in a browser`)

  // Only at the end, since every run of Madi sets this to its own
  process.exitCode = mistakes ? 1 : 0
}

check()
