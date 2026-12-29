# Playground

The playground runs Link in a browser. You press buttons and drag numbers in the code, and everything you did plays again with each change. It's built on [record and replay](record-and-replay.md).

- [Build it](#build-it)
- [What's in it](#whats-in-it)
- [How it works](#how-it-works)
- [Drawing](#drawing)
- [Adding a language](#adding-a-language)
- [The expense tracker](#the-expense-tracker)
- [Web requests](#web-requests)

## Build it

```sh
playground/build.sh path/to/folder
```

This needs [Emscripten](https://emscripten.org) and Python 3. It writes `index.html`, `expenses.html`, `rates.html` with its `web.js`, and `link.js`, which is the interpreter as WebAssembly. Serve the folder with any web server, such as `python3 -m http.server`.

The Link side can be tested without a browser. `make test` does that, by running `playground/main.lk` and `playground/live.lk` with the normal `lk`.

## What's in it

Each kind of program has words of its own, written in Link in `playground/languages`:

| Example | Language | Its words |
| --- | --- | --- |
| Web page | `page.lk` | `page`, `box`, `row`, `h1`, `p`, `button`, `style` |
| Infrastructure | `infra.lk` | `defaults`, `server`, `bucket` |
| Bee game | `bee.lk` | `player`, `wall`, `tick`, `score`, `over`, `on` |
| Jumping game | `game.lk` | `wall`, `tick`, `blocked`, `on` |
| Expense tracker | `app.lk` | See [below](#the-expense-tracker) |

The programs themselves are recordings in `playground/examples`, so they come with clicks to replay. The expense tracker is `expenses.lk`.

In the bee game, the rules are the variables at the top: gravity, lift, speed and the gap between the hedges. After you change one, the same flight plays with the new rule, and the path from before stays behind it to compare.

## How it works

The JavaScript in the page only handles the screen and input. Everything you do becomes a line of text, and Link decides what it means.

For the playground, every change runs the program again from the start. Loading Link and its libraries takes longer than most programs, so the page does that once, keeps a copy of the memory, and goes back to it before each run. `playground/main.lk` reads the recording, applies the change and prints the drawing and the new recording. The changes are:

| Change | Meaning |
| --- | --- |
| `click time name` | Adds a click, and drops the clicks after it |
| `run time code` | Runs a line of code inside the program |
| `keep n`, `remove n` | Keeps the first n steps, or removes step n |
| `clear` | Removes everything you did |
| `seed n` | Other random numbers |
| `now time` | Moves the whole recording so that its last step is at this time |

## Drawing

A language draws by printing lines, which the page puts on the screen. The parts are separated by tabs. `playground/draw.lk` makes them:

```
draw := Draw(host)
draw.look('card', 'padding:16px')               # a name for some CSS
draw.open(line, 'div', 'card')                  # starts an element
draw.leaf(line, 'button', '', 'Go', 'click', 'go')  # an element with only text
draw.text('words')
draw.close
```

Languages that draw HTML make it with the [HTML builder](html.md), so an element in the wrong place stops the program with an error. `draw.write` puts it on the screen:

```
draw.write(HTML.tree {
    div { class = 'card'; button('Go') { data_click = 'go' } }
})
```

There, the class is the name of the look, and `data-click` is the `click` below. `data_line` says which line of the program an element is from. The two games draw with SVG, which the builder doesn't have, so they use `draw.open`.

Looks are only text. A name that no look has gives an element without a style and no error, and so does a mistake in the CSS. `tests/playground/run.sh` checks the names.

`line` is the line in the program that the element is from, or 0. After that come a tag, the name of a look, and pairs of attributes. Some attributes have a meaning of their own:

| Attribute | Meaning |
| --- | --- |
| `click` | Pressing it does that click |
| `frames`, `seconds` | Moves through a list of places, with that many seconds for each |
| `once` | Stops at the end instead of starting over |
| `from`, `until` | Only there between those two places |
| `ghost` | After an edit, also show it the way it was before |

The page only accepts a short list of tags and attributes, since a recording may be from someone else. A new kind of element has to be added there too.

`Drawing.is_last` says if this is the last step, so a language can skip drawings that nobody will see.

## Adding a language

1. Write `playground/languages/name.lk`. It defines `language := { host | ... }`, which returns a scope with the words. [Adding words](record-and-replay.md#adding-words) lists what the host has.
2. Write `playground/examples/name.gibo` with the line `program name.lk`, a `seed`, the `code`, and at least a `start`.
3. Add the name to the list in `playground/build.sh`, and to `ABOUT` in `playground/index.html`.
4. Add it to `tests/playground/run.sh`.

`page.lk` is the best one to start from. Three things it shows:

- Its words are written with the ones of HTML around them, by `Mirror.move_with(..., HTML.words)`.
- `Mirror.with(body, words())` runs a block with extra words, so that `button` only means something inside `page { ... }`.
- `Mirror.of(SCOPE).caller.line` finds the line that used a word.

## Web pages

Besides `style`, `box`, `row`, `button`, `h1` and `p`, a page in the playground can use most elements of HTML that have text in them, such as `ul`, `li`, `table`, `h2`, `strong` and `details`, with their attributes:

```
page {
  ul { li('Milk'); li('Tea') { style = 'color:green' } }
  p { ul { li('Milk') } }   # Error: Cannot put ul in p, which only takes phrasing content
}
```

A variable of the program wins over an element with the same name. Forms, images, links and scripts aren't there.

## The expense tracker

`playground/examples/expenses.lk` is a whole app in about 130 lines: a form, a list, totals per month and category, and a budget. It has its own page, `expenses.html`.

It's kept apart from the playground because it stays running. Doing everything again for each key you type would get slow, so `playground/live.lk` keeps the program going and gets one command at a time: `open`, `do`, `undo`, `code`, `look`, `clear` and `merge`. The top of that file explains them.

The recording is also the saved data. There's no other storage format: opening the app replays it. `merge` adds what was done on one device to what another one saved, by time.

A program for `app.lk` keeps what it knows in variables, changes it in `on`, and describes the page from it:

```
Item := type { what : String }
items := []
wrong := Nil
what := input('what', '')

on('save') { wrong = typed(Item) { i | items.push!(i); what.clear } }

page {
  columns {
    part {
      form('save') {
        field(what, 'What', 'text')
        wrong.nil? ? Nil ! { problem(wrong) }
        submit('Add')
      }
      items.each { i | note(i.what) }
    }
  }
}
```

| Words | For |
| --- | --- |
| `page { ... }` | Describes the page. Runs again after every step |
| `input(name, start)` | Something that can be typed or picked. Has `text`, `set` and `clear` |
| `typed(type) { record \| ... }` | [Reads](types.md#reading-from-text) a record from the inputs named like its fields. Returns what's wrong, or `Nil` |
| `Date`, `Money`, `today`, `date`, `money`, `cents`, `month_name` | Dates and amounts |
| `banner`, `columns`, `part`, `buttons` | Layout, inside `page` |
| `title`, `heading`, `note`, `strong`, `problem`, `price` | Text |
| `form`, `fields`, `field`, `choice`, `submit`, `button`, `set_button` | Input |
| `months`, `meter`, `day_line`, `item` | Totals and lists |

## Web requests

`playground/examples/rates.lk` shows what an amount is in other money, with rates from a server. Its page, `rates.html`, is the smallest one around `live.lk`.

The program uses the same [`fetch`](record-and-replay.md#web-requests) as with `lk record`. Link prints a `fetch` line for each request, `playground/web.js` sends it with the browser's own `fetch`, and the answer comes back as a `reply` step. Opening a recording again uses the replies in it, and sends nothing.

- The recording needs a `web` line for each site, and the page has a list of its own in `SITES`. Both have to allow it.
- The server has to allow pages from other sites to ask (CORS), or the browser refuses.
- The place where the page is published has to allow it too. Pages published on claude.ai can't reach other sites, so this one only works on a server of your own.
- `secret` and `expects` don't work, since a page has no safe place for one.
- Only pages around `live.lk` can do this, not the examples in `index.html`.
