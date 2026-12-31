// Runs the commands of Madi for VS Code: format, check, and those that run a program in the terminal
const { execFile } = require('node:child_process')
const fs = require('node:fs')
const path = require('node:path')
const vscode = require('vscode')

let mistakes
let log

const settings = () => vscode.workspace.getConfiguration('madi')

// What starts Madi, and the arguments that always come first
function program() {
  const library = settings().get('library')

  return { file: settings().get('path') || 'madi', first: library ? ['-l', library] : [] }
}

const isMadi = document => document.languageId === 'madi' && document.uri.scheme === 'file'

// Gives what it printed. Input is for what it reads, such as code that isn't saved yet
function call(args, folder, input) {
  const { file, first } = program()

  return new Promise((resolve, reject) => {
    const child = execFile(file, [...first, ...args], { cwd: folder, maxBuffer: 1 << 26, timeout: 60000 }, (error, out, err) => {
      if (error && typeof error.code !== 'number')
        reject(error)
      else
        resolve({ status: error ? error.code : 0, out, err })
    })

    // It may end without reading all of it
    child.stdin.on('error', () => {})
    child.stdin.end(input ?? '')
  })
}

// Only says it once, and not again after each save
let saidMissing = false

async function sayProblem(error) {
  log.appendLine(String(error.message ?? error))

  if (error.code !== 'ENOENT' || saidMissing)
    return

  saidMissing = true
  const open = 'Open Settings'
  const text = `Cannot find ${program().file}. Install Madi, or say where it is in the settings.`

  if (await vscode.window.showErrorMessage(text, open) === open)
    vscode.commands.executeCommand('workbench.action.openSettings', 'madi.')
}

// Mistakes only have a line, so this looks for the word that the text is about
function placeOf(document, line, text) {
  const all = document.lineAt(Math.min(Math.max(line, 0), document.lineCount - 1))
  const word = /(?:Unknown word|Cannot assign to|has no(?: attribute)?|named) ([A-Za-z_]\w*[!?]?)/.exec(text)?.[1]
  const start = all.firstNonWhitespaceCharacterIndex

  if (word) {
    const found = new RegExp(`(?<!\\w)${word.replace('?', '\\?')}(?!\\w)`).exec(all.text)

    if (found)
      return new vscode.Range(all.lineNumber, found.index, all.lineNumber, found.index + word.length)
  }

  return new vscode.Range(all.lineNumber, start, all.lineNumber, all.text.trimEnd().length)
}

async function check(document) {
  if (!isMadi(document) || !vscode.workspace.isTrusted)
    return

  if (!settings().get('check')) {
    mistakes.delete(document.uri)
    return
  }

  const version = document.version

  try {
    const { status, out, err } = await call(['check', '--editor', document.fileName], path.dirname(document.fileName))

    // It changed meanwhile, or was closed
    if (document.version !== version || document.isClosed)
      return

    const found = []

    for (const line of out.split('\n')) {
      const parts = line.startsWith(`${document.fileName}:`) && /^(\d+): (.*)$/.exec(line.slice(document.fileName.length + 1))

      if (parts) {
        const mistake = new vscode.Diagnostic(placeOf(document, parts[1] - 1, parts[2]), parts[2])

        mistake.source = 'madi check'
        found.push(mistake)
      }
    }

    if (status !== 0 && found.length === 0)
      log.appendLine(`madi check ${document.fileName}\n${out}${err}`)

    mistakes.set(document.uri, found)

  } catch (error) {
    sayProblem(error)
  }
}

async function format(document) {
  if (!vscode.workspace.isTrusted)
    return []

  try {
    const old = document.getText()
    const { status, out, err } = await call(['format', '-'], path.dirname(document.fileName), old)

    // Code that can't be read stays as it is, and check says why
    if (status !== 0) {
      log.appendLine(`madi format ${document.fileName}\n${err}`)
      return []
    }

    return out === old ? [] : [vscode.TextEdit.replace(new vscode.Range(document.positionAt(0), document.positionAt(old.length)), out)]

  } catch (error) {
    sayProblem(error)
    return []
  }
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
  mistakes = vscode.languages.createDiagnosticCollection('madi')
  log = vscode.window.createOutputChannel('Madi')

  const checkAll = () => vscode.workspace.textDocuments.forEach(check)

  context.subscriptions.push(
    mistakes,
    log,
    vscode.languages.registerDocumentFormattingEditProvider({ language: 'madi', scheme: 'file' }, { provideDocumentFormattingEdits: format }),
    vscode.workspace.onDidOpenTextDocument(check),

    // Others can use what's in this file
    vscode.workspace.onDidSaveTextDocument(document => { if (isMadi(document)) checkAll() }),
    vscode.workspace.onDidCloseTextDocument(document => mistakes.delete(document.uri)),
    vscode.workspace.onDidGrantWorkspaceTrust(checkAll),
    vscode.workspace.onDidChangeConfiguration(change => {
      if (change.affectsConfiguration('madi')) {
        saidMissing = false
        checkAll()
      }
    }),
    vscode.commands.registerCommand('madi.run', run),
    vscode.commands.registerCommand('madi.replay', replay),
    vscode.commands.registerCommand('madi.try', tryIt),
    vscode.commands.registerCommand('madi.test', test))

  checkAll()
}

module.exports = { activate }
