# Examples

Small programs of different kinds. Each one has a recording, which has its code, the clicks, and what it printed.

```sh
lk replay life.gibo            # the same again
lk replay life.gibo life.lk    # the same clicks with the code in the file, after you change it
lk record life.lk              # your own clicks
```

| Program | What it is | What makes it interesting to replay |
| --- | --- | --- |
| [`tasks.lk`](tasks.lk) | Things to do, with dates and undo | Functions made in one click and called days later |
| [`bank.lk`](bank.lk) | Accounts and transfers | The same record in two lists, and errors after something has changed |
| [`life.lk`](life.lk) | Conway's Game of Life | A timer, and clicks at the same moment as it |
| [`maze.lk`](maze.lk) | Digs a maze and finds the way out | Many random numbers in one click, and lists that grow and shrink |
| [`words.lk`](words.lk) | Counts words in what you type | Everything is worked out again from a list that grows |
| [`orbit.lk`](orbit.lk) | Planets around the sun | Many small steps that add up in the same few numbers |
| [`calculator.lk`](calculator.lk) | Formulas, variables and functions of your own | Functions inside of functions, kept between clicks, and one long loop |
| [`queue.lk`](queue.lk) | A coffee shop with a line | Random numbers in timers, and functions that wait their turn |
| [`cards.lk`](cards.lk) | Blackjack | Lists that are replaced and changed in place |

`make test` replays all of them.
