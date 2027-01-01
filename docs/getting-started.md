# Getting started

## Without installing anything

The [playground](https://hyoolim.github.io/madi/) runs in your browser.

For the whole of Madi with a terminal and VS Code, [open it in GitHub Codespaces](https://codespaces.new/hyoolim/madi?quickstart=1). That's a computer in the cloud, which you use in your browser. It needs a GitHub account and counts toward its free hours, and takes a few minutes to start the first time. It opens with a [short tour](../tour/README.md), where you find a mistake in a recording and fix it.

The same works on your own computer with Docker and the [Dev Containers](https://code.visualstudio.com/docs/devcontainers/containers) extension of VS Code: open a clone of the repository, choose **Dev Containers: Reopen in Container**, and open `tour/README.md`.

## Build

You need a C compiler, CMake and Ninja. Madi builds on Linux and macOS. Nothing else has to be installed. Only web requests use libcurl, which comes with macOS and nearly every Linux. If it's missing on Ubuntu, `sudo apt install libcurl4` adds it.

```sh
make                         # builds build/debug/madi
make PRESET=release build    # builds build/release/madi, which is faster
make test                    # runs the tests
make build test PRESET=asan  # runs the tests with memory checks
make install                 # installs the debug build, usually into /usr/local
```

An installed `madi` finds its standard library in `/usr/local/lib/madi`. When running from the repository, point to it with `-l stdlib`.

## Run a program

Save this as `hello.madi`:

```madi
name := 'world'
writeLine('Hello, ', name)
```

```sh
build/debug/madi -l stdlib hello.madi
```

```text
Hello, world
```

The command line is:

```
madi [-l folder]... program.madi [arguments...]
madi [-l folder]... folder [arguments...]
madi [-l folder]... run program.madi [arguments...]
madi [-l folder]... record program.madi
madi [-l folder]... replay recording.gibo [program.madi]
madi [-l folder]... shorten recording.gibo [program.madi]
madi [-l folder]... compare recording.gibo... [program or module]
madi [-l folder]... guide [topic [section]]
```

| Part | Meaning |
| --- | --- |
| `-l folder` | Adds a folder to look for libraries in. The first one with an `init.madi` provides the standard library |
| `folder` | Runs all files in it as one program, see [Folders as programs](language.md#folders-as-programs) |
| `arguments` | What comes after the program, as a list of strings in `args`. For options such as `--limit 5`, see [Arguments](library.md#arguments) |
| `run`, `record`, `replay`, `compare`, `try`, `shorten` | See [Trying at random](try.md) and [Record and replay](record-and-replay.md). To run a file with one of these names, use `./record` |

Each command except `guide` and `show` says what it takes with `--help`, as in `madi try --help`.

`madi --help` lists the commands. `madi guide` prints this documentation, for the version that's installed. `madi guide library Map` is one section, and `madi guide sort_by` finds a word.

There's no interactive prompt yet. An error that nothing rescues stops the program with exit status 1, and prints the file, the line and the message.

## Set up your editor

There's an extension for VS Code and a bundle for TextMate, with colors, snippets, formatting, and mistakes at their line. VS Code also completes and renames. See [Editors](editors.md).

## Write programs with AI

AI models haven't seen Madi before. [`skills/madi/SKILL.md`](../skills/madi/SKILL.md) teaches them what they need, and is a skill for Claude Code and other tools that read those. To use it in all of your projects:

```sh
mkdir -p ~/.claude/skills
cp -r skills/madi ~/.claude/skills/
```

With other tools, tell the model to run `madi guide skill` first, which prints the same.

## A short tour

Names are made with `:=` and changed with `=`:

```madi
count := 1
count += 2
count                  # => 3
```

A function is a block with arguments in front of `|`. The last value is what it returns:

```madi
double := { n | n * 2 }
double(21)             # => 42
```

`+=` adds another case to a function. The most specific case that fits is called:

```madi
describe := { n : Number | 'a number' }
describe += { s : String | 'some text' }
describe += { n : 0 | 'nothing' }

describe(5)            # => 'a number'
describe('hi')         # => 'some text'
describe(0)            # => 'nothing'
```

Conditions are `?` for then and `!` for else:

```madi
count > 2 ? 'many' ! 'few'     # => 'many'
```

For blocks, `if` and `else` are easier to read:

```madi
if(count > 2) { writeLine('many') } else { writeLine('few') }
```

Lists have the methods you'd expect, and blocks go after the arguments:

```madi
[1, 2, 3].map { n | n * n }                  # => [1, 4, 9]
[3, 1, 2].sort { a, b | b <=> a }            # => [3, 2, 1]
```

`type` declares a record with checked fields:

```madi
Player := type { x : Number, y : Number = 160 }
bee := Player { x = 0 }
bee.y += 5
bee.y                  # => 165
bee.yy                 # Error: Player has no yy. Did you mean y?
```

What makes Madi different is that scopes are objects too. A function can return its own, and its variables stay alive:

```madi
counter := { n | up := { n += 1 }; SCOPE }
c := counter(5)
c.up
c.n                    # => 6
```

[Language](language.md) goes through the basics in order, and [Scopes](scopes.md) shows what you can do with the last part. `extra/` in the repository has more programs to read, such as a table and a calendar.
