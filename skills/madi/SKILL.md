---
name: madi
description: Write, check, run and debug programs in Madi, a small programming language with .madi files, .gibo recordings and the madi command. Use it before writing or changing any .madi file, or when madi reports an error.
---

# Writing Madi

Madi looks a bit like JavaScript or Ruby, and works differently in ways that matter. Don't guess from other languages. What's here is enough for most programs. For the rest, ask the version that's installed:

```sh
madi guide                    # the topics
madi guide library Map        # one section of a topic
madi guide sort_by            # every section that has the word
```

In the examples, `# =>` shows the value of a line, and `# Error:` the error it gives.

## How to work

First decide how it runs:

- **It takes commands, clicks, messages or replies one after another, and remembers something:** an app, a game, a shop, a simulator, anything with state. Write it [with `on` and rules](#programs-you-can-record-and-replay), and run it with `madi run program.madi`, which reads the commands from standard input. This is the usual way, since Madi then looks for your mistakes, replays them, and undoes what breaks a rule. Don't write a loop with `readLine` for these, also when it only has to read a file of commands and print the answers.
- **It runs once and ends:** a script, a converter, a report. Write a plain program, and say what must hold for its functions with [`Try.always`](#let-madi-look-for-mistakes) in a test.

Then:

1. **Write what must always hold first**, as types (`Count := Integer.from(0)`) and [rules](#which-rules-to-write) (`never('charged twice') { ... }`). A description rarely says all of it. Where it's vague, the rules are where you decide, so tell whoever asked what you chose.
2. **Write the program**, in small functions.
3. **Run `madi check program.madi`** after every change. It finds misspelled names, wrong arguments, missing cases and syntax errors without running anything, also in code that rarely runs. Fix all of it. If it says that there are no rules yet, write some. `madi check --strict` also lists what has no clear type, and `madi --strict program.madi` only runs a program without any of that, whose functions and types then can't change anymore.
4. **Run `madi try program.madi`** after every change that works. It [looks for what breaks the rules](#let-madi-look-for-mistakes), in orders that nobody thought of. Fix the program, not the rule, and go on until nothing breaks.
5. **Run it** with the examples you were given, and compare every line with what you expected. `madi try` can't know what it should print.
6. **Keep the recordings** that showed a mistake as tests. `madi replay --rules stop bug.gibo program.madi` says whether it's fixed.
7. **Run `madi format program.madi`**, which writes it in the usual style. Long lists of arguments get a line for each, and `---` instead of `|` after them.

If something goes wrong, don't guess, and don't add prints. `madi show program.madi` runs it and prints the code with what each variable was behind every line, such as `# low = 0 | 3 | ·` for three times through a loop, the last one without that line. For a program with `on`, [record it](#programs-you-can-record-and-replay): `madi show bug.gibo` lists the steps, and `madi show bug.gibo total` says what the variable `total` was after each, with `--last` only all of it at the end, and `madi show bug.gibo 2` shows the values in the second one. A variable in `shop/fx.madi` is `shop.fx.rates`. Then fix the code, and replay the same clicks with `madi replay bug.gibo program.madi`. If the fix sends other requests, add `--similar` for the reply of the closest one, or `--reply 'GET https://example.com/* 200 text'` to make one up. For a long recording, `--from 41` only runs your code from step 41 on. All of these work with `madi show` too, so you rarely need a program of your own.

**To change a program that's already there**, first save what it does now: `madi record` a session with all of its commands, or `madi record --module` for [a module](#more-than-one-file). Run `madi try` on it before your change too, so you know what was broken already, and add rules for what the code seems to rely on. After the change, `madi compare old.gibo program.madi` shows what's different.

## What's different

| You may want to write | In Madi |
| --- | --- |
| `x = 5`, `let x = 5` | `x := 5` makes a name, and `x = 6` changes it. Making it twice in one function is an error, also in a block of `if` or `each`. With a type it's `x : Integer = 5`, never `:=` |
| `{ x: 1, y: 2 }`, `[1; 2]` | `Player { x = 1; y = 2 }`, `[1, 2]`. In `{ }` a `;` separates, in `[ ]` and between arguments a `,` does, and a new line does for both |
| `const LIMIT = 5` | `Limit := 5`. A name with a capital letter can't change, and can't be one that Madi has, such as `Money` or `Address` |
| `def add(a, b)`, `(a, b) => a + b` | `add := { a, b \| a + b }` |
| `return x` | The last value is what a function gives. To leave early, `return(x)` with parentheses |
| `if x > 5 {` | `if(x > 5) { ... } else if(x > 2) { ... } else { ... }`, with `else` on the same line as the `}` |
| `x > 5 ? 'a' : 'b'` | `x > 5 ? 'a' ! 'b'` |
| `for x in list`, `for i in range(3)` | `list.each { x \| ... }`, `3.times { i \| ... }` for 0 to 2, `1.to(3).each { i \| ... }` for 1 to 3 |
| `continue` | Leave items out with `reject` or an `if`. `break` works in `loop`, `while`, `each` and `times` |
| `list[0]`, `list[0] = 5` | `list.at(0)` or `list(0)`, and `list(0) = 5` |
| `{'a': 1}`, `{}` | `Map.new([['a', 1]])`, `Map.new`. Braces always make a function |
| `true`, `false`, `null` | `True`, `False`, `Nil` |
| `and`, `or`, `not x` | `&&`, `\|\|`, `!x` |
| `name \|\| 'nobody'`, `name ?? 'nobody'` | `name \|\|\| 'nobody'` |
| `ready && start()` | `ready ? { start() }` |
| `// comment` | `# comment` |
| `'a' + 'b'`, `'n: ' + 5` | `'a' ++ 'b'`, `"n: {5}"`. `+` is only for numbers, and `++` doesn't convert anything |
| `list.length`, `filter`, `contains` | `size`, `keep`, `has?` |
| `list.push(x)`, `list.append(x)` | `list.push!(x)`. Methods that change their object end with `!` |
| `print(x)` | `writeLine(x)` |
| `try { } catch (e) { }` | `try { ... } catch { e \| ... }`, also with `finally { ... }` |
| `throw Error('x')`, `raise ValueError('x')` | `throw('x')` |
| `class Dog(Animal)` | `Dog := type(Animal) { ... }`, with the fields and methods in there |
| `this.x`, `self.x` | `.x` |
| `/` for whole numbers | `7 // 2` is 3. `7 / 2` is 3.5, and `6 / 2` is 3.0 |

Things that go wrong most often:

- **A name calls itself.** After `hello := { | 'hi' }`, `hello` is `'hi'`. To pass the function on, write `@hello`. With a type it's about what it gives, as in `price : Integer = { 5 }`, also for a method in a `type`.
- **A name with the type `Function` doesn't.** In `later := { action : Function | actions.push!(action) }`, `action` is the function and `action()` calls it. Without that type, `action` alone is an error if it got a function, and only `action()` works.
- **`{` in double quotes starts a value.** Write `\{` for a plain one, or use single quotes, which never have values in them.
- **A line can't start with `.` or an operator** to go on with the line before. End the line before with it, or use a variable.
- **A line can't only work something out,** such as `x + 1` or `x == 5`, unless it's the last one of its block, which is what the block gives. `names.sort` alone does nothing either. It gives a new list, and `names.sort!` changes `names`.
- **`1 + 2 .toString` is `1 + '2'`.** A dot is only for what's right before it, so write `(1 + 2).toString`.
- **After a block, a dot is fine and a parenthesis isn't:** `list.map { v | v * 2 }.at(0)`.
- **A condition has to be `True` or `False`,** and so do both sides of `&&` and `||`. Write `list.size > 0` and `!name.nil?`, not `list` or `name`.
- **Several names can stand for one list, map or record.** Use `clone` before you change one that someone else has. A text never changes, as a number doesn't, so it's `name = name.trim`, and `name ++= '!'` leaves other names alone.

## Basics

```madi
count := 1
count += 2
count                                       # => 3
"{count} teas, {count * 4.5} dollars"       # => '3 teas, 13.5 dollars'
count > 2 ? 'many' ! 'few'                  # => 'many'
name := Nil
name ||| 'nobody'                           # => 'nobody'

size := { n |
    if(n > 10) { return('big') }
    if(n > 5) { 'medium' } else { 'small' }
}
size(20)                                    # => 'big'
size(7)                                     # => 'medium'

i := 0
while(i < 3) { i += 1 }
loop { i -= 1; i == 0 ? break }
i                                           # => 0
```

An expression ends with its line, or with `;` in `{ }`. Only one that's obviously not done goes on, such as after an operator, a comma or an open bracket.

A block sees and changes the variables around it. A variable made inside of a block ends with it, so make it outside if you need it later:

```madi
total := 0
[4, 5].each { price | total += price }
total                                       # => 9
```

## Functions

```madi
add := { a, b | a + b }
add(1, 2)                                   # => 3

# += adds a case. The most specific one that fits is called
describe := { n : Number | 'a number' }
describe += { s : String | 'some text' }
describe += { n : 0 | 'nothing' }
describe(0)                                 # => 'nothing'

# A value can pick the case too, next to other arguments
compute := { op : '+', a, b | a + b }
compute += { op : '-', a, b | a - b }
compute('-', 5, 2)                          # => 3

# Defaults, with = after a type and := without one. A call gives the first ones, and never by name
greet := { name : String = 'you', sign := '!' | 'Hi ' ++ name ++ sign }
greet                                       # => 'Hi you!'
greet('Ann')                                # => 'Hi Ann!'
['Ann', 'Bo'].map(@greet)                   # => ['Hi Ann!', 'Hi Bo!']

# -> is the type of what it gives, and others... collects the rest
sum_of := { first : Number, others... -> Number | first + others.sum }
sum_of(1, 2, 3)                             # => 6

# An argument can take a list apart, and so can :=, which needs new names and as many as there are items
[low, others...] := [1, 2, 3]
label := { [name, price] | "{name}: {price}" }
[['Tea', 4], ['Pie', 5]].map(@label)        # => ['Tea: 4', 'Pie: 5']

# The last block goes after the parentheses
twice := { x, f : Function | f(f(x)) }
twice(3) { n | n * 2 }                      # => 12
```

- **Everything that's always `True` or `False` has a name that ends with `?`**: functions, as in `prime? := { n | ... }` and not `is_prime`, and variables, as in `open? := True`. `madi check` reports the ones without it. Nothing else can have a `?`, and such a function can't change anything that was there before.
- **A `!` at the end means that it changes the thing before the dot**, such as `list.sort!`. Without it, `list.sort` gives a new list. So a method that sets a field or fills a list of its object needs one, as in `sell! := { tea | .sold.push!(tea) }`. Functions without a dot don't.
- **There are no decorators.** A function that takes the last block does that, as in `add := logged { a, b | a + b }` for `logged := { f : Function | { args... | writeLine('call'); f(*args) } }`. It works for methods in a `type` too, where `.x` in the block is still the object's.
- **`read_only` keeps your data safe** from code that should only calculate something: `price := read_only(plugin@price)` or `total := read_only { items | ... }` can't change anything that was there before.

## Data

Use `type` for data. Its fields are checked when it's made and when they change:

```madi
Price := Number.from(0)
Tea := type { name : String; price : Price; note : String?; tags : List(String) = [] }
chai := Tea { name = 'Chai'; price = 5 }
chai.price += 1
chai.price                                  # => 6
chai.note                                   # => Nil
chai.with { price = 9 } .price              # => 9
chai.pirce                                  # Error: Tea has no pirce. Did you mean price?
chai.price = -1                             # Error: price of Tea must be a Number from 0, not -1
chai.tags.push!(5)                          # Error: tags of Tea can only hold a String, not 5
Tea { name = 'Chai' }                       # Error: Tea needs price
```

Other types: `one_of('small', 'large')`, `Integer.from(1, 9)`, `text_of('a-z0-9_')`, `text_of('0-9', 4)` for 4 of them, `List(Tea)`, `Map(String, Integer)` with the type of the keys first, and `String?`, which can be `Nil`. Look at such a value before you use it, as in `(t.note ||| '').size` or `if(!t.note.nil?) { ... }`, or `madi check` reports it. All of them can come right after a `:` or `->`. A list or map in a field or variable remembers its type and checks what goes in. A new one made from it, as with `map` or `++`, doesn't.

Where other languages have generics, write a function that makes a type. The same arguments give the same type:

```madi
Pair := { a, b | type { left : a; right : b } }
Pair(Integer, String) { left = 1; right = 'x' } .left   # => 1
Point := Pair(Integer, Integer)
Point { left = 1; right = 'x' }             # Error: right of Point must be an Integer, not 'x'
```

`where` adds any condition to a type, and `always` a rule between the fields of one. Say what's right, since that's in the error:

```madi
Username := String.where('3 to 20 letters') { s | s.size.between?(3, 20) }
Stay := type {
    guest : Username
    first : Integer
    last : Integer
    always('ends after it starts') { last >= first }
}
Stay { guest = 'jo'; first = 1; last = 2 }  # Error: guest of Stay must be a String with 3 to 20 letters, not 'jo'
Stay { guest = 'joe'; first = 5; last = 2 } # Error: Stay breaks the rule 'ends after it starts'
```

A record can have more than its type knows. `as` looks at the same record as another type, whose fields need to be there, or have a default or a `?`. The same name means the same data in all types:

```madi
Page := type { title : String }
Logo := type { title : String; alt : String = '' }
page := Page { title = 'Tea' }
logo := page.as(Logo)
logo.alt = 'A cup'
logo.title = 'Green tea'
page.title                                  # => 'Green tea'
JSON.save(page)                             # => '{"title":"Green tea","alt":"A cup"}'
```

After renaming a field, `formerly('name') { title }` in the type still reads older data.

`JSON.load(text, Page)` reads that back. `JSON.write(page)` leaves out what other types added. `as` works for a map too.

Methods go next to the fields, without a dot. What has a dot is for the type itself. Types it comes from are in front, as in `type(Animal, Comparable) { ... }`:

```madi
Weight := type(Comparable) {
    grams : Integer
    '+' := { other : Weight | Weight { grams = .grams + other.grams } }
    '<=>' := { other : Weight | .grams <=> other.grams }
    toString := { | (.grams / 1000).toString(0, 2) ++ ' kg' }
    .pounds := { n | SELF { grams = (n * 453.592).round } }     # Weight.pounds(2)
}
"{Weight { grams = 450 } + Weight { grams = 50 }}"  # => '0.50 kg'

# Functions with declared arguments also do
Circle := type { r : Number }
Square := type { side : Number }
area := { c : Circle | 3 * c.r * c.r }
area += { s : Square | s.side * s.side }
[Circle { r = 1 }, Square { side = 2 }].map(@area)  # => [3, 4]
```

Fields can change, and every one has its own lists. In methods, `.name` is a field or another method of the same one. A name that starts with `_`, such as `_total := 0`, is private: only the methods of the type can use it, and give it when they make one:

```madi
Counter := type {
    step : Integer
    count := 0                              # An Integer, from its value
    seen := []
    up! := { | .count += .step; .seen.push!(.count) }
}
c := Counter { step = 2 }
c.up!
c.count                                     # => 2
```

`Number.extend { half := { | SELF / 2 } }` adds methods to a type that's there already. It can't replace any, or add fields.

## Lists, maps and text

```madi
list := [3, 1, 2]
list.size                                   # => 3
list.at(-1)                                 # => 2
list.at(9)                                  # => Nil
list.sort { a, b | b <=> a }                # => [3, 2, 1]
list.keep { v | v > 1 }.sum                 # => 5
list.each { i, v | list(i) = v * 10 }       # Two arguments get the position too
list.push!(5)                               # => [30, 10, 20, 5]
list ++ [1]                                 # => [30, 10, 20, 5, 1]

ages := Map.new([['Ann', 31]])
ages('Bo') = 25
ages.at('Bo')                               # => 25
ages.at('Cy', 0)                            # => 0
ages.has?('Cy')                             # => False
ages.update!('Bo', 0) { n | n + 1 }
ages.keys.map { k | "{k} {ages.at(k)}" }    # => ['Ann 31', 'Bo 26']
ages.pairs.sort_by { [name, age] | age }    # => [['Bo', 26], ['Ann', 31]]
by_size := ['ox', 'bee', 'ant'].group { w | w.size }    # A map of lists
by_size.at(3)                               # => ['bee', 'ant']

'a,b'.split(',')                            # => ['a', 'b']
['a', 'b'].join('-')                        # => 'a-b'
' Tea '.trim.uc                             # => 'TEA'
'42'.toInteger + 1                          # => 43
'x'.toInteger                               # => Nil
'2.5'.toNumber                              # => 2.5
3.14159.toString(0, 2)                      # => '3.14'
'7'.justifyRight(3)                         # => '  7'
'tea'.at(0) == 't'                          # => True
```

To take text apart or find something in it, write what it looks like, with a hole for each field. There are no regular expressions:

```madi
Order := type { tea : String; count : Integer.from(1) }
order := Order.like('{tea} x{count}')
order.read('green chai x2').count           # => 2
order.read('chai x0')                       # Error: 'chai x0' is not like '{tea} x{count}': count has to be an Integer from 1, not '0'
order.write(Order { tea = 'mint'; count = 3 })      # => 'mint x3'
Tag := type { name : text_of('a-z0-9_') }
Tag.like('#{name}').all('#hot and #green').map { t | t.name }   # => ['hot', 'green']
```

`find` gives the first one or `Nil`, `fits?` says if the whole text is like that, and `replace(text) { tag | ... }` changes each. Use single quotes, and put something between two holes.

- **For all of these:** `map`, `keep`, `reject`, `find`, `any?`, `all?`, `has?`, `count`, `reduce(start) { a, v | ... }`, `sum`, `max`, `min`, `max_by`, `min_by`, `sort`, `sort_by`, `group`, `unique`, `partition`, `flat_map`, `take_while`.
- **Lists and strings:** `size`, `at(place)`, `at(place, default)`, `first`, `last`, `first(n)`, `slice(start, length)`, `slice(start)`, `position(value)`, `reverse`, `limit(n)`, `offset(n)`. Lists also have `push!`, `pop!`, `shift!`, `insert!(at, v)`, `remove!(at)` (gives what was there), `flatten`, `zip`, `chunk`.
- **Maps:** `at`, `set!`, `has?`, `remove!`, `update!`, `keys`, `values`, `pairs`, `size`, and `each`, `map`, `keep` with `{ key, value | ... }`. `Set.new([1, 2])` has `add!`, `remove!` and `has?`. Lists and records can be keys too.
- **Strings:** `words`, `lines`, `replace(from, to)`, `position(text)`, `before(text)`, `after(text)`, `startsWith`, `endsWith`, `uc`, `lc`, `cap`, `justifyLeft(n)`.
- **Characters:** `text.at(0)` and `text.each { c | ... }` give strings with one letter. There's no type for characters. Each has `digit?`, `letter?`, `space?` and `code`, and `String.from_code(97)` is `'a'`. Sizes and positions count characters, so `'마디'.size` is 2. For bytes there's `text.bytes`.
- **Numbers:** `round`, `floor`, `ceil`, `abs`, `min`, `max`, `clamp`, `even?`, `%`, `**`, `sqrt`.
- **Prices:** use `Money`, not numbers, since `0.1 + 0.2` isn't `0.3`. See below.
- **JSON:** `JSON.read(text)`, `JSON.read(text, Tea)`, which checks it, and `JSON.write(value)`, or `JSON.pretty(value)` with a line for each part.
- **CSV:** `CSV.read(text, Tea)` gives a record for each row, with the column `Unit price` as `unit_price`, and an error says which line is wrong. `CSV.read(text)` gives maps of strings, `CSV.rows(text)` lists, and `CSV.write(rows)` text. Don't split lines at commas yourself.
- **Settings:** `TOML.read(File.read('shop.toml'), Settings)` gives a record, with `max-size` as `max_size`. A name that the type doesn't have is an error. `YAML.read` does the same.
- **Web APIs:** Don't write requests by hand if the service has an OpenAPI spec. `madi api SPEC` lists its calls, and `madi api SPEC --only 'issues_*' --to github.madi` writes types and functions. Then `github := use('github').open(Web@fetch, key)` and `github.issues_get('octocat', 'hello', 5).title`. See `madi guide web-apis`.
- **Markdown:** `Markdown.to_html(text)`, or `add(Markdown.tree(text))` in a page. Both are safe with text from visitors.
- **Gzip and zip:** `Gzip.write(text)`, `Gzip.read(data)`, `Zip.write(map)` with the name of each file and what's in it, and `Zip.read(data)`, which gives such a map.
- **Numbers in bytes**, for files and messages that aren't text: `Bytes.writer.number!(5, 4).toString` and `Bytes.reader(data).number!(4)`.
- **What's next:** `Heap.by { job | job.due }` has `add!(job)`, `pop!` for the smallest, `first` and `size`. `Heap.new` goes by the values themselves.
- **Dates and times:** `Date.new(2026, 12, 31)`, `Date.read('2026-12-31')`, `date + 1`, `Time.at(now)`, `Time.read('2026-12-31T09:30:00+09:00')`, `time.iso`, `time.in('Asia/Seoul')`, `date.at('09:30', 'Asia/Seoul')`, and for any other text `Date.like('{day}.{month}.{year}')` with `read` and `write`. `madi guide library Time` has the names of the holes.
- **For the web:** `Hash.sha256(text)`, `Hash.signed?(body, key, signature)` for webhooks, `Token.text` for anything that nobody may guess, never `random`, `Base64.write`, `Hex.write`, `Address.read(url).host`, `address.add('teas', name).set('page', 2)`, and `Log.info('Paid') { order = 5 }`.
- **Postgres, MySQL, Redis, MongoDB, SQL Server and queues:** `Redis.open(address)` has `get(Tea, key)`, `set(key, tea, 10.min)` and `run('incr', key)`. `Mongo.open(address)` has `add`, `all(Tea, 'teas', '{price: {$gt: ?}}', 3)`, `update` and `delete`. `Postgres.open(address)`, `MySQL.open(address)` and `SqlServer.open(address)` have the same as `Database`. `Rabbit`, `MQTT` and `Kafka` have `listen(name)`, which gives `next(5.s)`, `each { message | ... }`, `message.read(Order)` and `done(message)`. A program with `on` gets one from `service('cache')` and `madi record --service cache=redis://...`, and `database` with `--database postgres://...`. There, `service('tasks').listen('orders', Order)` makes each message a step for `on(Order)`, where `Order := action { ... }`. See `madi guide services`.
- **Protocols that aren't HTTP:** `Connection.open(host, port)` has `encrypt!`, `write`, `read(count)`, which counts bytes, and `read_line`. Strings have no `\0` or `\x00`, so use `Hex.read('00')`.
- **Outside:** `args.at(0)` for the first argument, or [options](#a-program-that-runs-once), `readLine` without its new line, `Nil` at the end, `File.read(path)` for all of its text, `File.write(path, text)`, `File.append(path, text)`, `File.new(path).exists?`, `Directory.new(path).files('*.csv')`, `all_files` for the folders inside too, `create!`, `Path.join(folder, name)`, `Command.read(['git', 'log'])` for what a program prints, or `Command.run([...])` for its `status`, `output` and `errors`, `Environment.at('HOME')`, `Web.fetch(address).body`, `Web.stream(address) { event | ... }` for a reply that comes bit by bit, `VirtualMachine.exit(1)`.
- **AI models:** `ai := AI.claude(model, key)`, or `AI.openai`, `AI.gemini`, `AI.ollama(model)` and others. `ai.ask(question)` gives text, `ai.ask(question, Recipe)` a value of that type, and `ai.ask(question) { part | write(part) }` shows it as it comes. `chat := ai.chat` remembers, and `chat.tool('stock', 'What it is for', Search) { s | ... }` lets the model call your code. Never write these requests or read JSON out of their text yourself. Programs with `on` have `AI` too. See `madi guide library AI`.
- **Mail:** `Mail.server('smtp://mail.example.com', user, password).send(Mail.Message { from = ...; to = [...]; subject = ...; text = ... })`, also in programs with `on`, where it goes out once the step is over.
- **Telemetry:** `madi run --telemetry http://localhost:4318 shop.madi` sends steps, requests and output to OpenTelemetry, and the program needs nothing for it. Others use `Telemetry.send_as('shop') { Telemetry.time('pack') { ... } }`, which has the lines of `Log` too.
- **Services with a password or key:** never put the value in the program. A recorded program has `secret('SHOP_KEY')`, others get it from `Web.access`. `Request { url = ... }.login('jo', secret('SHOP_KEY'))` is for a user and a password, and `.aws(region, service, id, key)` for Amazon and S3. `secret('KEY').jwt(claims)` is a signed token for Google or Apple. Never make those headers with `Base64`. See `madi guide library Logins`.

```madi
price := 19.99.usd
Dollars := Money.in('USD')                  # The type for a field with only that currency
"{price * 3}, tax {price * 0.0825}"         # => '$59.97, tax $1.65'
10.usd.split(3)                             # => [3.34.usd, 3.33.usd, 3.33.usd]
[price].reduce(0.usd) { sum, p | sum + p }  # Money.new(5, 'SEK') makes others
Money.read('4.50', 'USD').amount            # => 4.5.decimal
0.1.decimal + 0.2                           # => 0.3.decimal
```

`now` is the time in seconds, `random(6)` a whole number from 0 to 5, and `sleep(100.ms)` waits.

What isn't there is `Nil`, as with `at`, `find`, and `max` of an empty list. `toInteger` and `toNumber` give `Nil` for text that's no number, and `Integer.read` and `Number.read` raise an error.

`writeLine(list)` prints the items with spaces. To see what something is, print `value.toCode`.

## Errors

`try` gives what its block gives, or what `catch` gives after an error. `catch` and `finally` go on the same line as the `}` before them:

```madi
half := { n : Integer |
    if(n % 2 != 0) { throw("{n} is odd") }
    n // 2
}
try { half(10) } catch { 0 }                # => 5
try { half(5) } catch { e | 'Sorry: ' ++ e.message }    # => 'Sorry: 5 is odd'
```

For the rest of a function, write them in front, without `try`. A `catch` with a type is only for those errors, and `finally` always runs when the block ends:

```madi
NotFound := type(Error) { }
log := []
price_of := { name |
    catch { e : NotFound | 0 }
    catch { e | writeLine(e.message); Nil }
    log.push!('open')
    finally { log.push!('close') }
    name == 'tea' ? 4 ! { throw(NotFound.new(name)) }
}
price_of('milk')                            # => 0
log                                         # => ['open', 'close']
```

## Doing more than one thing at once

A `~` in place of the dot, or in front of a name, starts a call without waiting for it. The name you give it is the value, and whatever reads it waits:

```madi
load := { name | VirtualMachine.sleep(10.ms); 'hot ' ++ name }
tea := ~load('tea')
cake := ~load('cake')
"{tea} and {cake}"                          # => 'hot tea and hot cake'
race(~load('tea'), ~load('cake')).size > 0  # => True
within(1.min, ~load('tea'))                 # => 'hot tea'
within(1.ms, VirtualMachine~sleep(1.h))    # Error: Took longer than 1ms
```

`race` gives the first one that's done and cancels the others, and `within` gives up after a while. Lengths of time are `200.ms`, `3.s`, `5.min`, `1.h` and `2.d`.

There's no `await`. A function waits for everything that it started before it ends. An error comes up where the value is read. To handle it for each call, put the `catch` in the function that's started.

All of these take turns on one core. To compute something long on others, put its functions in a file and write `stats := isolate('stats', 4)` in place of `use('stats')`, for 4 copies of it. Then `parts.map { p | stats~sum_of(p) }` runs 4 at the same time. What's in the file is its own, and everything else has to be passed in. That's copied both ways, so only values can go there, no functions, and the file can't change its arguments. Records need a type from a file that both `use`. With a number, the file can't change its own variables either.

## More than one file

A file or folder next to yours is a module, and `use` gives it. Files in a folder share their names without `use`, and a name that starts with `_` is private to the module. Name files like variables. A file can only use the basics and what it asks for in its first line:

```
# shop/prices.madi
needs(Web)
price := { name | _read(Web.fetch('https://example.com/' ++ name).body) }

# shop/reading.madi
_read := { text | text.toNumber }
```

```
shop := use('shop')
shop.price('tea')
pretend := type { .fetch := { address | Web.Reply { status = 200; body = '4' } } }
shop := use('shop') { Web = pretend }     # For a test
```

`madi app/` runs a folder with a `main.madi` as one program. `shop/prices_test.madi` is a program that also sees the private names of `shop`. In there, write `expect(price('tea'), 4)`, which says what's different, also in lists and records, and `expect_error('no tea') { price('pie') }` with a part of the message. `madi test` runs all tests in this folder and the ones inside, and `madi test --coverage` also lists the blocks, cases and sides of `?` that never ran. `skip('why')` ends a test that can't run here. To test with a real service, `db := Container.start(Container.postgres)` starts one in Docker and removes it at the end, see `madi guide library Container`. `HERE` is the folder of the file.

Before you rewrite a module that's in use, `madi record --module shop program.madi` saves every call and answer of it to `shop.gibo`. Afterwards `madi compare shop.gibo` does the same calls with the changed one, prints each difference such as `price('tea')  4  →  4.5`, and ends with exit status 1 if there are any.

`writeLine`, `List`, `JSON`, `CSV`, `TOML`, `YAML` and the like need no asking. `File`, `Path`, `Command`, `Web`, `Token`, `Log`, `HTML`, `Environment`, `now`, `sleep`, `random` and `readLine` do. `madi check` says which line to write. Libraries load when they're used, so never write `HTML` on a line of its own as an import. A module sees no variables of the program that uses it, so pass them to its functions.

## A program that runs once

```madi teas.madi
# Reads orders such as "chai 2", and prints what they cost
Count := Integer.from(1)
Order := type { tea : String; count : Count }
Prices := Map.new([['green', 4], ['chai', 5.5]])

read_order := { line : String -> Order |
    parts := line.words
    if(parts.size != 2) { throw("Cannot read '{line}'") }
    if(!Prices.has?(parts.at(0))) { throw("There is no {parts.at(0)}") }
    Order { tea = parts.at(0); count = Integer.read(parts.at(1)) }
}
cost := { o : Order -> Number | Prices.at(o.tea) * o.count }

orders := []
['chai 2', 'green 1', 'milk 3', 'chai x'].each { line |
    catch { e | writeLine('Skipped: ', e.message) }
    orders.push!(read_order(line))
}

orders.sort_by(@cost).each { o |
    writeLine(o.tea.justifyLeft(8), cost(o).toString(6, 2))
}
writeLine('Total: $', orders.sum(@cost))
```

```console
$ madi check teas.madi
No mistakes found in 1 file
$ madi teas.madi
Skipped: There is no milk
Skipped: 'x' is not a whole number
green     4.00
chai     11.00
Total: $15.0
```

For arguments and options, fill a type from `args`. Fields that have to be there are plain arguments, the others are options, and `--help` and the errors come for free:

```madi search.madi
Options := type { word : String; files : List(String); limit : Integer = 10; exact? : Boolean = False }
options := Arguments.read(args, Options, 'Prints the lines with a word') {
    word = 'What to look for'
    limit = 'How many lines at most'
}
writeLine("{options.word} in {options.files.join(', ')}, {options.limit} {options.exact?}")
```

```console
$ madi search.madi tea a.txt b.txt --limit 5 --exact
tea in a.txt, b.txt, 5 True
$ madi search.madi tea a.txt --limit x 2>&1
--limit: 'x' is not a whole number
Usage: madi search.madi [--limit number] [--exact] word files ...
madi search.madi --help says more
```

## Programs you can record and replay

A program with `on` is made of steps: a click, a command or an action with fields. `madi run` runs it. `madi record` does too, and saves the steps with the code, so that `madi replay` can do the same again, also with changed code:

```madi shop.madi
Order := action { tea : String; count : Integer = 1 }
stock := 3
total := 0

on(Order) { o |
    stock -= o.count
    total += o.count * 4
    writeLine("{o.count} {o.tea}, {stock} left")
}
on('refund') { total = 0; writeLine('Refunded') }

never('sold more than there is') { stock < 0 }
```

On the command line a click is a line of input: the name, `name=text` for `on('name') { text | ... }`, or an action with its fields in JSON. A click that breaks a rule is refused and undone. What the program prints goes to standard output, and everything else to standard error:

```console
$ printf 'Order {"tea": "chai", "count": 2}\nOrder {"tea": "green", "count": 2}\nrefund\n' | madi record shop.madi 2>&1 | grep -v Recording
2 chai, 1 left
Refused Order {"tea": "green", "count": 2}. Broken rule: sold more than there is
Refunded
Saved shop.gibo
$ madi replay --rules stop shop.gibo shop.madi
2 chai, 1 left
Refunded
```

- `always(name) { ... }` has to be `True` after every click, `never(name) { ... }` has to be `False`, and `eventually(name) { ... }` has to be `True` at some point. The name comes after `Broken rule:`. Name `always` after what's right, as in a type, and `never` after what goes wrong.
- `madi replay --rules stop` ends with exit status 1 if a rule breaks, so a recording is a test. Without it, broken rules are only marked.
- They can have [modules](#more-than-one-file) like others. Put only `main.madi` at the top of the folder, start a file that uses `on` or `now` with `needs(on, now)`, and run `madi run app`.
- These programs only have `use`, `on`, `every(3.s) { ... }`, `now`, `random(limit)`, `sleep`, `write`, `writeLine`, the rules, and the basics. They can't use files, `args` or `Web`. With `madi record --web example.com`, they have `fetch(address)`.
- Code that waits, as with `fetch` or `sleep`, lets other steps run meanwhile. So look at the variables again after it, and don't go on with what you read before. Replies come in any order, or never.
- `madi guide record-and-replay` has more, such as asking a recording what would have happened.

### Which rules to write

Ask what would be embarrassing, and what has to match:

```
always('total is what was ordered') { total == orders.sum { o | o.cents } }     # Two ways to know the same
always('payments are from open accounts') { payments.all? { p | accounts.has?(p.from) } }
never('two in one seat') { bookings.map { b | b.seat }.unique.size < bookings.size }
never('paid for something canceled') { orders.any? { o | o.canceled? && o.paid > o.refunded } }
always('reads what it wrote') { o : Order | read_order(write_order(o)) == o }   # For any values
```

A rule sees the variables of the program. If it needs something that isn't kept, such as how much came in overall, keep that in a variable only for the rule.

### Let Madi look for mistakes

`madi try` clicks at random, with other times, replies and values, until a rule breaks or there's an error. It shows the fewest steps that do it, and saves them as a recording:

```console
$ madi try --seed 3 shop.madi
Broken rule: sold more than there is
    do Order {"tea":"","count":4}
  madi replay shop-2.gibo

```

- An error that nothing catches counts too, since it would end the program.
- It ends with exit status 1 if it found something. `--count 2000` looks longer, and without `--seed` it looks elsewhere each time.
- Precise types avoid mistakes that can't happen: `Integer.from(1, 3)` never gets 4.
- A rule with arguments checks a function with any values: `always('half is less') { n : Integer | n < 1 || half(n) < n }`. Only `madi try` checks those. In other programs, write `Try.always(name) { n : Integer | ... }`.
- With `--rules refuse` it only finds what gets past the refusing, such as a reply or a timer that breaks a rule.
- `madi shorten bug.gibo` does the same to a recording where something goes wrong, and saves the few steps that matter as `bug-short.gibo`. Start with it when you get a long one.
- `madi compare runs/ shop.madi` runs changed code on all recordings in a folder next to their old code. It groups what's different, says when it happens, and lists changed lines that no recording runs. Read every difference and decide if it was meant. No difference doesn't mean that the change is right, only that no recording has a case where it matters.
- While an `on` waits for a `fetch`, others go on, so what it decided before can be wrong by then. Look at it again after the wait, or change it before. `madi try --overlaps shop.gibo` checks this at every wait of a recording where one person uses the program, and lists the places that it didn't reach.
- `madi guide try` has more.

### A website

A program with addresses is a website. `madi run site.madi` serves it at `http://localhost:8000`, and `madi record` saves every request as a step, so rules, `madi replay` and `madi try` work as above:

```madi site.madi
Order := type { tea : String; count : Integer.from(1, 9) = 1 }
orders := []

on(Get('/')) {
    page {
        lang = 'en'
        head { title('Orders') }
        body {
            ul { orders.each { o | li("{o.count} {o.tea}") } }
            form {
                method = 'post'
                action = '/orders'
                input { type = 'text'; name = 'tea'; aria_label = 'Tea' }
                button('Order')
            }
        }
    }
}
on(Post('/orders'), Order) { o | orders.push!(o); redirect('/') }     # What doesn't fit the type gets a 422
Wanted := type { number : Integer.from(1, 9999) }
on(Get('/orders/{number}'), Wanted) { w | json(orders.at(w.number - 1)) }
```

- The last value of the block is the reply: `page { ... }`, `redirect(path)`, `json(value)`, a text, `Reply { status = 201 }`, or `Nil` for a 404.
- `r.at(name)` is a text from the path, the query or the form. `r.visitor` is the same text for the same browser.
- In an element, set attributes with `=` and add text with `text('...')`. A page puts texts in safely.
- Variables are gone when the server stops. Keep what matters in a [database](#a-database).
- **Logins:** a field `password : Password` in the type has `login.password.hash` to keep, and `login.password.matches?(hash)`, which is `False` for `Nil`. Remember who it is with `logged_in.set!(r.visitor, login.name)`. The text of a password can't be read, and is `{left out}` everywhere else.
- `madi guide websites` has the rest, such as uploads and files. There are no cookies of your own.

### A database

A script opens a file with SQLite. A program with `on` has the word `database` instead, with `madi run --database shop.db shop.madi`. Both have the same methods:

```madi
Order := type { id : Integer?; tea : String; count : Integer }

shop := Database.open(':memory:')       # Or 'shop.db'
shop.run('create table if not exists orders (id integer primary key, tea text, count integer)')
id := shop.add('orders', Order { tea = 'chai'; count = 2 })     # A Nil field gets what the table has for it
shop.all(Order, 'select * from orders where tea = ? order by id', 'chai').size  # => 1
shop.first(Order, 'select * from orders where id = ?', 7)       # => Nil
shop.first(Integer, 'select sum(count) from orders')            # => 2
shop.change {
    shop.run('update orders set count = count + 1 where id = ?', id)
    shop.run('delete from orders where count > ?', 9)
}
```

- Give values with `?`, never inside the SQL. Say the type first: a record with fields like the columns, `Map`, or one such as `Integer` for a single column.
- For Postgres it's `Postgres.open('postgres://user:password@host/shop')`, or `madi run --database postgres://... shop.madi`. The rest stays the same, with the SQL of Postgres. `MySQL.open('mysql://...')` is for MySQL and MariaDB.
- `change` does all of it or, after an error, nothing. In a program with `on`, each step is a change already, and a refused one leaves nothing in the database either.
- A `Date`, a `Decimal`, a list and so on are kept as text, and the type makes them again.
- A recording has all that was in the database at the start. `madi try` begins with an empty one.

## What isn't there

No `super`, `switch`, regular expressions (use `like`), sets or maps in brackets, `[a, b] = list`, arguments by name, `import`, `include`, `require`, `export`, packages or interactive prompt. Use cases, a second function, cases with values, `find` and `split`, `Map.new`, `.at`, and `use`.
