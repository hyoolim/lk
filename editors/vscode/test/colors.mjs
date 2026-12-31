// Compares the colors with what Madi itself reads: strings, comments and numbers have to start and end in the same
// places, in all Madi code that's here. Usage: node test/colors.mjs path/to/madi path/to/stdlib
import { execFileSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { fileURLToPath } from 'node:url'

const require = createRequire(import.meta.url)
const { Registry, INITIAL, parseRawGrammar } = require('vscode-textmate')
const { loadWASM, OnigScanner, OnigString } = require('vscode-oniguruma')

const root = fileURLToPath(new URL('../../../', import.meta.url))
const [madi = 'build/release/madi', library = 'stdlib'] = process.argv.slice(2)
const file = fileURLToPath(new URL('../made/madi.tmLanguage', import.meta.url))

await loadWASM(readFileSync(require.resolve('vscode-oniguruma/release/onig.wasm')))
const registry = new Registry({
  onigLib: Promise.resolve({ createOnigScanner: all => new OnigScanner(all), createOnigString: text => new OnigString(text) }),
  loadGrammar: async () => parseRawGrammar(readFileSync(file, 'utf8'), file),
})
const grammar = await registry.loadGrammar('source.madi')

// One letter for each character: s for text, # for comments, 0 for numbers and characters, and . for the rest
function byGrammar(text) {
  let state = INITIAL
  const lines = []

  for (const line of text.split('\n')) {
    const { tokens, ruleStack } = grammar.tokenizeLine(line, state)

    state = ruleStack
    lines.push(tokens.map(({ startIndex, endIndex, scopes }) => {
      // Code in a text is code again
      const inside = scopes.slice(scopes.lastIndexOf('source.madi') + 1).filter(s => !s.startsWith('meta.embedded'))
      const kind = scopes.some(s => s.startsWith('punctuation.section.embedded')) ? 's'
        : inside.some(s => s.startsWith('comment')) ? '#'
        : inside.some(s => s.startsWith('string')) || (inside.includes('entity.name.function.definition.madi') && line[startIndex] === "'") ? 's'
        : inside.some(s => /^constant\.(numeric|character\.madi)/.test(s)) ? '0' : '.'

      return kind.repeat(Math.min(endIndex, line.length) - startIndex)
    }).join(''))
  }

  return lines
}

function byMadi(text, parts) {
  let marks = ''

  // Whether each bracket around this place is a { in a text
  const inText = []

  for (const [kind, part] of parts) {
    const mark = kind === 'comment' ? '#'
      : kind === 'text' || kind === 'more' || (kind === 'close' && inText.pop()) ? 's'
      : kind === 'value' ? (/^['"`]/.test(part) ? 's' : '0') : '.'

    marks += mark.repeat(part.length)

    if (kind === 'open' || kind === 'text' || (kind === 'more' && part.endsWith('{')))
      inText.push(kind !== 'open')
  }

  let at = 0

  return text.split('\n').map(line => {
    const found = marks.slice(at, at + line.length)

    at += line.length + 1
    return found
  })
}

const files = execFileSync('git', ['ls-files', '-co', '--exclude-standard', '*.madi'], { cwd: root, encoding: 'utf8' }).trim().split('\n')
const code = `args.each { path |
    file := File.new(path)
    file.open('r')
    read := Madi._parts(file.readAll)
    file.close!
    writeLine(JSON.write([path, read.at(0), read.at(2)]))
}
`
const { mkdtempSync, writeFileSync, rmSync } = await import('node:fs')
const { tmpdir } = await import('node:os')
const folder = mkdtempSync(`${tmpdir()}/madi-colors-`)
let wrong = 0, lines = 0

try {
  writeFileSync(`${folder}/parts.madi`, code)
  const out = execFileSync(madi, ['-l', library, `${folder}/parts.madi`, ...files], { cwd: root, encoding: 'utf8', maxBuffer: 1 << 30 })

  for (const line of out.trim().split('\n')) {
    const [path, parts, problem] = JSON.parse(line)
    const text = readFileSync(`${root}/${path}`, 'utf8')

    if (problem !== null) {
      console.log(`${path}: Madi cannot read it, ${problem}`)
      continue
    }

    const expected = byMadi(text, parts), got = byGrammar(text)

    text.split('\n').forEach((content, i) => {
      lines++

      if (expected[i].replace(/\s/g, '') !== got[i] && wrong++ < 20)
        console.log(`${path}:${i + 1}\n    ${content}\n    ${expected[i]}  Madi\n    ${got[i]}  colors`)
    })
  }

} finally {
  rmSync(folder, { recursive: true })
}

console.log(wrong === 0 ? `The colors fit in ${lines} lines of ${files.length} files` : `${wrong} lines are different`)
process.exit(wrong === 0 ? 0 : 1)
