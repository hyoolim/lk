<picture>
  <source media="(prefers-color-scheme: dark)" srcset="logo/logo-yellow.svg">
  <img src="logo/logo-purple.svg" alt="The logo of Madi" width="175" height="108">
</picture>

# Madi

**A programming language where you can replay what happened, change the code, and see how it would have gone.**

**Madi** (마디, say "MAH-dee") is Korean for a joint, as in bamboo or a finger, and for a bar of music. A run of a program has joints too, and you can go back to any of them. Its recording is a **gibo** (기보, say "GHEE-boh"): the written record of a Go game, and also music written down.

**[Try it in your browser](https://hyoolim.github.io/madi/)**, without installing anything, or [read the documentation](https://hyoolim.github.io/madi/docs/).

Or **[open it in Codespaces](https://codespaces.new/hyoolim/madi?quickstart=1)**, for a terminal and VS Code with a five-minute [tour](tour/README.md). That needs a GitHub account and takes a few minutes to start.

Madi can save everything that reaches a program from outside: clicks, web replies, the time and random numbers. So when something goes wrong, you don't have to guess how to make it happen again. You replay it, fix the code, and replay the same session with the fix.

Madi is new and changes often. It's fun to try, but not ready to depend on yet. It was called Link until the end of 2026. Recordings from then still work, and so do files that end in `.lk`.

## See it work

This is a shop, in `shop.madi`:

```
total := 0

on('tea')    { total += 4; writeLine('Total: $', total) }
on('coupon') { total -= 5; writeLine('Total: $', total) }
```

**Record** a session. On the command line a click is a word you type, here `tea`, `coupon` and `tea`:

```console
$ madi record shop.madi
Recording to shop.gibo. Type a click and press Enter, or Ctrl-D to stop.
tea
Total: $4
coupon
Total: $-1
tea
Total: $3
Saved shop.gibo
```

The coupon took the total below zero, so the second tea only cost $3. `shop.gibo` is a text file with the code and the three clicks, and `madi replay shop.gibo` does exactly the same again.

**Change** the coupon in `shop.madi`, so that it stops at zero:

```
on('coupon') { total = 0.max(total - 5); writeLine('Total: $', total) }
```

**Replay** the same clicks with the new code:

```console
$ madi replay shop.gibo shop.madi
[tea]
Total: $4
[coupon]
Total: $0
[tea]
Total: $4
Replayed 3 clicks with changed code
```

### Say what must never happen

A program can have rules, which are checked after every step:

```
never('the shop owes money') { total < 0 }
```

Add this to the first version of the shop, and a replay finds the click that broke it:

```
A rule broke, first at click 2 of 3: 'coupon': the shop owes money
```

While you record, a click that breaks a rule is refused and undone. With `madi replay --rules stop`, any old session becomes a test. And with [`madi compare`](docs/record-and-replay.md#one-module), a new version of a module runs on what the old one went through, in any program. Given many recordings of a whole program, it says [what a change does to all of them](docs/record-and-replay.md#many-recordings), and when.

### Let Madi look for the click

`madi try` does the clicking itself. It tries random clicks, times and web replies until a rule breaks, and saves the shortest session that does it:

```console
$ madi try shop.madi
Broken rule: the shop owes money
    click coupon
  madi replay shop.gibo
```

It can try values for a single function too. And if someone sends you a long recording of a mistake, `madi shorten bug.gibo` leaves only the steps that it takes. See [Trying at random](docs/try.md).

### See every value

`madi show` prints the code that ran with what each variable was, for a whole program or for one click of a recording:

```console
$ madi show shop.gibo 2
4  on('coupon') { total -= 5; writeLine('Total: $', total) }  # total = 4 → -1
```

[What each variable was](docs/record-and-replay.md#what-each-variable-was) has more.

### Ask about the past

A session is also a value that you can ask questions:

```
run := Replay.open('shop.gibo')

run.total                      # 3
run.at(2).total                # -1, after the second click
run.without('coupon').total    # 8, if nobody had used the coupon
```

[Record and replay](docs/record-and-replay.md) has the rest, such as [web requests](docs/record-and-replay.md#web-requests), which a replay answers from the recording without sending anything. The [examples](examples/README.md) come with recordings to play with.

## What the language is like

Variables don't need types, but you can declare them where they help. Functions are blocks, and `+=` adds another case to one:

```
Tea := type { name : String; price : Number; note : String? }

teas := [
    Tea { name = 'Green'; price = 4 }
    Tea { name = 'Chai'; price = 5.5; note = 'with milk' }
]

label := { t : Tea -> String | "{t.name}: ${t.price}" }
teas.each { t | writeLine(label(t)) }            # Green: $4
                                                 # Chai: $5.5

discount := { price : Number | price }
discount += { price : Number, percent : Number | price * (100 - percent) / 100 }
discount(4, 25)                                  # 3.0
```

Some more of what's in it:

- **Mistakes found early.** [`madi check`](docs/check.md) reads a program without running it, and says things like `Unknown word totl. Did you mean total?` With [`madi --strict`](docs/check.md#only-running-whats-clear), a program only runs if it's clear what everything is.
- **Sealed worlds.** Code can [run with only the words you give it](docs/scopes.md#sealed-worlds), so it can't open a file unless you let it. Recorded programs run like this.
- **Files that say what they use.** One that starts with [`needs(Web)`](docs/language.md#what-a-file-may-use) can use the web, but no files. A test can hand it a pretend `Web`.
- **Your [editor](docs/editors.md) knows it.** VS Code shows mistakes while you type, knows what comes after a dot, renames, shows the values of your last recording behind the code, and replays with a key. TextMate and others can do a part of that.
- **[Websites](docs/websites.md).** Say what to do for each address, and `madi run` serves it. Requests are steps like clicks, so rules, `madi replay` and `madi try` work for them too. What they should keep goes into a [database](docs/library.md#database) in a file.
- **HTML and CSS that are checked.** A [list inside of a paragraph](docs/html.md) or a [misspelled property](docs/css.md) is an error.
- **Small languages.** You can [make your own](docs/languages.md), with its own words, rules and errors.
- **A [playground](https://hyoolim.github.io/madi/)** that [runs in the browser](docs/playground.md). What you did plays again with every change to the code.
- **An experiment with [one app for the web, the Mac, iPhone and Android](ui/README.md)**, where each of them shows it with its own controls. On a Mac, `madi run ui/meals.madi` opens it in a window.

## Try it

There are no downloads yet, so you build it yourself, on Linux or macOS. You need a C compiler, CMake and Ninja. Nothing else has to be installed. Only web requests use the libcurl of your computer, which is almost always there.

```sh
git clone https://github.com/hyoolim/madi.git
cd madi
make PRESET=release
sudo cmake --install build/release    # puts madi into /usr/local
```

To try it without installing, use `build/release/madi -l stdlib` instead of `madi`.

Then start with [Getting started](docs/getting-started.md), read [why Madi exists](docs/why.md), or see [all of the documentation](docs/README.md).

## Where it stands

- **It will change.** Programs you write today may need changes later. Old recordings still open, since Madi updates them.
- **It's an interpreter**, written in C. There's no compiler.
- **It's small.** There's no package manager.
- **Sealed worlds haven't been reviewed by security experts**, so don't rely on them alone for code from strangers.

[Known limits](docs/limits.md) lists what's missing or surprising. If you find something else, please [open an issue](https://github.com/hyoolim/madi/issues).

## License

[MIT](LICENSE). A few parts come from others, and [their notices](THIRD-PARTY-NOTICES.md) are in a file of their own.
