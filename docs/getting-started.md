# Getting started

## Build

You need a C compiler, CMake and Ninja. Link builds on Linux and macOS. For web requests it also needs the development files of libcurl, which come with macOS. On Ubuntu that's `libcurl4-openssl-dev`.

```sh
make                         # builds build/debug/lk
make PRESET=release build    # builds build/release/lk, which is faster
make test                    # runs the tests
make build test PRESET=asan  # runs the tests with memory checks
make install                 # installs the debug build, usually into /usr/local
```

An installed `lk` finds its standard library in `/usr/local/lib/lk`. When running from the repository, point to it with `-l stdlib`.

## Run a program

Save this as `hello.lk`:

```link
name := 'world'
writeLine('Hello, ', name)
```

```sh
build/debug/lk -l stdlib hello.lk
```

```text
Hello, world
```

The command line is:

```
lk [-l folder]... program.lk [arguments...]
lk [-l folder]... record program.lk
lk [-l folder]... replay recording.gibo [program.lk]
lk [-l folder]... guide [topic [section]]
```

| Part | Meaning |
| --- | --- |
| `-l folder` | Adds a folder to look for libraries in. The first one with an `Init.lk` provides the standard library |
| `arguments` | What comes after the program, as a list of strings in `args` |
| `record`, `replay`, `try` | See [Trying at random](try.md) and [Record and replay](record-and-replay.md). To run a file with one of these names, use `./record` |

`lk guide` prints this documentation, for the version that's installed. `lk guide library Map` is one section, and `lk guide sort_by` finds a word.

There's no interactive prompt yet. An error that nothing rescues stops the program with exit status 1, and prints the file, the line and the message.

## Write programs with AI

AI models haven't seen Link before. It's called Madi now, and so is the skill. [`skills/madi/SKILL.md`](../skills/madi/SKILL.md) teaches them what they need, and is a skill for Claude Code and other tools that read those. To use it in all of your projects:

```sh
mkdir -p ~/.claude/skills
cp -r skills/madi ~/.claude/skills/
```

With other tools, tell the model to run `lk guide skill` first, which prints the same.

## A short tour

Names are made with `:=` and changed with `=`:

```link
count := 1
count += 2
count                  # => 3
```

A function is a block with arguments in front of `|`. The last value is what it returns:

```link
double := { n | n * 2 }
double(21)             # => 42
```

`+=` adds another case to a function. The most specific case that fits is called:

```link
describe := { n : Number | 'a number' }
describe += { s : String | 'some text' }
describe += { n : 0 | 'nothing' }

describe(5)            # => 'a number'
describe('hi')         # => 'some text'
describe(0)            # => 'nothing'
```

Conditions are `?` for then and `!` for else:

```link
count > 2 ? 'many' ! 'few'     # => 'many'
```

For blocks, `if` and `else` are easier to read:

```link
if(count > 2) { writeLine('many') } else { writeLine('few') }
```

Lists have the methods you'd expect, and blocks go after the arguments:

```link
[1, 2, 3].map { n | n * n }                  # => [1, 4, 9]
[3, 1, 2].sort { a, b | b <=> a }            # => [3, 2, 1]
```

`type` declares a record with checked fields:

```link
Player := type { x : Number, y : Number = 160 }
bee := Player { x = 0 }
bee.y += 5
bee.y                  # => 165
bee.yy                 # Error: Player has no yy. Did you mean y?
```

What makes Link different is that scopes are objects too. A function can return its own, and its variables stay alive:

```link
counter := { n | up := { n += 1 }; SCOPE }
c := counter(5)
c.up
c.n                    # => 6
```

[Language](language.md) goes through the basics in order, and [Scopes](scopes.md) shows what you can do with the last part. `extra/` in the repository has more programs to read, such as a table, a calendar and CSV output.
