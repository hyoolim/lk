// Whether the extension in madi.vsix has all the files that it needs, since .vscodeignore leaves out many
const { execFileSync } = require('node:child_process')
const { mkdtempSync, rmSync } = require('node:fs')
const { tmpdir } = require('node:os')
const Module = require('node:module')
const path = require('node:path')

const folder = mkdtempSync(path.join(tmpdir(), 'madi-vsix-'))
const load = Module._load

// Only VS Code has this one
const vscode = new Proxy({ version: '1.91.0' }, { get: (known, name) => known[name] ?? class {} })

Module._load = (name, ...others) => name === 'vscode' ? vscode : load(name, ...others)

try {
  execFileSync('unzip', ['-q', path.join(__dirname, '../madi.vsix'), '-d', folder])

  if (typeof require(path.join(folder, 'extension/extension.js')).activate !== 'function')
    throw new Error('The extension has no activate')

  console.log('The extension loads')

} finally {
  rmSync(folder, { recursive: true })
}
