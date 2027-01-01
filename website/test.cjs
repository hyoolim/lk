// Runs and changes examples in a browser. Usage: node test.cjs path/to/site [folder for pictures], where the site has
// madi.js and docs/. It needs Playwright
const { chromium } = require('playwright')
const { createServer } = require('node:http')
const { readFileSync, existsSync } = require('node:fs')
const assert = require('node:assert')
const [site, pictures] = process.argv.slice(2)
const TYPES = { html: 'text/html', js: 'text/javascript', css: 'text/css', woff2: 'font/woff2' }
const asked = []
const server = createServer((request, response) => {
  const path = site + request.url.split('?')[0]

  asked.push(request.url)
  if (!existsSync(path)) return response.writeHead(404).end()
  response.writeHead(200, { 'content-type': TYPES[path.split('.').pop()] ?? 'text/plain' }).end(readFileSync(path))
})

const test = async () => {
  await new Promise(done => server.listen(0, '127.0.0.1', done))

  const browser = await chromium.launch()

  for (const [size, width] of [['computer', 1300], ['phone', 390]]) {
    const page = await browser.newPage({ viewport: { width, height: 850 } })
    const problems = []

    page.on('pageerror', e => problems.push(e.message))
    asked.length = 0
    await page.goto(`http://127.0.0.1:${server.address().port}/docs/getting-started.html`)

    const box = page.locator('[data-example]', { hasText: 'double := ' })
    const button = box.getByRole('button', { name: 'Run' }), code = box.locator('code'), status = box.getByRole('status')
    const first = await code.textContent()

    assert(!asked.includes('/madi.js'), 'Madi loads before someone wants it')
    await button.click()
    await box.getByText('It gives what the page says').waitFor()
    assert.equal(await code.textContent(), first)

    // A changed example runs by itself once it ran before
    await code.click()
    const area = box.getByRole('textbox')
    await area.press('Control+A')
    await area.pressSequentially('double := { n | n * 3 }\ndouble(21)             # => 42\nwriteLine("hi")\ndouble(5)')
    await box.getByText('1 result is different from the page').waitFor()
    assert.match(await code.textContent(), /# => 63\n/)
    assert.match(await box.locator('pre').last().textContent(), /^hi\n=> 15$/)
    if (pictures) await page.screenshot({ path: `${pictures}/changed-${size}.png` })

    // The colored code is exactly where the text in the field is
    const [a, b, c] = await box.evaluate(box => {
      const pre = box.querySelector('pre'), area = box.querySelector('textarea')
      return [getComputedStyle(area).font === getComputedStyle(pre.querySelector('code')).font, area.scrollWidth <= area.clientWidth + 1, area.scrollHeight <= area.clientHeight + 1]
    })
    assert.deepEqual([a, b, c], [true, true, true], 'The field is not where the code is')
    await box.getByRole('button', { name: 'Put back' }).click()
    await box.getByText('It gives what the page says').waitFor()
    assert.equal(await code.textContent(), first)

    // A later example sees the change in an earlier one, and one that never ends can be stopped
    await area.fill('double := { n | n * 2 }\nloop { 1 }')
    await box.getByRole('button', { name: 'Stop' }).click()
    await box.getByText('Stopped').waitFor()
    await area.fill('double := { n | n * 2 }\nmissing_name   # => 1')
    await button.click()
    await box.getByText('# Error: Unknown word missing_name').waitFor()

    // A timeline works without Madi, until someone changes something
    await page.goto(`http://127.0.0.1:${server.address().port}/docs/index.html`)
    asked.length = 0
    const shop = page.locator('[data-example=recorded]'), slider = shop.getByRole('slider'), printed = shop.locator('pre').last(), total = shop.locator('tr', { hasText: 'total' })
    assert.equal(await slider.inputValue(), '3')
    await slider.press('ArrowLeft')
    assert.match(await printed.textContent(), /\$4\nTotal: \$-1$/)
    assert.match(await total.textContent(), /4 → -1/)
    assert(!asked.includes('/madi.js'), 'Dragging loads Madi')
    if (pictures) await shop.screenshot({ path: `${pictures}/timeline-${size}.png` })

    // The same steps with other code
    const text = await shop.locator('code').textContent()
    await shop.getByRole('button', { name: 'Change' }).click()
    await shop.getByRole('textbox').fill(text.replace('total -= 5', 'total = 0.max(total - 5)').trimEnd())
    await shop.getByText('The same steps, and 2 give something else now').waitFor()
    assert.match(await total.textContent(), /4 → 0/)
    await slider.press('ArrowRight')
    assert.match(await printed.textContent(), /\$3\nTotal: \$4$/)
    if (pictures) await shop.screenshot({ path: `${pictures}/timeline-changed-${size}.png` })

    // One more step after the one on the screen, then without it, code that can't be read, and back
    const names = async () => (await shop.locator('button[aria-pressed]').allTextContents()).join(' ')
    await slider.press('Home')
    await shop.getByRole('button', { name: 'tea' }).last().click()
    await page.waitForFunction(() => document.querySelectorAll('[data-example] button[aria-pressed]').length === 5)
    assert.equal(await names(), 'start tea tea coupon tea')
    assert.equal(await slider.inputValue(), '1')
    await shop.getByRole('button', { name: 'Leave out this step' }).click()
    await page.waitForFunction(() => document.querySelectorAll('[data-example] button[aria-pressed]').length === 4)
    await shop.getByRole('textbox').fill('total := (')
    await shop.getByText(/program.madi stopped|Madi stopped|Error/).waitFor()
    await shop.getByRole('button', { name: 'Put back' }).click()
    await page.waitForFunction(text => document.querySelector('[data-example] code').textContent === text, text)
    await page.waitForFunction(() => document.querySelector('[data-example] [role=status]').textContent === '')
    assert.equal(await names(), 'start tea coupon tea')

    // A whole program
    await page.goto(`http://127.0.0.1:${server.address().port}/docs/library.html`)
    const program = page.locator('[data-example=program]', { hasText: 'search.madi' })
    await program.getByRole('button', { name: 'Run' }).click()
    await program.getByText(/with tea in a\.txt/).waitFor()
    if (pictures) await program.screenshot({ path: `${pictures}/program-${size}.png` })
    assert.equal(await page.evaluate(() => document.documentElement.scrollWidth), width, 'The page is too wide')
    assert.deepEqual(problems, [])
    await page.close()
  }

  await browser.close()
  console.log('The examples run and change in a browser')
}

test().catch(e => { console.error(e); process.exitCode = 1 }).finally(() => { server.close(); setTimeout(() => process.exit(), 500) })
