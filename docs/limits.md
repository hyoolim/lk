# Known limits

Madi is in early development and changes often. This is what's missing or surprising as of December 2026. Each item was checked by running it.

## Language

- **A misspelled name is only an error when that line runs.** Fields of arguments with a declared type are checked earlier, when the program gets to the function. [`madi check`](check.md) finds most mistakes without running.
- **`if(...)` and `while(...)` don't report a condition that isn't `True` or `False` as clearly as `?` does.**
- **`else` has to follow the `}` on the same line.** On a line of its own it's `Unknown word else`, since a new line starts a new call. That goes for all [words between blocks](language.md#words-between-blocks).
- **Changing an inherited list changes it for everyone, and so does adding a case to an inherited function with `+=`.** Set values in `init!`, see [Objects](language.md#objects).
- **A multi-line comment can't be the first thing in a file**, since a first line with `#` is skipped.
- **`count(3)` runs `count` before it fails, if that takes no arguments.** The 3 could be for an item of what it gives.
- **`break` only works in `loop`.**
- **Only sleeping, web requests, `Connection`, `Command` and `accept` of a `Socket` let calls that were started with `~` take turns.** Reading a file, a line, a `Pipe` or from a socket holds up all of them.
- **`total = total + load(x)` can undo what another call did to `total` while `load` waited.** `+=` raises an error then.
- **Waiting for two records that are being made at the same time can fail**, if the values of both have to wait. The error says to put the value in a variable first.
- There are no default arguments, no `super`, no `finally`, and no way to write a map. Only arguments can take a list apart, so there's no `[a, b] := list`.
- Syntax errors only show up when the program gets to them. [`madi check`](check.md) reports them all before that.

## Comparing

- `<`, `>` and `<=>` with another kind of value are an error, so a list with both numbers and strings can't be sorted. `==` is `False` then.
- A character isn't equal to a string with that character: `0ca == 'a'` is `False`.

## Text

- **Something that looks like one letter can be several characters.** A character is a code point of Unicode, so `'마디'.size` is 2, but the family in `'👨‍👩‍👧'` has a size of 5. The same text can also be written in two ways that aren't equal: 마 is one character, or two when ㅁ and ㅏ are kept apart, as in the names of some files from a Mac.
- `letter?` only knows a to z. Upper and lower case work for all letters, but not as Turkish has them for i.
- **Jumping around in a long text with other letters takes longer.** Going through it from either end is fast.
- `++` doesn't turn numbers into text. Use `"{name}: {sum}"`, `format` or `join`.
- A value in a text can't have a format like `{sum: 2}`. Use `{sum.toString(0, 2)}`.

## Library

- **Unfinished methods:** `Vector` can't be filled.
- JSON is read and written all at once, with the names of a map in alphabetical order.
- CSV is read and written all at once too. 100,000 rows with five cells take about 6 seconds with a type, and less than one with `CSV.rows`.
- Web requests can't send files, or keep a connection open. A reply can have up to 32 MB, and is there all at once.
- [Websites](websites.md#whats-missing) don't limit how often someone tries to log in, and have no HTTPS of their own.
- A [`Decimal`](library.md#decimal) has at most 18 digits. What needs more is an error.
- Records can't be the key of a map, or in a `Set`.
- The names of months and days are only there in English. Time zones are those of the version of Madi, since a recording has to replay the same everywhere. A country that changes its clocks needs a new version.
- A recorded program can't read files.
- Ranges of characters don't work, since characters have no `succ`.
- A [database](library.md#database) gives all the rows it finds at once. A recording of a program with one has everything that was in it at the start, and can't be made with `--last`.
- `madi check` takes about 2 seconds for a file with a thousand lines, and less for a thousand lines in smaller files.

## What madi compare leaves out

- For [many recordings](record-and-replay.md#many-recordings), only the first 100 differences of the variables in a step count.
- A step that the old code refused, or that the new one has no `on` for, is still a step. What people would have done after it isn't known.
- Reasons after "Only when" are about one thing at a time. "More than 5 teas on a Sunday" isn't found.

## What madi show leaves out

- It keeps the first 10,000 statements and calls, and the first 200 times of the same one.
- A value is cut after 160 characters, and a line has at most 20 variables.
- It only looks at the file it's given, and not at modules or a folder.
- A program that calls `VirtualMachine.exit` ends before anything is shown.
- Recordings from the playground need `CSS` and other words that the command line doesn't have.
- Slots of objects are only shown where the object itself is in a variable.

## Speed

- There's no compiler. Code that runs more than once becomes compact steps that the interpreter goes through, and the rest is read directly.
- Everything runs in one thread, also calls that were started with [`~`](language.md#doing-more-than-one-thing-at-once). They only take turns when one waits. `VirtualMachine.fork` starts another process.

## Safety

- A sealed world limits what code can reach, not how long it runs or how much memory it takes.
- A recording has everything a server replied. Only the secrets that `madi record` was told about, and those in a type for `expects`, are taken out.
- Madi hasn't been reviewed by security experts, so don't rely on sealed worlds alone for code from strangers.
