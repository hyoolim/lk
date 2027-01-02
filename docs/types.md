# Types

Types in Madi are optional, and are checked while the program runs. There are four places for them: arguments, what a function gives, variables, and the fields of a record.

- [Arguments](#arguments)
- [Results](#results)
- [Variables](#variables)
- [Functions behind a name](#functions-behind-a-name)
- [Names with ?](#names-with-)
- [read_only](#read_only)
- [Records](#records)
- [Methods and operators](#methods-and-operators)
- [Choices with one_of](#choices-with-one_of)
- [Ranges](#ranges)
- [Text with text_of](#text-with-text_of)
- [Any condition with where](#any-condition-with-where)
- [Rules between fields](#rules-between-fields)
- [The same data as another type](#the-same-data-as-another-type)
- [Fields with another name](#fields-with-another-name)
- [Lists and maps](#lists-and-maps)
- [Types made by functions](#types-made-by-functions)
- [Reading from text](#reading-from-text)
- [Mistakes found early](#mistakes-found-early)

## Arguments

```madi
double := { n : Number | n * 2 }
double(4)           # => 8
double('4')         # Error: n in double must be a Number, not '4'
```

A `?` after the type also allows `Nil`, as in `String?`, or `shop.Order?` for a type of a module:

```madi
greet := { name : String? | name.nil? ? 'hello' ! { 'hello ' ++ name } }
greet(Nil)          # => 'hello'
greet('Hyoo')       # => 'hello Hyoo'
```

[`madi check`](check.md#values-that-can-be-nil) reports code that uses such a value without looking first.

Types also decide which [case](language.md#cases) of a function is called.

The items of a list that's [taken apart](language.md#functions) can have types too, as in `{ [name : String, sum : Number] | ... }`.

## Results

What a function gives comes after `->`:

```madi
total := { items : List -> Number | items.sum }
total([1, 2])       # => 3
five := { -> Number | 'five' }
five                # Error: five must give a Number, not 'five'
```

It can be the same as the type of an argument: a type, one with `?` that also allows `Nil`, or a plain value.

- Every way out is checked, also `return` in a block inside of the function, `leave`, and what a `catch` gives.
- Each [case](language.md#cases) has its own, and it doesn't matter for which one is picked.
- `@total.result` is the type, or `Object` if there's none.
- [`madi check`](check.md) knows from it what a call gives, and finds a function that gives something else. The methods of the library have such types too.

## Variables

```madi
lift : Number = 8
lift = '8'          # Error: lift must be a Number, not '8'

found : String? = Nil
found = 'here'
found               # => 'here'
```

After a type there's only `=`, so `lift : Number := 8` is an error that says so. Without the `?`, `Nil` is an error too.

The value can come later, and reading the variable before that is an error. With a `?` it's `Nil` until then:

```madi
most : Number
most                # Error: most has no value yet. Give it a Number first, or put a ? after its type if it can be Nil
most = 5
most                # => 5
last : String?
last                # => Nil
```

## Functions behind a name

A name gives a value, and it doesn't matter whether that's there already or a function works it out each time. So these are all the same for the code that uses `price`:

```madi
logged := { f : Function | { args... | f(*args) } }
price := 5
price_again := { 5 }
price_logged := logged { 5 }
[price, price_again, price_logged]      # => [5, 5, 5]
```

A type is about what the name gives. If that's something else than a function, the function has to give it. With `Function`, the name gives the function itself, and only parentheses call it:

```madi
count := 2
cost : Integer = { count * 5 }
cost                # => 10
on_click : Function = { count * 5 }
on_click()          # => 10
on_click.signature  # => []
```

| | `price` | Checked |
| --- | --- | --- |
| `price := { 5 }` | 5 | |
| `price : Integer = { 5 }` | 5 | What the function gives has to be an `Integer`, each time |
| `price : Function = { 5 }` | The function | It has to be a function |

```madi
wrong : Integer = { 'five' }
wrong               # Error: wrong must give an Integer, not 'five'
```

- A type that fits both, such as `Object` or `Function?`, gets the function.
- `price := { -> Integer | 5 }` checks it too. For a function with arguments that's the only way, since the name alone can't give something then: `double := { n -> Integer | n * 2 }`.
- Code that has the variable can still change it from one to the other, as in `price = { 6 }`.
- Only who defines a name can put a function behind it. An argument or a field with the type `Integer` gets an `Integer`, and never a function that gives one.

In a [type](#records) it's the same, so `total : Integer = { ... }` is a method, and `click : Function = { ... }` is a field that has a function:

```madi
Button := type {
    label : String
    width : Integer = { .label.size * 8 }
    click : Function = { 'nothing yet' }
}
go := Button { label = 'Go'; click = { 'gone' } }
go.width            # => 16
go.click()          # => 'gone'
```

### Arguments without a type

An argument without a type takes anything, also a function. Then it isn't clear if its name should call it or give it, so that's an error. Say which one it is:

```madi
handlers := []
add_handler := { handler | handlers.push!(handler) }
add_handler { 'hi' }        # Error: handler is a function here. To call it, write handler(). To keep it, give it a type, as in handler : Function

keep_handler := { handler : Function | handlers.push!(handler) }
keep_handler { 'hi' }
handlers.at(0)()            # => 'hi'
```

- `handler()` and `handler(1, 2)` always call it, with or without a type.
- `@handler` always gives it without calling it.
- For an argument that can be anything and is only kept or compared, write `: Object`.
- [`madi check`](check.md) finds most of these before the program runs.

## Names with ?

A name that ends with `?` always means yes or no. It's as if it had the type `Boolean`, so `Nil` doesn't fit either:

```madi
open? := False
open? = 'yes'               # Error: open? must be a Boolean, not 'yes'

even? := { n | n % 2 == 0 }
even?(4)                    # => True
big? := { n | n * 2 }
big?(4)                     # Error: big? must give a Boolean, not 8
```

- This is so for variables, arguments, fields, methods, and all cases of a function.
- A variable or an argument can also be a function, as in `count := { list, test? | ... }`. What it gives is checked then. To hand on the function itself, write `@test?`.
- Another type is an error, also `Boolean?`. Fields need `Boolean` written out, as in `type { done? : Boolean }`.
- Names that are only known while a program runs, such as the ones in JSON, can have anything.
- [`madi check`](check.md) finds most of these mistakes before the program runs.

It's also the other way around. `madi check` wants a `?` on every name that's always `True` or `False`, without an `is_`:

```madi
is_open := False            # is_open is always True or False, so its name has to end with ?, as in open?
```

- That's only for names it's sure about. The program still runs without the `?`.
- A function that does something and says whether it worked ends with `!` instead, such as `skip!`.
- Fields of a `type` and names with a big first letter can do without.

### They change nothing

Asking a question should be safe. So a function whose name ends with `?` can only change what it made itself:

```madi
items := [3, 1]
sorted? := { list | list.sort == list }       # Fine, since sort gives a new list
empty_now? := { list | list.clear!; True }
empty_now?(items)                             # Error: Cannot change something older here, since a function
                                              #   whose name ends with ? can only change what it made
```

- Everything that was there before the call stays as it was: variables, lists, objects, records and the arguments. This is checked while the program runs, so it also goes for all functions that it calls, however far inside.
- What it makes can change, such as its own variables, or a list that it fills and looks at.
- A block belongs to the function that it's written in. In `list.any? { v | n += 1; v > 5 }`, `any?` may call the block, and the block changes `n` for whoever wrote it. With a name of its own, as in `ask?(@count_up)`, a function has to keep the promise of `ask?`.
- Printing, random numbers and files aren't objects, so those are allowed. The library can also keep something for next time.
- A function that saves its answer for next time changes something, so its name has to end with `!`, such as `look_up!`.
- Two things get past it. A block that was kept earlier, such as in a list of handlers, can still change what its own code can. And while the function [waits](language.md#doing-more-than-one-thing-at-once), it can change what other calls make in the meantime.

### Methods that change their object

A `!` at the end means that it changes the thing before the dot:

| | |
|---|---|
| `names.sort!` | Changes `names` |
| `names.sort` | Gives a new list, and `names` stays as it is |
| `shop.sell(3)` | May do a lot, but doesn't change the fields of `shop` |
| `names.size == 0` | [Changes nothing](#they-change-nothing) |

So a method that changes its own object needs one:

```madi
Shop := type {
    sold := []
    owner := 'Mia'
    sell! := { tea : String | .sold.push!(tea) }
    rename! := { name : String | .owner = name }
}
```

- What's in its lists, maps and texts belongs to the object, so `sell!` needs the `!` too, also for a list in a list.
- Another record doesn't, even if it's in a field. `.cart.add!(tea)` changes the cart, and has the `!` for that.
- Functions without an object before them don't need a `!`, whatever they change. That's also so for those of a [module](language.md#files-and-libraries), which share its variables.

`madi check` [reports](check.md#what-it-finds) a method without its `!` if the method itself changes something. [`madi --strict`](check.md#only-running-whats-clear) also follows other names for the object, its other methods, and functions that get it or one of its lists, and doesn't run the program. Nothing checks it while the program runs, so a block that's kept for later can still get past it.

## read_only

`read_only` takes a function, and gives the same one with a promise: it can only change what it made itself, like one whose [name ends with `?`](#they-change-nothing). It's for code that should look at your data and leave it alone, such as a plugin or something that an AI wrote:

```madi
price := { cart | cart.push!(100); cart.size * 3 }      # From someone else
safe := read_only(@price)

cart := [1, 2]
safe(cart)          # Error: Cannot change something older here, since a read_only function can only change what it made
cart                # => [1, 2]
```

It goes around a function of your own too, also in a type:

```madi
total := read_only { items | items.map { i | i * 2 } .sum }
total([1, 2])       # => 6

Jar := type {
    beans : Integer
    half := read_only { | .beans // 2 }
}
Jar { beans = 9 } .half     # => 4
```

- Its arguments, their types, what it gives and its errors stay the same.
- The function without it still can change things. Only who calls `safe` has the promise.
- It also goes for everything that it calls. A block that you give it is yours, so that one can change your variables.
- Printing, random numbers and files are allowed, as with `?`. For those, a module has to say [what it needs](language.md#what-a-file-may-use). With both, code can look at what you give it and print something, but hardly more.
- The same two things get past it: a block that was kept earlier, such as in a list of the plugin, and changes while it waits. And it doesn't stop code that never ends. So it finds mistakes, but doesn't hold back someone who wants to do harm.
- What it gives back is yours. If that's a function, calling it later isn't part of the promise.

## Records

`type` declares which fields something has. A default goes after `=`, or after `:=` without a type:

```madi
Player := type { x : Number; y : Number = 160 }

bee := Player { x = 0 }
bee                         # => Player { x = 0; y = 160 }
bee.y += 5
bee.y                       # => 165
```

Fields are separated by `;` or new lines, and always given by name. Everything is checked when a record is made and when a field changes:

```madi
Player { y = 1 }            # Error: Player needs x
Player { x = 1; speed = 1 } # Error: Player has no speed. It has x, y
Player { x = 'a' }          # Error: x of Player must be a Number, not 'a'
bee.yy                      # Error: Player has no yy. Did you mean y?
bee.y = 'high'              # Error: y of Player must be a Number, not 'high'
bee.speed := 1              # Error: Player has no speed. It has x, y
```

- A value sees what's around the record, so `Player { x = x }` takes the `x` from outside.
- A default is worked out again for every record, so a list as a default isn't shared.
- A field with a type such as `Date?` can be left out, and is `Nil` then.
- The name of a field starts with a small letter.
- A type can use itself in its fields, as in `Node := type { next : Node? }`.
- To call a method right after making a record, leave a space or use parentheses: `Player { x = 1 } .x`.

`with` makes a copy with some values changed, and `clone` a copy with the same ones. Two records are equal if they have the same type and equal fields:

```madi
higher := bee.with { y = 200 }
higher                              # => Player { x = 0; y = 200 }
bee.clone == bee                    # => True
higher == bee                       # => False
bee.is?(Player)                     # => True
```

A function in a field runs when it's called, as in `button.action()`.

## Methods and operators

The usual way to give a record behavior is a function with a declared argument. Such functions are picked by the types of all their arguments:

```madi
Hedge := type { x : Number; low : Number }
Flower := type { x : Number }
Bee := type { y : Number }

hit? := { h : Hedge, b : Bee | b.y < h.low }
hit? += { f : Flower, b : Bee | False }

hit?(Hedge { x = 1; low = 50 }, Bee { y = 9 })   # => True
hit?(Flower { x = 1 }, Bee { y = 9 })            # => False
hit?(5, Bee { y = 9 })                           # Error: No case of hit? takes these arguments
```

Operators, printing and reading are methods, which go next to the fields. [Objects](language.md#objects) says more about those, and about parents such as `Comparable`:

```madi
Weight := type(Comparable) {
    grams : Integer
    '+' := { other : Weight | Weight { grams = .grams + other.grams } }
    '<=>' := { other : Weight | .grams <=> other.grams }
    toString := { | (.grams / 1000).toString(0, 2) ++ ' kg' }
}

tea := Weight { grams = 435 }
total := tea + Weight { grams = 65 }
total.toString              # => '0.50 kg'
tea < total                 # => True
tea + 5                     # Error: Weight has no + that takes Integer
```

`+=`, `-=`, `*=` and `/=` follow from `+`, `-`, `*` and `/`. For prices, [`Money`](library.md#money) is there already.

## Choices with one_of

`one_of` makes a type from the values that are allowed:

```madi
Category := one_of('Groceries', 'Fun')
Expense := type { what : String; category : Category; note : String? }

lunch := Expense { what = 'Lunch'; category = 'Groceries' }
lunch.note                  # => Nil
lunch.category = 'Food'     # Error: category of Expense must be one of 'Groceries', 'Fun', not 'Food'
Category.values             # => ['Groceries', 'Fun']
'Fun'.is?(Category)         # => True
```

The choices can be types too, as in `Stage := one_of(Browsing, Paying)`. [`madi check`](check.md#forgotten-cases) finds functions that forget one of them.

## Ranges

`from` makes a type from the numbers that are allowed. The second number can be left out:

```madi
Percent := Integer.from(0, 100)
Test := type { score : Percent }
Test { score = 101 }        # Error: score of Test must be an Integer from 0 to 100, not 101
50.is?(Percent)             # => True
0.is?(Number.from(0.5))     # => False
```

## Text with text_of

`text_of` makes a type for text that only has some characters. A `-` is for a range, as in a [`CharacterSet`](library.md#characterset). How many there have to be can come after it:

```madi
Name := text_of('a-z0-9_')          # At least one
Year := text_of('0-9', 4)
Code := text_of('A-Z', 2, 3)        # 2 or 3
'tea_1'.is?(Name)                   # => True
''.is?(Name)                        # => False
code : Code = 'ABCD'               # Error: code must be a String with 2 to 3 of 'A-Z', not 'ABCD'
```

It's also for the holes of a [pattern](library.md#pattern), which finds such text in a longer one.

## Any condition with where

`where` makes a type from any other one and a condition. The text says what's needed, and is in the errors:

```madi
Username := String.where('3 to 20 letters') { s | s.size.between?(3, 20) }

name : Username = 'jo'     # Error: name must be a String with 3 to 20 letters, not 'jo'
```

It works everywhere that a type does: arguments, results, variables, fields, [cases](language.md#cases) of a function, `one_of`, `List(...)`, [`read`](#reading-from-text) and [JSON](library.md#json).

```madi
greet := { s : String | 'who?' }
greet += { u : Username | 'hi ' ++ u }
greet('joe')                # => 'hi joe'
greet('jo')                 # => 'who?'

Percent := Integer.from(0, 100)
Even := Percent.where('no remainder') { n | n % 2 == 0 }
Team := List(Username).where('at least one item') { l | l.size > 0 }
```

- The type comes first, so the condition here is only asked about a `String`.
- It answers yes or no, so it has to give `True` or `False`, and like a function whose [name ends with `?`](#names-with-) it can only change what it made itself.
- An error in a condition is an error in the program, and doesn't count as no. It shows the line in the condition.
- `return` ends the condition.
- It's asked when a value is put somewhere, and can be asked more than once. A list that changes later isn't asked again. In a [`List(Username)`](#lists-and-maps), each item is asked when it goes in.
- [`madi check`](check.md#conditions) tries it on values that are written in the program.

## Rules between fields

`always` in a `type` says what has to be true about its fields together:

```madi
Booking := type {
    start : Integer
    end : Integer
    always('ends after it starts') { end >= start }
}

trip := Booking { start = 5; end = 8 }
trip.end = 3                # Error: Booking breaks the rule 'ends after it starts' with start = 5, end = 3
trip.end                    # => 8
```

It's checked when a record is made, also by `read` and JSON, and when a field changes. A change that breaks a rule doesn't happen. To change several fields at once, use `with`, which only checks the result:

```madi
trip = trip.with { start = 20; end = 22 }
```

- The names of the fields are variables in the rule. It can't change them, and the same goes for it as for the condition of `where`.
- A type can have many rules. The error is about the first one that breaks.
- What changes inside of a field, as in `team.names.push!('a')`, doesn't ask the rules again. The list still checks [the type of its items](#lists-and-maps).
- A recorded program has an [`always`](record-and-replay.md#rules-that-always-hold) too. That one is about the whole program, is checked after every step, and is named after what went wrong. This one is named after what's right.

## The same data as another type

Different parts of a program often need different things from the same record. A page shows a logo for an article, and a search counts how often it was found, but `Article` shouldn't have to know about either. A record keeps all of it, and a type only says how to look at that. `as` looks at the same record as another type:

```madi
Article := type { title : String; tags : List(String) = [] }

Logo := type {
    title : String
    image : String?
    alt : String = ''
    always('has a text for its image') { image.nil? || alt.size > 0 }
    caption := { | .title ++ ' (' ++ .alt ++ ')' }
}

tea := Article { title = 'Tea' }
logo := tea.as(Logo)
logo.alt = 'A cup'
logo.image = 'tea.png'
logo.title = 'Green tea'

tea.title                   # => 'Green tea'
tea.as(Logo).caption        # => 'Green tea (A cup)'
logo.as(Article).tags       # => []
JSON.save(tea)              # => '{"title":"Green tea","tags":[],"alt":"A cup","image":"tea.png"}'
```

There's only one set of data, so nothing has to be copied back. The same name means the same data in all types. If two of them use a name such as `note` for different things, they share it without an error, so pick clearer ones, such as `review_note`.

```madi
logo.tags                   # Error: Logo has no tags. It has title, image, alt
tea.alt                     # Error: Article has no alt. It has title, tags
logo.alt = ''               # Error: Logo breaks the rule 'has a text for its image' with image = 'tea.png', alt = ''
```

The types don't have to know each other. `first` is the same in both of these, and each can make something else from it:

```madi
Person := type { first : String; last : String; name := { | .first ++ ' ' ++ .last } }
Employee := type { first : String; id : Integer? }

ada := Person { first = 'Ada'; last = 'Lovelace' }
worker := ada.as(Employee)
worker.id = 7
worker.first = 'Augusta'

ada.name                    # => 'Augusta Lovelace'
ada.as(Employee).id         # => 7
```

The data has to fit. Fields that it doesn't have get their default, or `Nil` for a type with `?`:

```madi
ada.as(type { salary : Integer })       # Error: The Person has no salary, so it can't be seen as
```

It works for a map too, such as what `JSON.read` gives. The map stays the data:

```madi
data := JSON.read('{"first": "Mo", "last": "Poe"}')
mo := data.as(Person)
mo.first = 'Mia'
data.at('first')            # => 'Mia'
data.set!('last', 'Moe')
mo.name                     # => 'Mia Moe'
```

- What's there has to fit both types. If `id` is a number in one and a text in the other, `as` is an error. That's no clash in the program, since other data may fit.
- A change goes by the type that it's made through, and by the type that the record was made as. Any other type finds out when it reads something that doesn't fit anymore, which is an error. Its rules are checked by the next `as`.
- A default that a map doesn't have is added to the map.
- `worker.as(Person)` works too, since a type hides nothing.
- Functions can have a case for each type, as in `show += { logo : Logo | ... }`.
- `tea == other` compares the fields of the type, and `tea.same_data?(other)` everything. `logo.same_object?(tea)` is `True`, since there's only one record.
- `with` and `clone` copy everything, so they're only for the record itself, and not for what `as` gives.
- `JSON.write` writes the fields of the type that it gets. [`JSON.save`](library.md#json) writes everything.
- `as` doesn't look inside. A field with a type like `Person` needs a `Person`, and not a map that could be one. `JSON.read(text, Person)` makes all of them.

## Fields with another name

When a field gets another name, `formerly` says what it was called in older data. It's for all types with fields, also for actions:

```madi
Customer := type {
    full_name : String
    formerly('name') { full_name }
}

old := JSON.load('{"name": "Ada"}', Customer)
old.full_name               # => 'Ada'
JSON.save(old)              # => '{"full_name":"Ada"}'
```

- A field can have more than one older name.
- If the data has both names, the new one counts, and loading leaves out the old one.
- A map that's seen as the type with `as` keeps the name that it has.
- It's only for names. A value still has to fit the type.

## Lists and maps

`List(Integer)` is a type for lists where everything is an `Integer`, and `Map(String, Integer)` one for maps with the type of the keys first. Like every type, they can come right after a `:` or `->`, and with a `?`:

```madi
Team := type {
    name : String
    scores : List(Integer) = []
    ages : Map(String, Integer)?
}

team := Team { name = 'Bees'; scores = [3, 5] }
team.scores.size                            # => 2
Team { name = 'Bees'; scores = [3, 'a'] }   # Error: scores of Team must be a List where each is an Integer, not a List with 'a'
```

A list or map in such a field or variable remembers the type, and checks everything that goes in later:

```madi
team.scores.push!(8)
team.scores.push!('a')                      # Error: scores of Team can only hold an Integer, not 'a'

ages : Map(String, Integer) = Map.new
ages.set!('Hyoo', 40)
ages.set!(40, 'Hyoo')                       # Error: ages needs a key that is a String, not 40
```

- `List` and `Map` alone are for lists and maps with anything in them.
- It stays the same list, so this also goes for its other names. Once `mine` is in `team.scores`, `mine.push!('a')` is an error too, even when it isn't in the field anymore.
- A list that's in two of them has to fit both.
- Lists inside of lists remember theirs too, as in `List(List(Integer))`. With `List(Integer?)`, some of the items can be `Nil`.
- Something new made from it, such as with `clone`, `map` or `++`, is an ordinary list again, until it's put somewhere with a type.
- An argument is checked, but doesn't change the list. So a function can take any list that fits.
- If a type like `one_of(List(Integer), List(String))` allows more than one kind, and a list such as `[]` fits several of them, it stays an ordinary one.
- A key is a text, a number, `True`, `False` or a list of those. In JSON, all of them are texts.

Everything in a list is looked at when it's put into a field or passed as an argument, which takes longer for longer lists. One that remembers a type that fits is only looked at once.

`List(Integer) == List(Integer)` is `True`, and the same for the other types that are made from others, such as `one_of('a', 'b')`. Two conditions are the same if they have the same text and code, and use the same values.

## Types made by functions

Your own types can have others in them, in the same way as `List(Integer)`. Types are values, so that's a function that takes some and makes another one:

```madi
Stack := { item |
    type {
        items : List(item) = []
        push! := { x : item | .items.push!(x); SELF }
        top := { -> item? | .items.last }
    }
}

numbers := Stack(Integer) { }
numbers.push!(4).push!(5).top               # => 5
numbers.push!('a')                          # Error: x in push! must be an Integer, not 'a'

highest := { stack : Stack(Integer) | stack.items.max }
highest(numbers)                            # => 5
highest(Stack(String) { items = ['a'] })    # Error: stack in highest must be a Stack(Integer), not a Stack(String)
```

This is what other languages have generics for. `Stack(Integer) { }` makes one on the spot, and a type can also get a name of its own:

```madi
Pair := { a, b | type { left : a; right : b } }
Point := Pair(Integer, Integer)
Point { left = 1; right = 'x' }             # Error: right of Point must be an Integer, not 'x'
```

It can also have itself in it, as in a tree:

```madi
Tree := { item | type { value : item; left : Tree(item)?; right : Tree(item)? } }
tree := Tree(String) { value = 'b'; left = Tree(String) { value = 'a' } }
tree.left.value                             # => 'a'
```

[`madi check`](check.md) knows what's in there, so it finds `numbers.top.uc` without running the program.

- The same arguments give the same type, so `Stack(Integer) == Stack(Integer)` is `True`. That's if every value that the function uses is the same. One that uses something that changes, such as a counter, makes another type every time.
- A function that gives one of its own variables or arguments another value, as in `n += 1`, also makes another type every time. That way, methods that use the variable keep the one of their own call.
- A list, map, text or record that it gets as an argument has to have the same in it as before.
- In a method, the fields of its object that it uses count too, as in `.most`.
- It's called by the first name that it got, or else by the call, such as `Stack(Integer)`. That's for functions whose name starts with a big letter.
- Only a function that has a name does this. `type` anywhere else makes a new one each time.
- A block right after a call is an argument if the function takes one there. Only a function with a big first letter that doesn't makes a record.

## Reading from text

`read` turns text into a value, or raises an error that says what's wrong. `Integer`, `Number`, `String`, `Boolean`, `Date`, `Decimal`, `Money` and types from `one_of` have it:

```madi
Integer.read(' 42 ')        # => 42
Integer.read('abc')         # Error: 'abc' is not a whole number
Number.read('4.5')          # => 4.5
```

A record type reads all of its fields, from a map or from a function that returns the text for a name. Fields without text get their default:

```madi
Trip := type { to : String; days : Integer; note : String = 'none' }
texts := Map.new
texts.set!('to', 'Seoul')
texts.set!('days', '7')

Trip.read(texts)            # => Trip { to = 'Seoul'; days = 7; note = 'none' }
Trip.read { name | 'x' }    # Error: 'x' is not a whole number
```

The error has the name of the field in `field`, so a form can show the message in the right place. Give your own types a `read` to use them as fields here:

```madi
Price := type {
    cents : Integer
    .read := { text : String | Price { cents = (Number.read(text) * 100).round } }
}
Item := type { price : Price }
Item.read { name | '4.35' } # => Item { price = Price { cents = 435 } }
```

[JSON](library.md#json), [TOML](library.md#toml), [YAML](library.md#yaml) and [CSV](library.md#csv) can be read as a type too. For text with several fields in it, such as `chai x2`, there are [patterns](library.md#pattern).

## Mistakes found early

A misspelled field of a declared argument is an error even if the line with the mistake never runs:

```madi
Spot := type { x : Number }
here := Spot { x = 1 }
f := { s : Spot | False ? { s.xx } }    # Error: Spot has no xx. Did you mean x?
```

The check happens when the program gets to the function. If there are no records of that type yet, it waits for the first one, since the type can still get methods until then.

This covers arguments with a record type. Variables, results of functions and other kinds of types are only checked when the code runs, or before that with [`madi check`](check.md).
