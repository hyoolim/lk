// Shows what each variable was in a step of the last recording, behind the lines that ran. madi show runs the steps again
// with the code as it is now, also before it's saved, so the values change while you type
const { execFile } = require('node:child_process')
const path = require('node:path')
const vscode = require('vscode')

// How long to wait after a change, and how much of the values is behind a line. All of a long one shows when pointing at the line
const pause = 300
const widest = 160

const isMadi = document => document?.languageId === 'madi' && document.uri.scheme === 'file'
const isOn = () => vscode.workspace.isTrusted && vscode.workspace.getConfiguration('madi').get('values')

// Program gives what starts Madi, and lastRecording the name of the newest one
function showValues({ program, lastRecording, log }) {
  const look = vscode.window.createTextEditorDecorationType({
    after: { color: new vscode.ThemeColor('editorCodeLens.foreground') },
    rangeBehavior: vscode.DecorationRangeBehavior.ClosedOpen,
  })
  const status = vscode.window.createStatusBarItem('madi.step', vscode.StatusBarAlignment.Right, 200)

  status.name = 'Madi: Step of the Recording'
  status.command = 'madi.step'

  // By the address of the document: the recording, the step that someone chose, and what madi show said
  const known = new Map()
  const ofDocument = document => {
    const key = document.uri.toString()

    if (!known.has(key))
      known.set(key, { chosen: undefined, found: undefined })

    return known.get(key)
  }

  function draw(editor, { found }) {
    editor.setDecorations(look, found.notes.filter(([line]) => line <= editor.document.lineCount).map(([line, column, text]) => {
      const { range } = editor.document.lineAt(line - 1)
      const spaces = Math.max(column - range.end.character, 0) + 3
      const short = text.length > widest ? `${text.slice(0, widest)}…` : text

      // Usual spaces next to each other would be only one
      return {
        range,
        hoverMessage: text.length <= 60 ? undefined : new vscode.MarkdownString().appendCodeblock(text, 'madi'),
        renderOptions: { after: { contentText: '\u00a0'.repeat(spaces) + short.replace(/ /g, '\u00a0') } },
      }
    }))
  }

  function drawStatus() {
    const { document } = vscode.window.activeTextEditor ?? {}
    const { found, recording } = (isMadi(document) && isOn() && ofDocument(document)) || {}

    vscode.commands.executeCommand('setContext', 'madi.hasValues', Boolean(found))

    if (!found) {
      status.hide()
      return
    }

    const wrong = [...found.broken.map(rule => `Broken rule: ${rule}`), ...(found.problem ? [found.problem] : [])]

    status.text = `$(${wrong.length ? 'warning' : 'history'}) ${found.step}/${Math.max(found.steps.length - 1, 0)} ${(found.steps[found.step] ?? '').slice(0, 40)}`
    status.tooltip = [`The values are from this step of ${recording}. Click for another one`, ...wrong].join('\n\n')
    status.show()
  }

  function clear(document) {
    const of = ofDocument(document)

    of.child?.kill()
    of.found = undefined
    vscode.window.visibleTextEditors.filter(e => e.document === document).forEach(e => e.setDecorations(look, []))
    drawStatus()
  }

  function refresh(document) {
    if (!isMadi(document) || document.isClosed)
      return

    const of = ofDocument(document)
    const folder = path.dirname(document.fileName)
    const recording = isOn() ? lastRecording({ name: path.basename(document.fileName), folder }) : undefined

    if (!recording) {
      clear(document)
      return
    }

    // A new recording starts at its last step
    if (of.recording !== recording)
      of.chosen = undefined

    of.recording = recording
    of.child?.kill()

    const { file, first } = program()
    const { version } = document
    const step = of.chosen === undefined ? [] : [String(of.chosen)]
    const child = execFile(file, [...first, 'show', '--editor', recording, ...step], { cwd: folder, maxBuffer: 1 << 26, timeout: 20000 }, (error, out, err) => {
      // Another one started meanwhile
      if (of.child !== child || document.version !== version)
        return

      if (error) {
        log.info(`madi show ${recording}\n${error.message}\n${err}`)
        return
      }

      const found = JSON.parse(out)

      // While the code is broken, the values from before stay
      if (found.problem && found.notes.length === 0 && of.found)
        of.found = { ...of.found, step: found.step, problem: found.problem }
      else {
        of.found = found
        vscode.window.visibleTextEditors.filter(e => e.document === document).forEach(e => draw(e, of))
      }

      drawStatus()
    })

    of.child = child
    child.stdin.on('error', () => {})
    child.stdin.end(document.getText())
  }

  function refreshSoon(document) {
    if (!isMadi(document))
      return

    const of = ofDocument(document)

    clearTimeout(of.timer)
    of.timer = setTimeout(() => refresh(document), pause)
  }

  const refreshAll = () => new Set(vscode.window.visibleTextEditors.map(e => e.document)).forEach(refresh)

  function choose(step) {
    const { document } = vscode.window.activeTextEditor ?? {}
    const of = isMadi(document) && ofDocument(document)

    if (!of?.found)
      return

    of.chosen = Math.min(Math.max(step(of.found), 0), of.found.steps.length - 1)
    refresh(document)
  }

  async function pick() {
    const { document } = vscode.window.activeTextEditor ?? {}
    const found = isMadi(document) && ofDocument(document).found

    if (!found) {
      vscode.window.showInformationMessage('There is no recording of this program to show values from. Running it makes one, if it has an on(...).')
      return
    }

    const items = found.steps.map((label, step) => ({ label, description: String(step), step, picked: step === found.step }))
    const picked = await vscode.window.showQuickPick(items, { placeHolder: 'Show the values in this step', matchOnDescription: true })

    if (picked)
      choose(() => picked.step)
  }

  const watcher = vscode.workspace.createFileSystemWatcher('**/*.gibo')
  const recorded = uri => vscode.window.visibleTextEditors.forEach(({ document }) => {
    if (isMadi(document) && path.dirname(document.fileName) === path.dirname(uri.fsPath)) {
      ofDocument(document).chosen = undefined
      refreshSoon(document)
    }
  })

  watcher.onDidCreate(recorded)
  watcher.onDidChange(recorded)
  watcher.onDidDelete(recorded)
  refreshAll()

  return [
    look, status, watcher,
    vscode.workspace.onDidChangeTextDocument(change => { if (change.contentChanges.length) refreshSoon(change.document) }),
    vscode.workspace.onDidCloseTextDocument(document => {
      known.get(document.uri.toString())?.child?.kill()
      known.delete(document.uri.toString())
    }),
    vscode.workspace.onDidGrantWorkspaceTrust(refreshAll),
    vscode.workspace.onDidChangeConfiguration(change => { if (change.affectsConfiguration('madi')) refreshAll() }),
    vscode.window.onDidChangeVisibleTextEditors(refreshAll),
    vscode.window.onDidChangeActiveTextEditor(drawStatus),
    vscode.commands.registerCommand('madi.step', pick),
    vscode.commands.registerCommand('madi.previousStep', () => choose(found => found.step - 1)),
    vscode.commands.registerCommand('madi.nextStep', () => choose(found => found.step + 1)),
    vscode.commands.registerCommand('madi.values', () => vscode.workspace.getConfiguration('madi').update('values', !isOn(), vscode.ConfigurationTarget.Global)),
  ]
}

module.exports = { showValues }
