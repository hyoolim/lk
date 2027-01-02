# Trying at random

`madi try` looks for what breaks a program. It clicks at random, answers requests in any order, lets time pass and makes up values, until one of your [rules](record-and-replay.md#rules-that-always-hold) doesn't hold. Then it leaves out whatever isn't needed, and shows the fewest steps that still do it.

- [Programs](#programs)
- [What it tries](#what-it-tries)
- [Replies](#replies)
- [Functions](#functions)
- [In any other code](#in-any-other-code)
- [The command](#the-command)
- [A recording you already have](#a-recording-you-already-have)
- [What it can't know](#what-it-cant-know)

## Programs

This is `cart.madi`, a [recorded program](record-and-replay.md) with a rule:

```madi cart.madi
Price := type { cents : Integer }
total := 0
bought := 0

on('buy') {
    before := total
    reply := fetch(Request { url = 'https://shop.example.com/tea'; expects = Price })
    if(reply.ok?) {
        price := JSON.read(reply.body, Price)
        total = before + price.cents
        bought += price.cents
    }
}
always('total is what was bought') { total == bought }
```

Buying one thing after another works. `madi try` finds what doesn't:

```console
$ madi try cart.madi
Broken rule: total is what was bought
    click buy
    click buy
    reply 1 to GET https://shop.example.com/tea: 200 '{"cents":1}'
    reply 2 to GET https://shop.example.com/tea: 200 '{"cents":0}'
  madi replay cart.gibo

```

The second click came while the first one still waited, so both added to the same old total.

`cart.gibo` is a recording like any other. `madi replay cart.gibo` does the same every time, and `madi replay --rules stop cart.gibo cart.madi` says whether your fix works, so it can stay as a test. You can also [open it as a past](record-and-replay.md#a-past-as-a-value) and look around.

An error that nothing rescues counts too, also in a program without rules, since it would end the program.

## What it tries

| | |
| --- | --- |
| Clicks | Every name with an `on`. With `on('size') { text \| ... }` it also makes up a text. If that has a type, as in `{ size : Size \| ... }`, it's one of those |
| [Actions](record-and-replay.md#actions) | Every type with an `on`, with fields that fit their types. Fields with a default are sometimes left out |
| [Requests](websites.md) | For every address with an `on`, with values that fit the type. Parts of a path are texts that the program has seen before, or others |
| Replies | In any order, at any time, or none at all. See [below](#replies) |
| Time | If the program has an `every`, a `sleep` or `now`: nothing, a second, just until the next timer, or up to a day |

Values are mostly small and sometimes odd: 0, below 0, huge, empty, or with letters like `é`. Many are also taken from the program: texts and numbers that are in its code, and those that are in its variables right now. So `Delete { id : String }` often gets an `id` that exists, and `size == 'extra-large'` is found although nobody would guess it.

Most of what a program does needs something else first, such as an account before a payment. So most sessions don't start from nothing. They go on from where an earlier one got to something new: something else that was printed, or a variable with another kind of value, such as a list that isn't empty anymore.

The more a type says, the better the tries are. `Integer.from(1, 100)` never gets 0, and `one_of('small', 'large')` nothing else.

It also only makes values that fit the [conditions](types.md#any-condition-with-where) and [rules](types.md#rules-between-fields) of a type. It can't read those, so it makes up to 100 values until one fits. If none does, it says so: `Never tried signup, since no value fit`. A type that few values fit, such as an address of an e-mail, is better made from parts.

## A database

A program with a [database](record-and-replay.md#a-database) gets an empty one in memory for each try. `madi try --database shop.db shop.madi` gives each a copy of what's in that file, which stays as it is. For a recording it's what was in there.

## Replies

Nothing is sent, and the program may ask any site. `madi try` doesn't need `--web` or the value of a secret.

It makes up the replies. To say what's in one, give the request the type of its JSON:

```
fetch(Request { url = 'https://api.example.com/rates'; expects = Rates })
```

A [stream](library.md#replies-bit-by-bit) gets any number of events, each with JSON of that type, and other clicks can come in between. [`AI`](library.md#ai) says itself what its replies are like, so a model answers with any text, with values of your type, or wants to use one of your tools.

Or name some recordings after the program. Their replies are used for the same requests, and their texts for clicks:

```sh
madi try shop.madi monday.gibo tuesday.gibo
```

Without either, a reply has any text, and a program that reads it as JSON breaks right away. One in three requests fails or gets a status of 500, whatever the type says.

## Functions

A rule with arguments is about any values of those types, and not about what the program has at the moment:

```madi biggest.madi
biggest := { list | list.reduce(0) { a, b | a > b ? a ! b } }

always('biggest is in the list') { list : list_of(Integer) | list.size == 0 || list.has?(biggest(list)) }
```

```console
$ madi try biggest.madi
Broken rule: biggest is in the list
    list = [-1]

```

- Every argument needs a type.
- `never` works too, and `eventually` doesn't.
- The program starts again for each try, so nothing is left from the one before.
- `madi record` and `madi replay` don't check these.
- If a rule isn't about some values, give `True` for those: `n == 0 || 10 / n < 11`.

`madi try` takes such a file also if it has no `on` at all. It runs like a [recorded program](record-and-replay.md#words-in-a-recorded-program), so it can't `use` modules.

## In any other code

`Try.always` and `Try.never` do the same anywhere, such as in a test. They raise an error that has the simplest values:

```madi
Try.always('reversing twice changes nothing') { list : list_of(Integer) | list.reverse.reverse == list }
Try.always('small') { n : Integer | n < 50 }        # Error: small: broken with n = 50
Try.never('two of the same') { list : list_of(Integer) | list.unique.size < list.size }  # Error: two of the same: broken with list = [0, 0]
```

These try the same 300 values every time, so a test doesn't fail only now and then. `Try.always(name, seed, count) { ... }` tries others.

Variables that the block changes stay changed for the next try.

## The command

```sh
madi try shop.madi                          # other tries each time
madi try --seed 5 --count 2000 shop.madi    # the same 2000 each time
madi try shop.gibo                          # the program that's in a recording
```

| | |
| --- | --- |
| `--seed number` | Where the random numbers start. The last line of every run has it, and the same one finds the same again |
| `--count number` | How many sessions to try, and how many values for each rule about values. Without it, that's up to 300, and fewer if they take long |
| `--rules refuse` | A click or an action that breaks a rule is [undone](record-and-replay.md#what-a-broken-rule-does), like in `madi record`. So this only finds what gets past that, such as a reply or a timer |

It ends with exit status 1 if it finds something, and 0 if it doesn't. Each recording is saved next to the program, unless the same one is there already.

It also says:

- `Never happened in any of them`: an [`eventually`](record-and-replay.md#rules-that-always-hold) that wasn't true in any session. That can be a mistake, or need more luck.
- `Gave up on this, since it took too long`: a step that made over a million objects, or went through that many loops and calls, which takes up to a tenth of a second. It may never end.

## A recording you already have

Most recordings of a mistake are long, since someone did many things before it went wrong. `madi shorten` leaves out what the mistake doesn't need:

```madi tables.madi
seated := []
on('sit') { name | seated.push!(name) }
on('leave') { name | seated = seated.reject { n | n == name } }
never('two seats for one') { seated.unique.size < seated.size }
```

```console
$ printf 'sit=ann\nsit=bo\nleave=ann\nsit=cy\nsit=ann\nsit=bo\nleave=cy\n' | madi record tables.madi
$ madi shorten tables.gibo
Broken rule: two seats for one
    click sit=bo
    click sit=bo, which is refused
  madi replay tables-short.gibo

```

`tables-short.gibo` has the same program with only those steps, and `tables.gibo` stays as it is. Replies are the ones that were recorded, so nothing is made up. `madi replay --rules stop tables-short.gibo tables.madi` then says whether your fix works.

- It looks for the first error or broken [rule](record-and-replay.md#rules-that-always-hold), also one that a click was refused for. `--step 12` looks at that step instead, as `madi replay` counts them.
- Every shorter recording is run, and only counts if the same rule breaks, or if the error is in the same line. No other rule may break before it, unless it did in the long one.
- `madi shorten bug.gibo shop.madi` uses changed code. If nothing goes wrong with it, it says so.
- If the program has something to do with time, it also tries to leave out waiting, down to a second between two steps. When a timer is what goes wrong, the last line is how long to wait, as in `wait 22 seconds`.
- A click can get other random numbers when there are fewer clicks before it. If the mistake needs the ones it had, some clicks that seem useless stay.
- It ends with exit status 0 if the mistake is still there, and 1 if nothing goes wrong. Very long ones can take about ten seconds.

## What it can't know

- **Nothing broke doesn't mean that nothing can.** It's a few hundred tries.
- A step that needs many others in the right order can take long to find. Use `--count`.
- It stops looking behind an error in a timer, since that happens again each time.
- Languages for the [playground](playground.md) can't be tried yet, only programs with the words of `madi record`.
- Values can't be made for a `Function` or for a type that isn't made with `type`, `one_of`, `list_of`, `map_of`, `from` or `where`.
