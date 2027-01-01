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

// A program with on has a timeline. What it says at each step is in the page already, so dragging needs no Madi. A
// change to the code or the steps plays all of them again. The steps have an id, to find what the page said for them
const moment_of = (one, at) => one.answer.moments[at]
const first_of = (one, at) => one.first_moments.get(at ? one.steps[at - 1].id : 'start')
const different = (one, at) => {
  const now = moment_of(one, at), before = first_of(one, at)

  return !!before && now.there && now.printed !== before.printed
}
const show_moment = (one, at) => {
  const now = moment_of(one, at), before = first_of(one, at), last = at ? new Map(moment_of(one, at - 1).values) : undefined

  one.at = at
  one.range.value = at
  one.range.setAttribute('aria-valuetext', at ? `${at}: ${one.steps[at - 1].line}` : 'The start');
  [...one.chips.children].forEach((chip, i) => chip.setAttribute('aria-pressed', i === at))

  // What was printed earlier is there too, and the step itself stands out
  const printed = one.answer.moments.slice(0, at).map(m => m.printed).join('')
  const parts = printed ? [make('span', 'c', printed)] : []

  if (different(one, at) && before.printed) parts.push(make('del', 'was', before.printed.trimEnd()), '\n')
  if (now.printed) parts.push(make('span', different(one, at) ? 'changed' : 'd', now.printed.trimEnd()))
  for (const rule of now.broken) parts.push(now.printed ? '\n' : '', make('span', 'error', `Broken rule: ${rule}`))
  one.output.replaceChildren(...(parts.length ? parts : [make('span', 'c', 'Nothing printed yet')]))

  one.table.replaceChildren(...now.values.map(([name, value]) => {
    const row = make('tr'), cell = make('td'), old = last?.get(name), usual = before && new Map(before.values).get(name)

    if (old !== undefined && old !== value) cell.append(make('span', 'c', `${old} → `))
    cell.append(make('span', usual !== undefined && usual !== value ? 'changed' : old === value ? '' : 'd', value))
    row.append(make('td', '', name), cell)
    return row
  }))
  one.without.disabled = !at
}
const show_steps = one => {
  const titles = ['start', ...one.steps.map(step => step.line)]

  one.range.max = one.steps.length
  one.chips.replaceChildren(...titles.map((title, i) => {
    const chip = make('button', 'step', title), moment = moment_of(one, i)

    chip.disabled = !moment.there
    if (moment.broken.length) { chip.classList.add(LOOKS.broken); chip.title = `Broken rule: ${moment.broken.join(', ')}` }
    if (different(one, i)) chip.classList.add(LOOKS.step_changed)
    chip.onclick = () => show_moment(one, i)
    return chip
  }))

  // An on that takes something is there with what the page gave it, such as tea=5
  const lines = [...new Set(one.lines)], words = lines.map(line => line.split(/[= ]/)[0])

  one.more.replaceChildren(make('span', 'status', 'Add'), ...[...lines, ...one.answer.names.filter(name => !words.includes(name))].map(line => {
    const button = make('button', 'step', line)

    button.onclick = () => {
      one.steps.splice(one.at, 0, { id: `added ${one.added = (one.added ?? 0) + 1}`, line })
      play(one, one.at + 1)
    }
    return button
  }), one.without)
  show_moment(one, Math.min(one.at, one.steps.length))
}
const play = async (one, at = one.at) => {
  clearTimeout(one.timer)

  const key = one.playing = {}
  const slow = setTimeout(() => { one.button.hidden = false; one.button.textContent = 'Stop' }, 300)
  const { failed, answer } = await ask({ kind: 'recorded', code: one.text, steps: one.steps.map(step => step.line) }, one, () => { one.status.textContent = 'Loading Madi…' })

  // Something newer is on its way
  if (one.playing !== key) return clearTimeout(slow)

  clearTimeout(slow)
  one.button.hidden = true
  one.back.hidden = one.text === one.first && one.steps.map(step => step.id).join() === one.lines.map((_, i) => i).join()

  // Code that can't be read, for now. What was there stays
  if (failed || !answer.moments[0].there) { one.status.textContent = failed ?? answer.problem; return }

  one.answer = answer
  one.at = at
  show_steps(one)
  const count = answer.moments.filter((_, i) => different(one, i)).length

  one.status.textContent = answer.problem ?? (one.back.hidden ? '' : count ? `The same steps, and ${count} ${count === 1 ? 'gives' : 'give'} something else now` : 'The steps give the same as before')
}
const add_timeline = one => {
  const box = make('div', 'timeline'), moment = make('div', 'moment'), frame = make('div', 'variables'), table = make('table')

  one.lines = JSON.parse(one.box.dataset.args)
  one.steps = one.lines.map((line, id) => ({ id, line }))
  one.answer = JSON.parse(one.box.dataset.answer)
  one.first_moments = new Map(one.answer.moments.map((m, i) => [i ? i - 1 : 'start', m]))
  one.range = Object.assign(make('input'), { type: 'range', min: 0, step: 1 })
  one.range.setAttribute('aria-label', 'Step')
  one.range.oninput = () => show_moment(one, Number(one.range.value))
  one.chips = make('div', 'steps')
  one.more = make('div', 'steps')
  one.table = table.createTBody()
  one.without = make('button', 'button', 'Leave out this step')
  one.without.onclick = () => { one.steps.splice(one.at - 1, 1); play(one, one.at - 1) }
  one.output.hidden = false
  one.button.hidden = true
  one.at = one.answer.moments.length - 1
  frame.append(table)
  moment.append(one.output, frame)
  box.append(one.range, one.chips, moment, one.more)
  one.box.append(box)
  show_steps(one)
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

  if (one.kind === 'recorded') one.timer = setTimeout(() => play(one), 400)
  else if (one.ran) one.timer = setTimeout(() => run(one), 400)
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
      one.kind === 'recorded' ? play(one) : run(one)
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
    if (one.area) one.area.value = one.text
    if (one.steps) one.steps = one.lines.map((line, id) => ({ id, line }))
    change(one)
  }
  bar.append(one.button, one.change, one.back, one.status)
  one.box.append(bar, one.output)
  if (one.kind === 'recorded') add_timeline(one)
}

// Dragging over the code still selects it
for (const one of boxes) one.pre.addEventListener('click', e => {
  if (!one.area && one.button && getSelection().isCollapsed) edit(one, place(one, e))
})
})()
