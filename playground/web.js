// Carries the web requests of a program in a page. Madi prints a fetch line for each one, and gets the answer as a
// reply step, see live.madi. Madi has checked what the program may ask for, and the page checks the site once more
const bytesOf = text => {
  const out = [];
  for (let i = 0; i < text.length; i++) {
    if (text[i] === '%') { out.push(parseInt(text.slice(i + 1, i + 3), 16)); i += 2; }
    else out.push(text.charCodeAt(i));
  }
  return new Uint8Array(out);
};

const failed = problem => `failed ${problem}\n`;

async function askWeb(method, url, block, sites) {
  const all = bytesOf(block), headers = [];
  let at = 0;
  // Headers up to the first empty line, and then the body
  while (at < all.length) {
    let end = all.indexOf(10, at);
    if (end < 0) end = all.length;
    const line = new TextDecoder().decode(all.subarray(at, end));
    at = end + 1;
    if (!line) break;
    const colon = line.indexOf(': ');
    headers.push([line.slice(0, colon), line.slice(colon + 2)]);
  }
  const site = new URL(url).origin;
  if (!sites.includes(site)) return failed(`This page may not reach ${site}`);
  try {
    const reply = await fetch(url, {
      method, headers, body: at < all.length ? all.subarray(at) : undefined,
      credentials: 'omit', cache: 'no-store', referrerPolicy: 'no-referrer', signal: AbortSignal.timeout(30000),
    });
    const last = new URL(reply.url).origin;
    if (!sites.includes(last)) return failed(`It redirects to ${last}, which this program may not reach`);
    const body = await reply.text(), lines = [...reply.headers].map(([k, v]) => `${k}: ${v}`);
    const text = lines.length || body ? [...lines, '', ...body.split('\n')].map(l => `    ${l}\n`).join('') : '';
    return `${reply.status}\n${text}`;
  } catch (e) {
    // Browsers don't tell pages why
    return failed(e.name === 'TimeoutError' ? `${site} took too long` : `Could not reach ${site}, or it doesn't allow pages to ask`);
  }
}

// Returns a function that takes a line of what Madi printed, and calls done with what comes after reply and the time
const carryWeb = sites => async (line, done) => {
  const [, number, method, url, block = ''] = line.split('\t');
  done(`${number} ${await askWeb(method, new TextDecoder().decode(bytesOf(url)), block, sites)}`);
};
