# Madi documentation

These pages describe Madi as it works today. The results shown in the examples were checked by running them.

They're easier to read at [hyoolim.github.io/madi/docs](https://hyoolim.github.io/madi/docs/). There you can run and change the examples, and drag through the steps of a recording. It's [made with Madi](extending.md#the-website).

## See what it does

Madi keeps what happened in a program, so you can go back to any step and change the code. This shop gives out a coupon:

```madi shop.madi
total := 0

on('tea')    { total += 4; writeLine('Total: $', total) }
on('coupon') { total -= 5; writeLine('Total: $', total) }
```

```console
$ printf 'tea\ncoupon\ntea\n' | madi run shop.madi
Total: $4
Total: $-1
Total: $3
```

The coupon took the total below zero, so the second tea only cost $3. Write `total = 0.max(total - 5)` for the coupon, and the same steps end with $4. [Record and replay](record-and-replay.md) says how that works.

## Start here

| Page | What's in it |
| --- | --- |
| [Getting started](getting-started.md) | Building Madi, running a program, and a first tour |
| [Why Madi](why.md) | The idea behind it: data first, and types as ways to look at it |
| [Known limits](limits.md) | What's missing or surprising right now |

## The language

| Page | What's in it |
| --- | --- |
| [Language](language.md) | Syntax, functions, conditions, loops, errors and objects |
| [Types](types.md) | Checked arguments and variables, records with `type`, `one_of`, and conditions with `where` and `always` |
| [Scopes](scopes.md) | Scopes as objects, `Mirror`, freezing, and sealed worlds |
| [Standard library](library.md) | Every built-in type and its methods |
| [Web APIs](web-apis.md) | `madi api`, which writes a file with types and calls for a service from its OpenAPI spec |
| [Small languages](languages.md) | Making a language with its own words, rules and errors |

## Replaying and testing

| Page | What's in it |
| --- | --- |
| [Record and replay](record-and-replay.md) | `madi run`, `madi record`, `madi replay`, `madi compare` for what a change does to many recordings or to a module, `madi show` for what each variable was, the recording format, and using both from Madi |
| [Finding mistakes](check.md) | `madi check`, which reports mistakes without running the program, and `madi --strict`, which only runs it if everything is clear |
| [Trying at random](try.md) | `madi try`, which looks for clicks, replies and values that break a rule, or for [what changes while a call waits](try.md#letting-others-in-while-a-call-waits), and `madi shorten`, which leaves out of a recording what a mistake doesn't need |
| [Tests](language.md#tests) | `madi test`, which runs all tests in a folder, and says [how much of the code they run](language.md#how-much-the-tests-run) |

## Making pages

| Page | What's in it |
| --- | --- |
| [HTML](html.md) | Making pages that are checked against the HTML standard, and adding elements of your own |
| [CSS](css.md) | Making styles where a misspelled property, value or class name is an error |
| [Websites](websites.md) | Programs with pages and forms that `madi run` serves, and `madi record` saves |

## Talking to others

| Page | What's in it |
| --- | --- |
| [Databases and queues](services.md) | Postgres, MySQL, SQL Server, Redis, MongoDB, RabbitMQ, MQTT and Kafka, and what's the same for all of them |

## Tools

| Page | What's in it |
| --- | --- |
| [Formatting](format.md) | `madi format`, which writes code in one style |
| [Editors](editors.md) | VS Code, TextMate and others: mistakes, completion, renaming, formatting, and keys to run and replay |
| [Playground](playground.md) | The browser playground, the bee game and the expense tracker |
| [Extending Madi](extending.md) | Extensions in C, and how the interpreter is laid out |

## Reading the examples

`# =>` shows the value of a line, and `# Error:` shows the message of the error it raises:

```madi
1 + 2          # => 3
1 / 0          # Error: Cannot divide by zero
```

Examples under the same heading belong together, so a later one can use names from an earlier one.
