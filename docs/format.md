# Formatting

`madi format` writes programs in one style, so that nobody has to think about it:

```sh
madi format shop.madi             # changes the file, and prints its name if that did something
madi format --check shop.madi     # only prints the names of files that aren't in this style
```

```
if (total>budget){
  writeLine( 'Over by ',total-budget )
}
```

becomes

```
if(total > budget) {
    writeLine('Over by ', total - budget)
}
```

[Editors](editors.md) can do that whenever you save.

There are no settings. The style is new and still being worked out, so it can change.

## What it does

- **In front of a line** it puts 4 spaces for each bracket around it. Brackets that start in the same line count once. When an expression goes on in more lines, those are 4 spaces further to the right.
- **Between words and signs** it puts one space, except inside `(` and `[`, before the `(` of a call, also in `if(x)` and `while(x)`, around `.` and `@`, before `,` and `;`, and after a sign in front of a value, as in `-5`.
- **After a block** it puts a space before a dot, as in `list.map { v | v * 2 } .last`.
- **Long lists of arguments** get a line for each, with `---` after them, see [below](#long-lists-of-arguments).
- **Empty lines** are kept, but only one after another. There are none at the start and end of a block, except before a comment.
- **Comments after code** start at the same place in lines that follow each other. What's in a comment stays.
- Spaces at the end of a line go away, and the file ends with a new line.

## Long lists of arguments

If the arguments of a function take more than 40 characters, each gets its own line. So does the type of the result:

```
book := { a : Account, what : String, amount : Integer -> Entry | a.add!(what, amount) }
```

becomes

```
book := {
    a : Account
    what : String
    amount : Integer
    -> Entry
    ---
    a.add!(what, amount)
}
```

Only the arguments count, not the rest of the line. Shorter ones stay as they are, so you can also write `---` for those. In a text, as in `"{list.map { v | v }}"`, nothing is split.

## What it doesn't do

Except for arguments, it never joins or splits lines, also not very long ones. Where a line ends has a meaning in Madi, and what reads best depends on the code. It also doesn't change words, signs or what's in a text. The only exception is older code, which it writes as it has to be now:

- **Between things:** `{ x = 1, y = 2 }` becomes `{ x = 1; y = 2 }`, and `[1; 2]` becomes `[1, 2]`. A wrong `,` at the end of a line goes away, since the new line is enough.
- **After a type:** `x : Integer := 1` becomes `x : Integer = 1`.
- **Signs that aren't in Madi anymore:** `1 + 2 .>toString` becomes `(1 + 2).toString`, `a || b .>not?` becomes `!(a || b)`, `$x` becomes `x.toString` and `a ~= b` becomes `a.same_object?(b)`.
- **Characters:** `0ca` becomes `'a'`, which is a text with one letter.

So a program means the same after it. `madi format` checks that each time: it reads the result again, and if that has other words and signs, or lines that end somewhere else (except around arguments), it stops with an error and leaves the file alone. Only the line numbers in error messages can change, if arguments were split or empty lines went away.

A file with code that can't be read isn't changed either, and the exit status is 1:

```
shop.madi:5: Cannot find } to close function
```

With `--check`, the exit status is also 1 if a file isn't in this style.

## From Madi

`Format.code(text)` gives the code in this style:

```madi
Format.code('x:=1+2')       # => "x := 1 + 2\n"
```
