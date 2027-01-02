# Standard library

The library is partly built into the interpreter and partly written in Madi, in [`stdlib/init.madi`](../stdlib/init.madi).

**Values:** [Object](#object) · [Boolean and Nil](#boolean-and-nil) · [Number](#number) · [Decimal](#decimal) · [Money](#money) · [Character](#character) · [String](#string) · [CharacterSet](#characterset) · [Function](#function) · [Error](#error)

**Collections:** [Enumerable](#enumerable) · [Sequence](#sequence) · [List](#list) · [Map](#map) · [Set](#set) · [Heap](#heap) · [Range](#range) · [Comparable](#comparable)

**Data:** [Pattern](#pattern) · [JSON](#json) · [CSV](#csv) · [TOML](#toml) · [YAML](#yaml) · [Markdown](#markdown) · [Date](#date) · [Time](#time) · [Hash](#hash) · [Base64 and Hex](#base64-and-hex) · [Bytes](#bytes) · [Gzip and Zip](#gzip-and-zip) · [Address](#address)

**Outside:** [Printing and reading](#printing-and-reading) · [Arguments](#arguments) · [File](#file) · [Directory](#directory) · [Path](#path) · [Command](#command) · [Container](#container) · [Pipe](#pipe) · [Environment](#environment) · [VirtualMachine](#virtualmachine) · [Random numbers](#random-numbers) · [Token](#token) · [Password](#password) · [Log](#log) · [Web](#web) · [Database](#database) · [Secret](#secret) · [Socket](#socket) · [Connection](#connection) · [DynamicLibrary](#dynamiclibrary) · [GarbageCollector](#garbagecollector)

`Redis`, `Mongo`, `Rabbit`, `MQTT`, `Kafka` and `SqlServer` are in [Databases and queues](services.md).

`Record`, `one_of`, `text_of` and `where` are in [Types](types.md), and `Scope`, `Mirror`, `Madi` and `Core` in [Scopes](scopes.md).

In the tables, `[ ]` around an argument means it can be left out. Many methods come in pairs: `sort` returns a new list and `sort!` changes the list itself.

## Object

Everything has these.

| Method | What it does |
| --- | --- |
| `new(args...)` | Makes one of a type in the library, as in `File.new('a.txt')`. Your own types are made with their fields, or have [a `new` of their own](language.md#other-ways-to-make-one) |
| `do { ... }` | Runs the block with this object as `SELF`, and returns the object |
| `extend { ... }` | Adds methods to a type, see [Methods for types that are there already](language.md#methods-for-types-that-are-there-already) |
| `clone` | A copy. For strings, lists and maps it has the same contents |
| `is?(type)`, `ancestor?(type)` | Whether this comes from the type |
| `parent`, `parents`, `ancestors` | Where it comes from |
| `==`, `!=` | Equality. Compares identity unless the type has its own |
| `same_object?(other)` | Whether both are the very same object, so that a change to one is a change to the other. Two lists with the same items are equal, but not the same object |
| `in?(list)` | Whether it's in the list |
| `nil?` | `True` only for `Nil` |
| `to(other)` | A [Range](#range) |
| `toString`, `toCode` | Text to show, and text that looks like code. In something that has itself, such as two records that have each other, it's `...` the second time |
| `_CLASS` | The name of its type |
| `_id` | A number for this object, counted from 1 in the order they're asked for. Integers and characters get copied, so the same one can have different ids |
| `_slots` | The names of its own slots, in the order that they were added in |
| `_retrieve(name)` | A slot of this object or its parents, without calling it. `Nil` if there's none |

## Boolean and Nil

`True`, `False` and `Nil`. They have `not?` and `toString`. `Nil` doesn't have `not?`. `Boolean.read(text)` reads `true`, `false`, `yes` and `no`.

`value ||| other` gives `other` if the value is `Nil`.

## Number

A `Number` is either an `Integer`, which is exact up to 64 bits, or a `Float`. Mixing the two gives a `Float`.

```madi
7 / 2                   # => 3.5
7 // 2                  # => 3
7 % 2                   # => 1
1 + 0.5                 # => 1.5
2.5.round               # => 3
5 == 5.0                # => True
3.14159.toString(0, 2)  # => '3.14'
```

| Method | What it does |
| --- | --- |
| `+` `-` `*` `/` `//` `%` | `/` always gives a `Float`. `//` rounds down |
| `**` | Power. Exact for whole numbers, and a `Float` if the exponent is negative |
| `<` `>` `<=` `>=` `<=>` `==` | Compare |
| `abs`, `negate` | |
| `round`, `floor`, `ceil` | The nearest whole number, the one below and the one above, as an `Integer`. A half rounds away from 0 |
| `round(decimals)` | Keeps that many decimals, as a `Float` |
| `min(other)`, `max(other)`, `clamp(min, max)` | The smaller one, the bigger one, and the nearest that's between both |
| `even?`, `odd?`, `sign` | `sign` is -1, 0 or 1 |
| `sqrt`, `exp`, `log`, `log(base)` | `log` is the natural logarithm |
| `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `y.atan2(x)` | Angles are in radians. `Number.pi` is half a turn |
| `times { i \| }` | Runs the block that many times, with the numbers from 0 |
| `to(until, step)` | A [Range](#range) with steps |
| `succ` | One more |
| `between?(min, max)` | Includes both ends |
| `integer?`, `finite?`, `inf?` | Whether it's a whole number, one with an end, or infinite, such as what `'inf'.toNumber` gives |
| `toString([width, decimals])` | With arguments, at least that wide and rounded to that many decimals |
| `with_commas([decimals])` | Text such as `'1,234.50'` |
| `Integer.read(text)`, `Number.read(text)` | Reads a number, or raises an error |
| `to_base(base)`, `Integer.read(text, base)` | Writes and reads a whole number in another base from 2 to 36, such as 16 for hexadecimal |
| `bit_and(other)`, `bit_or(other)`, `bit_xor(other)`, `bit_not` | Works on the 64 bits of an `Integer` |
| `shift_left(by)`, `shift_right(by)` | Moves the bits. What doesn't fit on the left is an error |

An `Integer` that doesn't fit in 64 bits is an error, and so is dividing by zero. `Float.infinity` is the largest number there is. Positions and counts have to be `Integer`s, so use `//` to work them out.

```madi
2 ** 10                 # => 1024
9.sqrt                  # => 3.0
(-1).sqrt               # Error: There is no square root of -1
1234.5.with_commas      # => '1,234.50'
255.to_base(16)         # => 'ff'
Integer.read('ff', 16)  # => 255
6.bit_and(3)            # => 2
```

The last digit of `sin`, `log` and similar functions can differ between computers. Round what you print if a recording has to replay on another one.

## Decimal

A `Float` can't be exactly 0.1, so `0.1 + 0.2` is `0.30000000000000004`. A `Decimal` is the number that's written there. `decimal` makes one from any number:

```madi
0.1.decimal + 0.2                   # => 0.3.decimal
0.1 + 0.2 == 0.3                    # => False
rate := Decimal.read('8.250')
(rate * 2).toString                 # => '16.5'
rate == 8.25                        # => True
10.decimal.divide(3, 2)             # => 3.33.decimal
10.decimal / 3                      # Error: Dividing a Decimal may never end
(0.1 + 0.2).decimal                 # Error: 0.30000000000000004 isn't exact
```

Together with another number, the result is a `Decimal` again. It's never rounded unless you ask for it. One has up to 18 digits, and what needs more is an error.

| Method | What it does |
| --- | --- |
| `number.decimal`, `Decimal.read(text)` | A `Float` with more than 15 digits is an error, since it was worked out and isn't exact anymore. Round it first, or write a long one as text |
| `+` `-` `*` | With a `Decimal` or any number |
| `divide(by, decimals)` | The nearest one with that many decimals |
| `round(decimals)` | A half rounds away from 0 |
| `round`, `floor`, `ceil` | An `Integer` |
| `<`, `==` and the others, `abs`, `negate`, `sign` | |
| `toNumber` | An `Integer` or a `Float` |
| `toString([width, decimals])`, `with_commas([decimals])` | As for a [Number](#number). Without `decimals`, all that it has |

It's a [record](types.md#records), so it can be the type of a field. [JSON](#json) writes it as text, so that nobody reads it as a `Float`, and reads text and numbers.

## Money

An amount of one currency, which is always a whole number of cents, or of whatever its smallest unit is:

```madi
price := 19.99.usd
price * 3                           # => 59.97.usd
(price * 0.0825).toString           # => '$1.65'
10.usd.split(3)                     # => [3.34.usd, 3.33.usd, 3.33.usd]
[price, 5.usd].sum                  # => 24.99.usd
price + 5.eur                       # Error: Cannot add USD and EUR
price.convert(0.85, 'EUR')          # => 16.99.eur
Money.new(1234.5, 'SEK').toString   # => 'SEK 1,234.50'
Money.read('$4.50')                 # => 4.5.usd
4.505.usd                           # Error: 4.505 is too exact for USD
```

`usd`, `eur`, `gbp`, `jpy`, `krw`, `inr`, `cny`, `cad`, `aud` and `chf` make it from a number. For others there's `Money.new` with the code of [ISO 4217](https://en.wikipedia.org/wiki/ISO_4217). It knows how many decimals each one has, such as none for `krw`.

| Method | What it does |
| --- | --- |
| `Money.new(amount, currency)` | |
| `Money.read(text[, currency])` | Reads `$4.50`, `4.50 USD` or `USD 4.50`, also with commas as in `1,234.50`. With a currency, `4.50` is enough |
| `Money.in(currency)` | The type for only that currency |
| `+`, `-` | With the same currency |
| `*`, `/` | With a number. Rounds to the nearest cent, and a half away from 0. Money divided by money is how often it fits |
| `split(count)` | A list of parts that are as equal as possible, and add up to all of it |
| `convert(rate, currency)` | The rate is what one of this currency costs there |
| `amount`, `currency`, `units` | A `Decimal`, the code, and the number of cents |
| `<`, `==` and the others, `abs`, `negate`, `sign` | Comparing two currencies is an error, but `==` is `False` |

A total starts with money too. `[].sum` is 0, so use `reduce` if there may be nothing:

```madi
cart := []
total := cart.reduce(0.usd) { sum, price | sum + price }
total.toString                      # => '$0.00'
```

If everything has one currency, say so in the type. It then reads amounts without one, from a form or from [JSON](#json), and [`madi try`](try.md) doesn't try others:

```madi
Dollars := Money.in('USD')
Item := type { name : String; price : Dollars }
Item { name = 'Tea'; price = 5.eur }        # Error: price of Item must be a Money with USD as its currency
JSON.read('{"name": "Tea", "price": 4.5}', Item).price      # => 4.5.usd
```

JSON has it as text such as `4.50 USD`.

## Character

One character, written as `0ca` or `0c마`. It's a code point of Unicode, so what looks like one letter can be [more than one](limits.md#text).

```madi
0ca < 0cb               # => True
0cc - 0ca               # => 2
(0ca + 2).toString      # => 'c'
0c7.digit?              # => True
0c가 + 1                # => 0c각
```

`digit?`, `letter?` and `space?` ask what kind it is. Letters are a to z and A to Z.

## String

A string is a [Sequence](#sequence) of characters. It never changes, just as a number doesn't: `++=` gives the variable a new one, and another name for the old one keeps what it had.

```madi
'hello'.uc                          # => 'HELLO'
'hello'.replace('l', 'L')           # => 'heLLo'
'a,b,c'.split(',')                  # => ['a', 'b', 'c']
['a', 'b'].join(', ')               # => 'a, b'
'hello'.position('l')               # => 2
'hello'.has?('ell')                 # => True
' two  words '.words                # => ['two', 'words']
'size=9'.after('=')                 # => '9'
'hello'.slice(1, 3)                 # => 'ell'
'  hi '.trim                        # => 'hi'
'5'.justifyRight(3)                 # => '  5'

tea := 'chai'
same := tea
tea ++= ' latte'
[tea, same]                         # => ['chai latte', 'chai']
tea.trim!                           # Error: A text never changes. Give the variable a new one, as in text = text.trim
```

| Method | What it does |
| --- | --- |
| `size` | |
| `at(position[, default])` | The character there, or else `Nil` or the default. Negative positions count from the end |
| `slice(start[, length])` | Part of the string, see [Sequence](#sequence) |
| `++`, `++=` | Joins. `text ++= more` is `text = text ++ more`, and takes no longer when the text is long |
| `**` | Repeats |
| `split(separator)` | A list of the parts between the separators |
| `each(separator[, max]) { part \| }` | Goes over the parts, splitting at most `max` times |
| `position(what[, start])` | Where a string, a character or anything in a `CharacterSet` is, or `Nil` |
| `find(what)`, `find { character \| }` | What's there, or `Nil`. That's most useful with a `CharacterSet`, as in `'ab1'.find(digits)` |
| `has?(what)`, `count(what)` | Whether it's in there, and how often |
| `before(separator)`, `after(separator)` | What's in front of or behind the first one. Without one, everything and nothing |
| `words`, `lines` | A list of what's between spaces, or of the lines |
| `startsWith(text)`, `endsWith(text)` | Also with a character |
| `replace(from, to)` | Replaces all of them |
| `trim`, `trimLeft`, `trimRight` | Removes spaces, tabs and new lines |
| `uc`, `lc`, `cap` | Upper case, lower case, and only the first letter. For the letters of all languages, so `'straße'.uc` is `'STRASSE'` |
| `justifyLeft(width)`, `justifyRight(width)`, `justifyCenter(width)` | Fills up with spaces |
| `toInteger`, `toNumber` | The number, or `Nil` if it isn't one. A whole number that doesn't fit in 64 bits is an error. `toInteger(16)` reads another [base](#number) |
| `toCharacterSet` | |
| `bytes`, `String.from_bytes(list)` | A list of whole numbers from 0 to 255, and the other way around |
| `<=>`, `<` and the others | Compare |

`Newline` is a string with a new line. For the character, write `0c\n`.

Sizes and positions count characters, no matter how many bytes they have. Text is kept in UTF-8:

```madi
'마디'.size                         # => 2
'마디'.reverse                      # => '디마'
'마디'.position('디')               # => 1
'é!'.bytes                          # => [195, 169, 33]
String.from_bytes([195, 169])       # => 'é'
```

A string can hold any bytes, such as those of a picture. Each one that isn't part of a character counts as one, and stays the same when you take the string apart, join it or write it to a file.

## CharacterSet

Made from a string, where `-` is for a range:

```madi
digits := '0-9'.toCharacterSet
digits.has?(0c5)                    # => True
digits.has?('123')                  # => True
'ab1'.position(digits)              # => 2
(digits + 'a-f').toString           # => '0-9a-f'
digits.negate.has?(0c5)             # => False
```

For a type of text with only some characters, there's [`text_of`](types.md#text-with-text_of).

`+`, `+=`, `-` and `-=` add and remove characters. `has?` with a string asks about all of its characters.

## Function

To use these, get the function with `@` first, as in `@hello.signature`, since its name alone calls it.

| Method | What it does |
| --- | --- |
| `+` | A new function with the cases of both |
| `+=` | Adds cases to the name on the left |
| `minimum_argument_size`, `maximum_argument_size` | How many arguments it takes |
| `signature` | A list with the `name` and `check` of each argument |
| `result` | The type after its [`->`](types.md#results), or `Object` if it can give anything |
| `last_argument` | The one that collects the rest, or `Nil` |
| `functions` | Its cases, if it has more than one |

`MadiFunction`, `CFunction` and `GenericFunction` are functions written in Madi, functions written in C, and functions with many cases.

## Error

```madi
e := Error.new('no tea left')
e.message                           # => 'no tea left'
raise(e)                            # Error: no tea left
```

`raise` takes an error or a string. [Errors](language.md#errors) shows how to rescue them.

## Enumerable

For everything with an `each`: strings, lists, ranges, and your own types with `type(Enumerable) { ... }`.

```madi
[4, 8, 2].keep { v | v > 3 }                    # => [4, 8]
[4, 8, 2].reduce { a, v | a + v }               # => 14
[4, 8, 2].sum                                   # => 14
['bird', 'ox', 'bee'].sort_by { a | a.size }    # => ['ox', 'bee', 'bird']
['bird', 'ox'].max { a, b | a.size <=> b.size } # => 'bird'
1.to(4).any?(3)                                 # => True
1.to(5).partition { n | n.odd? }                # => [[1, 3, 5], [2, 4]]
```

| Method | What it does |
| --- | --- |
| `map { v \| }` | A list of what the block returns |
| `keep`, `reject` | A list with only, or without, the items that match |
| `find` | The first item that matches, or `Nil` |
| `any?`, `has?`, `all?` | Whether any or all of them match |
| `reduce([start]) { a, v \| }` | Combines the items one by one |
| `count` | How many match |
| `sum`, `sum { v \| }` | The total of the items, or of what the block returns, for anything with a `+`. 0 if there are none |
| `mean`, `median` | The average and the number in the middle. `Nil` if there are none |
| `max_by { v \| }`, `min_by { v \| }` | The item with the highest or lowest value from the block |
| `sort_by { v \| }` | Sorted by what the block returns for each item |
| `partition { v \| }` | Two lists, with the items that match and the others |
| `flat_map { v \| }` | One list with the items of all lists that the block returns |
| `take_while { v \| }`, `drop_while { v \| }` | The items before the first one that doesn't match, or that one and all after it |
| `group { v \| }` | A [Map](#map) of lists, with what the block returns as the key |
| `unique` | A list without repeated items |
| `max`, `min` | With `<=>`, or with a block that compares two items. `Nil` if there are none |
| `sort` | A sorted list. Equal items keep their order. Takes a block too |
| `toList`, `toString` | |

`keep`, `reject`, `partition`, `find`, `count`, `any?`, `has?` and `all?` take either a value or a block that returns `True` or `False`.

## Sequence

What `String` and `List` have in common, on top of `Enumerable` and `Comparable`.

| Method | What it does |
| --- | --- |
| `each { v \| }`, `each { i, v \| }` | With two arguments, the block also gets the position |
| `size`, `first`, `last` | |
| `first(n)`, `last(n)` | A list of the first or last ones, or all if there are fewer |
| `position(value)`, `position { v \| }` | Where the first item is that matches, or `Nil` |
| `pick { limit \| }`, `shuffle { limit \| }` | A random item, and a random order. The block returns a whole number below the limit, so use [`random`](record-and-replay.md#words-in-a-recorded-program): `list.pick { n \| random(n) }` |
| `rest` | Everything but the first item |
| `limit(n)`, `offset(n)` | The first n items, or everything after them. `limit(-n)` leaves out the last n, and `offset(-n)` is only those |
| `at(position[, default])` | The item there. If there's none, it gives the default, or `Nil` without one |
| `slice(start[, length])` | A part, or everything from there on without a length. A negative start counts from the end, and a negative length says how many to leave out there, so `slice(1, -1)` has neither the first nor the last |
| `slice(range)` | Both ends of the range are included, as in `slice(1.to(3))` |
| `reverse` | |
| `++`, `**` | Join and repeat |
| `push!(v)`, `pop!` | Add and take from the end |
| `unshift!(v)`, `shift!` | Add and take from the front |
| `map! { v \| }`, `fill!(v)`, `sort!`, `reverse!` | Change the items |
| `limit!`, `offset!`, `rest!`, `slice!` | Keep only a part |
| `swap!(i, j)`, `clear!` | |

The ones with a `!` aren't for a `String`, which never changes. `push!`, `unshift!`, `fill!` and `map!` return the sequence, so calls can follow each other.

## List

```madi
list := [1, 2, 3]
list(0)                             # => 1
list.at(-1)                         # => 3
list.at(9)                          # => Nil
list(0) = 5
list.push!(4).push!(6)              # => [5, 2, 3, 4, 6]
list.at(9, 0)                       # => 0
list.slice(1, 2)                    # => [2, 3]
list.slice(3)                       # => [4, 6]
list.remove!(0)                     # => 5
list.insert!(1, 9)
list                                # => [2, 9, 3, 4, 6]
```

| Method | What it does |
| --- | --- |
| `set!(position, value)` | The same as `list(position) = value`. The position right after the last item adds one, and anything past that is an error |
| `set!(start, length, list)` | Replaces that part with the items of the list, which can be more or fewer. The length is the same as in `slice` |
| `insert!(position, value)`, `remove!(position)` | `remove!` returns what was there. Removing an item that isn't there is an error |
| `join([separator])` | One string from all of the items |
| `flatten([levels])` | A list with the items of the lists in it |
| `chunk(size)` | Lists of that size. The last one can be shorter |
| `zip(other)` | Lists of two, with an item from each |
| `==`, `<=>` | Compare item by item |

## Map

Values under keys. A key is a string, a number, a character, `True`, `False`, or a list or [record](types.md) of those. The keys stay in the order in which they were added.

```madi
ages := Map.new
ages.set!('Ann', 31)
ages('Bo') = 25
ages('Bo') += 1
ages.at('Bo')                       # => 26
ages.at('Cy')                       # => Nil
ages.at('Cy', 0)                    # => 0
ages.keys                           # => ['Ann', 'Bo']

sum := 0
ages.each { name, age | sum += age }
sum                                 # => 57

seen := Map.new([['tea', 1]])
['tea', 'milk'].each { w | seen.update!(w, 0) { n | n + 1 } }
seen.pairs                          # => [['tea', 2], ['milk', 1]]

Place := type { row : Integer; column : Integer }
board := Map.new
board.set!(Place { row = 2; column = 3 }, 'rook')
board.at(Place { row = 2; column = 3 })    # => 'rook'
```

| Method | What it does |
| --- | --- |
| `Map.new(pairs)` | A map from a list of lists with a key and a value |
| `at(key[, default])`, `set!(key, value)` | `at` gives `Nil` or the default if there's nothing |
| `as(type)` | The map seen as [a type with fields](types.md#the-same-data-as-another-type). A change to one is a change to the other |
| `has?(key)`, `remove!(key)` | `remove!` returns what was there |
| `update!(key, default) { v \| }` | Replaces a value with what the block returns for it, starting with the default |
| `add_all!(map)` | Adds everything from another map |
| `size`, `keys`, `values`, `pairs` | |
| `each { key, value \| }`, `map { key, value \| }` | |
| `keep { key, value \| }`, `reject { key, value \| }` | A map with only, or without, what matches |
| `==` | Whether both have the same keys and equal values, in any order |
| `clear!` | |

The map keeps its own copy of a key, so changing a string, list or record afterwards doesn't lose what's under it. Records are the same key if they're `==`, so a type with a `==` of its own can't be one. The keys that it returns are frozen. For the other methods of `Enumerable`, use `keys`, `values` or `pairs`.

## Set

Values that are only in it once. It takes the same ones as the keys of a [Map](#map), and keeps their order.

```madi
cells := Set.new([[0, 1], [1, 1]])
cells.has?([1, 1])                  # => True
cells.add!([1, 1]).size             # => 2
cells.remove!([0, 1])               # => [0, 1]
cells.toList                        # => [[1, 1]]
Set.new([1, 2]) == Set.new([2, 1])  # => True
```

| Method | What it does |
| --- | --- |
| `Set.new([items])` | |
| `add!(v)`, `add_all!(items)`, `clear!` | |
| `remove!(v)` | Returns what was removed, or `Nil` if it wasn't there |
| `has?(v)`, `size`, `each`, `toList` | It's `Enumerable` too |
| `+`, `-`, `shared(other)` | Everything from both, what's not in the other, and what's in both |
| `inside?(other)` | Whether the other one has everything that's in this one |

## Heap

For what's next: the soonest job, the nearest place, the cheapest offer. It always knows the smallest value, and is much faster than sorting a list again each time something is added.

```madi
jobs := Heap.by { [name, minute] | minute }
jobs.add!(['water', 5]).add!(['cups', 2])
jobs.first                          # => ['cups', 2]
jobs.add!(['lights', 1])
jobs.pop!                           # => ['lights', 1]
jobs.size                           # => 2
Heap.new([5, 1, 3]).pop!            # => 1
```

| Method | What it does |
| --- | --- |
| `Heap.new([items])` | Goes by the values themselves, with `<=>` |
| `Heap.by { item \| }` | An empty one that goes by what the block returns, such as a number, a time or a list of those. Return `-number` to get the biggest first |
| `add!(v)`, `add_all!(items)`, `clear!` | Those that are the same come out in the order in which they were added |
| `pop!` | Removes the smallest one and returns it, or `Nil` if there's nothing left |
| `first`, `size` | `first` leaves it in, and is `Nil` if there's nothing |
| `each`, `toList` | All of them in order, without removing any. It's `Enumerable` too |

The block runs once for each item, when it's added. So if an item changes later, it stays where it was.

## Range

`from.to(until)`, with both ends included. It's `Enumerable`, and works with anything that has `<=>` and `succ`:

```madi
1.to(4).toList                      # => [1, 2, 3, 4]
3.to(1).toList                      # => []
1.to(3).map { i | i * 10 }          # => [10, 20, 30]
1.to(3).from                        # => 1
0.to(10, 5).toList                  # => [0, 5, 10]
3.to(1, -1).toList                  # => [3, 2, 1]
```

The step is only for numbers. The other end is included if a step lands on it. Two ranges are equal if both ends and the steps are.

## Comparable

Needs `<=>`, and gives `==`, `<`, `>`, `<=`, `>=` and `between?(min, max)`.

```madi
'cat'.between?('ant', 'dog')        # => True
```

## Pattern

A pattern finds, reads and writes records as text. It looks like the text, with a hole for each field. The type says what can be in the holes:

```madi
Order := type { tea : String; count : Integer.from(1) }
order := Order.like('{tea} x{count}')

order.read('green chai x2')     # => Order { tea = 'green chai'; count = 2 }
order.read('green chai x0')     # Error: 'green chai x0' is not like '{tea} x{count}': count has to be an Integer from 1, not '0'
order.write(Order { tea = 'mint'; count = 3 })      # => 'mint x3'
```

| Method | What it gives |
| --- | --- |
| `read(text)` | A record from the whole text, or an error that says what's wrong |
| `fits?(text)` | Whether the whole text can be read |
| `find(text)` | A record for the first place in the text that's like this, or `Nil` |
| `all(text)` | A list with one for each place |
| `replace(text) { record \| ... }` | The text with what the block gives in all of those places |
| `write(record)` | The text for a record. If that wouldn't read as the same one, it's an error |

`find`, `all` and `replace` go past everything that doesn't fit:

```madi
Entry := type { day : Date; level : one_of('INFO', 'ERROR'); message : String }
log := "2026-12-30 INFO started\nrubbish\n2026-12-31 ERROR disk full"
Entry.like('{day} {level} {message}').all(log).map { e | e.message }    # => ['started', 'disk full']

Tag := type { name : text_of('a-zA-Z0-9_') }
tag := Tag.like('#{name}')
tag.all('Tea #green and #hot_tea').map { t | t.name }       # => ['green', 'hot_tea']
tag.replace('Tea #green') { t | "<{t.name}>" }              # => 'Tea <green>'
```

What a hole can have depends on the type of its field:

| Type | In the text |
| --- | --- |
| `String` | Anything up to what comes next, or to the end of the line |
| [`text_of('a-z')`](types.md#text-with-text_of) | As many of these characters as there are |
| `Integer`, `Number` | A whole number, or one with a point, and maybe a `-` in front |
| `Date` | Such as `2026-12-31` |
| `one_of('S', 'M')` | One of these |
| A type of your own | What its [`read`](types.md#reading-from-text) takes |

- Conditions such as `Integer.from(1, 12)`, `where` and `always` have to be true as well. So `{month}/{day}` doesn't find 13/45.
- Numbers and `text_of` are taken whole. With `Integer.from(1, 9)`, `x{n}` finds nothing in `x25`.
- Every hole has at least one character, and a `String` stays in one line.
- There has to be something between two holes.
- A field that isn't in the pattern gets its default. Without one, `like` is an error.
- What's the same in front, such as the `#`, makes finding faster. Without it, a `String` at the start takes all of the line before what comes next.
- Numbers are written without zeros in front. To keep those, use `text_of('0-9', 2)`.
- For parts that can be missing, make a pattern for each way to write it. For parts that repeat, split the text with `%` first and read each one.

## JSON

`JSON.read` returns what's in a text, and `JSON.write` makes a text:

```madi
tea := JSON.read('{"name": "Tea", "prices": [4, 5.5]}')
tea.at('name')                      # => 'Tea'
tea.at('prices').at(1)              # => 5.5
JSON.write(tea)                     # => '{"name":"Tea","prices":[4,5.5]}'
JSON.read('[1, 2')                  # Error: Cannot read JSON at line 1, column 6: it ends too early
```

| JSON | Madi |
| --- | --- |
| `{"a": 1}` | A [Map](#map) |
| `[1, 2]` | A [List](#list) |
| `"text"` | A `String` in UTF-8 |
| `5` | An `Integer`. One that doesn't fit in 64 bits is an error |
| `5.0`, `5e3` | A `Float` |
| `true`, `false`, `null` | `True`, `False`, `Nil` |

`JSON.pretty` writes the same with a line for each part, which is easier to read and to compare:

```madi teas.madi
writeLine(JSON.pretty(Map.new([['name', 'Tea'], ['prices', [4]]])))
```

```console
$ madi teas.madi
{
  "name": "Tea",
  "prices": [
    4
  ]
}
```

### With a type

With a [type](types.md#records), everything is checked, and the result is a record. For lists and maps there's [`List(...)` and `Map(...)`](types.md#lists-and-maps):

```madi
Item := type { name : String; price : Float; note : String? }
Items := List(Item)
Order := type { id : Integer; items : Items }

text := '{"id": 7, "items": [{"name": "Tea", "price": 5}], "paid": true}'
order := JSON.read(text, Order)
order.items.at(0).price             # => 5.0
JSON.write(order)                   # => '{"id":7,"items":[{"name":"Tea","price":5.0,"note":null}]}'

JSON.read('{"id": 7, "items": [{"name": "Tea", "price": "5"}]}', Order)     # Error: items(0).price in the JSON must be a Float, not '5'
JSON.read('{"id": 7, "items": [{"name": "Tea"}]}', Order)                   # Error: Item needs price at items(0)
```

- Names that aren't in the type are left out, such as `paid` here, since services add new ones over time. So a misspelled optional field is always `Nil`.
- A field that's missing gets its default, or `Nil` for a type like `String?`. `null` only fits a type with `?`.
- A `Float` also takes whole numbers, since many programs write 5.0 as `5`. An `Integer` doesn't take `5.0`.
- The error has the place, such as `items(0).price`, in `field`.

With `one_of`, something can be one of several records. The one that has the most of the names fits, and a field with a single choice tells them apart:

```madi
Sold := type { kind : one_of('sold'); tea : String }
Added := type { kind : one_of('added'); tea : String; count : Integer }
Events := List(one_of(Sold, Added))
events := JSON.read('[{"kind": "added", "tea": "chai", "count": 2}, {"kind": "sold", "tea": "chai"}]', Events)
events.map { e | e.is?(Sold) }      # => [False, True]
```

### Types of your own

A type with `from_json` gets the plain value and returns what it means. `to_json` does the opposite. This is also the way to read names that can't be fields, such as `_id`:

```madi
Weight := type {
    grams : Integer
    .from_json := { text : String | Weight { grams = (Number.read(text) * 1000).round } }
    to_json := { | (.grams / 1000).toString(0, 3) }
}
Weights := List(Weight)
JSON.read('["4.5", "2"]', Weights).at(0).grams      # => 4500
JSON.write([Weight { grams = 200 }])                # => '["0.200"]'
```

### With what other types added

`JSON.write` and `JSON.read` are for others, and only have the fields of the type. To store a record and get it back, use `JSON.save` and `JSON.load`, which also have what [other types](types.md#the-same-data-as-another-type) added:

```madi
Article := type { title : String }
Logo := type { alt : String = '' }

tea := Article { title = 'Tea' }
tea.as(Logo).alt = 'A cup'

JSON.write(tea)                     # => '{"title":"Tea"}'
JSON.save(tea)                      # => '{"title":"Tea","alt":"A cup"}'
JSON.load(JSON.save(tea), Article).as(Logo).alt     # => 'A cup'

# No type here knows likes, and it still comes out again
JSON.save(JSON.load('{"title":"Tea","likes":7}', Article))      # => '{"title":"Tea","likes":7}'
```

- A field that had [another name](types.md#fields-with-another-name) once is found with `formerly`, also by `JSON.read`.
- Names that the type doesn't have stay with the record. Another type that has such a name checks its value when it's first used.
- Defaults that nobody changed are left out if they're `Nil`, empty, a number, `True` or `False`.
- A misspelled optional field stays there under its wrong name, since it could belong to a type that isn't loaded.

### Good to know

- The same name twice in one object is an error, although JSON allows it. Programs don't agree on which one counts.
- The names of a map are written in the order in which they were added, which is also how `JSON.read` keeps them, and the fields of a record in the order of the type. So maps that are equal can give different texts. Compare the maps and not the texts.
- The keys of a map have to be strings.
- Functions, characters, infinity and objects without `to_json` can't be written.
- `JSON.replace_strings(text) { s | ... }` replaces strings and names in a text, and leaves everything else exactly as it was.
- Lists and objects can be up to 512 levels deep.

## CSV

What spreadsheets save and open. With a [type](types.md#records), `CSV.read` makes a record from each row, and `CSV.write` makes a text from records:

```madi
Expense := type { day : Date; what : String; unit_price : Number; paid? : Boolean = False }

text := [
    'Day,What,Unit price,Shop'
    '2026-12-30,"Tea, green",4.5,Corner'
    '2026-12-31,Milk,3,Market'
].join("\n")
expenses := CSV.read(text, Expense)
expenses.at(0).what                 # => 'Tea, green'
expenses.sum { e | e.unit_price }   # => 7.5
CSV.write(expenses, ['what', 'unit_price'])     # => "what,unit_price\n\"Tea, green\",4.5\nMilk,3\n"

CSV.read("day,what,unit_price\n2026-12-31,Tea,cheap", Expense)      # Error: Line 2 of the CSV, unit_price: 'cheap' is not a number
CSV.read("day,what\n", Expense)                                    # Error: The CSV has no column for unit_price. It has day, what
```

| Method | What it does |
| --- | --- |
| `CSV.read(text, type)` | A record for each row after the first one, which has the names |
| `CSV.read(text, type) { problem \| ... }` | Leaves out rows with a mistake, and gives their errors to the block |
| `CSV.read(text)` | A map of texts for each row, with the names exactly as they're written |
| `CSV.rows(text)` | A list of texts for each row, also for the first one |
| `CSV.write(rows)` | The text for a list of records or maps, with a first row for the names, or for a list of lists |
| `CSV.write(rows, columns)` | Only these columns, in this order. With a type, all of its fields, also if there are no rows |
| `CSV.separated_by(';')` | A `CSV` with something else between the cells, such as `"\t"` |

To read or write a file, use [`File`](#file), as in `CSV.read(File.read(path), Expense)`.

### Columns and cells

- A column belongs to a field if the names are the same without looking at capital letters, spaces, `_`, `-` and `?`. So `Unit price` is `unit_price`. Other columns are left out, and a misspelled optional one is too.
- A cell is read with [`read`](types.md#reading-from-text) of its type, or with `from_json` if it only has that. `true`, `false`, `yes` and `no` are a `Boolean`, also in capital letters.
- An empty cell is `''` for a `String`, and `Nil` for a type with `?`. For others, the field gets its default, or it's an error if there's none.
- A value is written with `to_json` if it has one, and with `toString` if not. So a price that prints as `$4.50` can be `4.50` in a spreadsheet. `Nil` is an empty cell. A list or a map doesn't fit in one.
- An error has the line of the row in `line` and the field in `field`.

This reads what's right, and says what was wrong with the rest:

```madi
Tea := type { name : String; price : Number }
teas := CSV.read("name,price\nchai,5\ngreen,?\nmint,4", Tea) { problem | writeLine(problem.message) }
teas.map { t | t.name }             # => ['chai', 'mint']
```

### Good to know

- Spreadsheets write `;` between the cells in countries where numbers have a comma, as in `4,50`. `Number` doesn't read those.
- Excel only writes other letters than a to z right if you save as "CSV UTF-8". Text that isn't UTF-8 is an error.
- Empty lines are left out. A row can have fewer cells than there are names, and the rest is empty then. More is an error, unless those are empty.
- `Nil` and `''` both become an empty cell, so a `String?` that was `''` comes back as `Nil`.
- A spreadsheet runs a cell that starts with `=`, `+`, `-` or `@` as a formula. If the text comes from strangers, look for those before you write it.

## TOML

For settings that people write, see [toml.io](https://toml.io). With a [type](types.md#records), `TOML.read` checks everything and makes a record, as [JSON](#json) does:

```madi
Server := type { port : Integer.from(1, 65535) = 8080; read_only? : Boolean = False }
Settings := type { name : String; opened : Date?; server : Server = Server { } }

text := [
    'name = "Tea shop"      # What it says at the top'
    'opened = 2026-12-31'
    ''
    '[server]'
    'read-only = true'
].join("\n")
settings := TOML.read(text, Settings)
settings.name                       # => 'Tea shop'
settings.server.read_only?          # => True
settings.server.port                # => 8080

TOML.read("[server]\nprt = 80", Settings)      # Error: server.prt in the TOML isn't a field of the type Server, which has port, read_only?
TOML.read('name = Tea', Settings)               # Error: Cannot read TOML at line 1, column 8: expected a value. Text needs quotes around it
```

| Method | What it does |
| --- | --- |
| `TOML.read(text, type)` | A record. A name that the type doesn't have is an error, so that a misspelled setting is found |
| `TOML.read(text, type) { name \| ... }` | Leaves such names out, and gives where they are to the block |
| `TOML.read(text)` | A [Map](#map) with all of it |
| `TOML.write(value)` | The text for a record or a map |

- `read-only` and `read_only` are both for the field `read_only?`, since many programs write names in the first way.
- A date is a [`Date`](#date), and one with a time and an offset such as `Z` a [`Time`](#time). Without an offset it's nowhere in particular, so it stays text, such as `'2026-12-31T09:30'`. So does a time without a date.
- `inf` is a `Float`, but Madi has nothing for `nan`, so that's an error.
- Writing leaves out what's `Nil`, since TOML has no word for that. It doesn't keep comments, so don't write to a file that people write in too.
- This is TOML 1.1. `make standard` compares it with the tests of the TOML project.

## YAML

Reads YAML 1.2, which many other programs have their settings in. It works as [TOML](#toml) does, also with a type:

```madi
YAML.read("name: Tea shop\nopen: [mon, tue]").at('open')        # => ['mon', 'tue']

Job := type { name : String; steps : List(String) }
YAML.read("name: build\nsteps:\n  - make\n  - test", Job).steps     # => ['make', 'test']
YAML.read("name: build\nsteps: make", Job)                       # Error: steps in the YAML must be a List where each is a String, not 'make'
YAML.read("a: 1\n  b: 2")                                        # Error: Cannot read YAML at line 2: a name with a : in the middle of a text
```

| Method | What it does |
| --- | --- |
| `YAML.read(text)` | A map, a list or a plain value |
| `YAML.read(text, type)` | A record. A name that the type doesn't have is an error |
| `YAML.read(text, type) { name \| ... }` | Leaves such names out, and gives where they are to the block |
| `YAML.read_all(text)` | A list, for a text with several documents and `---` between them |

- `no` and `off` are text, and only `true` and `false` are something else. Names are always text, also `200`. A date is text, unless the type says `Date`.
- Names with `&` and `*`, and `<<`, work. Tags such as `!Ref` and names that are lists are errors.
- There's no writing. Programs that read YAML also read JSON.

## Markdown

Makes HTML from text that people write, as in [CommonMark](https://commonmark.org). It also has what GitHub adds: tables, tasks, `~~crossed out~~` text, and links without brackets:

```madi
Markdown.to_html('*Tea* & [more](/all)')        # => "<p><em>Tea</em> &amp; <a href=\"/all\">more</a></p>\n"
Markdown.to_html('<script>steal()</script>')    # => "<p>&lt;script&gt;steal()&lt;/script&gt;</p>\n"

HTML.part { div { add(Markdown.tree('- Green tea')) } }     # => '<div><ul><li>Green tea</li></ul></div>'
```

| Method | What it does |
| --- | --- |
| `Markdown.to_html(text)` | The HTML. The text can be from anyone, see below |
| `Markdown.tree(text)` | The same for [`add`](html.md#parts-to-use-again) in a page |
| `Markdown.trusted.to_html(text)` | HTML in the text becomes a part of the page, and links can go anywhere. Only for text from people who may do everything there |

- **Without `trusted`, HTML in the text shows as it's written,** and links that would run something, such as `javascript:`, are only text.
- Code in ` ```js ` gets the class `language-js`, which is what scripts that color it look for.
- Lists and quotes can be 100 deep. More than that is text.
- `make standard` compares it with the examples of CommonMark.

A [website](websites.md) has the word `Markdown` too, as in `body { add(Markdown.tree(note)) }`.

## Date

A day without a time. It's a [record](types.md#records), so it can be the type of a field, and [JSON](#json) reads and writes it as text.

```madi
due := Date.new(2026, 12, 31)
(due + 1).toString                  # => '2027-01-01'
due - Date.read('2026-12-25')       # => 6
due.weekday_name                    # => 'Thursday'
due.add_months(2).toString          # => '2027-02-28'
Date.new(2026, 2, 30)               # Error: February 2026 has no day 30
```

| Method | What it does |
| --- | --- |
| `Date.new(year, month, day)`, `Date.read(text)` | |
| `year`, `month`, `day` | |
| `month_name`, `weekday_name` | In English |
| `weekday` | From 1 for Monday to 7 for Sunday |
| `+`, `-` | Moves by days, as in `+ 1` or `+ 1.d`. A date minus a date is the number of days |
| `add_months(n)` | Keeps the day, or takes the last one of a shorter month |
| `leap_year?`, `days_in_month` | |
| `number`, `seconds` | Days and seconds since January 1st of 1970 |
| `at(clock, zone)` | The [Time](#time) when clocks in a time zone show something, as in `due.at('09:30', 'Asia/Seoul')` |
| `<`, `==` and the others, `to` | Compare, and make a [Range](#range) of days |

For dates that are written in another way, `Date.like` makes a [pattern](#dates-and-times-in-text).

## Duration

A length of time. Any number makes one:

| Written | |
| --- | --- |
| `200.ms` | Thousandths of a second |
| `3.s` | Seconds |
| `5.min` | Minutes. `5.min(3)` is still the [smaller number](#comparable) |
| `1.5.h` | Hours |
| `2.d` | Days of 24 hours |

```madi
(1.min + 30.s).toString             # => '90s'
60.s == 1.min                       # => True
2.h / 30.min                        # => 4.0
1.5.min.seconds                     # => 90.0
[3.s, 1.min, 200.ms].max.toString   # => '1min'
```

`+` and `-` take another one, `*` and `/` a number. A length divided by another says how often it fits. It keeps the unit it was written with, and a sum has the smaller one of both. `amount` and `unit` are its fields.

[`within`](language.md#the-first-one-or-not-too-long) needs one. `sleep` and [`every`](record-and-replay.md#words-in-a-recorded-program) take one or a number of seconds. A `Time` can move by one, and a `Date` too if it's whole days. [CSS](css.md#values) has the same ones.

## Time

A moment. Neither `Time` nor `Date` looks at a clock, so a replay gets the same ones. `Time.at(now)` is the time that it is, and `Time.at(now).date` is today.

```madi
start := Time.at(1798513656)
start.toString                      # => '2026-12-29 03:07:36'
start.date.weekday_name             # => 'Tuesday'
(start + 90).clock                  # => '03:09:06'
start.in('Asia/Seoul').toString     # => '2026-12-29 12:07:36'
Time.read('2026-12-29T12:07:36+09:00') == start     # => True
```

| Method | What it does |
| --- | --- |
| `Time.at(seconds)` | The seconds are those since the start of 1970. A second argument is how many seconds the clocks there are ahead of UTC |
| `in(zone)` | The same moment on the clocks in a [time zone](#time-zones) |
| `Time.read(text)`, `Time.read(text, zone)` | Reads text as in ISO 8601. If it doesn't end with `Z` or an offset such as `+09:00`, it needs a time zone |
| `iso` | Writes such text. [JSON](#json) has it like this too |
| `date`, `hour`, `minute`, `second` | What calendars and clocks show there |
| `clock` | Text such as `'09:05:00'` |
| `seconds`, `offset`, `zone` | Its fields. The zone is `Nil` for a time that only has an offset |
| `+`, `-` | Moves by seconds or a [length of time](#duration). A time minus a time is the seconds between them |
| `<`, `==` and the others | Compare the moments, no matter where they are |

### Time zones

They have names such as `Asia/Seoul`, `Europe/Berlin` and `UTC`. `Time.zones` lists all of them. Madi brings its own [data](https://www.iana.org/time-zones), so they're the same on every computer. Text such as `+09:00` works as well.

```madi
tea := Date.new(2026, 3, 7).at('09:00', 'America/New_York')
tea.iso                             # => '2026-03-07T09:00:00-05:00'
(tea + 1.d).iso                     # => '2026-03-08T10:00:00-04:00'
(tea.date + 1).at('09:00', tea.zone).iso    # => '2026-03-08T09:00:00-04:00'
Time.at(0).in('KST')                # Error: There is no time zone 'KST'
```

- `1.d` is always 24 hours. For the same time on another day, move the date.
- When summer time starts, clocks skip an hour. A time in there is as much later, so 2:30 is 3:30. When it ends, an hour is there twice, and it's the first one.
- JSON keeps the offset, but not the name of the zone. If you need that for later, such as for something that repeats, keep it in a field of its own.
- `VirtualMachine.time_zone` is the name of the one that this computer has.

### Dates and times in text

`Date.like` and `Time.like` take what the text looks like, with a hole for each part, as other [patterns](#pattern) do:

```madi
german := Date.like('{day}.{month}.{year}')
german.read('31.12.2026').toString  # => '2026-12-31'
german.write(Date.new(2027, 1, 5))  # => '05.01.2027'
german.read('31.11.2026')           # Error: '31.11.2026' is not like '{day}.{month}.{year}': November 2026 has no day 31

here := Time.like('{short_month} {plain_day}, {plain_hour12}:{minute} {am_pm}', 'America/New_York')
here.write(Time.at(1798513656))     # => 'Dec 28, 10:07 PM'
```

They have `read`, `write`, `fits?`, `find`, `all` and `replace`. A time zone after the text says where the clocks are. Without one, reading needs an `{offset}`.

| Hole | |
| --- | --- |
| `year`, `short_year` | `2026` and `26`, which is from 1969 to 2068 |
| `month`, `day` | Two digits |
| `month_name`, `short_month` | `December`, `Dec` |
| `weekday_name`, `short_weekday` | `Thursday`, `Thu`. When reading, it has to be the right one |
| `hour`, `minute`, `second` | Two digits. Those that are missing are 0 |
| `hour12`, `am_pm` | From `01` to `12`, and `AM` or `PM` |
| `millisecond` | Three digits |
| `offset`, `short_offset` | `+09:00`, `+0900`. Reading takes both, and `Z`, `GMT` and `UTC` |
| `zone` | A short name such as `KST`, only for writing |
| `plain_month`, `plain_day`, `plain_hour`, `plain_hour12` | Without a zero in front. When reading, that's always fine |

## Hash

A hash is a short text that stands for a longer one. Whoever changes the long one gets another hash.

```madi
Hash.sha256('tea')          # => 'a9f74d1ec36ebdeb2da3f6e5868090cd2a2d20b3dcca7b62f60304b1d3d9ef42'
```

With a key it's a signature, which only someone with the same key can make. Services send one with a webhook, so that you know it's from them:

```madi
body := '{"action":"opened"}'
header := 'sha256=' ++ Hash.hmac(body, 'our key')
Hash.signed?(body, 'our key', header.after('='))        # => True
Hash.signed?(body, 'another key', header.after('='))    # => False
```

| Method | What it does |
| --- | --- |
| `sha256(text)` | The SHA-256 of the bytes, as 64 hexadecimal digits |
| `hmac(text, key)` | The HMAC with SHA-256, written the same way |
| `signed?(text, key, signature)` | Whether the signature is right. It can be hexadecimal or Base64. Check the body as it came, before `JSON.read` |
| `same?(a, b)` | Whether two texts are the same. It takes as long for a nearly right one, so nobody can find out a token by trying. `==` doesn't |

Other programs can need another hash, such as a database that checks a password. These give bytes instead of hexadecimal, and `kind` is `'sha256'`, `'sha512'`, `'sha1'` or `'md5'`. The last two aren't safe anymore, and only there for old protocols:

| Method | What it does |
| --- | --- |
| `digest(kind, text)` | The hash |
| `hmac_bytes(kind, text, key)` | The HMAC |
| `pbkdf2(kind, password, salt, rounds)` | The HMAC of the salt, over and over, as SCRAM asks for |

These are too fast for the passwords of people. Someone who gets a list of such hashes can try billions of passwords a second. [`Password`](#password) is for those.

## Base64 and Hex

Bytes as plain letters:

```madi
Base64.write('마디')                 # => '66eI65SU'
Base64.read('dGVh')                 # => 'tea'
Hex.write('tea')                    # => '746561'
Hex.read('74656')                   # Error: '74656' is not hexadecimal
```

`Base64.write_url` uses `-` and `_`, and has no `=` at the end, so it can go into a web address. `Base64.read` takes both kinds.

## Bytes

Numbers in bytes, for files and messages that aren't text. The bytes themselves are in a string, which can hold any:

```madi
out := Bytes.writer.number!(258, 4).float!(0.5, 8).add!('green').number!(0, 1)
out.toString.bytes.limit(5)         # => [0, 0, 1, 2, 63]

in := Bytes.reader(out.toString)
in.number!(4)                       # => 258
in.float!(8)                        # => 0.5
in.until!(String.from_bytes([0]))   # => 'green'
in.done?                            # => True
in.number!(2)                       # Error: The data ends too early
```

| `Bytes.` | What it does |
| --- | --- |
| `reader(data)`, `writer` | The first byte of a number is the biggest part of it, as in most messages |
| `little_reader(data)`, `little_writer` | It's the smallest part |
| `size(text)` | How many bytes a text has. `text.size` counts characters |
| `xor(a, b)` | Takes two with as many bytes, and a bit is 1 if only one of them has it |
| `to_utf16(text)`, `from_utf16(data)` | Text as Windows keeps it, with the smaller byte of each first |

| A reader has | |
| --- | --- |
| `number!(count)`, `signed!(count)` | A whole number with 1 to 8 bytes. Only `signed!` gives one below 0, except that with 8 bytes both do, since an Integer can't be bigger |
| `float!(count)` | One with 4 or 8 bytes |
| `take!(count)`, `rest!`, `until!(end)` | The next bytes, all that are left, or those before the end, which it goes past |
| `skip!(count)`, `left`, `done?` | |

A writer has `number!(n, count)`, `float!(n, count)` and `add!(text)`, which can follow each other, and `toString` with all of it.

## Gzip and Zip

Makes data smaller and back again, in memory:

```madi
packed := Gzip.write('green tea ' ** 100)
packed.size < 60                    # => True
Gzip.read(packed).size              # => 1000
Gzip.read('green tea')              # Error: Cannot read this as gzip: it isn't
```

A zip has several files in it, and is a [Map](#map) of their names and contents here. This packs a folder and unpacks it somewhere else:

```madi
Directory.temporary { folder |
    teas := folder.directoryNamed('teas/green')
    teas.create!
    File.write(teas.path ++ '/sencha.txt', 'steamed')

    files := Map.new
    folder.all_files.each { f | files.set!(f.path.after(folder.path ++ '/'), File.read(f.path)) }
    File.write(folder.path ++ '/teas.zip', Zip.write(files))

    Zip.read(File.read(folder.path ++ '/teas.zip')).each { name, data |
        path := Path.join(folder.path, 'copy', name)
        Directory.new(Path.folder(path)).create!
        File.write(path, data)
    }
    File.read(folder.path ++ '/copy/teas/green/sencha.txt')
}                                   # => 'steamed'
```

| Method | What it does |
| --- | --- |
| `Gzip.write(data)`, `Zip.write(files)` | The packed bytes |
| `Gzip.read(data[, most])` | What was packed. If that's more than `most` bytes, it's an error, since a small file can hold a huge one. Usually that's 256 MB |
| `Zip.read(data[, most])` | A map with the files, where `most` is for all of them together |

- Data that's broken is an error, and so is a name in a zip that leads out of the folder, such as `../secrets.txt`. So names are safe to use as above.
- The same data always gives the same bytes, so there's no time in them. Zips don't keep who may run a file, or folders that are empty.
- Zips with a password are an error, and so are those packed in ways other than the usual one.

## Address

A web address, taken apart:

```madi
page := Address.read('https://example.com/teas/green%20tea?size=2#top')
page.host                           # => 'example.com'
page.parts                          # => ['teas', 'green tea']
page.at('size')                     # => '2'
page.set('size', 5).toString        # => 'https://example.com/teas/green%20tea?size=5#top'
page.follow('../about').toString    # => 'https://example.com/about'

shop := Address.read('https://example.com/shop')
shop.add('mint & lime').set('q', 'a+b').toString    # => 'https://example.com/shop/mint%20%26%20lime?q=a%2Bb'
Address.read('https://example.com@bad.com')         # Error: Cannot read the address 'https://example.com@bad.com'
```

| Method | What it does |
| --- | --- |
| `Address.read(text)` | Letters such as `é` in the path are written as in `%C3%A9`, and `..` is taken out |
| `scheme`, `host`, `port` | Such as `'https'` and `'example.com'`. The port is `Nil` if it's the usual one |
| `path`, `parts` | The path as it's written, and a list of its parts as they're meant |
| `query`, `at(name)` | A list of lists with a name and a value, and the first value with that name, or `Nil` |
| `fragment` | What's behind the `#`, or `Nil` |
| `site` | Such as `'https://example.com'` |
| `add(parts...)` | A copy with more at the end of the path. What's in a part can't lead anywhere else |
| `set(name, value)` | A copy with that value in the query, or without it for `Nil` |
| `follow(link)` | Where a link in that page goes |
| `Address.read_query(text)`, `Address.write_query(pairs)` | Only the part behind the `?`, which is also what forms send |
| `Address.encode(text)`, `Address.decode(text)` | One part of a path, such as `'caf%C3%A9'` for `'café'` |

Addresses that programs read in different ways are an error, such as those with a `\` or a name and an `@` in front of the site. So the site that you check is the one that's asked. `Web.fetch` takes an `Address` too, and JSON has it as text.

## Printing and reading

| Function | What it does |
| --- | --- |
| `write(values...)` | Prints the values one after the other |
| `writeLine(values...)` | The same with a new line at the end |
| `readLine` | One line that's typed, without its new line. `Nil` at the end, so `while(!(line = readLine).nil?) { ... }` reads all of them |
| `read(size)` | That many characters |

`write` and `writeLine` are in `Core`. These use the files `STDIN` and `STDOUT`. For errors there's `STDERR`, as in `STDERR.writeLine('oops')`.

## Arguments

What comes after a program, such as `tea --limit 5`, is a list of strings in `args`. `Arguments.read` fills a [type](types.md#records) from it:

```madi search.madi
Options := type {
    word : String
    files : List(String)
    limit : Integer.from(1) = 10
    exact? : Boolean = False
}
options := Arguments.read(args, Options, 'Prints the lines that have a word') {
    word = 'What to look for'
    files = 'Where to look'
    limit = 'How many lines to print at most'
    exact? = 'Only whole words'
}
writeLine("Up to {options.limit} lines with {options.word} in {options.files.join(', ')}")
```

```console
$ madi search.madi --limit 5 tea a.txt b.txt
Up to 5 lines with tea in a.txt, b.txt
$ madi search.madi --help
Prints the lines that have a word

Usage: madi search.madi [--limit number] [--exact] word files ...

  word            What to look for
  files           Where to look

  --limit number  How many lines to print at most. Usually 10
  --exact         Only whole words
  --help          Prints this
$ madi search.madi tea a.txt --limt 5 2>&1
There is no --limt. Did you mean --limit?
Usage: madi search.madi [--limit number] [--exact] word files ...
madi search.madi --help says more
```

If something is wrong, it prints that to standard error and ends the program with exit status 1. The text about the program and the block with the descriptions can both be left out.

| Field | What to type |
| --- | --- |
| `word : String` | A plain argument, since it has to be there. The order is the one in the type |
| `files : List(String)` | All plain arguments that are left, and at least one |
| `limit : Integer = 10`, `since : Date?` | `--limit 5` or `--limit=5` |
| `exact? : Boolean = False` | `--exact`. With `True` as the default it's `--no-exact`. Without a default it's `False` |
| `dry_run : Boolean` | `--dry-run` |
| `by : one_of('name', 'date') = 'name'` | `--by date` |
| `tags : List(String) = []` | `--tags a --tags b` |

- Every type that can [be read from text](types.md#reading-from-text) works. [`where` and `always`](types.md#any-condition-with-where) are checked too.
- Options can come before, between and after plain arguments. After `--` everything is plain. A negative number and `-` are always plain.
- If an option that isn't a list is there twice, the last one counts.
- There are no short options such as `-l`, except `-h` for `--help`.

To make a field with a default a plain argument, or one without a default an option, say so around the description:

```madi
Copy := type { from : String; to : String?; log : String }
copy := Arguments.parse(['a.txt', '--log', 'x.txt'], Copy) {
    to = Arguments.plain('Usually the same folder')
    log = Arguments.option('Where to write what it did')
}
copy.log                                    # => 'x.txt'
copy.to                                     # => Nil
```

`Arguments.parse` takes the same as `read`, but raises an error instead of ending the program, which is what a test needs:

```madi
Size := type { width : Integer; height : Integer = 1 }
Arguments.parse(['3'], Size)                # => Size { width = 3; height = 1 }
Arguments.parse(['x'], Size)                # Error: width: 'x' is not a whole number
```

[`madi check`](check.md) knows the fields of `options`, and finds a description for one that isn't there. A [module](language.md#what-a-file-may-use) has to ask for both with `needs(Arguments, args)`.

## File

```madi
File.write('/tmp/madi-docs.txt', "one\n", 'two ', 2, "\n")
File.append('/tmp/madi-docs.txt', "three\n")
File.read('/tmp/madi-docs.txt').lines       # => ['one', 'two 2', 'three']
File.read('/tmp/not-there.txt')             # Error: Cannot open /tmp/not-there.txt: No such file or directory

file := File.new('/tmp/madi-docs.txt')
file.size                           # => 16
file.name                           # => 'madi-docs.txt'
file.copy!('/tmp/madi-copy.txt')
file.delete!
file.exists?                        # => False
File.new('/tmp/madi-copy.txt').delete!
```

| Method | What it does |
| --- | --- |
| `File.read(path)` | All of the text in a file |
| `File.write(path, values...)` | Writes a whole file, and replaces one that's there. Whoever reads it meanwhile gets all of the old text or all of the new one, never a half |
| `File.append(path, values...)` | Adds to the end of a file, or makes a new one |
| `copy!(path)`, `move!(path)`, `delete!` | `copy!` keeps the permissions, and both replace a file that's there |
| `path`, `name`, `size`, `modified` | The size is in bytes, and `modified` is the [`Time`](#time) when it was last written |
| `exists?`, `directory?`, `link?`, `readable?`, `writable?`, `executable?` | `link?` is about the link itself, and the others about where it leads |

To go through a file in parts, open it first:

```madi
File.write('/tmp/madi-docs.txt', "one\ntwo\n")
file := File.new('/tmp/madi-docs.txt')
file.open('r')
file.readUntil(0c\n)                # => "one\n"
file.readAll                        # => "one\ntwo\n"
file.close!
file.delete!
```

| Method | What it does |
| --- | --- |
| `open(mode)` | `'r'` to read, `'w'` to write a new file, `'a'` to add to one |
| `write(values...)`, `writeLine(values...)` | |
| `readAll` | The whole file, no matter how much was read before |
| `read(size)` | At most that many characters |
| `readBytes(size)` | At most that many bytes, which can end in the middle of a character |
| `readUntil(what)` | Up to and including a character, or any in a `CharacterSet`. What's left if there is none, and `Nil` at the end |
| `flush!`, `close!` | |

Doing that without opening it is an error, and so is reading from one that's only open for writing.

## Directory

```madi
Directory.temporary { folder |
    Directory.new(folder.path ++ '/2026/12').create!
    File.write(folder.path ++ '/2026/12/tea.csv', 'chai,5')
    folder.all_files('*.csv').map { f | f.name }
}                                   # => ['tea.csv']
```

| Method | What it does |
| --- | --- |
| `Directory.new(path)` | |
| `Directory.temporary { folder \| }` | Gives a new folder to the block, and deletes it with everything in it at the end, also after an error. Returns what the block does |
| `path`, `name`, `exists?` | |
| `items`, `files`, `directories` (or `dirs`) | What's in it, as `File` and `Directory` objects, sorted by name |
| `files('*.csv')` | The ones with a name like that, where `*` is any text and `?` one letter |
| `all_files`, `all_files('*.csv')` | Also those in the folders inside. It doesn't follow links to other folders |
| `filesWithExtension(extension)` (or `filesWithExt`) | |
| `fileNamed(name)`, `directoryNamed(name)` (or `dirNamed`) | One in this folder, whether it exists or not |
| `create!` | Makes the folder and those that it's in, unless they're there |
| `delete!` | Deletes it if it's empty |
| `delete_all!` | Deletes it with everything in it. If something in it is a link, only the link |
| `work!` | Makes it the current folder of the program |

A folder that doesn't exist looks empty. One that can't be opened, such as a file, is an error.

## Path

Takes paths apart and puts them together. It only works with text, so the files don't have to exist.

```madi
Path.join('notes', '2026', 'tea.md')        # => 'notes/2026/tea.md'
Path.name('notes/tea.md')                   # => 'tea.md'
Path.folder('notes/tea.md')                 # => 'notes'
Path.with_extension('notes/tea.md', 'html') # => 'notes/tea.html'
Path.inside?('notes/../secret.txt', 'notes')    # => False
```

| Method | What it does |
| --- | --- |
| `join(parts...)`, `join(list)` | Puts one `/` between them. A part that starts with `/` goes inside too |
| `name(path)`, `folder(path)` | The last part, and what's before it, or `'.'` |
| `stem(path)`, `extension(path)` | The name without its extension, and the extension with its dot, or `''` |
| `with_extension(path, extension)` | |
| `clean(path)` | The same place without `.`, `..` and `//` |
| `absolute?(path)` | Whether it starts with `/` |
| `inside?(path, folder)` | Whether it's somewhere in the folder, also with `..` in it. Ask this before you open a file whose name comes from a stranger. It doesn't know about links |

## Command

Runs other programs. There's no shell in between, so a name with spaces, quotes or a `$` in it is safe:

```madi
Command.read(['echo', 'green tea'])         # => "green tea\n"
Command.read(['ls', '/no-such-place'])      # Error: ls failed with status

result := Command.run(['sh', '-c', 'echo out; echo bad >&2; exit 3'])
result.status                       # => 3
result.output                       # => "out\n"
result.errors                       # => "bad\n"
Command.run(['sleep', '5'], 100.ms) # Error: sleep took longer than 100ms
```

| Method | What it does |
| --- | --- |
| `Command.read(args[, limit])` | What the program prints. If it doesn't end with exit status 0, that's an error with the first line of what it said |
| `Command.run(args[, limit])` | A `Command.Result` with `status`, `output`, `errors`, and `ok?` for whether the status is 0 |
| `Command.show(args)` | Lets it read and print where this program does, and gives its status |

The first of `args` is the name of the program. One that isn't there is an error. When a signal ends it, the status is 128 plus the signal, like in a shell. After the `limit`, a [length of time](#duration), it's stopped, and the error is a [`TooLate`](language.md#the-first-one-or-not-too-long).

All three also take a `Command`, which can say more:

```madi
sort := Command {
    args = ['sort']
    input = "pie\ncake\n"
    environment = Map.new([['LC_ALL', 'C']])
}
Command.read(sort)                  # => "cake\npie\n"
```

| `Command` has | |
| --- | --- |
| `args` | |
| `input` | What it reads. Without one it's at the end right away, so it never waits for someone to type |
| `folder` | Where it runs. Usually the folder of this program |
| `environment` | Variables that are only for this one, next to those that it gets anyway |
| `limit` | How long it may take |
| `together?` | With `True`, errors are in `output`, in between the rest |

With `Command~run(...)` the program goes on in the meantime, and [more than one](language.md#doing-more-than-one-thing-at-once) can run at once. For what a shell can do, such as `|` and `*`, start one with `['sh', '-c', 'ls | wc -l']`. Never put text from someone else in there.

## Container

Starts a real service for a test, such as a database, and goes on once it's ready. It needs [Docker](https://docs.docker.com/get-started/get-docker/) on the same computer:

```
# shop/orders_test.madi
redis := Container.start(Container.redis)
redis.address                       # Such as '127.0.0.1:32768'
redis.read(['redis-cli', 'ping'])   # Runs something in there, and gives "PONG\n"
```

The container is gone at the end of the program, also after an error, `Ctrl+C` or `kill -9`. To stop it earlier, call `stop!`, or give `start` a block, which then only has it in there:

```
Container.start(Container.postgres) { db | expect(count_orders(db.host, db.port), 0) }
```

Each container gets a port that's free, so any number of tests can run at once. Nobody outside of this computer gets to it.

| Ready to use | |
| --- | --- |
| `Container.redis` | |
| `Container.postgres` | The user, the password and the database are `test` |
| `Container.mysql` | The same, and the password of `root` is `test` too |
| `Container.mongo` | No user |
| `Container.rabbit` | The user and the password are `guest`. `port(15672)` has pages about it |
| `Container.mosquitto` | For MQTT, without a user |
| `Container.kafka` | No user |
| `Container.sql_server` | The user is `sa`, and the password `Test1234` |

`with` changes one, as in `Container.postgres.with { image = 'postgres:14' }`. For everything else, say what to start:

```
mail := Container.start(Container {
    image = 'axllent/mailpit:v1.27'
    ports = [1025, 8025]
})
mail.port(8025)
```

| `Container` has | |
| --- | --- |
| `image` | It's downloaded the first time. Write the version too, or the test changes on its own one day |
| `ports` | Where the service listens in its container |
| `environment` | Variables, as a map |
| `args` | What comes after the name of the image in `docker run` |
| `files` | A map from the path in the container to the text, such as for settings. The folder has to be there |
| `ready` | How to know that it's ready. Without this, it is once something listens on all of `ports`. It can be a text that it prints, a command that has to work in there, as in `['pg_isready']`, or a function that gets what `start` gives and has to give `True` |
| `limit` | How long it may take until then, without the download. It's 2 minutes if you don't say |

If it ends or isn't ready in time, the error has the last lines that it printed.

| What `start` gives has | |
| --- | --- |
| `host`, `port`, `address` | Where it is. `port(8025)` and `address(8025)` are for one of several ports |
| `run(args[, input])` | Runs a program in the container, and gives a `Command.Result` |
| `read(args[, input])` | The same, and gives what it printed, or an error if it fails |
| `log` | All that the service printed |
| `pause!`, `resume!` | Lets it hang, to see what your program does if there's no answer |
| `stop!` | Removes it |

- **Without Docker the test is skipped,** and `madi test` lists it with the reason. It never looks as if it passed. `madi test --no-skips` fails then.
- **More than one at once:** `a := Container~start(...)` [doesn't wait](language.md#doing-more-than-one-thing-at-once).
- **The module that you test needs no Docker.** Only the test starts containers, and passes the module an address. Whoever has `Container` can run programs, so a module has to [ask for it](language.md#what-a-file-may-use), and a [recorded program](record-and-replay.md) never gets it.

## Pipe

Runs a shell command, and reads what it prints or writes what it reads while it runs. If you don't need that, [`Command`](#command) is easier and safer.

```madi
pipe := Pipe.new('echo hello')
pipe.open('r')
pipe.readUntil(0c\n)                # => "hello\n"
pipe.close!
```

It has `open('r')` or `open('w')`, `read`, `readBytes`, `readUntil`, `readAll`, `write`, `flush!` and `close!`. `readAll` gives what's left. `close!` waits for the command to end, and raises an error if it failed.

## Environment

`Environment.at('HOME')` gives a variable or `Nil`, and `Environment.at('PORT', '8080')` has a default. It also has `keys`, `size` and `each { name, value | }`.

## VirtualMachine

| Method | What it does |
| --- | --- |
| `exit([status])` | Ends the program |
| `system(command, args...)`, `system2(command)` | Older ways to run a [`Command`](#command). `system2` runs a shell command and returns only the first line it prints |
| `time_zone` | The name of the [time zone](#time-zones) of this computer |
| `sleep(time)` | Waits for a [length of time](#duration) or a number of seconds, and lets [others go on](language.md#doing-more-than-one-thing-at-once) |
| `fork { ... }` | Runs the block in a new process, and returns the id of that process |
| `wait` | Waits for one of those to end |

Two names have spaces, so they need `_retrieve`:

```madi
clock := VirtualMachine._retrieve('seconds since epoch')
clock() > 1_700_000_000             # => True
```

The other is `'seconds west of utc'`. In spite of the name, it's how far local time is ahead of UTC, so it's positive in the east.

## Random numbers

`random(limit)` is a whole number from 0 up to, but not including, the limit, as in a [recorded program](record-and-replay.md#words-in-a-recorded-program). There's also `now`, which is the time in seconds, and `sleep(time)`, which takes a [length of time](#duration) or a number of seconds.

```madi
random(6) < 6                       # => True
Time.at(now).date.year > 2020       # => True
```

For numbers that can come again, use a generator. The same seed always gives the same numbers:

```madi
one := RandomNumberGenerator.new(7)
two := RandomNumberGenerator.new(7)
one.nextInteger == two.nextInteger  # => True
one.nextFloat < 1.0                 # => True
```

`nextInteger` is any 32-bit number, also below 0. `nextFloat` is from 0 to 1. Without a seed, `new` picks one, which is in `seed`.

## Token

Text that nobody can guess, for logins, links and keys. Never use `random` for those, since whoever sees some of its numbers can work out the next ones.

```madi
Token.text.size                     # => 43
Token.digits(6).size                # => 6
Token.uuid.size                     # => 36
```

| Method | What it gives |
| --- | --- |
| `text` | 32 random bytes as letters, digits, `-` and `_` |
| `text(size)` | The same with fewer or more bytes, but at least 16 |
| `digits(count)` | A short code, such as `'052917'`. Only let people try it a few times |
| `uuid` | Such as `'1b4e28ba-2fa1-41d2-883f-0016d3cca427'` |
| `bytes(size)` | The bytes themselves |

A [recording of a module](record-and-replay.md#one-module) has the tokens that it got, and anyone can read them there.

## Password

For what people log in with. Keep a hash of it, never the password. Trying one against a hash takes about 20 milliseconds and 19 MB, so nobody can try many:

```madi
hash := Password.new('green tea').hash
hash.startsWith('$argon2id$')                   # => True
Password.new('green tea').matches?(hash)        # => True
Password.new('black tea').matches?(hash)        # => False
Password.new('green tea').at_least?(8)          # => True
Password.new('green tea').toString              # => '\{password}'
```

| Method | What it does |
| --- | --- |
| `Password.new(text)` | Nothing can read the text from it, so printing or saving it by mistake doesn't give it away |
| `hash` | A text of 97 characters, and another one each time |
| `matches?(hash)` | Whether it's the password with that hash. For `Nil` it's `False`, and takes as long. So give it `accounts.at(name)` as it is, and nobody can find out which names there are from how long it takes |
| `at_least?(count)` | Whether it has that many characters |

This is Argon2id with the numbers that OWASP recommends, in the form that other languages use too, so hashes can move between them.

On a website it comes from a form, see [Logins](websites.md#logins).

## Log

What a program is doing, for whoever looks after it. Each line goes to the standard error:

```madi orders.madi
Log.info('Order paid') { order = 5; price = 4.usd }
Log.error('Cannot reach the shop') { problem = Error.new('Timed out') }
Log.debug('This is not shown')
```

```console
$ madi orders.madi 2>&1 | cut -c 26-
INFO    Order paid order=5 price=$4.00
ERROR   Cannot reach the shop problem="Timed out"
```

In front is the time in UTC, such as `2026-12-31T00:30:00.250Z`.

- The levels are `debug`, `info`, `warning` and `error`. `Log.set_level!('debug')` shows all of them, and `Log.set_level!('error')` only errors.
- `Log.set_json!(True)` writes each line as JSON, for programs that collect them.
- A [`Secret`](#secret) stays hidden. A message is always one line, so text from a stranger can't pretend to be another one.
- A [recorded program](record-and-replay.md) has no `Log`. Its recording has more than a log could.
- [`Telemetry`](#telemetry) sends the lines to where people look at them.

## Telemetry

Sends what a program does, and how long it takes, to Grafana, Honeycomb, New Relic, Dynatrace or anything else that takes [OpenTelemetry](https://opentelemetry.io):

```
Telemetry.send_to('http://localhost:4318', 'shop') {
    Telemetry.time('pack orders') {
        orders := Web.fetch('https://api.example.com/orders').body
        Telemetry.add { size = orders.size }
        Log.info('Packed')
    }
}
```

That sends a span of `pack orders` with how long it took, one of the request in it, and the line of the log, which knows its span.

| Method | What it does |
| --- | --- |
| `Telemetry.send_to(address, service) { ... }` | Sends what happens in the block, under that name. A list of headers can come before the block, as in `[['x-honeycomb-team', key]]` |
| `Telemetry.send_as(service) { ... }` | The same with the address in `OTEL_EXPORTER_OTLP_ENDPOINT`, or `http://localhost:4318`, and the headers in `OTEL_EXPORTER_OTLP_HEADERS`, as in `api-key=abc`. `OTEL_SERVICE_NAME` changes the name |
| `Telemetry.time(name) { ... }` | Runs the block, and gives what it gives. The time of one in another one belongs to that. An error in it is part of the span |
| `Telemetry.add { orders = 5 }` | Says more about the span that it's in |

`time` and `add` can stay in a program that sends nothing, where `time` only runs the block:

```madi
Telemetry.time('add up') { 1 + 2 }  # => 3
```

- Everything goes out in the background, about once a second, and the end of `send_to` waits for the rest, for up to 10 seconds. If that's impossible, the program says so once and goes on.
- `Telemetry~time(name) { ... }` [runs at the same time](language.md#doing-more-than-one-thing-at-once) as others, and is still in the right span.
- Requests of `Web` tell the other side which span they're from, in the header `traceparent`. What comes after `?` in an address could be secret, so it's left out.
- `OTEL_RESOURCE_ATTRIBUTES` says more about the program, as in `deployment.environment.name=test`.
- Headers only go to an address with `https://` or to this computer.

Where to send it, as their guides say:

| Service | Address and headers |
| --- | --- |
| [A collector](https://opentelemetry.io/docs/collector/) | `http://localhost:4318` |
| [Grafana Cloud](https://grafana.com/docs/grafana-cloud/send-data/otlp/send-data-otlp/) | `https://otlp-gateway-....grafana.net/otlp`. It shows both settings for `send_as` |
| [Honeycomb](https://docs.honeycomb.io/send-data/opentelemetry) | `https://api.honeycomb.io` with `x-honeycomb-team` |
| [New Relic](https://docs.newrelic.com/docs/opentelemetry/best-practices/opentelemetry-otlp/) | `https://otlp.nr-data.net` with `api-key` |
| [Dynatrace](https://docs.dynatrace.com/docs/ingest-from/opentelemetry/otlp-api) | `https://....live.dynatrace.com/api/v2/otlp` with `Authorization` and `Bearer ...` |

A [recorded program](record-and-replay.md) has no `Telemetry`, since whoever runs it says where that goes, see [Telemetry of a program](record-and-replay.md#telemetry).

## Web

Requests to web servers. A recorded program has [its own words](record-and-replay.md#web-requests) for this. For a service with an OpenAPI spec, [`madi api`](web-apis.md) writes types and functions.

```
reply := Web.fetch('https://example.com/')
reply.ok?                           # => True
reply.body                          # the page, or something to give to JSON.read

Web.fetch(Web.Request {
    url = 'https://example.com/orders'; method = 'POST'; body = 'two teas'
    headers = [['Content-Type', 'text/plain']]
})
```

`Web.fetch` waits for the reply, at most 30 seconds unless the request says something else. With `Web~fetch(...)` the program goes on in the meantime, and [more than one](language.md#doing-more-than-one-thing-at-once) can be on their way. It follows up to 5 redirects.

| `Request` has | |
| --- | --- |
| `url` | Starts with `https://` or `http://`. Letters outside of English and spaces have to be written as in `%20`, see `Web.encode` |
| `method` | `'GET'` unless you say otherwise. Also `POST`, `PUT`, `PATCH`, `DELETE` and `HEAD` |
| `headers` | A list of lists with a name and a value |
| `body` | A string |
| `timeout` | `30.s`. How long the whole reply may take. For a [stream](#replies-bit-by-bit) it's how long nothing may come |
| `expects`, `secrets_for` | The type of the JSON in the reply, for [secrets in it](record-and-replay.md#secrets-in-a-reply) and for [`madi try`](try.md#replies). `Web.fetch` can't hide those, but the `fetch` of `Web.access` can |

| `Reply` has | |
| --- | --- |
| `ok?` | Whether it worked, which is a status from 200 to 299 |
| `status` | Such as 200 or 404. 0 if there was no reply |
| `problem` | Why there was no reply, or `Nil`. Not raised as an error |
| `body` | A string |
| `headers`, `header(name)` | All of them, or the value of one. Names are in lower case |

### Replies bit by bit

Some servers send a reply while they still work on it, such as AI models. `Web.stream` calls the block with each part as it comes, and gives the reply once it's complete:

```
reply := Web.stream('https://example.com/news') { event | writeLine(event.data) }
if(!reply.ok?) { writeLine(reply.problem ||| reply.body) }
```

A part is an event if the server sends [those](https://html.spec.whatwg.org/multipage/server-sent-events.html), with the type `text/event-stream`. Of anything else, such as JSON with a value on each line, it's a line.

| `event` has | |
| --- | --- |
| `data` | The text of the event, or the line |
| `name` | What kind of event it is, and `'message'` if it has no name |
| `id` | The last one that the server sent, or `Nil` |

- The `body` of the reply is empty then, since the block got it already. If the status isn't from 200 to 299, the block gets nothing, and `body` says why.
- It can go on for hours. Only if nothing comes for the `timeout` of the request does it end, with a `problem`.
- The next event waits until the block is done with the one before. An error in the block ends the stream.
- It doesn't connect again if the stream ends.

`Web.encode(text)` writes text the way it has to be in an address.

### Logins and signatures

Some services want a user and a password, and Amazon a signature that's made from the whole request. A `Request` has a method for each. They give a copy, and take a [Secret](#secret) for what nobody should see:

```madi
key := Secret { name = 'SHOP_KEY' }
Web.Request { url = 'https://example.com/orders' }.login('jo', key).headers     # => [['authorization', '{login:jo:{secret:SHOP_KEY}}']]
```

| Method | What it's for |
| --- | --- |
| `login(user, password)` | Twilio, Jira, Mailgun and others with a user and a password. Either can be a `Secret`. If there's only a key, as with Stripe, use `login(key, '')` |
| `aws(region, service, id, key)` | Amazon, and everything with the protocol of S3, such as Cloudflare R2 |
| `aws(region, service, id, key, token)` | The same with a key that ends after a while, which comes with a token |

What's in the header only says how to sign. `Web.access` or [`madi record`](record-and-replay.md#secrets) makes the real one when the request leaves, and takes it out if it comes back in the reply:

```
site := 'https://s3.eu-west-1.amazonaws.com'
s3 := Web.access([site], [Web.secret('AWS_KEY', site, Environment.at('AWS_KEY'))])
s3.fetch(Web.Request {
    url = site ++ '/my-teas/green.txt'; method = 'PUT'; body = 'Hot'
}.aws('eu-west-1', 's3', 'AKIAEXAMPLE', s3.secret('AWS_KEY')))
```

- Don't make these headers with `Base64.write`, which would only see the name of the secret. Madi says so when the request is checked.
- For Cloudflare R2 the region is `auto`, and for DynamoDB the service is `dynamodb`. The address is the one that the service gives you.
- The parts of the query are sent in the order of the alphabet, since that's how they're signed.

### Tokens for Google and Apple

Other services want a token that's signed with a private key, a JSON Web Token or JWT. `jwt` makes one from what's in it, and is a `Secret` too:

```madi
key := Secret { name = 'GOOGLE_KEY' }
key.jwt(Map.new([['iss', 'jo']]))               # => Secret { name = 'jwt:eyJ0eXAiOiJKV1QifQ.eyJpc3MiOiJqbyJ9:GOOGLE_KEY' }
```

The signature is made when the request leaves. With a key for RSA it's RS256, and with one for the curve P-256 it's ES256. This gets a token for a service account of Google:

```
token_site := 'https://oauth2.googleapis.com'
google := Web.access([token_site], [Web.secret('GOOGLE_KEY', token_site, Environment.at('GOOGLE_KEY'))])
claims := Map.new([
    ['iss', 'teas@my-project.iam.gserviceaccount.com'], ['aud', token_site ++ '/token'], ['iat', now], ['exp', now + 1.h.seconds]
    ['scope', 'https://www.googleapis.com/auth/spreadsheets']
])
Granted := type { access_token : Secret }
google.fetch(Web.Request {
    url = token_site ++ '/token'; method = 'POST'; expects = Granted; secrets_for = ['https://sheets.googleapis.com']
    headers = [['content-type', 'application/x-www-form-urlencoded']]
    body = Address.write_query([['grant_type', 'urn:ietf:params:oauth:grant-type:jwt-bearer'], ['assertion', google.secret('GOOGLE_KEY').jwt(claims)]])
})
```

- The secret is all of the key, from `-----BEGIN PRIVATE KEY-----` to the end. In a file for `--secrets` it has to be on one line, with `\n` for each new line, as Google writes it.
- A second argument is for the header, such as `Map.new([['kid', 'KEY1234567']])` for Apple.
- The signature comes from OpenSSL on Linux and from macOS on a Mac. That's the one of your computer, so its updates also keep this safe.
- In a form, as above, the value of a secret is written the way a form needs it.

This uses [libcurl](https://curl.se/libcurl/). It's the one of your computer, so its updates also keep HTTPS safe. If it isn't there, `Web.fetch` raises an error that says so.

## AI

Asks an AI model. Say which one, and with what key:

```
ai := AI.claude('claude-opus-5-6', Environment.at('ANTHROPIC_API_KEY'))
ai.ask('What goes well with chai?')                 # The answer as text
ai.ask('Tell me about tea') { part | write(part) }  # Each part as it comes, and the whole text at the end
```

With a type, the answer is a value of it. That's the best way to get something that a program can use:

```
Recipe := type { name : String; minutes : Integer.from(1, 60); steps : List(String); note : String? }
recipe := ai.ask('How is chai made?', Recipe)
recipe.steps.size
```

The service gets told what the type is like. Madi checks the answer too, also conditions such as `from(1, 60)`, and lets the model try again if something is wrong. Any type with fields works, and `String`, `Integer`, `Boolean`, `one_of`, `List(...)`, `Date`, `Time`, `Money` and so on. A `Map` doesn't, since the names have to be known.

| Service | |
| --- | --- |
| `AI.claude(model, key)` | [Claude](https://platform.claude.com/docs/en/api/messages) |
| `AI.openai(model, key)` | [OpenAI](https://platform.openai.com/docs/api-reference/chat) |
| `AI.gemini(model, key)` | [Gemini](https://ai.google.dev/gemini-api/docs/openai) |
| `AI.mistral(model, key)`, `AI.groq(model, key)`, `AI.deepseek(model, key)` | |
| `AI.openrouter(model, key)` | [OpenRouter](https://openrouter.ai/docs/api/reference/overview), which has the models of many others |
| `AI.ollama(model)` | [Ollama](https://ollama.com) on this computer, without a key. `AI.ollama(model, 'http://box:11434/v1')` is for another one |
| `AI.like_openai(address, model, key)`, `AI.like_claude(address, model, key)` | Anything else with the same format, such as vLLM or llama.cpp. The key can be `Nil` |

Madi doesn't know the names of the models, since there are new ones all the time. They're in the documentation of each service.

### Settings of a model

`with` gives the model with other settings:

```
short := ai.with { instructions = 'Answer in one sentence'; most_tokens = 500 }
```

| Setting | |
| --- | --- |
| `instructions` | What it should keep to in every answer |
| `most_tokens` | How long an answer may get. Without it the service decides. Claude always needs a limit, which is 16,000 then, or 64,000 for a stream |
| `timeout` | `10.min`. For a stream it's how long nothing may come |
| `retries` | 2. How often it asks again if the service is busy or can't be reached, or if the answer isn't like the type. It waits as long as the service says, up to a minute. A stream is never tried again once the block got something |
| `rounds` | 10. How often it may use [tools](#conversations-and-tools) before it has to answer |
| `headers`, `more` | Other headers, and a `Map` with other parts of the request as the service calls them, such as `Map.new([['output_config', Map.new([['effort', 'high']])]])` for Claude |
| `schemas?` | Whether the service makes sure itself that an answer is like the type. If a model can't, such as some at Groq, set it to `False`. Then the model only gets told, as with DeepSeek |

### Conversations and tools

A model only knows what's in the question. `chat` gives one that remembers what was said:

```
chat := ai.chat
chat.ask('Which tea has the least caffeine?')
chat.ask('And how long does it need?')
```

With `tool`, it can call your code. Say what it's for, and which type it has to fill. The block gets a value of that, and the model gets what the block gives:

```
Search := type { tea : String }
chat.tool('stock', 'How many boxes of a tea are left', Search) { s | stock.at(s.tea, 0) }
chat.ask('Is there enough mint for a party?')
```

A tool without a type takes nothing, as in `chat.tool('today', 'The date of today') { | Date.at(now) }`. If a block raises an error, the model gets its message, and can try something else. What a tool gets is what a model made up, so check it as you would check what visitors send, and leave anything that can't be undone to a person.

| `chat` has | |
| --- | --- |
| `ask(question)`, `ask(question, type)`, `ask(question) { part \| ... }` | As with a model |
| `tool(name, description[, type]) { value \| ... }` | Gives the chat, so more can follow |
| `messages` | A list of `AI.Message`, which has `from`, such as `'user'` or `'model'`, and `text`. Keep it, and go on with `ai.chat(messages)` later |
| `tokens_in`, `tokens_out` | How many tokens all questions and answers had, which is what services charge for |

### If there's no answer

`ask` raises an `AI.Failed`, and a chat is then as if nothing was asked:

```
answer := once {
    rescue { e : AI.Failed | e.reason == 'refused' ? 'Ask something else' ! "Try later: {e.message}" }
    ai.ask(question)
}
```

| `reason` | |
| --- | --- |
| `'busy'` | The service had too much to do, also after all `retries` |
| `'no answer'` | It couldn't be reached, or sent something else |
| `'status'` | It said no, such as 401 for a wrong key. The number is in `status` |
| `'refused'` | The model doesn't want to answer. For Claude you can let [another model](https://platform.claude.com/docs/en/build-with-claude/refusals-and-fallback) take over, with `headers` and `more` |
| `'too long'` | It reached the limit |
| `'cut off'` | A stream ended in the middle |
| `'not like the type'`, `'too many rounds'` | It didn't manage to, also after all `retries` or `rounds` |

`text` has what came until then.

### In a recorded program

A [program with steps](record-and-replay.md) has the same `AI`, if it may reach the service:

```
# tea.madi
ai := AI.claude('claude-opus-5-6', secret('CLAUDE_KEY'))
on('ask') { question | writeLine(ai.ask(question)) }
```

```
madi record --web https://api.anthropic.com --secret CLAUDE_KEY tea.madi
```

Every question and answer is in the recording, and never the key. So `madi replay` gives the same answers again without asking anyone, which costs nothing, and [`madi try`](try.md#replies) makes up answers that fit your types and tools, and also errors, to find out what your rules think of them. Other steps go on while the model thinks.

In a script, `AI.over(access)` does the same with the secrets of a [`Web.access`](#logins-and-signatures).

## Mail

Sends mail through any mail server:

```
server := Mail.server('smtp://mail.example.com', 'shop', Environment.at('MAIL_PASSWORD'))
server.send(Mail.Message {
    from = 'Tea shop <shop@example.com>'
    to = ['ann@example.com']
    subject = 'Your tea is on its way'
    text = 'It will be there tomorrow.'
})
```

| `Mail.Message` has | |
| --- | --- |
| `from` | `'shop@example.com'` or `'Tea shop <shop@example.com>'` |
| `to`, `cc`, `bcc` | Lists of those. Nobody sees who's in `bcc` |
| `reply_to` | Where answers should go, if that's somewhere else |
| `subject`, `text` | In any language |
| `html` | The same as a page. Mail programs show the `text` if they can't show that, so write both |
| `files` | A `Map` from the name of each file to what's in it, such as `Map.new([['bill.pdf', File.read('bill.pdf')]])` |
| `headers` | Others, such as `[['List-Unsubscribe', '<https://example.com/stop>']]` |

| Server | |
| --- | --- |
| `Mail.server(address, user, password)` | `smtps://` is for a server where everything is encrypted from the start, mostly with the port 465. `smtp://` is for one where that begins later, mostly with 587. For others add the port, as in `smtp://mail.example.com:2525` |
| `Mail.server(address)` | One that needs no password |
| `Mail.gmail(address, password)` | Gmail. The password is an [app password](https://support.google.com/accounts/answer/185833), and not the one of the account |

- `send` waits until the server has the mail. That doesn't mean yet that it arrived. If the server doesn't take it for everyone, nobody gets it, and there's a `Mail.Failed` with what the server said. Its `later?` says whether it may help to try again after a while. Madi doesn't do that itself, so nobody gets a mail twice.
- A password is only sent if the connection is encrypted, or if the server is on this computer.
- A text from a visitor can't add other people or headers, since a new line in an address or the subject is an error.
- To see mail while you work on a program without sending any, run [Mailpit](https://mailpit.axllent.org) and use `smtp://localhost:1025`. A test can start it with [`Container`](#container).

A [program with steps](record-and-replay.md) has the same `Mail`, if it may reach the server:

```
# shop.madi
server := Mail.server('smtp://mail.example.com', 'shop', secret('MAIL_PASSWORD'))
on('order') { who | server.send(Mail.Message { from = 'shop@example.com'; to = [who]; subject = 'Thanks!'; text = 'We got it.' }) }
```

```
madi record --web smtp://mail.example.com --secret MAIL_PASSWORD shop.madi
```

A mail can't be taken back, so it only goes out once the step that wrote it is over. If the step breaks a rule or ends with an error, it doesn't. What comes after `send` runs in a later step, when the server has answered. A replay never sends anything, and neither does [`madi try`](try.md). The recording has every mail as it was written, but never the password.

In a script, `Mail.over(access)` uses the secrets of a [`Web.access`](#logins-and-signatures).

## Database

Keeps data in a file, with [SQLite](https://sqlite.org). A recorded program has [its own word](record-and-replay.md#a-database) for this.

```madi
Order := type { id : Integer?; tea : String; count : Integer; day : Date? }

shop := Database.open(':memory:')
shop.run('create table orders (id integer primary key, tea text, count integer, day text)')
shop.add('orders', Order { tea = 'chai'; count = 2; day = Date.new(2026, 12, 31) })     # => 1
shop.add('orders', Order { tea = 'mint'; count = 1 })                                   # => 2

chai := shop.all(Order, 'select * from orders where tea = ?', 'chai')
chai.at(0).day                                                      # => 2026-12-31
shop.first(Order, 'select * from orders where count > ?', 5)        # => Nil
shop.first(Integer, 'select sum(count) from orders')                # => 3
shop.run('update orders set count = count + 1').rows                # => 2
```

`Database.open('shop.db')` opens a file, or makes a new one. `':memory:'` is for tests, and is gone when the program ends.

| Method | What it does |
| --- | --- |
| `run(sql, values...)` | Changes something. Gives the number of `rows` that it changed, and the `id` of the last new one |
| `all(Type, sql, values...)` | A list with what it finds |
| `first(Type, sql, values...)` | Only the first, or `Nil` if there's none |
| `add(table, record)` | Adds a record or [Map](#map), and gives its id. Fields that are `Nil` get what the table has for them |
| `change { ... }` | Everything in the block happens or nothing does, see below |
| `close!` | Closes the file |

- **Values go in through `?`**, and never in the text. `"... where tea = '{name}'"` breaks for a name with a `'` in it, and lets strangers write SQL. `madi check` finds that.
- **The type checks each row.** Its fields are named like the columns, and columns that it doesn't have are left out. `Map` takes any row, and a type such as `String` or `Integer` is for one column.
- **What SQLite doesn't have is kept as text:** a `Date` as `2026-12-31`, a `Decimal` as `4.5`, and lists, maps and records as [JSON](#json). `True` and `False` are `1` and `0`. The type makes them again.
- **For one of a list**, write `where tea in (select value from json_each(?))` and give it the list.
- SQLite puts any value in any column, unless the table ends with `strict`. So say what has to be so in the table too, as in `check (count > 0)`. A `references` counts, which it only does in SQLite when asked to.
- Rows come in the order of `order by`. Without that it can be any.

### All or nothing

```madi
shop := Database.open(':memory:')
shop.run('create table stock (tea text primary key, count integer check (count >= 0))')
shop.run('insert into stock values (?, ?), (?, ?)', 'chai', 1, 'mint', 5)

move := { from, to, count |
    shop.change {
        shop.run('update stock set count = count + ? where tea = ?', count, to)
        shop.run('update stock set count = count - ? where tea = ?', count, from)
    }
}
move('chai', 'mint', 3)                                             # Error: CHECK constraint failed: count >= 0
shop.all(Integer, 'select count from stock order by tea')           # => [1, 5]
```

An error in the block undoes what it did to the database, and goes on to whoever called it. Variables stay as they are. A block can have another `change` in it. It can't wait for anything, such as `Web.fetch`, so do that before.

Many changes are much faster in one `change`, since each one waits for the disk.

SQLite is part of Madi, so there's nothing to install, and it's the same version on every computer.

## Secret

Stands for a password or token. It only has a name, and whoever sends it off knows the value. So printing it, saving it or putting it into text can't give the value away:

```madi
key := Secret { name = 'SHOP_KEY' }
'Bearer ' ++ key                    # => 'Bearer {secret:SHOP_KEY}'

Account := type { user : String; key : Secret }
Account { user = 'Jo'; key = 'abc' } # Error: key of Account must be a Secret, not 'abc'
```

A recorded program gets one with [`secret('SHOP_KEY')`](record-and-replay.md#secrets). In other programs, `Web.access` has the values:

```
value := Environment.at('SHOP_KEY')
shop := Web.access(['https://example.com'], [Web.secret('SHOP_KEY', 'https://example.com', value)])
shop.fetch(Web.Request {
    url = 'https://example.com/orders'
    headers = [['Authorization', 'Bearer ' ++ shop.secret('SHOP_KEY')]]
})
```

`shop.fetch` only reaches the sites in the first list. It puts the value in for the site it belongs to, and takes it out of the reply. The variable `value` in this example is still a plain string, so be careful with that one.

What `shop.secret` gives has an end that nobody can guess, such as `{secret:SHOP_KEY-5f0c9a3be17d2846}`. So text from others with `{secret:SHOP_KEY}` in it isn't replaced. If your program answers others, give them `shop.plain(text)`, which takes that end off again. A recorded program does that by itself.

`JSON.write` writes a `Secret` as `"{secret:SHOP_KEY}"`, and `JSON.read` only accepts it like that. To read a real token from a reply, use [`expects`](record-and-replay.md#secrets-in-a-reply).

A `Secret` doesn't have the methods of a string. Text with one in it is a string, so changing the `{secret:SHOP_KEY}` in it, as with `uc`, sends the wrong thing but not the value.

## Socket

TCP only. [`extra/socket`](../extra/socket) has a client and a server that work together.

| Method | What it does |
| --- | --- |
| `Socket.new` | |
| `connect(IpAddress.new('127.0.0.1'), port)` | |
| `bind(address, port)`, `listen`, `accept` | `accept` waits and returns the connection |
| `port` | The port that it has on this computer. After `bind(address, 0)` that's one that was free |
| `in`, `out` | Streams. Put one in the `fd` slot of a `File` to read or write |

## Connection

For writing what talks to a database or another server. It can be encrypted, and waits without holding up [other calls](language.md#doing-more-than-one-thing-at-once):

```
line := Connection.open('cache.example.com', 6379)
line.encrypt!
line.write("PING\r\n")
line.read_line                      # => '+PONG'
line.close!
```

| Method | What it does |
| --- | --- |
| `Connection.open(host, port[, seconds])` | Connects to a name or an address. `seconds` is how long this and everything else may wait, and 30 if it isn't there |
| `encrypt!` | Encrypts from here on, and checks that the server has a certificate for that name. It can come right away or after some talking, as the server wants it |
| `encrypt!('ca.pem')` | The same, for a server whose certificate only that file says to trust |
| `encrypt!(Connection.Unchecked)` | Encrypts without checking who's there. Someone on the way could pretend to be the server and read everything |
| `encrypt_inside!([trusted, ]function)` | The same for protocols that wrap this into messages of their own, such as the one of SQL Server. The function gets each thing to say, and returns what the server answered |
| `write(text)` | Sends text or bytes |
| `read(count)` | Waits for so many bytes, and returns exactly those |
| `read_line` | Waits for a whole line, and returns it without its end |
| `read_some` | Returns what's there, and waits if that's nothing. `''` once the server has hung up. Someone on the way can cut a connection short, also an encrypted one, so the protocol has to say where an answer ends |
| `ready?(seconds)` | Whether there's something to read within that time |
| `alone { ... }` | In this block waiting does hold up other calls, so they can't see something that's half done |
| `seconds`, `seconds=` | How long it may wait |
| `encrypted?`, `open?`, `close!` | |

- `read` counts bytes and not characters. [`Bytes`](#bytes) finds the numbers and texts in them.
- If the server takes too long or hangs up, that's an error, and the connection is closed. The rest of a late answer would look like the answer to the next question.
- The encryption is the one of [libcurl](https://curl.se/libcurl/), as for [`Web`](#web). Without `encrypt!` nothing has to be there.
- Looking up a name holds up other calls.

## DynamicLibrary

`DynamicLibrary.new(path, function)` loads an extension in C and calls that function in it, or raises an error if it can't. See [Extending Madi](extending.md). `DynamicLibrary.paths` lists the library folders.

## GarbageCollector

Memory is cleaned up by itself. `GarbageCollector.pause!` and `resume!` turn that off and on.

To see whether a program keeps more and more, use `collect!`, which cleans up right after it, and then `object_count` or `byte_count` for what's still there.

## Other libraries

| Name | What it is |
| --- | --- |
| `Replay` | Runs and records programs, see [Record and replay](record-and-replay.md#from-madi) |
| `Try` | Looks for values that break a function, see [Trying at random](try.md#in-any-other-code) |
| `Language` | Makes small languages that check themselves, see [Small languages](languages.md) |
| `HTML` | Makes pages, and checks them against the HTML standard, see [HTML](html.md) |
| `CSS` | Makes styles, and checks their properties and values, see [CSS](css.md) |
| `LibraryBuilder` | Builds extensions, used by `make stdlib` |
| `DocsBuilder` | `DocsBuilder.new(folder).build` writes a page for each built-in type with its methods and what they take |

`madi builddocs.madi folder` runs `DocsBuilder` from the repository.
