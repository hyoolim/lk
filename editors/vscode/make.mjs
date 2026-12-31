// Puts the colors and snippets of the TextMate bundle in made/, in the form that VS Code wants. So there's one of each
import { copyFileSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs'

const here = new URL('.', import.meta.url)
const bundle = new URL('../madi.tmbundle/', here)
const made = new URL('made/', here)

const plain = text => text.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&amp;/g, '&')

// A snippet only has texts, so this is enough to read one
const read = file => Object.fromEntries(
  [...readFileSync(file, 'utf8').matchAll(/<key>([^<]*)<\/key>\s*<string>([^<]*)<\/string>/g)].map(
    ([, key, value]) => [key, plain(value)]))

mkdirSync(made, { recursive: true })
copyFileSync(new URL('Syntaxes/madi.tmLanguage', bundle), new URL('madi.tmLanguage', made))
copyFileSync(new URL('../../LICENSE', here), new URL('LICENSE.txt', here))

const snippets = {}

for (const file of readdirSync(new URL('Snippets/', bundle)).sort()) {
  const { name, tabTrigger, content } = read(new URL(`Snippets/${encodeURIComponent(file)}`, bundle))

  if (!name || !tabTrigger || !content)
    throw new Error(`${file} needs a name, a tabTrigger and a content`)

  snippets[name] = { prefix: tabTrigger, body: content.split('\n'), description: name }
}

writeFileSync(new URL('snippets.json', made), JSON.stringify(snippets, null, 2))
