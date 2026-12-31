// Connects VS Code to madi server, which knows the mistakes and what each name is, and runs programs in the terminal
const { execFile } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')
const vscode = require('vscode')
const { LanguageClient, RevealOutputChannelOn } = require('vscode-languageclient/node')
const { showValues } = require('./values')

let log
let client

const settings = () => vscode.workspace.getConfiguration('madi')

// What starts Madi, and the arguments that always come first
function program() {
  const library = settings().get('library')

  return { file: settings().get('path') || 'madi', first: library ? ['-l', library] : [] }
}

// Why madi server can't run, or nothing. With an argument that it doesn't know it only says how it's used
function problem() {
  const { file, first } = program()

  return new Promise(resolve => {
    execFile(file, [...first, 'server', '--help'], { timeout: 20000 }, (error, out, err) => {
      if (err.includes('Usage: madi server'))
        resolve(undefined)
      else if (error?.code === 'ENOENT')
        resolve(`Cannot find ${file}. Install Madi, or say where it is in the settings.`)
      else {
        log.info(`${error?.message ?? ''}\n${out}${err}`)
        resolve(`${file} can't start the part for editors. It may be from before that was there, so try a newer Madi.`)
      }
    })
  })
}

async function connect() {
  if (!vscode.workspace.isTrusted)
    return

  const text = await problem()

  if (text) {
    const open = 'Open Settings'

    log.info(text)

    if (await vscode.window.showErrorMessage(text, open) === open)
      vscode.commands.executeCommand('workbench.action.openSettings', 'madi.')

    return
  }

  const { file, first } = program()

  client = new LanguageClient('madi', 'Madi', { command: file, args: [...first, 'server'] }, {
    documentSelector: [{ language: 'madi', scheme: 'file' }],
    outputChannel: log,
    revealOutputChannelOn: RevealOutputChannelOn.Never,
    middleware: { handleDiagnostics: (uri, found, next) => next(uri, settings().get('check') ? found : []) },
  })

  await client.start()
}

// One after the other, also when settings change quickly
let connecting = Promise.resolve()

function reconnect() {
  connecting = connecting.then(async () => {
    const old = client

    client = undefined
    await old?.dispose()
    await connect()
  }).catch(error => log.info(String(error.stack ?? error)))
}

// Runs in the terminal, where it can be typed into
function start(name, args, folder) {
  const { file, first } = program()
  const task = new vscode.Task({ type: 'madi', name }, vscode.TaskScope.Workspace, name, 'Madi',
    new vscode.ProcessExecution(file, [...first, ...args], { cwd: folder }))

  task.presentationOptions = { clear: true, focus: true, showReuseMessage: false }
  return vscode.tasks.executeTask(task)
}

// The file that the command is for, saved. Gives nothing if there's none
async function current(uri) {
  const document = uri ? await vscode.workspace.openTextDocument(uri) : vscode.window.activeTextEditor?.document

  if (!document || document.uri.scheme !== 'file' || (document.isUntitled && !await document.save()))
    return undefined

  if (document.isDirty)
    await document.save()

  return { file: document.fileName, folder: path.dirname(document.fileName), name: path.basename(document.fileName), text: document.getText() }
}

// Programs with these only run with madi record, which knows them
const hasSteps = text => /^(?:on|every|always|never|eventually)\(/m.test(text)

async function run(uri) {
  const it = await current(uri)

  if (it)
    start(`Run ${it.name}`, hasSteps(it.text) ? ['record', it.name] : [it.name], it.folder)
}

async function tryIt(uri) {
  const it = await current(uri)

  if (it)
    start(`Try ${it.name}`, ['try', it.name], it.folder)
}

// Recordings of shop.madi are shop.gibo, shop-2.gibo and so on
function lastRecording(it) {
  const base = it.name.replace(/\.madi$/, '')
  const all = fs.readdirSync(it.folder)
    .filter(name => name.endsWith('.gibo') && name.startsWith(base) && /^(?:-\d+)?$/.test(name.slice(base.length, -5)))
    .map(name => ({ name, time: fs.statSync(path.join(it.folder, name)).mtimeMs }))

  return all.sort((a, b) => b.time - a.time)[0]?.name
}

async function replay(uri) {
  const it = await current(uri)

  if (!it)
    return

  if (it.name.endsWith('.gibo')) {
    start(`Replay ${it.name}`, ['replay', it.name], it.folder)
    return
  }

  const recording = lastRecording(it)

  if (recording)
    start(`Replay ${recording}`, ['replay', recording, it.name], it.folder)
  else
    vscode.window.showInformationMessage(`There is no recording of ${it.name} yet. Running it makes one, if it has an on(...).`)
}

// A test runs by itself, and from any other file all tests of the project do
async function test(uri) {
  const it = await current(uri)

  if (!it)
    return

  if (it.name.endsWith('_test.madi')) {
    start(`Test ${it.name}`, ['test', it.name], it.folder)
    return
  }

  const project = vscode.workspace.getWorkspaceFolder(vscode.Uri.file(it.file))

  start('Test', ['test'], project ? project.uri.fsPath : it.folder)
}

function activate(context) {
  log = vscode.window.createOutputChannel('Madi', { log: true })

  context.subscriptions.push(
    log,
    vscode.workspace.onDidGrantWorkspaceTrust(reconnect),
    vscode.workspace.onDidChangeConfiguration(change => {
      if (['madi.path', 'madi.library', 'madi.check'].some(name => change.affectsConfiguration(name)))
        reconnect()
    }),
    vscode.commands.registerCommand('madi.run', run),
    vscode.commands.registerCommand('madi.replay', replay),
    vscode.commands.registerCommand('madi.try', tryIt),
    vscode.commands.registerCommand('madi.test', test),
    ...showValues({ program, lastRecording, log }))

  reconnect()
}

const deactivate = () => client?.dispose()

module.exports = { activate, deactivate }
