# Record and replay

Link can save everything that reaches a program from outside, and run it again with the same clicks. The code can be different the second time, so you can change a rule and see what the same clicks do now.

- [From the command line](#from-the-command-line)
- [Words in a recorded program](#words-in-a-recorded-program)
- [What makes a replay the same](#what-makes-a-replay-the-same)
- [The recording](#the-recording)
- [When a replay stops](#when-a-replay-stops)
- [From Link](#from-link)

## From the command line

Here a click is a word you type. This is `shop.lk`:

```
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

While recording, type `latte` or `luck` and press Enter. Ctrl-D stops. Each click is saved before it runs, so one that crashes the program is in the recording too.

What the program prints goes to the standard output. Everything else, such as `[latte]` during a replay, goes to the standard error.

The files are named after gibo, the record of a game of baduk.

## Words in a recorded program

The program runs in a [sealed world](scopes.md#sealed-worlds) with `Core` and these words:

| Word | What it does |
| --- | --- |
| `on('name') { ... }` | What to do for a click. A second `on` for the same name replaces the first |
| `on('name') { text \| ... }` | For a click with text, such as `remove=12`, which passes `'12'` |
| `every(seconds) { ... }` | What to do again and again |
| `now` | When the current step happened, in seconds. It doesn't change during a step |
| `random(limit)` | A whole number from 0 up to, but not including, the limit |
| `write(...)`, `writeLine(...)` | Print |

There's nothing else, so the program can't read a file or ask for the real time.

## What makes a replay the same

- **Time stands still during a step.** `now` comes from the recording.
- **Every click has its own random numbers.** Asking for more of them in one click doesn't change what the next click gets.
- **Timers aren't saved.** What `every` does follows from the times of the clicks. It catches up just before each click, and at the end.
- **Object numbers are counted.** `_id` starts from 1 instead of using addresses in memory.

With the code from the recording, a replay also checks that every step prints the same as before.

## The recording

A recording is plain text. It holds the code and everything you did:

```
gibo 1
program shop.lk
seed 1365559774
code
    latte := 5
    total := 0
    ...
start 1798505322.50705
click 1798505322.50762 latte
> $5
click 1798505322.507977 luck
> $2
end 1798505322.508681
```

| Line | Meaning |
| --- | --- |
| `gibo 1` | The version of the format |
| `program`, `seed` | The name of the program, and where its random numbers start |
| `code` | The program follows, indented by four spaces |
| `start time` | The start of the program |
| `click time name` | A click |
| `enter time name=value` | Something typed or picked. Used by apps |
| `run time code` | A line of code that ran inside the program. Used by the playground |
| `end time` | The end |
| `> text` | A line that the step above printed |
| `\| text` | The same for a line that wasn't finished |
| `! text` | The error that stopped the step above |

It has everything you typed, so look at it before you share it.

## When a replay stops

| Reason | What to do |
| --- | --- |
| The changed code has no `on` for a click. The message lists the ones it has | Bring it back, or record again |
| The changed code raises an error. The message has the line | Fix it and replay again |
| The same code did something else | The recording was edited, or it's a bug in Link. The first line that differs is shown |

`lk replay` ends with exit status 1 then, so it can be used as a test.

## From Link

The commands are written in Link, in [`stdlib/Replay.lk`](../stdlib/Replay.lk), and a program can use the same parts:

```link
printed := []
out := { text | printed.push!(text); Nil }
code := "n := 0\non('up') { n += 1; writeLine(n) }\nevery(10) { writeLine('tick') }"

session := Replay.start(1, 100, code, _retrieve('out'))
session.click('up', 105)
session.click('up', 112)
session.end(115)
printed.join                # => "1\ntick\n2\n"
session.has?('down')        # => False
```

`Replay.start` takes the seed, the time, the code and a function for what the program prints. It returns a scope with:

| Name | What it does |
| --- | --- |
| `click(name, time)` | A click. Runs the timers before it first |
| `enter(text, time)` | Something like `'amount=4.50'` |
| `run(code, time)` | Runs code inside the program |
| `end(time)`, `wait(time)` | Runs the timers up to then |
| `step(step)` | Does a step from a recording |
| `has?(name)`, `knows?(name)` | Whether there's an `on` for it. `knows?` also accepts `name=text` |
| `names` | Every name with an `on` |

For recordings there's `Replay.parse(text)`, which returns one with `program`, `seed`, `code` and `steps`, and `Replay.again(recording, name, code, out) { step | ... }`, which replays it and returns what stopped it, or `Nil`. The block runs before each step.

### Adding words

A fifth argument to `Replay.start`, and a last one to `Replay.again`, gives the program more words. It's a function that gets a scope called the host, and returns a scope with the words:

```link
shown := []
language := { host |
    score := 0
    host.after { shown.push!(score) }
    words := { | win := { points | score += points }; SCOPE }
    words()
}
quiet := { text | Nil }
game := Replay.start(1, 0, "on('goal') { win(3) }", _retrieve('quiet'), _retrieve('language'))
game.click('goal', 1)
shown                       # => [0, 3]
```

The host has:

| Name | What it does |
| --- | --- |
| `on`, `every`, `now` | The same as for the program |
| `after { ... }` | Runs after the start and after every step, for example to draw |
| `print(text)` | Prints |
| `forget`, `stop` | Removes every `on`, or every timer |
| `entered(name)` | What was entered under a name, or `Nil` |
| `enter(name, value)` | Changes that, for example to clear a box after a click |
| `get(name)` | A variable of the program |
| `none` | An empty set of words |

A new word shouldn't reach outside by itself, such as reading a file, since a replay wouldn't get the same answer.
