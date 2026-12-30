const parts = [];
for (let i = 0; i < 1500; i++) {
    parts.push(
        `{"id": ${i}, "name": "item \\"${(i * 7919) % 1000}\\"", "price": ${i % 50}` +
            '.25, "tags": ["red", "large"], "open": true, "more": null}',
    );
}
const text = '[' + parts.join(',\n ') + ']';
let pos = 0;
const size = text.length;

function skip() {
    while (pos < size && (text[pos] === ' ' || text[pos] === '\n')) pos += 1;
}

function word() {
    pos += 1;
    const start = pos;
    let escaped = false;
    while (text[pos] !== '"') {
        if (text[pos] === '\\') {
            pos += 1;
            escaped = true;
        }
        pos += 1;
    }
    const s = text.slice(start, pos);
    pos += 1;
    return escaped ? s.replaceAll('\\"', '"') : s;
}

function number() {
    const start = pos;
    while (pos < size && !',]} '.includes(text[pos])) pos += 1;
    return Number(text.slice(start, pos));
}

function value() {
    skip();
    const c = text[pos];
    if (c === '"') {
        return word();
    } else if (c === '{') {
        const m = new Map();
        pos += 1;
        skip();
        while (text[pos] !== '}') {
            skip();
            const k = word();
            skip();
            pos += 1;
            m.set(k, value());
            skip();
            if (text[pos] === ',') pos += 1;
        }
        pos += 1;
        return m;
    } else if (c === '[') {
        const items = [];
        pos += 1;
        skip();
        while (text[pos] !== ']') {
            items.push(value());
            skip();
            if (text[pos] === ',') pos += 1;
        }
        pos += 1;
        return items;
    } else if (c === 't') {
        pos += 4;
        return true;
    } else if (c === 'f') {
        pos += 5;
        return false;
    } else if (c === 'n') {
        pos += 4;
        return null;
    }
    return number();
}

const items = value();
const sum = items.reduce((total, item) => total + item.get('id'), 0);
console.log(`${size} ${items.length} ${items[7].get('name')} ${sum}`);
