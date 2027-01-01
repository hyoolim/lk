// Lets people run and change the examples on a page. website/main.madi puts this into examples.js, with the colors of
// the playground and the names of the styles. Madi itself is over half a megabyte, so it only loads at the first Run
(() => {
@@COLORS@@
const LOOKS = @@LOOKS@@
const make = (tag, look, text = '') => Object.assign(document.createElement(tag), { className: LOOKS[look] ?? '', textContent: text })
const boxes = [...document.querySelectorAll('[data-example]')].map(box => {
  const pre = box.querySelector('pre'), code = pre.querySelector('code')

  // Drawing it ends with a new line, which isn't a part of the code
  return { box, pre, code, kind: box.dataset.example, file: box.dataset.file, text: code.textContent.replace(/\n$/, ''), results: [] }
})

// Only one runs at a time. A worker that's stopped is gone with everything in it, and the next one loads Madi again,
// which is in the cache of the browser by then
let worker, running

const stop = why => {
  worker?.terminate()
  worker = undefined

  if (running) {
    const { done } = running

    running = undefined
    done({ failed: why })
  }
}
const ask = (request, one, loading) => new Promise(done => {
  if (running) stop('Stopped')

  running = { done, one }

  if (!worker) {
    loading()
    worker = new Worker('worker.js')
    worker.onmessage = ({ data }) => {
      const { done } = running ?? {}

      running = undefined
      done?.(data)
    }
    worker.onerror = e => { e.preventDefault(); stop('Madi could not start here. Try again later') }
  }

  worker.postMessage(request)
})

// What a line gives is painted over what the page said, and the text itself stays as it was written
const MARK = /# (?:=>|Error:)/
const paint = one => {
  const parts = []
  let mark = 0

  for (const line of colorCode(one.text)) {
    if (parts.length) parts.push('\n')

    for (const [kind, text] of line) {
      if (!kind) { parts.push(text); continue }

      const result = MARK.test(text) && kind === 'c' ? one.results[mark++] : undefined
      const shown = result && !result.same ? result.text : text
      const look = kind !== 'c' ? kind : shown.startsWith('# =>') ? 'result' : shown.startsWith('# Error:') ? 'error' : 'c'
      const span = make('span', look, shown)

      if (result && !result.same) span.classList.add(LOOKS.changed)
      parts.push(span)
    }
  }

  // An empty last line has no height without this
  one.code.replaceChildren(...parts, '\n')

  if (one.area) {
    one.area.style.width = one.area.style.height = ''
    one.area.style.width = `${one.pre.scrollWidth}px`
    one.area.style.height = `${one.pre.scrollHeight}px`
  }
}

const request_for = one => {
  const before = boxes.slice(0, boxes.indexOf(one) + 1)

  if (one.kind === 'program')
    return { kind: 'program', files: before.filter(b => b.file).map(b => [b.file, b.text]), args: JSON.parse(one.box.dataset.args) }

  // Examples can use names from all earlier ones, also those that the page doesn't show
  return { kind: 'example', blocks: before.filter(b => b.kind === 'example').flatMap(b => [...(b.box.dataset.before ? [b.box.dataset.before] : []), b.text]) }
}

const run = async one => {
  clearTimeout(one.timer)
  one.ran = true

  // A short run doesn't need a button to stop it, and that would only flicker
  const slow = setTimeout(() => { one.button.textContent = 'Stop' }, 300)
  const text = one.text
  const answer = await ask(request_for(one), one, () => { one.status.textContent = 'Loading Madi…' })

  clearTimeout(slow)
  one.button.textContent = 'Run'

  // It was changed meanwhile, and runs again soon
  if (one.text !== text) return

  const { failed, lines = [], results = [] } = answer

  one.results = results
  const same = results.length > 0 && results.every(r => r.same)
  const changed = results.filter(r => !r.same).length

  one.status.textContent = failed ?? (same ? 'It gives what the page says' : changed ? `${changed} ${changed === 1 ? 'result is' : 'results are'} different from the page` : lines.length ? '' : 'Done')
  one.output.textContent = lines.join('\n')
  one.output.hidden = !lines.length
  paint(one)
}

const change = one => {
  one.text = one.area.value
  one.back.hidden = one.text === one.first
  paint(one)
  clearTimeout(one.timer)

  if (one.ran) one.timer = setTimeout(() => run(one), 400)
}

// The text is in a field above the colored code that nobody sees. It's only there once someone wants to change the
// code, so that searching in the page finds everything once
const edit = (one, at) => {
  if (!one.area) {
    one.area = make('textarea', 'area')
    one.area.value = one.text
    one.area.spellcheck = false
    one.area.wrap = 'off'
    one.area.autocapitalize = one.area.autocomplete = 'off'
    one.area.setAttribute('aria-label', 'Code of the example')
    one.area.oninput = () => change(one)
    one.area.onkeydown = e => {
      if (e.key !== 'Enter' || !(e.ctrlKey || e.metaKey)) return
      e.preventDefault()
      run(one)
    }
    one.pre.classList.add(LOOKS.editor)
    one.pre.removeAttribute('tabindex')
    one.pre.append(one.area)
    paint(one)
  }

  one.area.focus({ preventScroll: true })
  one.area.setSelectionRange(at, at)
}

// Where in the code someone clicked
const place = (one, e) => {
  const found = document.caretPositionFromPoint?.(e.clientX, e.clientY)
  const old = found ? undefined : document.caretRangeFromPoint?.(e.clientX, e.clientY)
  const node = found?.offsetNode ?? old?.startContainer

  if (!node || !one.code.contains(node)) return one.text.length

  const range = document.createRange()

  range.setStart(one.code, 0)
  range.setEnd(node, found?.offset ?? old.startOffset)
  return Math.min(range.toString().length, one.text.length)
}

for (const one of boxes) {
  one.first = one.text

  if (one.kind === 'file') continue

  const bar = make('div', 'bar')

  one.button = make('button', 'button', 'Run')
  one.change = make('button', 'button', 'Change')
  one.back = make('button', 'button', 'Put back')
  one.status = make('span', 'status')
  one.output = make('pre', 'output')
  one.status.setAttribute('role', 'status')
  one.back.hidden = one.output.hidden = true
  one.button.onclick = () => running?.one === one ? stop('Stopped') : run(one)
  one.change.onclick = () => edit(one, one.text.length)
  one.back.onclick = () => {
    one.text = one.first
    one.area.value = one.text
    change(one)
  }
  bar.append(one.button, one.change, one.back, one.status)
  one.box.append(bar, one.output)
}

// Dragging over the code still selects it
for (const one of boxes) one.pre.addEventListener('click', e => {
  if (!one.area && one.button && getSelection().isCollapsed) edit(one, place(one, e))
})
})()
