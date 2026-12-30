# Link Programming Language

Link (`.lk`) is a systems language currently in early development. It is dynamically typed and prototype-based today, with class-based OOP and static typing planned. The current implementation is a tree-walking interpreter written in C, with a compiler as the next milestone.

## Building

Requires CMake and Ninja. Web requests also need the development files of libcurl.

```sh
make        # configure + build
make test   # run tests
make build test PRESET=asan # run tests with memory checks
make stdlib # build standard library modules
```

The binary is at `build/debug/lk`.

## Documentation

[`docs/`](docs/README.md) covers the language, types, scopes, the standard library, record and replay, the playground and extensions. It also lists [known limits](docs/limits.md). What follows is a shorter overview.

## Usage

```sh
build/debug/lk -l stdlib script.lk
```

## Syntax

### Variables

`:=` defines and assigns. `=` reassigns.

```
x := 10
x = 20
```

This holds for functions too. `=` replaces every case, while `+=` adds one:

```
area := { side | side * side }
area += { w, h | w * h }      # two cases
area = { r | r * r * 3.14 }   # one case
```

`+=`, `-=`, `*=`, `/=`, `//=` and `%=` give the variable a new number, leaving other variables alone:

```
a := 1
b := a
b += 5   # b is 6, a is still 1
```

### Numbers

A `Number` is either an `Integer`, exact up to 64 bits, or a `Float`:

```
5         # Integer, also 1_000 and 0xff
5.0       # Float, also 1.5e-7
1 + 0.5   # 1.5, since mixing gives a Float
```

`/` always gives a Float, `//` divides and rounds down, and `%` gives the remainder:

```
7 / 2     # 3.5
6 / 2     # 3.0
7 // 2    # 3
7 % 2     # 1
-7 % 3    # 2, never negative when dividing by a positive number
```

An Integer that doesn't fit in 64 bits is an error, and so is dividing by zero. Positions and counts have to be
Integers, so use `list(list.size // 2)`.

```
2.5.round             # 3, floor and ceil also give an Integer
'42'.toInteger        # 42
'4.2'.toNumber        # 4.2
'abc'.toInteger       # Nil
```

### Values in text

In double quotes, what's between `{` and `}` is code. `\{` is a plain brace, and single quotes have no values in them:

```
name := 'Tea'
"{name}: {2 + 3}"     # 'Tea: 5'
'{name}'              # '{name}'
```

### Method calls

Method calls use `.`:

```
'hello'.uc                         # 'HELLO'
[1, 2].push!(3).size               # 3
```

A leading `.` sends to the implicit receiver (self):

```
Account := Object.with {
    .init! := { .owner : String | }
    .label := { | 'Account of ' ++ .owner }
}
```

`.>` is a dot that applies to everything before it, which saves parentheses:

```
1 + 2 .>toString                   # '3'
[1, 2, 3].map { v | v * 2 } .>last # 6
```

### Blocks

`{ params | body }` for one-liners, `{ params --- body }` for multi-line:

```
double := { x | x * 2 }

add := { x, y ---
    x + y
}
```

A block is a whole function, and a value like any other. What comes after `->` is the type of what it gives:

```
{ x | x * 2 }(4)                    # 8
total := { items : List -> Number | items.sum }
total([1, 2])                       # 3
```

The name of a function calls it, and `@` gets the function itself:

```
hello := { | 'hi' }
hello                               # 'hi'
@hello                              # the function
```

Varargs use `...`:

```
func := { x, rest... --- rest }
func(1, 2, 3)   # [ 2, 3 ]
```

Overloads added with `+=` are picked by the type or value of the arguments, most specific first:

```
factorial := { n : 0 | 1 }
factorial += { n : Number | n * factorial(n - 1) }
factorial(5)   # 120
```

Closures capture their enclosing scope:

```
maker := { x --- { x += 1 } }
c := maker(0)
c   # 1
c   # 2
```

An argument can take a list apart. The list needs as many items as there are names, so that's also a way to pick a case:

```
total := { [] | 0 }
total += { [n, others...] | n + total(others) }
total([1, 2, 3])      # 6
```

### Types

`type` declares which fields something has:

```
Player := type { x : Number, y : Number = 160 }

bee := Player { x = 0 }   # y gets its default
bee.y += 5
bee                       # Player { x = 0, y = 165 }

bee.yy                    # Error: Player has no yy. Did you mean y?
bee.y = 'high'            # Error: y of Player must be a Number, not 'high'
Player { y = 1 }          # Error: Player needs x
```

A value sees what's around the record, so `Player { x = x }` takes the `x` from outside. A default is worked out again for every record.

Two records are equal if they have the same type and equal fields. `with` makes a copy with other values:

```
higher := bee.with { y = 200 }
```

A field or argument can also be `Nil` if there's a `?` after its type, and `one_of` lists what's allowed:

```
Category := one_of('Groceries', 'Fun')
Expense := type { what : String, category : Category, note : String? }
Category.values           # ['Groceries', 'Fun'], such as for a menu
```

Behavior lives in functions that are picked by the types of all their arguments:

```
hit? := { h : Hedge, p : Player | p.y < h.low }
hit? += { f : Flower, p : Player | False }
hit?(5, bee)              # Error: No case of hit? takes these arguments
```

A field that's misspelled in such a function is an error when the program gets to the function, even if that line never runs. This only covers arguments with a declared type.

Operators, printing and reading are methods, which a type can get until the first record is made:

```
Money := type { cents : Integer }
Money.extend {
    .'+' := { other : Money | Money { cents = .cents + other.cents } }
    .'<=>' := { other : Money | .cents <=> other.cents }
    .also(Comparable)     # adds <, > and the others
    .read := { text : String | Money { cents = (Number.read(text) * 100).round } }
}
```

`read` makes a value from text, or raises an error that says what's wrong. `Integer`, `Number`, `String` and `one_of` have one. A declared type reads each of its fields, given a map or a function that returns the text for a name:

```
Integer.read('abc')       # Error: 'abc' is not a whole number
Expense.read { name | boxes.at(name) }
```

The error has the name of the field in `field`.

A variable can have a type too, as in `lift : Number := 8`.

### Scopes

`SCOPE` is the scope that's running. It's an object with variables inside, which stay alive for as long as something refers to it:

```
counter := { n | inc := { n += 1 }; SCOPE }
c := counter(5)
c.inc
c.n        # 6
c.n = 10
```

A name by itself is looked up in the scope, then the ones around it, and last among built-in names. A name after a dot is only looked up in that one scope.

`Mirror` shows and changes how scopes are put together:

```
m := Mirror.of(c)
m.names                        # names of its variables
m.get('inc')                   # the function itself, without calling it
m.parent = other               # look there for names that c doesn't have
Mirror.of(SCOPE).caller.line   # line that called this function
```

`Mirror.in` runs a block as if it was written in another scope. `Mirror.with` puts the names in a scope in front of what the block already sees:

```
style := { body |
    words := { | padding := 16; hue := 28; SCOPE }
    result := words()
    Mirror.with(body, result)
    result
}
roomy := 24
card := style { padding = roomy }
card.padding   # 24
```

Freezing a scope fixes its variables for good. Nothing can define or replace one, even with `+=`, or change the parent. The values themselves can still change, so a list in a frozen scope can still grow:

```
Mirror.of(c).freeze
c.n = 5    # Error: Cannot change n, which is frozen
```

### Sealed worlds

A sealed world runs code that can only use the words it's given:

```
secret := 'host only'

words := { |
    greet := { name | secret ++ ', ' ++ name }
    SCOPE
}
world := Scope.sealed(words(), Core)

Link.parse("greet('you')").in(world)   # 'host only, you'
Link.parse("secret").in(world)         # Error: Unknown word secret
```

`Core` has basics such as `if`, `while`, `raise`, `List` and `True`. Printing, files and anything else on the outside have to be words. Words in the world are copies, so replacing one leaves the original alone.

Built-in types freeze when the first world is made, so add methods to them before that. An object also brings its type, so a program that's given an open `File` can open others.

### Record and replay

`lk record` runs a program and saves every click, and `lk replay` runs it again with the same ones. For now a click is a word you type:

```
# shop.lk
latte := 5
total := 0

on('latte') { total += latte; writeLine('$', total) }
on('luck')  { total -= random(6); writeLine('$', total) }
```

```sh
lk record shop.lk            # writes shop.gibo, or shop-2.gibo if that exists
lk replay shop.gibo          # runs the code in the recording, and checks that it does the same
lk replay shop.gibo shop.lk  # runs your changed code with the recorded clicks
```

A recorded program runs in a sealed world with `Core` and these words:

```
on('name') { ... }   # what to do for a click
now                  # when the click happened, in seconds. It doesn't change during a click
random(6)            # 0 to 5
every(0.05) { ... }  # what to do again and again, here 20 times a second
write, writeLine
```

It can also say what must always be true:

```
always('stock ran out') { stock >= 0 }
```

Link checks that after every step. A replay marks the first old click that breaks it and plays on, and a program that's running refuses the click. See [Rules that always hold](docs/record-and-replay.md#rules-that-always-hold).

A replay stops at a click that the changed code has no `on` for. The recording is plain text, and holds the code and everything you typed.

What `every` does isn't saved, because it follows from the times of the clicks. It catches up just before each click, and at the end.

With `lk record --web api.example.com shop.lk` the program can also use `fetch`. The replies are in the recording, so a replay never contacts a server. See [Web requests](docs/record-and-replay.md#web-requests).

The playground in `playground/` does this in a browser, with buttons you can press and numbers you can drag. `playground/build.sh <folder>` builds it, and needs Emscripten and Python 3. Its examples show how a program can bring its own words, such as `page` or `server`.

The expense tracker in `playground/expenses.html` is an app built the same way, and the same script builds it. The program in `playground/examples/expenses.lk` keeps what the app knows and describes the page. Link stays running between steps, and the recording is also the saved data. It has one more kind of step, for something typed or picked:

```
enter 1798502401 amount=4.35
click 1798502403 save
click 1798502407 delete=1798502403   # calls on('delete') with '1798502403'
```

### Finding mistakes without running

`lk check` reads a program and reports what's certainly wrong, also in code that rarely runs:

```sh
lk check shop.lk             # shop.lk:5: Unknown word totl. Did you mean total?
```

It finds misspelled names, brackets that aren't closed, and values that don't fit a declared type, along with elements in the wrong place, misspelled CSS and wrong settings in a small language. What depends on data still waits until the program runs. See [Finding mistakes](docs/check.md).

`lk format` writes code in one style: the spaces in front of lines and between words and signs. Where lines end is up to you. See [Formatting](docs/format.md).

```sh
lk format shop.lk
```

### Conditionals

`?` and `!` choose between two values, and `if` and `else` between blocks:

```
x > 0 ? 'positive' ! 'non-positive'

if (x > 0) {
    writeLine('positive')
} else if (x == 0) {
    writeLine('zero')
} else {
    writeLine('negative')
}
```

`else` is the name of an argument of `if`. Your own functions can have [words between their blocks](docs/language.md#words-between-blocks) too.

### Operators

```
++      # string/list concatenation
**      # repeat  ('x' ** 3 = 'xxx', [1,2] ** 2 = [1,2,1,2])
$       # to string  ($[1,2,3] = '1 2 3 ')
!       # logical not
&&  ||  # logical and/or
<=>     # comparison (-1, 0, 1)
```

### Objects

Objects are prototype-based. `with` makes an object from another one and fills it in, `new` makes one and calls `init!`, `extend` adds slots, and `also` mixes in another object:

```
Animal := Object.with {
    .init! := { .name : String | }
    .sound := { | '...' }
    .speak := { | .name ++ ' says ' ++ .sound }
}
Dog := Animal.with { .sound := { | 'woof' } }
Dog.new('Rex').speak   # 'Rex says woof'
```

### Lists and Maps

```
list := [1, 2, 3]
list(0)         # 1
list.size       # 3
list.each { v | writeLine(v) }

map := Map.new
map.set!('key', 'value')
map.at('key')   # 'value'
```

### Including files

```
include('path/to/file.lk')
```

## Project layout

```
src/        C source files
include/    C header files
stdlib/     Link standard library (.lk)
tests/      Test suite
docs/       Documentation
playground/ Playground for the browser
examples/   Programs to record and replay
extra/      Extensions and examples
```

## Status

Early development. Expect breaking changes.
