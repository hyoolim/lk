// Uses Meals in a browser like someone would, and then opens recordings from the other devices.
// Usage: node test.js path/to/site path/to/new/folder, for a site from build.sh. The folder gets web.gibo, which is
// what was done, and pictures. Needs Playwright, and Madi from make build PRESET=release, or
// another one in MADI. The recipes are from tests/ui/recipes.madi
const { chromium } = require('playwright'), { spawn } = require('child_process'), http = require('http'), fs = require('fs'), path = require('path');
const [site, out] = process.argv.slice(2), tests = path.join(__dirname, '../../tests/ui'), SITE = 'https://www.themealdb.com';
if (!out || fs.existsSync(out)) { console.error('Usage: node test.js path/to/site path/to/new/folder'); process.exit(1); }
fs.mkdirSync(out);

const TYPES = { html: 'text/html', js: 'text/javascript' };
const server = http.createServer((ask, reply) => {
  const name = ask.url === '/' ? 'index.html' : ask.url.slice(1);
  if (!TYPES[name.split('.').at(-1)] || name.includes('..')) { reply.statusCode = 404; return reply.end(); }
  reply.setHeader('content-type', TYPES[name.split('.').at(-1)]);
  reply.end(fs.readFileSync(path.join(site, name)));
});
const madi = process.env.MADI || path.join(tests, '../../build/release/madi'), library = path.join(tests, '../../stdlib');
const recipes = spawn(madi, ['-l', library, 'run', '--port', '8091', path.join(tests, 'recipes.madi')], { stdio: ['ignore', 'inherit', 'inherit'] });
let problems = 0;
const check = (what, fine) => { if (!fine) { problems++; console.error(`FAILED: ${what}`); } };

(async () => {
  await new Promise(done => server.listen(0, '127.0.0.1', done));
  const home = `http://127.0.0.1:${server.address().port}/`, browser = await chromium.launch();
  const context = await browser.newContext({ viewport: { width: 1100, height: 900 }, timezoneId: 'America/New_York', locale: 'en-US' });
  let online = true;
  await context.route(`${SITE}/**`, async route => {
    if (!online) return route.abort();
    const reply = await fetch(route.request().url().replace(SITE, 'http://127.0.0.1:8091')).catch(() => null);
    if (!reply) return route.abort();
    route.fulfill({ status: reply.status, headers: Object.fromEntries(reply.headers), body: Buffer.from(await reply.arrayBuffer()) });
  });
  const page = await context.newPage();
  page.setDefaultTimeout(8000);
  page.on('pageerror', e => check(e.message));
  const button = (name, more = {}) => page.getByRole('button', { name, exact: true, ...more });
  const shoot = name => page.screenshot({ path: path.join(out, `${name}.png`) });
  const see = words => page.getByText(words, { exact: true }).first().waitFor();
  const field = name => page.getByLabel(name, { exact: true });
  const title = async (name, level = 1) => page.getByRole('heading', { name, level, exact: true }).first().waitFor();

  try {
    // Without a network it says so, and can try again
    online = false;
    await page.goto(home);
    await button('Try again').waitFor();
    await shoot('0-offline');
    online = true;
    await button('Try again').click();

    // Getting to the end of the list brings more
    await see('Smoky beef stew');
    for (const kind of ['chicken', 'dessert', 'pasta']) {
      await page.locator('.item').last().scrollIntoViewIfNeeded();
      await see(`Smoky ${kind} stew`);
    }
    check('pictures', await page.locator('.thumb').first().evaluate(e => e.complete && e.naturalWidth > 0));
    await page.evaluate(() => scrollTo(0, 0));
    await shoot('1-recipes');

    await page.getByRole('button', { name: /^Quick beef soup/ }).click();
    await see('Cook it slowly.');
    await shoot('2-recipe');
    await button('Plan it').click();
    await field('Time').fill('19:15');
    await shoot('3-sheet');
    await button('Plan dinner').click();
    await page.getByText(/^Planned for/).waitFor();
    await button('Add to shopping list').click();
    await see('5 things added to your list');
    await shoot('4-toast');
    await button('Show').click();

    await title('Shopping');
    await page.getByRole('checkbox', { name: '2 Onions' }).check();
    await button('Remove 3 cloves Garlic').click();
    await button('Undo').click();
    await see('3 cloves Garlic');
    await button('Remove 3 cloves Garlic').click();
    await see('1 of 4');
    for (const what of ['Soap', 'soap']) {
      await button('Add').click();
      await field('What').fill(what);
      await button('Add to list').click();
    }
    await see('That is on the list already');
    await shoot('5-refused');
    await page.keyboard.press('Escape');
    await page.getByRole('switch', { name: 'Hide what I have' }).check();
    check('hidden', await page.getByText('2 Onions').count() === 0);
    await shoot('6-shopping');

    await button('Plan').click();
    await see('At 19:15');

    // Two guests sit down, and one is moved to the seat of the other. In between, nothing gets into the recording
    for (const [seat, who] of [[2, 'Ana'], [6, 'Ben']]) {
      await button(`Seat ${seat}`).click();
      await field('Name').fill(who);
      await button('Add guest').click();
      await button(who).waitFor();
    }
    const middle = async name => { const b = await button(name).boundingBox(); return [b.x + b.width / 2, b.y + b.height / 2]; };
    await button('Ana').scrollIntoViewIfNeeded();
    const ana = await middle('Ana'), ben = await middle('Ben');
    await page.mouse.move(...ana);
    await page.mouse.down();
    await page.mouse.move(...ben, { steps: 10 });
    await shoot('7-moving');
    await page.mouse.up();
    const apart = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1]);
    check('changed seats', apart(await middle('Ana'), ben) < 30 && apart(await middle('Ben'), ana) < 30);
    await button('Ana').press('ArrowUp');
    await shoot('7-plan');
    await page.getByRole('checkbox', { name: 'Quick beef soup' }).click();
    await field('Stars').fill('5');
    await button('Had it').click();
    await see('★★★★★');
    await button('Month after').click();
    await page.locator('.day').first().click();
    await see('Nothing planned. Open a recipe to plan it');
    await button('Cooked').click();
    await button('More: Goal for a week').click();
    await see('1 of 5');
    await shoot('8-cooked');

    await button('Recipes').click();
    await button('Add').click();
    await field('Name').fill('Toast');
    await field('What it needs, with commas').fill('Bread, butter');
    await button('Add recipe').click();
    await see('Toast is with your own recipes');
    await page.getByRole('combobox', { name: 'Kind' }).selectOption('My own');
    await page.getByRole('button', { name: /^Toast/ }).click();
    await button('Remove recipe').click();
    await shoot('9-asks');
    await page.locator('body > dialog').getByRole('button', { name: 'Remove recipe' }).click();
    await see('Nothing here yet');
    await page.getByRole('combobox', { name: 'Kind' }).selectOption('Vegetarian');
    await see('Smoky vegetarian stew');
    await page.getByRole('combobox', { name: 'Kind' }).selectOption('All');
    await field('Search').fill('golden seafood');
    await button("Search the web for 'golden seafood'").click();
    await see('Golden seafood skewers');
    await field('Search').fill('');
    await page.getByRole('combobox', { name: 'Kind' }).selectOption('Beef');
    await page.getByRole('button', { name: /^Lemon beef/ }).click();
    check('two screens', await page.locator('main').count() === 2);
    await see('Cook it slowly.');

    await page.setViewportSize({ width: 390, height: 844 });
    await shoot('10-phone');
    await page.goBack().catch(() => {});
    await page.waitForFunction(() => document.querySelectorAll('main').length === 1);
    await page.emulateMedia({ colorScheme: 'dark' });
    await shoot('11-dark');
    await page.getByRole('button', { name: /^Lemon beef/ }).click();

    const [file] = await Promise.all([page.waitForEvent('download'), button('Save recording').click()]);
    await file.saveAs(path.join(out, 'web.gibo'));

    // Everything is there again, with nothing asked again
    online = false;
    await page.reload();
    await see('Cook it slowly.');
    for (const device of ['iphone', 'android', 'mac']) {
      const recording = path.join(tests, `meals-${device}.gibo`);
      if (!fs.existsSync(recording)) continue;
      await page.setInputFiles('#file', recording);
      await see(`Did everything in meals-${device}.gibo again`);
      await see('Cook it slowly.');
    }
  } catch (e) {
    check(e.message);
    await shoot('failed');
  }

  await browser.close();
  server.close();
  recipes.kill();
  process.exit(problems ? 1 : 0);
})();
