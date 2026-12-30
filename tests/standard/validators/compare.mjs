// Asks Madi and two validators about random pages, and lists where they disagree.
// Usage: compare.mjs path/to/madi path/to/stdlib [seed] [count]
//
// None of the validators is always right, and neither is Madi. The standard decides. A page is made
// as small as it can be while they still disagree, so there's only one thing to look up. If Madi is
// wrong, fix it. If a validator is, add what it says to KNOWN with the reason.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { HtmlValidate } from 'html-validate';
import { MLEngine } from 'markuplint';
import { KNOWN } from './known.mjs';

const [madi, stdlib, seed = '1', count = '1000'] = process.argv.slice(2);
const here = dirname(fileURLToPath(import.meta.url));

// The same numbers for the same seed
let state = Number(seed);
const random = () => {
    state = (state + 0x6d2b79f5) | 0;
    let t = Math.imul(state ^ (state >>> 15), 1 | state);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const chance = (part) => random() < part;
const pick = (list) => list[Math.floor(random() * list.length)];

// What Madi knows, to make pages that are nearly right
const elements = new Map();
const every = [];

for (const line of execFileSync(madi, ['-l', stdlib, join(here, 'rules.madi')], { encoding: 'utf8' }).split('\n')) {
    const [what, tag, ...cells] = line.split('|').map((cell) => cell.trim());

    if (what === 'element') {
        elements.set(tag, { takes: cells[0].split(' ').filter(Boolean), is: cells[1].split(' '), isVoid: cells[2] === 'True', has: [] });
    } else if (what === 'attribute') {
        (tag ? elements.get(tag).has : every).push(cells);
    }
}

const tags = [...elements.keys()].filter((tag) => !['html', 'head', 'body'].includes(tag));
const inside = (category) => tags.filter((tag) => elements.get(tag).is.includes(category));

// Without these nearly every page would be wrong for the same reason
const NEEDED = {
    a: [['href', '/x']], area: [['coords', '1,2,3,4'], ['href', '/x'], ['alt', 'x']], base: [['href', '/x']], bdo: [['dir', 'ltr']],
    data: [['value', '1']], embed: [['src', '/x']], img: [['src', '/x'], ['alt', 'x']], link: [['rel', 'stylesheet'], ['href', '/x']],
    map: [['name', 'm']], meta: [['name', 'x'], ['content', 'x']], meter: [['value', '1']], object: [['data', '/x']],
    optgroup: [['label', 'x']], source: [['src', '/x']], track: [['src', '/x'], ['srclang', 'en']],
};
const SAMPLES = {
    flag: [true], url: ['/x'], address: ['/x'], count: ['2'], size: ['2'], integer: ['3'], number: ['1'], id: ['a', 'b'],
    reference: ['a', 'b'], ids: ['a', 'b'], words: ['x'], permissions: ['allow-forms', 'allow-top-navigation allow-top-navigation-by-user-activation'], autofill: ['on', 'email'],
    links: ['help', 'stylesheet', 'nofollow', 'x x'], filled: ['x', ''], control: ['x'], frame: ['x', '_x'], target: ['_blank', 'x', '_x'],
    command: ['close', '--x', 'x'], srcset: ['/x 2x'], names: ['x'], types: ['https://example.com/x', 'x'], keys: ['x', 'xy'], pings: ['/x'], blocks: ['render', 'x'],
    mime: ['text/css'], script: ['module', 'text/javascript', 'application/json', 'importmap'], text: ['x'],
};
const SAMPLES_BY_NAME = {
    lang: ['en'], hreflang: ['en'], srclang: ['en'], media: ['print'], sizes: ['10px'], coords: ['1,2,3,4', '1,2,3', '3,2,1,4', '1,2,3,4,5,6'], srcset: ['/x 2x', '/x 10w', '/x x'], imagesrcset: ['/x 2x', '/x 10w'],
    imagesizes: ['10px'], datetime: ['2026-01-01'], style: ['color: red'], is: ['x-y'], usemap: ['#m', '#x'], 
};
const WRONG = ['', 'x y', '-1', 'x'];

const makeAttribute = (tag) => {
    const own = elements.get(tag).has;
    let [name, kind] = own.length > 0 && chance(0.8) ? pick(own) : pick(every);

    // An embed takes any attribute, and the validators don't say so
    if (tag !== 'embed' && chance(0.05)) {
        [name, kind] = pick(elements.get(pick(tags)).has.concat([['x', 'text']]));
    }

    const values = SAMPLES_BY_NAME[name] ?? SAMPLES[kind] ?? kind.split(',');

    return [name, chance(0.1) && kind !== 'flag' ? pick(WRONG) : pick(values)];
};

const makeNode = (tag, depth, takes) => {
    const element = elements.get(tag);
    const attributes = new Map(chance(0.95) ? NEEDED[tag] ?? [] : []);

    while (chance(0.35)) {
        attributes.set(...makeAttribute(tag));
    }

    const own = element.takes.includes('transparent') ? element.takes.concat(takes) : element.takes;

    // What's in a template can go anywhere, and each of them skips other checks there
    return { tag, attributes, children: element.isVoid || tag === 'template' ? [] : makeChildren(own, depth) };
};

const makeChildren = (takes, depth) => {
    const children = [];
    const groups = takes.flatMap((name) => (elements.has(name) ? [[name]] : [inside(name)])).filter((group) => group.length > 0);
    const hasText = takes.some((name) => ['text', 'flow', 'phrasing', 'any'].includes(name));

    while (depth > 0 && chance(0.6)) {
        children.push(makeNode(groups.length > 0 && chance(0.9) ? pick(pick(groups)) : pick(tags), depth - 1, takes));
    }

    if (hasText ? chance(0.6) : chance(0.03)) {
        children.splice(Math.floor(random() * (children.length + 1)), 0, 'x');
    }

    return children;
};

const makePage = () => ({
    head: chance(0.2) ? [makeNode(pick(inside('metadata')), 1, [])] : [],
    body: [makeNode(pick(chance(0.95) ? inside('flow') : tags), 3, ['flow'])],
});

// As HTML and as Madi
const toHtml = (node) => {
    if (typeof node === 'string') {
        return node;
    }

    const attributes = [...node.attributes].map(([name, value]) => (value === true ? ` ${name}` : ` ${name}="${value}"`)).join('');
    const start = `<${node.tag}${attributes}>`;

    return elements.get(node.tag).isVoid ? start : `${start}${node.children.map(toHtml).join('')}</${node.tag}>`;
};
const pageToHtml = ({ head, body }) =>
    `<!DOCTYPE html><html lang="en"><head><title>t</title>${head.map(toHtml).join('')}</head><body>${body.map(toHtml).join('')}</body></html>`;
const toMadi = (node) => {
    if (typeof node === 'string') {
        return `text('${node}')`;
    }

    const lines = [...node.attributes].map(([name, value]) => `${name.replaceAll('-', '_')} = ${value === true ? 'True' : `'${value}'`}`);

    return `${node.tag} { | ${[...lines, ...node.children.map(toMadi), 'Nil'].join('; ')} }`;
};
const pageToMadi = ({ head, body }) =>
    `HTML.page { lang = 'en'; head { ${["title('t')", ...head.map(toMadi)].join('; ')} }; body { ${[...body.map(toMadi), 'Nil'].join('; ')} } }`;

// What each of them says about the pages, which is an empty text if it's fine
const folder = mkdtempSync(join(tmpdir(), 'madi-'));
const askMadi = (pages) => {
    const file = join(folder, 'pages.madi');
    const lines = pages.map((page) => `check { ${pageToMadi(page)} }`);
    writeFileSync(file, `check := { block | rescue { e | writeLine('- ', e.message) }; block(); writeLine('+') }\n${lines.join('\n')}\n`);
    const answers = execFileSync(madi, ['-l', stdlib, file], { encoding: 'utf8', maxBuffer: 1 << 28 }).trimEnd().split('\n');

    if (answers.length !== pages.length) {
        throw new Error(`Madi answered ${answers.length} times about ${pages.length} pages`);
    }

    return answers.map((answer) => answer.slice(2));
};
const strict = new HtmlValidate({ root: true, extends: ['html-validate:standard'] });
const askHtmlValidate = async (html) => {
    const { results } = await strict.validateString(html, 'page.html');

    return results.flatMap((result) => result.messages.map((m) => `${m.ruleId}: ${m.message}`));
};
const rules = Object.fromEntries([
    'permitted-contents', 'no-unknown-attr', 'no-disallowed-attr', 'no-invalid-attr-value', 'require-attr', 'form-attr-references-form', 'input-list-references-datalist', 'itemprop-requires-itemscope', 'label-for-references-labelable', 'label-no-multiple-controls', 'link-types', 'map-id-name-match', 'meta-charset-position', 'meter-value-bounds', 'no-boolean-attr-value', 'no-disallowed-ancestor', 'no-duplicate-autofocus', 'no-duplicate-dt',
    'no-duplicate-id', 'no-duplicate-visible-main', 'no-empty-table-track', 'no-extra-selected-options', 'no-ineffective-attr', 'no-input-file-value', 'no-mixed-srcset-descriptors', 'no-refer-to-non-existent-id', 'no-table-cell-overlap', 'no-table-span-overflow', 'no-unpaired-srcset-sizes', 'placeholder-label-option',
    'progress-value-bounds', 'require-ancestor', 'require-datetime', 'usemap-references-map',
].map((name) => [name, true]));
const askMarkuplint = async (html) => {
    const engine = await MLEngine.fromCode(html, { config: { rules }, ignoreExt: true, noSearchConfig: true });
    const { violations } = await engine.exec();

    return violations.map((v) => `${v.ruleId}: ${v.message}`);
};

const isKnown = (by, text, html) => KNOWN.some((k) => k.by === by && k.says.test(text) && (k.about?.test(html) ?? true));
const VALIDATORS = { 'html-validate': askHtmlValidate, markuplint: askMarkuplint };
const seen = new Map();
const ask = async (pages) => {
    const answers = askMadi(pages);

    return Promise.all(pages.map(async (page, i) => {
        const html = pageToHtml(page);
        const found = {};

        // What's known to be wrong doesn't count
        for (const [name, askIt] of Object.entries(VALIDATORS)) {
            const messages = (await askIt(html)).filter((text) => !isKnown(name, text, html));
            found[name] = messages;
        }

        const others = Object.entries(found).filter(([, messages]) => messages.length > 0);
        let group = '';

        if (answers[i] === '' && others.length > 0) {
            group = `Madi allows it, ${others.map(([name]) => name).join(' and ')} not`;
        } else if (answers[i] !== '' && others.length === 0) {
            group = isKnown('Madi', answers[i], html) ? '' : 'Only Madi says it is wrong';
        }

        return { page, html, group, madi: answers[i], others };
    }));
};

// Every page that's one step smaller
const copy = (page) => structuredClone(page);
const smaller = (page) => {
    const found = [];
    const walk = (list, path) => list.forEach((node, i) => {
        const at = [...path, i];
        const change = (edit) => {
            const next = copy(page);
            let siblings = next[at[0]];

            for (const step of at.slice(1, -1)) {
                siblings = siblings[step].children;
            }

            edit(siblings, at.at(-1));
            found.push(next);
        };
        change((siblings, n) => siblings.splice(n, 1));

        if (typeof node !== 'string') {
            if (node.children.length > 0) {
                change((siblings, n) => siblings.splice(n, 1, ...siblings[n].children));
            }

            for (const name of node.attributes.keys()) {
                change((siblings, n) => siblings[n].attributes.delete(name));
            }

            walk(node.children, at);
        }
    });
    walk(page.head, ['head']);
    walk(page.body, ['body']);

    return found;
};

const total = Number(count);
let open = [];

for (let i = 0; i < total; i += 500) {
    const answers = await ask(Array.from({ length: Math.min(500, total - i) }, makePage));
    open.push(...answers.filter((answer) => answer.group !== ''));
}

const first = open.length;

while (open.length > 0) {
    const steps = open.map((answer) => smaller(answer.page));
    const all = steps.flat();
    const answers = [];

    for (let i = 0; i < all.length; i += 1000) {
        answers.push(...await ask(all.slice(i, i + 1000)));
    }

    const next = new Map();
    let at = 0;

    open.forEach((answer, i) => {
        const own = answers.slice(at, at + steps[i].length);
        at += steps[i].length;
        const better = own.find((a) => a.group === answer.group);

        if (better) {
            next.set(better.html, better);
        } else {
            seen.set(answer.html, answer);
        }
    });
    open = [...next.values()];
}

rmSync(folder, { recursive: true });

for (const { html, group, madi, others } of [...seen.values()].sort((a, b) => (a.group < b.group ? -1 : 1))) {
    console.log(`\n${group}\n    ${html.replace(/^.*<title>t<\/title>/, '').replace('</head><body>', ' | ').replace('</body></html>', '')}`);
    [...(madi ? [['Madi', [madi]]] : []), ...others].forEach(([name, messages]) => messages.forEach((text) => console.log(`    ${name}: ${text}`)));
}

console.log(`\nCompared ${total} pages. They disagreed about ${first}, for ${seen.size} reasons`);
process.exit(seen.size > 0 ? 1 : 0);
