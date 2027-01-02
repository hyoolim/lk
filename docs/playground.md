# Playground

The [playground](https://hyoolim.github.io/madi/) runs Madi in a browser. You press buttons and drag numbers in the code, and everything you did plays again with each change. It's built on [record and replay](record-and-replay.md).

- [Build it](#build-it)
- [The opening](#the-opening)
- [What's in it](#whats-in-it)
- [How it works](#how-it-works)
- [Drawing](#drawing)
- [Adding a language](#adding-a-language)
- [The expense tracker](#the-expense-tracker)
- [Web requests](#web-requests)

## Build it

```sh
make build PRESET=release
playground/build.sh path/to/folder
```

This needs [Emscripten](https://emscripten.org). `playground/make_pages.madi` puts the pages together, with the Madi from the first line, or another one in `MADI`. The folder gets `index.html`, `expenses.html`, `rates.html` with its `web.js`, and `madi.js`, which is the interpreter as WebAssembly. The fonts in `playground/fonts` go into `index.html`. Serve the folder with any web server, such as `python3 -m http.server`.

The Madi side can be tested without a browser. `make test` does that, by running `playground/main.madi` and `playground/live.madi` with the normal `madi`.

GitHub does the same after every push to `main`, and publishes the playground at [hyoolim.github.io/madi](https://hyoolim.github.io/madi/) once it was built and its own tests passed, without waiting for the others. The expense tracker and the currency rates aren't on that site. `.github/workflows/website.yml` has the steps.

## The opening

Someone who is new here lands on something that already went wrong: Mia bought one ticket and paid twice. One button goes back to the click that caused it. There, the page says what's missing in the check of `on(Pay)`, from `if (seat != '')` to `if (seat != '' && charges.size == 0)`, and then her same clicks come out right.

It's an ordinary recording, `playground/examples/twice.gibo`, that uses the words of `page.madi`. The page shows less around it and says what to do, in three parts. A part ends when Madi says that the rule `never('Charged twice')` breaks at the step on the screen, and no longer breaks. So any change that fixes it counts.

- `build.sh` runs it once and puts what Madi printed into the page. So it's on the screen before Madi has loaded.
- The page marks the line that starts with `if (`. It waits until someone stops typing before it runs the code, so half a word isn't an error.
- If Pay never charges anyone, nobody is charged twice, but `eventually('Paid')` never holds. Then the page says what's wrong.
- It isn't saved, and always starts from the beginning. Whoever has used the other examples before lands on those, with their own work. "Paid twice", next to the examples, opens it again.
- [`#paid-twice`](https://hyoolim.github.io/madi/#paid-twice) after the address opens it for everyone, and an example's name, such as `#billing`, opens that one.

## What's in it

Each kind of program has words of its own, written in Madi in `playground/languages`:

| Example | Language | Its words |
| --- | --- | --- |
| Web page | `page.madi` | `page`, `box`, `row`, `h1`, `p`, `button`, [`CSS`](css.md) |
| Infrastructure | `infra.madi` | `config`, with `defaults`, `server` and `bucket` in it, `visitors`, `rush`, `crash`, `on` |
| Billing | `billing.madi` | All of `page.madi`, `Bill`, `calendar`, `statement`, `money` |
| Smart home | `home.madi` | `house`, `outside`, `heat_when`, `open_window`, `hour`, `cost`, `on` |
| Bee game | `bee.madi` | `player`, `wall`, `tick`, `score`, `over`, `on` |
| Expense tracker | `app.madi` | See [below](#the-expense-tracker) |

The programs themselves are recordings in `playground/examples`, so they come with clicks to replay. The expense tracker is `expenses.madi`.

The shop has a [rule](record-and-replay.md#rules-that-always-hold), `always('Everything sold is in stock')`. With `stock = 1` for the beans, the step that breaks it is red in the timeline, and the rest still plays. The playground marks and never refuses, since it shows what would happen.

The shop records what people did, such as `Buy {"what":"latte"}`, with [actions](record-and-replay.md#actions). Every one of its buttons changes something you can see: the stock, the cart, the price, or the color of the page as an order moves along. The configuration is a [language](languages.md), so its rules are the first lines of `infra.madi`.

Three of the examples ask what would have happened with other rules, and say with [`always` and `never`](record-and-replay.md#rules-that-always-hold) what must not:

- **Infrastructure** plays a day of visitors against the configuration. A `server` starts more machines when it's busy, up to `most`, and they need `starts_in` minutes. One that has too much to do for a while crashes, and then the others have even more to do. Without `visitors` there's no day, and the page lists the settings and where each one came from.
- **Billing** is two months of one customer. A `Wait` action moves the calendar, so the bills only depend on the steps.
- **Smart home** is a day in a house. `heat_when` says if it should be warmer. How a house gets warm and cold is in `home.madi`.

In the bee game, the rules are the variables at the top: gravity, lift, speed and the gap between the hedges. After you change one, the same flight plays with the new rule, and the path from before stays behind it to compare.

## How it works

The JavaScript in the page only handles the screen and input. Everything you do becomes a line of text, and Madi decides what it means.

What it says around a program comes from Madi too: a card for each step, the marks and times on the timeline, the words below it, and the choices for what's different. That's in `playground/around.madi`, and changes there need no JavaScript. The page itself handles what has to follow every frame or key: the loop, the pointer that presses buttons, dragging numbers, and the colors in the editor.

For the playground, every change runs the program again from the start. `playground/play.madi` reads the recording, applies the change and prints what to show. The page starts Madi once and calls `Play.run` for each change. After each answer it cleans up the memory, so that the next change rarely has to wait for that. `playground/main.madi` does the same from the command line, and the tests use that. The changes are:

| Change | Meaning |
| --- | --- |
| `click time name` | Adds a click or an action, and drops the steps after it |
| `run time code` | Runs a line of code inside the program |
| `from n` | The edited code only counts from step n on. 0 is from the start |
| `without n` | Leaves step n out, or puts it back |
| `accept` | What's different becomes how it was |
| `keep n`, `remove n` | Keeps the first n steps, or removes step n from the recording |
| `back` | Forgets what's different |
| `clear` | Removes everything you did |
| `seed n` | Other random numbers |
| `now time` | Moves the whole recording so that its last step is at this time |
| `renew` | For something saved a while ago. An example that nobody edited gets the newer code of the page |

`playground/earlier.madi` knows the code of earlier examples by a number for each. When you change the code of an example, add the number of the code before, or people who have it saved keep the old one. `Earlier.sum_of(code)` gives it.

### The loop

What you did plays over and over, with a pointer that presses each button. A change to the code doesn't start it again. The old version keeps playing until the new one is ready, and that one goes on from the same moment.

Drawing a page takes about ten times as long as doing a step. So the page asks for what it needs first, in `want.txt`:

| Line | Meaning |
| --- | --- |
| `pages 0 3 4` | Only draw these steps. `-1` is the last one |
| `notes` | Draw everything, and say what's different in words |

First it's the moment on the screen, then the steps after it, and the notes at the end. Madi also remembers the drawings from the last run, and uses them again if the code and every step up to there are the same.

A language can only leave out drawings if it sets `Drawing.can_skip? = True`, and `page.madi` does. If the program changes a variable of its own while it's being drawn, Madi notices and draws every page. The bee game and the two days have all their moments in one drawing, so they always draw.

On a page, long waits between two steps are shortened, since nothing happens in them. Pressing a button takes over from the moment that you see, and Undo brings the steps back that this replaced. If someone's device is set to reduce motion, the loop starts paused.

### How it was and how it is now

There are two things you can change about what happened: the code, and which steps there were. The recording stays the way it was, with the code from then. What's different is kept next to it, in `code.madi` and `what.txt`, which has lines such as `from 3` and `without 2 4`.

Madi makes a [past](record-and-replay.md#a-past-as-a-value) of each, runs both, and prints two sets of drawings with a line for every difference. The page puts them side by side. Without a difference there's one run, and the words that a step changed are marked as `new`, which the page shows in yellow. Games don't have that. The top of `play.madi` lists what it prints.

### What each variable was

Behind each line of the code, the page shows what its variables were in the step on the screen, with a column for each time through a loop. What the line changed is darker. Someone who pauses at Mia's second press of Pay sees `charges = [40] → [40, 40]`. "Values" above the code turns it off.

The page asks for `values 3` once the pictures are there. `play.madi` then does the steps up to that one again with [`inside`](record-and-replay.md#what-each-variable-was), and says which text goes behind which line. A step that ran with other code than what's on the screen has none, and neither do pictures that move, as they have too many moments.

### One variable over all steps

Press a value behind the code, such as `charges = [40]`, and that variable is there as a bar for each step, right below the marks of the timeline. The page scrolls there if it's off the screen. Pressing a name in the code itself, or in the list below the timeline, does the same, and pressing it in the list again hides it. A variable inside of a function has no value after a step, and the page says so. A number is as high as it is, and a list as high as it has items. Text, `True` and the like have a flat bar, with the value below it wherever it changed. A step that broke a rule is red, and pressing a bar goes to its step. With changed code there's one row for each version.

The list has the variables that a step changed. The page asks for `follow charges`, and `playground/follow.madi` draws it with [`follow`](record-and-replay.md#a-past-as-a-value).

If a rule broke, one is there before anyone picks it. The page asks for `follow` without a name, and Madi takes the first number or list that the rule looks at, also in the functions that it calls. So the opening shows `charges` from the start. On a low screen, the timeline and the bars are above the page there, so nobody has to scroll to see them.

In pictures that move, timers change variables all the time, and not only the steps. So Madi looks at them after every timer. The fields of records and of what the language defines count too, such as `room.inside` and `web.waiting`. A number that changed often is a line, and anything else a bar from one change to the next. The value goes along with the moment on the screen, and pressing the line goes to that moment. A language can add words such as `cost` with `measures := ['cost']` in its file.

### Colors in the editor

`playground/colors.js` colors the code at every key, in the tab with the words too. It tells comments, texts, numbers, keywords, constants such as `True`, types and new names apart. The grammar in `editors` colors the same things, so change both when Madi gets another keyword. Only the numbers you can drag are underlined.

### Warnings while you edit

Half a second after you stop typing, the page lists what [`madi check`](check.md) finds, and marks those lines. Pressing a warning goes to its line. These are only warnings. The program runs as before, and stops only if it gets to a mistake.

The page has a second copy of Madi for this, in a worker of its own that starts with the first edit. So checking never slows down or stops the program. `playground/warnings.madi` is what it runs, and `playground/warnings.js` shows the result. The words of the language are taken into account, but mistakes in the language itself aren't shown.

## Drawing

A language draws by printing lines, which the page puts on the screen. The parts are separated by tabs. `playground/draw.madi` makes them:

```
draw := Draw(host)
draw.open(line, 'div', PlayLooks.box)               # starts an element
draw.leaf(line, 'button', '', 'Go', 'click', 'go')  # an element with only text
draw.text('words')
draw.close
```

Languages that draw HTML make it with the [HTML builder](html.md), so an element in the wrong place stops the program with an error. `draw.write` puts it on the screen:

```
draw.write(HTML.tree {
    div { class = PlayLooks.box; button('Go') { data_click = 'go' } }
})
```

There, `data-click` is the `click` below, and `data_line` says which line of the program an element is from. The bee game and the two days draw with SVG, which the builder doesn't have, so they use `draw.open`.

`playground/play_looks.madi` has the styles, made with the [CSS builder](css.md). A misspelled look or property is an error. They're checked when the page is built, the same way as [those of the tracker](#how-it-looks).

`line` is the line in the program that the element is from, or 0. After that come a tag, a class, and pairs of attributes. Some attributes have a meaning of their own:

| Attribute | Meaning |
| --- | --- |
| `click` | Pressing it does that click |
| `frames`, `seconds` | Moves through a list of places, with that many seconds for each |
| `once` | It's a game: a press counts at once, and one after the end starts a new game |
| `from`, `until` | Only there between those two places |
| `ghost` | When something is different, also show it the way it was |

The page only accepts a short list of tags and attributes, since a recording may be from someone else. A new kind of element has to be added there too. What `around.madi` draws comes as a `part`. It can use the classes of the page, and also `step` and `time`, which go to that step or moment, `change`, which does one of the changes above, and `page`, for a small picture of a step.

`Drawing.last?` says if this is the last step, so a language can skip drawings that nobody will see.

## Adding a language

1. Write `playground/languages/name.madi`. It starts with [what it needs](language.md#what-a-file-may-use), such as `needs(HTML, Mirror)`, and defines `language := { host | ... }`, which returns a scope with the words. [Adding words](record-and-replay.md#adding-words) lists what the host has.
2. Write `playground/examples/name.gibo` with the line `program name.madi`, a `seed`, the `code`, and at least a `start`.
3. If the language remembers what the program said when it started, forget that in `host.restart { ... }`. Otherwise it's there twice when code changes in the middle.
4. Add its styles to `playground/play_looks.madi`.
5. Add the name to the list in `playground/build.sh`, and to `ABOUT` in `playground/index.html`.
6. Add it to `tests/playground/run.sh`.

`page.madi` is the best one to start from. Four things it shows:

- Its words are written with the ones of HTML around them, by `Mirror.move_with(..., HTML.words)`.
- `Mirror.with(body, words())` runs a block with extra words, so that `button` only means something inside `page { ... }`.
- `Mirror.of(SCOPE).caller.line` finds the line that used a word.
- `host.drawing(@body)` makes a block of the program one that [can't change anything](#drawing-changes-nothing). What a button does goes through `host.later`, and what the words have to know from one to the next is in `host.make_notes()`.

## Web pages

Besides `box`, `row`, `button`, `h1` and `p`, a page in the playground can use most elements of HTML that have text in them, such as `ul`, `li`, `table`, `h2`, `strong` and `details`, with their attributes:

```
page {
  ul { li('Milk'); li('Tea') { style = CSS.inline { color = 'green' } } }
  p { ul { li('Milk') } }   # Error: Cannot put ul in p, which only takes phrasing content
}
```

A button does an action, or runs code of its own: `button('Buy', Buy { what = 'latte' })` or `button('Buy') { sold += 1 }`. The `style { hue = 28 }` of older programs still works.

A variable of the program wins over an element with the same name. Forms, images, links and scripts aren't there.

## The expense tracker

`playground/examples/expenses.madi` is a whole app in about 150 lines: a form, a list, totals per month and category, and a budget. It has its own page, `expenses.html`.

It's kept apart from the playground because it stays running. Doing everything again for each key you type would get slow, so `playground/live.madi` keeps the program going and gets one command at a time: `open`, `example`, `do`, `undo`, `code`, `look`, `clear` and `merge`. The top of that file explains them. A step that breaks a [rule](record-and-replay.md#rules-that-always-hold) is refused, and isn't in the recording.

The recording is also the saved data. There's no other storage format: opening the app replays it. `merge` adds what was done on one device to what another one saved, by time, and leaves out what's already there.

Two devices can upload at the same moment, and then one replaces what the other just saved. So the page saves which uploads a recording has. A device whose own upload isn't among them adds its steps again.

A program for `app.madi` keeps what it knows in variables, says what someone can do with [actions](record-and-replay.md#actions), changes the variables in `on`, and describes the page from them:

```
Add := action { what : String }
items := []
what := input('what', '')
wrong := wrong_with(Add)

on(Add) { a | items.push!(a.what); what.clear; wrong.clear }

page {
  columns {
    part {
      form(Add) {
        field(what, 'What', 'text')
        wrong.text == '' ? Nil ! { problem(wrong.text) }
        submit('Add')
      }
      items.each { i | note(i) }
    }
  }
}
```

`form(Add)` makes an `Add` from the inputs named like its fields. If they can't be [read](types.md#reading-from-text), the step is `enter Add=` with what's wrong, and `on(Add)` doesn't run. The recording has the actions themselves, such as `do 1798502403 Add {"what":"Tea"}`.

`button('Delete', Delete { id = i.id })` does that action when it's pressed. A button or form can also have the name of a click, such as `button('Cancel', 'cancel')` with `on('cancel')`, for what isn't worth an action.

| Words | For |
| --- | --- |
| `page { ... }` | Describes the page. Runs again after every step |
| `input(name, start)` | Something that can be typed or picked. Has `text`, `set` and `clear` |
| `wrong_with(Action)` | An input with what's wrong in the form for that action. Empty if nothing is |
| `typed(type) { record \| ... }` | [Reads](types.md#reading-from-text) a record from the inputs named like its fields. Returns what's wrong, or `Nil` |
| `Date`, `Money`, `today`, `date`, `money`, `cents`, `month_name` | Dates and amounts. These are smaller ones than the `Date` and `Money` of the [library](library.md#money), and `cents` is a field of this `Money` |
| `banner`, `columns`, `part`, `buttons` | Layout, inside `page` |
| `title`, `heading`, `note`, `strong`, `problem`, `price` | Text |
| `form`, `fields`, `field`, `choice`, `submit`, `button`, `set_button` | Input |
| `months`, `meter`, `day_line`, `item` | Totals and lists |

### Drawing changes nothing

The block of `page` runs again after every step, and sometimes only to look at a page from before. If it added 1 to something, that would depend on how often it ran. So it can only change what it made itself, as with [`read_only`](types.md#read_only):

```
seen := 0
page {
  seen += 1          # Error: Cannot change seen here, since this is drawn again after every step. Change it in an on
}
```

What a `button` does isn't a part of that, so `button('More') { n += 1 }` in the page of `page.madi` is fine. Older recordings still do what they did, and have the line [`loose drawing`](record-and-replay.md#the-recording).

### Older recordings

The tracker had clicks before it had actions, and people have recordings with them. The program says what they are now with [`formerly`](record-and-replay.md#when-actions-change):

```
formerly('save') { Save }
formerly('delete') { id | Delete { id = id } }
```

A `click 1798502403 save` becomes a `do` step when the recording is opened. `Save` is made from what the inputs had at that moment. Opening the new recording again changes nothing.

The page sends the newer code in front of a recording, as in `open 57 earlier` with 57 lines of code. With `earlier`, that code only counts if nobody changed the older one, which `playground/earlier.madi` knows, and if everything in the recording works with it. Don't put it into the recording, since Madi compares both to know which rules a step still has to follow.

### How it looks

`playground/looks.madi` has the styles, made with the [CSS builder](css.md), and `app.madi` uses them as `class = Looks.banner`. A misspelled look or property is an error.

Checking the styles takes longer than opening the app, so `build.sh` does it once. `make_looks.madi` writes them as a stylesheet, which goes into the page, and as a small Madi file with only the names of the classes. That one takes the place of `looks.madi` in the page.

## Web requests

`playground/examples/rates.madi` shows what an amount is in other money, with rates from a server. Its page, `rates.html`, is the smallest one around `live.madi`.

The program uses the same [`fetch`](record-and-replay.md#web-requests) as with `madi record`. Madi prints a `fetch` line for each request, `playground/web.js` sends it with the browser's own `fetch`, and the answer comes back as a `reply` step. Opening a recording again uses the replies in it, and sends nothing.

- The recording needs a `web` line for each site, and the page has a list of its own in `SITES`. Both have to allow it.
- The server has to allow pages from other sites to ask (CORS), or the browser refuses.
- The place where the page is published has to allow it too. Pages published on claude.ai can't reach other sites, so this one only works on a server of your own.
- `secret` and `expects` don't work, since a page has no safe place for one.
- Only pages around `live.madi` can do this, not the examples in `index.html`.
