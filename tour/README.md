# A tour of Madi

This takes about five minutes. Madi and its extension for VS Code are ready to use. Drag the tab of this page to the right edge of the window, so that it stays next to the code.

[`shop.madi`](shop.madi) is a small tea shop with a mistake in it. [`shop.gibo`](shop.gibo) is a recording of someone who ran into that: the nine clicks they made, and what the shop printed.

## 1. Look at what happened

Open `shop.madi`. The gray text behind the code is what each variable was at the end of the recording, and `9/9 click pay` at the bottom of the window says which click that is.

Click on that and choose `click coupon`, the one with a 7. Behind `total -= 5` it now says `total = 0 → -5`. Someone used a coupon right after paying, and the shop owed them money.

## 2. Replay it

Press **Ctrl+Alt+P** in `shop.madi`. The terminal makes the same nine clicks again with the code in the file:

```
[coupon]
$5 off, that makes $-5
Broken rule: the shop owes money
```

The rule is at the end of `shop.madi`. It's newer than the recording, and still finds the click that breaks it.

## 3. Shorten it

Most of the nine clicks have nothing to do with the mistake. Open a terminal with **Terminal > New Terminal**, and ask Madi which ones do:

```sh
cd tour
madi shorten shop.gibo shop.madi
```

```
Broken rule: the shop owes money
    click coupon
  madi replay shop-short.gibo
```

One click is enough. `shop-short.gibo` is a recording of only that.

## 4. Fix it

Change the line in `on('coupon')`, so that the total stops at zero:

```
    total = 0.max(total - 5)
```

The values change while you type, since Madi runs the clicks again with your code. Press **Ctrl+Alt+P** once more, and no rule breaks.

## 5. Let Madi look for mistakes

Add a gift card below the coupon, with the same mistake:

```
on('gift') { total -= 20 }
```

Press **Ctrl+Alt+B**. Madi clicks at random until a rule breaks, and saves a recording of the shortest way to do it:

```
Broken rule: the shop owes money
    click gift
  madi replay shop-2.gibo
```

## 6. Make a recording yourself

Press **Ctrl+Alt+R**, then type `tea`, `gift` or `pay` and press Enter after each. Ctrl+D stops and saves the recording. A click that would break a rule is undone.

## More to try in VS Code

- **Make a mistake**, such as `totl` for `total`. It's underlined while you type.
- **Point at a name** to see what it is, such as `join`.
- **F12** goes to where a name is defined, and **F2** renames it everywhere.
- **Save**, and the code is formatted.

The commands are also in the menu next to the play button, in case your browser uses one of the keys itself. [Editors](../docs/editors.md) has all of them.

## Where to go next

- [`examples`](../examples/README.md) has bigger programs with recordings, such as a game of blackjack.
- [Getting started](../docs/getting-started.md) has a short tour of the language, and [the documentation](../docs/README.md) the rest. `madi guide` prints it in the terminal.
- To start something of your own, make a file that ends in `.madi`.

Something odd or missing? Please [open an issue](https://github.com/hyoolim/madi/issues).
