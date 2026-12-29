# Standard library

The library is partly built into the interpreter and partly written in Link, in [`stdlib/Init.lk`](../stdlib/Init.lk).

**Values:** [Object](#object) · [Boolean and Nil](#boolean-and-nil) · [Number](#number) · [Character](#character) · [String](#string) · [CharacterSet](#characterset) · [Function](#function) · [Error](#error)

**Collections:** [Enumerable](#enumerable) · [Sequence](#sequence) · [List](#list) · [Map](#map) · [Range](#range) · [Comparable](#comparable)

**Data:** [JSON](#json)

**Outside:** [Printing and reading](#printing-and-reading) · [File](#file) · [Directory](#directory) · [Pipe](#pipe) · [Environment](#environment) · [VirtualMachine](#virtualmachine) · [Random numbers](#random-numbers) · [Web](#web) · [Secret](#secret) · [Socket](#socket) · [DynamicLibrary](#dynamiclibrary) · [GarbageCollector](#garbagecollector)

`Record`, `one_of`, `list_of` and `map_of` are in [Types](types.md), and `Scope`, `Mirror`, `Link` and `Core` in [Scopes](scopes.md).

In the tables, `[ ]` around an argument means it can be left out. Many methods come in pairs: `sort` returns a new list and `sort!` changes the list itself.

## Object

Everything has these.

| Method | What it does |
| --- | --- |
| `new(args...)` | Makes an object from this one and calls `init!` with the arguments |
| `with { ... }` | Makes an object from this one and runs the block on it |
| `do { ... }`, `extend { ... }` | Runs the block with this object as `SELF`, and returns the object |
| `clone` | A copy. For strings, lists and maps it has the same contents. Other objects start empty and inherit from the original |
| `alloc` | Like `new`, without calling `init!` |
| `also(other)` | Adds another parent |
| `import(other)` | Copies the slots of another object |
| `as(type)` | The same slots, seen as another type |
| `is?(type)`, `ancestor?(type)` | Whether this comes from the type |
| `parent`, `parents`, `ancestors` | Where it comes from |
| `==`, `!=` | Equality. Compares identity unless the type has its own |
| `in?(list)` | Whether it's in the list |
| `nil?` | `True` only for `Nil` |
| `to(other)` | A [Range](#range) |
| `toBoolean` | Whether it counts as true |
| `toString`, `toCode` | Text to show, and text that looks like code |
| `_CLASS` | The name of its type |
| `_id` | A number for this object, counted from 1 in the order they're asked for |
| `_slots` | The names of its own slots |
| `_retrieve(name)` | A slot of this object or its parents, without calling it. `Nil` if there's none |

## Boolean and Nil

`True`, `False` and `Nil`. They have `not?`, `toBoolean` and `toString`. `Nil` doesn't have `not?`.

`value ||| other` gives `other` if the value is `Nil`.

## Number

A `Number` is either an `Integer`, which is exact up to 64 bits, or a `Float`. Mixing the two gives a `Float`.

```link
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
| `<` `>` `<=` `>=` `<=>` `==` | Compare |
| `abs`, `negate` | |
| `round`, `floor`, `ceil` | The nearest whole number, the one below and the one above, as an `Integer`. A half rounds away from 0 |
| `succ` | One more |
| `between?(min, max)` | Includes both ends |
| `integer?`, `finite?`, `inf?` | |
| `toString([width, decimals])` | With arguments, at least that wide and with that many decimals |
| `toNumber`, `toBoolean` | 0 counts as false |
| `Integer.read(text)`, `Number.read(text)` | Reads a number, or raises an error |

An `Integer` that doesn't fit in 64 bits is an error, and so is dividing by zero. `Float.infinity` is the largest number there is. Positions and counts have to be `Integer`s, so use `//` to work them out.

There are no functions such as square root, sine or power yet.

## Character

One character, written as `0ca`. It's made of one byte, see [Known limits](limits.md#text).

```link
0ca < 0cb               # => True
0cc - 0ca               # => 2
(0ca + 2).toString      # => 'c'
```

## String

A string is a [Sequence](#sequence) of characters, and can change.

```link
'hello'.uc                          # => 'HELLO'
'hello'.replace('l', 'L')           # => 'heLLo'
'a,b,c' % ','                       # => ['a', 'b', 'c']
['a', 'b'].join(', ')               # => 'a, b'
'hello'.find('l', 0)                # => 2
'hello'.at(1, 3)                    # => 'ell'
'  hi '.trim                        # => 'hi'
'5'.justifyRight(3)                 # => '  5'
```

| Method | What it does |
| --- | --- |
| `size` | |
| `at(position)` | The character there. Negative positions count from the end |
| `at(start, length)`, `slice(start, length)` | Part of the string |
| `++`, `++=` | Joins. `++=` changes the string, for everyone who has it |
| `**` | Repeats |
| `%` | Splits into a list |
| `each(separator[, max]) { part \| }` | Goes over the parts, splitting at most `max` times |
| `find(what, start)` | The position of a string, a character or anything in a `CharacterSet`, or `Nil`. The start is needed |
| `startsWith(text)`, `endsWith(text)` | |
| `replace(from, to)`, `replace!` | Replaces all of them |
| `trim`, `trim!`, `trimLeft!`, `trimRight!` | Removes spaces, tabs and new lines |
| `uc`, `lc`, `cap` and with `!` | Upper case, lower case, and only the first letter. For the letters a to z |
| `justifyLeft(width)`, `justifyRight(width)`, `justifyCenter(width)` | Fills up with spaces |
| `set!(position, character)` | Changes one character |
| `set!(start, end, text)` | Replaces from the start up to, but not including, the end |
| `toInteger`, `toNumber` | The number, or `Nil` if it isn't one |
| `toCharacterSet` | |
| `<=>`, `<` and the others | Compare |

`Newline` is a string with a new line. For the character, write `0c\n`.

## CharacterSet

Made from a string, where `-` is for a range:

```link
digits := '0-9'.toCharacterSet
digits.has?(0c5)                    # => True
digits.has?('123')                  # => True
'ab1'.find(digits, 0)               # => 2
(digits + 'a-f').toString           # => '0-9a-f'
digits.negate.has?(0c5)             # => False
```

`+`, `+=`, `-` and `-=` add and remove characters. `has?` with a string asks about all of its characters.

## Function

To use these, get the function through `_retrieve` first, since its name alone calls it.

| Method | What it does |
| --- | --- |
| `+` | A new function with the cases of both |
| `+=` | Adds cases to the name on the left |
| `minimum_argument_size`, `maximum_argument_size` | How many arguments it takes |
| `signature` | A list with the `name` and `check` of each argument |
| `last_argument` | The one that collects the rest, or `Nil` |
| `functions` | Its cases, if it has more than one |

`LinkFunction`, `CFunction` and `GenericFunction` are functions written in Link, functions written in C, and functions with many cases.

## Error

```link
e := Error.new('no tea left')
e.message                           # => 'no tea left'
raise(e)                            # Error: no tea left
```

`raise` takes an error or a string. [Errors](language.md#errors) shows how to rescue them.

## Enumerable

For everything with an `each`: strings, lists, ranges, and your own types with `.also(Enumerable)`.

```link
[4, 8, 2].keep { v | v > 3 }                    # => [4, 8]
[4, 8, 2].reduce { a, v | a + v }               # => 14
['bird', 'ox'].max { a, b | a.size <=> b.size } # => 'bird'
1.to(4).any?(3)                                 # => True
```

| Method | What it does |
| --- | --- |
| `map { v \| }` | A list of what the block returns |
| `keep`, `reject` | A list with only, or without, the items that match |
| `find` | The first item that matches, or `Nil` |
| `any?`, `has?`, `all?` | Whether any or all of them match |
| `reduce([start]) { a, v \| }` | Combines the items one by one |
| `max`, `min` | With `<=>`, or with a block that compares two items. `Nil` if there are none |
| `sort` | A sorted list. Equal items keep their order. Takes a block too |
| `toList`, `toString` | |

`keep`, `reject`, `find`, `any?`, `has?` and `all?` take either a value or a block that returns `True` or `False`.

## Sequence

What `String`, `List` and `Vector` have in common, on top of `Enumerable` and `Comparable`.

| Method | What it does |
| --- | --- |
| `each { v \| }`, `each { i, v \| }` | With two arguments, the block also gets the position |
| `size`, `first`, `last` | |
| `rest` | Everything but the first item |
| `limit(n)`, `offset(n)` | The first n items, or everything after them |
| `slice(start, length)`, `slice(range)`, and `at` | A part |
| `reverse` | |
| `++`, `**` | Join and repeat |
| `push!(v)`, `pop!` | Add and take from the end |
| `unshift!(v)`, `shift!` | Add and take from the front |
| `map! { v \| }`, `fill!(v)`, `sort!`, `reverse!` | Change the items |
| `limit!`, `offset!`, `rest!`, `slice!` | Keep only a part |
| `swap!(i, j)`, `clear!` | |

`push!`, `unshift!`, `fill!` and `map!` return the sequence, so calls can follow each other. `Vector` is unfinished, so use `List` for numbers too.

## List

```link
list := [1, 2, 3]
list(0)                             # => 1
list.at(-1)                         # => 3
list.at(9)                          # => Nil
list(0) = 5
list.push!(4).push!(6)              # => [5, 2, 3, 4, 6]
list.at(1, 2)                       # => [2, 3]
list.remove!(0)
list.insert!(1, 9)
list                                # => [2, 9, 3, 4, 6]
```

| Method | What it does |
| --- | --- |
| `set!(position, value)` | The same as `list(position) = value`. The list grows if it's too short, filled with `Nil` |
| `set!(start, end, list)` | Replaces from the start up to, but not including, the end |
| `insert!(position, value)`, `remove!(position)` | |
| `join([separator])` | One string from a list of strings. Turn other values into strings first |
| `==`, `<=>` | Compare item by item |

## Map

Values under names. The names have to be strings, and don't have an order.

```link
ages := Map.new
ages.set!('Ann', 31)
ages('Bo') = 25
ages('Bo') += 1
ages.at('Bo')                       # => 26
ages.at('Cy')                       # => Nil
ages.keys.sort                      # => ['Ann', 'Bo']

sum := 0
ages.each { name, age | sum += age }
sum                                 # => 57
```

| Method | What it does |
| --- | --- |
| `at(name)`, `set!(name, value)` | |
| `size`, `keys`, `values` | |
| `each { name, value \| }` | |
| `clear!` | |

There's no method to remove a single name. `==` compares identity, so two maps with the same contents aren't equal. A map isn't `Enumerable`, so use `keys` or `values` for `map` and the others.

## Range

`from.to(until)`, with both ends included. It's `Enumerable`, and works with anything that has `<=>` and `succ`:

```link
1.to(4).toList                      # => [1, 2, 3, 4]
3.to(1).toList                      # => []
1.to(3).map { i | i * 10 }          # => [10, 20, 30]
1.to(3).from                        # => 1
```

## Comparable

Needs `<=>`, and gives `==`, `<`, `>`, `<=`, `>=` and `between?(min, max)`.

```link
'cat'.between?('ant', 'dog')        # => True
```

## JSON

`JSON.read` returns what's in a text, and `JSON.write` makes a text:

```link
tea := JSON.read('{"name": "Tea", "prices": [4, 5.5]}')
tea.at('name')                      # => 'Tea'
tea.at('prices').at(1)              # => 5.5
JSON.write(tea)                     # => '{"name":"Tea","prices":[4,5.5]}'
JSON.read('[1, 2')                  # Error: Cannot read JSON at line 1, column 6: it ends too early
```

| JSON | Link |
| --- | --- |
| `{"a": 1}` | A [Map](#map) |
| `[1, 2]` | A [List](#list) |
| `"text"` | A `String` in UTF-8 |
| `5` | An `Integer`. One that doesn't fit in 64 bits is an error |
| `5.0`, `5e3` | A `Float` |
| `true`, `false`, `null` | `True`, `False`, `Nil` |

### With a type

With a [type](types.md#records), everything is checked, and the result is a record. For lists and maps there's [`list_of` and `map_of`](types.md#lists-and-maps):

```link
Item := type { name : String, price : Float, note : String? }
Items := list_of(Item)
Order := type { id : Integer, items : Items }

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

### Types of your own

A type with `from_json` gets the plain value and returns what it means. `to_json` does the opposite. This is also the way to read names that can't be fields, such as `_id`:

```link
Money := type { cents : Integer }
Money.extend {
    .from_json := { text : String | Money { cents = (Number.read(text) * 100).round } }
    .to_json := { | (.cents / 100).toString(0, 2) }
}
Prices := list_of(Money)
JSON.read('["4.50", "2"]', Prices).at(0).cents      # => 450
JSON.write([Money { cents = 200 }])                 # => '["2.00"]'
```

### Good to know

- The same name twice in one object is an error, although JSON allows it. Programs don't agree on which one counts.
- The names of a map are written in alphabetical order, since maps don't have one, and the fields of a record in the order of the type.
- Functions, characters, infinity and objects without `to_json` can't be written.
- `JSON.replace_strings(text) { s | ... }` replaces strings and names in a text, and leaves everything else exactly as it was.
- Lists and objects can be up to 512 levels deep.

## Printing and reading

| Function | What it does |
| --- | --- |
| `write(values...)` | Prints the values one after the other |
| `writeLine(values...)` | The same with a new line at the end |
| `readLine` | One line that's typed, including its new line. `Nil` at the end |
| `read(size)` | That many characters |

These use the files `STDIN` and `STDOUT`. For errors there's `STDERR`, as in `STDERR.writeLine('oops')`.

## File

```link
file := File.new('/tmp/link-docs.txt')
file.open('w')
file.writeLine('one')
file.writeLine('two ', 2)
file.close!

file.open('r')
file.readUntil(0c\n)                # => "one\n"
file.readAll                        # => "one\ntwo 2\n"
file.close!
file.size                           # => 10
file.name                           # => 'link-docs.txt'
file.delete!
file.exists?                        # => False
```

| Method | What it does |
| --- | --- |
| `open(mode)` | `'r'` to read, `'w'` to write a new file, `'a'` to add to one |
| `write(values...)`, `writeLine(values...)` | |
| `readAll` | The whole file, no matter how much was read before |
| `read(size)` | At most that many characters |
| `readUntil(what)` | Up to and including a character, or any in a `CharacterSet` |
| `flush!`, `close!` | |
| `move!(path)`, `delete!` | |
| `path`, `name`, `size` | |
| `exists?`, `directory?`, `readable?`, `writable?`, `executable?` | |

Open a file before reading or writing. Doing either without that stops Link itself, and no `rescue` can catch it.

## Directory

| Method | What it does |
| --- | --- |
| `Directory.new(path)` | |
| `path`, `name` | |
| `items`, `files`, `directories` (or `dirs`) | What's in it, as `File` and `Directory` objects |
| `filesWithExtension(extension)` (or `filesWithExt`) | |
| `fileNamed(name)`, `directoryNamed(name)` (or `dirNamed`) | One in this folder, whether it exists or not |
| `create!` | |
| `work!` | Makes it the current folder of the program |

A folder that doesn't exist looks empty.

## Pipe

Runs a shell command and writes to it or reads from it:

```link
pipe := Pipe.new('echo hello')
pipe.open('r')
pipe.readUntil(0c\n)                # => "hello\n"
pipe.close!
```

It has `open('r')` or `open('w')`, `read`, `readUntil`, `write`, `flush!` and `close!`. Read line by line with `readUntil`, since [`readAll` doesn't work here](limits.md#library).

## Environment

`Environment.at('HOME')` gives a variable or `Nil`. It also has `keys`, `size` and `each { name, value | }`.

## VirtualMachine

| Method | What it does |
| --- | --- |
| `exit([status])` | Ends the program |
| `system(command, args...)` | Runs a command, waits for it and returns its exit status |
| `system2(command)` | Runs a shell command and returns the first line it prints |
| `sleep(seconds)` | |
| `fork { ... }` | Runs the block in a new process, and returns the id of that process |
| `wait` | Waits for one of those to end |

Two names have spaces, so they need `_retrieve`:

```link
clock := VirtualMachine._retrieve('seconds since epoch')
clock() > 1_700_000_000             # => True
```

The other is `'seconds west of utc'`. In spite of the name, it's how far local time is ahead of UTC, so it's positive in the east.

## Random numbers

The same seed always gives the same numbers:

```link
one := RandomNumberGenerator.new(7)
two := RandomNumberGenerator.new(7)
one.nextInteger == two.nextInteger  # => True
one.nextFloat < 1.0                 # => True
```

`nextInteger` is any 32-bit number, also below 0. `nextFloat` is from 0 to 1. Without a seed, `new` picks one, which is in `seed`.

## Web

Requests to web servers. A recorded program has [its own words](record-and-replay.md#web-requests) for this.

```
reply := Web.fetch('https://example.com/')
reply.ok?                           # => True
reply.body                          # the page, or something to give to JSON.read

Web.fetch(Web.Request {
    url = 'https://example.com/orders', method = 'POST', body = 'two teas'
    headers = [['Content-Type', 'text/plain']]
})
```

`Web.fetch` waits for the reply, at most 30 seconds. It follows up to 5 redirects.

| `Request` has | |
| --- | --- |
| `url` | Starts with `https://` or `http://`. Letters outside of English and spaces have to be written as in `%20`, see `Web.encode` |
| `method` | `'GET'` unless you say otherwise. Also `POST`, `PUT`, `PATCH`, `DELETE` and `HEAD` |
| `headers` | A list of lists with a name and a value |
| `body` | A string |
| `expects`, `secrets_for` | For [secrets in the reply](record-and-replay.md#secrets-in-a-reply). `Web.fetch` can't hide those, but the `fetch` of `Web.access` can |

| `Reply` has | |
| --- | --- |
| `ok?` | Whether it worked, which is a status from 200 to 299 |
| `status` | Such as 200 or 404. 0 if there was no reply |
| `problem` | Why there was no reply, or `Nil`. Not raised as an error |
| `body` | A string |
| `headers`, `header(name)` | All of them, or the value of one. Names are in lower case |

`Web.encode(text)` writes text the way it has to be in an address.

This uses [libcurl](https://curl.se/libcurl/). If its development files weren't there when Link was built, `Web.fetch` raises an error that says so.

## Secret

Stands for a password or token. It only has a name, and whoever sends it off knows the value. So printing it, saving it or putting it into text can't give the value away:

```link
key := Secret { name = 'SHOP_KEY' }
'Bearer ' ++ key                    # => 'Bearer {secret:SHOP_KEY}'

Account := type { user : String, key : Secret }
Account { user = 'Jo', key = 'abc' } # Error: key of Account must be a Secret, not 'abc'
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

`JSON.write` writes a `Secret` as `"{secret:SHOP_KEY}"`, and `JSON.read` only accepts it like that. To read a real token from a reply, use [`expects`](record-and-replay.md#secrets-in-a-reply).

A `Secret` doesn't have the methods of a string. Text with one in it is a string, so changing the `{secret:SHOP_KEY}` in it, as with `uc`, sends the wrong thing but not the value.

## Socket

TCP only. [`extra/socket`](../extra/socket) has a client and a server that work together.

| Method | What it does |
| --- | --- |
| `Socket.new` | |
| `connect(IpAddress.new('127.0.0.1'), port)` | |
| `bind(address, port)`, `listen`, `accept` | `accept` waits and returns the connection |
| `in`, `out` | Streams. Put one in the `fd` slot of a `File` to read or write |

## DynamicLibrary

`DynamicLibrary.new(path, function)` loads an extension in C and calls that function in it. See [Extending Link](extending.md). `DynamicLibrary.paths` lists the library folders.

## GarbageCollector

Memory is cleaned up by itself. `GarbageCollector.pause!` and `resume!` turn that off and on.

## Other libraries

| Name | What it is |
| --- | --- |
| `Replay` | Runs and records programs, see [Record and replay](record-and-replay.md#from-link) |
| `HTML` | Makes pages, and checks them against the HTML standard, see [HTML](html.md) |
| `LibraryBuilder` | Builds extensions, used by `make stdlib` |
| `MySQL` | A module for MySQL in `stdlib/MySQL`. It has to be built first, and hasn't been checked for these docs |

`stdlib/docgen.lk` is an old generator for documentation. It uses an older syntax and doesn't run anymore.
