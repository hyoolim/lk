# Known limits

Link is in early development and changes often. This is what's missing or surprising as of December 2026. Each item was checked by running it.

## Bugs

- **`Pipe.readAll` returns `Nil`.** Closing the pipe after that crashes Link. Read lines with `readUntil` instead.
- **Reading or writing a file that isn't open** stops Link itself, and `rescue` can't catch it.
- **A signature that Link can't read**, such as a default argument in `{ a = 1 | ... }`, stops Link the same way.

## Language

- **A misspelled name is only an error when that line runs.** Fields of arguments with a declared type are checked earlier, when the program gets to the function. [`lk check`](check.md) finds most mistakes without running.
- **`if(...)` and `while(...)` don't report a condition that isn't `True` or `False` as clearly as `?` does.**
- **`!` in front of a value needs something after it.** `x := !y` fails. Use `y.not?`.
- **`&&` and `||` always work out both sides.**
- **Setting an inherited slot fails, but `+=` changes it for everyone.** Set values in `init!`, see [Objects](language.md#objects).
- **A multi-line comment can't be the first thing in a file**, since a first line with `#` is skipped.
- **The result of a call can't be called right away.** Instead of `f(1)(2)`, write `g := f(1)` and `g(2)`.
- **`break` only works in `loop`.**
- There are no default arguments, no `super`, no `finally`, no declared return types, and no way to write a map.
- Syntax errors only show up when the program gets to them, and a `}` too many ends the program without an error. [`lk check`](check.md) reports both.

## Comparing

- `<`, `>` and `<=>` with another kind of value are an error, so a list with both numbers and strings can't be sorted. `==` is `False` then.
- A character isn't equal to a string with that character: `0ca == 'a'` is `False`.

## Text

- **A character is one byte.** `'Zé'.size` is 3, and a position can fall in the middle of a letter. Upper and lower case only work for a to z. Printing, joining and comparing whole strings is fine.
- `++` doesn't turn numbers into text. Use `format` or `join`.

## Library

- **Unfinished methods:** `Vector` can't be filled.
- JSON is read and written all at once, always on one line, with the names of a map in alphabetical order.
- Web requests can't be stopped, send files, or keep a connection open. There's no web server. A reply can have up to 32 MB, and is there all at once.
- Records can't be the key of a map, or in a `Set`.
- Times don't know time zones, and dates are only read and written like `2026-12-31`.
- A recorded program can't read files.
- Ranges of characters don't work, since characters have no `succ`.
- `VirtualMachine.system2` returns only the first line.
- `make stdlib`, which builds the MySQL module, only has settings for macOS.
- `stdlib/docgen.lk` doesn't run anymore.
- `lk check` takes 5 to 8 seconds for files with more than a thousand lines.

## Speed

- The interpreter walks through the code directly. There's no compiler.
- Everything runs in one thread. `VirtualMachine.fork` starts another process.

## Safety

- A sealed world limits what code can reach, not how long it runs or how much memory it takes.
- A recording has everything a server replied. Only the secrets that `lk record` was told about, and those in a type for `expects`, are taken out.
- Link hasn't been reviewed by security experts, so don't rely on sealed worlds alone for code from strangers.
