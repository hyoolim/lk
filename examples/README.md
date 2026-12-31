# Examples

Small programs of different kinds. Each one has a recording, which has its code, the clicks, and what it printed.

```sh
madi replay life.gibo              # the same again
madi replay life.gibo life.madi    # the same clicks with the code in the file, after you change it
madi record life.madi              # your own clicks
```

| Program | What it is | What makes it interesting to replay |
| --- | --- | --- |
| [`tasks.madi`](tasks.madi) | Things to do, with dates and undo | Functions made in one click and called days later |
| [`bank.madi`](bank.madi) | Accounts and transfers | The same record in two lists, and errors after something has changed |
| [`life.madi`](life.madi) | Conway's Game of Life | A timer, and clicks at the same moment as it |
| [`maze.madi`](maze.madi) | Digs a maze and finds the way out | Many random numbers in one click, and lists that grow and shrink |
| [`words.madi`](words.madi) | Counts words in what you type | Everything is worked out again from a list that grows |
| [`orbit.madi`](orbit.madi) | Planets around the sun | Many small steps that add up in the same few numbers |
| [`calculator.madi`](calculator.madi) | Formulas, variables and functions of your own | Functions inside of functions, kept between clicks, and one long loop |
| [`queue.madi`](queue.madi) | A coffee shop with a line | Random numbers in timers, and functions that wait their turn |
| [`cards.madi`](cards.madi) | Blackjack | Lists that are replaced and changed in place |
| [`expenses.madi`](expenses.madi) | What was spent on what, as a [website](../docs/websites.md) | Clicks in a browser, forms with types, and a rule. `madi record expenses.madi` starts it at `http://localhost:8000` |

`make test` replays all of them.
