# Language

- [Comments and lines](#comments-and-lines)
- [Values](#values)
- [Values in text](#values-in-text)
- [Names](#names)
- [Operators](#operators)
- [Calling methods](#calling-methods)
- [Functions](#functions)
- [Cases](#cases)
- [Conditions](#conditions)
- [Loops](#loops)
- [Errors](#errors)
- [Doing more than one thing at once](#doing-more-than-one-thing-at-once)
- [Objects](#objects)
- [Missing names](#missing-names)
- [Files and libraries](#files-and-libraries)

## Comments and lines

```madi
# A comment goes to the end of the line
a := 1; b := 2      # ; separates expressions on one line
#* A longer comment
   can use many lines *#
a + b               # => 3
```

In `{ }` a `;` goes between things, and in `[ ]` and between arguments a `,` does. A new line does the same as either:

```madi
Tea := type { name : String; price : Number }
chai := Tea { name = 'chai'; price = 5 }
cost := { tea : Tea, count : Integer | sum := tea.price * count; sum + 1 }
cost(chai, 2)       # => 11
week := [
    1
    2
]
week                # => [1, 2]
```

Parentheses around a value, as in `(1 + 2) * 3`, hold only one expression, so `(1, 2)` is an error and a list is `[1, 2]`.

The wrong separator is an error that says which to write. [`madi format`](format.md) changes it in a whole file, such as in older code, where both meant the same.

An expression ends with its line, unless something is still missing, such as after an operator or a comma. A line can't start with an operator or a dot that continues the one before.

### Lines that do nothing

A line that works something out and throws it away is an error, since something was forgotten there. Only the last line of a block can be just a value, which is what the block gives:

```madi
total := { cost | sum := cost; sum + 1; sum }  # Error: Nothing uses this value. Do something with it, or leave it out
last := { x | x == 5; x }                      # Error: This only compares, and nothing uses the answer. To change something, write = and not ==
total := { cost | sum := cost; sum += 1; sum }
total(5)            # => 6
```

That's also what goes wrong when a line goes on with the one before. The sign belongs at the end of a line:

```
total := cost
    + tax           # Error: Nothing is before +. Over more than one line, it goes at the end of a line

total := cost +
    tax
```

Calls and names are always fine, since what they call can do something. So is a `-` or `!` right before its value, such as in a last line `-cost`. `madi check` finds these lines without running them, and also calls that only give something new, such as `names.sort` where `names.sort!` was meant.

If a file starts with `#`, its whole first line is skipped. That allows `#!/usr/bin/env madi`, but it means a file can't start with a `#* ... *#` comment that has many lines.

## Values

| Written | What it is |
| --- | --- |
| `5`, `1_000`, `0xff` | `Integer`, exact up to 64 bits |
| `5.0`, `1.5e-7`, `1e3` | `Float` |
| `'text'`, `"{name}: {sum}"` | `String`. Only double quotes can have [values](#values-in-text) in them. `\n`, `\r` and `\t` have a meaning, and a `\` in front of anything else gives that character |
| `[1, 2, 3]` | `List`. Items can also be on lines of their own, without a `,` |
| `{ x \| x + 1 }` | `Function` |
| `True`, `False`, `Nil` | The two booleans, and no value |

There's no way to write a map, so make one with `Map.new`. See [Standard library](library.md#map).

## Values in text

In double quotes, what's between `{` and `}` is code, and its value goes into the text:

```madi
name := 'Tea'
sum := 4
"{name}: {sum}"                             # => 'Tea: 4'
"{name.upper} costs {sum * 2 + 1}"          # => 'TEA costs 9'
"{[1, 2].map { v | "<{v}>" }.join(", ")}"   # => '<1>, <2>'
```

- Anything can go in, also `Nil`. It looks like what `to_string` gives, so an object can decide that with its own.
- `\{` is a plain brace: `"\{name}"` is `'{name}'`. A `}` on its own is always plain.
- Single quotes have no values in them, so `'{name}'` stays as it is. They're the better choice for JSON, CSS and code.
- Braces with nothing in them are an error, and so are `"{x := 1}"` and a format such as `"{sum: 2}"`. For decimals, use `"{sum.to_string(0, 2)}"`.
- A text that's put together like this is an ordinary one. [HTML](html.md) and [CSS](css.md) treat it like any other, so nothing in a value can turn into a tag.

## Names

`:=` defines a name in the current scope, and `=` changes the nearest one that already exists:

```madi
x := 5
x = 6
x                   # => 6
missing = 1         # Error: Cannot assign to undefined slot missing
```

These are all the ways to do that, and they're the same for variables, slots such as `.x` and the fields of a [type](types.md#records):

| Written | What it does |
| --- | --- |
| `x := 5` | Makes `x` with a value |
| `x : Integer = 5` | The same, and only takes an `Integer` from then on, see [Types](types.md#variables) |
| `x : Integer` | Makes it without a value, which has to come before it's read |
| `x = 6` | Changes what's already there |

Defining a name twice in the same function is an error. That includes the blocks in it, which are the `{ }` that go to a call such as `if`, `while` or `each`:

```madi
total := 0
[1, 2].each { v | total = total + v }
total               # => 3
```

With `total := total + v`, each turn would make a variable of its own and the outer one would stay 0. So that's an error, which says to write `=`.

Everything else can use the name again for a variable of its own: a function with a name, as in `sum := { total := 0; ... }`, a method, the fields of a type, and the arguments of any block. So can two blocks next to each other.

A name that starts with a capital letter can't be changed:

```madi
Limit := 10
Limit = 11          # Error: Cannot assign to readonly slot Limit
```

It's also the same in the whole file. So a function can't make one again that's around it, and nothing can take the name of something that Madi has, such as `String` or `Money`:

```madi
f := { String := 5 }    # Error: Madi has String already. This needs another name
```

That's for what every file has, and for what this one asks for with [`needs`](#what-a-file-may-use). An argument can't have such a name either. Fields of a type can, since those have a dot in front, and other files have names of their own. So [another `Web` for a module](#libraries) is fine.

Names have letters, digits and `_`, which goes between words as in `read_line`, and can end with `!`, `?` or `=`. `!` marks a method that [changes the thing before the dot](types.md#methods-that-change-their-object), and `?` one that [answers yes or no and changes nothing](types.md#names-with-). So `list.sort` returns a sorted copy and `list.sort!` sorts the list itself.

`SCOPE` and `SELF` are reserved.

Several names can refer to the same object, so a change to it shows under all of them:

```madi
one := [1]
two := one
two.push!(2)
one                 # => [1, 2]
three := one.clone  # A copy
three.push!(3)
one                 # => [1, 2]
```

Numbers and texts never change. `+=`, `++=` and the others give the name a new one and leave other names alone. They need something to change, such as a variable, a field or an item, so `5 += 1` is an error.

## Operators

From the ones that bind tightest to the loosest:

| Operators | Meaning |
| --- | --- |
| `@` | Gets a method [without calling it](#functions-as-values): `object@name` |
| `.` `~` | Calls a method, or [starts the call without waiting](#doing-more-than-one-thing-at-once) |
| `**` | Power, or repeat for strings and lists |
| `*` `/` `//` `%` | Multiply, divide, divide and round down, remainder |
| `+` `-` `++` | Add, subtract, join strings or lists |
| `==` `!=` `<` `>` `<=` `>=` `<=>` | Compare |
| `&&` | And, for `True` and `False` |
| `\|\|` `??` | Or, for `True` and `False`, and "if it's `Nil`" for anything |
| `?` then `!` | Then and else |
| `:=` `=` `+=` `-=` `*=` `/=` `//=` `%=` `++=` | Define and change |

Operators with the same strength go from left to right, except for `**`, so `2 ** 3 ** 2` is `2 ** 9`. A `-` in front of a number belongs to it: `-3 ** 2` is 9.

```madi
7 / 2               # => 3.5
7 // 2              # => 3
-7 % 3              # => 2
'ab' ** 3           # => 'ababab'
[1, 2] ++ [3]       # => [1, 2, 3]
3 <=> 5             # => -1
Nil ?? 5            # => 5
(1 + 2).to_string   # => '3'
```

- `/` always gives a `Float`. `//` and `%` round down, so a remainder is never negative when dividing by a positive number.
- `<=>` gives a number below, equal to or above 0.
- `&&`, `||` and `??` only run the right side if they need it, so it can depend on the left side, as in `!name.nil? && name.size > 0`.
- Both sides of `&&` and `||` have to be `True` or `False`, and so is what they give. The right side is only looked at if it runs. For something else instead of `Nil`, write `name ?? 'nobody'`.
- Comparisons can't be chained. Write `1 < x && x < 5`.
- `==` is for whether both are equal. For whether they're the very same object, there's `a.same_object?(b)`.
- `++` doesn't convert anything, so use `"It is {5}"` or `'It is ' ++ 5.to_string`.

In front of a value, `-` negates and `!` turns around a condition. `!` includes the methods after the value, so `!name.nil?` is `!(name.nil?)`. The same goes for `-`, so `-trip.cost` is `-(trip.cost)`. Only a number that's written out already has its `-`, so `-5.abs` is 5. For the result of an operator, use parentheses. In front of a name, `@` gets [what it stands for without calling it](#functions-as-values).

```madi
!(1 == 2)           # => True
(1 == 2).not?       # => True
```

An operator is a method, so an object can have its own. The name goes in quotes, as in `.'+' := { other | ... }`. If an object has its own `&&`, `||` or `??`, both sides always run, since the method gets the right one.

## Calling methods

```madi
list := [3, 1, 2]
list.size           # => 3
list.at(0)          # => 3
list(0)             # => 3
list(0) = 9
list                # => [9, 1, 2]
```

- Without arguments, the parentheses can be left out.
- Parentheses after a value that isn't a function call its `at`. With `=` they call `set!`.
- Parentheses after a function that takes no arguments are for what it gives. So `cart.items(0)` is the first item, also if `items` is a function that gives a list. The function runs before that, even if what it gives has no items.
- A block after the parentheses is the last argument. If it's the only one, no parentheses are needed: `list.each { v | ... }`. What follows is for what the call gives, as in `list.map { v | v * 2 }.last`.
- `*list` in the arguments passes every item as its own argument.

A dot is only for what's right before it. For the result of a longer expression, use parentheses:

```madi
1 + 2 .to_string                    # Error: No case of += takes these arguments
(1 + 2).to_string                   # => '3'
```

The first one is `1 + '2'`, also with a space before the dot. [`madi check`](check.md) points that out.

Older code can have `.>`, `@>` and `~>`, which took everything before them. And `$x` was `x.to_string`. They're gone, and [`madi format`](format.md) writes what they meant.

A dot with nothing in front calls a method on the current object, `SELF`. So `.name` is the same as `SELF.name`.

## Functions

Arguments go in front of `|`. If there are many, give each a line and write `---` after them, which means the same. [`madi format`](format.md) does that when they get too long:

```madi
area := { width, height | width * height }
area(3, 4)          # => 12

trip := {
    kilometers : Number
    liters : Number
    price : Number
    -> Number
    ---
    used := kilometers * liters / 100
    used * price
}
trip(200, 6, 2)     # => 24.0
```

- The value of the last expression is returned. `return(value)` returns early, also from inside a block such as the one given to `each`. To return several values, return a list.
- A function without arguments can be written as `{ | ... }` or `{ ... }`.
- `name...` as the last argument collects the rest in a list.

```madi
rest := { first, others... | others }
rest(1, 2, 3)       # => [2, 3]

find_big := { list | list.each { v | v > 1 ? return(v) }; Nil }
find_big([1, 2, 3]) # => 2
```

An argument can have a default, which it gets when a call leaves it out. It's written like a field of a [type](types.md#records), with `=` after a type and `:=` without one:

```madi
greet := { name : String = 'you', sign := '!' | "Hi {name}{sign}" }
greet               # => 'Hi you!'
greet('Ann')        # => 'Hi Ann!'
greet('Ann', '?')   # => 'Hi Ann?'
greet(5)            # Error: name in greet must be a String, not 5
```

- A default is worked out again for each call that needs it, so a list isn't shared. It can use the arguments before it, as in `{ from, to := from + 1 | ... }`.
- The last one is left out first. So to give `sign`, give `name` too. `Nil` is a value like any other, and doesn't stand for the default.
- Those with a default have to be next to each other. Others can come before and after them, such as a block, which goes last: `{ times := 3, block | ... }` takes `retry(5) { ... }` and `retry { ... }`.
- It's the same as adding a [case](#cases) with fewer arguments, and [both can be used together](#defaults-and-cases).

An argument in `[` and `]` takes a list apart, and gives each item a name:

```madi
line := { [name, sum] | "{name}: {sum}" }
line(['Tea', 4])                                # => 'Tea: 4'
[['Tea', 4], ['Pie', 5]].map { [name, sum] | sum }   # => [4, 5]
first := { [one, others...] | one }
first([1, 2, 3])                                # => 1
```

The list has to have as many items as there are names, or at least as many if the last one is like `others...`. A missing item is never `Nil`, and one too many is never dropped:

```madi
line(['Tea'])       # Error: [name, sum] in line must be a List with 2 items, not 1 item
line(['Tea', 4, 5]) # Error: [name, sum] in line must be a List with 2 items, not 3 items
```

- Items can have a type or a value, as in `{ [name : String, sum : Number] | ... }`, and be lists themselves, as in `{ [name, [low, high]] | ... }`.
- For an item that you don't need, use `_`. It can be there more than once.
- The whole list can have a default, as in `{ [low, high] := [0, 9] | ... }`, but the items in it can't.

`[a, b] := list` does the same outside of the arguments, and makes a variable for each name:

```madi
[tea, price : Integer] := ['Chai', 5]
price               # => 5
[low, others...] := [3, 1, 2].sort
others              # => [2, 3]
[one, two] := [1]   # Error: [one, two] must be a List with 2 items, not 1 item
```

- If something doesn't fit, it's an error before there are any variables.
- It only makes new ones. To change variables that are there, take the items by number, as in `price = pair.at(1)`.

What comes after `->` says what a function gives, as in `{ n : Number -> Number | n * 2 }`. See [Types](types.md#results).

### Functions as values

A `{ ... }` is a whole function, and a value like `5` or `'tea'`. It can be called where it's written, and so can whatever else gives a function:

```madi
{ x | x * 2 }(4)                  # => 8
adder := { x | { y | x + y } }
adder(1)(2)                       # => 3
```

The name of a function that you defined with `:=` calls it, so it's used like any other value. `@` in front gets the function without calling it:

```madi
hello := { | 'hi' }
hello                             # => 'hi'
run := { f | f() }
run(@hello)                       # => 'hi'
run { | 'from a block' }          # => 'from a block'
```

With the type `Function`, a name gives the function, and only parentheses call it. That's how to keep one that you get:

```madi
waiting := []
later := { action : Function | waiting.push!(action) }
later { | 'done' }
waiting.at(0)()                   # => 'done'
```

Without that type, an argument can only be called, as `f()` is in `run`. The name alone could mean both, so it's an error if `f` is a function. Fields of a [record](types.md#records) have a type, and need the parentheses too. [Functions behind a name](types.md#functions-behind-a-name) has all of it.

`object@name` does the same with a method, which remembers its object:

```madi
Dog := type { name : String; bark := { n | .name ** n } }
rex := Dog { name = 'Rex' }
bark := rex@bark
bark(2)                           # => 'RexRex'
[1, 2].map(rex@bark)              # => ['Rex', 'RexRex']
```

- Something that isn't a function is the same with and without `@`.
- `@name` is an error if there's no such name, and `object@name` is `Nil` if the object and its parents don't have it.
- `@hello.signature` asks the function itself, since `@` binds tighter than a dot.

A block after a call is a part of that call. Parentheses after it could be for the block or for what the call gives, so they're an error:

```madi
list := [1, 2, 3]
list.map { v | v * 2 }.at(0)      # => 2
list.map { v | v * 2 }(0)         # Error: ( can't come after a block that's given to a call. To take an item of what the call gives, write .at(0). To call the block, put it in parentheses
```

### Functions that change functions

Other languages have decorators, which add something to a function. Here that's an ordinary function, which gets one and gives another:

```madi
logged := { f : Function |
    { args... |
        print('called with ', args.size)
        f(*args)
    }
}
add := logged { a, b | a + b }
add(1, 2)                         # => 3
```

`*args` gives each item of the list as an argument of its own. If `logged` takes something else too, the function comes last, as in `retried(3) { ... }` for `retried := { times, f : Function | ... }`.

It works in the same way for the methods of a [type](#objects):

```madi
plain := { f : Function | { args... | f(*args) } }
Tea := type {
    price : Integer
    double := plain { | .price * 2 }
    plus := plain { more : Integer | .price + more }
}
Tea { price = 4 } .double         # => 8
Tea { price = 4 } .plus(1)        # => 5
```

- It's a method since its value is a function. A field that holds one needs its type, as in `action : Function = plain { ... }`.
- In the block, `.price` and `SELF` are about the object that the method is called on. So is `SELF` in the function around it, if `plain` itself isn't in a type.
- `plain` runs once, when the type is made, and has to be defined before that. So what it keeps in a variable is there once for all objects. To keep something for each, use what's in `SELF` as the key of a map.
- `+=` adds a [case](#cases) in the same way. With `args...` around it, the function takes anything, so it can't be picked by its types anymore, and only one case can be like that.

[`read_only`](types.md#read_only) is one that Madi has already.

### Variables around a function

A function sees the variables around the place it was written, and keeps them alive:

```madi
maker := { x | { x += 1 } }
next := maker(0)
next                # => 1
next                # => 2
```

### Words between blocks

A call can have more than one block, with a word in front of the others. The word is the name of the argument that gets the block:

```madi
either := { ready, first, otherwise | ready ? first() ! otherwise() }
either(1 > 2) { 'one' } otherwise { 'two' }         # => 'two'
either(1 > 2, { 'one' }, { 'two' })                 # => 'two'
either(1 > 2) { 'one' } othrwise { 'two' }          # Error: either has no othrwise there, only otherwise
```

- The word stands for a comma, and has to be on the same line as the `}` before it.
- It also helps to pick the [case](#cases), so `try { ... } catch { ... }` and `try { ... } finally { ... }` can be two cases of a `try` that you write.
- After a word, a call with a block of its own only runs if the function runs it, as in `else if(x) { ... }`. It gets the words that follow.
- If you rename such an argument, change the calls with that word too.

## Cases

A function can have many cases. `+=` adds one, and `=` replaces all of them:

```madi
size_of := { side | side * side }
size_of += { w, h | w * h }
size_of(3)          # => 9
size_of(3, 4)       # => 12
size_of = { r | r * 3 }
size_of(3, 4)       # Error: No case of size_of takes these arguments
```

Cases differ in how many arguments they take, in the types of those arguments, or in a plain value for one of them:

```madi
factorial := { n : 0 | 1 }
factorial += { n : Number | n * factorial(n - 1) }
factorial(5)        # => 120
```

How many items a list has can pick the case too, since `[...]` only fits a list with the right size:

```madi
total := { [] | 0 }
total += { [n, others...] | n + total(others) }
total([1, 2, 3])    # => 6
```

The most specific case that fits is used: a value before its type, and a type before what it's made from. `[a, b]` comes before `[a, others...]`, and that before `List`. All arguments count, not just the first. When two are equally specific, the one added last wins.

What follows `:` is a type such as `Integer` or `List(Integer)`, one with `?` that also allows `Nil`, or a number or string. [Types](types.md) has more about it.

A `+=` for the same arguments as a case that's there is an error, since the old one would never run again. `=` replaces a function, and in a type, `:=` with one case only replaces that one of a parent. Cases of methods that come with Madi can be replaced, as in `Number.to_string += { ... }`.

```madi
size_of := { side | side * side }
size_of += { a | a }    # Error: There is a case for the same arguments already
```

#### Defaults and cases

An argument with a [default](#functions) stands for a case without it. These two do the same:

```madi
area := { width, height := width | width * height }
```

```madi
area := { width, height | width * height }
area += { width | area(width, width) }
```

So nothing is different when a function has both. The most specific case that fits is used, and it doesn't matter whether an argument was left out for that:

```madi
size := { n : Number, unit := 'cm' | "{n} {unit}" }
size += { s : String | s }
size(5)             # => '5 cm'
size('big')         # => 'big'
```

As with any [cases](#cases), two can't take the same, also if that's since an argument was left out:

```madi
size := { n : Number, unit := 'cm' | "{n} {unit}" }
size += { n : Number | n }   # Error: There's a case like this one already, since an argument with a default can be left out
```

`+=` only changes the name on its left. `f + g` makes a new function with the cases of both.

If a case for these arguments isn't found on an object, its parents are tried too. So a type can add a case to a method that it inherits.

## Conditions

```madi
x := 15
x > 10 ? 'big' ! 'small'                    # => 'big'

x < 10 ? 'small' ! { x < 20 ? 'medium' ! 'large' }   # => 'medium'
```

- `?` takes `True` or `False`, and nothing else. `5 ? 1 ! 2` is an error: `What's before ? must be True or False, not 5`. For other values, ask a question first, such as `list.size > 0` or `name.nil?`.
- Only the chosen side runs. A side can be a value or a block.
- Without `!`, a false condition gives `Nil`.

For longer blocks, there's `if` and `else`:

```madi
size := { n |
    if(n > 10) {
        'big'
    } else if(n > 5) {
        'medium'
    } else {
        'small'
    }
}
size(7)                                     # => 'medium'
```

- It gives the value of the block that runs, or `Nil` if none does.
- `else` follows the `}` on the same line, and needs a block or a call with a block after it.
- `if` is an ordinary function, and `else` is one of the [words between blocks](#words-between-blocks) that any function can have.

No other value counts as true or false, so write `list.size > 0` or `!name.nil?`. It's the same for `while`, `?`, `&&` and `||`.

```madi
0 || 5              # Error: What's before || must be True or False, not 0
1 < 2 && 'yes'      # Error: What's after && must be True or False, not 'yes'
```

## Loops

```madi
i := 0
while(i < 3) { i += 1 }
i                                   # => 3

loop { i -= 1; i == 0 ? break }
i                                   # => 0

sum := 0
1.to(4).each { n | sum += n }
sum                                 # => 10

[4, 8, 15].each { n | n > 5 ? break; sum += n }
sum                                 # => 14
```

- `continue` goes on with the next round of the loop, and works in the same places as `break`, also in an `if`.
- `break` leaves the `loop`, `while`, `each` or `times` whose block it's written in, also from an `if` or a `map` in there. It can't leave a function with a name. What the loop gives is `Nil` then.
- `return` leaves the function around a loop. At the top of a program there's no function to leave, so it's an error there.

These are functions in the standard library, made with two words that you can use too: `redo` starts the block it's in from the top, and `retry` repeats the call to the function it's in, working out the arguments again. This is all there is to `while`:

```
while := { cond : True, block | block(); retry }
while += { cond : False, block | }
```

## Errors

`throw` stops with an error, and `try` and `catch` say what to do about errors in a part of the code:

```madi
half := { n |
    n % 2 != 0 ? { throw('odd number') }
    n // 2
}
n := try {
    half(5)
} catch { e |
    print('Cannot halve that: ', e.message)
    0
}
n                   # => 0
```

What the `try` gives is what its block or its `catch` gives, and the program goes on after it. `catch { 0 }`, without an argument, is for every error too.

Often that part is the rest of a function. Then `catch` can be a line of its own, in front of what it's for, without a `try` around everything:

```madi
half_or_why := { n |
    catch { e | 'cannot halve that: ' ++ e.message }
    half(n)
}
half_or_why(10)     # => 5
half_or_why(5)      # => 'cannot halve that: odd number'
```

- After an error, the block with the `catch` ends and gives what the `catch` gave.
- An error goes outwards until something catches it. An error inside a `catch` goes to the one outside.
- A `catch` with nothing after it in its block could never get an error, so that's a mistake.
- `return` in a `try` or `catch` leaves the function around it, and `break` the loop.

An error that nothing catches ends the program. It says where it happened, and which calls led there, the last one first:

```
shop.madi:3: Error: Cannot find slot named price
    @ shop.madi 6: total(2)
```

To tell errors apart, make a type of error, and catch only that one. Others keep going outwards:

```madi
NotFound := type(Error) { }
look := { name |
    catch { e : NotFound | 'nothing called ' ++ e.message }
    name == 'tea' ? 'found' ! { throw(NotFound.new(name)) }
}
look('tea')         # => 'found'
look('milk')        # => 'nothing called milk'
```

There can be one for each type, in any order. The one with the closest type gets the error, as with the [cases of a function](#functions):

```madi
check := { code |
    try {
        code == 404 ? { throw(NotFound.new('the page')) }
        code != 200 ? { throw("code {code}") }
        'fine'
    } catch { e : NotFound |
        'cannot find ' ++ e.message
    } catch { e |
        'failed with ' ++ e.message
    }
}
check(200)          # => 'fine'
check(404)          # => 'cannot find the page'
check(500)          # => 'failed with code 500'
```

### Cleaning up

`finally` runs when its block ends, whatever happens: after the last line, a `return` or a `break`, and after an error. Write it right after what it cleans up:

```madi
log := []
serve := { guest |
    log.push!('open')
    finally { log.push!('close') }
    guest == 'nobody' ? return('no tea')
    log.push!('pour')
    'tea for ' ++ guest
}
serve('Ann')        # => 'tea for Ann'
serve('nobody')     # => 'no tea'
log                 # => ['open', 'pour', 'close', 'open', 'close']
```

- With more than one, the last one runs first, so that things close in the opposite order.
- One that the block didn't get to doesn't run.
- It can also come after a `try`, as in `try { ... } finally { ... }` or after the last `catch`.
- A `catch` of the same block runs before it.
- What it gives is left out. `return` and `break` can't leave it, since something else has ended the block already.
- It waits for the calls that the block [started](#what-a-function-started). If a call is [cancelled](#doing-more-than-one-thing-at-once), it runs too, and whoever started the call waits for that.
- **The first error counts.** If `finally` has an error after another one, that one goes on outwards, since it says what went wrong first. If all was fine until then, the error of `finally` goes to whoever called, and not to a `catch` of the same block. The other `finally` still run.
- `exit` ends the program at once, without any `finally`.
- At the top of a program, it runs once the last line is done. With [`on`](record-and-replay.md) that's before the first click, so clean up in the steps there.

## Doing more than one thing at once

A dot calls something and waits until it's done. A `~` starts the same call and goes on, so others can run while it waits for something, such as a reply from the web:

```madi
load := { name | sleep(100.ms); 'hot ' ++ name }
tea := ~load('tea')
cake := ~load('cake')
tea ++ ' and ' ++ cake              # => 'hot tea and hot cake'
```

Both are loaded at the same time, so this takes 0.1 seconds and not 0.2.

`tea` is the value, as if `load` had been called with a dot. Whatever reads the name waits until the call is done. So do conditions, operators, texts and types, and so does a call that has no name yet, like the ones in a list:

```madi
all := ['tea', 'cake', 'pie'].map { name | ~load(name) }
all.at(2).size                      # => 7
all.join(', ')                      # => 'hot tea, hot cake, hot pie'
```

| Written as | What it does |
| --- | --- |
| `~load(x)` | Starts what `load(x)` calls |
| `shop~load(x)` | Starts what `shop.load(x)` calls |
| `(1 + 2)~to_string` | Starts what a method of a longer expression calls |
| `@tea.done?` | `True` if there's nothing left to wait for |
| `@tea.cancel` | Stops it, and what it started, and runs each [`finally`](#cleaning-up) in there. Waiting for it is an error from then on |

`@tea` is the call itself instead of its value. That goes for fields too, as in `order@tea.done?`.

- A call runs right away until it has to wait. Others only get a turn when something waits, so nothing changes in the middle of `total = total + 1`.
- `sleep`, `Web.fetch`, and `sleep` and `fetch` in a [recorded program](record-and-replay.md) let others go on. Everything else, such as reading a file or a line, holds up the whole program.
- The `~` goes right in front of what it starts: `shop~load(x)`, not `~shop.load(x)`, which is an error.
- `~x` for a plain value is that value. Only a function around it can start something that repeats, such as `while`.

### Arguments that aren't there yet

A function starts once its arguments are there, also those that it doesn't use. So nothing changes between its lines just because an argument took a while:

```madi
prices := []
add := { list, price | list.set!(list.size, price) }
add(prices, ~load('soup'))
prices                              # => ['hot soup']
```

To get the call itself, a function says `@` and the name somewhere in its code. Then it starts without waiting:

```madi
look := { call | @call.done? ? call ! 'still cooking' }
look(~load('stew'))                 # => 'still cooking'
```

`push!`, `:=`, `=` and others that only keep something take the call as it is.

### What a function started

A function waits for everything that it started before it ends. So nothing goes on without anyone knowing, and no error gets lost:

```madi
print_all := { names |
    names.each { name | ~load(name) }
    'done'                          # Given once both are loaded
}
print_all(['tea', 'cake'])          # => 'done'
```

- An error comes up where the value is read, and can be [caught](#errors) there. If nobody reads it, it comes up at the end of the function that started the call.
- When a function ends with an error, what it started is cancelled. Each `finally` in there still runs, and the function waits for those.
- `return` can't leave a function from inside of a call that it started.
- If two calls wait for each other, that's an error too.

### The first one, or not too long

`race` gives what the first call to finish gives, and cancels the others. `within` gives up on a call that takes too long:

```madi
cook := { name, time | sleep(time); 'hot ' ++ name }
race(~cook('tea', 1.min), ~cook('cake', 10.ms))     # => 'hot cake'
within(1.min, ~cook('tea', 10.ms))                  # => 'hot tea'
within(10.ms, ~cook('stew', 1.h))                   # Error: Took longer than 10ms
```

- The `~` is needed. Without it the call is over before `within` even starts, so that's an error.
- An error doesn't win a `race` as long as another call can still give something. If all of them fail, it's the error of the first one that did.
- For calls in a list, write `race(*calls)`.
- The error of `within` is a `TooLate`, so `catch { e : TooLate | ... }` only gets that one. If the call has an error of its own in time, it's that.
- Times such as `10.ms` are described in the [library](library.md#duration).

### Changes during a wait

`+=` and the others notice when something else changed the name while the right side waited:

```madi
total := 0
ask := { price | sleep(10.ms); price }
buy := { price | total += ask(price) }
both := { | ~buy(3); ~buy(4); total }
both()                              # Error: total changed while this waited
```

Get the value first, as in `value := ask(price)`, and then add it. `total = total + ask(price)` has the same problem, but nothing notices that one.

### Several cores

Calls with a `~` take turns on one core, which is enough for waiting. To work something out on another core, put the functions for it in a file, and get that with `isolate` instead of [`use`](#files-and-libraries):

```madi primes.madi
# How many primes there are in a part of the numbers
count := { from, to |
    found := 0
    from.to(to).each { n | if(n > 1 && 2.to(n.sqrt.floor).all? { d | n % d != 0 }) { found += 1 } }
    found
}
```

```madi main.madi
primes := isolate('primes', 4)
parts := 0.to(7).map { i | primes~count(i * 1000, i * 1000 + 999) }
print(parts.sum, ' primes below 8000')
```

```console
$ madi main.madi
1007 primes below 8000
```

There's one rule: **what's in the file is its own, and everything else is passed in.** It sees no variables of the program, and nothing is shared, so two cores can never change the same thing at the same time. There are no locks.

- **Arguments and results are copies.** If the program changes a list after the call, the isolate doesn't see that. Changing an argument in the isolate would never get back, so it's an error. Make a new one there, and give that back.
- **Only values can go there:** numbers, text, lists, maps, records and what the library makes of them, such as dates and `Money`. A function, a block, an open file or a database can't, and neither can another isolate.
- **Types have to be in a file that both use,** or in the isolate's own file, as in `use('teas').Tea`. A type of the program's first file isn't known there.
- **The number is how many copies of the file there are,** which is how many calls can work at the same time. Each call goes to the copy with the least to do. More than the computer has cores doesn't help.
- **Without a number there's one,** and its variables stay between calls, so it can remember something. With several copies, each would have variables of its own, so changing one is an error.

Everything else is as with other calls. Without the `~` a call waits, and others go on in the meantime. Errors come up where the value is read, and `race`, `within` and `cancel` also stop an isolate in the middle of its work.

- `isolate` itself waits until the file has run, and an error in there comes up then. Starting one takes around 15 milliseconds and 17 MB, so keep it in a variable and don't start one for each call.
- A call takes around 0.1 milliseconds more than one with `use`, and a list of 100,000 numbers 10 more for each way. It's worth it for calls that work longer than that.
- It ends with the program, or when nothing has it anymore.
- A file in there can [ask for](#files-and-libraries) `File`, `Web` and so on, but only for what the file that starts it may use too. It can't end the program, change its folder or use `fork`.
- Isolates can start others, but not in a circle.
- It's not there in a browser yet, and says so.
- In a [recorded program](record-and-replay.md#more-than-one-file) it can only work something out.

## Objects

`type` is for everything you define yourself. It has fields, and methods:

```madi
Animal := type {
    name : String
    age : Integer = 0
    tricks := []

    sound := { | '...' }
    speak := { | .name ++ ' says ' ++ .sound }

    .legs := 4
    .puppy := { name : String | SELF { name = name } }
}
Dog := type(Animal) {
    sound := { | 'woof' }
}

rex := Dog { name = 'Rex'; age = 3 }
rex.speak           # => 'Rex says woof'
rex.is?(Animal)     # => True
rex.age = 4
rex.tricks.push!('sit')
Dog { name = 'Bo' } .tricks     # => []
```

- **What's in there without a dot is for every dog.** `age : Integer = 0` is a field. `tricks := []` is one too, which gets its type from the value, and every dog has a list of its own. Something with a block, such as `sound`, is a method.
- **What has a dot is for `Dog` itself.** There's only one `Dog.legs`, and `rex.legs` is an error that says so. `Dog.sound` is one too, since that's for a dog.
- **Methods stay as they are.** `rex.sound = { | 'meow' }` is an error. A field that holds a block needs its type, as in `callback : Function`.

```madi
rex.legs            # Error: legs is for Animal itself, so write Animal.legs
Dog.sound           # Error: sound is for a Dog, not for Dog itself
rex.sound = { | 1 } # Error: sound is a method of Dog, and can't change
```

[Types](types.md#records) says more about fields.

### Parents

The types in front come first, and there can be several. The new type has all of their fields and methods, and its own win:

```madi
Point := type(Comparable) {
    x := 0
    y := 0
    '<=>' := { other | .x <=> other.x }
}
Point { x = 1 } < Point { x = 2 }   # => True
```

`Comparable` needs `<=>`, and gives `<`, `>`, `==` and `between?`. `Enumerable` needs `each`, and gives `map`, `sort`, `reduce` and [the rest](library.md#enumerable). They're types like any other.

The order doesn't matter. If two parents have a different method with the same name, the new type needs its own:

```madi
Robot := type { sound := { | 'beep' } }
type(Dog, Robot) { }                    # Error: sound is in both Dog and Robot, so the new type needs its own
```

For the method of a parent that the type replaced, look at it as that parent:

```madi
rex.as(Animal).speak    # => 'Rex says ...'
```

### Other ways to make one

Everything can be made with its fields, as in `Dog { name = 'Rex' }`. For anything more, give the type a function with a dot. `SELF` is the type that it's called on, so this also works for types that come from it:

```madi
Team := type {
    names := []
    add! := { name | .names.push!(name); SELF }
    .new := { names | SELF { } .add_all!(names) }
    add_all! := { names | names.each { n | .add!(n) }; SELF }
}
Team.new(['Ann', 'Bo']).names   # => ['Ann', 'Bo']
```

Two with the same fields are equal. If only the same one should be, as for an open file, write that:

```madi
Door := type {
    open? := False
    '==' := { other | .same_object?(other) }
}
Door { } == Door { }    # => False
```

### Private names

What starts with `_` is only for the type itself, and for those that come from it. Everyone else gets an error, and doesn't see it when the object is printed:

```madi
Account := type {
    owner : String
    _balance := 0
    deposit! := { amount : Number | ._balance += amount }
    more_than? := { other : Account | ._balance > other._balance }
    .open := { owner, amount | SELF { owner = owner; _balance = amount } }
}
mine := Account.open('Ann', 50)
mine.deposit!(10)
mine                            # => Account { owner = 'Ann' }
mine._balance                   # Error: _balance is private to Account
mine._balance = 1000            # Error: _balance is private to Account
Account { owner = 'Bo'; _balance = 1000 }   # Error: _balance is private to Account
mine.more_than?(Account.open('Bo', 5))      # => True
```

- It's the same for methods, and for what has a dot, such as `._count := 0`.
- `madi check` finds these before the program runs.
- A type with a private field can't be written as JSON. Give it a method that returns what to write.

If there's only one of something, make it right away:

```madi
echo := type { fetch := { address | 'got ' ++ address } } { }
echo.fetch('/tea')      # => 'got /tea'
```

### Methods for types that are there already

`extend` adds methods to any type, also to those of the library:

```madi
Number.extend { double := { | SELF * 2 } }
21.double           # => 42
```

With a dot, it's for the type itself, as in `type`:

```madi
Number.extend { .half_of := { n | n / 2 } }
Number.half_of(21)  # => 10.5
```

```madi
Number.extend { round := { | 3 } }      # Error: Number already has round, and extend can't replace it
```

`extend` only adds. `+=` works for arguments that no other case takes, as in `'+' += { d : Dog | ... }`. It can't add fields, since everything that's there already would lack them.

### Looking inside

| To | Write |
| --- | --- |
| Get a method without calling it | `rex@speak`, which [remembers `rex`](#functions-as-values) |
| Get it without an object, by a name in a text | `Mirror.of(rex).get('speak')` |
| Get the name of its type, as a text | `Mirror.of(rex).type_name` |
| List its fields and their types | `Mirror.of(rex).fields`, see [Mirror](scopes.md#looking-at-a-value) |
| See where it comes from | `rex.parent`, `rex.ancestors` |

## Missing names

A method that doesn't exist is an error:

```madi
5.nope              # Error: Cannot find slot named nope
Nil.nope            # Error: Nil has no nope
```

So is a misspelled name on its own, at the line where it's used:

```madi
total := 5
totl + 1 # Error: Unknown word totl
```

Before that error, Madi looks for a library with the name, see [Files and libraries](#files-and-libraries).

An object can answer for names it doesn't have with `_forward`:

```madi
Echo := type {
    _forward := { args... | Mirror.of(SCOPE).caller.message ++ ' ' ++ args.size.to_string }
}
Echo { } .anything(1, 2)    # => 'anything 2'
```

## Files and libraries

A file or a folder is a module, and `use` gets it:

```madi shop/prices.madi
_prices := Map.new([['tea', 3], ['cake', 5]])
price := { name | _prices.at(name) + tax(name) }
```

```madi shop/taxes.madi
tax := { name | name == 'cake' ? 1 ! 0 }
```

```madi main.madi
shop := use('shop')
print(shop.price('cake'))
```

```console
$ madi main.madi
6
```

- **What you get** is a value like any other, with the variables and functions of the module. Nothing is added to your own names.
- **The files in a folder share their names.** `prices.madi` can use `tax` without saying where it is. You can move things between files, and nobody outside notices.
- **A name that starts with `_` is private.** All files of the module can use `_prices`, and `shop._prices` is an error. That's for the names of the module itself, and not for the methods of its objects. [`Mirror.of(shop)`](scopes.md) still sees them.
- **A folder in a folder is another module.** With `use('tax')` in `shop/taxes.madi`, that's `shop/tax`.
- **`use` looks next to the file that it's in,** also in a function that runs later. `use('../shop')` works too, and so does a path from the root of the disk.
- **It runs once.** Everyone who uses a module gets the same one, so they also share what's in its variables.
- **Modules can't use each other in a circle.** The error says which ones do. Put what both need into a third one.

`HERE` is the folder of the file that it's in, as in `File.new(HERE ++ '/prices.json')`.

### The order of files

Files run by name. If one needs a name that isn't there yet, and another file of the module defines it at its top, then that one runs first. So the order only matters for what files do besides defining names, such as printing. If two files need a value from each other right away, that's an error which names both. Functions can use each other in any order, since they look for a name when they run.

### Names of files

- **They're like names of variables:** `price_list.madi` and not `Price-List.madi`, since it becomes `price_list := use('price_list')`. `madi check` points out others.
- **`_` in front means private.** Only files in `shop`, or in a folder inside of it, can use `shop/_tax`.
- **`main.madi`** is where a folder starts when it [runs as a program](#folders-as-programs). `use` leaves it out.
- **`prices_test.madi`** is a [test](#tests), and `use` leaves it out too.
- **Not both `shop.madi` and a folder `shop`,** since `use('shop')` couldn't know which one you mean.

### Folders as programs

`madi app/` runs all files in the folder `app` as one program, which share their names. `main.madi` is the last one:

```madi app/report.madi
report := { names | names.each { name | print('- ', name) } }
```

```madi app/main.madi
report(args)
```

```console
$ madi app/ tea cake
- tea
- cake
```

`madi app/main.madi` runs only that file.

### Tests

A file whose name ends with `_test.madi` sees all names of the module that it's next to, also the private ones. The module doesn't see the names of the test, so nothing can come to depend on it. It's a program, and an error in it means that something is wrong:

```madi shop/prices_test.madi
expect(price('tea'), 3)
expect(_prices.size, 2)
print('Prices are fine')
```

```console
$ madi shop/prices_test.madi
Prices are fine
```

`madi test` runs all tests in a folder and in the folders in there, or in the one that you're in if you name none:

```console
$ madi test shop/
ok      shop/prices_test.madi
It passed
```

`expect(value, wanted)` throws an error if the two aren't the same, and says what's different. In lists, maps, records and texts with several lines, that's only the parts that are:

```madi
Tea := type { name : String; price : Number }
teas := [Tea { name = 'chai'; price = 4 }, Tea { name = 'mint'; price = 3 }]
expect(teas.size, 2)
expect(teas, [Tea { name = 'chai'; price = 5 }, Tea { name = 'mint'; price = 3 }])  # Error: Expected something else: it.at(0).price is 4 instead of 5
expect([1, 2, 3], [1, 3])                       # Error: Expected something else: it.at(1) is 2, but shouldn't be there
expect_error('no tea') { throw('no pie') }      # Error: Expected an error with 'no tea', but it was 'no pie'
```

`expect_error` needs only a part of the message, and returns the error.

A test that can't run everywhere says so with `skip`, which ends it:

```madi shop/printer_test.madi
Environment.at('PRINTER').nil? ? { skip('There is no printer') }
```

```console
$ madi test shop/
ok      shop/prices_test.madi
skipped shop/printer_test.madi: There is no printer
1 of 2 tests passed, 1 skipped
```

It never counts as passed. Where all tests have to run, as in the checks before a release, use `madi test --no-skips`, and it fails instead. Without `madi test`, the exit status is 77. Tests with a [Container](library.md#container) do this by themselves if there's no Docker.

Each test is a program of its own, so one that fails doesn't stop the others. What it printed is only shown if it failed, and then `madi test` ends with exit status 1.

#### How much the tests run

`madi test --coverage` also says how much of the code ran, and what never did:

```madi shop/discounts.madi
discount := { count |
    if(count > 100) { return(20) }
    count > 10 ? 5 ! 0
}
gift := { | 'mug' }
```

```madi shop/discounts_test.madi
expect(discount(11), 5)
expect(discount(200), 20)
```

```console
$ madi test --coverage shop/discounts_test.madi | grep discounts.madi
shop/discounts.madi:3: never ran: 0
shop/discounts.madi:5: never ran: { | 'mug' }
 66.6%  shop/discounts.madi
```

It counts pieces of code, and not lines. A piece is what only runs if something else asks for it:

- a function, and each [case](#cases) of one
- a block, such as the one of an `if`, a `map` or a `catch`
- an argument that's handed over before it runs, such as both sides of `?` and the right side of `&&`, `||` and `??`
- all of a file, outside of those

So `a ? b ! c` adds 2, and the file above has 6. It doesn't matter how many lines a piece has, and your own `unless` counts as `if` does.

A piece counts once all of its statements have run, apart from the pieces in them. If a `return` or an error always ends it before that, the list says `never got here` with the first line that's missing.

An `if` without an `else` only adds its block, so nobody notices if that always runs. Write a test for that too.

It looks at all code in the folders with the tests, also at files that no test uses. `--least 90` does the same, and ends with exit status 1 if it's less than that.

For other programs, `MADI_COVERAGE` names a file to keep in what ran. Any number of programs can add to it, also at the same time, and `madi coverage` compares it with the code:

```sh
export MADI_COVERAGE=/tmp/ran
madi try shop.madi
madi replay old.gibo shop.madi
unset MADI_COVERAGE
madi coverage /tmp/ran shop.madi    # or a folder, and --short leaves out the list
```

What it knows is about the text of a file. After you change one, only what runs from then on counts for it, so start with a new file. Programs are slower while it's on.

To see what a new version of a module does differently, without writing a test, [record what it goes through](record-and-replay.md#one-module).

### What a file may use

A file of a module only gets the basics in [`Core`](scopes.md#sealed-worlds), such as `List`, `if` and `print`. Whatever else it uses, it asks for in its first line. So one line says what the file can reach:

```
# shop.madi
needs(Web, now)

prices := { | Web.fetch('https://example.com/prices').body }
age := { opened | now - opened }
```

It can ask for anything that isn't in `Core`: objects such as `File`, `Web`, `Environment` or `HTML`, and functions such as `now`, `sleep`, `within`, `random` or `read_line`. Using something else is an error, and [`madi check`](check.md) finds that before the file runs. In a folder each file asks for itself, and what one gets doesn't count for the others. The program that you start with `madi` gets everything.

Whoever uses the module can give it something else, or `Nil` for nothing:

```
shop := use('shop')                                  # What it asks for
shop := use('shop') { Web = pretend_web; now = 5 }   # For a test
shop := use('shop') { print = @log }                 # Also for a word of Core
shop := use('shop') { Web = Nil }                    # An error, since it needs Web
```

Something else makes another module, with variables of its own. Giving it the same things again gets the same one again.

`{ Core = ... }` replaces all of `Core`. To change only a part of it for many files, make one with `Core.with`:

```madi
quiet := Core.with { .print := { args... | Nil } }
```

- **A file can only pass on what it has.** If `shop.madi` uses `net.madi`, and that needs `Web`, then `shop.madi` has to ask for `Web` too. `net.madi` gets the same `Web` as `shop.madi`, also a pretend one.
- **It sees nothing of who uses it,** also with [`needs(Mirror)`](scopes.md#which-files-can-use-it). Pass it what it needs, as in `shop.open(prices)`.
- **It can't change what others use too,** such as adding a method to `List`. The program can.
- **What you hand it, it can use.** A function that writes a file still does that when `shop.madi` calls it, and [an object brings its type](scopes.md#sealed-worlds).

In a program, `needs` only loads the libraries in it right away.

This shows what a file reaches, and catches mistakes. Don't rely on it alone for [code from strangers](limits.md).

### Libraries

A name that isn't defined is also looked for in the library folders. Using `Web` loads `web.madi` from the standard library, and `CodeChange` is in `code_change.madi`. A library makes a name for everyone with `Global.Name := ...` or by defining it at the top of its file. From the files that come with Madi, only the name that the file is for gets out. A folder is a module, so `Check` is what `use` gives for `check/`. If one of its files defines the name itself, as `replay/` does with `Replay`, then it's only that, and everything else in the folder stays private.
