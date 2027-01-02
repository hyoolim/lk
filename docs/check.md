# Finding mistakes without running

`madi check` reads a program and says what's wrong with it, without running it. Only [conditions](#conditions) are tried:

```sh
madi check shop.madi             # one program, or more of them
```

```
# shop.madi
total := 0
price := { n : Number | n * 2 }

on('tea') { totl += price(3) }
on('luck') { total > 100 ? { print('Won ', price('much')) } }
```

```
shop.madi:5: Unknown word totl. Did you mean total?
shop.madi:6: n in price must be a Number, not 'much'
```

- [What it finds](#what-it-finds)
- [When there are no rules](#when-there-are-no-rules)
- [What it can't know](#what-it-cant-know)
- [Only running what's clear](#only-running-whats-clear)
- [Words from somewhere else](#words-from-somewhere-else)
- [In an editor](#in-an-editor)
- [From Madi](#from-madi)

It ends with exit status 1 if there are mistakes, and 0 if there are none, so it can be used in a test. It also takes a [recording](record-and-replay.md), and checks the code in it.

## What it finds

It reports what surely breaks when the program gets there, which may only be much later, or what goes against a type that you wrote. Only names without a `?` or `!` run fine as they are.

| | For example |
| --- | --- |
| Names | A misspelled variable or method, one that's used before it's defined, setting something that isn't there, or defining a name twice, also [in a block](language.md#names). One with a capital letter can't be made again anywhere in the file, or if Madi has it |
| Values that come later | A variable such as `a : Integer` that's read [before it has one](types.md#variables). It follows lines that run one after another, and not blocks |
| Syntax | Brackets that aren't closed, with the line where they were opened, and mistakes in the [values of a text](language.md#values-in-text) |
| Lines | One that [does nothing](language.md#lines-that-do-nothing), such as `open? == True` where `open? = True` was meant, or one that starts with an operator. Also a call that only gives something new, such as `names.sort` where `names.sort!` was meant |
| `==` | Two values that can [never be equal](#values-that-are-never-equal), such as an `Integer` and a `String` |
| `=` | One that's a whole condition, as in `if(open? = True) { ... }`, where `==` was meant. `while(!(line = read_line).nil?) { ... }` is fine |
| Dots | One with a space before it that looks as if it's for more than it is, as in `1 + 2 .to_string` |
| Names with `?` | A value that's [neither `True` nor `False`](types.md#names-with-), or a function that gives something else |
| Names without `?` | A variable, an argument or a function that's [always `True` or `False`](types.md#names-with-) |
| Names without `!` | A method that surely changes its own object, as in `.rename := { n \| .name = n }`. It works, but its name should be `rename!` |
| Results | A function that gives something else than the [type after its `->`](types.md#results) |
| Arguments | Too many or too few, a value that doesn't fit a declared type, or a wrong [word between blocks](language.md#words-between-blocks). Also a list with too few or too many items for `{ [name, sum] \| ... }` |
| Calls | A value that a function [without types](#functions-without-types) can't work with |
| `Nil` | A value [declared with `?`](#values-that-can-be-nil) that's used as if it can't be `Nil`, and anything that surely is `Nil` |
| Files | One of a module that uses something [without asking for it](language.md#what-a-file-may-use), or asks for more than it uses. Also a module that isn't there, a private name or folder of another one, modules that use each other in a circle, and [names of files](language.md#names-of-files) with capitals or dashes |
| Records | A missing or misspelled field, also in `on(Order) { o | ... }`, or a value that doesn't fit |
| Types | Values that don't fit `one_of`, `List(...)` or a range such as `Integer.from(1, 65535)`, and a condition or a side of `&&` or `\|\|` that isn't `True` or `False` |
| Conditions | Values that are written out and don't fit [`where` or `always`](#conditions) |
| Cases | A `+=` for the same arguments as [a case that's there](language.md#cases) |
| Forgotten cases | A value that can be one of several types or values, given to a function that doesn't have a case for all of them. See below |
| [HTML](html.md) | Elements in the wrong place, misspelled elements and attributes, and wrong or missing values |
| [CSS](css.md) | Misspelled properties and names, and values that don't fit, such as `width = 12` |
| [Small languages](languages.md) | Words and settings that don't exist, are in the wrong place, are missing or don't fit. The rules come from the definition in the program |

It follows values through variables, functions and conditions as far as they're certain. It knows what most methods of the library give. It also knows the methods of your types, and [types that functions make](types.md#types-made-by-functions), such as `Stack(Integer)`. A declared type tells it more, and so does one for what a function gives:

```
Bee := type { x : Number; y : Number }
show := { b : Bee | print(b.yy) }         # Found, since b is a Bee
show := { b | print(b.yy) }               # Found if a call gives it a Bee, or if nothing at all has the name yy
size := { list -> Integer | list.size }
size([1]) ++ ' items'                     # Found, since that's no text
```

### Values that are never equal

Whether two values are equal is always the same if they're of different types, except for an `Integer` and a `Float`. That's usually a text that should be a number, or the other way around:

```
count : Integer = 3
if(count == '3') { print('three') }       # Found, since it's always False
if(count == 3.0) { print('three') }       # Fine
```

It only says so for types that are certain, and not for a value that could be `Nil` or for a type with its own `==`.

### What's in a list or map

What's in a list or map that a program fills is known too, from everything that puts something there. So it's found when what comes out is used the wrong way:

```
Item := type { name : String; price : Integer }
stock := Map.new
stock.set!('tea', Item { name = 'Tea'; price = 5 })
stock.at('tea').prise                        # Item has no prise. Did you mean price?
stock.each { key, item | item.name + 1 }     # Joining text takes ++, not +
stock.values.map { i | i.price } .max.upper  # Integer has no upper
```

- If different kinds of things get in there, nothing is reported.
- The keys of a map are known in the same way, and so are the characters and parts of a text, as in `'a,b'.split(',')`.
- It follows lists that a function makes and gives back, arguments with the type `List` or `Map`, and the variables of other files, as in `shop.stock`.
- Nothing is reported if the list goes where it can't be followed: into another variable or list, or into a function that isn't known. A type such as `List(Item)` helps there.
- It goes for the lists and maps of variables. For the fields of a type, `items : List(Item)` says it.

### Functions without types

If an argument has no type, each call says what it is. So `madi check` follows the calls into the function:

```
area := { w, h | w * h }
area(3, 2)
area('a', 2)      # area breaks with 'a' and 2. On line 1, * is for numbers, not a String
```

The mistake is reported for the call, since the others are fine. It also knows what the call gives, so `'Size: ' ++ area(3, 2)` is found too.

This only covers what surely runs:

- A condition on what an argument is, such as `n.nil?` or `n.is?(String)`, picks a side. With any other condition, neither side is followed.
- It stops where the function may have ended, such as after a `return` in a block or a call that can throw an error, and doesn't go on with an argument once something may have changed it.
- Blocks aren't followed, as in `list.each { v | v * w }`, since they may never run.
- An argument without a type that gets a function can only be called. If its name is used alone anywhere in there, that's reported, with [what to write instead](types.md#arguments-without-a-type).
- Neither are calls that more than one case may fit, and more than 5 calls inside each other.

### Values that can be Nil

A type that ends with `?` says that there may be nothing. Then the program has to look before it uses the value, even if today there always is one:

```
Item := type { name : String; note : String? }
show := { i : Item | i.note.size }                          # i.note can be Nil, which has no size
label := { i : Item -> String | i.note }                    # label must give a String, but i.note can be Nil

show := { i : Item | (i.note ?? '').size }                  # These are all fine
show := { i : Item | i.note.nil? ? 0 ! { i.note.size } }
show := { i : Item | if(i.note.nil?) { return(0) }; i.note.size }
```

- It goes for variables, arguments, fields and slots with such a type, and for what a function gives after `-> String?`. If there's always a value, leave out the `?`.
- Any condition with the value in it counts as looking, also in a function of your own such as `blank?(i.note)`. So does giving it a new value.
- Only the first use is reported, since the ones after it are never reached with `Nil`.
- What the library may give, such as `list.at(0)`, isn't reported, since you often know that it's there.

### What a file needs

For a file that uses something without asking, it gives the whole line to put at the top:

```
shop.madi:12: shop.madi uses File without asking for it. Start it with needs(Web, File)
```

That's for files with a `needs` line, and for the ones of modules.

Using a library loads it, so some write its name on a line of its own at the top. That looks as if it did nothing, so it suggests a `needs` line there too:

```
page.madi:1: HTML on a line of its own only loads it. Start the file with needs(HTML, Mirror) instead
```

### Folders

`madi check shop/` checks all files in the folder together, since they share their names, and then the tests in there. Without a `main.madi` it's a module, so each file has to ask for what it uses. Checking a program also checks the modules that it uses. With a single file of a module, it says so if what's missing is in another file.

### Forgotten cases

If something is declared with [`one_of`](types.md#choices-with-one_of), a function that gets it needs a case for each of the choices:

```madi
Browsing := type { items : Integer }
Paying := type { total : Number }
Stage := one_of(Browsing, Paying)

show := { b : Browsing | print(b.items, ' items') }
view := { s : Stage | show(s) }      # show has no case for Paying, which s can be
```

This looks at calls with an argument, variable or field that has such a type. A function that nobody calls like that can handle only some of the choices. Nothing is reported if:

- one of the cases takes anything, or all of the choices.
- the code around the call looks at the value, as in `s.is?(Browsing) ? { show(s) }`, or sets it.
- the choices aren't written in the program, as in `one_of(names)`.

### Conditions

A condition from [`where`](types.md#any-condition-with-where) or [`always`](types.md#rules-between-fields) runs for values that are written in the program:

```madi
Username := String.where('3 to 20 letters') { s | s.size.between?(3, 20) }
name : Username = 'jo'     # Error: name must be a String with 3 to 20 letters, not 'jo'
```

That's the only code of a program that `madi check` runs. It can't reach files or the web, and stops if it takes too long. Nothing is reported if the condition:

- uses a function of the program, or a variable that changes.
- depends on the time or on chance.
- has an error or takes too long.

## When there are no rules

Many mistakes only show in what a program does, and `madi check` can't know what's right there. So if it finds nothing else, it may suggest [rules](record-and-replay.md#rules-that-always-hold), which [`madi try`](try.md) can then break:

```madi stock.madi
stock := 3
on('buy') { stock -= 1; print(stock, ' left') }
```

```console
$ madi check stock.madi
No mistakes found in 1 file
stock.madi has no rules yet. Say what must always hold, such as never('stock below 0') { stock < 0 }. Then madi try looks for what breaks it. See madi guide skill Which rules to write
```

It also says so if a program without `on` reads its input in a loop, since commands are easier to check as [actions](record-and-replay.md#actions). Neither is a mistake, so the exit status stays 0. Rules in another file count if you check both together.

## What it can't know

It only reports what surely breaks or goes against a type, so no mistakes found doesn't mean that there are none. These are left for when the program runs:

- Values that come from outside, such as a file, a reply or what someone typed.
- Anything that depends on a value, such as dividing by zero or a position that isn't in a list.
- Names in a block that runs with [other words in front of it](scopes.md). Only a name that's nowhere in the program or the library is reported there.
- Names that a program puts together from text.
- Rules of a language made with `check`, `unique` or `name_of`.
- CSS variables that are used but were never made, and a property that undoes an earlier one.

A program that makes a mistake on purpose, to catch it, gets it reported too.

## Only running what's clear

`madi check` only reports what it's sure about. `madi --strict` turns that around: it checks the program and every file that it uses, and only runs it if it knows what everything is. What a program gets from the library counts too.

```madi sizes.madi
double := { n | n * 2 }
settings := JSON.read('\{"size": 3}')
print(double(settings.at('size')))
```

```console
$ madi --strict sizes.madi 2>&1
sizes.madi:1: n in double has no type
sizes.madi:2: read of JSON doesn't say what it gives. Put that into a variable with a type, as in x : Integer = ...
sizes.madi didn't start, with 2 things that aren't clear
```

Each line is a reason, which can be why many other lines aren't clear. With a few types it runs:

```madi sizes.madi
double := { n : Integer | n * 2 }
settings : Map(String, Integer) = JSON.read('\{"size": 3}')
print(double(settings.at('size') ?? 1))
```

```console
$ madi --strict sizes.madi
6
```

It also doesn't run a program with a method that [changes its own object](types.md#methods-that-change-their-object) and has no `!` at the end of its name, even if it only does so by way of another method or function.

This makes things clear:

| Not clear | What to write |
|---|---|
| An argument | `n : Integer` |
| What's in a list or map | `names : List(String) = []`, or `List(...)` and `Map(...)` in a field or argument |
| A key of a map | `prices.each { name : String, price \| ... }` |
| What comes from outside, such as from `JSON.read` | `size : Integer = ...`, which is an error there if it's something else |
| A value that can be one of several kinds | `if(v.is?(Integer)) { ... }` |
| A function that gives different kinds of things | `-> Integer` |
| What's in a variable with a function | The types of its arguments, where the function is written |
| A method that only types made from it have | The type itself needs one too, which can just `throw` |

Some things are still only checked while it runs: conditions of types such as `Integer.from(1, 9)`, positions in lists, dividing by zero, and what comes from outside. Those are errors with a line, as always. So is `Nil` for now. `madi --strict` lets it through, and `madi check --strict` lists where it could be, without running the program:

```madi first.madi
names := ['mint', 'chai']
print(names.find { n | n.starts_with?('c') }.upper)
```

```console
$ madi check --strict first.madi
This could still be Nil when it runs, which madi --strict lets through for now:
    first.madi:2: find(...) could be Nil
Everything else is clear, so madi --strict runs it
No mistakes found in 1 file
```

**What was checked also stays that way.** Once the program is loaded, its functions and types are frozen. Variables, lists and records change as always, but a function can't get another one, and no type can get another method:

```madi greet.madi
greet := { name : String | print('Hello ', name) }
on('formal') { greet = { name : String | print('Good day ', name) } }
```

```console
$ madi --strict greet.madi 2>&1
greet.madi:2: greet can't change once the program is loaded. If it has to, define it with a type, as in greet : Function = ...
greet.madi didn't start, with 1 mistake
```

- A variable with a type, such as `greet : Function = { ... }`, can still get another function. Use that for what's meant to change, such as what to do next.
- What's outside of functions runs while the program loads, so more cases with `+=` and `extend` are fine there.
- A function or type that's made in a call belongs to that call, and isn't frozen.
- If the file changes while the program runs, it goes on with the old code. Without `--strict`, `madi run` [takes the new one](record-and-replay.md#changing-the-code-while-it-runs).

Arguments and options go after the name of the program. Options of `madi run` work with `madi --strict run --web example.com shop.madi`. The first start takes as long as `madi check`, such as 15 seconds for a program with 13,000 lines. After that, it starts right away until something changes: a file of the program, a file or folder that it uses, the library, or Madi itself. Madi compares what's in them, and not their dates. It remembers this in `~/.cache/madi/strict`, or in `madi/strict` in the folder that `XDG_CACHE_HOME` names, and it's fine to delete that.

A program that didn't pass is always checked again, so it says what's wrong each time.

`madi check --strict` saves a check that passed in the same place. So in a container, the check can run while it's built:

```
COPY . /app
WORKDIR /app
ENV XDG_CACHE_HOME=/var/cache
RUN madi check --strict shop.madi
CMD ["madi", "--strict", "shop.madi"]
```

The program then starts right away, and the container can't be built if the check doesn't pass. `XDG_CACHE_HOME` is for when another user runs the program than the one who built it, since each has a home folder of their own. It has to be set before the check. What's saved only counts for the same version of Madi, in the same folder.

## Words from somewhere else

A program with `on` or `every` is checked as a [recorded program](record-and-replay.md#words-in-a-recorded-program), which only has the words in that list.

`--with` names a file whose names the program can use too. `--words` names a file with a language for the [playground](playground.md). Mistakes in those files aren't reported, but they are in modules that the program uses. So this checks the expense tracker:

```sh
madi check --words playground/languages/app.madi playground/examples/expenses.madi
```

It follows what the program does with the words and with what they give, such as the `name.text` of an `input('name', '')`. For that, the file with the language has to give the program its words with `App._words.keys.each { name | here.define(name, ...) }`, as `ui/languages/app.madi` does. If it defines other names with `Mirror` too, any name could be one of those, so a wrong one isn't always reported.

The playground and the expense tracker show the same mistakes as [warnings](playground.md#warnings-while-you-edit) while you edit.

## In an editor

[VS Code and TextMate](editors.md) show the mistakes at their lines.

## From Madi

`Check.find_mistakes(path, text)` does the same with a text, and gives a list. Each mistake has a `file`, a `line` and a `text`:

```madi
found := Check.find_mistakes('shop.madi', "total := 5\nprint(totl)")
found.size          # => 1
found.at(0).line    # => 2
found.at(0).text    # => 'Unknown word totl. Did you mean total?'
```

`Madi.Code` is what a program looks like after it's read. `Madi.read(text)` gives a list with that, the line where reading stopped, and what was wrong there or `Nil`.
